// See stories_capture.h.
#include "game/stories_capture.h"

#include "game/game_addrs.h"
#include "game/player_control.h"
#include "game/rig.h"
#include "game/stories_menus.h"
#include "game/trainer_select.h"
#include "game/vcs_input.h"

#include "core/capture/problem_capture.h"
#include "core/capture/record.h"
#include "core/host.h"
#include "core/input/tool_keys.h"
#include "debug/device_info.h"
#include "debug/report_parts.h"
#include "platform/platform.h"
#include "runtime/ps2_control.h"
#include "settings/settings.h"
#include "util/clock.h"
#include "util/file_io.h"
#include "util/settings_rows.h"
#include "util/strfmt.h"
#include "util/u8path.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    using core::toolkeys::Tool;
    using sa_str::fmt;
    using sa_util::u8;

    constexpr size_t kLogLines = 200;
    fs::path g_folder;
    const uint8_t *g_memory = nullptr;

    // what is on screen now, menus included, at the window's size: screenshots/<city>_<date>_<time>.png (VCS_SCREENSHOT_DIR: another folder)
    void takePicture()
    {
        const char *env = std::getenv("VCS_SCREENSHOT_DIR");
        const fs::path dir = env && *env ? sa_util::pathOf(env) : g_folder / "screenshots";
        std::error_code failed;
        fs::create_directories(dir, failed);
        const std::string name = core::host::game().filePrefix + sa_clock::localStamp("%Y-%m-%d_%H-%M-%S");
        fs::path path = dir / (name + ".png");
        for (int n = 2; fs::exists(path, failed); ++n) // several in one second
            path = dir / (name + "_" + std::to_string(n) + ".png");
        ps2control::requestScreenshot(u8(path), [path](const std::string &size) {
            const bool good = !size.empty();
            std::fprintf(stderr, "[screenshot] %s%s (%s)\n", good ? "" : "could not write ", u8(path).c_str(), size.c_str());
            vcs::trainer::notifyScreenshot(good ? "Screenshot saved: " + u8(path.filename()) : "Screenshot failed: cannot write " + u8(path.parent_path()));
        });
    }

    std::string gameText()
    {
        if (!g_memory || !player::exists(g_memory))
            return "no game is running\n";
        const char *doing = "";
        switch (vcs::input::situation())
        {
        case vcs::input::Situation::Menu: doing = "in the pause menu"; break;
        case vcs::input::Situation::OnFoot: doing = "on foot"; break;
        case vcs::input::Situation::Vehicle: doing = "in a vehicle"; break;
        }
        return fmt("player: %s, %s\nclock: %02d:xx\nmission running: %s\n", doing, player::hasControl(g_memory) ? "has control" : "a scene has the controls",
                   game::trainer::clockHour(), game::trainer::missionRunning() ? "yes" : "no");
    }
}

// What the shared problem capture asks (src/core/host.h)
namespace core::host
{
    std::string capturesRoot() { return u8(g_folder / "captures"); }
    std::string problemState(const std::string &reason)
    {
        int width = 0, height = 0;
        platform::windowSize(width, height);
        return std::string(game().displayName) + " (PS2) recompilation, " + (reason.empty() ? std::string("problem capture") : reason) + "\ntime: " +
               sa_clock::localStamp("%Y-%m-%d %H:%M:%S") + "\nbuilt: " __DATE__ " " __TIME__ "\n" +
               fmt("window: %dx%d\ngame frames since the start: %llu\nvideo: ", width, height, gameFrameCount()) + core::record::statusText() +
               "\n\n-- game --\n" + gameText() + "\n-- settings --\n" + core::capture::changedSettingsText() + "\n-- environment --\n" +
               sa_debug::report::environmentText({"VCS_", "LCS_", "STORIES_", "PS2X_", "SDL_"}) + "\n-- computer --\n" + sa_debug::device::text();
    }
    // the rig's and the trainer's own answers: where the player is, the switches that are on
    std::vector<std::string> problemCommands() { return {"player", "trainer state", "padstate"}; }
    std::string problemAnswers(const std::vector<std::pair<std::string, std::string>> &answers)
    {
        std::string text = "\n-- answers --\n";
        for (const auto &[command, answer] : answers)
            text += command + ": " + answer + "\n";
        return text;
    }
    std::string problemLog()
    {
        std::string text = "\n-- log: " + sa_debug::report::logSource() + " --\n";
        for (const std::string &line : sa_debug::report::logTail(kLogLines))
            text += line + "\n";
        return text;
    }
    std::shared_ptr<const void> problemSnapshot() { return {}; }
    std::string problemFiles(const std::shared_ptr<const void> &, const std::string &, long long) { return {}; }
    void problemFolderMade(const std::string &) {}
    void problemSaved(const std::string &dir) { core::record::showMessage("Problem capture saved: " + dir, 5.0); }
    unsigned long long gameFrameCount() { return vcs::rig::gameFrames(); }
}

namespace stories::capture
{
    void registerSettings()
    {
        const settings::Rows keys{"Keyboard & mouse", "Menus"};
        const auto row = [&keys](Tool tool, const char *help, int standard) {
            const core::toolkeys::ToolInfo &t = core::toolkeys::toolInfo(tool);
            keys.menuKey(t.setting, t.label, help, standard);
        };
        row(Tool::Screenshot, "Saves what is on screen, menus included, as a picture in the screenshots folder next to the game.",
            core::toolkeys::toolInfo(Tool::Screenshot).defaultKey);
        row(Tool::BugCapture, "Saves what a problem report needs: the last pictures, where you are, your settings and the log. In Liberty City Stories F9 is the quick save.",
            liberty() ? 0 : core::toolkeys::toolInfo(Tool::BugCapture).defaultKey);
        core::capture::registerProblemSettings();
        core::record::registerSettings(); // its key too
        for (const Tool tool : {Tool::BugCapture, Tool::Record}) // new keys: a player who has given F9 or F12 to something keeps it
            settings::changeSpec(core::toolkeys::toolInfo(tool).setting, [](settings::Spec &s) { s.yieldsDefault = true; });
    }

    void install(const fs::path &folder, const fs::path &data)
    {
        g_folder = folder;
        core::record::install(data, core::host::game().filePrefix);
        core::capture::installProblem();
    }

    void setMemory(const uint8_t *rdram) { g_memory = rdram; }

    void frame()
    {
        if (core::toolkeys::pressed(Tool::Screenshot))
            takePicture();
    }

    void lateFrame()
    {
        core::capture::problemFrame();
        core::record::frame();
    }

    void shutdown() { core::record::shutdown(); }
}
