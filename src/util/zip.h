// [sa] Reading a .zip through its central directory, the parts every reader shares (header-only, standard C++): the
// end record, one directory record, where an entry's data starts. The policies (limits, unsafe names, what an error says,
// inflating) stay with each reader: the game's installer (sa_modmgr.cpp), the phone installer (core/mods/mod_install.cpp) and the
// launcher's pack check (launcher/model/pack_status.cpp). zip64 (a file over 4 GB, more than 65534 entries) is read only by a
// caller that asks for it: openArchive with a null `zip64Text`; the others refuse it (End::zip64, DirEntry::zip64).
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <istream>
#include <string>
#include <vector>

#include "util/bytes.h"
#include "util/crc32.h"
#include "util/str.h"

namespace sa_util::zip
{
    constexpr uint32_t kEndSignature = 0x06054b50u;   // end of central directory
    constexpr uint32_t kDirSignature = 0x02014b50u;   // central directory record
    constexpr uint32_t kLocalSignature = 0x04034b50u; // local file header
    constexpr uint32_t kEnd64Signature = 0x06064b50u; // zip64 end of central directory
    constexpr uint32_t kLocator64Signature = 0x07064b50u; // where the zip64 end record is (20 bytes before the end record)

    struct End
    {
        uint64_t entries = 0, dirSize = 0, dirOffset = 0;
        bool zip64 = false; // the numbers are in a zip64 end record (findEnd gives the 32-bit markers, readEnd64 the real ones)
        uint64_t locator = 0; // where the zip64 locator would be (0: no room for one)
    };

    // The end record, searched backwards in the last 64 KB + 22 bytes of `in` (`fileSize` bytes long, at least 22).
    // false when there is none. Leaves the stream's state as the tail read left it (a caller may check it).
    inline bool findEnd(std::istream &in, uint64_t fileSize, End &out)
    {
        const uint64_t tailN = std::min<uint64_t>(fileSize, 65557);
        std::vector<uint8_t> tail(static_cast<size_t>(tailN));
        in.seekg(static_cast<std::streamoff>(fileSize - tailN));
        in.read(reinterpret_cast<char *>(tail.data()), static_cast<std::streamsize>(tailN));
        for (long i = static_cast<long>(tail.size()) - 22; i >= 0; --i)
            if (le32(&tail[static_cast<size_t>(i)]) == kEndSignature)
            {
                const uint8_t *e = &tail[static_cast<size_t>(i)];
                out.entries = le16(e + 10);
                out.dirSize = le32(e + 12);
                out.dirOffset = le32(e + 16);
                out.zip64 = out.entries == 0xFFFF || out.dirSize == 0xFFFFFFFFu || out.dirOffset == 0xFFFFFFFFu;
                const uint64_t at = fileSize - tailN + static_cast<uint64_t>(i);
                out.locator = at >= 20 ? at - 20 : 0;
                return true;
            }
        return false;
    }

    // The zip64 end record of an archive whose end record said zip64: the real numbers into `end`. false: none, or a bad one.
    inline bool readEnd64(std::istream &in, uint64_t fileSize, End &end)
    {
        uint8_t loc[20], rec[56];
        in.clear();
        in.seekg(static_cast<std::streamoff>(end.locator));
        in.read(reinterpret_cast<char *>(loc), sizeof loc);
        if (!in || le32(loc) != kLocator64Signature)
            return false;
        const uint64_t at = le64(loc + 8);
        if (at > fileSize || fileSize - at < sizeof rec)
            return false;
        in.seekg(static_cast<std::streamoff>(at));
        in.read(reinterpret_cast<char *>(rec), sizeof rec);
        if (!in || le32(rec) != kEnd64Signature)
            return false;
        end.entries = le64(rec + 32);
        end.dirSize = le64(rec + 40);
        end.dirOffset = le64(rec + 48);
        return true;
    }

    struct DirEntry
    {
        uint16_t flags = 0, method = 0;
        uint32_t crc = 0, externalAttributes = 0;
        uint64_t compressed = 0, size = 0, localOffset = 0;
        bool zip64 = false; // one of the three came from the record's zip64 field, or should have (bad64)
        bool bad64 = false; // marked as zip64 without the field that holds the number: the entry cannot be used
        std::string name; // UTF-8 (nameText), either separator
    };

    enum class DirRead
    {
        Ok,
        BadEntry, // fewer than 46 bytes left or no record signature
        PastEnd,  // the name / extra / comment run past the directory
    };

