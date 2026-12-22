// [sa] The zlib inflater for core/mods/mod_install.h: the game, the launcher (its mods code and the phone's libz) and the desktop
// test (tests/mod_install). Header-only on purpose: src/core itself is built without zlib.
#pragma once

#include "util/zlib_util.h" // sa_util::zlibInflate (needs zlib)

#include <cstdint>
#include <vector>

namespace core::modinstall
{
    // Raw deflate (zip method 8) into `out`, at most `limit` bytes.
    inline bool inflateZipEntry(const uint8_t *data, size_t size, size_t limit, std::vector<uint8_t> &out)
    {
        return sa_util::zlibInflate(data, size, true, limit, out);
    }
    // ... and piece by piece, for an entry of gigabytes (Options::inflateStream)
    inline bool inflateZlibStream(std::istream &in, uint64_t csize, uint64_t usize, const std::function<bool(const uint8_t *, size_t)> &sink)
    {
        return sa_util::zlibInflateStream(in, csize, usize, sink);
    }
}
