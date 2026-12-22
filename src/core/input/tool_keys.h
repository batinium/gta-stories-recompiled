// [sa] Tool keys (docs/UX_MENUS.md section 3, docs/CONTROLS.md "Tool keys", docs/MODS.md "Mod keys"): ONE dispatcher for the tool
// keys - F8 screenshot, F9 bug capture, F12 video, F10 report page, F3 debug overlay, F4 performance log - so the way a key is read
// (plain F-key, Ctrl+Shift chord, or no direct keys) is decided in one place. Shared by both games (docs/SHARED_CODE.md); what it
// asks of the game is in core/host.h. The decisions are in tool_keys_core.h (tested alone: tools/toolkeys_check.py). San Andreas'
// mod scripts are kept off the port's keys by game/sa_portkeys.h, which reads this dispatcher.
//
// controls.tool_keys (SA_TOOL_KEYS=0|1|2): 1 Chord (Ctrl+Shift + the tool's key; new installs), 2 Plain F-keys (the old
// behaviour; an sa.ini from before defaults.version 5 keeps it), 0 Off (hub only). controls.tool_chord picks the modifiers.
// A game that does not register these two (registerSettings) reads its tool keys as plain keys.
// The per-tool keys (controls.screenshot_key, bugshot_key, record_key, report_key, dbg_key, perf_key) keep their values and
// meaning; the mode only adds the modifier requirement. A new install has no plain F10 (the report page is F5 > Tools).
#pragma once

#include "core/input/tool_keys_core.h"

#include <string>

namespace core::toolkeys
{
    // Main thread, before settings::load(): controls.tool_keys, controls.tool_chord, controls.dbg_key, controls.perf_key. Without
    // it toolMode() is Plain (a game that registers only the keys of the tools it has).
    void registerSettings();
    // Main thread, before the game runs: the `toolkeys` command; the performance overlay asks this dispatcher for F3 / F4 (the old
    // hard-coded tests).
    void install();

    Mode toolMode();
    Chord chord();
    int toolKey(Tool t); // the key bound to the tool, 0 = none
    // Main thread, in the frame: the tool's key went down now and the mode allows it (a key setting waiting for its key: no).
    bool pressed(Tool t);
    // [sa] Tools tab (F5 > Tools), the pad chord: start the tool without its key. The next pressed(t) of the tool's own code returns true
    // once (any thread, any mode, even with no key bound), so the tool runs exactly as if its key had been pressed.
    void startTool(Tool t);
    // The tool has a request waiting (a test reads it; the owner's pressed() takes it).
    bool requestPending(Tool t);
    // A phone or tablet whose player is not at a keyboard: no text names a key there.
    bool keylessScreen();
    // The key as the player presses it ("Ctrl+Shift+F9", "F9", "" when it does nothing now, or on a keylessScreen()).
    std::string toolKeyLabel(Tool t);
    // A sentence for an F2 help text from the LIVE setting: "{0} shows the next page." with the key in it ({0}), or
    // "The trainer menu's Tools tab (F5) has it." when the tool has no key now (mode Off, or no key bound). Never a fixed key.
    std::string keyHint(Tool t, const char *pattern);
    // "Ctrl+Shift+F8 screenshot, Ctrl+Shift+F9 bug capture, ..." for the toasts and docs-like texts ("" in Off mode).
    std::string toolKeysText();

    // Any thread: the Ctrl / Shift / Alt keys held now (keyboard or the control channel)
    Mods mods();
}
