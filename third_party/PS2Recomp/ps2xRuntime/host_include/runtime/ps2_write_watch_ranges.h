// [sa] Which parts of guest RAM the write watch has to look at. The only reader of the page generations is the chain image
// store (ps2_memory.cpp): the textures the VIF1 chains upload. Asking the OS about all 256 MB at every kick cost 5-6% of the
// game thread on Windows; only the 1 MB blocks that hold such a texture matter.
// A game whose own code reads generations (a replay of draws whose memory is unchanged) calls watchEverything() once: then
// every kick scans all of guest RAM and touch() has nothing to do.
//
// Rules (they make a page's generation mean the same as with a scan of everything):
// - The first touch() of a kick scans every active block: pages written since the last scan get a new generation.
// - A block touched while not active becomes active: its record of written pages is taken (reset), then ALL its pages get a
//   new generation. Nothing recorded about the block before can match, and every write from here on is seen by the next
//   scan. The caller copies the bytes after touch().
// - A block not touched for kIdleKicks kicks is no longer scanned. (Its old generations are stale, but nobody may ask
//   without touch(), which makes it active again: new generations.)
// No OS calls here: `scan(firstPage, pages)` takes and resets the written pages of that range and bumps their generations.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace ps2writewatch
{
    // The write watch of guest RAM (ps2_write_watch.h) for the pages somebody asks about, on the thread that walks the chain:
    // beginKick() once per chain (costs nothing by itself), touch() before the generations of these pages are read and before
    // their bytes are copied. After watchEverything(), or with PS2X_WRITE_WATCH_RANGES=0, beginKick() is fold() (all of it at
    // every kick); PS2X_WRITE_WATCH_RANGES=1: only the asked pages, whatever the game says.
    void beginKick();
    void touch(uint32_t firstPage, uint32_t pages);
    void watchEverything(); // somebody reads generation() / unchangedSince() of pages without touch(); call it before the first chain

    class Ranges
    {
    public:
        static constexpr uint32_t kBlockPagesShift = 8u; // 256 pages of 4 KB: 1 MB
        static constexpr uint32_t kBlockPages = 1u << kBlockPagesShift;
        static constexpr uint64_t kIdleKicks = 240u;

        void configure(uint32_t pages)
        {
            m_pages = pages;
            m_blocks.assign((pages + kBlockPages - 1u) >> kBlockPagesShift, Block{});
            m_kick = 1u;
            m_scanned = false;
        }

        void beginKick()
        {
            ++m_kick;
            m_scanned = false;
        }

        template <class Scan>
        void touch(uint32_t firstPage, uint32_t pages, std::vector<uint32_t> &generations, Scan &&scan)
        {
            if (pages == 0u || firstPage >= m_pages)
                return;
            if (!m_scanned)
            {
                m_scanned = true;
                scanActive(scan);
            }
            const uint32_t lastPage = std::min(m_pages - 1u, firstPage + pages - 1u);
            for (uint32_t b = firstPage >> kBlockPagesShift; b <= lastPage >> kBlockPagesShift; ++b)
            {
                Block &block = m_blocks[b];
                block.usedKick = m_kick;
                if (block.active)
                    continue;
                block.active = true;
                const uint32_t from = b << kBlockPagesShift, to = std::min(m_pages, from + kBlockPages);
                scan(from, to - from);
                for (uint32_t p = from; p < to; ++p)
                    ++generations[p];
            }
        }

        uint32_t activeBlocks() const
        {
            return static_cast<uint32_t>(std::count_if(m_blocks.begin(), m_blocks.end(), [](const Block &b) { return b.active; }));
        }

    private:
        struct Block
        {
            uint64_t usedKick = 0;
            bool active = false;
        };

        template <class Scan>
        void scanActive(Scan &scan)
        {
            for (uint32_t b = 0; b < m_blocks.size();)
            {
                if (!keep(m_blocks[b]))
                {
                    ++b;
                    continue;
                }
                uint32_t end = b + 1u; // neighbours in one call
                while (end < m_blocks.size() && keep(m_blocks[end]))
                    ++end;
                const uint32_t from = b << kBlockPagesShift;
                scan(from, std::min(m_pages, end << kBlockPagesShift) - from);
                b = end;
            }
        }

        bool keep(Block &b) const
        {
            if (b.active && m_kick - b.usedKick > kIdleKicks)
                b.active = false;
            return b.active;
        }

        std::vector<Block> m_blocks;
        uint32_t m_pages = 0;
        uint64_t m_kick = 1u;
        bool m_scanned = false;
    };
}
