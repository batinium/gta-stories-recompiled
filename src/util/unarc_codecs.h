// [sa] Inside of the built-in archive reader (unarc.h): the codecs of .7z, each a Source over other Sources: LZMA, LZMA2, Deflate and
// Deflate64, BZip2, the filters for program code, Delta and BCJ2. The LZMA format is the one of the public-domain LZMA
// specification (Igor Pavlov); Deflate is RFC 1951. PPMd is in unarc_ppmd.h.
#pragma once

#include "util/unarc_io.h"

#include <array>

namespace sa_util::unarc
{
    // ---- LZMA ----
    // The range decoder: 11-bit probabilities, the adaptive binary coder of LZMA and BCJ2.
    struct RangeBits
    {
        uint32_t range = 0xFFFFFFFFu, code = 0;
        void init(Bytes &in)
        {
            range = 0xFFFFFFFFu;
            code = 0;
            if (in.need() != 0)
                damaged("a bad LZMA start");
            for (int i = 0; i < 4; ++i)
                code = (code << 8) | in.need();
        }
        void normalize(Bytes &in)
        {
            if (range < (1u << 24))
            {
                range <<= 8;
                code = (code << 8) | in.need();
            }
        }
        unsigned bit(uint16_t &prob, Bytes &in)
        {
            normalize(in);
            const uint32_t bound = (range >> 11) * prob;
            if (code < bound)
            {
                range = bound;
                prob = static_cast<uint16_t>(prob + ((2048 - prob) >> 5));
                return 0;
            }
            range -= bound;
            code -= bound;
            prob = static_cast<uint16_t>(prob - (prob >> 5));
            return 1;
        }
        uint32_t direct(unsigned n, Bytes &in)
        {
            uint32_t v = 0;
            while (n--)
            {
                normalize(in);
                range >>= 1;
                const uint32_t t = 0u - ((code - range) >> 31); // all ones: below, a 0 bit
                code -= range & ~t;
                v = (v << 1) + (t + 1);
            }
            return v;
        }
    };

    // The LZMA state machine, writing into a Window. Shared by the LZMA and LZMA2 streams.
    class LzmaCore
    {
    public:
        // the lc / lp / pb byte; false for one that cannot be
        bool setProps(uint8_t d, bool lzma2)
        {
            if (d >= 9 * 5 * 5)
                return false;
            m_lc = d % 9;
            d /= 9;
            m_lp = d % 5;
            m_pb = d / 5;
            if (lzma2 && m_lc + m_lp > 4)
                return false;
            m_lit.assign(size_t(0x300) << (m_lc + m_lp), kHalf);
            return true;
        }
        void resetState()
        {
            std::fill(m_lit.begin(), m_lit.end(), kHalf);
            m_p = Probs();
            m_state = 0;
            m_rep[0] = m_rep[1] = m_rep[2] = m_rep[3] = 0;
            m_len = 0;
        }
        void start(Bytes &in) { m_rc.init(in); }
        bool ended() const { return m_ended; }
        bool pending() const { return m_len != 0; }
        bool clean() const { return m_rc.code == 0; } // after the last symbol
        void finish(Bytes &in) { m_rc.normalize(in); }