    // An entry's name as UTF-8. Old Windows tools write code page 437 ("licen\x87a.txt"), others UTF-8 with or without saying so (flag
    // 0x800), so the bytes decide; a disk may refuse a name that is not UTF-8. tools/mods.py entry_name does the same.
    inline std::string nameText(const std::string &raw)
    {
        static const uint16_t high[128] = {
            0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
            0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
            0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
            0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
            0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
            0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
            0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
            0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
        };
        if (validUtf8(raw))
            return raw;
        std::string out;
        for (const char c : raw)
            if (const unsigned char b = static_cast<unsigned char>(c); b < 0x80)
                out += c;
            else
                appendUtf8(out, high[b - 0x80]);
        return out;
    }
    // The directory record at `pos` of `dir` (the whole central directory). Ok: `e` filled, `pos` moved past the record.
    inline DirRead readDirEntry(const std::vector<uint8_t> &dir, size_t &pos, DirEntry &e)
    {
        if (pos + 46 > dir.size() || le32(&dir[pos]) != kDirSignature)
            return DirRead::BadEntry;
        const uint8_t *h = &dir[pos];
        e.flags = le16(h + 8);
        e.method = le16(h + 10);
        e.crc = le32(h + 16);
        e.compressed = le32(h + 20);
        e.size = le32(h + 24);
        const uint16_t nameLen = le16(h + 28), extraLen = le16(h + 30), commentLen = le16(h + 32);
        e.externalAttributes = le32(h + 38);
        e.localOffset = le32(h + 42);
        if (pos + 46ull + nameLen + extraLen + commentLen > dir.size())
            return DirRead::PastEnd;
        e.name = nameText(std::string(reinterpret_cast<const char *>(h + 46), nameLen));
        // zip64 extra field (id 1): the 64-bit number of each value that is all ones above, in this order
        e.zip64 = e.size == 0xFFFFFFFFu || e.compressed == 0xFFFFFFFFu || e.localOffset == 0xFFFFFFFFu;
        e.bad64 = false;
        if (e.zip64)
        {
            const uint8_t *x = h + 46 + nameLen, *const xEnd = x + extraLen;
            while (xEnd - x >= 4 && le16(x) != 1)
                x += std::min<std::ptrdiff_t>(4 + le16(x + 2), xEnd - x);
            const uint8_t *v = xEnd - x >= 4 ? x + 4 : xEnd, *const vEnd = xEnd - x >= 4 ? v + std::min<std::ptrdiff_t>(le16(x + 2), xEnd - v) : xEnd;
            for (uint64_t *field : {&e.size, &e.compressed, &e.localOffset})
                if (*field == 0xFFFFFFFFu)
                {
                    if (vEnd - v < 8)
                    {
                        e.bad64 = true;
                        break;
                    }
                    *field = le64(v);
                    v += 8;
                }
        }
        pos += 46ull + nameLen + extraLen + commentLen;
        return DirRead::Ok;
    }

    // what a failed readDirEntry means, as an installer tells the player ("" for Ok)
    inline const char *dirReadText(DirRead r)
    {
        return r == DirRead::BadEntry ? "damaged zip (bad central directory entry)"
               : r == DirRead::PastEnd ? "damaged zip (entry runs past the directory)"
                                       : "";
    }

    // The central directory (`end` from findEnd) read into `dir`; false when the read fails.
    inline bool readDirectory(std::istream &in, const End &end, std::vector<uint8_t> &dir)
    {
        dir.assign(static_cast<size_t>(end.dirSize), 0);
        in.seekg(static_cast<std::streamoff>(end.dirOffset));
        in.read(reinterpret_cast<char *>(dir.data()), static_cast<std::streamsize>(end.dirSize));
        return static_cast<bool>(in);
    }

    // Where the data of the entry whose local header is at `local` starts (after the header, its name and extra field).
    // false on an unreadable or bad local header. Clears the stream's error state first.
    inline bool dataStart(std::istream &in, uint64_t local, uint64_t &start)
    {
        uint8_t h[30];
        in.clear();
        in.seekg(static_cast<std::streamoff>(local));
        in.read(reinterpret_cast<char *>(h), 30);
        if (!in || le32(h) != kLocalSignature)
            return false;
        start = local + 30 + le16(h + 26) + le16(h + 28);
        return true;
    }

    // ---- cleanup F6: the steps both mod installers (sa_modmgr.cpp, core/mods/mod_install.cpp) took the same way ----

    // An installer's archive check: `fileSize` measured, the end record found and checked (zip64 markers, more than
    // `maxEntries` entries, the directory over `maxDir` bytes or outside the file), the directory read into `dir`. "" or
    // the error the player sees; `zip64Text` is the zip64 refusal, which each installer words its own way (null: zip64 is read).
    inline std::string openArchive(std::istream &in, uint64_t &fileSize, End &end, std::vector<uint8_t> &dir, uint64_t maxEntries,
                                   uint64_t maxDir, const char *zip64Text)
    {
        in.seekg(0, std::ios::end);
        fileSize = static_cast<uint64_t>(in.tellg());
        if (fileSize < 22)
            return "not a zip file (too small)";
        if (!findEnd(in, fileSize, end))
            return "not a zip file (no central directory)";
        if (end.zip64 && zip64Text)
            return zip64Text;
        if (end.zip64 && !readEnd64(in, fileSize, end))
            return "damaged zip (no usable zip64 end record)";
        if (end.entries > maxEntries)
            return "the zip has more than " + std::to_string(maxEntries) + " entries";
        if (end.dirSize > maxDir || end.dirOffset > fileSize || end.dirSize > fileSize - end.dirOffset)
            return "damaged zip (central directory outside the file)";
        if (!readDirectory(in, end, dir))
            return "damaged zip (central directory unreadable)";
        return {};
    }

