// Building the game pack on the phone (docs/ANDROID.md "Build the pack on the phone"). Two halves, one folder (files/
// phonebuild) between them:
//
//   the job      run(): in the app's build service, a process of its own. Gets the build tools (Termux's clang, lld and
//                Python: from the app's kit when it carries them, else from Termux: its package index first, then the files it
//                names, each checked against the index's SHA-256), unpacks them and the app's own kit, and runs tools/device_pack.py. Writes status.txt as it goes.
//   the screen   buildState(): in the launcher. Where the job is, from status.txt and whether the service lives.
//
// An app with several games (GTA Stories' two cities) has a folder for each below that one, files/phonebuild/<title>, with its own
// progress, kept files and pack; the build tools are in files/phonebuild for all of them. One build runs at a time.
//
// The platform gives what C++ can't do there (HTTPS, xz), so all the rest runs in the desktop check too
// (tools/phone_build_check.py).
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace launcher::phonebuild
{
    constexpr const char *kSource = "https://packages-cf.termux.dev/apt/termux-main/";
    constexpr const char *kSourceName = "packages-cf.termux.dev";
    constexpr const char *kIndex = "dists/stable/main/binary-aarch64/Packages.gz";
    constexpr int kAboutDownloadMb = 90;          // what the player is told before the first request
    constexpr uint64_t kMaxDownload = 220000000;  // far more than that: not fetched
    constexpr uint64_t kNeedFree = 2500000000ull; // tools, generated code, objects and the pack
    // What a finished build may leave for the next one: the converted code and the objects, packed (tools/device_pack.py
    // --keep), about 115 MB. Always, unless less than kKeepReserve would stay free: nothing for the player to decide.
    constexpr uint64_t kKeepReserve = 3000000000ull;
    // Memory, from the measured builds (docs/ANDROID.md "What the build needs"): the heaviest compile (a VU1 part) peaked at
    // 640 MB on a phone. tools/device_pack.py gives such a compile 800 MB and keeps 1500 MB spare (MB_VU1, MB_SPARE): with
    // less memory available than that it runs one compile at a time. Below the peak itself nothing can finish.
    constexpr uint64_t kOneCompileMb = 640, kFullSpeedMb = 800 + 1500;

    // What the phone has before the build starts, and what that means. `freeBytes` / `availableMb`: 0 = not known (no warning).
    // "" = fine; "space" (less than kNeedFree free: the build stops), "memory_fail" (less memory than the heaviest compile
    // needs: Android will probably close it), "memory_slow" (one compile at a time: a lot slower)
    std::string preflight(uint64_t freeBytes, uint64_t availableMb);
    // MemAvailable of /proc/meminfo in MB, 0 when unknown (not Linux / Android)
    uint64_t meminfoAvailableMb();

    struct Package
    {
        std::string name, version, file, sha256;
        uint64_t size = 0;
        std::vector<std::string> depends;
    };
    std::map<std::string, Package> parseIndex(const std::string &text);
    // clang, lld and python with all they need, as the index has them today. "" or a code: "index" (a package is not
    // there), "updating" (the compiler's packages are not one version)
    std::string chooseTools(const std::map<std::string, Package> &index, std::vector<Package> &out);

    // The files of a tar below `dest`. `keep` maps an entry's name to the path under dest ("" = left out); `target` maps
    // a symbolic link's target ("" = the link is left out). Nothing is ever written outside dest.
    bool untar(const std::filesystem::path &tar, const std::filesystem::path &dest,
               const std::function<std::string(const std::string &name, bool link)> &keep,
               const std::function<std::string(const std::string &target)> &target);
    // what of Termux's files the build needs: the entry's name under the tools folder, or ""
    std::string wantedTool(const std::string &name, bool link);

    struct Hooks
    {
        // `url` into `to`, going on after what `to` already holds. 200 = complete, 404 = gone, 0 = no connection
        std::function<int(const std::string &url, const std::filesystem::path &to)> fetch;
        std::function<bool(const std::filesystem::path &xz, const std::filesystem::path &plain)> unxz;
    };

    struct Job
    {
        std::filesystem::path root;      // files/phonebuild, or the title's folder below it
        std::filesystem::path kit;       // the app's kit as a tar (headers, tools, sysroot)
        std::string programs;            // where libps2recomp.so, libps2analyzer.so and libmain.so are
        std::string linker;              // /system/bin/linker64; "" starts programs directly (the check)
        std::string source = kSource;
        int disc = -1;                   // the disc image, open for reading
    };
    // where the build tools are for the build in `root`: root itself, or the folder above when root is a title's
    std::filesystem::path sharedFolder(const std::filesystem::path &root);
    // the title `root` is for, "" in an app with one game
    std::string buildTitle(const std::filesystem::path &root);
    // Which title the build service works for: written before it starts, so another title's screen doesn't take the build for its own.
    void markCurrent(const std::filesystem::path &root);
    // the service runs for another title than root's: that title, else ""
    std::string otherRunning(const std::filesystem::path &root, bool serviceRunning);
    // Does everything; true when work/phone.sapack is there. status.txt says what happened either way.
    bool run(const Job &job, const Hooks &hooks);

    struct Status
    {
        std::string state; // "" never started, "tools", "building", "done", "failed", "stopped"
        std::string stage; // tools: "download" / "unpack"; building: disc, recompile, headers, compile, link
        long long done = 0, total = 0; // tools: bytes; compile: shares of the work
        long long functions = 0, functionsTotal = 0; // compile: the game's functions built so far
        std::string code;  // failed: space, network, index, updating, download, unpack, kit, build, sigill (a program of the build used an instruction this processor lacks); stopped: "user", "limit" (Android's time limit for the service) or ""
        std::string detail;
        long long elapsed = -1; // seconds spent building (a continued build adds up), -1 unknown
        long long left = -1;    // seconds the compile still takes, -1 until enough of it was seen
        bool tools = false; // the build tools are on the phone
        bool hot = false;   // waiting for the phone to cool
        bool held = false;  // the player pressed Pause: the programs stand still, nothing is lost
        bool warmOk = false; // the player's switch: a warm phone does not stop the build (setWarmOk)
    };
    // `now`: seconds since 1970, 0 = the clock's
    Status buildState(const std::filesystem::path &root, bool serviceRunning, long long now = 0);
    // what the screen lists, in order: build tools, disc, translate, compile, make the pack
    constexpr int kStages = 5;
    int stageIndex(const Status &s);
    // the player pressed Stop (a build that ended without this was ended by the phone)
    void markStopped(const std::filesystem::path &root);
    // Pause and Continue of a running build: the marker the build service acts on (BuildService.hold) and the time that does
    // not count. A build that ends while paused is a stopped one, and starts again like one.
    void markHeld(const std::filesystem::path &root, bool held, long long now = 0);
    // "Keep going when warm": the build waits only from Android's thermal status CRITICAL on, not from SEVERE (BuildService.cool
    // reads the marker, also while it runs). Android slows the processor down by itself either way.
    void setWarmOk(const std::filesystem::path &root, bool on);
    std::filesystem::path packFile(const std::filesystem::path &root);
    // The build files a finished build leaves for the next one (always, room permitting). A build
    // reads what is kept by content only (device_pack.py Objects), so an old, damaged or foreign file costs time, never a wrong pack.
    std::filesystem::path keptFile(const std::filesystem::path &root);
    uint64_t keptSize(const std::filesystem::path &root); // 0: nothing is kept
    void deleteKept(const std::filesystem::path &root);
    // the storage runs short (freeBytes, 0 = unknown): the kept file goes before the game or a build misses the room. True when it went
    bool dropKeptWhenShort(const std::filesystem::path &root, uint64_t freeBytes);
    // after the pack was imported: the generated code and objects go, the tools stay (and the kept file)
    void clearWork(const std::filesystem::path &root);

    // what only the platform's app can do, for the screen; none set: the launcher offers no on-phone build
    struct Control
    {
        std::function<bool()> available; // this app has the recompiler in it
        std::function<bool()> carriesTools; // and the compiler and Python: nothing is downloaded (not set: no)
        std::function<std::filesystem::path()> root;
        std::function<bool()> running;
        std::function<void(const std::string &disc)> start; // starts the service, or goes on with a stopped build
        std::function<void()> stop;
        std::function<void()> hold; // the pause marker changed: the service freezes the programs, or lets them go on
    };
    void setControl(Control control);
    const Control *control(); // null when there is none or it is not available
}