        // Puts `n` bytes into the window (fewer only after the end mark)
        void run(Window &w, Bytes &in, size_t n)
        {
            RangeBits rc = m_rc; // in registers for the loop
            unsigned state = m_state;
            uint32_t rep0 = m_rep[0];
            const uint32_t pbMask = (1u << m_pb) - 1, lpMask = (1u << m_lp) - 1;
            Probs &p = m_p;
            while (n)
            {
                if (m_len)
                {
                    const size_t k = std::min<size_t>(n, m_len);
                    w.copy(uint64_t(rep0) + 1, k);
                    m_len -= static_cast<uint32_t>(k);
                    n -= k;
                    continue;
                }
                const unsigned pos = static_cast<uint32_t>(w.history()) & pbMask;
                if (!rc.bit(p.isMatch[state][pos], in))
                {
                    const unsigned prev = w.history() ? w.back(1) : 0;
                    uint16_t *lit = &m_lit[size_t(0x300) * (((static_cast<uint32_t>(w.history()) & lpMask) << m_lc) + (prev >> (8 - m_lc)))];
                    unsigned sym = 1;
                    if (state >= 7)
                    {
                        if (!w.reaches(uint64_t(rep0) + 1))
                            damaged("a copy from before the start");
                        unsigned match = w.back(size_t(rep0) + 1);
                        do
                        {
                            const unsigned mb = (match >> 7) & 1;
                            match <<= 1;
                            const unsigned b = rc.bit(lit[((1 + mb) << 8) + sym], in);
                            sym = (sym << 1) | b;
                            if (mb != b)
                                break;
                        } while (sym < 0x100);
                    }
                    while (sym < 0x100)
                        sym = (sym << 1) | rc.bit(lit[sym], in);
                    w.put(static_cast<uint8_t>(sym));
                    --n;
                    state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
                    continue;
                }
                uint32_t len;
                if (!rc.bit(p.isRep[state], in))
                {
                    m_rep[3] = m_rep[2];
                    m_rep[2] = m_rep[1];
                    m_rep[1] = rep0;
                    len = length(p.len, pos, rc, in);
                    state = state < 7 ? 7 : 10;
                    unsigned slot = tree(p.slot[std::min<uint32_t>(len, 3)], 6, rc, in);
                    rep0 = slot;
                    if (slot >= 4)
                    {
                        const unsigned bits = (slot >> 1) - 1;
                        rep0 = (2 | (slot & 1)) << bits;
                        if (slot < 14)
                            rep0 += reverse(p.pos + rep0 - slot, bits, rc, in);
                        else
                        {
                            rep0 += rc.direct(bits - 4, in) << 4;
                            rep0 += reverse(p.align, 4, rc, in);
                        }
                    }
                    if (rep0 == 0xFFFFFFFFu) // the end mark
                    {
                        m_ended = true;
                        break;
                    }
                }
                else
                {
                    if (!w.history())
                        damaged("a copy from before the start");
                    if (!rc.bit(p.isRepG0[state], in))
                    {
                        if (!rc.bit(p.isRep0Long[state][pos], in))
                        {
                            state = state < 7 ? 9 : 11;
                            w.copy(uint64_t(rep0) + 1, 1);
                            --n;
                            continue;
                        }
                    }
                    else
                    {
                        uint32_t dist;
                        if (!rc.bit(p.isRepG1[state], in))
                            dist = m_rep[1];
                        else
                        {
                            if (!rc.bit(p.isRepG2[state], in))
                                dist = m_rep[2];
                            else
                            {
                                dist = m_rep[3];
                                m_rep[3] = m_rep[2];
                            }
                            m_rep[2] = m_rep[1];
                        }
                        m_rep[1] = rep0;
                        rep0 = dist;
                    }
                    len = length(p.repLen, pos, rc, in);
                    state = state < 7 ? 8 : 11;
                }
                m_len = len + 2;
                if (!w.reaches(uint64_t(rep0) + 1))
                    damaged("a copy from before the start");
            }
            m_rc = rc;
            m_state = state;
            m_rep[0] = rep0;
        }

    private:
        static constexpr uint16_t kHalf = 1024;
        struct Len
        {
            uint16_t choice, choice2, low[16][8], mid[16][8], high[256];
        };
        struct Probs
        {
            uint16_t isMatch[12][16], isRep[12], isRepG0[12], isRepG1[12], isRepG2[12], isRep0Long[12][16];
            uint16_t slot[4][64], pos[1 + 128 - 14], align[16];
            Len len, repLen;
            Probs()
            {
                uint16_t *v = reinterpret_cast<uint16_t *>(this); // nothing but uint16_t
                std::fill(v, v + sizeof(Probs) / 2, kHalf);
            }
        };
        static unsigned tree(uint16_t *p, unsigned bits, RangeBits &rc, Bytes &in)
        {
            unsigned m = 1;
            for (unsigned i = 0; i < bits; ++i)
                m = (m << 1) | rc.bit(p[m], in);
            return m - (1u << bits);
        }
        static unsigned reverse(uint16_t *p, unsigned bits, RangeBits &rc, Bytes &in)
        {
            unsigned m = 1, v = 0;
            for (unsigned i = 0; i < bits; ++i)
            {
                const unsigned b = rc.bit(p[m], in);
                m = (m << 1) | b;
                v |= b << i;
            }
            return v;
        }
        static uint32_t length(Len &l, unsigned pos, RangeBits &rc, Bytes &in)
        {
            if (!rc.bit(l.choice, in))
                return tree(l.low[pos], 3, rc, in);
            if (!rc.bit(l.choice2, in))
                return 8 + tree(l.mid[pos], 3, rc, in);
            return 16 + tree(l.high, 8, rc, in);
        }
        unsigned m_lc = 0, m_lp = 0, m_pb = 0;
        std::vector<uint16_t> m_lit;
        Probs m_p;
        RangeBits m_rc;
        unsigned m_state = 0;
        uint32_t m_rep[4] = {}, m_len = 0;
        bool m_ended = false;
    };

    // Reads a decoder that writes into a Window: at most up to the ring's end at a time, so what was written is one piece.
    // produce(n) writes up to n bytes; none means the end.
    class WindowSource : public Source
    {
    public:
        size_t read(uint8_t *p, size_t n) override
        {
            size_t done = 0;
            while (done < n)
            {
                const size_t from = m_w.pos();
                const size_t k = std::min({n - done, m_w.size() - from, size_t(1) << 20});
                const uint64_t had = m_w.have();
                produce(k);
                const size_t got = static_cast<size_t>(m_w.have() - had);
                if (!got)
                    break;
                std::memcpy(p + done, m_w.at(from), got);
                done += got;
            }
            return done;
        }

