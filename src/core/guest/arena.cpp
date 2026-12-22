// [shared] arena.h
#include "core/guest/arena.h"

#include <algorithm>

namespace core::guestarena
{
    uint32_t Arena::sizeOf(uint32_t at) const
    {
        const auto it = m_live.find(at);
        return it == m_live.end() ? 0u : it->second;
    }

    void Arena::eraseBig(std::map<uint32_t, uint32_t>::iterator it)
    {
        const auto range = m_bigBySize.equal_range(it->second);
        for (auto s = range.first; s != range.second; ++s)
            if (s->second == it->first)
            {
                m_bigBySize.erase(s);
                break;
            }
        m_bigByAt.erase(it);
    }

    void Arena::giveBig(uint32_t at, uint32_t size)
    {
        if (!size)
            return;
        // the free range after it, and the one before, when they touch
        auto next = m_bigByAt.lower_bound(at);
        if (next != m_bigByAt.end() && next->first == at + size)
        {
            size += next->second;
            eraseBig(next);
        }
        auto after = m_bigByAt.lower_bound(at);
        if (after != m_bigByAt.begin())
        {
            auto prev = std::prev(after);
            if (prev->first + prev->second == at)
            {
                at = prev->first;
                size += prev->second;
                eraseBig(prev);
            }
        }
        if (at + size == m_top && m_end) // the untouched rest grows back
        {
            m_top = at;
            return;
        }
        m_bigByAt.emplace(at, size);
        m_bigBySize.emplace(size, at);
    }

    uint32_t Arena::take(uint32_t rounded)
    {
        if (rounded <= kSmallMax)
        {
            std::vector<uint32_t> &list = m_small[rounded / kAlign];
            if (!list.empty())
            {
                const uint32_t at = list.back();
                list.pop_back();
                return at;
            }
        }
        else if (auto fit = m_bigBySize.lower_bound(rounded); fit != m_bigBySize.end())
        {
            const uint32_t at = fit->second, size = fit->first;
            eraseBig(m_bigByAt.find(at));
            const uint32_t rest = size - rounded;
            if (rest > kSmallMax)
                giveBig(at + rounded, rest);
            else if (rest)
                m_small[rest / kAlign].push_back(at + rounded);
            return at;
        }
        if (m_end - m_top < rounded)
        {
            if (!m_grow)
                return 0;
            uint32_t got = 0;
            const uint32_t want = std::max(m_step, rounded + kAlign);
            const uint32_t base = m_grow(want, got);
            if (!base || got < rounded + kAlign)
                return 0;
            // what is left of the last region becomes a free range
            if (m_end > m_top)
            {
                const uint32_t rest = m_end - m_top;
                if (rest > kSmallMax)
                {
                    m_bigByAt.emplace(m_top, rest);
                    m_bigBySize.emplace(rest, m_top);
                }
                else
                    m_small[rest / kAlign].push_back(m_top);
            }
            m_top = (base + kAlign - 1u) & ~(kAlign - 1u);
            m_end = (base + got) & ~(kAlign - 1u);
            m_stats.regionBytes += got;
            ++m_stats.regions;
            ++m_stats.grows;
        }
        const uint32_t at = m_top;
        m_top += rounded;
        return at;
    }

    uint32_t Arena::alloc(uint32_t bytes)
    {
        const uint32_t rounded = std::max(kAlign, (bytes + kAlign - 1u) & ~(kAlign - 1u));
        if (rounded < bytes) // wrapped around
            return 0;
        const uint32_t at = take(rounded);
        if (!at)
        {
            ++m_stats.failed;
            return 0;
        }
        m_live[at] = rounded;
        ++m_stats.allocs;
        m_stats.liveBytes += rounded;
        m_stats.mostLiveBytes = std::max(m_stats.mostLiveBytes, m_stats.liveBytes);
        return at;
    }

    bool Arena::free(uint32_t at)
    {
        const auto it = m_live.find(at);
        if (it == m_live.end())
            return false;
        const uint32_t size = it->second;
        m_live.erase(it);
        ++m_stats.frees;
        m_stats.liveBytes -= size;
        if (size <= kSmallMax)
            m_small[size / kAlign].push_back(at);
        else
            giveBig(at, size);
        return true;
    }
}
