// [sa] Inside of the built-in archive reader (unarc.h): errors, input, the LZ window, bit reading and Huffman tables. Included by
// src/util/unarc.cpp, core/mods/mod_clickteam.cpp and the checks of the two only.
#pragma once

#include "util/bytes.h" // le16 / le32 / le64
#include "util/unarc.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace sa_util::unarc
{
    struct Failure // thrown inside a reader only, caught in unarc.cpp and mod_clickteam.cpp
    {
        Code code;
        std::string text;
    };
    [[noreturn]] inline void damaged(const char *what = nullptr)
    {
        throw Failure{Code::Damaged, std::string("the archive is damaged or incomplete") + (what ? std::string(" (") + what + ")" : std::string())};
    }
    [[noreturn]] inline void unsupported(const std::string &what)
    {
        throw Failure{Code::Unsupported, what};
    }

    // Memory for the decoders: counted against the limit before it is asked for, so a small file that says "1.5 GB dictionary" costs
    // nothing. The system hands out untouched pages lazily.
    class Budget
    {
    public:
        explicit Budget(uint64_t most) : m_most(most) {}
        void take(uint64_t n)
        {
            if (n > m_most || m_used > m_most - n)
                throw Failure{Code::Memory, "unpacking it needs " + mb(m_used + std::min<uint64_t>(n, 1ull << 50)) + " of memory, more than the " + mb(m_most) + " allowed here"};
            m_used += n;
        }
        void give(uint64_t n) { m_used -= n; }

    private:
        static std::string mb(uint64_t n) { return std::to_string((n + (1u << 20) - 1) >> 20) + " MB"; }
        uint64_t m_most, m_used = 0;
    };

    // a zeroed block of memory from the budget
    class Block
    {
    public:
        Block() = default;
        Block(const Block &) = delete;
        Block &operator=(const Block &) = delete;
        ~Block() { reset(); }
        void alloc(Budget &budget, size_t n)
        {
            reset();
            budget.take(n);
            m_p = static_cast<uint8_t *>(std::calloc(n ? n : 1, 1));
            if (!m_p)
            {
                budget.give(n);
                throw Failure{Code::Memory, "there is not enough memory to unpack it"};
            }
            m_budget = &budget;
            m_n = n;
        }
        void reset()
        {
            std::free(m_p);
            if (m_budget)
                m_budget->give(m_n);
            m_p = nullptr;
            m_budget = nullptr;
            m_n = 0;
        }
        uint8_t *data() const { return m_p; }
        size_t size() const { return m_n; }

    private:
        uint8_t *m_p = nullptr;
        size_t m_n = 0;
        Budget *m_budget = nullptr;
    };

    // A source of bytes: the file, or a decoder over other sources. read() gives up to `n` bytes, 0 only at the end.
    struct Source
    {
        virtual ~Source() = default;
        virtual size_t read(uint8_t *p, size_t n) = 0;
    };

    class File
    {
    public:
        bool open(const std::filesystem::path &path)
        {
            m_in.open(path, std::ios::binary);
            if (!m_in)
                return false;
            m_in.seekg(0, std::ios::end);
            const std::streamoff end = m_in.tellg();
            m_size = end > 0 ? static_cast<uint64_t>(end) : 0;
            return true;
        }
        uint64_t size() const { return m_size; }
        // exactly `n` bytes at `at`
        void readAt(uint64_t at, uint8_t *p, size_t n)
        {
            if (at > m_size || n > m_size - at)
                damaged("it ends too early");
            m_in.clear();
            m_in.seekg(static_cast<std::streamoff>(at));
            m_in.read(reinterpret_cast<char *>(p), static_cast<std::streamsize>(n));
            if (static_cast<size_t>(m_in.gcount()) != n)
                throw Failure{Code::Io, "the archive file cannot be read"};
        }

    private:
        std::ifstream m_in;
        uint64_t m_size = 0;
    };

    // a part of the file
    class Range final : public Source
    {
    public:
        Range(File &file, uint64_t at, uint64_t n) : m_file(file), m_at(at), m_left(n) {}
        size_t read(uint8_t *p, size_t n) override
        {
            n = static_cast<size_t>(std::min<uint64_t>(n, m_left));
            if (n)
                m_file.readAt(m_at, p, n);
            m_at += n;
            m_left -= n;
            return n;
        }

    private:
        File &m_file;
        uint64_t m_at, m_left;
    };

    // Single bytes out of a source, through a buffer
    class Bytes
    {
    public:
        explicit Bytes(Source &src) : m_src(src), m_buf(1 << 16) {}
        // the next byte; false at the end
        bool next(uint8_t &b)
        {
            if (m_at == m_end && !fill())
                return false;
            b = m_buf[m_at++];
            return true;
        }
        uint8_t need()
        {
            uint8_t b;
            if (!next(b))
                damaged("it ends too early");
            return b;
        }
        void need(uint8_t *p, size_t n)
        {
            while (n)
            {
                if (m_at == m_end && !fill())
                    damaged("it ends too early");
                const size_t k = std::min(n, m_end - m_at);
                std::memcpy(p, &m_buf[m_at], k);
                m_at += k;
                p += k;
                n -= k;
            }
        }

    private:
        bool fill()
        {
            m_at = 0;
            m_end = m_src.read(m_buf.data(), m_buf.size());
            return m_end != 0;
        }
        Source &m_src;
        std::vector<uint8_t> m_buf;
        size_t m_at = 0, m_end = 0;
    };

    // The last bytes written: what a "copy `len` bytes from `dist` back" reads. A ring of any size; a distance that reaches before the
    // first byte is an error, so memory never written is never read.
    class Window
    {
    public:
        void alloc(Budget &budget, uint64_t n)
        {
            n = std::max<uint64_t>(n, 1u << 12);
            if (n > (~size_t(0) >> 2))
                throw Failure{Code::Memory, "there is not enough memory to unpack it"};
            m_mem.alloc(budget, static_cast<size_t>(n));
            m_buf = m_mem.data();
            m_size = static_cast<size_t>(n);
            clear();
        }
        void clear()
        {
            m_pos = 0;
            m_have = m_base = 0;
        }
        void forget() { m_base = m_have; } // nothing written so far can be copied from any more
        uint64_t history() const { return m_have - m_base; }
        size_t size() const { return m_size; }
        size_t pos() const { return m_pos; } // where the next byte goes: 0 <= pos < size
        uint64_t have() const { return m_have; } // all bytes since clear()
        const uint8_t *at(size_t pos) const { return m_buf + pos; }
        bool reaches(uint64_t dist) const { return dist != 0 && dist <= history() && dist <= m_size; }
        uint8_t back(size_t dist) const // reaches(dist) was checked
        {
            return m_buf[m_pos >= dist ? m_pos - dist : m_pos + m_size - dist];
        }
        void put(uint8_t b)
        {
            m_buf[m_pos] = b;
            ++m_have;
            if (++m_pos == m_size)
                m_pos = 0;
        }
        void copy(uint64_t dist, size_t len)
        {
            if (!reaches(dist))
                damaged("a copy from before the start");
            const size_t d = static_cast<size_t>(dist);
            size_t from = m_pos >= d ? m_pos - d : m_pos + m_size - d;
            m_have += len;
            if (from + len <= m_size && m_pos + len < m_size) // neither side wraps
            {
                uint8_t *to = m_buf + m_pos;
                const uint8_t *src = m_buf + from;
                m_pos += len;
                if (d >= len)
                    std::memcpy(to, src, len);
                else
                    for (size_t i = 0; i < len; ++i)
                        to[i] = src[i];
                return;
            }
            while (len--)
            {
                m_buf[m_pos] = m_buf[from];
                if (++m_pos == m_size)
                    m_pos = 0;
                if (++from == m_size)
                    from = 0;
            }
        }

    private:
        Block m_mem;
        uint8_t *m_buf = nullptr;
        size_t m_size = 0, m_pos = 0;
        uint64_t m_have = 0, m_base = 0;
    };

    // Bits, highest first (RAR, BZip2) or lowest first (Deflate). Past the end it gives zero bits, for a table look-up that peeks
    // too far; bits really used past the end are an error.
    template <bool HighFirst> class Bits
    {
    public:
        explicit Bits(Source &src) : m_in(src) {}
        uint32_t peek(unsigned n) // n <= 32
        {
            while (m_n < n)
                more();
            const uint64_t mask = (uint64_t(1) << n) - 1;
            return static_cast<uint32_t>((HighFirst ? m_acc >> (m_n - n) : m_acc) & mask);
        }
        void skip(unsigned n) // at most what was peeked
        {
            m_n -= n;
            if (!HighFirst)
                m_acc >>= n;
            if (m_pad && m_n < m_pad * 8)
                damaged("it ends too early");
        }
        uint32_t get(unsigned n)
        {
            if (!n)
                return 0;
            const uint32_t v = peek(n);
            skip(n);
            return v;
        }
        void align() { skip(m_n & 7); }
        // how many bits were used since the start
        uint64_t used() const { return m_bytes * 8 - m_n; }

    private:
        void more()
        {
            uint8_t b = 0;
            if (!m_in.next(b))
                ++m_pad;
            ++m_bytes;
            if (HighFirst)
                m_acc = (m_acc << 8) | b;
            else
                m_acc |= uint64_t(b) << m_n;
            m_n += 8;
        }
        Bytes m_in;
        uint64_t m_acc = 0, m_bytes = 0;
        unsigned m_n = 0;   // bits held (at most 39)
        unsigned m_pad = 0; // zero bytes added after the end
    };

    // A canonical Huffman code: codes of one length count up in the order of the symbols. MaxLen <= 20. An incomplete code is taken
    // (its unused patterns are an error when they come), one with too many codes is refused.
    template <unsigned MaxLen> class Huffman
    {
    public:
        void build(const uint8_t *len, size_t n)
        {
            uint32_t count[MaxLen + 1] = {};
            for (size_t i = 0; i < n; ++i)
            {
                if (len[i] > MaxLen)
                    damaged("a bad code table");
                ++count[len[i]];
            }
            count[0] = 0;
            uint32_t code = 0, index = 0;
            uint32_t next[MaxLen + 1] = {};
            for (unsigned l = 1; l <= MaxLen; ++l)
            {
                m_first[l] = code; // left aligned to MaxLen bits
                m_index[l] = index;
                next[l] = index;
                code += count[l] << (MaxLen - l);
                index += count[l];
                m_limit[l] = code;
                if (code > (1u << MaxLen))
                    damaged("a bad code table");
            }
            m_symbol.assign(index, 0);
            for (size_t i = 0; i < n; ++i)
                if (len[i])
                    m_symbol[next[len[i]]++] = static_cast<uint16_t>(i);
            // the short codes by one look-up
            std::memset(m_fast, 0, sizeof(m_fast));
            for (unsigned l = 1; l <= kFast; ++l)
                for (uint32_t k = 0; k < count[l]; ++k)
                {
                    const uint32_t from = (m_first[l] + (k << (MaxLen - l))) >> (MaxLen - kFast);
                    for (uint32_t j = 0; j < (1u << (kFast - l)); ++j)
                        m_fast[from + j] = static_cast<uint16_t>((m_symbol[m_index[l] + k] << 4) | l);
                }
        }
        template <class BitReader> unsigned get(BitReader &bits) const { return decode(bits, bits.peek(MaxLen)); }
        // `v`: the next MaxLen bits with the first one highest (Deflate turns them round itself)
        template <class BitReader> unsigned decode(BitReader &bits, uint32_t v) const
        {
            if (const uint16_t f = m_fast[v >> (MaxLen - kFast)])
            {
                bits.skip(f & 15);
                return f >> 4;
            }
            for (unsigned l = kFast + 1; l <= MaxLen; ++l)
                if (v < m_limit[l])
                {
                    bits.skip(l);
                    return m_symbol[m_index[l] + ((v - m_first[l]) >> (MaxLen - l))];
                }
            damaged("a code that does not exist");
        }

    private:
        static constexpr unsigned kFast = MaxLen < 10 ? MaxLen : 10; // symbols fit in 12 bits (RAR has 306)
        uint32_t m_first[MaxLen + 1] = {}, m_index[MaxLen + 1] = {}, m_limit[MaxLen + 1] = {};
        std::vector<uint16_t> m_symbol;
        uint16_t m_fast[1u << kFast] = {};
    };

    // A length as Deflate and RAR write it: a slot, four slots for each number of further bits (0, 1, ... 7, 8 + 1 bit, 10 + 1 bit, ...)
    template <class In>
    inline uint32_t slotLength(In &in, unsigned slot)
    {
        if (slot < 8)
            return slot;
        const unsigned bits = slot / 4 - 1;
        return ((4u | (slot & 3)) << bits) + in.get(bits);
    }

    inline void setLe32(uint8_t *p, uint32_t v)
    {
        p[0] = static_cast<uint8_t>(v);
        p[1] = static_cast<uint8_t>(v >> 8);
        p[2] = static_cast<uint8_t>(v >> 16);
        p[3] = static_cast<uint8_t>(v >> 24);
    }
}
