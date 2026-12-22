// [sa] Inside of the built-in archive reader (unarc.h): the two unpackers of RAR, written from the format as other free readers
// describe it (libarchive's BSD-licensed ones among them); nothing comes from the unrar sources. Rar3: "RAR 2.9", what WinRAR 3 and 4
// write and WinRAR 5+ as "RAR4". Rar5: the format since WinRAR 5. Both put LZ output into a Window, and run filters over blocks
// of it on the way out.
#pragma once

#include "util/crc32.h"
#include "util/unarc_ppmd.h"

#include <deque>
#include <functional>

namespace sa_util::unarc
{
    // ---- the filters ----
    enum class RarFilter
    {
        None, // a block only passed on
        X86,  // the targets of calls (E8)
        X86Jumps, // ... and of jumps (E8, E9)
        Arm,
        Delta,
        Rgb,
        Audio
    };
    struct RarBlock
    {
        uint64_t start = 0; // counted as the window counts
        uint32_t size = 0;
        RarFilter kind = RarFilter::None;
        uint32_t channels = 0, offset = 0; // Delta, Audio: channels; Rgb: bytes of a line, where its colours start
        bool wraps = false; // RAR 5 counts the place of a call in 24 bits, RAR 3 in 32
    };
    // `data` in place; `pos`: where the block starts in its file
    inline void runRarFilter(const RarBlock &b, std::vector<uint8_t> &data, std::vector<uint8_t> &tmp, uint32_t pos)
    {
        const size_t n = data.size();
        switch (b.kind)
        {
        case RarFilter::None:
            return;
        case RarFilter::X86:
        case RarFilter::X86Jumps:
            for (size_t i = 0; i + 5 <= n; ++i)
                if (data[i] == 0xE8 || (data[i] == 0xE9 && b.kind == RarFilter::X86Jumps))
                {
                    constexpr uint32_t k16M = 1u << 24;
                    const uint32_t v = le32(&data[i + 1]);
                    uint32_t here = pos + static_cast<uint32_t>(i) + 1;
                    if (b.wraps)
                        here %= k16M;
                    if (v < k16M)
                        setLe32(&data[i + 1], v - here);
                    else if ((v & 0x80000000u) && !((v + here) & 0x80000000u))
                        setLe32(&data[i + 1], v + k16M);
                    i += 4;
                }
            return;
        case RarFilter::Arm:
            for (size_t i = 0; i + 4 <= n; i += 4)
                if (data[i + 3] == 0xEB)
                {
                    const uint32_t v = le32(&data[i]);
                    setLe32(&data[i], 0xEB000000u | ((v - (pos + static_cast<uint32_t>(i)) / 4) & 0x00FFFFFFu));
                }
            return;
        case RarFilter::Delta:
        {
            tmp.resize(n);
            size_t src = 0;
            for (uint32_t c = 0; c < b.channels; ++c)
            {
                uint8_t last = 0;
                for (size_t i = c; i < n; i += b.channels)
                    tmp[i] = last = static_cast<uint8_t>(last - data[src++]);
            }
            data.swap(tmp);
            return;
        }
        case RarFilter::Rgb:
        {
            tmp.assign(n, 0);
            const size_t line = b.channels;
            size_t src = 0;
            for (size_t c = 0; c < 3; ++c)
            {
                int left = 0;
                for (size_t i = c; i < n; i += 3)
                {
                    int guess = left;
                    if (i >= line && line >= 3) // the neighbour nearest to left + up - corner
                    {
                        const int up = tmp[i - line + 3], corner = tmp[i - line];
                        const int dl = std::abs(up - corner), du = std::abs(left - corner), dc = std::abs(left + up - 2 * corner);
                        if (dl > du || dl > dc)
                            guess = du <= dc ? up : corner;
                    }
                    tmp[i] = static_cast<uint8_t>(guess - data[src++]);
                    left = tmp[i];
                }
            }
            for (size_t i = b.offset; i + 2 < n; i += 3)
            {
                tmp[i] = static_cast<uint8_t>(tmp[i] + tmp[i + 1]);
                tmp[i + 2] = static_cast<uint8_t>(tmp[i + 2] + tmp[i + 1]);
            }
            data.swap(tmp);
            return;
        }
        case RarFilter::Audio:
        {
            tmp.resize(n);
            size_t src = 0;
            for (uint32_t c = 0; c < b.channels; ++c)
            {
                int weight[3] = {}, delta[3] = {}, lastDelta = 0;
                uint32_t error[7] = {}, count = 0;
                uint8_t last = 0;
                for (size_t i = c; i < n; i += b.channels)
                {
                    const int d = static_cast<int8_t>(data[src++]);
                    delta[2] = delta[1];
                    delta[1] = lastDelta - delta[0];
                    delta[0] = lastDelta;
                    const int guess = (8 * last + weight[0] * delta[0] + weight[1] * delta[1] + weight[2] * delta[2]) >> 3;
                    const uint8_t v = static_cast<uint8_t>((guess & 0xFF) - d);
                    const int e = d * 8;
                    error[0] += static_cast<uint32_t>(std::abs(e));
                    for (int k = 0; k < 3; ++k)
                    {
                        error[1 + 2 * k] += static_cast<uint32_t>(std::abs(e - delta[k]));
                        error[2 + 2 * k] += static_cast<uint32_t>(std::abs(e + delta[k]));
                    }
                    lastDelta = static_cast<int8_t>(v - last);
                    tmp[i] = last = v;
                    if ((count++ & 31) == 0) // every 32 the weights move towards the smallest error
                    {
                        const size_t best = static_cast<size_t>(std::min_element(error, error + 7) - error);
                        std::fill(error, error + 7, 0u);
                        if (best)
                        {
                            int &w = weight[(best - 1) / 2];
                            if (best & 1)
                                w -= w >= -16;
                            else
                                w += w < 16;
                        }
                    }
                }
            }
            data.swap(tmp);
            return;
        }
        }
    }

