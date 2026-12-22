// A short text handed to the system's own share menu (AirDrop, Messages, Mail ...): the Multiplayer page's invite. macOS only
// (text_share_macos.mm). Windows and Linux have no such menu, and a phone's share hook takes files only (report_share.h): they have
// "Copy invite". Nothing is sent by this code; the person picks who gets it in the system's menu.
#pragma once

#include <string>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace launcher
{
#if defined(__APPLE__) && TARGET_OS_OSX
    inline constexpr bool kTextShare = true;
    // Opens the menu at a button (pixels from the window's top left). `fileName`: AirDrop takes no plain text, so there, and only
    // there, the text goes as a small file of that name; it is deleted once sent or cancelled, and when the launcher ends.
    // Between frames, on the main thread (screens' shell.pending). False: there is no window to open it in.
    bool shareText(const std::string &text, const std::string &fileName, float x, float y, float w, float h);
#else
    inline constexpr bool kTextShare = false;
    inline bool shareText(const std::string &, const std::string &, float, float, float, float) { return false; }
#endif
}
