// [sa] External unpackers for the mod installers (docs/MODS.md "Archives"): for a .7z, a .rar or a .tar the installer asks an
// unpacker that is already installed on this computer: unar, 7zz / 7z / 7za, unrar, bsdtar. Nothing is downloaded and nothing else is run.
//
// Header-only, plain C++17 and the OS (no game, no SDL), used by src/core/mods/mod_install.cpp (the installer of the launcher and of
// the game) and tests/mod_install. tools/mods.py has the same logic in
// Python (tools/mods_parity_check.py keeps them together).
//
// How it runs a tool: the program is looked up by name in PATH (plus the usual install folders) and started with an argument
// vector (posix_spawn / CreateProcess), never through a shell; its stdin is the null device, its output goes to a log file.
// The archive is unpacked into a folder `.sa-ext` inside the (empty) staging folder, so a tool that writes "../x" lands in the
// staging folder and is noticed. After the run the tree is checked: unsafe names refuse the archive, links and special files are
// dropped, files the game never uses (plug-ins, programs, thumbnails) are not kept. While it runs, the folder is watched: a tool that
// writes more than the archive's list says, or fills the disk, is killed.
// listArchive() asks 7-Zip or bsdtar what is in the archive first: the caller checks the names, the sizes and the free space before
// anything is written, and knows the total for a progress bar.
// Android and iOS: no tool is run, the message says what to do on a computer.
#pragma once

#include <algorithm>
#include "util/file_io.h" // treeBytes
#include "util/env.h" // environment switches: the one parser (docs/HELPERS.md)
#include "util/str.h" // lower: the shared string helpers
#include "util/u8path.h" // u8 / pathOf: a path as UTF-8 text and back
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "core/mods/mod_limits.h" // SA_MODEXT_RUNS: 0 on a phone

#if SA_MODEXT_RUNS
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
extern char **environ;
#endif
#endif

namespace core::modext
{
    namespace fs = std::filesystem;

    constexpr uint64_t kUnlisted = ~0ull; // nothing could say what the archive unpacks to: only the free space counts

    struct Tool
    {
        std::string name; // "unar", "7zz" ...
        fs::path path;
    };

    // ---- messages ----
    // The error extract() gives when every unpacker found failed on the archive; the launcher keeps such an item in the inbox.
    inline const char *allFailedText() { return "no unpacker on this computer could open it"; }
    inline bool isAllFailedError(const std::string &err) { return err.find(allFailedText()) != std::string::npos; }

    // ---- finding the tools ----
    namespace detail
    {
        inline bool isExecutableFile(const fs::path &p)
        {
            std::error_code ec;
            if (!fs::is_regular_file(p, ec))
                return false;
#if SA_MODEXT_RUNS && !defined(_WIN32)
            return access(p.c_str(), X_OK) == 0;
#else
            return true;
#endif
        }
        inline std::vector<fs::path> searchDirs()
        {
            std::vector<fs::path> dirs;
#if defined(_WIN32)
            const char sep = ';';
#else
            const char sep = ':';
#endif
            if (const char *path = sa_env::rawValue("PATH"))
            {
                const std::string s = path;
                size_t a = 0;
                while (a <= s.size())
                {
                    size_t b = s.find(sep, a);
                    if (b == std::string::npos)
                        b = s.size();
                    if (b > a)
                        dirs.emplace_back(s.substr(a, b - a));
                    a = b + 1;
                }
            }
#if defined(_WIN32)
            for (const char *v : {"ProgramFiles", "ProgramFiles(x86)", "ProgramW6432"})
                if (const char *pf = sa_env::rawValue(v))
                {
                    dirs.emplace_back(fs::path(pf) / "7-Zip");
                    dirs.emplace_back(fs::path(pf) / "WinRAR");
                }
#else
            // a program started from the desktop often has a short PATH (no Homebrew)
            for (const char *d : {"/opt/homebrew/bin", "/usr/local/bin", "/usr/bin", "/bin", "/snap/bin"})
                dirs.emplace_back(d);
#endif
            return dirs;
        }
        // names to look for, best first
        inline std::vector<std::string> toolNames()
        {
            std::vector<std::string> n = {"unar", "7zz", "7z", "7za", "unrar", "bsdtar"};
#if defined(_WIN32) || defined(__APPLE__) || defined(__FreeBSD__)
            n.push_back("tar"); // Windows 10+, macOS and FreeBSD ship bsdtar under this name
#endif
            return n;
        }
        inline std::string tailOfLog(const fs::path &log)
        {
            std::ifstream in(log, std::ios::binary);
            std::string line, last;
            while (std::getline(in, line))
            {
                while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
                    line.pop_back();
                std::string clean;
                for (unsigned char c : line)
                    if (c >= 0x20 && c < 0x7F)
                        clean += static_cast<char>(c);
                if (clean.size() > 3)
                    last = clean;
            }
            if (last.size() > 160)
                last.resize(160);
            return last;
        }
    }