    protected:
        virtual void produce(size_t n) = 0;
        Window m_w;
    };

    class LzmaSource final : public WindowSource
    {
    public:
        // `props`: the 5 bytes of the 7z coder; `out`: the unpacked size
        LzmaSource(Source &src, const std::vector<uint8_t> &props, uint64_t out, Budget &budget) : m_in(src), m_left(out)
        {
            if (props.size() != 5 || !m_core.setProps(props[0], false))
                damaged("bad LZMA settings");
            m_w.alloc(budget, std::min<uint64_t>(le32(&props[1]), out));
            m_core.start(m_in);
        }

    private:
        void produce(size_t n) override
        {
            n = static_cast<size_t>(std::min<uint64_t>(n, m_left));
            if (!n || m_core.ended())
                return;
            const uint64_t had = m_w.have();
            m_core.run(m_w, m_in, n);
            m_left -= m_w.have() - had;
        }
        Bytes m_in;
        uint64_t m_left;
        LzmaCore m_core;
    };

    class Lzma2Source final : public WindowSource
    {
    public:
        Lzma2Source(Source &src, const std::vector<uint8_t> &props, uint64_t out, Budget &budget) : m_in(src), m_chunkSource(*this), m_chunk(m_chunkSource)
        {
            if (props.size() != 1 || props[0] > 40)
                damaged("bad LZMA2 settings");
            const uint64_t dict = props[0] == 40 ? 0xFFFFFFFFull : uint64_t(2 | (props[0] & 1)) << (props[0] / 2 + 11);
            m_w.alloc(budget, std::min(dict, out));
        }

    private:
        // the packed bytes of one chunk, so that a broken chunk never reads into the next
        struct ChunkSource final : public Source
        {
            explicit ChunkSource(Lzma2Source &o) : owner(o) {}
            size_t read(uint8_t *p, size_t n) override
            {
                n = std::min(n, owner.m_packed);
                owner.m_in.need(p, n);
                owner.m_packed -= n;
                return n;
            }
            Lzma2Source &owner;
        };
        void produce(size_t n) override
        {
            while (!m_unpacked)
            {
                if (m_end)
                    return;
                header();
            }
            n = std::min(n, m_unpacked);
            if (m_stored)
            {
                uint8_t buf[4096];
                n = std::min(n, sizeof(buf));
                m_in.need(buf, n);
                for (size_t i = 0; i < n; ++i)
                    m_w.put(buf[i]);
            }
            else
            {
                m_core.run(m_w, m_chunk, n);
                if (m_core.ended() || (n == m_unpacked && m_core.pending()))
                    damaged("a bad LZMA2 block");
                uint8_t extra;
                if (n == m_unpacked)
                {
                    m_core.finish(m_chunk);
                    if (m_chunk.next(extra))
                        damaged("a bad LZMA2 block");
                }
            }
            m_unpacked -= n;
        }
        void header()
        {
            const uint8_t c = m_in.need();
            if (c == 0)
            {
                m_end = true;
                return;
            }
            if (c < 0x80)
            {
                if (c > 2)
                    damaged("a bad LZMA2 block");
                if (c == 1)
                {
                    m_w.forget();
                    m_needDict = false;
                }
                else if (m_needDict)
                    damaged("a bad LZMA2 block");
                m_stored = true;
                m_unpacked = (size_t(m_in.need()) << 8);
                m_unpacked += size_t(m_in.need()) + 1;
                // a stored block before the first LZMA one leaves its state to be set
                return;
            }
            m_stored = false;
            const unsigned reset = (c >> 5) & 3; // 0 nothing, 1 state, 2 state + settings, 3 the dictionary too
            if (reset == 3)
            {
                m_w.forget();
                m_needDict = false;
            }
            if (m_needDict || (reset < 2 && m_needProps) || (reset < 1 && m_needState))
                damaged("a bad LZMA2 block");
            m_unpacked = (size_t(c & 0x1F) << 16) | (size_t(m_in.need()) << 8);
            m_unpacked += size_t(m_in.need()) + 1;
            m_packed = size_t(m_in.need()) << 8;
            m_packed += size_t(m_in.need()) + 1;
            if (reset >= 2)
            {
                if (!m_core.setProps(m_in.need(), true))
                    damaged("a bad LZMA2 block");
                m_needProps = false;
            }
            if (reset >= 1)
            {
                m_core.resetState();
                m_needState = false;
            }
            m_core.start(m_chunk);
        }
        Bytes m_in;
        ChunkSource m_chunkSource;
        Bytes m_chunk;
        LzmaCore m_core;
        size_t m_unpacked = 0, m_packed = 0;
        bool m_stored = false, m_end = false, m_needDict = true, m_needProps = true, m_needState = true;
    };

