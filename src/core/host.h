// What the shared code of src/core asks of the game it runs in (docs/SHARED_CODE.md "How a game plugs in"). Each game defines
// these once: San Andreas in game/sa_core_host.cpp, Bully in games/bully/menu_host.cpp (game(), keyboardInUse and the like; the problem capture's in games/bully/recorder.cpp, the upscaler's in games/bully/picture.cpp). A game that misses one does not link.
// The menus have their own such interface (ui/menu_host.h).
#pragma once

#include "core/game_info.h"
#include "core/input/prompt_device.h"
#include "rhi/upscale.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace core::host
{
    // Any thread. What the game is: its data folder and the variable that moves it, the start of its file names, its control port,
    // its settings file (core/game_info.h). Defined once, from the game's own descriptor.
    const core::GameInfo &game();
    // Main thread. The player used the keyboard or the mouse last (not a pad or a finger): texts may name keys
    // (core::toolkeys::keylessScreen).
    bool keyboardInUse();
    // Any thread. A short message at the screen's edge for `seconds` (the tool keys' "Tool keys: ..." after a mode change).
    void sayFor(const std::string &text, float seconds);
    // Any thread. The button prompts on the keyboard (core::prompts::name): the name of the key that does what `b` does on the
    // pad right now, "" when no key does it (or the game names no keys: its menus then show their own key caps).
    std::string promptKeyName(core::prompts::Button b);
    // Any thread. The button prompts on the touch controls: the word of an on-screen button that is drawn as a word (Start:
    // "Pause"), "" for one drawn as the PS2 symbol (its PlayStation name is used).
    std::string promptTouchWord(core::prompts::Button b);

    // ---- the problem capture (core/capture/problem_capture.h). state.txt is the game's text, in this order: problemState, problemAnswers,
    // problemLog, what problemFiles returns.
    // Any thread. The folder the captures go into (SA_BUGSHOT_DIR still wins). San Andreas: next to sa.ini; Bully: <data>/captures.
    std::string capturesRoot();
    // Main thread, at the press. The top of state.txt: what the game is, the time, the build, the window, its own state, the changed
    // settings (core::capture::changedSettingsText), the environment, the computer. `reason` "" = a bug capture, else a crash /
    // freeze bundle's reason.
    std::string problemState(const std::string &reason);
    // Any thread. The control commands (ps2control::runCommand) whose answers the game wants in state.txt; none: {}.
    std::vector<std::string> problemCommands();
    // Writer thread. The middle of state.txt from the answers (command, answer) in the order problemCommands gave them; "" when none.
    std::string problemAnswers(const std::vector<std::pair<std::string, std::string>> &answers);
    // Writer thread. The end of state.txt: the log's last lines with their heading.
    std::string problemLog();
    // Main thread, when the frames are read back. What the game copies at that moment for problemFiles (San Andreas: the jitter ring);
    // null when it has none.
    std::shared_ptr<const void> problemSnapshot();
    // Writer thread. The game writes its own files into `dir` from the snapshot (`pressNs`: the press on the steady clock) and
    // returns text to put after the log in state.txt ("" for none).
    std::string problemFiles(const std::shared_ptr<const void> &snapshot, const std::string &dir, long long pressNs);
    // Main thread, as the folder is made, before the frames: the game may add a file now (Bully: screen.png).
    void problemFolderMade(const std::string &dir);
    // Main thread. A bug capture (not a bundle) is written: the toast that says where.
    void problemSaved(const std::string &dir);
    // Any thread. Game frames so far: the capture keeps one picture per game frame, not one per host frame.
    unsigned long long gameFrameCount();

    // ---- upscaling (core/display/upscale_settings.h)
    // Main thread. A short notice that follows the game's own notice setting (San Andreas: the trainer's toast; Bully: a toast).
    void sayNotice(const std::string &text);
    // Main thread. With the temporal upscaler `kind` the renderer jitters the picture (the sub-pixel shake it accumulates). San Andreas:
    // always. Bully: not at the window's own size without DLSS (an upscaler that does not run would show the shake).
    bool upscaleJitters(rhi::UpscalerKind kind);
    // Main thread. `upscale pct N` and the like: the picture is drawn at N % of the window's size. San Andreas: the renderer's
    // percent; Bully: also leaves a multiple of the PS2's size (an N of 0 or less is ignored).
    void setRenderPercent(int percent);
    // Main thread. A verb of the game's own in the `upscale` command (San Andreas: fg, fgshot, framegen): true when it was one and is done.
    bool upscaleVerb(const std::string &verb, const std::string &rest);
    // Main thread. The game's own words at the end of the `upscale` reply, each with a space before it; "" for none.
    std::string upscaleReport();
    // Main thread. What follows "error " when the command is not understood: the verbs of the game.
    std::string upscaleUsage();
}
