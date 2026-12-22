// Read-only access to the user's PS2 disc image (ISO 9660, 2048-byte sectors): a plain .iso, or the same disc as a
// compressed .chd (chd_reader.h), told apart by the file's first bytes.
// The whole file is memory-mapped once. From an .iso reads are plain memcpy, so the game's sector streaming costs nothing
// beyond page faults; from a .chd the blocks asked for are unpacked. Reads may come from several threads at once.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "chd_reader.h"

namespace gtasa
{
    struct IsoEntry
    {
        uint32_t lba = 0;
        uint32_t size = 0;
        bool isDirectory = false;
    };

    class IsoImage
    {
    public:
        static constexpr uint32_t kSectorSize = 2048;

        IsoImage() = default;
        ~IsoImage();
        IsoImage(const IsoImage &) = delete;
        IsoImage &operator=(const IsoImage &) = delete;

        // Maps the image and indexes every file. Returns false with error() set on failure.
        bool open(const std::filesystem::path &path);
        void close();
        bool isOpen() const { return m_size != 0; }
        const std::string &error() const { return m_error; }
        // The file is a .chd: nothing may read it as if its bytes were the disc's. Also after an open() that failed, with why.
        bool isCompressed() const { return m_compressed; }
        ChdReader::Fault chdFault() const { return m_chdFault; }

        // Path lookup is case-insensitive, accepts '/' or '\', an optional
        // "cdrom0:" prefix, and a trailing ";1" version suffix.
        bool find(std::string_view path, IsoEntry &out) const;

        // the disc's size in bytes (of an .iso: the file's)
        uint64_t sizeBytes() const { return m_size; }
        uint32_t totalSectors() const { return static_cast<uint32_t>(m_size / kSectorSize); }
        // The sectors the volume says it has. More than totalSectors(): a cut or still running copy (a trimmed image too, so
        // whether that is an error is the caller's decision).
        uint32_t declaredSectors() const;

        // Copies sectors [lba, lba+count) into dst. Out-of-range sectors are zero-filled
        // and make the call return false.
        bool readSectors(uint32_t lba, uint32_t count, void *dst) const;

        // Copies byteCount bytes starting at a byte offset into the image.
        bool readBytes(uint64_t offset, size_t byteCount, void *dst) const;

        // The bytes [offset, offset + byteCount) to look at: in the mapping itself (.iso, nothing is copied), else unpacked into
        // `scratch`, which must live as long as the pointer is used. Null when the range is not all there.
        const uint8_t *view(uint64_t offset, size_t byteCount, std::vector<uint8_t> &scratch) const;

        const std::unordered_map<std::string, IsoEntry> &entries() const { return m_entries; }

        // Children of a directory in on-disc order (leaf name, entry). Null if not a directory.
        using Children = std::vector<std::pair<std::string, IsoEntry>>;
        const Children *children(std::string_view dirPath) const;

        static std::string normalizePath(std::string_view path);

    private:
        bool indexDirectory(uint32_t lba, uint32_t size, const std::string &prefix, int depth);

        const uint8_t *m_data = nullptr; // the disc's bytes: an .iso's mapping; null for a .chd
        uint64_t m_size = 0;             // the disc's size
        std::unique_ptr<ChdReader> m_chd;
        bool m_compressed = false;
        ChdReader::Fault m_chdFault = ChdReader::Fault::None;
        const uint8_t *m_map = nullptr; // the mapped file
        uint64_t m_mapSize = 0;
        void *m_file = nullptr;
        void *m_mapping = nullptr;
        std::string m_error;
        std::unordered_map<std::string, IsoEntry> m_entries; // key: normalizePath()
        std::unordered_map<std::string, Children> m_children; // key: normalizePath() of the directory, "" = root
    };
}
