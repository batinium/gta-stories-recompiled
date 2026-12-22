// [android] GTA Stories' side of the shared start-up (src/android/android_game.h): which of the two cities this start is. The launcher
// says it (SA_TITLE: "vcs" or "lcs") with that city's data folder and game pack; without it, Vice City Stories.
#include "android/android_game.h"
#include "android/feel.h"

#include "game/env_alias.h"
#include "game/known_games.h"
#include "util/env.h"

#include <cstdlib>
#include <string>

int vcs_game_main(int argc, char *argv[]);

namespace
{
    const vcs::disc::KnownGame &title()
    {
        const vcs::disc::KnownGame *known = vcs::disc::gameById(sa_env::strOr("SA_TITLE", "vcs").c_str());
        return known ? *known : vcs::disc::kGameVcs;
    }

    // after files/env.txt: the switches under both names, and the one of the versions before for the system's GPU driver
    void prepare()
    {
        const std::string app = sa_env::strOr("SA_APP_DIR", ".");
        setenv("VCS_APP_DIR", app.c_str(), 1); // vcs.ini is there
        vcs::env_alias::applyAll();
        if (!sa_env::flag("SA_GPU_DRIVERS", true))
            setenv("SA_GPU_DRIVER_OFF", "1", 1);
    }
}

namespace vcs_android
{
    const char *loadedGameId() { return title().id; } // main.cpp
}

namespace host
{
    const sa_android::Game &androidApp()
    {
        static const sa_android::Game stories = {
            {title().id, title().elfSha1, title().title},
            {"GTA Stories Recompiled", "This disc is not the supported one (the USA disc of the city you chose). Choose your disc again"},
            &vcs_game_main, &prepare, nullptr, nullptr};
        return stories;
    }
}