    // ---- what both unpackers share ----
    constexpr uint64_t kMinWindow = 1u << 16; // room for what waits to go out and the longest copy (4 KB)
    using RarWrite = std::function<void(const uint8_t *, size_t)>;

    class RarOut // window -> filters -> the file
    {
    public:
        Window w;
        // a new file of `size` bytes begins at the window's present end
        void begin(uint64_t size, const RarWrite &write)
        {
            m_write = &write;
            m_left = size;
            m_fileStart = m_fed = w.have();
            m_blocks.clear();
            m_hold.clear();
        }
        void add(const RarBlock &b)
        {
            if (b.size > kMaxBlock || m_blocks.size() >= 8192 || (!m_blocks.empty() && b.start < m_blocks.back().start))
                damaged("a bad filter");
            if (b.size)
                m_blocks.push_back(b);
        }
        void room() // call after each symbol
        {
            if (w.have() - m_fed >= std::min<uint64_t>(w.size() / 2, 1u << 16))
                flush();
        }
        void flush()
        {
            uint64_t n = w.have() - m_fed;
            size_t from = w.pos() >= n ? static_cast<size_t>(w.pos() - n) : static_cast<size_t>(w.pos() + w.size() - n);
            while (n)
            {
                const size_t k = static_cast<size_t>(std::min<uint64_t>(n, w.size() - from));
                feed(w.at(from), k);
                n -= k;
                from = 0;
            }
        }
        // the file is complete (all its bytes are out)
        void end()
        {
            flush();
            if (m_left || !m_hold.empty())
                damaged("a file is too short");
        }
        uint64_t have() const { return w.have() - m_fileStart; } // bytes of this file so far, before the filters

        static constexpr uint32_t kMaxBlock = 1u << 22;

