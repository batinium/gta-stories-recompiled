// [sa] SHA-1, streaming, header-only standard C++ (next to sha256.h): identifies the game executable on the player's disc, and is the
// checksum a compressed disc image (.chd) carries (launcher/model/disc_shrink.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace gtasa
{
    class Sha1
    {
    public:
        // more bytes of the message
        void update(const void *data, size_t n)
        {
            const uint8_t *p = static_cast<const uint8_t *>(data);
            m_total += n;
            while (n > 0)
            {
                if (m_used == 0 && n >= 64)
                {
                    block(p), p += 64, n -= 64;
                    continue;
                }
                const size_t take = std::min(n, sizeof(m_buf) - m_used);
                std::memcpy(m_buf + m_used, p, take);
                m_used += take, p += take, n -= take;
                if (m_used == sizeof(m_buf))
                    block(m_buf), m_used = 0;
            }
        }

        // the hash (call once, at the end)
        std::array<uint8_t, 20> digest()
        {
            const uint64_t bits = m_total * 8;
            uint8_t tail[72] = {0x80};
            const size_t pad = (m_used < 56 ? 56 : 120) - m_used;
            for (int i = 0; i < 8; ++i)
                tail[pad + static_cast<size_t>(i)] = static_cast<uint8_t>(bits >> (56 - 8 * i));
            update(tail, pad + 8);
            std::array<uint8_t, 20> out;
            for (size_t i = 0; i < 20; ++i)
                out[i] = static_cast<uint8_t>(m_h[i / 4] >> (24 - 8 * (i % 4)));
            return out;
        }

    private:
        static uint32_t rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

        void block(const uint8_t *p)
        {
            uint32_t w[80];
            for (int i = 0; i < 16; ++i)
                w[i] = (uint32_t(p[i * 4]) << 24) | (uint32_t(p[i * 4 + 1]) << 16) | (uint32_t(p[i * 4 + 2]) << 8) | uint32_t(p[i * 4 + 3]);
            for (int i = 16; i < 80; ++i)
                w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

            uint32_t a = m_h[0], b = m_h[1], c = m_h[2], d = m_h[3], e = m_h[4];
            for (int i = 0; i < 80; ++i)
            {
                uint32_t f, k;
                if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
                else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
                else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
                else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
                const uint32_t t = rol(a, 5) + f + e + k + w[i];
                e = d; d = c; c = rol(b, 30); b = a; a = t;
            }
            m_h[0] += a; m_h[1] += b; m_h[2] += c; m_h[3] += d; m_h[4] += e;
        }

        uint32_t m_h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
        uint8_t m_buf[64];
        size_t m_used = 0;
        uint64_t m_total = 0;
    };

    // a buffer's SHA-1 as 40 lower case hex digits
    inline std::string sha1Hex(const void *data, size_t size)
    {
        Sha1 h;
        h.update(data, size);
        static const char *hex = "0123456789abcdef";
        std::string out;
        for (uint8_t v : h.digest())
        {
            out.push_back(hex[v >> 4]);
            out.push_back(hex[v & 15]);
        }
        return out;
    }
}