    // ---- Deflate, Deflate64 ----
    class DeflateSource final : public WindowSource
    {
    public:
        DeflateSource(Source &src, bool is64, uint64_t out, Budget &budget) : m_in(src), m_64(is64), m_left(out) { m_w.alloc(budget, is64 ? 65536 : 32768); }
        // after the end: the 4 bytes behind the stream, highest first (a zlib stream's Adler-32)
        uint32_t trailer()
        {
            m_in.align();
            uint32_t v = 0;
            for (int i = 0; i < 4; ++i)
                v = (v << 8) | m_in.get(8);
            return v;
        }

    private:
        static uint32_t turn(uint32_t v) // 15 bits, the other way round
        {
            v = ((v & 0x5555) << 1) | ((v >> 1) & 0x5555);
            v = ((v & 0x3333) << 2) | ((v >> 2) & 0x3333);
            v = ((v & 0x0F0F) << 4) | ((v >> 4) & 0x0F0F);
            v = ((v & 0x00FF) << 8) | ((v >> 8) & 0x00FF);
            return (v & 0xFFFF) >> 1;
        }
        unsigned symbol(const Huffman<15> &h) { return h.decode(m_in, turn(m_in.peek(15))); }
        void tables()
        {
            uint8_t len[320] = {};
            if (m_type == 1)
            {
                for (int i = 0; i < 288; ++i)
                    len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                for (int i = 288; i < 320; ++i)
                    len[i] = 5;
                m_lit.build(len, 288);
                m_dist.build(len + 288, 32);
                return;
            }
            static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            const unsigned lits = m_in.get(5) + 257, dists = m_in.get(5) + 1, lens = m_in.get(4) + 4;
            uint8_t pre[19] = {};
            for (unsigned i = 0; i < lens; ++i)
                pre[order[i]] = static_cast<uint8_t>(m_in.get(3));
            Huffman<15> h;
            h.build(pre, 19);
            for (unsigned i = 0; i < lits + dists;)
            {
                const unsigned s = symbol(h);
                if (s < 16)
                {
                    len[i++] = static_cast<uint8_t>(s);
                    continue;
                }
                if (s == 16 && !i)
                    damaged("a bad code table");
                const uint8_t v = s == 16 ? len[i - 1] : 0;
                unsigned n = s == 16 ? 3 + m_in.get(2) : s == 17 ? 3 + m_in.get(3) : 11 + m_in.get(7);
                if (n > lits + dists - i)
                    damaged("a bad code table");
                while (n--)
                    len[i++] = v;
            }
            m_lit.build(len, lits);
            m_dist.build(len + lits, dists);
        }
        void produce(size_t n) override
        {
            n = static_cast<size_t>(std::min<uint64_t>(n, m_left));
            const uint64_t stop = m_w.have() + n;
            m_left -= n;
            while (m_w.have() < stop)
            {
                if (m_len) // the rest of a copy
                {
                    const size_t k = static_cast<size_t>(std::min<uint64_t>(stop - m_w.have(), m_len));
                    m_w.copy(m_back, k);
                    m_len -= static_cast<uint32_t>(k);
                    continue;
                }
                if (m_type < 0)
                {
                    if (m_last)
                    {
                        m_left += stop - m_w.have();
                        return;
                    }
                    m_last = m_in.get(1) != 0;
                    m_type = static_cast<int>(m_in.get(2));
                    if (m_type == 3)
                        damaged("a bad Deflate block");
                    if (m_type == 0)
                    {
                        m_in.align();
                        m_stored = m_in.get(16);
                        if ((m_stored ^ 0xFFFFu) != m_in.get(16))
                            damaged("a bad Deflate block");
                    }
                    else
                        tables();
                }
                if (m_type == 0)
                {
                    if (!m_stored)
                    {
                        m_type = -1;
                        continue;
                    }
                    m_w.put(static_cast<uint8_t>(m_in.get(8)));
                    --m_stored;
                    continue;
                }
                const unsigned s = symbol(m_lit);
                if (s < 256)
                    m_w.put(static_cast<uint8_t>(s));
                else if (s == 256)
                    m_type = -1;
                else
                {
                    if (s > 285)
                        damaged("a bad Deflate block");
                    const uint32_t len = s < 285 ? 3 + slotLength(m_in, s - 257) : m_64 ? 3 + m_in.get(16) : 258;
                    const unsigned d = symbol(m_dist);
                    if (d >= (m_64 ? 32u : 30u))
                        damaged("a bad Deflate block");
                    const unsigned bits = d < 4 ? 0 : (d >> 1) - 1;
                    m_back = 1 + (d < 4 ? d : (2 | (d & 1)) << bits) + m_in.get(bits);
                    m_len = len;
                }
            }
        }
        Bits<false> m_in;
        bool m_64, m_last = false;
        uint64_t m_left;
        int m_type = -1; // the block we are in: 0 stored, 1 fixed, 2 its own tables; -1: between two
        uint32_t m_stored = 0, m_len = 0, m_back = 0;
        Huffman<15> m_lit, m_dist;
    };

