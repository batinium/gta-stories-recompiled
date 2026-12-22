// The on-phone build's job (launcher/model/phone_build.h) with a folder for the package server and a script for Python:
// tools/phone_build_check.py makes both and runs this. Usage: phone_build_check <fixture> <scratch>
#include "model/phone_build.h"
#include "model/phone_home.h"
#include "util/file_io.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace pb = launcher::phonebuild;
namespace fs = std::filesystem;

namespace
{
    int failures = 0;
    void check(bool ok, const char *what)
    {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        failures += ok ? 0 : 1;
    }
}

// the launcher's old folder to the game's (launcher/model/phone_home.h)
static void checkBringOver(const fs::path &scratch)
{
    const fs::path from = scratch / "old_home", to = scratch / "new_home";
    auto text = [](const fs::path &p) { std::string s; sa_util::readFile(p, s); return s; };
    fs::create_directories(from / "profiles" / "one");
    fs::create_directories(to);
    sa_util::writeFile(from / "sa.ini", std::string("display.scale=4\niso=content://disc/1\n"));
    sa_util::writeFile(from / "launcher.ini", std::string("language=de\n"));
    sa_util::writeFile(from / "modkeys.ini", std::string("old"));
    sa_util::writeFile(from / "profiles" / "one" / "sa.ini", std::string("x=1\n"));
    sa_util::writeFile(to / "sa.ini", std::string("display.scale=2"));
    sa_util::writeFile(to / "modkeys.ini", std::string("mine"));
    launcher::phonehome::bringOver(from, to);
    check(text(to / "sa.ini") == "display.scale=2\niso=content://disc/1\n", "old folder: the disc comes along, the game's settings stay");
    check(text(to / "launcher.ini") == "language=de\n" && text(to / "profiles" / "one" / "sa.ini") == "x=1\n", "old folder: the launcher's settings and the profiles come along");
    check(text(to / "modkeys.ini") == "mine", "old folder: a file the game has is not replaced");
    sa_util::writeFile(from / "sa.ini", std::string("iso=content://disc/2\n"));
    sa_util::writeFile(to / "sa.ini", std::string("a=1\n"));
    launcher::phonehome::bringOver(from, to);
    check(text(to / "sa.ini") == "a=1\n", "old folder: only once");
    launcher::phonehome::bringOver(scratch / "none", to);
    check(!fs::exists(scratch / "none"), "old folder: none, nothing happens");
}