    private:
        void feed(const uint8_t *p, size_t n)
        {
            while (n)
            {
                if (m_blocks.empty() || m_blocks.front().start > m_fed)
                {
                    const size_t k = m_blocks.empty() ? n : static_cast<size_t>(std::min<uint64_t>(n, m_blocks.front().start - m_fed));
                    emit(p, k);
                    p += k;
                    n -= k;
                    m_fed += k;
                    continue;
                }
                const RarBlock b = m_blocks.front();
                if (b.start + m_hold.size() != m_fed)
                    damaged("a bad filter");
                const size_t k = std::min<size_t>(n, b.size - m_hold.size());
                m_hold.insert(m_hold.end(), p, p + k);
                p += k;
                n -= k;
                m_fed += k;
                if (m_hold.size() < b.size)
                    return;
                while (!m_blocks.empty() && m_blocks.front().start == b.start) // several filters on one block, in their order
                {
                    if (m_blocks.front().size != b.size)
                        damaged("a bad filter");
                    runRarFilter(m_blocks.front(), m_hold, m_tmp, static_cast<uint32_t>(b.start - m_fileStart));
                    m_blocks.pop_front();
                }
                emit(m_hold.data(), m_hold.size());
                m_hold.clear();
            }
        }
        void emit(const uint8_t *p, size_t n)
        {
            if (n > m_left)
                damaged("a file is too long");
            m_left -= n;
            if (n)
                (*m_write)(p, n);
        }
        const RarWrite *m_write = nullptr;
        uint64_t m_left = 0, m_fileStart = 0, m_fed = 0;
        std::deque<RarBlock> m_blocks;
        std::vector<uint8_t> m_hold, m_tmp;
    };

    using RarBits = Bits<true>;
    // the 20 code lengths in front of each table
    inline void readRarPre(RarBits &in, Huffman<15> &h)
    {
        uint8_t len[20] = {};
        for (unsigned i = 0; i < 20;)
        {
            const unsigned l = in.get(4);
            const unsigned zeros = l == 15 ? in.get(4) : 0;
            if (zeros)
                i += zeros + 2;
            else
                len[i++] = static_cast<uint8_t>(l);
        }
        h.build(len, 20);
    }
    // The code lengths of all tables of a block, packed with a code of their own; `added`: RAR 3 adds to the block's before
    inline void readRarLengths(RarBits &in, uint8_t *len, unsigned count, bool added)
    {
        Huffman<15> pre;
        readRarPre(in, pre);
        for (unsigned i = 0; i < count;)
        {
            const unsigned s = pre.get(in);
            if (s < 16)
            {
                len[i] = static_cast<uint8_t>(added ? (len[i] + s) & 15 : s);
                ++i;
                continue;
            }
            unsigned n = s & 1 ? in.get(7) + 11 : in.get(3) + 3;
            if (s < 18 && !i)
                damaged("a bad code table");
            const uint8_t v = s < 18 ? len[i - 1] : 0;
            for (; n && i < count; --n)
                len[i++] = v;
        }
    }

    // ---- RAR 3 / 4 ----
    class Rar3
    {
    public:
        Rar3(uint64_t window, Budget &budget) : m_budget(budget) { m_out.w.alloc(budget, std::max<uint64_t>(window, kMinWindow)); }

        // One file. `solid`: goes on from the one before.
        void unpack(Source &src, uint64_t size, bool solid, const RarWrite &write)
        {
            RarBits in(src);
            if (!solid)
            {
                m_out.w.clear();
                std::memset(m_len, 0, sizeof(m_len));
                std::fill(m_old, m_old + 4, 0);
                m_lastLen = m_lastDist = 0;
                m_haveTables = m_ppmd = m_modelReady = false;
                m_programs.clear();
                m_lastProgram = 0;
            }
            m_out.begin(size, write);
            if (!m_haveTables)
                tables(in);
            while (m_ppmd ? ppmd(in) : lz(in))
                m_out.room();
            m_out.end();
        }

    private:
        static constexpr unsigned kMain = 299, kDist = 60, kLow = 17, kRep = 28, kAll = kMain + kDist + kLow + kRep;

