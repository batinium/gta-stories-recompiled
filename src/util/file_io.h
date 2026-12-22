// [sa] Whole-file reads and writes the game, the launcher and the headless tests share (header-only, standard C++). ONE copy here
// instead of one per file (docs/HELPERS.md); launcher/core/files.h forwards to it.
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#if defined(__ANDROID__)
#include <cstdlib>
#include <unistd.h>
#endif

#include "u8path.h" // pathOf (same folder: includers need no -I src)

namespace sa_util
{
    // root / name, else root / "name-2", "name-3" ...: the first that does not exist yet and that `taken` (when given)
    // does not refuse; name is UTF-8 (a new folder for a mod / an install)
    inline std::filesystem::path uniqueDir(const std::filesystem::path &root, const std::string &name,
                                           const std::function<bool(const std::filesystem::path &)> &taken = nullptr)
    {
        std::error_code ec;
        std::filesystem::path p = root / pathOf(name);
        for (int i = 2; std::filesystem::exists(p, ec) || (taken && taken(p)); ++i)
            p = root / pathOf(name + "-" + std::to_string(i));
        return p;
    }

    // "size@time" of a regular file, "-" when there is none: two stamps differ when the file changed (a poll for an edit)
    inline std::string statStamp(const std::filesystem::path &p)
    {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(p, ec))
            return "-";
        return std::to_string(static_cast<long long>(std::filesystem::file_size(p, ec))) + "@" +
               std::to_string(static_cast<long long>(std::filesystem::last_write_time(p, ec).time_since_epoch().count()));
    }

    // the bytes of a file, or of the regular files below a folder (links not followed)
    inline uint64_t treeBytes(const std::filesystem::path &path)
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (fs::is_regular_file(path, ec))
            return static_cast<uint64_t>(fs::file_size(path, ec));
        uint64_t bytes = 0;
        for (fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
        {
            std::error_code e2;
            if (it->symlink_status(e2).type() == fs::file_type::regular && !e2)
                bytes += static_cast<uint64_t>(it->file_size(e2));
        }
        return bytes;
    }

    // The file opened for reading as bytes. [android] A document the player picked is /proc/self/fd/N, and Android refuses to open
    // that path again for a file the app only has a handle to (anything in Downloads): the handle itself is read, duplicated and
    // from its start (src/disc/iso_image.cpp maps it the same way).
    inline std::ifstream openRead(const std::filesystem::path &path)
    {
#if defined(__ANDROID__)
        constexpr const char *kFd = "/proc/self/fd/";
        if (const std::string p = path.string(); p.rfind(kFd, 0) == 0)
            if (const int fd = ::dup(std::atoi(p.c_str() + std::char_traits<char>::length(kFd))); fd >= 0)
            {
                ::lseek(fd, 0, SEEK_SET);
                std::ifstream in;
                in.__open(fd, std::ios::in | std::ios::binary); // the NDK's libc++: a stream over an open descriptor, which it closes
                return in;
            }
#endif
        return std::ifstream(path, std::ios::binary);
    }

    // the whole file as bytes; "" when it can't be read
    inline std::string readFile(const std::filesystem::path &path)
    {
        // Linux opens a folder like a file and the first read throws (the .git folder of a clone, issue 38)
        if (std::error_code ec; std::filesystem::is_directory(path, ec))
            return {};
        std::ifstream in = openRead(path);
        return std::string(std::istreambuf_iterator<char>(in), {});
    }

    // the whole file into `out` as bytes; false (out untouched) when it can't be opened
    inline bool readFile(const std::filesystem::path &path, std::string &out)
    {
        if (std::error_code ec; std::filesystem::is_directory(path, ec))
            return false;
        std::ifstream in = openRead(path);
        if (!in)
            return false;
        out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return true;
    }

    // the whole file as a byte vector; empty when it can't be read
    inline std::vector<uint8_t> readBytes(const std::filesystem::path &path)
    {
        if (std::error_code ec; std::filesystem::is_directory(path, ec))
            return {};
        std::ifstream in = openRead(path);
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
    }

    // `n` bytes at `data` as the whole of `path` (truncated, written in place: not atomic, see writeFileAtomic); the
    // parent folders are made when missing. false when the file can't be opened or written.
    inline bool writeFile(const std::filesystem::path &path, const void *data, size_t n)
    {
        std::error_code ec;
        if (path.has_parent_path())
            std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        if (n && !out.write(static_cast<const char *>(data), static_cast<std::streamsize>(n)))
            return false;
        out.close();
        return static_cast<bool>(out);
    }
    inline bool writeFile(const std::filesystem::path &path, const std::string &bytes) { return writeFile(path, bytes.data(), bytes.size()); }
    inline bool writeFile(const std::filesystem::path &path, const std::vector<uint8_t> &bytes) { return writeFile(path, bytes.data(), bytes.size()); }

    // the file's last `limit` bytes (all of it when smaller): the end of a log is what matters; "" when it can't be read
    inline std::string readTail(const std::filesystem::path &path, size_t limit)
    {
        std::ifstream in = openRead(path);
        if (!in)
            return {};
        std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (s.size() > limit)
            s.erase(0, s.size() - limit);
        return s;
    }

    // `bytes` as the whole of `path`, through a temporary file in the same folder renamed over it (a crash leaves the old
    // file or the new one, never half of one); the folder is made when missing. false (the old file untouched) on a failure.
    inline bool writeFileAtomic(const std::filesystem::path &path, const std::string &bytes)
    {
        std::error_code ec;
        if (path.has_parent_path())
            std::filesystem::create_directories(path.parent_path(), ec);
        std::filesystem::path tmp = path;
        tmp += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        bool ok;
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            out.flush();
            ok = static_cast<bool>(out);
        }
        if (ok)
        {
            std::filesystem::rename(tmp, path, ec);
            ok = !ec;
        }
        if (!ok)
            std::filesystem::remove(tmp, ec);
        return ok;
    }
}