    // The unpackers found on this computer, best first (empty on Android / iOS).
    inline std::vector<Tool> findTools()
    {
        std::vector<Tool> found;
#if SA_MODEXT_RUNS
        if (sa_env::off("SA_MODS_EXTERNAL"))
            return found;
        const std::vector<fs::path> dirs = detail::searchDirs();
        for (const std::string &name : detail::toolNames())
        {
            std::vector<fs::path> where = dirs;
#if defined(_WIN32) // only the system's own tar reads a .7z (a GNU tar of Git or MSYS may come first in PATH)
            if (const char *root = name == "tar" ? sa_env::rawValue("SystemRoot") : nullptr)
                where = {fs::path(root) / "System32"};
#endif
            for (const fs::path &d : where)
            {
#if defined(_WIN32)
                const fs::path p = d / (name + ".exe");
#else
                const fs::path p = d / name;
#endif
                if (detail::isExecutableFile(p))
                {
                    found.push_back({name, p});
                    break;
                }
            }
        }
#endif
        return found;
    }

    // The argument vector (argv[0] included) that unpacks `archive` into `out`. Never goes through a shell.
    inline std::vector<std::string> argvFor(const Tool &t, const fs::path &archive, const fs::path &out)
    {
        const std::string a = sa_util::u8(archive), o = sa_util::u8(out);
        std::vector<std::string> v = {sa_util::u8(t.path)};
        if (t.name == "unar")
            v.insert(v.end(), {"-q", "-D", "-f", "-o", o, a});
        else if (t.name == "unrar")
            v.insert(v.end(), {"x", "-y", "-o+", "-idq", "-p-", a, o + "/"});
        else if (t.name == "bsdtar" || t.name == "tar")
            v.insert(v.end(), {"-x", "-f", a, "-C", o});
        else // 7zz / 7z / 7za / 7zr
            v.insert(v.end(), {"x", "-y", "-bso0", "-bsp0", "-aoa", "-o" + o, "--", a});
        return v;
    }

    // The argument vector that lists `archive` with sizes; empty for a tool that is not asked.
    inline std::vector<std::string> listArgvFor(const Tool &t, const fs::path &archive)
    {
        if (t.name == "7zz" || t.name == "7z" || t.name == "7za")
            return {sa_util::u8(t.path), "l", "-slt", "-ba", "-sccUTF-8", "--", sa_util::u8(archive)};
        if (t.name == "bsdtar" || t.name == "tar")
            return {sa_util::u8(t.path), "-t", "-v", "-f", sa_util::u8(archive)};
        return {};
    }