        struct Range // RAR's range decoder for PPMd
        {
            RarBits *in = nullptr;
            uint32_t low = 0, range = 0, code = 0;
            void init(RarBits &b)
            {
                in = &b;
                low = code = 0;
                range = 0xFFFFFFFFu;
                for (int i = 0; i < 4; ++i)
                    code = (code << 8) | in->get(8);
            }
            uint32_t threshold(uint32_t total)
            {
                if (!total || !(range /= total))
                    damaged("a broken PPMd stream");
                return code / range;
            }
            void take(uint32_t start, uint32_t size)
            {
                low += start * range;
                code -= start * range;
                range *= size;
                while (true)
                {
                    if ((low ^ (low + range)) >= (1u << 24))
                    {
                        if (range >= (1u << 15))
                            break;
                        range = (0u - low) & ((1u << 15) - 1);
                    }
                    code = (code << 8) | in->get(8);
                    range <<= 8;
                    low <<= 8;
                }
            }
            unsigned bit(uint32_t size0, uint32_t total)
            {
                const bool one = threshold(total) >= size0;
                one ? take(size0, total - size0) : take(0, size0);
                return one;
            }
        };

        void tables(RarBits &in)
        {
            in.align();
            m_ppmd = in.get(1) != 0;
            if (m_ppmd)
            {
                m_haveTables = false; // a file after this one starts with a block of its own
                const unsigned flags = in.get(7);
                uint32_t memory = 0;
                if (flags & 0x20)
                    memory = (in.get(8) + 1) << 20;
                m_escape = flags & 0x40 ? static_cast<int>(in.get(8)) : 2;
                if (flags & 0x20)
                {
                    unsigned order = (flags & 0x1F) + 1;
                    if (order > 16)
                        order = 16 + (order - 16) * 3;
                    if (order < 2)
                        damaged("a broken PPMd stream");
                    if (memory != m_memory)
                        m_model.alloc(m_budget, m_memory = memory);
                    m_model.start(order);
                    m_modelReady = true;
                }
                else if (!m_modelReady)
                    damaged("a broken PPMd stream");
                m_range.init(in);
                return;
            }
            if (!in.get(1))
                std::memset(m_len, 0, sizeof(m_len));
            readRarLengths(in, m_len, kAll, true);
            m_main.build(m_len, kMain);
            m_dist.build(m_len + kMain, kDist);
            m_low.build(m_len + kMain + kDist, kLow);
            m_rep.build(m_len + kMain + kDist + kLow, kRep);
            m_lastLow = m_lowRepeat = 0;
            m_haveTables = true;
        }
        void copy(uint32_t dist, uint32_t len) { m_out.w.copy(dist, len); }
        // the next symbols; false: the file ends here
        bool ppmd(RarBits &in)
        {
            const int s = m_model.symbol(m_range);
            if (s < 0)
                damaged("a broken PPMd stream");
            if (s != m_escape)
            {
                m_out.w.put(static_cast<uint8_t>(s));
                return true;
            }
            const auto more = [this] {
                const int v = m_model.symbol(m_range);
                if (v < 0)
                    damaged("a broken PPMd stream");
                return static_cast<uint32_t>(v);
            };
            switch (more())
            {
            case 0:
                tables(in);
                return true;
            case 2:
                return false;
            case 3:
                filter([&] { return more(); });
                return true;
            case 4:
            {
                uint32_t dist = more() << 16;
                dist |= more() << 8;
                dist |= more();
                copy(dist + 2, more() + 32);
                return true;
            }
            case 5:
                copy(1, more() + 4);
                return true;
            default:
                m_out.w.put(static_cast<uint8_t>(s));
                return true;
            }
        }
        bool lz(RarBits &in)
        {
            const unsigned s = m_main.get(in);
            if (s < 256)
            {
                m_out.w.put(static_cast<uint8_t>(s));
                return true;
            }
            uint32_t dist, len;
            if (s >= 271)
            {
                len = 3 + slotLength(in, s - 271);
                const unsigned d = m_dist.get(in);
                unsigned bits;
                if (d < 4)
                {
                    bits = 0;
                    dist = d;
                }
                else if (d < 34)
                {
                    bits = d / 2 - 1;
                    dist = (2u | (d & 1)) << bits;
                }
                else
                {
                    bits = d < 48 ? 16 : 18;
                    dist = d < 48 ? (d - 32) << 16 : (d - 44) << 18;
                }
                ++dist;
                if (d < 10)
                    dist += in.get(bits);
                else
                {
                    dist += in.get(bits - 4) << 4;
                    if (m_lowRepeat)
                    {
                        --m_lowRepeat;
                        dist += m_lastLow;
                    }
                    else if (const unsigned l = m_low.get(in); l == 16)
                    {
                        m_lowRepeat = 15;
                        dist += m_lastLow;
                    }
                    else
                        dist += m_lastLow = l;
                }
                len += (dist >= 0x2000) + (dist >= 0x40000);
                remember(dist, 3);
            }
            else if (s == 256)
            {
                if (in.get(1)) // new tables, the file goes on
                {
                    tables(in);
                    return true;
                }
                if (in.get(1)) // the next file has tables of its own
                    m_haveTables = false;
                return false;
            }
            else if (s == 257)
            {
                filter([&] { return in.get(8); });
                return true;
            }
            else if (s == 258)
            {
                if (!m_lastLen)
                    return true;
                dist = m_lastDist;
                len = m_lastLen;
            }
            else if (s < 263)
            {
                const unsigned k = s - 259;
                dist = m_old[k];
                const unsigned l = m_rep.get(in);
                len = 2 + slotLength(in, l);
                remember(dist, k);
            }
            else
            {
                static const uint8_t base[8] = {0, 4, 8, 16, 32, 64, 128, 192}, extra[8] = {2, 2, 3, 4, 5, 6, 6, 6};
                dist = base[s - 263] + 1u + in.get(extra[s - 263]);
                len = 2;
                remember(dist, 3);
            }
            m_lastDist = dist;
            m_lastLen = len;
            copy(dist, len);
            return true;
        }
        void remember(uint32_t dist, unsigned place) // to the front; the one at `place` goes
        {
            for (; place; --place)
                m_old[place] = m_old[place - 1];
            m_old[0] = dist;
        }