    // ---- BZip2 ----
    class Bzip2Source final : public Source
    {
    public:
        // `check`: compare each block's own CRC (.7z has a better one of the whole file)
        Bzip2Source(Source &src, Budget &budget, bool check = false) : m_in(src), m_check(check) { m_mem.alloc(budget, size_t(kBlock) * 900000); }
        size_t read(uint8_t *p, size_t n) override
        {
            size_t done = 0;
            while (done < n)
            {
                if (m_repeat)
                {
                    const size_t k = std::min<size_t>(n - done, m_repeat);
                    std::memset(p + done, m_last, k);
                    sum(p + done, k);
                    done += k;
                    m_repeat -= static_cast<unsigned>(k);
                    continue;
                }
                if (!m_count && (m_ended || !block()))
                    break;
                const uint32_t v = tt(m_next);
                const uint8_t b = static_cast<uint8_t>(v);
                m_next = v >> 8;
                --m_count;
                if (m_same == 4) // after four equal bytes comes a count of more
                {
                    m_repeat = b;
                    m_same = 0;
                    continue;
                }
                m_same = m_same && b == m_last ? m_same + 1 : 1;
                m_last = b;
                p[done] = b;
                sum(p + done++, 1);
            }
            return done;
        }

    private:
        static constexpr int kBlock = 4;
        // BZip2's CRC-32: the usual polynomial, the highest bit first
        void sum(const uint8_t *p, size_t n)
        {
            if (!m_check)
                return;
            static const std::array<uint32_t, 256> table = [] {
                std::array<uint32_t, 256> t{};
                for (uint32_t i = 0; i < 256; ++i)
                {
                    t[i] = i << 24;
                    for (int k = 0; k < 8; ++k)
                        t[i] = (t[i] << 1) ^ (t[i] >> 31 ? 0x04C11DB7u : 0u);
                }
                return t;
            }();
            for (size_t i = 0; i < n; ++i)
                m_sum = (m_sum << 8) ^ table[(m_sum >> 24) ^ p[i]];
        }
        uint32_t &tt(uint32_t i) { return reinterpret_cast<uint32_t *>(m_mem.data())[i]; }
        // the next block into the table; false at the end
        bool block()
        {
            for (;;)
            {
                if (!m_open)
                {
                    uint32_t head = m_in.get(8);
                    head = (head << 16) | m_in.get(16);
                    const uint32_t level = m_in.get(8);
                    if (head != 0x425A68 || level < '1' || level > '9')
                        damaged("a bad BZip2 block");
                    m_most = (level - '0') * 100000;
                    m_open = true;
                }
                if (m_check && m_any && ~m_sum != m_want) // the block before this one
                    damaged("a wrong checksum");
                const uint32_t a = m_in.get(24), b = m_in.get(24);
                m_want = m_in.get(32); // the block's or, at the end, the stream's
                m_sum = 0xFFFFFFFFu;
                m_any = true;
                if (a == 0x177245 && b == 0x385090)
                {
                    m_ended = true;
                    m_in.align();
                    return false; // one stream: 7-Zip writes no more
                }
                if (a != 0x314159 || b != 0x265359)
                    damaged("a bad BZip2 block");
                fill();
                if (m_count)
                    return true;
            }
        }
        void fill()
        {
            if (m_in.get(1))
                unsupported("it uses an old BZip2 form that cannot be unpacked here");
            const uint32_t origin = m_in.get(24);
            uint8_t seq[256];
            unsigned used = 0;
            const uint32_t groups16 = m_in.get(16);
            for (unsigned i = 0; i < 16; ++i)
                if (groups16 & (0x8000u >> i))
                {
                    const uint32_t bits = m_in.get(16);
                    for (unsigned j = 0; j < 16; ++j)
                        if (bits & (0x8000u >> j))
                            seq[used++] = static_cast<uint8_t>(i * 16 + j);
                }
            const unsigned tables = m_in.get(3), selectors = m_in.get(15);
            if (!used || tables < 2 || tables > 6 || !selectors)
                damaged("a bad BZip2 block");
            std::vector<uint8_t> sel(selectors);
            uint8_t order[6] = {0, 1, 2, 3, 4, 5};
            for (uint8_t &s : sel)
            {
                unsigned j = 0;
                while (m_in.get(1))
                    if (++j >= tables)
                        damaged("a bad BZip2 block");
                s = order[j];
                for (; j; --j)
                    order[j] = order[j - 1];
                order[0] = s;
            }
            const unsigned symbols = used + 2;
            for (unsigned t = 0; t < tables; ++t)
            {
                uint8_t len[258];
                int l = static_cast<int>(m_in.get(5));
                for (unsigned i = 0; i < symbols; ++i)
                {
                    for (;;)
                    {
                        if (l < 1 || l > 20)
                            damaged("a bad BZip2 block");
                        if (!m_in.get(1))
                            break;
                        l += m_in.get(1) ? -1 : 1;
                    }
                    len[i] = static_cast<uint8_t>(l);
                }
                m_code[t].build(len, symbols);
            }
            uint32_t freq[256] = {}, count = 0, run = 0, weight = 1;
            size_t group = 0;
            unsigned left = 0;
            const Huffman<20> *code = nullptr;
            for (;;)
            {
                if (!left)
                {
                    if (group >= sel.size())
                        damaged("a bad BZip2 block");
                    code = &m_code[sel[group++]];
                    left = 50;
                }
                --left;
                const unsigned s = code->get(m_in);
                if (s <= 1)
                {
                    if (weight > (1u << 20))
                        damaged("a bad BZip2 block");
                    run += weight << s;
                    weight <<= 1;
                    continue;
                }
                if (run)
                {
                    if (run > m_most - count)
                        damaged("a bad BZip2 block");
                    freq[seq[0]] += run;
                    while (run)
                    {
                        tt(count++) = seq[0];
                        --run;
                    }
                }
                weight = 1;
                if (s == symbols - 1)
                    break;
                const unsigned k = s - 1; // moved to the front
                const uint8_t b = seq[k];
                std::memmove(seq + 1, seq, k);
                seq[0] = b;
                if (count >= m_most)
                    damaged("a bad BZip2 block");
                ++freq[b];
                tt(count++) = b;
            }
            if (count && origin >= count)
                damaged("a bad BZip2 block");
            uint32_t at[256], sum = 0;
            for (unsigned i = 0; i < 256; ++i)
            {
                at[i] = sum;
                sum += freq[i];
            }
            for (uint32_t i = 0; i < count; ++i)
                tt(at[tt(i) & 0xFF]++) |= i << 8;
            m_count = count;
            m_next = count ? tt(origin) >> 8 : 0;
            m_same = 0;
        }
        Bits<true> m_in;
        Block m_mem;
        std::array<Huffman<20>, 6> m_code;
        bool m_open = false, m_ended = false, m_check, m_any = false;
        uint32_t m_sum = 0, m_want = 0;
        uint32_t m_most = 0, m_count = 0, m_next = 0;
        unsigned m_same = 0, m_repeat = 0;
        uint8_t m_last = 0;
    };

