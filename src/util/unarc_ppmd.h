// [sa] Inside of the built-in archive reader (unarc.h): PPMd, variant H, for .7z and .rar. The model is Dmitry Shkarin's, as in the
// public-domain 7-Zip sources (Igor Pavlov, Ppmd7.c): the memory layout, the order blocks are handed out and the rounding are part
// of the format (the packer runs the same model and starts again when its memory is full), so they cannot be chosen freely.
// Everything lives in one block of memory and refers to itself by offsets; each offset is checked before it is followed.
#pragma once

#include "util/unarc_io.h"

namespace sa_util::unarc
{
    class PpmdModel
    {
    public:
        static constexpr int kEnd = -1, kBad = -2; // symbol(): the end mark, a broken stream
        static constexpr uint32_t kMinMemory = 1u << 11, kMaxMemory = 0xFFFFFFFFu - 12 * 3;

        void alloc(Budget &budget, uint32_t size)
        {
            m_align = 4 - (size & 3);
            m_mem.alloc(budget, size_t(m_align) + size + kUnit);
            m_base = m_mem.data();
            m_size = size;
            unsigned k = 0;
            for (unsigned i = 0; i < kIndexes; ++i)
            {
                for (unsigned step = i >= 12 ? 4 : (i >> 2) + 1; step; --step)
                    m_unitsToIndex[k++] = static_cast<uint8_t>(i);
                m_indexToUnits[i] = static_cast<uint8_t>(k);
            }
            std::memset(m_statsToBin, 6, sizeof(m_statsToBin));
            m_statsToBin[0] = 0;
            m_statsToBin[1] = 2;
            std::memset(m_statsToBin + 2, 4, 9);
            for (unsigned i = 0; i < 3; ++i)
                m_statsToSee[i] = static_cast<uint8_t>(i);
            for (unsigned i = 3, m = 3, left = 1; i < 256; ++i)
            {
                m_statsToSee[i] = static_cast<uint8_t>(m);
                if (--left == 0)
                    left = ++m - 2;
            }
        }
        bool ready() const { return m_base != nullptr; }
        void start(unsigned maxOrder)
        {
            m_maxOrder = maxOrder;
            restart();
            m_dummy = {0, kPeriodBits, 64};
        }

        // The next byte, kEnd or kBad. Range: threshold(total), take(start, size), bit(size0, total)
        template <class Range> int symbol(Range &rc)
        {
            bool masked[256] = {};
            uint32_t n = numStats(m_min);
            if (n != 1)
            {
                uint32_t s = stats(m_min, n);
                const uint32_t sum = summFreq(m_min);
                const uint32_t count = rc.threshold(sum);
                uint32_t hi = freq(s);
                if (count < hi)
                {
                    rc.take(0, hi);
                    m_found = s;
                    const int sym = sy(s);
                    updateFirst();
                    return sym;
                }
                m_prevSuccess = 0;
                for (uint32_t i = 1; i < n; ++i)
                {
                    s += kState;
                    hi += freq(s);
                    if (hi > count)
                    {
                        rc.take(hi - freq(s), freq(s));
                        m_found = s;
                        const int sym = sy(s);
                        updateOther();
                        return sym;
                    }
                }
                if (count >= sum)
                    return kBad;
                m_hiBits = highBit(sy(m_found));
                rc.take(hi, sum - hi);
                for (uint32_t i = 0; i < n; ++i, s -= kState)
                    masked[sy(s)] = true;
            }
            else
            {
                uint16_t &prob = binary();
                const uint32_t s = oneState(m_min);
                if (rc.bit(prob, kBinScale) == 0)
                {
                    prob = static_cast<uint16_t>(prob + (1 << kIntBits) - mean(prob));
                    m_found = s;
                    const int sym = sy(s);
                    updateBinary();
                    return sym;
                }
                prob = static_cast<uint16_t>(prob - mean(prob));
                static const uint8_t escape[16] = {25, 14, 9, 7, 5, 5, 4, 4, 4, 3, 3, 3, 2, 2, 2, 2};
                m_initEsc = escape[prob >> 10];
                masked[sy(s)] = true;
                m_prevSuccess = 0;
            }
            for (;;)
            {
                const uint32_t numMasked = numStats(m_min);
                do
                {
                    ++m_orderFall;
                    if (!suffix(m_min))
                        return kEnd;
                    m_min = suffix(m_min);
                    n = numStats(m_min);
                } while (n == numMasked);
                if (n < numMasked || n > 256)
                    return kBad;
                const uint32_t first = stats(m_min, n);
                uint32_t hi = 0, left = 0;
                for (uint32_t i = 0; i < n; ++i)
                    if (const uint32_t s = first + i * kState; !masked[sy(s)])
                    {
                        hi += freq(s);
                        ++left;
                    }
                if (left != n - numMasked)
                    return kBad;
                uint32_t esc;
                See &see = escapeFreq(numMasked, esc);
                const uint32_t sum = hi + esc;
                const uint32_t count = rc.threshold(sum);
                if (count < hi)
                {
                    uint32_t s = first, at = 0;
                    for (;; s += kState)
                        if (!masked[sy(s)])
                            if ((at += freq(s)) > count)
                                break;
                    rc.take(at - freq(s), freq(s));
                    if (see.shift < kPeriodBits && --see.count == 0)
                    {
                        see.summ = static_cast<uint16_t>(see.summ << 1);
                        see.count = static_cast<uint8_t>(3 << see.shift++);
                    }
                    m_found = s;
                    const int sym = sy(s);
                    updateMasked();
                    return sym;
                }
                if (count >= sum)
                    return kBad;
                rc.take(hi, esc);
                see.summ = static_cast<uint16_t>(see.summ + sum);
                for (uint32_t i = 0; i < n; ++i)
                    masked[sy(first + i * kState)] = true;
            }
        }

