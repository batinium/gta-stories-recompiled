// San Andreas' game descriptor (core/game_info.h). core::host::game() returns it (game/sa_core_host.cpp); the launcher reads it too.
#pragma once

#include "core/game_info.h"

namespace gtasa
{
    inline constexpr core::GameInfo kGameInfo = {
        "sa", "GTA San Andreas", "GTASARecomp", "SA", "SA_DATA_DIR", "sa_", "sa.ini", 47615};
}