    // ---- filters ----
    // Undo what a packer did to the jump targets in program code. `pos`: how many bytes came before `p`. Each gives back how many
    // bytes are finished; the rest (a few) comes again with more behind it. The x86 one is in two forms (7z here, RAR in unarc_rar.h).
    struct X86State
    {
        uint32_t mask = 0;
    };
    inline size_t undoX86(uint8_t *data, size_t size, uint32_t pos, X86State &st)
    {
        static const bool allowed[8] = {true, true, true, false, true, false, false, false};
        static const uint8_t number[8] = {0, 1, 2, 2, 3, 3, 3, 3};
        const auto ends = [](uint8_t b) { return b == 0 || b == 0xFF; };
        if (size < 5)
            return 0;
        size_t at = 0, prev = ~size_t(0);
        uint32_t mask = st.mask & 7;
        const size_t limit = size - 4;
        for (;;)
        {
            while (at < limit && (data[at] & 0xFE) != 0xE8)
                ++at;
            if (at >= limit)
                break;
            uint8_t *p = data + at;
            const size_t gap = at - prev;
            if (gap > 3)
                mask = 0;
            else
            {
                mask = (mask << (gap - 1)) & 7;
                if (mask && (!allowed[mask] || ends(p[4 - number[mask]])))
                {
                    prev = at++;
                    mask = ((mask << 1) & 7) | 1;
                    continue;
                }
            }
            prev = at;
            if (!ends(p[4]))
            {
                mask = ((mask << 1) & 7) | 1;
                ++at;
                continue;
            }
            uint32_t src = le32(p + 1), dest;
            for (;;)
            {
                dest = src - (pos + static_cast<uint32_t>(at) + 5);
                if (!mask)
                    break;
                const unsigned shift = number[mask] * 8u;
                if (!ends(static_cast<uint8_t>(dest >> (24 - shift))))
                    break;
                src = dest ^ ((1u << (32 - shift)) - 1);
            }
            setLe32(p + 1, (dest & 0x01FFFFFF) | (0u - (dest & 0x01000000)));
            at += 5;
        }
        const size_t gap = at - prev;
        st.mask = gap > 3 ? 0 : (mask << (gap - 1)) & 7;
        return at;
    }
    inline size_t undoArm(uint8_t *data, size_t size, uint32_t pos)
    {
        size_t i = 0;
        for (; i + 4 <= size; i += 4)
            if (data[i + 3] == 0xEB)
            {
                const uint32_t v = le32(data + i);
                setLe32(data + i, (v & 0xFF000000u) | ((v - ((pos + static_cast<uint32_t>(i) + 8) >> 2)) & 0x00FFFFFFu));
            }
        return i;
    }
    inline size_t undoArmThumb(uint8_t *data, size_t size, uint32_t pos)
    {
        size_t i = 0;
        for (; i + 4 <= size; i += 2)
            if ((data[i + 1] & 0xF8) == 0xF0 && (data[i + 3] & 0xF8) == 0xF8)
            {
                uint32_t v = (uint32_t(data[i + 1] & 7) << 19) | (uint32_t(data[i]) << 11) | (uint32_t(data[i + 3] & 7) << 8) | data[i + 2];
                v -= (pos + static_cast<uint32_t>(i) + 4) >> 1;
                data[i + 1] = static_cast<uint8_t>(0xF0 | ((v >> 19) & 7));
                data[i] = static_cast<uint8_t>(v >> 11);
                data[i + 3] = static_cast<uint8_t>(0xF8 | ((v >> 8) & 7));
                data[i + 2] = static_cast<uint8_t>(v);
                i += 2;
            }
        return i;
    }
    inline size_t undoArm64(uint8_t *data, size_t size, uint32_t pos)
    {
        size_t i = 0;
        for (; i + 4 <= size; i += 4)
        {
            const uint32_t v = le32(data + i), pc = pos + static_cast<uint32_t>(i);
            if ((v >> 26) == 0x25) // BL
                setLe32(data + i, 0x94000000u | ((v - (pc >> 2)) & 0x03FFFFFFu));
            else if ((v & 0x9F000000u) == 0x90000000u) // ADRP, where it reaches at most 512 MB
            {
                const uint32_t page = ((v >> 29) & 3) | ((v >> 3) & 0x001FFFFCu);
                if ((page + 0x00020000u) & 0x001C0000u)
                    continue;
                const uint32_t to = page - (pc >> 12);
                setLe32(data + i, (v & 0x9000001Fu) | ((to & 3) << 29) | ((to & 0x0003FFFCu) << 3) | ((0u - (to & 0x00020000u)) & 0x00E00000u));
            }
        }
        return i;
    }
    inline void setBe32(uint8_t *p, uint32_t v)
    {
        p[0] = static_cast<uint8_t>(v >> 24);
        p[1] = static_cast<uint8_t>(v >> 16);
        p[2] = static_cast<uint8_t>(v >> 8);
        p[3] = static_cast<uint8_t>(v);
    }
    inline size_t undoPpc(uint8_t *data, size_t size, uint32_t pos)
    {
        size_t i = 0;
        for (; i + 4 <= size; i += 4)
            if (const uint32_t v = be32(data + i); (v & 0xFC000003u) == 0x48000001u)
                setBe32(data + i, 0x48000001u | ((v - (pos + static_cast<uint32_t>(i))) & 0x03FFFFFCu));
        return i;
    }
    inline size_t undoSparc(uint8_t *data, size_t size, uint32_t pos)
    {
        size_t i = 0;
        for (; i + 4 <= size; i += 4)
            if (uint32_t v = be32(data + i); (v >> 22) == 0x100 || (v >> 22) == 0x1FF)
            {
                v = ((v << 2) - (pos + static_cast<uint32_t>(i))) >> 2;
                setBe32(data + i, (((0u - ((v >> 22) & 1)) << 22) & 0x3FFFFFFFu) | (v & 0x3FFFFFu) | 0x40000000u);
            }
        return i;
    }