    private:
        // 12 bytes a unit. A context: numStats u16, summFreq u16, stats u32, suffix u32. One state: symbol, freq, successor u32;
        // a context with a single symbol holds its state in place of summFreq and stats.
        static constexpr uint32_t kUnit = 12, kState = 6, kIndexes = 38, kMaxFreq = 124;
        static constexpr int kIntBits = 7, kPeriodBits = 7, kBinScale = 1 << (kIntBits + kPeriodBits);
        struct See
        {
            uint16_t summ = 0;
            uint8_t shift = 0, count = 0;
        };

        // ---- memory ----
        uint8_t *at(uint32_t off, uint32_t n) const
        {
            if (off < m_align || uint64_t(off) + n > m_mem.size())
                damaged("a broken PPMd stream");
            return m_base + off;
        }
        uint16_t g16(uint32_t off) const
        {
            uint16_t v;
            std::memcpy(&v, at(off, 2), 2);
            return v;
        }
        void p16(uint32_t off, uint32_t v)
        {
            const uint16_t w = static_cast<uint16_t>(v);
            std::memcpy(at(off, 2), &w, 2);
        }
        uint32_t g32(uint32_t off) const
        {
            uint32_t v;
            std::memcpy(&v, at(off, 4), 4);
            return v;
        }
        void p32(uint32_t off, uint32_t v) { std::memcpy(at(off, 4), &v, 4); }
        uint32_t numStats(uint32_t c) const { return g16(c); }
        uint32_t summFreq(uint32_t c) const { return g16(c + 2); }
        void addSumm(uint32_t c, uint32_t n) { p16(c + 2, summFreq(c) + n); }
        uint32_t stats(uint32_t c) const { return g32(c + 4); }
        uint32_t stats(uint32_t c, uint32_t n) const // ... with room for n states behind it: sy() / freq() do not check
        {
            const uint32_t s = g32(c + 4);
            at(s, n * kState);
            return s;
        }
        uint32_t suffix(uint32_t c) const { return g32(c + 8); }
        uint32_t oneState(uint32_t c) const
        {
            at(c + 2, kState);
            return c + 2;
        }
        uint8_t sy(uint32_t s) const { return m_base[s]; }
        uint8_t freq(uint32_t s) const { return m_base[s + 1]; }
        void setFreq(uint32_t s, uint32_t f) { *at(s + 1, 1) = static_cast<uint8_t>(f); }
        uint32_t successor(uint32_t s) const { return g32(s + 2); }
        void setSuccessor(uint32_t s, uint32_t v) { p32(s + 2, v); }
        void copyState(uint32_t to, uint32_t from) { std::memmove(at(to, kState), at(from, kState), kState); }
        void swapStates(uint32_t a, uint32_t b)
        {
            uint8_t t[kState];
            std::memcpy(t, at(a, kState), kState);
            copyState(a, b);
            std::memcpy(at(b, kState), t, kState);
        }
        // the state of symbol `c` among the states of a context with more than one
        uint32_t find(uint32_t ctx, uint8_t c) const
        {
            const uint32_t n = numStats(ctx), first = stats(ctx, n);
            for (uint32_t i = 0; i < n; ++i)
                if (sy(first + i * kState) == c)
                    return first + i * kState;
            damaged("a broken PPMd stream");
        }