    // An entry's bytes (`rel` names it in the errors) into `data`: the local header at `local` in a `fileSize`-byte
    // archive, `csize` stored bytes, kept as they are (method 0) or unpacked with `inflate` (empty: "this build cannot
    // unpack ..."; inflate(data, size, limit, out) is raw deflate into `out`, at most `limit` bytes), then `usize` bytes long
    // with CRC-32 `crc`. "" or the error the player sees.
    inline std::string readEntry(std::istream &in, uint64_t fileSize, const std::string &rel, uint64_t local, uint16_t method,
                                 uint64_t csize, uint64_t usize, uint32_t crc,
                                 const std::function<bool(const uint8_t *, size_t, size_t, std::vector<uint8_t> &)> &inflate,
                                 std::vector<uint8_t> &data)
    {
        uint64_t start = 0;
        if (!dataStart(in, local, start))
            return "damaged zip (bad local header of " + rel + ")";
        if (start > fileSize || csize > fileSize - start)
            return "damaged zip (" + rel + " runs past the end of the file)";
        std::vector<uint8_t> packed(static_cast<size_t>(csize));
        in.seekg(static_cast<std::streamoff>(start));
        if (csize)
            in.read(reinterpret_cast<char *>(packed.data()), static_cast<std::streamsize>(csize));
        if (!in)
            return "damaged zip (" + rel + " unreadable)";
        if (method == 0)
            data = std::move(packed);
        else if (!inflate)
            return "this build cannot unpack compressed zip entries";
        else if (!inflate(packed.data(), packed.size(), static_cast<size_t>(usize), data))
            return "damaged zip (" + rel + " does not unpack)";
        if (data.size() != usize)
            return "damaged zip (" + rel + " has the wrong size)";
        if (crc32(data.data(), data.size()) != crc)
            return "damaged zip (checksum of " + rel + " differs)";
        return {};
    }

    // Where an entry's bytes go, piece by piece; false stops the read.
    using Sink = std::function<bool(const uint8_t *, size_t)>;
    // Raw deflate of the next `csize` bytes of `in` (`csize` is what the entry says) into the sink, never more than `usize` bytes; false
    // on bad or short data, or when the sink said stop. src/util/zlib_util.h zlibInflateStream is one.
    using StreamInflater = std::function<bool(std::istream &in, uint64_t csize, uint64_t usize, const Sink &sink)>;

    // readEntry for an entry that can be gigabytes: its bytes go to `sink` in pieces and nothing is held whole. Never more than
    // `usize` bytes reach the sink, and the size and the CRC-32 must be what the archive says. "" or the error the player sees
    // (`stopped`, when the sink ended it).
    inline std::string copyEntry(std::istream &in, uint64_t fileSize, const std::string &rel, uint64_t local, uint16_t method, uint64_t csize,
                                 uint64_t usize, uint32_t crc, const StreamInflater &inflate, const Sink &sink, const std::string &stopped)
    {
        uint64_t start = 0;
        if (!dataStart(in, local, start))
            return "damaged zip (bad local header of " + rel + ")";
        if (start > fileSize || csize > fileSize - start)
            return "damaged zip (" + rel + " runs past the end of the file)";
        if (method == 0 && csize != usize)
            return "damaged zip (" + rel + " has the wrong size)";
        if (method != 0 && !inflate)
            return "this build cannot unpack compressed zip entries";
        in.seekg(static_cast<std::streamoff>(start));
        uint64_t written = 0;
        uint32_t sum = 0;
        bool stop = false;
        const Sink out = [&](const uint8_t *p, size_t n) {
            if (n > usize - written)
                return false; // more than the entry says
            sum = crc32(p, n, sum);
            written += n;
            stop = !sink(p, n);
            return !stop;
        };
        bool ok = true;
        if (method != 0)
            ok = inflate(in, csize, usize, out);
        else
        {
            std::vector<uint8_t> buf(static_cast<size_t>(std::min<uint64_t>(usize, 1u << 20)));
            while (ok && written < usize)
            {
                const size_t n = static_cast<size_t>(std::min<uint64_t>(usize - written, buf.size()));
                in.read(reinterpret_cast<char *>(buf.data()), static_cast<std::streamsize>(n));
                ok = in && out(buf.data(), n);
            }
        }
        if (stop)
            return stopped;
        if (!ok)
            return "damaged zip (" + rel + " does not unpack to the size it says)";
        if (written != usize)
            return "damaged zip (" + rel + " has the wrong size)";
        if (sum != crc)
            return "damaged zip (checksum of " + rel + " differs)";
        return {};
    }
}
