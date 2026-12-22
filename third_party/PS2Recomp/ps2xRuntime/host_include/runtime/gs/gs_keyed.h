// Small containers for the GS back end's per-draw lookups (gs_hw.cpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ps2x::gs
{
    // [gta-recomp][lcs] uint64 -> uint64 map, open addressing (linear probing, backward-shift erase), for the GS stage's
    // per-draw lookups (the native draws' mesh LRU): an unordered_map's find there - a division and a node pointer chase
    // per draw, the node cold in cache with ~10,000 meshes - was ~6% of the GS stage in Fort Staunton. The table grows
    // at half full. Key 0 has its own slot. Iteration order differs from unordered_map's (only evictMeshes iterates: it
    // sorts by age, and which of equally old meshes goes first was never fixed - a cache either way).
    class FlatMap64
    {
    public:
        uint64_t *find(uint64_t key)
        {
            if (key == 0u)
                return m_hasZero ? &m_zero : nullptr;
            if (m_slots.empty())
                return nullptr;
            for (size_t i = slot(key);; i = (i + 1u) & m_mask)
            {
                if (m_slots[i].first == key)
                    return &m_slots[i].second;
                if (m_slots[i].first == 0u)
                    return nullptr;
            }
        }
        uint64_t &operator[](uint64_t key)
        {
            if (uint64_t *v = find(key))
                return *v;
            if (key == 0u)
            {
                m_hasZero = true;
                ++m_count;
                m_zero = 0u;
                return m_zero;
            }
            if ((m_count + 1u) * 2u > m_slots.size())
                grow();
            size_t i = slot(key);
            while (m_slots[i].first != 0u)
                i = (i + 1u) & m_mask;
            m_slots[i] = {key, 0u};
            ++m_count;
            return m_slots[i].second;
        }
        void erase(uint64_t key)
        {
            if (key == 0u)
            {
                if (m_hasZero)
                    --m_count;
                m_hasZero = false;
                return;
            }
            if (m_slots.empty())
                return;
            size_t i = slot(key);
            while (m_slots[i].first != key)
            {
                if (m_slots[i].first == 0u)
                    return;
                i = (i + 1u) & m_mask;
            }
            --m_count;
            for (size_t j = (i + 1u) & m_mask;; j = (j + 1u) & m_mask) // backward shift: no tombstones
            {
                if (m_slots[j].first == 0u)
                    break;
                const size_t home = slot(m_slots[j].first);
                // j's entry may move to the hole at i unless its home lies cyclically in (i, j]
                if (((j - home) & m_mask) >= ((j - i) & m_mask))
                {
                    m_slots[i] = m_slots[j];
                    i = j;
                }
            }
            m_slots[i] = {0u, 0u};
        }
        size_t size() const { return m_count; }
        void clear() // the room stays
        {
            if (m_count)
                m_slots.assign(m_slots.size(), {0u, 0u});
            m_count = 0;
            m_hasZero = false;
        }
        template <class F> void forEach(F f) const
        {
            if (m_hasZero)
                f(uint64_t(0), m_zero);
            for (const auto &s : m_slots)
                if (s.first != 0u)
                    f(s.first, s.second);
        }

    private:
        size_t slot(uint64_t key) const { return static_cast<size_t>((key * 0x9E3779B97F4A7C15ull) >> 32) & m_mask; }
        void grow()
        {
            std::vector<std::pair<uint64_t, uint64_t>> old = std::move(m_slots);
            m_slots.assign(old.empty() ? 1024u : old.size() * 2u, {0u, 0u});
            m_mask = m_slots.size() - 1u;
            for (const auto &s : old)
                if (s.first != 0u)
                {
                    size_t i = slot(s.first);
                    while (m_slots[i].first != 0u)
                        i = (i + 1u) & m_mask;
                    m_slots[i] = s;
                }
        }
        std::vector<std::pair<uint64_t, uint64_t>> m_slots;
        size_t m_mask = 0, m_count = 0;
        bool m_hasZero = false;
        uint64_t m_zero = 0;
    };

    // [sa] 64-bit key -> an object of its own: the unordered_map that owns them, and a flat table from key to pointer for the draws'
    // lookups (two a draw on the main thread; the map's find - a division, a bucket, a node, all cold with ~10,000 entries - was 6%
    // of that thread on the Las Vegas Strip).
    template <class T> class KeyedObjects
    {
    public:
        T *get(uint64_t key)
        {
            const uint64_t *at = m_at.find(key);
            return at ? reinterpret_cast<T *>(static_cast<uintptr_t>(*at)) : nullptr;
        }
        void set(uint64_t key, std::unique_ptr<T> object)
        {
            m_at[key] = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(object.get()));
            m_own[key] = std::move(object);
        }
        void erase(uint64_t key)
        {
            m_at.erase(key);
            m_own.erase(key);
        }
        std::unique_ptr<T> take(uint64_t key) // out of the table (null: not there)
        {
            auto it = m_own.find(key);
            if (it == m_own.end())
                return nullptr;
            std::unique_ptr<T> object = std::move(it->second);
            m_own.erase(it);
            m_at.erase(key);
            return object;
        }
        size_t size() const { return m_own.size(); }
        bool empty() const { return m_own.empty(); }
        auto begin() const { return m_own.begin(); }
        auto end() const { return m_own.end(); }

    private:
        std::unordered_map<uint64_t, std::unique_ptr<T>> m_own;
        FlatMap64 m_at;
    };

    // [sa] A queue by position whose entries never move (a deque's promise): a ring of pointers, popped entries kept for the next push.
    // std::deque's operator[] divides by its block size; the pending uploads are looked up ~20,000 times a frame.
    template <class T> class StableQueue
    {
    public:
        size_t size() const { return m_count; }
        bool empty() const { return m_count == 0u; }
        T &operator[](size_t i) { return *m_ring[(m_head + i) & (m_ring.size() - 1u)]; }
        const T &operator[](size_t i) const { return *m_ring[(m_head + i) & (m_ring.size() - 1u)]; }
        T &front() { return (*this)[0]; }
        void push_back(T &&value)
        {
            if (m_count == m_ring.size())
                grow();
            std::unique_ptr<T> &slot = m_ring[(m_head + m_count) & (m_ring.size() - 1u)];
            if (slot)
                *slot = std::move(value);
            else
                slot = std::make_unique<T>(std::move(value));
            ++m_count;
        }
        void pop_front()
        {
            *m_ring[m_head] = T{}; // what it held goes now, as a deque's entry
            m_head = (m_head + 1u) & (m_ring.size() - 1u);
            --m_count;
        }

    private:
        void grow()
        {
            std::vector<std::unique_ptr<T>> bigger(m_ring.empty() ? 256u : m_ring.size() * 2u);
            for (size_t i = 0; i < m_count; ++i)
                bigger[i] = std::move(m_ring[(m_head + i) & (m_ring.size() - 1u)]);
            m_ring = std::move(bigger);
            m_head = 0u;
        }
        std::vector<std::unique_ptr<T>> m_ring; // a power of two
        size_t m_head = 0u, m_count = 0u;
    };
}