    enum class Branch
    {
        X86,
        Arm,
        ArmThumb,
        Arm64,
        Ppc,
        Sparc
    };
    class BranchSource final : public Source
    {
    public:
        BranchSource(Source &src, Branch kind) : m_src(src), m_kind(kind), m_buf(1 << 16) {}
        size_t read(uint8_t *p, size_t n) override
        {
            size_t done = 0;
            while (done < n)
            {
                if (m_at == m_ready)
                {
                    if (!fill())
                        break;
                }
                const size_t k = std::min(n - done, m_ready - m_at);
                std::memcpy(p + done, &m_buf[m_at], k);
                m_at += k;
                done += k;
            }
            return done;
        }

    private:
        bool fill()
        {
            std::memmove(m_buf.data(), m_buf.data() + m_at, m_end - m_at); // the few bytes not finished yet
            m_end -= m_at;
            m_at = m_ready = 0;
            while (!m_eof && m_end < m_buf.size())
            {
                const size_t got = m_src.read(&m_buf[m_end], m_buf.size() - m_end);
                if (!got)
                    m_eof = true;
                m_end += got;
            }
            uint8_t *d = m_buf.data();
            switch (m_kind)
            {
            case Branch::X86: m_ready = undoX86(d, m_end, m_pos, m_x86); break;
            case Branch::Arm: m_ready = undoArm(d, m_end, m_pos); break;
            case Branch::ArmThumb: m_ready = undoArmThumb(d, m_end, m_pos); break;
            case Branch::Arm64: m_ready = undoArm64(d, m_end, m_pos); break;
            case Branch::Ppc: m_ready = undoPpc(d, m_end, m_pos); break;
            case Branch::Sparc: m_ready = undoSparc(d, m_end, m_pos); break;
            }
            m_pos += static_cast<uint32_t>(m_ready);
            if (m_eof) // the last bytes stay as they are
                m_ready = m_end;
            return m_ready != 0;
        }
        Source &m_src;
        Branch m_kind;
        std::vector<uint8_t> m_buf;
        size_t m_at = 0, m_ready = 0, m_end = 0; // taken, finished, filled
        uint32_t m_pos = 0;
        X86State m_x86;
        bool m_eof = false;
    };

