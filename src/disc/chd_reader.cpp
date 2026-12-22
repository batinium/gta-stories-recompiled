#include "chd_reader.h"

#include <algorithm>
#include <cstring>

#if defined(SA_HAVE_CHD)
#include <cstdio>
#include <mutex>
#include <vector>

#include <libchdr/chd.h>
#endif

namespace gtasa
{
    namespace
    {
        constexpr char kMagic[] = "MComprHD";
        constexpr uint64_t kSector = 2048;
    }

    bool ChdReader::isChd(const void *file, uint64_t size)
    {
        return file && size >= 16 && std::memcmp(file, kMagic, 8) == 0;
    }

#if !defined(SA_HAVE_CHD)
    struct ChdReader::Impl
    {
    };
    bool ChdReader::open(const void *, uint64_t)
    {
        m_fault = Fault::NoSupport;
        return false;
    }
    bool ChdReader::read(uint64_t, size_t byteCount, void *dst) const
    {
        std::memset(dst, 0, byteCount);
        return false;
    }
#else
    namespace
    {
        constexpr uint32_t kCdFrame = 2352 + 96; // a raw CD sector and its subchannels, the unit of a CD type file
        // Blocks kept unpacked, for reads smaller than a block (a file's header, then its first part). 1 MB, at least 8 blocks: with
        // chdman's block sizes (2 to 19 KB) that is 50 to 500 of them, on every platform.
        constexpr size_t kCacheBytes = 1u << 20;
        constexpr uint32_t kMinCached = 8;

        // libchdr's "file": the mapped bytes
        struct Source
        {
            const uint8_t *data = nullptr;
            uint64_t size = 0;
            uint64_t at = 0;
        };
        uint64_t sourceSize(void *p) { return static_cast<Source *>(p)->size; }
        size_t sourceRead(void *dst, size_t size, size_t count, void *p)
        {
            Source &s = *static_cast<Source *>(p);
            const uint64_t left = s.at < s.size ? s.size - s.at : 0;
            const size_t n = static_cast<size_t>(std::min<uint64_t>(left, static_cast<uint64_t>(size) * count));
            std::memcpy(dst, s.data + s.at, n);
            s.at += n;
            return size ? n / size : 0;
        }
        int sourceClose(void *) { return 0; }
        int sourceSeek(void *p, int64_t offset, int whence)
        {
            Source &s = *static_cast<Source *>(p);
            s.at = static_cast<uint64_t>(offset) + (whence == SEEK_CUR ? s.at : whence == SEEK_END ? s.size : 0);
            return 0;
        }
        const core_file_callbacks kCallbacks = {sourceSize, sourceRead, sourceClose, sourceSeek};
    }

    struct ChdReader::Impl
    {
        Source source;
        chd_file *chd = nullptr;
        uint32_t hunkBytes = 0;
        uint32_t frames = 0;     // CD type: sectors in a block; 0 = DVD type, the disc's bytes one after the other
        uint32_t dataOffset = 0; // CD type: where the 2048 bytes of data start in a sector

        std::mutex lock; // libchdr has one set of buffers per file: one block at a time, whoever asks
        std::vector<uint8_t> cache;
        std::vector<uint32_t> cached; // the block in each place; a block has one place it can be in
        bool told = false;

        ~Impl()
        {
            if (chd)
                chd_close(chd);
        }

        bool unpack(uint32_t hunk, void *dst)
        {
            const chd_error e = chd_read(chd, hunk, dst);
            if (e == CHDERR_NONE)
                return true;
            if (!told)
                std::fprintf(stderr, "[disc] the .chd is damaged: block %u cannot be unpacked (%s)\n", hunk, chd_error_string(e));
            told = true;
            return false;
        }

        // bytes [from, from + n) of a block
        bool part(uint32_t hunk, uint32_t from, size_t n, void *dst)
        {
            std::lock_guard<std::mutex> guard(lock);
            if (n == hunkBytes && (reinterpret_cast<uintptr_t>(dst) & 1) == 0)
                return unpack(hunk, dst);
            const size_t place = hunk % cached.size();
            uint8_t *block = cache.data() + place * hunkBytes;
            if (cached[place] != hunk)
            {
                cached[place] = UINT32_MAX;
                if (!unpack(hunk, block))
                    return false;
                cached[place] = hunk;
            }
            std::memcpy(dst, block + from, n);
            return true;
        }

