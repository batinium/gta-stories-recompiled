// Problem capture (F9, docs/CONTROLS.md "Bug capture"; shared by both games, docs/SHARED_CODE.md): one key press saves the
// frames around the moment and the game's state, for a bug report.
//
// <captures folder>/<YYYYmmdd-HHMMSS>/ gets
//   frame_NNN.png   the frames shown just before the press (a ring kept on the GPU) and the ones after it, one per game
//                   frame, as on screen (HUD, menus and overlays included), at most bugshot.width wide; a frame
//                   identical to the one before it gets no file
//   frames.txt      which frame is which (before / after the press, ms from the press, size, repeats)
//   device.json     the computer (debug/device_info.h)
//   state.txt       what the game says (core::host::problemState, problemAnswers, problemLog, problemFiles), in that order
//   + whatever the game adds (core::host::problemFolderMade, problemFiles): San Andreas jitter_history.csv, Bully screen.png
// The PNGs and state.txt are written on a thread of their own; a press while one is being written is ignored. A toast
// says where it went.
//
// What it asks of the game is in core/host.h (problem*, capturesRoot, gameFrames). Its settings (Expert > Bug capture,
// bugshot.*) are registered here; a game registers the key's row itself (controls.bugshot_key, core::toolkeys::Tool::BugCapture).
#pragma once

#include <functional>
#include <string>

namespace core::capture
{
    // Any thread. For the crash / freeze bundles (San Andreas, sa_diag.h): the next host frame saves the frames the ring
    // holds (none after the request) and state.txt into `dir` (made beforehand), headed by `reason`; `done` gets
    // "ok <dir> ..." when written, or "error ..." at once when a capture is being written. Nothing happens while the
    // main thread does not draw (the caller waits with a timeout and falls back to its own state text).
    void captureInto(const std::string &dir, const std::string &reason, std::function<void(const std::string &)> done);
    // The captures folder (SA_BUGSHOT_DIR, else core::host::capturesRoot()). Any thread.
    std::string capturesFolder();
    // Host frames that showed a new game frame so far (any thread; the freeze watchdog).
    unsigned long long presentedFrames();

    // Main thread, before the control channel starts: the frame hook and the `bugshot` control command.
    void installProblem();
    // F2: Expert > Bug capture (bugshot.*). The key's row is the game's.
    void registerProblemSettings();
    // Main thread, each host frame inside the UI frame: the key (core::toolkeys), the "saved" toast.
    void problemFrame();
    // Main thread: the folder of the last capture this run (the key, the Debug button, Capture now) and how long ago, "" before one.
    std::string lastCapture(double &ageSeconds);
    // A press as the key does it, answered when the folder is written. Main thread. `done` gets the folder
    // ("<captures>/<stamp>") on success, "" with `error` set when a capture is already being written or the folder can't be made;
    // it runs on the writer's thread, or at once. Returns false when `done` was called at once.
    bool captureNow(std::function<void(const std::string &folder, const std::string &error)> done);

    // Any thread: the settings that differ from their default (registry), for the games' state text. Two lines of header and one
    // per setting, with the environment variable that forces it.
    std::string changedSettingsText();
}
