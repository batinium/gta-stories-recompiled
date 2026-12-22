// [android] Compiled into a city's game pack only: the pack's description (src/android/pack_abi.h).
#include "android/pack_abi.h"

#include "ps2_runtime.h"

extern "C" __attribute__((visibility("default"), used)) const sa_pack::Info *sa_pack_info()
{
    static const sa_pack::Info info = [] {
        sa_pack::Info i{}; // no San Andreas overlays: null
        i.magic = sa_pack::kMagic, i.format = sa_pack::kFormat, i.size = sizeof(sa_pack::Info);
        i.abi = SA_PACK_ABI, i.game = SA_PACK_GAME, i.elfSha1 = SA_PACK_ELF_SHA1, i.source = SA_PACK_SOURCE;
        i.table = g_ps2RecompiledFunctionTable, i.tableSlots = g_ps2RecompiledFunctionTableSlotCount;
        i.tableBase = g_ps2RecompiledFunctionTableBase, i.tableEnd = g_ps2RecompiledFunctionTableEnd;
        return i;
    }();
    return &info;
}
