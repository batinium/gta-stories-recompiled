// [shared] A guest memory allocator kept on the host side (docs/SHARED_CODE.md): blocks of guest RAM handed out by address, with the
// bookkeeping (free lists, sizes) in host memory, so nothing of it lives in or can be broken by the game's memory. A game uses it to
// stand in for an allocator of its own that is too small or too slow: Bully's Lua (games/bully/script_mods.cpp) takes every Lua
// object from it, in regions the game's malloc gives, and grows by another region instead of running out.
//   - sizes are rounded up to 16 bytes and blocks are 16-byte aligned;
//   - up to 1 KB: one free list per size, reused as they are; bigger: best fit from free ranges, which join their neighbours;
//   - when no region has room, `grow(bytes)` is asked for a new one (its guest address, 0: none), at least `step` bytes.
// One thread at a time (the game's thread).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <unordered_map>
#include <vector>

namespace core::guestarena
{
    class Arena
    {
    public:
        using Grow = std::function<uint32_t(uint32_t bytes, uint32_t &got)>; // a region of at least `bytes` (got: its size), 0 if none

        void setGrow(Grow grow, uint32_t step) { m_grow = std::move(grow), m_step = step; }
        uint32_t alloc(uint32_t bytes);  // 0: no room (grow gave nothing)
        bool free(uint32_t at);          // false: not one of ours (it is the caller's to hand back elsewhere)
        bool owns(uint32_t at) const { return m_live.count(at) != 0; }
        uint32_t sizeOf(uint32_t at) const; // its rounded size, 0 if not ours

        struct Stats
        {
            uint64_t regionBytes = 0, liveBytes = 0, mostLiveBytes = 0, allocs = 0, frees = 0, grows = 0, failed = 0;
            uint32_t regions = 0;
        };
        const Stats &stats() const { return m_stats; }

    private:
        static constexpr uint32_t kSmallMax = 1024u, kAlign = 16u;
        uint32_t take(uint32_t rounded);
        void giveBig(uint32_t at, uint32_t size); // into the free ranges, joined with its neighbours
        void eraseBig(std::map<uint32_t, uint32_t>::iterator it);

        Grow m_grow;
        uint32_t m_step = 16u << 20;
        uint32_t m_top = 0, m_end = 0; // the newest region's untouched rest
        std::vector<std::vector<uint32_t>> m_small = std::vector<std::vector<uint32_t>>(kSmallMax / kAlign + 1u);
        std::map<uint32_t, uint32_t> m_bigByAt;           // free range: address -> size
        std::multimap<uint32_t, uint32_t> m_bigBySize;    // size -> address
        std::unordered_map<uint32_t, uint32_t> m_live;    // address -> rounded size
        Stats m_stats;
    };
}
