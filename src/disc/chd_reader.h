// Reads a compressed disc image (.chd, "Compressed Hunks of Data") that is already in memory or mapped: the disc's own bytes by
// offset, like a plain image. Version 5, DVD type (chdman createdvd) and CD type (createcd: 2048 bytes of data in each raw sector), packed with
// anything chdman writes (zlib, LZMA, Zstandard, Huffman, FLAC). Files that only hold the changes to another file are refused.
// The decoding is libchdr's (third_party/libchdr); IsoImage (iso_image.h) is what the rest of the program uses.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace gtasa
{
    class ChdReader
    {
    public:
        enum class Fault
        {
            None,
            NeedsParent, // only the changes to another .chd
            CutOff,      // shorter than its own header says
            Damaged,     // not readable
            TooOld,      // the format before version 5 (chdman up to 2011)
            NotADisc,    // a hard disk, a video, sound tracks only
            NoSupport,   // this build has no libchdr
        };

        ChdReader();
        ~ChdReader();
        ChdReader(const ChdReader &) = delete;
        ChdReader &operator=(const ChdReader &) = delete;

        static bool isChd(const void *file, uint64_t size);

        // The bytes at `file` must stay where they are until this object is gone.
        bool open(const void *file, uint64_t size);
        Fault fault() const { return m_fault; }
        // the size of the disc, unpacked
        uint64_t size() const { return m_size; }

        // Any thread, several at once. The range must lie inside size(). False: a block is damaged (dst is then zeros from there on).
        bool read(uint64_t offset, size_t byteCount, void *dst) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
        uint64_t m_size = 0;
        Fault m_fault = Fault::None;
    };
}
