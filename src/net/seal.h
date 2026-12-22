// [sa] Encryption for the multiplayer datagrams (docs/MULTIPLAYER.md "Who can join, who can read it"): ChaCha20-Poly1305 as in RFC 8439,
// HMAC-SHA256 (RFC 2104) and PBKDF2 (RFC 8018), header-only standard C++. tests/net/net_test.cpp checks them with the numbers in the RFCs.
#pragma once

#include "util/bytes.h"
#include "util/sha256.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace sa_net
{
    using Key = std::array<uint8_t, 32>;

    namespace seal
    {
        constexpr size_t kTagBytes = 16, kCounterBytes = 8, kOverhead = kTagBytes + kCounterBytes;

        inline Key digest(sa_util::Sha256 &s)
        {
            const std::string hex = s.hex();
            auto nibble = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
            Key k;
            for (size_t i = 0; i < k.size(); ++i)
                k[i] = static_cast<uint8_t>(nibble(hex[2 * i]) << 4 | nibble(hex[2 * i + 1]));
            return k;
        }
        // HMAC-SHA256; `key` up to 64 bytes
        class Hmac
        {
        public:
            Hmac(const uint8_t *key, size_t n)
            {
                uint8_t in[64] = {};
                std::memcpy(in, key, n < 64 ? n : 64);
                for (size_t i = 0; i < 64; ++i)
                    m_out[i] = in[i] ^ 0x5C, in[i] ^= 0x36;
                m_inner.update(in, 64);
            }
            Hmac &add(const void *p, size_t n) { return m_inner.update(static_cast<const uint8_t *>(p), n), *this; }
            Key done()
            {
                const Key inner = digest(m_inner);
                sa_util::Sha256 s;
                s.update(m_out, 64);
                s.update(inner.data(), inner.size());
                return digest(s);
            }

        private:
            sa_util::Sha256 m_inner;
            uint8_t m_out[64];
        };
        // PBKDF2-HMAC-SHA256, 32 bytes: slow on purpose, so that trying out codes takes long
        inline Key stretch(const std::string &secret, const uint8_t *salt, size_t saltBytes, int rounds)
        {
            const auto *p = reinterpret_cast<const uint8_t *>(secret.data());
            const uint8_t one[4] = {0, 0, 0, 1};
            Key u = Hmac(p, secret.size()).add(salt, saltBytes).add(one, 4).done(), k = u;
            for (int i = 1; i < rounds; ++i)
            {
                u = Hmac(p, secret.size()).add(u.data(), u.size()).done();
                for (size_t b = 0; b < k.size(); ++b)
                    k[b] ^= u[b];
            }
            return k;
        }

        inline void chachaBlock(const Key &key, uint32_t counter, const uint8_t nonce[12], uint8_t out[64])
        {
            uint32_t s[16] = {0x61707865, 0x3320646E, 0x79622D32, 0x6B206574}, w[16];
            for (int i = 0; i < 8; ++i)
                s[4 + i] = sa_util::le32(key.data() + 4 * i);
            s[12] = counter;
            for (int i = 0; i < 3; ++i)
                s[13 + i] = sa_util::le32(nonce + 4 * i);
            std::memcpy(w, s, sizeof w);
            auto rotl = [](uint32_t v, int n) { return v << n | v >> (32 - n); };
            auto quarter = [&](int a, int b, int c, int d) {
                w[a] += w[b], w[d] = rotl(w[d] ^ w[a], 16);
                w[c] += w[d], w[b] = rotl(w[b] ^ w[c], 12);
                w[a] += w[b], w[d] = rotl(w[d] ^ w[a], 8);
                w[c] += w[d], w[b] = rotl(w[b] ^ w[c], 7);
            };
            for (int i = 0; i < 10; ++i)
            {
                quarter(0, 4, 8, 12), quarter(1, 5, 9, 13), quarter(2, 6, 10, 14), quarter(3, 7, 11, 15);
                quarter(0, 5, 10, 15), quarter(1, 6, 11, 12), quarter(2, 7, 8, 13), quarter(3, 4, 9, 14);
            }
            for (int i = 0; i < 16; ++i)
            {
                const uint32_t v = w[i] + s[i];
                for (int b = 0; b < 4; ++b)
                    out[4 * i + b] = static_cast<uint8_t>(v >> (8 * b));
            }
        }
        inline void chacha(const Key &key, const uint8_t nonce[12], uint8_t *p, size_t n) // in place, from block 1
        {
            uint8_t block[64];
            for (size_t i = 0; i < n; ++i)
            {
                if (i % 64 == 0)
                    chachaBlock(key, static_cast<uint32_t>(1 + i / 64), nonce, block);
                p[i] ^= block[i % 64];
            }
        }

        // Poly1305 with 26 bit limbs
        inline std::array<uint8_t, 16> poly1305(const uint8_t key[32], const std::vector<uint8_t> &m)
        {
            const uint32_t r[5] = {sa_util::le32(key) & 0x3FFFFFF, sa_util::le32(key + 3) >> 2 & 0x3FFFF03, sa_util::le32(key + 6) >> 4 & 0x3FFC0FF,
                                   sa_util::le32(key + 9) >> 6 & 0x3F03FFF, sa_util::le32(key + 12) >> 8 & 0x00FFFFF};
            uint32_t h[5] = {};
            for (size_t at = 0; at < m.size(); at += 16)
            {
                uint8_t b[17] = {};
                const size_t n = m.size() - at < 16 ? m.size() - at : 16;
                std::memcpy(b, m.data() + at, n);
                b[n] = 1;
                h[0] += sa_util::le32(b) & 0x3FFFFFF;
                h[1] += sa_util::le32(b + 3) >> 2 & 0x3FFFFFF;
                h[2] += sa_util::le32(b + 6) >> 4 & 0x3FFFFFF;
                h[3] += sa_util::le32(b + 9) >> 6 & 0x3FFFFFF;
                h[4] += sa_util::le32(b + 12) >> 8 | static_cast<uint32_t>(b[16]) << 24;
                uint64_t d[5] = {};
                for (int i = 0; i < 5; ++i)
                    for (int k = 0; k < 5; ++k)
                        d[(i + k) % 5] += static_cast<uint64_t>(h[i]) * r[k] * (i + k >= 5 ? 5u : 1u);
                uint64_t carry = 0;
                for (int i = 0; i < 5; ++i)
                    d[i] += carry, h[i] = static_cast<uint32_t>(d[i]) & 0x3FFFFFF, carry = d[i] >> 26;
                carry = h[0] + carry * 5;
                h[0] = static_cast<uint32_t>(carry) & 0x3FFFFFF;
                h[1] += static_cast<uint32_t>(carry >> 26);
            }
            uint32_t c = 0;
            for (int round = 0; round < 2; ++round)
            {
                for (int i = 0; i < 5; ++i)
                    h[i] += c, c = h[i] >> 26, h[i] &= 0x3FFFFFF;
                c *= 5;
            }
            h[0] += c;
            // h - (2^130 - 5) when that is not negative, without a branch on the value
            uint32_t g[5];
            c = 5;
            for (int i = 0; i < 5; ++i)
                g[i] = h[i] + c, c = g[i] >> 26, g[i] &= 0x3FFFFFF;
            const uint32_t take = 0u - c;
            for (int i = 0; i < 5; ++i)
                h[i] = (h[i] & ~take) | (g[i] & take);
            const uint32_t words[4] = {h[0] | h[1] << 26, h[1] >> 6 | h[2] << 20, h[2] >> 12 | h[3] << 14, h[3] >> 18 | h[4] << 8};
            std::array<uint8_t, 16> tag;
            uint64_t sum = 0;
            for (int i = 0; i < 4; ++i)
            {
                sum += static_cast<uint64_t>(words[i]) + sa_util::le32(key + 16 + 4 * i);
                for (int b = 0; b < 4; ++b)
                    tag[static_cast<size_t>(4 * i + b)] = static_cast<uint8_t>(sum >> (8 * b));
                sum >>= 32;
            }
            return tag;
        }
        inline bool equalBytes(const uint8_t *a, const uint8_t *b, size_t n) // takes as long for a wrong first byte as for a wrong last one
        {
            uint8_t d = 0;
            for (size_t i = 0; i < n; ++i)
                d |= a[i] ^ b[i];
            return d == 0;
        }
        // the tag over `aad` and the encrypted bytes
        inline std::array<uint8_t, 16> sealTag(const Key &key, const uint8_t nonce[12], const uint8_t *aad, size_t aadBytes, const uint8_t *c, size_t n)
        {
            uint8_t block[64];
            chachaBlock(key, 0, nonce, block);
            std::vector<uint8_t> m(aad, aad + aadBytes);
            m.resize((m.size() + 15) / 16 * 16);
            m.insert(m.end(), c, c + n);
            m.resize((m.size() + 15) / 16 * 16);
            sa_util::putLe64(m, aadBytes);
            sa_util::putLe64(m, n);
            return poly1305(block, m);
        }

        // A datagram whose first `headBytes` stay readable (but cannot be changed), the rest encrypted: head | counter | rest | tag.
        // The same counter must never be used twice with one key.
        inline std::vector<uint8_t> sealUp(const Key &key, uint64_t counter, const std::vector<uint8_t> &plain, size_t headBytes)
        {
            std::vector<uint8_t> o(plain.begin(), plain.begin() + static_cast<std::ptrdiff_t>(headBytes));
            sa_util::putLe64(o, counter);
            uint8_t nonce[12] = {};
            std::memcpy(nonce + 4, o.data() + headBytes, 8);
            o.insert(o.end(), plain.begin() + static_cast<std::ptrdiff_t>(headBytes), plain.end());
            uint8_t *body = o.data() + headBytes + kCounterBytes;
            const size_t n = plain.size() - headBytes;
            chacha(key, nonce, body, n);
            const auto tag = sealTag(key, nonce, o.data(), headBytes, body, n);
            o.insert(o.end(), tag.begin(), tag.end());
            return o;
        }
        // false: not made with this key, or changed on the way
        inline bool openSealed(const Key &key, const uint8_t *p, size_t n, size_t headBytes, uint64_t &counter, std::vector<uint8_t> &plain)
        {
            if (n < headBytes + kOverhead)
                return false;
            uint8_t nonce[12] = {};
            std::memcpy(nonce + 4, p + headBytes, 8);
            const uint8_t *body = p + headBytes + kCounterBytes;
            const size_t bytes = n - headBytes - kOverhead;
            if (!equalBytes(sealTag(key, nonce, p, headBytes, body, bytes).data(), body + bytes, kTagBytes))
                return false;
            counter = sa_util::le64(p + headBytes);
            plain.assign(p, p + headBytes);
            plain.insert(plain.end(), body, body + bytes);
            chacha(key, nonce, plain.data() + headBytes, bytes);
            return true;
        }
    }

    // One direction's counters: every number is taken once, late ones up to 63 behind the newest.
    class Replay
    {
    public:
        bool fresh(uint64_t n)
        {
            if (n > m_top)
            {
                const uint64_t by = n - m_top;
                m_seen = by > 63 ? 0 : m_seen << by;
                m_seen |= 1, m_top = n;
                return true;
            }
            const uint64_t back = m_top - n;
            if (n == 0 || back > 63 || (m_seen >> back & 1))
                return false;
            m_seen |= uint64_t{1} << back;
            return true;
        }

    private:
        uint64_t m_top = 0, m_seen = 0;
    };

    // a code as typed: capitals and digits, the rest left out
    inline std::string cleanCode(const std::string &typed)
    {
        std::string c;
        for (char x : typed)
        {
            if (x >= 'a' && x <= 'z')
                x = static_cast<char>(x - 'a' + 'A');
            if (((x >= 'A' && x <= 'Z') || (x >= '0' && x <= '9')) && c.size() < 32)
                c += x;
        }
        return c;
    }
}
