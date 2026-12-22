// See orientation.h. Android: a message to the game's activity, which asks the system (android/shared ScreenOrientation.java; it
// also reads the setting itself before the first frame, so that the game does not start one way and turn). iOS: SDL's list of ways,
// read again by the view controller (ios_orientation.mm).
#include "platform/orientation.h"

#include <SDL3/SDL.h>

#include <cstdio>

#if defined(SA_IOS)
#include "ios/ios_orientation.h"
#endif

namespace platform
{
    bool screenTurns()
    {
#if defined(__ANDROID__) || defined(SA_IOS)
        return true;
#else
        return false;
#endif
    }

    void setOrientation(Orientation o)
    {
        if (!screenTurns())
            return;
        std::fprintf(stderr, "[platform] orientation: %s\n", o == Orientation::Portrait ? "portrait" : o == Orientation::Landscape ? "landscape" : "auto");
#if defined(__ANDROID__)
        SDL_SendAndroidMessage(0x8003, static_cast<Sint32>(o)); // ScreenOrientation.MSG_ORIENTATION
#elif defined(SA_IOS)
        SDL_SetHint(SDL_HINT_ORIENTATIONS, o == Orientation::Portrait    ? "Portrait PortraitUpsideDown"
                                           : o == Orientation::Landscape ? "LandscapeLeft LandscapeRight"
                                                                         : "LandscapeLeft LandscapeRight Portrait PortraitUpsideDown");
        sa_ios::orientationsChanged();
#endif
    }
}
