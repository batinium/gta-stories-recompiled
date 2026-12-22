// [sa] See report_parts.h.
#include "debug/report_parts.h"

#include "util/env.h"
#include "util/u8path.h"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__FreeBSD__)
#include <sys/types.h>
#include <sys/user.h> // kinfo_file
#endif
extern char **environ;
#endif

namespace fs = std::filesystem;

namespace sa_debug::report
{
    namespace
    {
        using sa_util::u8; // path as UTF-8 text (util/u8path.h)

        constexpr size_t kRingLines = 200;
        std::mutex g_logMutex;
        std::deque<std::string> g_logLines;
        std::string g_logPartial;
        std::string g_logFile;      // stderr is this regular file: its tail is read when asked for
        const char *g_logHow = "none";

#if defined(__APPLE__) || defined(__FreeBSD__) || (defined(__linux__) && !defined(__ANDROID__))
        int g_logFd = -1; // the original stderr

        void logAppend(const char *data, size_t n)
        {
            std::lock_guard<std::mutex> lock(g_logMutex);
            for (size_t i = 0; i < n; ++i)
            {
                if (data[i] == '\n')
                {
                    g_logLines.push_back(std::move(g_logPartial));
                    g_logPartial.clear();
                    if (g_logLines.size() > kRingLines)
                        g_logLines.pop_front();
                }
                else if (g_logPartial.size() < 4096)
                    g_logPartial += data[i];
            }
        }

        // the replacement stderr's write: straight through to the terminal (no buffering, so nothing is lost at a crash),
        // then the ring
        long long passWrite(const char *data, size_t n)
        {
            size_t done = 0;
            while (done < n)
            {
                const ssize_t w = ::write(g_logFd, data + done, n - done);
                if (w <= 0)
                    break;
                done += static_cast<size_t>(w);
            }
            logAppend(data, n);
            return static_cast<long long>(n);
        }
#if defined(__APPLE__) || defined(__FreeBSD__)
        int ringWrite(void *, const char *data, int n) { return static_cast<int>(passWrite(data, static_cast<size_t>(n))); }
#else
        ssize_t ringWrite(void *, const char *data, size_t n) { return static_cast<ssize_t>(passWrite(data, n)); }
#endif
#endif

        // stderr's path when it is a regular file
        std::string stderrFile()
        {
#if defined(_WIN32)
            HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
            if (!h || h == INVALID_HANDLE_VALUE || GetFileType(h) != FILE_TYPE_DISK)
                return {};
            wchar_t path[1024];
            const DWORD n = GetFinalPathNameByHandleW(h, path, 1024, FILE_NAME_NORMALIZED);
            if (n == 0 || n >= 1024)
                return {};
            std::wstring w(path, n);
            if (w.rfind(L"\\\\?\\", 0) == 0)
                w = w.substr(4);
            return u8(fs::path(w));
#else
            struct stat st{};
            if (fstat(2, &st) != 0 || !S_ISREG(st.st_mode))
                return {};
#if defined(__APPLE__)
            char path[PATH_MAX] = {};
            if (fcntl(2, F_GETPATH, path) == 0)
                return path;
            return {};
#elif defined(__FreeBSD__)
            struct kinfo_file kf{};
            kf.kf_structsize = sizeof(kf);
            if (fcntl(2, F_KINFO, &kf) == 0)
                return kf.kf_path;
            return {};
#else
            std::error_code ec;
            const fs::path p = fs::read_symlink("/proc/self/fd/2", ec);
            return ec ? std::string() : p.string();
#endif
#endif
        }
    }

    std::vector<std::string> logTail(size_t count)
    {
        std::vector<std::string> out;
        if (!g_logFile.empty())
        {
            std::ifstream in(fs::u8path(g_logFile), std::ios::binary);
            if (!in)
                return out;
            in.seekg(0, std::ios::end);
            const std::streamoff size = in.tellg();
            const std::streamoff from = std::max<std::streamoff>(0, size - (256 << 10));
            in.seekg(from);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            size_t start = 0;
            if (from > 0)
                start = text.find('\n') == std::string::npos ? 0 : text.find('\n') + 1; // a cut first line
            std::deque<std::string> lines;
            for (size_t i = start; i < text.size();)
            {
                const size_t e = text.find('\n', i);
                lines.push_back(text.substr(i, (e == std::string::npos ? text.size() : e) - i));
                if (lines.size() > count)
                    lines.pop_front();
                i = e == std::string::npos ? text.size() : e + 1;
            }
            out.assign(lines.begin(), lines.end());
            return out;
        }
        std::lock_guard<std::mutex> lock(g_logMutex);
        out.assign(g_logLines.begin(), g_logLines.end());
        if (!g_logPartial.empty())
            out.push_back(g_logPartial);
        if (out.size() > count)
            out.erase(out.begin(), out.end() - static_cast<std::ptrdiff_t>(count));
        return out;
    }

    void installLogTail(const char *noRing)
    {
        g_logFile = stderrFile();
        if (!g_logFile.empty())
            return;
        if (noRing)
        {
            g_logHow = noRing;
            return;
        }
#if defined(__APPLE__) || defined(__FreeBSD__) || (defined(__linux__) && !defined(__ANDROID__))
        // stderr through a line ring on its way to the terminal, written through unbuffered (nothing held back at a crash).
        // std::cerr keeps its own handle to the terminal and is not in the ring.
        g_logFd = dup(2);
        if (g_logFd < 0)
            return;
#if defined(__APPLE__) || defined(__FreeBSD__)
        FILE *f = funopen(nullptr, nullptr, ringWrite, nullptr, nullptr);
#else
        cookie_io_functions_t io{};
        io.write = ringWrite;
        FILE *f = fopencookie(nullptr, "w", io);
#endif
        if (!f)
            return;
        setvbuf(f, nullptr, _IONBF, 0);
        std::fflush(stderr);
        stderr = f;
        g_logHow = "ring of the terminal's stderr";
#else
        g_logHow = "not captured (stderr is not a file)";
#endif
    }

    std::string logSource() { return g_logFile.empty() ? g_logHow : g_logFile; }

    std::string environmentText(std::initializer_list<const char *> prefixes)
    {
        std::vector<std::string> vars;
#if defined(_WIN32)
        char **env = _environ;
#else
        char **env = environ;
#endif
        for (char **e = env; e && *e; ++e)
            if (std::any_of(prefixes.begin(), prefixes.end(), [&](const char *p) { return std::strncmp(*e, p, std::strlen(p)) == 0; }))
                vars.push_back(sa_env::forReport(*e));
        std::sort(vars.begin(), vars.end());
        std::string s;
        for (const std::string &v : vars)
            s += "  " + v + "\n";
        return s.empty() ? "  (none)\n" : s;
    }
}