        // ---- filters: small programs for a machine of RAR's own. Packers only ever wrote a few fixed ones, known by their size and
        // checksum; they are done here directly and the machine is not.
        struct Program
        {
            RarFilter kind = RarFilter::None;
            uint32_t lastSize = 0;
        };
        struct Code // the bits of a filter's description
        {
            const std::vector<uint8_t> &data;
            size_t at = 0; // in bits
            uint32_t get(unsigned n)
            {
                if (at + n > data.size() * 8)
                    damaged("a bad filter");
                uint32_t v = 0;
                for (; n; --n, ++at)
                    v = (v << 1) | ((data[at >> 3] >> (7 - (at & 7))) & 1);
                return v;
            }
            uint32_t number()
            {
                switch (get(2))
                {
                case 0: return get(4);
                case 1:
                {
                    const uint32_t v = get(8);
                    return v >= 16 ? v : 0xFFFFFF00u | (v << 4) | get(4);
                }
                case 2: return get(16);
                default: return get(32);
                }
            }
        };
        template <class Next> void filter(const Next &next)
        {
            const uint32_t flags = next();
            uint32_t n = (flags & 7) + 1;
            if (n == 7)
                n = next() + 7;
            else if (n == 8)
            {
                n = next() << 8;
                n |= next();
            }
            std::vector<uint8_t> raw(n);
            for (uint8_t &b : raw)
                b = static_cast<uint8_t>(next());
            Code c{raw};
            uint32_t which = m_lastProgram;
            if (flags & 0x80)
            {
                which = c.number();
                if (!which)
                    m_programs.clear();
                else
                    --which;
            }
            if (which > m_programs.size() || which >= 1024)
                damaged("a bad filter");
            m_lastProgram = which;
            const bool fresh = which == m_programs.size();
            RarBlock b;
            uint32_t start = c.number();
            if (flags & 0x40)
                start += 258;
            if (start > RarOut::kMaxBlock)
                damaged("a bad filter");
            b.start = m_out.w.have() + start;
            b.size = flags & 0x20 ? c.number() : fresh ? 0 : m_programs[which].lastSize;
            uint32_t reg[7] = {};
            reg[4] = b.size;
            if (flags & 0x10)
            {
                const uint32_t mask = c.get(7);
                for (unsigned i = 0; i < 7; ++i)
                    if (mask & (1u << i))
                        reg[i] = c.number();
            }
            if (fresh)
            {
                const uint32_t len = c.number();
                if (!len || len > 0x10000)
                    damaged("a bad filter");
                std::vector<uint8_t> code(len);
                for (uint8_t &x : code)
                    x = static_cast<uint8_t>(c.get(8));
                m_programs.push_back({known(code), 0});
            }
            Program &p = m_programs[which];
            p.lastSize = b.size;
            // (the rest is data for the program: the known ones take none)
            b.kind = p.kind;
            b.channels = reg[0];
            b.offset = reg[1];
            const uint32_t most = 0x3C000; // the machine's memory
            const bool twice = b.kind == RarFilter::Delta || b.kind == RarFilter::Rgb || b.kind == RarFilter::Audio;
            if (b.size > (twice ? most / 2 : most) || reg[4] != b.size)
                damaged("a bad filter");
            if ((b.kind == RarFilter::Delta || b.kind == RarFilter::Audio) && (b.channels == 0 || b.channels > 1024))
                damaged("a bad filter");
            if (b.kind == RarFilter::Rgb && (b.channels < 3 || b.channels > b.size || b.offset > 2))
                damaged("a bad filter");
            m_out.add(b);
        }
        static RarFilter known(const std::vector<uint8_t> &code)
        {
            uint8_t x = 0;
            for (size_t i = 1; i < code.size(); ++i)
                x ^= code[i];
            if (x != code[0])
                damaged("a bad filter");
            switch (const uint32_t crc = crc32(code.data(), code.size()); code.size())
            {
            case 53: if (crc == 0xAD576887u) return RarFilter::X86; break;
            case 57: if (crc == 0x3CD7E57Eu) return RarFilter::X86Jumps; break;
            case 29: if (crc == 0x0E06077Du) return RarFilter::Delta; break;
            case 149: if (crc == 0x1C2C5DC8u) return RarFilter::Rgb; break;
            case 216: if (crc == 0xBC85E701u) return RarFilter::Audio; break;
            default: break;
            }
            unsupported("this .rar uses a rare filter that cannot be unpacked here");
        }

