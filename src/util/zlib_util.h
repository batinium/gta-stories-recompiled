// [sa] zlib inflate into a byte vector with a size limit: ONE copy (was platform_sdl3.cpp's platform::inflate and
// core/mods/mod_install_zlib.h's inflateZlib, line for line the same). Header-only; needs zlib's <zlib.h>, so only code that
// links zlib includes it (the platform layer, the launcher, the mod-install test), never the standard-C++-only util headers.
#pragma once

#include <zlib.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <istream>
#include <vector>

namespace sa_util
{
    // `raw` deflate (a .zip entry's, method 8) or a zlib stream into `out`, at most `limit` bytes; false on bad or
    // truncated data or when the result would be larger than `limit`
    inline bool zlibInflate(const uint8_t *data, size_t size, bool raw, size_t limit, std::vector<uint8_t> &out)
    {
        out.clear();
        z_stream z{};
        if (inflateInit2(&z, raw ? -MAX_WBITS : MAX_WBITS) != Z_OK)
            return false;
        z.next_in = const_cast<Bytef *>(data);
        z.avail_in = static_cast<uInt>(size);
        uint8_t buf[1 << 15];
        int rc = Z_OK;
        while (rc == Z_OK)
        {
            z.next_out = buf;
            z.avail_out = sizeof(buf);
            rc = ::inflate(&z, Z_NO_FLUSH);
            if (rc != Z_OK && rc != Z_STREAM_END)
                break;
            out.insert(out.end(), buf, buf + (sizeof(buf) - z.avail_out));
            if (out.size() > limit)
            {
                rc = Z_BUF_ERROR;
                break;
            }
            if (rc == Z_OK && z.avail_in == 0 && z.avail_out != 0)
                break; // truncated input
        }
        inflateEnd(&z);
        return rc == Z_STREAM_END;
    }

    // Raw deflate read from `in` (the next `csize` bytes) and handed to `sink(bytes, n)` in pieces, one buffer each way: an entry of
    // gigabytes never sits in memory (sa_util::zip::StreamInflater). false: short or bad data, more than `usize` bytes, or the sink
    // said stop.
    inline bool zlibInflateStream(std::istream &in, uint64_t csize, uint64_t usize, const std::function<bool(const uint8_t *, size_t)> &sink)
    {
        z_stream z{};
        if (inflateInit2(&z, -MAX_WBITS) != Z_OK)
            return false;
        std::vector<uint8_t> packed(1 << 18), plain(1 << 20);
        uint64_t left = csize, produced = 0;
        int rc = Z_OK;
        while (rc == Z_OK)
        {
            if (z.avail_in == 0)
            {
                const size_t n = static_cast<size_t>(std::min<uint64_t>(left, packed.size()));
                if (n == 0 || !in.read(reinterpret_cast<char *>(packed.data()), static_cast<std::streamsize>(n)))
                    break; // the data ended before the stream did
                left -= n;
                z.next_in = packed.data();
                z.avail_in = static_cast<uInt>(n);
            }
            z.next_out = plain.data();
            z.avail_out = static_cast<uInt>(plain.size());
            rc = ::inflate(&z, Z_NO_FLUSH);
            if (rc != Z_OK && rc != Z_STREAM_END)
                break;
            const size_t got = plain.size() - z.avail_out;
            produced += got;
            if (produced > usize || (got && !sink(plain.data(), got)))
                rc = Z_BUF_ERROR;
        }
        inflateEnd(&z);
        return rc == Z_STREAM_END;
    }

    // `data` as raw deflate (a .zip entry's, method 8), level 6, into `out`; false when zlib refuses
    inline bool zlibDeflateRaw(const uint8_t *data, size_t size, std::vector<uint8_t> &out)
    {
        z_stream z{};
        if (deflateInit2(&z, 6, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
            return false;
        out.resize(deflateBound(&z, uLong(size)));
        z.next_in = const_cast<Bytef *>(data);
        z.avail_in = uInt(size);
        z.next_out = out.data();
        z.avail_out = uInt(out.size());
        const int rc = ::deflate(&z, Z_FINISH);
        if (rc == Z_STREAM_END)
            out.resize(z.total_out);
        deflateEnd(&z);
        return rc == Z_STREAM_END;
    }
}
