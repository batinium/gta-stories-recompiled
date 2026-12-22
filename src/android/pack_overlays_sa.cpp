// [android] [ios] San Andreas' overlay dispatcher when its code is a game pack (pack_abi.h): src/game/sa_overrides.cpp calls these
// (game/sa_overlays.h). In the desktop build it is the generated registry itself; here it forwards to the pack's copy.
#include "android/pack_abi.h"
#include "android/pack_loader.h"
#include "game/sa_overlays.h"

#include "ps2_runtime.h"

#include <atomic>

namespace
{
    std::atomic<int> g_pendingOverlay{0}; // an overlay chosen before the pack was there (never, in practice)
}

namespace sa_overlays
{
    void install()
    {
        const sa_pack::Info *pack = sa_android::loadedPack();
        if (!pack || !pack->overlaysInstall)
            return;
        pack->overlaysInstall();
        if (const int pending = g_pendingOverlay.exchange(0); pending && pack->overlaysSetActiveId)
            pack->overlaysSetActiveId(pending);
    }

    // dup-ok: hands the call to the pack; tests/pack/fake_pack.cpp is the pretend pack it is tested with
    void setActiveId(int id)
    {
        const sa_pack::Info *pack = sa_android::loadedPack();
        if (pack && pack->overlaysSetActiveId)
            pack->overlaysSetActiveId(id);
        else
            g_pendingOverlay.store(id);
    }

    // dup-ok: hands the call to the pack, as setActiveId does
    bool setActiveByName(const char *name)
    {
        const sa_pack::Info *pack = sa_android::loadedPack();
        return pack && pack->overlaysSetActiveByName ? pack->overlaysSetActiveByName(name) : false;
    }

    PS2Runtime::RecompiledFunction cutsceneFunction(uint32_t address)
    {
        const sa_pack::Info *pack = sa_android::loadedPack();
        if (pack && pack->overlayCutsceneFunction)
            return reinterpret_cast<PS2Runtime::RecompiledFunction>(pack->overlayCutsceneFunction(address));
        return nullptr;
    }
}