        Budget &m_budget;
        RarOut m_out;
        PpmdModel m_model;
        Range m_range;
        uint32_t m_memory = 0;
        int m_escape = 2;
        bool m_ppmd = false, m_haveTables = false, m_modelReady = false;
        uint8_t m_len[kAll] = {};
        Huffman<15> m_main, m_dist, m_low, m_rep;
        uint32_t m_old[4] = {}, m_lastDist = 0, m_lastLen = 0, m_lastLow = 0, m_lowRepeat = 0;
        std::vector<Program> m_programs;
        uint32_t m_lastProgram = 0;
    };

    // ---- RAR 5 ----
    class Rar5
    {
    public:
        Rar5(uint64_t window, Budget &budget) { m_out.w.alloc(budget, std::max<uint64_t>(window, kMinWindow)); }

        void unpack(Source &src, uint64_t size, bool solid, const RarWrite &write)
        {
            RarBits in(src);
            if (!solid)
            {
                m_out.w.clear();
                std::fill(m_old, m_old + 4, 0);
                m_lastLen = 0;
                m_haveTables = false;
            }
            m_out.begin(size, write);
            for (bool last = false; !last;)
            {
                last = block(in);
                while (in.used() < m_end)
                {
                    symbol(in);
                    m_out.room();
                }
                if (in.used() != m_end)
                    damaged("a bad block");
                in.align();
            }
            m_out.end();
        }

