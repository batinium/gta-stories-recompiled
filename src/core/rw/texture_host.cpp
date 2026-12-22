// See texture_host.h.
#include "core/rw/texture_host.h"

#include "rhi/rhi.h" // cardMemoryBytes
#include "util/env.h"

#include <algorithm>

#if defined(__APPLE__)
#include <sys/sysctl.h>
#include <sys/types.h>
#if defined(SA_IOS) && __has_include(<os/proc.h>)
#include <os/proc.h>
#define CORE_HAS_OS_PROC 1
#endif
#elif defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace core::rw::teximage
{
    static uint64_t physicalRam()
    {
#if defined(__APPLE__)
        uint64_t mem = 0;
        size_t n = sizeof(mem);
        if (sysctlbyname("hw.memsize", &mem, &n, nullptr, 0) == 0)
            return mem;
        return 0;
#elif defined(_WIN32)
        MEMORYSTATUSEX st{};
        st.dwLength = sizeof(st);
        return GlobalMemoryStatusEx(&st) ? static_cast<uint64_t>(st.ullTotalPhys) : 0;
#else
        const long pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGE_SIZE);
        return pages > 0 && size > 0 ? uint64_t(pages) * uint64_t(size) : 0;
#endif
    }
    // [sa] What the replacements may take before the warning: a conservative share of what the system gives the app.
    // iOS: 60 % of os_proc_available_memory (the app's own limit); Android: 25 % of the RAM (the app's heap class is
    // not known here, the system ends apps that use much more than that); desktop: 40 % of the RAM, and 6 GB of it are left alone. At least 512 MB.
    // A graphics card with its own memory holds the textures there: at most 60 % of it (the picture, its effects and the game's
    // own textures need the rest). SA_TEXMOD_CARD_MB=N stands in for the card's size (tests).
    // SA_TEXMOD_DEVICE_MB=N overrides it all (tests, or a player who knows better). 0 / no RAM figure: 2048 MB.
    uint64_t deviceLimitBytes(std::string *how)
    {
        if (const long long e = sa_env::int64Or("SA_TEXMOD_DEVICE_MB", 0); e > 0)
        {
            if (how)
                *how = "SA_TEXMOD_DEVICE_MB";
            return uint64_t(e) << 20;
        }
        constexpr uint64_t kMin = 512ull << 20;
        uint64_t v = 0;
        std::string h;
#if defined(CORE_HAS_OS_PROC)
        if (const size_t avail = os_proc_available_memory(); avail > 0)
            v = uint64_t(avail) / 10 * 6, h = "60% of the memory iOS lets the app use";
#endif
        if (!v)
        {
            const uint64_t ram = physicalRam();
#if defined(__ANDROID__) || defined(SA_IOS)
            v = ram / 4, h = "25% of the device's memory";
#else
            // a small computer keeps 6 GB for the game itself (about 3 GB) and the system: 8 GB of memory leaves 2 GB, not 3.2
            constexpr uint64_t kRest = 6ull << 30;
            v = ram / 10 * 4, h = "40% of the computer's memory";
            if (const uint64_t left = ram > kRest ? ram - kRest : 0; left < v)
                v = left, h = "the computer's memory less 6 GB for the game and the system";
#endif
            if (!ram)
                v = 2048ull << 20, h = "a default (memory size unknown)";
        }
        const long long cardMb = sa_env::int64Or("SA_TEXMOD_CARD_MB", 0);
        const uint64_t card = cardMb > 0 ? uint64_t(cardMb) << 20 : rhi::cardMemoryBytes();
        if (card && card / 10 * 6 < v)
            v = card / 10 * 6, h = "60% of the graphics card's memory";
        if (how)
            *how = h;
        return std::max(v, kMin);
    }

    // Share of see-through texels of a disc texture (alpha below half of the PS2's 0x80): 32-bit pixels, or 4 / 8-bit
    // indices through a 32-bit palette (8-bit palettes are stored CSM1-swizzled: index bits 3 and 4 swapped). The order
    // of the pixels does not matter for a share, so swizzled uploads count the same. Other formats: 0 (unknown).
    Alpha alphaRange(const uint8_t *d, const Ps2Texture &t)
    {
        const uint8_t *px = d + t.pixelOffset;
        uint64_t clear = 0, total = 0;
        uint8_t least = 0xFFu;
        if (t.depth == 32 && !t.clutBytes)
        {
            for (size_t i = 3; i < t.pixelBytes; i += 4, ++total)
                clear += px[i] < 0x40u, least = std::min(least, px[i]);
        }
        else if ((t.depth == 8 && t.clutBytes >= 1024) || (t.depth == 4 && t.clutBytes >= 64))
        {
            const uint8_t *clut = d + t.clutOffset;
            bool seeThrough[256] = {};
            const uint32_t entries = t.depth == 8 ? 256u : 16u;
            for (uint32_t i = 0; i < entries; ++i)
            {
                const uint32_t slot = t.depth == 8 ? ((i & ~0x18u) | ((i & 0x08u) << 1) | ((i & 0x10u) >> 1)) : i;
                seeThrough[i] = clut[slot * 4u + 3u] < 0x40u;
                least = std::min(least, clut[slot * 4u + 3u]); // of the palette: a colour that no texel uses counts too
            }
            for (size_t i = 0; i < t.pixelBytes; ++i)
            {
                if (t.depth == 8)
                    clear += seeThrough[px[i]], ++total;
                else
                    clear += seeThrough[px[i] & 0x0Fu] + seeThrough[px[i] >> 4], total += 2;
            }
        }
        return total ? Alpha{static_cast<uint8_t>(clear * 100u / total), least >= 0x7Fu} : Alpha{};
    }
    std::shared_ptr<std::vector<uint32_t>> toPs2(const std::vector<uint32_t> &rgba)
    {
        auto out = std::make_shared<std::vector<uint32_t>>(rgba.size());
        for (size_t i = 0; i < rgba.size(); ++i)
        {
            const uint32_t a = rgba[i] >> 24;
            (*out)[i] = (rgba[i] & 0x00FFFFFFu) | (((a * 128u + 127u) / 255u) << 24);
        }
        return out;
    }
}
