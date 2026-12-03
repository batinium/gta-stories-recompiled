// [android] See diagnostics.h. One thread of its own, a few atomics read from the game's threads; the only output is
// fprintf(stderr), which android_log.cpp copies to logcat and files/logs/game.log. No allocation in the steady state
// (the heartbeat line is formatted on the stack).
#include "android/diagnostics.h"
#include "android/stats.h"
#include "android/power.h"

#include <jni.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <thread>
#include <unistd.h>

namespace vcs_android
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        int64_t nowNs() { return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count(); }

        // pushed by Diag.java (-1: not known yet)
        std::atomic<int> g_thermal{-1}, g_battPct{-1}, g_battTenthC{-1000}, g_memFreeMb{-1};
        std::atomic<bool> g_foreground{true};
        std::atomic<bool> g_started{false};

        constexpr int64_t kHbNs = 10ll * 1000000000;
        constexpr int64_t kStallNs = 8ll * 1000000000;

        const char *thermalName(int s)
        {
            static const char *const names[] = {"none", "light", "moderate", "severe", "critical", "emergency", "shutdown"};
            return s >= 0 && s <= 6 ? names[s] : "?";
        }

        // a small file (/proc/self/task/N/comm ...) into buf, trailing newline / spaces cut; false when unreadable
        bool slurp(const char *path, char *buf, size_t size)
        {
            const int fd = open(path, O_RDONLY | O_CLOEXEC);
            if (fd < 0)
                return false;
            const ssize_t n = read(fd, buf, size - 1);
            close(fd);
            if (n <= 0)
                return false;
            buf[n] = '\0';
            size_t len = static_cast<size_t>(n);
            while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == ' '))
                buf[--len] = '\0';
            return true;
        }

        // the state letter of /proc/self/task/N/stat: the first character after the ") " that closes the (comm) field
        char stateLetter(const char *stat)
        {
            const char *close = std::strrchr(stat, ')');
            return close && close[1] == ' ' && close[2] ? close[2] : '?';
        }

        const char *stateText(char c)
        {
            switch (c)
            {
            case 'R': return "running";
            case 'S': return "sleeping";
            case 'D': return "disk wait";
            case 'T': case 't': return "stopped";
            case 'Z': return "zombie";
            default: return "?";
            }
        }

        // every native thread: name, state letter, what the kernel says it waits in (often empty for apps)
        void dumpThreads(const char *tag)
        {
            DIR *d = opendir("/proc/self/task");
            if (!d)
            {
                std::fprintf(stderr, "[%s]   (cannot read /proc/self/task)\n", tag);
                return;
            }
            int count = 0;
            while (const dirent *e = readdir(d))
            {
                if (e->d_name[0] < '0' || e->d_name[0] > '9')
                    continue;
                char path[96], comm[64] = "?", stat[512] = "", wchan[96] = "";
                std::snprintf(path, sizeof(path), "/proc/self/task/%s/comm", e->d_name);
                slurp(path, comm, sizeof(comm));
                std::snprintf(path, sizeof(path), "/proc/self/task/%s/stat", e->d_name);
                const bool haveStat = slurp(path, stat, sizeof(stat));
                std::snprintf(path, sizeof(path), "/proc/self/task/%s/wchan", e->d_name);
                slurp(path, wchan, sizeof(wchan));
                const char s = haveStat ? stateLetter(stat) : '?';
                std::fprintf(stderr, "[%s]   tid %s %s: %c (%s) wchan=%s\n", tag, e->d_name, comm, s, stateText(s),
                             wchan[0] && std::strcmp(wchan, "0") != 0 ? wchan : "-");
                ++count;
            }
            closedir(d);
            std::fprintf(stderr, "[%s] %d threads\n", tag, count);
        }


        // ---- [diag] what the threads, the disc and the hardware do (read from /proc and /sys; nothing here is required) ----

        // one native thread: CPU time, time spent runnable but not running (the scheduler's run queue: a throttled or
        // crowded core shows here), and its state
        struct Task
        {
            int tid = 0;
            char comm[20] = "";
            char state = '?';
            uint64_t runNs = 0, waitNs = 0;
        };
        constexpr int kMaxTasks = 128;
        Task g_taskPrev[kMaxTasks];
        int g_taskPrevN = 0;
        int64_t g_taskPrevAt = 0;

        int readTasks(Task *out)
        {
            DIR *d = opendir("/proc/self/task");
            if (!d)
                return 0;
            int n = 0;
            while (const dirent *e = readdir(d))
            {
                if (e->d_name[0] < '0' || e->d_name[0] > '9' || n >= kMaxTasks)
                    continue;
                Task &t = out[n];
                t = Task{};
                t.tid = std::atoi(e->d_name);
                char path[96], buf[512];
                std::snprintf(path, sizeof(path), "/proc/self/task/%s/comm", e->d_name);
                if (slurp(path, buf, sizeof(buf)))
                    std::snprintf(t.comm, sizeof(t.comm), "%s", buf);
                std::snprintf(path, sizeof(path), "/proc/self/task/%s/stat", e->d_name);
                if (slurp(path, buf, sizeof(buf)))
                    t.state = stateLetter(buf);
                std::snprintf(path, sizeof(path), "/proc/self/task/%s/schedstat", e->d_name);
                if (slurp(path, buf, sizeof(buf)))
                {
                    unsigned long long run = 0, wait = 0;
                    if (std::sscanf(buf, "%llu %llu", &run, &wait) == 2)
                    {
                        t.runNs = run;
                        t.waitNs = wait;
                    }
                }
                ++n;
            }
            closedir(d);
            return n;
        }

        // "[hb-threads]": the threads that used a core since the last call, busiest first: CPU % of one core, % of the time
        // runnable but not running (runq), state now. A game thread at 5 % and the GS stage at 5 % with the frame rate at 2
        // is a wait (a fence, the disc, a lock); one at 100 % is a bottleneck; a high runq % is a slow or throttled core.
        void logThreads(const char *tag, int64_t now)
        {
            static Task cur[kMaxTasks];
            const int n = readTasks(cur);
            const double secs = g_taskPrevAt ? (now - g_taskPrevAt) / 1e9 : 0.0;
            struct Row { const Task *t; double cpu, runq; };
            Row rows[kMaxTasks];
            int rn = 0;
            if (secs >= 0.5)
                for (int i = 0; i < n; ++i)
                {
                    const Task *prev = nullptr;
                    for (int j = 0; j < g_taskPrevN; ++j)
                        if (g_taskPrev[j].tid == cur[i].tid)
                        {
                            prev = &g_taskPrev[j];
                            break;
                        }
                    if (!prev || cur[i].runNs < prev->runNs)
                        continue;
                    const double cpu = (cur[i].runNs - prev->runNs) / (secs * 1e9) * 100.0;
                    const double runq = (cur[i].waitNs - prev->waitNs) / (secs * 1e9) * 100.0;
                    if (cpu >= 3.0 || runq >= 5.0 || cur[i].state == 'D')
                        rows[rn++] = {&cur[i], cpu, runq};
                }
            if (secs >= 0.5)
            {
                std::sort(rows, rows + rn, [](const Row &a, const Row &b) { return a.cpu > b.cpu; });
                char line[640];
                int len = std::snprintf(line, sizeof(line), "[%s-threads] %.1f s:", tag, secs);
                for (int i = 0; i < rn && i < 10 && len < static_cast<int>(sizeof(line)) - 80; ++i)
                {
                    if (rows[i].runq >= 5.0)
                        len += std::snprintf(line + len, sizeof(line) - len, " %s %.0f%%(runq %.0f%%)%c", rows[i].t->comm, rows[i].cpu, rows[i].runq,
                                             rows[i].t->state);
                    else
                        len += std::snprintf(line + len, sizeof(line) - len, " %s %.0f%%%c", rows[i].t->comm, rows[i].cpu, rows[i].t->state);
                }
                std::fprintf(stderr, "%s\n", line);
            }
            std::memcpy(g_taskPrev, cur, sizeof(Task) * n);
            g_taskPrevN = n;
            g_taskPrevAt = now;
        }

        bool slurpNumber(const char *path, long long *out)
        {
            char buf[64];
            if (!slurp(path, buf, sizeof(buf)))
                return false;
            char *end = nullptr;
            const long long v = std::strtoll(buf, &end, 10);
            if (end == buf)
                return false;
            *out = v;
            return true;
        }

        // /proc/self/io: bytes asked for (rchar: includes the page cache) and bytes the storage really delivered
        // (read_bytes), and the read calls. The game streams everything from the .iso: a mission load that waits on a slow
        // storage shows as "storage" MB at a low rate while the game thread sits in D (disk wait).
        struct IoCounters { long long rchar = -1, readBytes = -1, syscr = -1; };
        IoCounters readIo()
        {
            IoCounters io;
            char buf[512];
            if (!slurp("/proc/self/io", buf, sizeof(buf)))
                return io;
            for (const char *p = buf; *p;)
            {
                long long v = 0;
                if (std::sscanf(p, "rchar: %lld", &v) == 1) io.rchar = v;
                else if (std::sscanf(p, "syscr: %lld", &v) == 1) io.syscr = v;
                else if (std::sscanf(p, "read_bytes: %lld", &v) == 1) io.readBytes = v;
                const char *nl = std::strchr(p, '\n');
                if (!nl) break;
                p = nl + 1;
            }
            return io;
        }
        IoCounters g_ioPrev;
        int64_t g_ioPrevAt = 0;

        // "[hb-hw]": CPU clocks (current / the cap the system set, MHz, per core), the GPU's clock and busy share when the
        // phone lets an app read them, the temperatures it lets us read, and the disc's I/O since the last call
        struct TempZone { char type[24]; char path[96]; };
        constexpr int kMaxZones = 16;
        TempZone g_zones[kMaxZones];
        int g_zoneN = -1; // -1: not scanned yet
        bool g_hwNoted = false;

        void scanZones()
        {
            g_zoneN = 0;
            for (int i = 0; i < 80 && g_zoneN < kMaxZones; ++i)
            {
                char path[96], type[48];
                std::snprintf(path, sizeof(path), "/sys/class/thermal/thermal_zone%d/type", i);
                if (!slurp(path, type, sizeof(type)))
                    continue;
                // the zones that say something about the CPU, the GPU, the case and the battery
                if (!(std::strstr(type, "cpu") || std::strstr(type, "gpu") || std::strstr(type, "skin") || std::strstr(type, "battery") ||
                      std::strstr(type, "soc") || std::strstr(type, "therm")))
                    continue;
                long long probe = 0;
                char tpath[96];
                std::snprintf(tpath, sizeof(tpath), "/sys/class/thermal/thermal_zone%d/temp", i);
                if (!slurpNumber(tpath, &probe))
                    continue;
                std::snprintf(g_zones[g_zoneN].type, sizeof(g_zones[g_zoneN].type), "%s", type);
                std::snprintf(g_zones[g_zoneN].path, sizeof(g_zones[g_zoneN].path), "%s", tpath);
                ++g_zoneN;
            }
        }

        void logHardware(const char *tag, int64_t now)
        {
            char line[900];
            int len = std::snprintf(line, sizeof(line), "[%s-hw]", tag);
            auto add = [&](const char *fmt, auto... a) {
                if (len < static_cast<int>(sizeof(line)) - 100)
                    len += std::snprintf(line + len, sizeof(line) - len, fmt, a...);
            };
            // CPU clocks: cur/max MHz for each core that reports it
            bool anyCpu = false;
            for (int c = 0; c < 16; ++c)
            {
                char p[96];
                long long cur = 0, max = 0;
                std::snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", c);
                if (!slurpNumber(p, &cur))
                    continue;
                std::snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_max_freq", c);
                if (!slurpNumber(p, &max))
                    max = 0;
                add(anyCpu ? " %lld/%lld" : " cpu MHz cur/max: %lld/%lld", cur / 1000, max / 1000);
                anyCpu = true;
            }
            // the GPU (Adreno's kgsl)
            long long v = 0;
            bool anyGpu = false;
            if (slurpNumber("/sys/class/kgsl/kgsl-3d0/gpuclk", &v))
            {
                add("; gpu MHz %lld", v / 1000000);
                anyGpu = true;
            }
            else if (slurpNumber("/sys/class/kgsl/kgsl-3d0/devfreq/cur_freq", &v))
            {
                add("; gpu MHz %lld", v / 1000000);
                anyGpu = true;
            }
            if (slurpNumber("/sys/class/kgsl/kgsl-3d0/devfreq/max_freq", &v))
                add(" (max %lld)", v / 1000000);
            if (slurpNumber("/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage", &v))
                add(" busy %lld%%", v);
            if (!g_hwNoted)
            {
                g_hwNoted = true;
                if (!anyCpu || !anyGpu)
                    std::fprintf(stderr, "[%s-hw] note: %s%s not readable by an app on this phone\n", tag, anyCpu ? "" : "CPU clocks ",
                                 anyGpu ? "" : "GPU clock");
            }
            // temperatures the phone lets us read, in C (the status the phone reports is in [hb])
            if (g_zoneN < 0)
                scanZones();
            if (g_zoneN > 0)
            {
                add("%s", "; temp C");
                for (int i = 0; i < g_zoneN; ++i)
                {
                    long long t = 0;
                    if (slurpNumber(g_zones[i].path, &t))
                        add(" %s=%.0f", g_zones[i].type, std::fabs(static_cast<double>(t)) > 1000 ? t / 1000.0 : static_cast<double>(t));
                }
            }
            // the disc: I/O since the last call
            const IoCounters io = readIo();
            const double secs = g_ioPrevAt ? (now - g_ioPrevAt) / 1e9 : 0.0;
            if (io.readBytes >= 0 && g_ioPrev.readBytes >= 0 && secs >= 0.5)
                add("; io read %.1f MB/s (storage %.1f MB/s, %lld calls)", (io.rchar - g_ioPrev.rchar) / 1048576.0 / secs,
                    (io.readBytes - g_ioPrev.readBytes) / 1048576.0 / secs, io.syscr - g_ioPrev.syscr);
            g_ioPrev = io;
            g_ioPrevAt = now;
            std::fprintf(stderr, "%s\n", line);
        }

        // slow-state tracking (see run): the host and game frame counts, one entry a second
        constexpr int kRing = 8;
        constexpr double kSlowFps = 10.0, kRecoverFps = 20.0; // below / above this over kSlowSecs: a slow stretch begins / ends
        constexpr int kSlowSecs = 3;

        void run(bool watchdog)
        {
            const int64_t start = nowNs();
            int64_t nextHb = start + kHbNs, hbAt = start;
            uint64_t hbFrames = hostFrameTotal(), lastSeen = hbFrames, hbGame = gameFrameTotal();
            int64_t advancedAt = start;
            bool stallLogged = false, wasForeground = true;
            char lastHb[320] = "(none yet)";
            const char *game = std::getenv("VCS_DIAG_GAME");
            const char *drv = std::getenv("VCS_GPU_DRIVER");
            const char *drivers = std::getenv("VCS_GPU_DRIVERS");
            const bool custom = drv && *drv && !(drivers && std::strcmp(drivers, "0") == 0);
            uint64_t hostRing[kRing] = {}, gameRing[kRing] = {};
            int ringN = 0; // seconds recorded, up to kRing
            bool slow = false;
            int64_t slowSince = 0, slowNextLog = 0;
            int slowLines = 0, slowEpisodes = 0;
            for (;;)
            {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                const int64_t now = nowNs();
                const uint64_t frames = hostFrameTotal(), gameFrames = gameFrameTotal();
                const bool fg = g_foreground.load(std::memory_order_relaxed);
                if (frames != lastSeen || fg != wasForeground) // a frame, or the app came to / left the foreground: restart the clock
                {
                    lastSeen = frames;
                    advancedAt = now;
                    stallLogged = false;
                }
                if (fg != wasForeground) // the background is not a slow stretch: start the window over
                    ringN = 0;
                wasForeground = fg;
                for (int i = kRing - 1; i > 0; --i)
                {
                    hostRing[i] = hostRing[i - 1];
                    gameRing[i] = gameRing[i - 1];
                }
                hostRing[0] = frames;
                gameRing[0] = gameFrames;
                if (ringN < kRing)
                    ++ringN;
                if (now >= nextHb)
                {
                    const double s = (now - hbAt) / 1e9;
                    const int64_t gap = takeMaxFrameGapNs();
                    const int bt = g_battTenthC.load(std::memory_order_relaxed);
                    const int bp = g_battPct.load(std::memory_order_relaxed), mf = g_memFreeMb.load(std::memory_order_relaxed);
                    char batt[32] = "?/?", mem[16] = "?";
                    if (bp >= 0 && bt > -1000)
                        std::snprintf(batt, sizeof(batt), "%d/%.1f", bp, bt / 10.0);
                    else if (bp >= 0)
                        std::snprintf(batt, sizeof(batt), "%d/?", bp);
                    if (mf >= 0)
                        std::snprintf(mem, sizeof(mem), "%d", mf);
                    std::snprintf(lastHb, sizeof(lastHb),
                                  "[hb] t=%lld frames=%llu fps=%.1f frame_ms_max=%.1f thermal=%s battery=%s mem_free=%s game=%s driver=%s%s",
                                  static_cast<long long>((now - start) / 1000000000), static_cast<unsigned long long>(frames),
                                  s > 0 ? (frames - hbFrames) / s : 0.0, gap / 1e6, thermalName(g_thermal.load(std::memory_order_relaxed)),
                                  batt, mem, game && *game ? game : "?", custom ? drv : "system", fg ? "" : " bg=1");
                    std::fprintf(stderr, "%s\n", lastHb);
                    // [hb+]: the game's own frame rate (the host can present 60 a second of a game that runs at 2), whether the
                    // cooling step-down holds the cap, the thermal headroom and the panel's refresh; then the threads and
                    // the hardware (above). Own lines so the parsers of the [hb] line are not touched.
                    const float headroom = thermalHeadroom();
                    char head[16] = "?";
                    if (!std::isnan(headroom))
                        std::snprintf(head, sizeof(head), "%.2f", headroom);
                    std::fprintf(stderr, "[hb+] game_fps=%.1f cooling=%d headroom=%s refresh=%.0f Hz\n",
                                 gameFramesSeen() && s > 0 ? (gameFrames - hbGame) / s : -1.0, cooling() ? 1 : 0, head, displayRefreshHz());
                    logThreads("hb", now);
                    logHardware("hb", now);
                    hbFrames = frames;
                    hbGame = gameFrames;
                    hbAt = now;
                    nextHb += kHbNs;
                }

                // a slow stretch: the host or the game presents under kSlowFps over the last kSlowSecs seconds while the app is in
                // the foreground. The stall watchdog needs no frame at all for 8 s; a crawl of two a second never trips it.
                if (fg && ringN > kSlowSecs)
                {
                    const double hostFps = (hostRing[0] - hostRing[kSlowSecs]) / static_cast<double>(kSlowSecs);
                    const double gameFps = gameFramesSeen() ? (gameRing[0] - gameRing[kSlowSecs]) / static_cast<double>(kSlowSecs) : -1.0;
                    const double worst = gameFps >= 0 ? std::min(hostFps, gameFps) : hostFps;
                    if (!slow && worst < kSlowFps && frames > 0)
                    {
                        slow = true;
                        slowSince = now;
                        slowNextLog = now;
                        slowLines = 0;
                        ++slowEpisodes;
                        std::fprintf(stderr, "[slow] episode %d begins: %.1f fps presented, %.1f fps game over the last %d s (%s)\n", slowEpisodes,
                                     hostFps, gameFps, kSlowSecs, lastHb);
                        dumpThreads("slow");
                    }
                    else if (slow && worst >= kRecoverFps)
                    {
                        slow = false;
                        std::fprintf(stderr, "[slow] episode %d over after %lld s: %.1f fps presented, %.1f game\n", slowEpisodes,
                                     static_cast<long long>((now - slowSince) / 1000000000), hostFps, gameFps);
                    }
                    if (slow && now >= slowNextLog)
                    {
                        // every 2 s for the first minute of an episode, then every 10 s (a stuck one does not fill the log)
                        slowNextLog = now + (slowLines < 30 ? 2ll : 10ll) * 1000000000;
                        ++slowLines;
                        std::fprintf(stderr, "[slow] +%lld s: %.1f fps presented, %.1f game, thermal=%s cooling=%d\n",
                                     static_cast<long long>((now - slowSince) / 1000000000), hostFps, gameFps,
                                     thermalName(g_thermal.load(std::memory_order_relaxed)), cooling() ? 1 : 0);
                        logThreads("slow", now);
                        logHardware("slow", now);
                        if (slowLines == 1 || slowLines == 6) // the states again a little later: the same wait twice is a stuck thread
                            dumpThreads("slow");
                    }
                }
                if (watchdog && fg && !stallLogged && now - advancedAt >= kStallNs)
                {
                    stallLogged = true;
                    std::fprintf(stderr, "[watchdog] no frame for %lld s (frames so far %llu%s; last hb: %s)\n",
                                 static_cast<long long>((now - advancedAt) / 1000000000), static_cast<unsigned long long>(frames),
                                 frames == 0 ? ", none presented yet: still starting?" : "", lastHb);
                    dumpThreads("watchdog");
                }
            }
        }
    }

    void startDiagnostics()
    {
        if (g_started.exchange(true))
            return;
        const char *w = std::getenv("VCS_WATCHDOG");
        const bool watchdog = !(w && std::strcmp(w, "0") == 0);
        std::fprintf(stderr, "[android] diagnostics: heartbeat every 10 s, watchdog %s, slow-stretch log below %.0f fps\n",
                     watchdog ? "on (8 s)" : "off (VCS_WATCHDOG=0)", kSlowFps);
        // the render worker's own counters (items, frames, waits on fences / the frame bound, the GS stage's drains) every 5 s:
        // already in the runtime, off by default on the desktop. env.txt (PS2X_RENDER_THREAD_LOG=0) turns it off again.
        setenv("PS2X_RENDER_THREAD_LOG", "1", 0);
        // and the audio output's: queued ms, underruns, dropped frames every 5 s (a game thread waiting on sound shows here)
        setenv("PS2X_AUDIO_STATS", "1", 0);
        // and the Vulkan side: a line every 5 s with the CPU ms a frame waits on the fence / the swapchain acquire / submit /
        // present ([rhi] vulkan per frame), and one line for each frame over 100 ms with where it waited ([rhi-spike]). A
        // present queue that backs up (mailbox / immediate on Android's BufferQueue) shows as acquire or present ms.
        setenv("PS2X_RHI_STATS", "1", 0);
        setenv("PS2X_HOST_SPIKES", "100", 0);
        std::thread(run, watchdog).detach();
    }
}

extern "C"
{
    // Diag.java: thermal status (-1 unknown), battery percent (-1), battery temperature in tenths of a degree C (-1000),
    // free memory MB (-1), the app is in the foreground
    JNIEXPORT void JNICALL Java_io_github_batinium_vcsrecomp_Diag_nativePush(JNIEnv *, jclass, jint thermal, jint battPct, jint battTenthC,
                                                                            jint memFreeMb, jboolean foreground)
    {
        using namespace vcs_android;
        g_thermal.store(thermal, std::memory_order_relaxed);
        g_battPct.store(battPct, std::memory_order_relaxed);
        g_battTenthC.store(battTenthC, std::memory_order_relaxed);
        g_memFreeMb.store(memFreeMb, std::memory_order_relaxed);
        g_foreground.store(foreground != JNI_FALSE, std::memory_order_relaxed);
    }
}