    private:
        static constexpr unsigned kMain = 306, kDist = 64, kLow = 16, kRep = 44, kAll = kMain + kDist + kLow + kRep;

        bool block(RarBits &in) // true: the file's last one
        {
            in.align();
            const uint32_t flags = in.get(8), check = in.get(8), bytes = ((flags >> 3) & 3) + 1;
            if (bytes == 4)
                damaged("a bad block");
            uint32_t size = 0, sum = 0x5A ^ flags;
            for (uint32_t i = 0; i < bytes; ++i)
            {
                const uint32_t b = in.get(8);
                size |= b << (8 * i);
                sum ^= b;
            }
            if ((sum & 0xFF) != check)
                damaged("a bad block");
            m_end = in.used() + (size ? uint64_t(size - 1) * 8 + (flags & 7) + 1 : 0);
            if (flags & 0x80)
                tables(in);
            else if (!m_haveTables)
                damaged("a bad block");
            return (flags & 0x40) != 0;
        }
        void tables(RarBits &in)
        {
            uint8_t len[kAll] = {};
            readRarLengths(in, len, kAll, false);
            m_main.build(len, kMain);
            m_dist.build(len + kMain, kDist);
            m_low.build(len + kMain + kDist, kLow);
            m_rep.build(len + kMain + kDist + kLow, kRep);
            m_haveTables = true;
        }
        static uint32_t filterNumber(RarBits &in)
        {
            uint32_t v = 0;
            const unsigned n = in.get(2) + 1;
            for (unsigned i = 0; i < n; ++i)
                v |= in.get(8) << (8 * i);
            return v;
        }
        void symbol(RarBits &in)
        {
            const unsigned s = m_main.get(in);
            if (s < 256)
                return m_out.w.put(static_cast<uint8_t>(s));
            uint64_t dist;
            uint32_t len;
            if (s >= 262)
            {
                len = 2 + slotLength(in, s - 262);
                const unsigned d = m_dist.get(in);
                if (d < 4)
                    dist = 1 + d;
                else
                {
                    const unsigned bits = d / 2 - 1;
                    dist = 1 + (uint64_t(2 | (d & 1)) << bits);
                    if (bits < 4)
                        dist += in.get(bits);
                    else
                    {
                        dist += uint64_t(in.get(bits - 4)) << 4;
                        dist += m_low.get(in);
                    }
                }
                len += (dist > 0x100) + (dist > 0x2000) + (dist > 0x40000);
                remember(dist, 3);
            }
            else if (s == 256)
            {
                RarBlock b;
                const uint32_t start = filterNumber(in);
                b.start = m_out.w.have() + start;
                b.size = filterNumber(in);
                const unsigned kind = in.get(3);
                if (start > (1u << 30))
                    damaged("a bad filter");
                if (kind > 3)
                    unsupported("this .rar uses a filter that cannot be unpacked here");
                b.kind = kind == 0 ? RarFilter::Delta : kind == 1 ? RarFilter::X86 : kind == 2 ? RarFilter::X86Jumps : RarFilter::Arm;
                b.wraps = true;
                if (kind == 0)
                    b.channels = in.get(5) + 1;
                m_out.add(b);
                return;
            }
            else if (s == 257)
            {
                if (!m_lastLen)
                    return;
                dist = m_old[0];
                len = m_lastLen;
            }
            else
            {
                const unsigned k = s - 258;
                dist = m_old[k];
                len = 2 + slotLength(in, m_rep.get(in));
                remember(dist, k);
            }
            m_lastLen = len;
            m_out.w.copy(dist, len);
        }
        void remember(uint64_t dist, unsigned place)
        {
            for (; place; --place)
                m_old[place] = m_old[place - 1];
            m_old[0] = dist;
        }

        RarOut m_out;
        bool m_haveTables = false;
        Huffman<15> m_main, m_dist, m_low, m_rep;
        uint64_t m_old[4] = {}, m_end = 0; // m_end: the block's last bit + 1
        uint32_t m_lastLen = 0;
    };
}