    class DeltaSource final : public Source
    {
    public:
        DeltaSource(Source &src, unsigned distance) : m_src(src), m_distance(distance) {}
        size_t read(uint8_t *p, size_t n) override
        {
            n = m_src.read(p, n);
            for (size_t i = 0; i < n; ++i)
            {
                p[i] = m_last[m_at] = static_cast<uint8_t>(p[i] + m_last[m_at]);
                if (++m_at == m_distance)
                    m_at = 0;
            }
            return n;
        }

    private:
        Source &m_src;
        unsigned m_distance, m_at = 0; // 1..256
        uint8_t m_last[256] = {};
    };

    // x86 code in four streams: the code, the targets of calls, the targets of jumps, and the bits that say which ones were moved
    class Bcj2Source final : public Source
    {
    public:
        Bcj2Source(Source &code, Source &calls, Source &jumps, Source &bits, uint64_t out) : m_code(code), m_call(calls), m_jump(jumps), m_bits(bits), m_left(out)
        {
            std::fill(std::begin(m_prob), std::end(m_prob), uint16_t(1024));
            m_rc.init(m_bits);
        }
        size_t read(uint8_t *p, size_t n) override
        {
            n = static_cast<size_t>(std::min<uint64_t>(n, m_left));
            size_t done = 0;
            while (done < n)
            {
                if (m_held)
                {
                    p[done++] = static_cast<uint8_t>(m_target);
                    m_target >>= 8;
                    --m_held;
                    continue;
                }
                const uint8_t b = m_code.need();
                p[done++] = b;
                ++m_pos;
                const bool jump = (b & 0xFE) == 0xE8 || (m_prev == 0x0F && (b & 0xF0) == 0x80);
                if (!jump)
                {
                    m_prev = b;
                    continue;
                }
                if (m_left == done) // the last byte: no bit for it
                    break;
                if (!m_rc.bit(m_prob[b == 0xE8 ? m_prev : b == 0xE9 ? 256 : 257], m_bits))
                {
                    m_prev = b;
                    continue;
                }
                uint8_t t[4];
                (b == 0xE8 ? m_call : m_jump).need(t, 4);
                m_pos += 4;
                m_target = be32(t) - m_pos;
                m_prev = static_cast<uint8_t>(m_target >> 24);
                m_held = 4;
            }
            m_left -= done;
            return done;
        }

    private:
        Bytes m_code, m_call, m_jump, m_bits;
        uint64_t m_left;
        uint16_t m_prob[258];
        RangeBits m_rc;
        uint32_t m_pos = 0, m_target = 0;
        unsigned m_held = 0;
        uint8_t m_prev = 0;
    };

    // Gives exactly `size` bytes of a source; fewer is an error
    class ExactSource final : public Source
    {
    public:
        ExactSource(Source &src, uint64_t size) : m_src(src), m_left(size) {}
        size_t read(uint8_t *p, size_t n) override
        {
            n = static_cast<size_t>(std::min<uint64_t>(n, m_left));
            size_t done = 0;
            while (done < n)
            {
                const size_t k = m_src.read(p + done, n - done);
                if (!k)
                    damaged("it ends too early");
                done += k;
            }
            m_left -= done;
            return done;
        }

    private:
        Source &m_src;
        uint64_t m_left;
    };
}