        uint32_t units(unsigned i) const { return m_indexToUnits[i]; }
        unsigned index(uint32_t units) const { return m_unitsToIndex[units - 1]; }
        void insertNode(uint32_t node, unsigned i)
        {
            p32(node, m_free[i]);
            m_free[i] = node;
        }
        uint32_t removeNode(unsigned i)
        {
            const uint32_t node = m_free[i];
            m_free[i] = g32(node);
            return node;
        }
        // `nu` units at `p` into the free lists, as one block or two
        void insertUnits(uint32_t p, uint32_t nu)
        {
            unsigned i = index(nu);
            if (units(i) != nu)
            {
                const uint32_t k = units(--i);
                insertNode(p + k * kUnit, nu - k - 1);
            }
            insertNode(p, i);
        }
        void splitBlock(uint32_t p, unsigned from, unsigned to) { insertUnits(p + units(to) * kUnit, units(from) - units(to)); }

        // Joins free neighbours. A free block while this runs: stamp u16 = 0, units u16, next u32, prev u32.
        void glue()
        {
            const uint32_t head = m_align + m_size;
            uint32_t n = head;
            m_glueCount = 255;
            for (unsigned i = 0; i < kIndexes; ++i)
            {
                uint32_t next = m_free[i];
                m_free[i] = 0;
                while (next)
                {
                    const uint32_t node = next;
                    p32(node + 4, n);
                    p32(n + 8, node);
                    n = node;
                    next = g32(node);
                    p16(node, 0);
                    p16(node + 2, units(i));
                }
            }
            p16(head, 1);
            p32(head + 4, n);
            p32(n + 8, head);
            if (m_lo != m_hi)
                p16(m_lo, 1);
            while (n != head)
            {
                uint32_t nu = g16(n + 2);
                for (;;)
                {
                    const uint32_t other = n + nu * kUnit;
                    if (g16(other) != 0)
                        break;
                    nu += g16(other + 2);
                    if (nu >= 0x10000)
                        break;
                    const uint32_t next = g32(other + 4), prev = g32(other + 8);
                    p32(prev + 4, next);
                    p32(next + 8, prev);
                    p16(n + 2, nu);
                }
                n = g32(n + 4);
            }
            for (n = g32(head + 4); n != head;)
            {
                const uint32_t next = g32(n + 4);
                uint32_t nu = g16(n + 2);
                if (!nu)
                    damaged("a broken PPMd stream");
                for (; nu > 128; nu -= 128, n += 128 * kUnit)
                    insertNode(n, kIndexes - 1);
                insertUnits(n, nu);
                n = next;
            }
        }
        uint32_t allocRare(unsigned i) // 0: no room
        {
            if (!m_glueCount)
            {
                glue();
                if (m_free[i])
                    return removeNode(i);
            }
            unsigned k = i;
            do
            {
                if (++k == kIndexes)
                {
                    const uint32_t bytes = units(i) * kUnit;
                    --m_glueCount;
                    return m_unitsStart - m_text > bytes ? (m_unitsStart -= bytes) : 0;
                }
            } while (!m_free[k]);
            const uint32_t p = removeNode(k);
            splitBlock(p, k, i);
            return p;
        }
        uint32_t allocUnits(unsigned i)
        {
            if (m_free[i])
                return removeNode(i);
            const uint32_t bytes = units(i) * kUnit;
            if (bytes <= m_hi - m_lo)
            {
                m_lo += bytes;
                return m_lo - bytes;
            }
            return allocRare(i);
        }
        uint32_t shrink(uint32_t old, uint32_t oldUnits, uint32_t newUnits)
        {
            const unsigned i0 = index(oldUnits), i1 = index(newUnits);
            if (i0 == i1)
                return old;
            if (m_free[i1])
            {
                const uint32_t p = removeNode(i1);
                std::memcpy(at(p, newUnits * kUnit), at(old, newUnits * kUnit), newUnits * kUnit);
                insertNode(old, i0);
                return p;
            }
            splitBlock(old, i0, i1);
            return old;
        }

