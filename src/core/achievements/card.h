// Achievement pop-ups: the cards that say an achievement was unlocked, a counter moved, the player signed in, cheats turned
// the achievements off or the connection changed. Drawing and queue only: the achievements (game.cpp) call
// push(); nothing here knows RetroAchievements. docs/UX_MENUS.md "Achievement pop-ups"; the pure half (queue, text cut, size,
// place) is src/ui/achievement_card_core.h.
//
//   push(Card)   any thread; cards wait in one queue and show one after another, none is dropped (a Progress card replaces an
//                older one)
//   draw()       main thread, once per host frame inside the Dear ImGui frame (settings_menu.cpp drawSettingsMenu); draws nothing
//                and costs a flag test while the list is empty. Takes no input, never pauses the game. Cards wait (time stands
//                still) while a full-screen menu, a loading screen or a fade hides the picture.
//
// Settings (hidden for now, F2 > Interface): ui.achievement_popups (SA_ACH_POPUPS) and audio.achievement_sound (SA_ACH_SOUND).
// Control channel: `achcard demo unlock|progress|signedin|locked|offline|online|many|long|badge`, `achcard state`, `achcard clear`.
#pragma once

#include "ui/achievement_card_core.h"

namespace ui::achcard
{
    void push(Card card);       // any thread
    void draw();                // main thread, once per host frame
    void registerSettings();    // ui.achievement_popups, audio.achievement_sound (hidden rows)
    void install();             // the `achcard` control command
    // What the cards ask of their game; every part may be left out
    struct Host
    {
        std::vector<Rect> (*hudZones)(const Rect &picture) = nullptr; // the HUD to keep clear of (Env::hud)
        int (*hudLayout)() = nullptr;                                 // a number that changes when the HUD's places do
        bool (*pictureCovered)() = nullptr;                           // the pause menu, loading, a fade: the cards wait
        void (*unlockSound)() = nullptr;
    };
    void setCardHost(const Host &host); // before the first draw()
    bool hasSound();             // the game can play one
    bool popupsOn();             // ui.achievement_popups
    bool soundOn();             // audio.achievement_sound
}
