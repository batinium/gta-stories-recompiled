// [sa] Only in a build with SA_PARDRAW_BUILD=1 (CMakeLists.txt), where the compiler line includes this file before everything
// else: the scratchpad accesses in the recompiled code then follow the thread, so a side executor (ps2_side_executor.h) has a
// scratchpad of its own. ps2_runtime.h reaches the scratchpad through templates and one global pointer and must not change (its
// text is the game packs' interface); these plain functions are preferred over its templates.
#pragma once

#if defined(__cplusplus)
#define PS2X_SIDE_SCRATCHPAD 1

#include "runtime/ps2_memory.h"

#include <cstddef>
#include <cstring>

// This thread's scratchpad, as a distance from the main one
inline constinit thread_local std::ptrdiff_t t_ps2ScratchpadShift = 0;

template <typename T>
inline bool ps2SideScratchLoad(uint32_t vaddr, T &value)
{
    const uint32_t off = vaddr - PS2_SCRATCHPAD_BASE;
    if ((off & ~((PS2_SCRATCHPAD_SIZE - 1u) & ~static_cast<uint32_t>(sizeof(T) - 1u))) != 0u)
        return false;
    std::memcpy(&value, g_ps2ScratchpadHost + t_ps2ScratchpadShift + off, sizeof(T));
    return true;
}
template <typename T>
inline bool ps2SideScratchStore(uint32_t vaddr, const T &value)
{
    const uint32_t off = vaddr - PS2_SCRATCHPAD_BASE;
    if ((off & ~((PS2_SCRATCHPAD_SIZE - 1u) & ~static_cast<uint32_t>(sizeof(T) - 1u))) != 0u)
        return false;
    std::memcpy(g_ps2ScratchpadHost + t_ps2ScratchpadShift + off, &value, sizeof(T));
    return true;
}

inline bool ps2ScratchLoad(uint32_t vaddr, uint8_t &value) { return ps2SideScratchLoad(vaddr, value); }
inline bool ps2ScratchLoad(uint32_t vaddr, uint16_t &value) { return ps2SideScratchLoad(vaddr, value); }
inline bool ps2ScratchLoad(uint32_t vaddr, uint32_t &value) { return ps2SideScratchLoad(vaddr, value); }
inline bool ps2ScratchLoad(uint32_t vaddr, uint64_t &value) { return ps2SideScratchLoad(vaddr, value); }
inline bool ps2ScratchLoad(uint32_t vaddr, __m128i &value) { return ps2SideScratchLoad(vaddr, value); }
inline bool ps2ScratchStore(uint32_t vaddr, const uint8_t &value) { return ps2SideScratchStore(vaddr, value); }
inline bool ps2ScratchStore(uint32_t vaddr, const uint16_t &value) { return ps2SideScratchStore(vaddr, value); }
inline bool ps2ScratchStore(uint32_t vaddr, const uint32_t &value) { return ps2SideScratchStore(vaddr, value); }
inline bool ps2ScratchStore(uint32_t vaddr, const uint64_t &value) { return ps2SideScratchStore(vaddr, value); }
inline bool ps2ScratchStore(uint32_t vaddr, const __m128i &value) { return ps2SideScratchStore(vaddr, value); }

// The host functions that take guest pointers (memcpy and the other library calls). ps2_memory.h is done at this point, so what
// comes after this file gets these instead.
inline uint8_t *ps2SideScratchpad()
{
    uint8_t *const host = ps2GetScratchpadHostPtr();
    return host ? host + t_ps2ScratchpadShift : nullptr;
}
inline uint8_t *ps2SideMemPtr(uint8_t *rdram, uint32_t addr)
{
    uint8_t *const p = getMemPtr(rdram, addr);
    const uint8_t *const spr = g_ps2ScratchpadHost;
    return p && spr && p >= spr && p < spr + PS2_SCRATCHPAD_SIZE ? p + t_ps2ScratchpadShift : p;
}
inline const uint8_t *ps2SideConstMemPtr(const uint8_t *rdram, uint32_t addr)
{
    return ps2SideMemPtr(const_cast<uint8_t *>(rdram), addr);
}

// And "a checkpoint fired, unwind to the scheduler": one flag for all threads (ps2_runtime.h) made the side executor give up its
// guest calls half way whenever the game thread was unwinding. Its readers are the generated code and the hooks; this turns the
// declaration there into that of this function. Written in ps2_runtime.cpp only.
inline constinit thread_local bool t_ps2CheckpointUnwind = false;
inline bool ps2CheckpointUnwind() { return t_ps2CheckpointUnwind; }
#define g_checkpointUnwind (ps2CheckpointUnwind())

// Host code that takes the pointer itself: the same. (It read the main scratchpad on the side thread, so every packet buffer the
// natively run "room for a packet" copied out was the wrong one: display lists that ended after 1.7 KB, textures piling up.)
#define g_ps2ScratchpadHost (ps2SideScratchpad())
#define ps2GetScratchpadHostPtr ps2SideScratchpad
#define getMemPtr ps2SideMemPtr
#define getConstMemPtr ps2SideConstMemPtr
#endif
