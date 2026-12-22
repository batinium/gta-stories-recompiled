// [sa] The built-in reader for .7z and .rar archives (docs/MODS.md "The built-in .7z / .rar reader"). Written for this project,
// standard C++17 only: no library, no program to install, the same on every platform (a phone runs no unpacker).
//
//   7z      LZMA, LZMA2, PPMd, Deflate, Deflate64, BZip2, stored; filters x86 (BCJ), BCJ2, ARM, ARM Thumb, ARM64, PowerPC, SPARC,
//           Delta; solid archives, packed headers
//   RAR     the formats of WinRAR 3 to 6 (RAR 2.9 / "RAR4" and RAR5): stored, LZ, PPMd; filters x86 (E8, E8E9), delta, ARM, picture
//           (RGB), sound; solid archives, Unicode names
//   not     passwords, archives in several parts, RAR 1.5 / 2.x, RAR dictionaries over 4 GB (RAR7), self-made RAR filter programs,
//           newer codecs of 7-Zip forks (Zstandard ...). Each gets its own Code and a plain sentence.
//
// The input is untrusted: every length, offset and table is checked, memory is limited by Options::maxMemory, a damaged archive ends
// with Code::Damaged. Nothing here touches the disk but to read the archive: the caller checks the names and sizes (entries() is
// complete before a byte is unpacked) and writes the files.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sa_util::unarc
{
    enum class Code
    {
        Ok,
        Damaged,     // not such an archive, cut off, or a checksum is wrong
        Password,    // the files or the list of files are encrypted
        Parts,       // one part of an archive in several files
        Unsupported, // a method or version this reader does not know
        Memory,      // it needs more memory than Options::maxMemory
        TooMany,     // more entries than Options::maxEntries
        Stopped,     // a callback said so
        Io           // the file cannot be read
    };
    struct Status
    {
        Code code = Code::Ok;
        std::string text; // one plain sentence without a full stop; "" when Ok
        bool ok() const { return code == Code::Ok; }
    };

    struct Entry
    {
        std::string name; // UTF-8 with '/' between folders; NOT checked: may be absolute, hold ".." or control characters
        uint64_t size = 0;
        uint32_t crc = 0;
        bool hasCrc = false;
        bool folder = false;
        bool link = false; // a symbolic or hard link, a junction, or a reference to another file: it has no content of its own
    };

    struct Options
    {
        size_t maxEntries = ~size_t(0); // the archive's own list of files bounds it already
        uint64_t maxMemory = 256ull << 20; // for the decoders' dictionaries; a bigger one is refused
    };

    class Reader;

    class Archive
    {
    public:
        Archive();
        ~Archive();
        Archive(const Archive &) = delete;
        Archive &operator=(const Archive &) = delete;

        // By its first bytes, not by its name: is this a file open() reads?
        static bool isArchive(const std::filesystem::path &file);
        // Reads the list of files. Ok: entries() is complete, in the archive's order.
        Status open(const std::filesystem::path &file, const Options &options = {});
        const std::vector<Entry> &entries() const;

        // Unpacks in the archive's order. `want(i)`: is entry i needed? Asked once for each file, before anything is unpacked.
        // `data(i, p, n)`: the next bytes of entry i; false stops. `done(i)`: entry i is complete and its checksum is right (also
        // called for an empty file); false stops. No entry gets more bytes than its `size` says.
        // `busy()`: asked now and then while bytes are unpacked that nobody wants (solid archives); false stops.
        struct Sink
        {
            std::function<bool(size_t)> want;
            std::function<bool(size_t, const uint8_t *, size_t)> data;
            std::function<bool(size_t)> done;
            std::function<bool()> busy;
        };
        Status extract(const Sink &sink);

    private:
        std::unique_ptr<Reader> m_reader;
    };
}
