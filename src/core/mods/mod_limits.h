// [sa] The one size rule of the mod installers (docs/MODS.md "Size limits") and the copy of a folder that can be gigabytes: what fits on
// the disk is installed, on a computer, a phone and a tablet alike. No limit on the number of files, on one file, on an .img or on the
// whole. What an archive says it unpacks to is checked against the free space before a byte is written, and no file gets more bytes than
// it says; an archive that cannot be listed is watched while it is unpacked. tools/mods.py has the same rule. Header-only, standard C++
// and the OS. What the game can load is another matter (sa_mods.cpp): a file it cannot is installed and named in the mod's report.
#pragma once

#include "util/env.h" // environment switches: the one parser (docs/HELPERS.md)
#include "util/u8path.h" // u8 / pathOf: a path as UTF-8 text and back

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

#if defined(__APPLE__)
#include <sys/clonefile.h>
#endif
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#ifndef SA_MODEXT_RUNS // (a test may define it as 0 to check the phone behaviour on a computer)
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
#define SA_MODEXT_RUNS 0
#else
#define SA_MODEXT_RUNS 1
#endif
#endif

namespace core::modinstall
{
    constexpr uint64_t kBig = 256ull << 20;          // from here on a copy leaves kDiskReserve free
    constexpr uint64_t kDiskReserve = 1024ull << 20;
    constexpr uint64_t diskReserve(uint64_t need) { return need >= kBig ? kDiskReserve : (16ull << 20); }

    // "8.5 GB", "340 MB"
    inline std::string gbText(uint64_t bytes)
    {
        char t[32];
        if (bytes >= (1000ull << 20))
            std::snprintf(t, sizeof(t), "%.1f GB", double(bytes) / double(1ull << 30));
        else
            std::snprintf(t, sizeof(t), "%llu MB", static_cast<unsigned long long>((bytes + (1ull << 20) - 1) >> 20));
        return t;
    }

    // Free space where `where` is (or will be). SA_MODS_FREE_BYTES=N pretends there are N (the tests' full disk).
    inline uint64_t freeBytesAt(const std::filesystem::path &where)
    {
        if (const char *fake = sa_env::nonEmpty("SA_MODS_FREE_BYTES"); fake && std::isdigit(static_cast<unsigned char>(*fake)))
            return std::strtoull(fake, nullptr, 10);
        std::error_code ec;
        std::filesystem::path probe = where;
        while (!probe.empty() && !std::filesystem::exists(probe, ec) && probe.has_parent_path() && probe.parent_path() != probe)
            probe = probe.parent_path();
        const std::filesystem::space_info si = std::filesystem::space(probe.empty() ? std::filesystem::path(".") : probe, ec);
        if (!ec && si.available > si.capacity)
            return 0; // a full HFS+ disk answers with a number below zero
        return ec ? ~0ull : si.available; // unknown: do not refuse
    }
    inline std::string noSpace(uint64_t need, uint64_t freeNow)
    {
        return "not enough disk space: it needs " + gbText(need) + " (and " + gbText(diskReserve(need)) + " to spare), " + gbText(freeNow) +
               " is free. Free some space and press Try again.";
    }
    inline bool enoughSpace(uint64_t need, uint64_t freeNow) { return freeNow >= need + diskReserve(need); }
    // "" when `need` bytes fit at `where`, else noSpace()
    inline std::string spaceProblem(uint64_t need, const std::filesystem::path &where)
    {
        const uint64_t freeNow = freeBytesAt(where);
        return enoughSpace(need, freeNow) ? std::string() : noSpace(need, freeNow);
    }
    // the disk filled up in the middle (another program took the space, or the archive did not say how much it is)
    inline bool diskIsFull(const std::filesystem::path &where) { return freeBytesAt(where) < (64ull << 20); }
    // ... and before it is full, for an archive that did not say: `written` bytes are there, the reserve for them has to stay free
    inline bool diskRunsOut(uint64_t written, const std::filesystem::path &where) { return freeBytesAt(where) < diskReserve(written); }
    inline const char *diskFilledText() { return "not enough disk space: the disk filled up while it was unpacked. Free some space and press Try again."; }

    // Copies the files of one folder, `total` bytes in all. Where the file system can share a file's blocks (APFS) a copy takes no
    // space; else the free space is checked before the first real copy, so a full disk is said at once instead of after 6 GB.
    class FolderCopy
    {
    public:
        explicit FolderCopy(uint64_t total) : m_left(total) {}
        // "" or an error
        std::string copy(const std::filesystem::path &from, const std::filesystem::path &to, uint64_t bytes)
        {
            std::error_code ec;
#if defined(__APPLE__)
            if (bytes >= (16ull << 20) && ::clonefile(from.c_str(), to.c_str(), 0) == 0)
            {
                m_left -= bytes < m_left ? bytes : m_left;
                return {};
            }
#endif
            if (!m_checked && m_left > kBig)
            {
                m_checked = true;
                const std::filesystem::space_info s = std::filesystem::space(to.parent_path(), ec);
                if (!ec && s.available < m_left + kDiskReserve)
                    return "not enough disk space: it needs " + gbText(m_left + kDiskReserve) + ", " + gbText(s.available) + " is free";
                ec.clear();
            }
            std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec);
            m_left -= bytes < m_left ? bytes : m_left;
            return ec ? "cannot copy " + sa_util::u8(from.filename()) + ": " + ec.message() : std::string();
        }

    private:
        uint64_t m_left;
        bool m_checked = false;
    };
}