int main(int argc, char **argv)
{
    if (argc < 3)
        return 2;
    checkBringOver(argv[2]);
    const fs::path fixture = argv[1], scratch = argv[2], server = fixture / "server";
    int fetched = 0, gone = 0;
    bool offline = false;
    pb::Hooks hooks;
    hooks.fetch = [&](const std::string &url, const fs::path &to) {
        if (offline)
            return 0;
        const std::string rel = url.substr(url.find("server/") + 7);
        std::error_code ec;
        if (!fs::exists(server / rel, ec))
        {
            ++gone;
            return 404;
        }
        ++fetched;
        fs::copy_file(server / rel, to, fs::copy_options::overwrite_existing, ec);
        return ec ? 0 : 200;
    };
    hooks.unxz = [](const fs::path &xz, const fs::path &plain) {
        std::error_code ec;
        fs::copy_file(xz, plain, fs::copy_options::overwrite_existing, ec); // the fixture's data.tar is not compressed
        return !ec;
    };

    // what the phone has before the build starts (numbers of the measured builds: 2.5 GB free, 640 MB for the heaviest compile,
    // 2300 MB for the runner's full speed)
    check(pb::preflight(0, 0).empty() && pb::preflight(3000000000ull, 8000).empty(), "enough space and memory: nothing is said, and unknown is not a warning");
    check(pb::preflight(2000000000ull, 8000) == "space" && pb::preflight(pb::kNeedFree, 8000).empty(), "less than 2.5 GB free: space");
    check(pb::preflight(3000000000ull, 500) == "memory_fail" && pb::preflight(3000000000ull, 639) == "memory_fail" &&
              pb::preflight(3000000000ull, 640) == "memory_slow", "less memory than the heaviest compile needs: it will probably fail");
    check(pb::preflight(3000000000ull, 2299) == "memory_slow" && pb::preflight(3000000000ull, 2300).empty(), "less than the runner's full-speed budget: slow");
    check(pb::preflight(1000, 100) == "space", "space is said first");
    check(pb::meminfoAvailableMb() > 0 || !fs::exists("/proc/meminfo"), "this machine's available memory is read (or there is no /proc/meminfo)");

    const auto index = pb::parseIndex("Package: clang\nVersion: 2\nFilename: pool/c.deb\nSHA256: " + std::string(64, 'a') +
                                      "\nSize: 7\nDepends: libx (>= 1), ndk-sysroot, liby | libz\n\n");
    check(index.size() == 1 && index.at("clang").size == 7 && index.at("clang").depends == std::vector<std::string>{"libx", "ndk-sysroot", "liby"},
          "the index: names, sizes and what each needs");
    std::vector<pb::Package> want;
    check(pb::chooseTools(index, want) == "index", "a package that is not in the index stops it");

    check(pb::wantedTool("./data/data/com.termux/files/usr/bin/clang-21", false) == "usr/bin/clang-21" &&
              pb::wantedTool("data/data/com.termux/files/usr/bin/clang-format", false).empty() &&
              pb::wantedTool("data/data/com.termux/files/usr/lib/python3.14/test/a.py", false).empty() &&
              pb::wantedTool("data/data/com.termux/files/usr/include/a.h", false).empty() && pb::wantedTool("etc/passwd", false).empty(),
          "only what the build needs is unpacked");

    pb::Job job;
    job.root = scratch / "phonebuild";
    job.kit = fixture / "kit.tar";
    job.programs = (fixture / "programs").string();
    job.source = "server/";
    job.linker = "/bin/sh"; // stands for the system's linker: the unpacked "Python" is started through it

    offline = true;
    check(!pb::run(job, hooks) && pb::buildState(job.root, false).code == "network", "no connection is said so");
    offline = false;

    check(!pb::run(job, hooks) && pb::buildState(job.root, false).code == "download", "a file that differs from the index's checksum is refused");
    std::error_code ec;
    fs::rename(fixture / "good.deb", server / "pool" / "python.deb", ec);

    const int before = fetched;
    const bool built = pb::run(job, hooks);
    pb::Status s = pb::buildState(job.root, false);
    check(built && s.state == "done" && s.tools, "tools fetched, unpacked, kit unpacked, build run");
    check(fetched - before == 2, "what was already fetched is not fetched again");
    const fs::path usr = job.root / "tools" / "usr";
    check(fs::is_regular_file(usr / "bin" / "clang-21", ec) && fs::is_symlink(usr / "lib" / "libx.so", ec) &&
              sa_util::readFile(usr / "lib" / "libx.so") == "library" && !fs::exists(usr / "bin" / "other", ec),
          "tools and their links are in place, other files are not");
    check((fs::status(usr / "bin" / "lld", ec).permissions() & fs::perms::owner_exec) != fs::perms::none, "a program stays runnable");
    check(!fs::exists(job.root.parent_path() / "escape", ec) && !fs::exists(usr / "lib" / "out.so", ec), "nothing is written or linked outside");
    check(!fs::exists(job.root / "download", ec), "the downloaded packages are removed");
    check(fs::last_write_time(job.root / "kit" / "kit.json", ec) < fs::file_time_type::clock::now() - std::chrono::hours(24),
          "unpacked files keep their time, so a continued build does not recompile");
    const std::string seen = sa_util::readFile(job.root / "build.log");
    check(seen.find("--libmain " + job.programs + "/libmain.so") != std::string::npos && seen.find("--lld") != std::string::npos &&
              seen.find("PYTHONHOME=" + usr.string()) != std::string::npos,
          "the build gets the app's programs, the linker command and its environment");

    pb::clearWork(job.root);
    s = pb::buildState(job.root, false);
    check(s.state.empty() && s.tools && !fs::exists(job.root / "work", ec), "after the import the work goes, the tools stay");

    // the build files a finished build leaves for the next one
    const fs::path kept = pb::keptFile(job.root);
    auto given = [&](const char *what) { return sa_util::readFile(job.root / "build.log").find(what) != std::string::npos; };
    check(pb::run(job, hooks) && given("--kept ") && given("--keep 3000000000"), "a build is asked to leave its files for the next one, with room to spare");
    check(pb::keptSize(job.root) > 0, "... and they are there");
    sa_util::writeFile(kept.string() + ".part", std::string("half"));
    pb::clearWork(job.root);
    check(pb::keptSize(job.root) > 0 && !fs::exists(kept.string() + ".part", ec) && !fs::exists(job.root / "work", ec),
          "... they outlive the clean-up after the import, a half-written one does not");
    check(pb::run(job, hooks) && given(("--kept " + kept.string()).c_str()), "the next build is given them");
    fs::create_directories(job.root / "work" / "obj", ec);
    sa_util::writeFile(job.root / "work" / "obj" / "u0000.o", std::string("object"));
    check(pb::run(job, hooks) && fs::exists(job.root / "work" / "obj" / "u0000.o", ec),
          "a stopped build goes on with its objects whatever kit the app has: device_pack.py judges each by its content");
    pb::deleteKept(job.root);
    check(!pb::keptSize(job.root) && !fs::exists(job.root / "keep", ec), "deleted: gone");
    check(pb::run(job, hooks) && pb::keptSize(job.root) > 0, "... and the next build leaves them again");
    check(!pb::dropKeptWhenShort(job.root, 0) && !pb::dropKeptWhenShort(job.root, 5000000000ull) && pb::keptSize(job.root) > 0, "enough space, or not known: they stay");
    check(pb::dropKeptWhenShort(job.root, 900000000ull) && !pb::keptSize(job.root) && !pb::dropKeptWhenShort(job.root, 900000000ull),
          "the phone runs full: they go, once");
    std::ofstream(job.root / "status.txt") << "building\ncompile\n3\n10\n\n\n";
    check(pb::buildState(job.root, true).state == "building" && pb::buildState(job.root, true).done == 3, "progress is read");
    check(pb::buildState(job.root, false).state == "stopped", "a build whose service is gone is a stopped one");

    // status.txt: ..., start, last write, compile pace from (units, time)
    auto compiling = [&](int done, int since, int seen) {
        std::ofstream(job.root / "status.txt") << "building\ncompile\n" << done << "\n426\n\n\n1000\n" << seen << "\n10\n" << since << "\n";
    };
    compiling(110, 1400, 1900); // 100 units in 500 s, 316 to go
    s = pb::buildState(job.root, true, 1920);
    check(s.functions == 0 && s.functionsTotal == 0, "a status without function counts still reads");
    check(s.elapsed == 920 && s.left == 316 * 5 - 20, "time spent, and what is left at the pace seen");
    // the player's Pause: time stands still, then goes on without the wait
    pb::markHeld(job.root, true, 1920);
    s = pb::buildState(job.root, true, 1920 + 5000);
    check(s.held && s.state == "building" && s.elapsed == 920 && s.left == -1, "paused: the time does not run");
    s = pb::buildState(job.root, false, 1920 + 5000);
    check(!s.held && s.state == "stopped", "the app ended while paused: a stopped build");
    pb::markHeld(job.root, false, 1920 + 5000);
    s = pb::buildState(job.root, true, 1920 + 5010);
    check(!s.held && s.elapsed == 930 && s.left == -1, "goes on: the pause does not count, the pace is measured anew");
    for (const char *name : {"paused_seconds", "new_pace"})
        fs::remove(job.root / name, ec);
    compiling(30, 1400, 1900);
    check(pb::buildState(job.root, true, 1920).left == -1, "no guess from a handful of units");
    compiling(110, 1880, 1900);
    check(pb::buildState(job.root, true, 1920).left == -1, "no guess from a few seconds");
    compiling(110, 1400, 1900);
    s = pb::buildState(job.root, false, 5000);
    check(s.state == "stopped" && s.code.empty() && s.elapsed == 900 && s.left == -1 && pb::stageIndex(s) == 3,
          "a build the phone closed keeps its place and its time");
    pb::markStopped(job.root);
    check(pb::buildState(job.root, false).code == "user", "Stop is told apart from that");
    std::ofstream(job.root / "stopped_by_limit") << ""; // what BuildService.onTimeout writes
    check(pb::buildState(job.root, false).code == "user", "Stop wins over the time limit");
    fs::remove(job.root / "stopped_by_user", ec);
    s = pb::buildState(job.root, false, 5000);
    check(s.state == "stopped" && s.code == "limit" && s.elapsed == 900 && pb::stageIndex(s) == 3,
          "Android's time limit is told apart and keeps the place and the time");
    check(pb::buildState(job.root, true, 1920).state == "building", "a running service is not a stopped one, marker or not");
    fs::create_directories(job.root / "work", ec);
    std::ofstream(job.root / "work" / "pause") << "";
    s = pb::buildState(job.root, true, 1920);
    check(s.hot && s.left == -1, "while the phone cools there is no guess");
    check(!s.warmOk, "Keep going when warm is off until the player turns it on");
    pb::setWarmOk(job.root, true);
    check(pb::buildState(job.root, true, 1920).warmOk && fs::exists(job.root / "keep_going_warm"), "on: the marker the build service reads");
    pb::setWarmOk(job.root, false);
    check(!pb::buildState(job.root, true, 1920).warmOk, "and off again");

    std::ofstream(fixture / "fail") << "1";
    const bool again = pb::run(job, hooks);
    s = pb::buildState(job.root, false);
    check(!again && s.code == "build" && s.detail == "device_pack: no luck", "a failed build says its last line");
    check(s.stage == "compile" && s.done == 1 && s.total == 2 && pb::stageIndex(s) == 3, "a failed build says where it was");
    check(s.elapsed >= 900 && s.elapsed < 1000, "a continued build adds to the time already spent");
    check(!fs::exists(job.root / "stopped_by_user", ec) && !fs::exists(job.root / "stopped_by_limit", ec),
          "a new run forgets the last Stop and the last time limit");

    // a program of the build killed by SIGILL (a phone without LSE atomics, issues #13 and #15): its own code, not "build"
    fs::remove(fixture / "fail", ec);
    std::ofstream(fixture / "sigill") << "1";
    s = (pb::run(job, hooks), pb::buildState(job.root, false));
    check(s.state == "failed" && s.code == "sigill" && s.detail.find("SIGILL") != std::string::npos,
          "a program killed by SIGILL is told apart from any other failed build");

    // an app that carries the tools: no connection is needed, not even for the index
    fs::remove(fixture / "sigill", ec);
    pb::Job carried = job;
    carried.root = scratch / "carried";
    carried.kit = fixture / "kit-carried.tar";
    offline = true;
    const int requests = fetched + gone;
    const bool alone = pb::run(carried, hooks);
    s = pb::buildState(carried.root, false);
    const fs::path own = carried.root / "tools" / "usr";
    check(alone && s.state == "done" && s.tools && fetched + gone == requests, "tools in the app: built without a connection");
    check(sa_util::readFile(own / "lib" / "libx.so") == "library" && !fs::exists(own / "lib" / "out.so", ec) && !fs::exists(scratch / "escape", ec) &&
              (fs::status(own / "bin" / "clang-21", ec).permissions() & fs::perms::owner_exec) != fs::perms::none,
          "... their links and modes are right, nothing is written outside");
    check(!fs::exists(carried.root / "carried", ec) && !fs::exists(carried.root / "phonetools.tar.xz", ec), "... and the packed copy does not stay");
    carried.root = scratch / "damaged";
    carried.kit = fixture / "kit-damaged.tar";
    check(!pb::run(carried, hooks) && pb::buildState(carried.root, false).code == "network", "a damaged copy is not used: the download is tried");
    offline = false;
    check(pb::run(carried, hooks) && pb::buildState(carried.root, false).tools, "... and takes its place");

    // an app with several games: each has its own folder, the tools are there once
    check(pb::sharedFolder(job.root) == job.root && pb::buildTitle(job.root).empty() && pb::otherRunning(job.root, true).empty(), "one game: one folder, nobody else's build");
    fs::remove_all(job.root, ec);
    pb::Job one = job, two = job;
    one.root = job.root / "one", two.root = job.root / "two";
    check(pb::run(one, hooks) && fs::exists(job.root / "tools" / "ok", ec) && !fs::exists(one.root / "tools", ec), "a title's build: the tools go to the shared folder");
    check(sa_util::readFile(one.root / "build.log").find("--title one") != std::string::npos, "... the runner is told which title");
    const int sofar = fetched;
    const bool both = pb::run(two, hooks);
    check(both && fetched == sofar && pb::buildState(two.root, false).state == "done", "the other title's build fetches nothing");
    check(pb::buildState(one.root, false).state == "done" && fs::exists(pb::packFile(one.root), ec) && fs::exists(pb::packFile(two.root), ec), "... and leaves the first one's pack alone");
    std::ofstream(one.root / "status.txt") << "building\ncompile\n3\n10\n\n\n";
    check(pb::otherRunning(one.root, true) == "two" && pb::otherRunning(two.root, true).empty() && pb::otherRunning(one.root, false).empty(), "which title the service works for");
    check(pb::buildState(one.root, true).state == "stopped", "a build that runs for one title is not the other's");
    pb::markCurrent(one.root);
    check(pb::buildState(one.root, true).state == "building", "... until its own starts");
    pb::clearWork(two.root);
    check(!fs::exists(two.root / "work", ec) && pb::buildState(two.root, false).tools && fs::exists(one.root / "work", ec), "clearing one title keeps the tools and the other's work");

    std::printf("phone_build_check: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
