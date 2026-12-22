// [android] San Andreas' side of the shared start-up (android_game.h).
#include "android/android_game.h"

#include "android/https_android.h" // the achievements' HTTPS and token sealing through the app's Java
#include "disc/known_games.h"
#include "game/sa_diag.h" // noteLogLine

int sa_game_main(int argc, char *argv[]);

namespace host
{
    const sa_android::Game &androidApp()
    {
        // [sa] a guest fault in the log gets its own report (noteLogLine, sa_diag.h)
        static const sa_android::Game sa = {
            {gtasa::disc::kGameSa.id, gtasa::disc::kGameSa.elfSha1, gtasa::disc::kTitle}, {}, &sa_game_main, &sa_android_https::installForGame, nullptr, &gtasa::diag::noteLogLine};
        return sa;
    }
}