    struct Listed
    {
        std::string rel;
        uint64_t bytes = 0;
        bool link = false;
    };
    // A tool's listing as files (folders are left out); false when a line is not understood (tools/mods.py parse_listing).
    inline bool parseListing(const std::string &tool, std::istream &in, std::vector<Listed> &out)
    {
        auto number = [](const std::string &t) { return !t.empty() && t.find_first_not_of("0123456789") == std::string::npos ? std::strtoull(t.c_str(), nullptr, 10) : 0ull; };
        std::string line;
        if (tool == "bsdtar" || tool == "tar")
        { // "-rw-r--r--  0 0      0        1234 Dec 12 10:10 name"
            while (std::getline(in, line))
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                std::vector<std::string> word;
                size_t at = 0;
                while (word.size() < 8 && at < line.size())
                {
                    const size_t from = line.find_first_not_of(' ', at);
                    at = from == std::string::npos ? line.size() : std::min(line.find(' ', from), line.size());
                    if (from != std::string::npos)
                        word.push_back(line.substr(from, at - from));
                }
                if (word.size() < 8 || at + 1 >= line.size() || word[4].find_first_not_of("0123456789") != std::string::npos)
                    return false;
                if (word[0][0] != 'd')
                    out.push_back({line.substr(at + 1), number(word[4]), word[0][0] != '-'});
            }
            return !out.empty();
        }
        std::map<std::string, std::string> entry; // 7-Zip: "Key = value" lines, an empty line after each entry
        for (bool more = true; more;)
        {
            more = static_cast<bool>(std::getline(in, line));
            if (!more)
                line.clear();
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (const size_t eq = line.find(" ="); eq != std::string::npos)
                entry[line.substr(0, eq)] = eq + 3 <= line.size() ? line.substr(eq + 3) : std::string();
            else if (line.empty() && !entry.empty())
            {
                const std::string flags = entry["Attributes"];
                if (entry["Path"].empty())
                    return false;
                if (flags.rfind("D", 0) != 0 && entry["Folder"] != "+")
                    out.push_back({entry["Path"], number(entry["Size"]),
                                   flags.find(" l") != std::string::npos || !entry["Symbolic Link"].empty() || !entry["Hard Link"].empty()});
                entry.clear();
            }
        }
        return !out.empty();
    }

    // ---- checks of the unpacked tree ----
    // Why a running tool has to stop: more in `watch` than `most` bytes, or the disk runs out. "" = go on.
    inline std::string tooMuch(const fs::path &watch, uint64_t most)
    {
        const uint64_t bytes = sa_util::treeBytes(watch);
        if (bytes > most)
            return "the archive unpacks to more than it says (" + modinstall::gbText(most) + "): refused";
        return modinstall::diskRunsOut(bytes, watch) ? modinstall::diskFilledText() : std::string();
    }

    // What the installer decides about one unpacked file (`rel` has '/', is the path inside the archive): "" = keep it, a reason = drop it
    // and count it.
    using Judge = std::function<std::string(const std::string &rel)>;
    // `safe(name, out)`: the installer's own path check (false = unsafe name).
    using PathCheck = std::function<bool(const std::string &name, std::string &out)>;

    // Validates the tree `root` (what a tool unpacked) and moves it into `dest`.
    // Returns "" or the reason the archive is refused. `dropped(reason)` is called once per file that is not kept.
    inline std::string validateAndMove(const fs::path &root, const fs::path &dest, uint64_t most, const PathCheck &safe, const Judge &judge,
                                       const std::function<void(const std::string &)> &dropped)
    {
        std::error_code ec;
        uint64_t total = 0;
        std::vector<fs::path> remove;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
        {
            std::error_code e2;
            const fs::file_status st = it->symlink_status(e2);
            const std::string rel = sa_util::u8Generic(fs::relative(it->path(), root, e2));
            std::string clean;
            if (e2 || !safe(rel, clean) || clean != rel)
                return "unsafe path in the archive (" + rel.substr(0, 60) + "): refused";
            if (st.type() == fs::file_type::directory)
                continue;
            if (st.type() != fs::file_type::regular)
            {
                remove.push_back(it->path()); // symbolic links, devices, sockets: never kept
                continue;
            }
            total += static_cast<uint64_t>(it->file_size(e2));
            if (total > most)
                return "the archive unpacks to more than it says (" + modinstall::gbText(most) + "): refused";
            if (const std::string why = judge(rel); !why.empty())
            {
                dropped(why);
                remove.push_back(it->path());
            }
        }
        if (ec)
            return "cannot read the unpacked files: " + ec.message();
        for (const fs::path &p : remove)
            fs::remove(p, ec);
        // one rename per top-level entry
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        {
            std::error_code e3;
            fs::rename(it->path(), dest / it->path().filename(), e3);
            if (e3)
                return "cannot move the unpacked files: " + e3.message();
        }
        return {};
    }

    // ---- running a tool ----
    struct Outcome
    {
        bool noTool = false;   // nothing usable on this computer
        std::string tool;      // the one that did the work
        std::string error;     // "" = unpacked and checked
        std::vector<std::string> tried; // "unar: <last line it said>" for the ones that failed
    };

    // 0 = finished OK, 1 = failed, 2 = killed (it writes too much, or cancelled). `why` for 2.
    inline int run(const std::vector<std::string> &argv, const fs::path &log, const fs::path &watch, uint64_t most,
                   const std::function<bool()> &cancelled, std::string &why)
    {
#if !SA_MODEXT_RUNS
        (void)argv; (void)log; (void)watch; (void)most; (void)cancelled; (void)why;
        return 1;
#elif defined(_WIN32)
        auto quote = [](const std::string &s) {
            std::string out = "\"";
            size_t bs = 0;
            for (char c : s)
            {
                if (c == '\\')
                    ++bs;
                else if (c == '"')
                {
                    out.append(bs * 2 + 1, '\\');
                    out += '"';
                    bs = 0;
                }
                else
                {
                    out.append(bs, '\\');
                    bs = 0;
                    out += c;
                }
            }
            out.append(bs * 2, '\\');
            return out + "\"";
        };
        auto wide = [](const std::string &s) {
            const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
            std::wstring w(static_cast<size_t>(n > 0 ? n : 1), L'\0');
            if (n > 0)
                MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
            if (!w.empty() && w.back() == L'\0')
                w.pop_back();
            return w;
        };
        std::string cmd;
        for (const std::string &a : argv)
            cmd += (cmd.empty() ? "" : " ") + quote(a);
        std::wstring wcmd = wide(cmd);
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        HANDLE hlog = CreateFileW(log.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        HANDLE hnul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = hnul;
        si.hStdOutput = hlog;
        si.hStdError = hlog;
        PROCESS_INFORMATION pi{};
        const BOOL ok = CreateProcessW(sa_util::pathOf(argv[0]).wstring().c_str(), wcmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        if (hlog != INVALID_HANDLE_VALUE)
            CloseHandle(hlog);
        if (hnul != INVALID_HANDLE_VALUE)
            CloseHandle(hnul);
        if (!ok)
            return 1;
        int result = -1;
        auto last = std::chrono::steady_clock::now();
        while (result < 0)
        {
            if (WaitForSingleObject(pi.hProcess, 200) == WAIT_OBJECT_0)
            {
                DWORD code = 1;
                GetExitCodeProcess(pi.hProcess, &code);
                result = code == 0 ? 0 : 1;
                break;
            }
            if (cancelled && cancelled())
                why = "cancelled";
            else if (std::chrono::steady_clock::now() - last > std::chrono::seconds(1))
            {
                last = std::chrono::steady_clock::now();
                if (!watch.empty())
                    why = tooMuch(watch, most);
            }
            if (!why.empty())
            {
                TerminateProcess(pi.hProcess, 1);
                WaitForSingleObject(pi.hProcess, 5000);
                result = 2;
            }
        }
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return result;
#else
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
        posix_spawn_file_actions_addopen(&fa, 1, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        posix_spawn_file_actions_adddup2(&fa, 1, 2);
        std::vector<char *> args;
        std::vector<std::string> copy = argv;
        for (std::string &s : copy)
            args.push_back(s.data());
        args.push_back(nullptr);
        // names with accents need a UTF-8 locale (an app started from the desktop has none)
#if defined(__APPLE__)
        static char locale[] = "LC_ALL=en_US.UTF-8";
#else
        static char locale[] = "LC_ALL=C.UTF-8";
#endif
        std::vector<char *> env = {locale};
        for (char **e = environ; e && *e; ++e)
            if (std::strncmp(*e, "LC_ALL=", 7) != 0)
                env.push_back(*e);
        env.push_back(nullptr);
        pid_t pid = 0;
        const int rc = posix_spawn(&pid, argv[0].c_str(), &fa, nullptr, args.data(), env.data());
        posix_spawn_file_actions_destroy(&fa);
        if (rc != 0)
            return 1;
        int result = -1;
        auto last = std::chrono::steady_clock::now();
        while (result < 0)
        {
            int status = 0;
            const pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid)
            {
                result = WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : 1;
                break;
            }
            if (w < 0)
            {
                result = 1;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (cancelled && cancelled())
                why = "cancelled";
            else if (std::chrono::steady_clock::now() - last > std::chrono::seconds(1))
            {
                last = std::chrono::steady_clock::now();
                if (!watch.empty())
                    why = tooMuch(watch, most);
            }
            if (!why.empty())
            {
                kill(pid, SIGKILL);
                waitpid(pid, &status, 0);
                result = 2;
            }
        }
        return result;
#endif
    }

    // What is in a .7z / .rar, by the first installed tool that can list it; false: none can (always so on a phone).
    // `scratch`: an existing folder for the tool's output (the install's own; else the system's temp folder).
    inline bool listArchive(const fs::path &archive, std::vector<Listed> &files, const fs::path &scratch = {})
    {
        files.clear();
        std::error_code ec;
        const fs::path log = (scratch.empty() ? fs::temp_directory_path(ec) : scratch) / ("sa-list-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".txt");
        for (const Tool &t : ec ? std::vector<Tool>() : findTools())
        {
            const std::vector<std::string> argv = listArgvFor(t, archive);
            if (argv.empty())
                continue;
            const auto start = std::chrono::steady_clock::now();
            std::string why;
            const int rc = run(argv, log, {}, kUnlisted, [&] { return std::chrono::steady_clock::now() - start > std::chrono::seconds(120); }, why);
            std::ifstream in(log, std::ios::binary);
            files.clear();
            const bool ok = rc == 0 && parseListing(t.name, in, files);
            in.close();
            fs::remove(log, ec);
            if (ok)
                return true;
        }
        files.clear();
        return false;
    }

    // Unpacks `archive` into the empty folder `dest` with the first tool that works, then checks the tree (see the top of this
    // file). `log` is a scratch file the tools' output goes to (outside `dest`; removed at the end). Blocking.
    // `most`: the bytes its list says (kUnlisted: nothing here can list it).
    inline Outcome extract(const fs::path &archive, const fs::path &dest, uint64_t most, const PathCheck &safe, const Judge &judge,
                           const std::function<void(const std::string &)> &dropped, const std::function<bool()> &cancelled = {})
    {
        Outcome out;
        std::vector<Tool> tools = findTools();
        const std::string kind = sa_util::lower(sa_util::u8(archive.extension()));
        if (kind == ".7z") // 7-Zip and bsdtar first; unar is for .rar
            std::stable_partition(tools.begin(), tools.end(), [](const Tool &t) { return t.name != "unar"; });
        else if (kind != ".rar") // a .tar.gz: 7-Zip would only take the .tar out of it
            std::stable_partition(tools.begin(), tools.end(), [](const Tool &t) { return t.name == "bsdtar" || t.name == "tar"; });
        if (tools.empty())
        {
            out.noTool = true;
            return out;
        }
        std::error_code ec;
        if (most == kUnlisted) // nothing here says what it unpacks to: at least its own size must fit
        {
            const uint64_t size = fs::file_size(archive, ec);
            out.error = modinstall::spaceProblem(ec ? 0 : size, dest);
            if (!out.error.empty())
                return out;
        }
        const fs::path work = dest / ".sa-ext";
        const fs::path log = dest.parent_path() / sa_util::pathOf(sa_util::u8(dest.filename()) + ".extract.log");
        for (const Tool &t : tools)
        {
            fs::remove_all(work, ec);
            fs::create_directories(work, ec);
            if (ec)
            {
                out.error = "cannot write to the staging folder: " + ec.message();
                break;
            }
            std::string why;
            const int rc = run(argvFor(t, archive, work), log, work, most, cancelled, why);
            if (rc == 2)
            {
                out.tool = t.name;
                out.error = why;
                break;
            }
            if (rc != 0 && modinstall::diskIsFull(dest)) // asked now: what it wrote is deleted before the next tool tries
            {
                out.tool = t.name;
                out.error = modinstall::diskFilledText();
                break;
            }
            // anything the tool put next to the work folder (a "../" name) refuses the archive
            bool escaped = false;
            for (fs::directory_iterator it(dest, ec), end; !ec && it != end; it.increment(ec))
                if (it->path().filename() != ".sa-ext")
                    escaped = true;
            if (escaped)
            {
                out.tool = t.name;
                out.error = "unsafe path in the archive (a file outside the unpacking folder): refused";
                break;
            }
            std::error_code e2;
            const bool empty = fs::is_empty(work, e2);
            if (rc != 0 || empty)
            {
                std::string say = detail::tailOfLog(log);
                if (rc == 0 && empty)
                    say = "it unpacked nothing";
                out.tried.push_back(t.name + ": " + (say.empty() ? "failed" : say));
                continue;
            }
            const std::string bad = validateAndMove(work, dest, most, safe, judge, dropped);
            out.tool = t.name;
            out.error = bad;
            fs::remove_all(work, ec);
            fs::remove(log, ec);
            return out;
        }
        fs::remove_all(work, ec);
        fs::remove(log, ec);
        if (out.error.empty() && !out.tried.empty())
        {
            std::string all;
            for (const std::string &s : out.tried)
                all += (all.empty() ? "" : "; ") + s;
            out.error = std::string(allFailedText()) + " (" + all + "). It may be damaged or password protected";
        }
        return out;
    }
}