        bool read(uint64_t offset, size_t byteCount, uint8_t *dst)
        {
            while (byteCount)
            {
                uint64_t hunk;
                uint32_t from;
                size_t n;
                if (frames)
                {
                    const uint64_t sector = offset / kSector;
                    const uint32_t in = static_cast<uint32_t>(offset % kSector);
                    hunk = sector / frames;
                    from = static_cast<uint32_t>(sector % frames) * kCdFrame + dataOffset + in;
                    n = static_cast<size_t>(kSector - in);
                }
                else
                {
                    hunk = offset / hunkBytes;
                    from = static_cast<uint32_t>(offset % hunkBytes);
                    n = hunkBytes - from;
                }
                n = std::min(n, byteCount);
                if (!part(static_cast<uint32_t>(hunk), from, n, dst))
                {
                    std::memset(dst, 0, byteCount);
                    return false;
                }
                offset += n;
                dst += n;
                byteCount -= n;
            }
            return true;
        }
    };

    bool ChdReader::open(const void *file, uint64_t size)
    {
        m_impl = std::make_unique<Impl>();
        m_size = 0;
        Impl &d = *m_impl;
        d.source = {static_cast<const uint8_t *>(file), size, 0};
        auto fail = [&](Fault f) {
            m_impl.reset();
            m_fault = f;
            return false;
        };
        // version 5 (every chdman since 2012) keeps the list of packed blocks at the end; a file without it is not all there
        const uint8_t *h = d.source.data;
        auto be = [&](size_t at, int bytes) {
            uint64_t v = 0;
            for (int i = 0; i < bytes; ++i)
                v = v << 8 | h[at + i];
            return v;
        };
        if (size < 124)
            return fail(Fault::CutOff);
        const uint64_t list = be(40, 8);
        if (be(12, 4) < 5)
            return fail(Fault::TooOld);
        if (be(16, 4) != 0 && (list == 0 || list > size - 16 || be(static_cast<size_t>(list), 4) > size - 16 - list))
            return fail(Fault::CutOff);
        const chd_error e = chd_open_core_file_callbacks(&kCallbacks, &d.source, CHD_OPEN_READ, nullptr, &d.chd);
        if (e != CHDERR_NONE)
        {
            d.chd = nullptr;
            return fail(e == CHDERR_REQUIRES_PARENT ? Fault::NeedsParent : Fault::Damaged);
        }
        const chd_header *header = chd_get_header(d.chd);
        d.hunkBytes = header->hunkbytes;
        if (d.hunkBytes == 0)
            return fail(Fault::Damaged);
        const uint32_t places = static_cast<uint32_t>(std::max<size_t>(kMinCached, kCacheBytes / d.hunkBytes));
        d.cache.resize(static_cast<size_t>(places) * d.hunkBytes);
        d.cached.assign(places, UINT32_MAX);
        const uint64_t stored = std::min<uint64_t>(header->logicalbytes, static_cast<uint64_t>(header->totalhunks) * d.hunkBytes);

        // a disc says "CD001" at the start of sector 16; where that is tells the layout
        auto discAt = [&](uint64_t at) {
            char id[6] = {};
            return at + 6 <= stored && d.read(at, sizeof id, reinterpret_cast<uint8_t *>(id)) && std::memcmp(id, "\1CD001", 6) == 0;
        };
        if (header->unitbytes != kCdFrame || d.hunkBytes % kCdFrame != 0)
        {
            m_size = stored;
            if (discAt(16 * kSector))
                return true;
        }
        else
        {
            for (const uint32_t at : {0u, 16u, 24u}) // data alone; a sector header before it (mode 1); header and subheader (mode 2)
                if (discAt(16ull * kCdFrame + at))
                {
                    d.frames = d.hunkBytes / kCdFrame;
                    d.dataOffset = at;
                    m_size = stored / kCdFrame * kSector;
                    return true;
                }
        }
        m_size = 0;
        return fail(d.told ? Fault::Damaged : Fault::NotADisc);
    }

    bool ChdReader::read(uint64_t offset, size_t byteCount, void *dst) const
    {
        return m_impl && m_impl->read(offset, byteCount, static_cast<uint8_t *>(dst));
    }
#endif

    ChdReader::ChdReader() = default;
    ChdReader::~ChdReader() = default;
}