        // ---- the model ----
        void restart()
        {
            std::memset(m_free, 0, sizeof(m_free));
            m_text = m_align;
            m_hi = m_text + m_size;
            m_lo = m_unitsStart = m_hi - m_size / 8 / kUnit * 7 * kUnit;
            m_glueCount = 0;
            m_orderFall = m_maxOrder;
            m_runLength = m_initRL = -static_cast<int32_t>(m_maxOrder < 12 ? m_maxOrder : 12) - 1;
            m_prevSuccess = 0;
            m_min = m_max = (m_hi -= kUnit);
            m_found = m_lo;
            m_lo += 128 * kUnit;
            p16(m_min, 256);
            p16(m_min + 2, 257);
            p32(m_min + 4, m_found);
            p32(m_min + 8, 0);
            for (uint32_t i = 0; i < 256; ++i)
            {
                const uint32_t s = m_found + i * kState;
                at(s, kState)[0] = static_cast<uint8_t>(i);
                setFreq(s, 1);
                setSuccessor(s, 0);
            }
            static const uint16_t bin[8] = {0x3CDD, 0x1F3F, 0x59BF, 0x48F3, 0x64A1, 0x5ABC, 0x6632, 0x6051};
            for (unsigned i = 0; i < 128; ++i)
                for (unsigned k = 0; k < 64; ++k)
                    m_bin[i][k] = static_cast<uint16_t>(kBinScale - bin[k & 7] / (i + 2));
            for (unsigned i = 0; i < 25; ++i)
                for (See &s : m_see[i])
                    s = {static_cast<uint16_t>((5 * i + 10) << (kPeriodBits - 4)), kPeriodBits - 4, 4};
        }
        // contexts for the string that was just seen, one per order; 0: no room
        uint32_t createSuccessors(bool skip)
        {
            uint32_t c = m_min;
            const uint32_t up = successor(m_found);
            const uint8_t sym = sy(m_found);
            uint32_t ps[65];
            unsigned n = 0;
            if (!skip)
                ps[n++] = m_found;
            while (suffix(c))
            {
                c = suffix(c);
                const uint32_t s = numStats(c) != 1 ? find(c, sym) : oneState(c);
                if (const uint32_t next = successor(s); next != up)
                {
                    c = next;
                    if (!n)
                        return c;
                    break;
                }
                if (n == 65)
                    damaged("a broken PPMd stream");
                ps[n++] = s;
            }
            if (!n)
                damaged("a broken PPMd stream");
            const uint8_t upSym = *at(up, 1);
            uint32_t upFreq;
            if (numStats(c) == 1)
                upFreq = freq(oneState(c));
            else
            {
                const uint32_t cf = freq(find(c, upSym)) - 1u;
                const uint32_t s0 = summFreq(c) - numStats(c) - cf;
                if (2 * cf <= s0)
                    upFreq = 1 + (5 * cf > s0);
                else if (s0)
                    upFreq = 1 + (2 * cf + 3 * s0 - 1) / (2 * s0);
                else
                    damaged("a broken PPMd stream");
            }
            do
            {
                uint32_t child;
                if (m_hi != m_lo)
                    child = (m_hi -= kUnit);
                else if (m_free[0])
                    child = removeNode(0);
                else if (!(child = allocRare(0)))
                    return 0;
                p16(child, 1);
                uint8_t *one = at(oneState(child), kState);
                one[0] = upSym;
                one[1] = static_cast<uint8_t>(upFreq);
                setSuccessor(oneState(child), up + 1);
                p32(child + 8, c);
                setSuccessor(ps[--n], child);
                c = child;
            } while (n);
            return c;
        }
        void updateModel()
        {
            const uint8_t sym = sy(m_found);
            const uint32_t fFreq = freq(m_found);
            uint32_t next = successor(m_found);
            if (fFreq < kMaxFreq / 4 && suffix(m_min))
            {
                const uint32_t c = suffix(m_min);
                if (numStats(c) == 1)
                {
                    const uint32_t s = oneState(c);
                    if (freq(s) < 32)
                        setFreq(s, freq(s) + 1u);
                }
                else
                {
                    const uint32_t first = stats(c);
                    uint32_t s = find(c, sym);
                    if (s != first && freq(s) >= freq(s - kState))
                    {
                        swapStates(s, s - kState);
                        s -= kState;
                    }
                    if (freq(s) < kMaxFreq - 9)
                    {
                        setFreq(s, freq(s) + 2u);
                        addSumm(c, 2);
                    }
                }
            }
            if (!m_orderFall)
            {
                m_min = m_max = createSuccessors(true);
                if (!m_min)
                    return restart();
                setSuccessor(m_found, m_min);
                return;
            }
            *at(m_text++, 1) = sym;
            uint32_t succ = m_text;
            if (m_text >= m_unitsStart)
                return restart();
            if (next)
            {
                if (next <= succ) // still a place in the text, no context yet
                {
                    next = createSuccessors(false);
                    if (!next)
                        return restart();
                }
                if (--m_orderFall == 0)
                {
                    succ = next;
                    m_text -= m_max != m_min;
                }
            }
            else
            {
                setSuccessor(m_found, succ);
                next = m_min;
            }
            const uint32_t ns = numStats(m_min);
            const uint32_t s0 = summFreq(m_min) - ns - (freq(m_found) - 1u);
            for (uint32_t c = m_max; c != m_min; c = suffix(c))
            {
                const uint32_t n = numStats(c);
                if (n != 1)
                {
                    if (n >= 256)
                        damaged("a broken PPMd stream");
                    if (!(n & 1))
                    {
                        const uint32_t oldUnits = n >> 1;
                        const unsigned i = index(oldUnits);
                        if (i != index(oldUnits + 1))
                        {
                            const uint32_t p = allocUnits(i + 1);
                            if (!p)
                                return restart();
                            const uint32_t old = stats(c);
                            std::memcpy(at(p, oldUnits * kUnit), at(old, oldUnits * kUnit), oldUnits * kUnit);
                            insertNode(old, i);
                            p32(c + 4, p);
                        }
                    }
                    addSumm(c, (2 * n < ns) + 2 * ((4 * n <= ns) & (summFreq(c) <= 8 * n)));
                }
                else
                {
                    const uint32_t s = allocUnits(0);
                    if (!s)
                        return restart();
                    copyState(s, oneState(c));
                    p32(c + 4, s);
                    const uint32_t f = freq(s);
                    setFreq(s, f < kMaxFreq / 4 - 1 ? f << 1 : kMaxFreq - 4);
                    p16(c + 2, freq(s) + m_initEsc + (ns > 3));
                }
                uint32_t cf = 2u * freq(m_found) * (summFreq(c) + 6);
                const uint32_t sf = s0 + summFreq(c);
                if (cf < 6 * sf)
                {
                    cf = 1 + (cf > sf) + (cf >= 4 * sf);
                    addSumm(c, 3);
                }
                else
                {
                    cf = 4 + (cf >= 9 * sf) + (cf >= 12 * sf) + (cf >= 15 * sf);
                    addSumm(c, cf);
                }
                const uint32_t s = stats(c) + n * kState;
                setSuccessor(s, succ);
                at(s, kState)[0] = sym;
                setFreq(s, cf);
                p16(c, n + 1);
            }
            m_max = m_min = next;
        }
        void rescale()
        {
            const uint32_t n = numStats(m_min), first = stats(m_min, n);
            uint32_t s = m_found;
            uint8_t t[kState];
            if (s != first) // the found one to the front
            {
                std::memcpy(t, at(s, kState), kState);
                for (; s != first; s -= kState)
                    copyState(s, s - kState);
                std::memcpy(at(s, kState), t, kState);
            }
            uint32_t escape = summFreq(m_min) - freq(s);
            const uint32_t adder = m_orderFall != 0;
            setFreq(s, (freq(s) + 4u + adder) >> 1);
            uint32_t sum = freq(s);
            for (uint32_t i = 1; i < n; ++i)
            {
                s += kState;
                escape -= freq(s);
                setFreq(s, (freq(s) + adder) >> 1);
                sum += freq(s);
                if (freq(s) > freq(s - kState))
                {
                    std::memcpy(t, at(s, kState), kState);
                    uint32_t to = s;
                    do
                    {
                        copyState(to, to - kState);
                        to -= kState;
                    } while (to != first && t[1] > freq(to - kState));
                    std::memcpy(at(to, kState), t, kState);
                }
            }
            if (!freq(s)) // the ones that fell to nothing go
            {
                uint32_t gone = 0;
                do
                {
                    ++gone;
                    s -= kState;
                } while (!freq(s) && gone < n - 1);
                escape += gone;
                const uint32_t left = n - gone;
                p16(m_min, left);
                const uint32_t n0 = (n + 1) >> 1, n1 = (left + 1) >> 1;
                if (left == 1)
                {
                    std::memcpy(t, at(first, kState), kState);
                    do
                    {
                        t[1] = static_cast<uint8_t>(t[1] - (t[1] >> 1));
                        escape >>= 1;
                    } while (escape > 1);
                    insertNode(first, index(n0));
                    m_found = oneState(m_min);
                    std::memcpy(at(m_found, kState), t, kState);
                    return;
                }
                if (n0 != n1)
                    p32(m_min + 4, shrink(first, n0, n1));
            }
            p16(m_min + 2, sum + escape - (escape >> 1));
            m_found = stats(m_min);
        }
        See &escapeFreq(uint32_t numMasked, uint32_t &esc)
        {
            const uint32_t n = numStats(m_min);
            if (n == 256)
            {
                esc = 1;
                return m_dummy;
            }
            const uint32_t left = n - numMasked;
            const uint32_t up = suffix(m_min) ? numStats(suffix(m_min)) : n;
            See &see = m_see[m_statsToSee[left - 1]][(left < up - n) + 2 * (summFreq(m_min) < 11 * n) + 4 * (numMasked > left) + m_hiBits];
            const uint32_t r = see.summ >> see.shift;
            see.summ = static_cast<uint16_t>(see.summ - r);
            esc = r + (r == 0);
            return see;
        }
        static uint32_t mean(uint32_t prob) { return (prob + (1 << (kPeriodBits - 2))) >> kPeriodBits; }
        static unsigned highBit(uint8_t sym) { return sym >= 0x40 ? 8 : 0; }
        uint16_t &binary()
        {
            const uint32_t one = oneState(m_min), f = freq(one), up = suffix(m_min);
            if (!f || f > 128 || !up)
                damaged("a broken PPMd stream");
            m_hiBits = highBit(sy(m_found));
            return m_bin[f - 1][m_prevSuccess + m_statsToBin[(numStats(up) - 1) & 0xFF] + m_hiBits + 2 * highBit(sy(one)) + ((static_cast<uint32_t>(m_runLength) >> 26) & 0x20)];
        }
        void nextContext()
        {
            const uint32_t c = successor(m_found);
            if (!m_orderFall && c > m_text)
                m_min = m_max = c;
            else
                updateModel();
        }
        void updateFirst()
        {
            m_prevSuccess = 2u * freq(m_found) > summFreq(m_min);
            m_runLength += static_cast<int32_t>(m_prevSuccess);
            addSumm(m_min, 4);
            setFreq(m_found, freq(m_found) + 4u);
            if (freq(m_found) > kMaxFreq)
                rescale();
            nextContext();
        }
        void updateOther()
        {
            setFreq(m_found, freq(m_found) + 4u);
            addSumm(m_min, 4);
            if (freq(m_found) > freq(m_found - kState))
            {
                swapStates(m_found, m_found - kState);
                m_found -= kState;
                if (freq(m_found) > kMaxFreq)
                    rescale();
            }
            nextContext();
        }
        void updateBinary()
        {
            if (freq(m_found) < 128)
                setFreq(m_found, freq(m_found) + 1u);
            m_prevSuccess = 1;
            ++m_runLength;
            nextContext();
        }
        void updateMasked()
        {
            addSumm(m_min, 4);
            setFreq(m_found, freq(m_found) + 4u);
            if (freq(m_found) > kMaxFreq)
                rescale();
            m_runLength = m_initRL;
            updateModel();
        }

        Block m_mem;
        uint8_t *m_base = nullptr;
        uint32_t m_size = 0, m_align = 0, m_glueCount = 0;
        uint32_t m_text = 0, m_unitsStart = 0, m_lo = 0, m_hi = 0;
        uint32_t m_min = 0, m_max = 0, m_found = 0; // contexts, and the state found last
        unsigned m_maxOrder = 0, m_orderFall = 0, m_initEsc = 0, m_prevSuccess = 0, m_hiBits = 0;
        int32_t m_runLength = 0, m_initRL = 0;
        uint8_t m_indexToUnits[kIndexes] = {}, m_unitsToIndex[128] = {}, m_statsToSee[256] = {}, m_statsToBin[256] = {};
        uint32_t m_free[kIndexes] = {};
        See m_dummy, m_see[25][16];
        uint16_t m_bin[128][64] = {};
    };

    // 7-Zip's range decoder for it
    struct Ppmd7zRange
    {
        explicit Ppmd7zRange(Bytes &b) : in(b) {}
        Bytes &in;
        uint32_t range = 0xFFFFFFFFu, code = 0;
        void init()
        {
            if (in.need() != 0)
                damaged("a bad PPMd start");
            for (int i = 0; i < 4; ++i)
                code = (code << 8) | in.need();
        }
        uint32_t threshold(uint32_t total)
        {
            if (!total || !(range /= total))
                damaged("a broken PPMd stream");
            return code / range;
        }
        void take(uint32_t start, uint32_t size)
        {
            code -= start * range;
            range *= size;
            normalize();
        }
        unsigned bit(uint32_t size0, uint32_t total)
        {
            const uint32_t bound = range / total * size0;
            const unsigned b = code >= bound;
            if (b)
            {
                code -= bound;
                range -= bound;
            }
            else
                range = bound;
            normalize();
            return b;
        }
        void normalize()
        {
            for (int i = 0; i < 2 && range < (1u << 24); ++i)
            {
                code = (code << 8) | in.need();
                range <<= 8;
            }
        }
    };

    class PpmdSource final : public Source
    {
    public:
        // `props`: the order, then the memory size
        PpmdSource(Source &src, const std::vector<uint8_t> &props, Budget &budget) : m_in(src), m_rc(m_in)
        {
            if (props.size() < 5 || props[0] < 2 || props[0] > 64 || le32(&props[1]) < PpmdModel::kMinMemory || le32(&props[1]) > PpmdModel::kMaxMemory)
                damaged("bad PPMd settings");
            m_model.alloc(budget, le32(&props[1]));
            m_model.start(props[0]);
            m_rc.init();
        }
        size_t read(uint8_t *p, size_t n) override
        {
            for (size_t i = 0; i < n; ++i)
            {
                const int s = m_model.symbol(m_rc);
                if (s == PpmdModel::kEnd)
                    return i;
                if (s < 0)
                    damaged("a broken PPMd stream");
                p[i] = static_cast<uint8_t>(s);
            }
            return n;
        }

    private:
        Bytes m_in;
        PpmdModel m_model;
        Ppmd7zRange m_rc;
    };
}
