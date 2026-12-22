// See stories_menus.h.
#include "game/stories_menus.h"

#include "game/stories_capture.h"
#include "game/stories_trainer.h"
#include "game/trainer_select.h"
#include "game/vcs_input.h"

#include "core/display/aspect.h"
#include "core/host.h"
#include "core/input/pad_choice.h"
#include "core/input/prompt_device.h"
#include "core/session/play_time.h"
#include "core/settings/env_page.h"
#include "core/settings/profiles_page.h"
#include "platform/input_router.h"
#include "platform/platform.h"
#include "platform/touch/touch.h"
#include "platform/touch/weapon_icon.h"
#include "render/presenter.h"
#include "runtime/gs/gs_hw.h"
#include "runtime/ps2_control.h"
#include "settings/profiles.h"
#include "settings/settings.h"
#include "settings/settings_layout.h"
#include "ui/gametext.h"
#include "ui/menu_fit.h"
#include "ui/menu_host.h"
#include "ui/menu_settings.h"
#include "ui/overlay_exit.h"
#include "ui/pad_nav.h"
#include "ui/settings_menu.h"
#include "ui/tab_menu.h"
#include "ui/toast.h"
#include "ui/touch_settings.h"
#include "util/u8path.h"
#if defined(__ANDROID__)
#include "android/touch_controls.h" // noteGameState
#include "game/lcs_aim.h"
#include "game/lcs_driveby.h"
#include "game/vcs_aim.h"
#endif

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    // 47716 / 47717: their own control ports (San Andreas' and Bully's differ), so all can run at once
    constexpr core::GameInfo kViceCity = {"vcs", "GTA: Vice City Stories", "GTAStoriesRecomp", "VCS", "VCS_DATA_DIR", "vcs_", "vcs.ini", 47716};
    constexpr core::GameInfo kLiberty = {"lcs", "GTA: Liberty City Stories", "GTAStoriesRecomp", "LCS", "VCS_DATA_DIR", "lcs_", "vcs.ini", 47717};
    bool g_liberty = false;

    bool wentDown(int key) { return key > 0 && (ps2control::keyPressed(key) || platform::keyPressed(key)); }

    // Gamepad > Shortcuts: Back held and the second button pressed; once, until one is let go
    struct BackAnd
    {
        vcs::input::Shortcut shortcut;
        bool before = false;
        bool pressed(const ui::padnav::Raw &pad)
        {
            const int second = vcs::input::shortcutButton(shortcut);
            const bool now = second >= 0 && (pad.buttons & ui::padnav::pbit(platform::GAMEPAD_BACK)) &&
                             (pad.buttons & ui::padnav::pbit(static_cast<platform::GamepadButton>(second)));
            const bool edge = now && !before;
            before = now;
            return edge;
        }
    } g_settingsButtons{vcs::input::Shortcut::Menu}, g_trainerButtons{vcs::input::Shortcut::Trainer}, g_cameraButtons{vcs::input::Shortcut::FreeCamera},
        g_touchButtons{vcs::input::Shortcut::TouchControls}, g_fastButtons{vcs::input::Shortcut::FastForward};
    bool g_trainerAsked = false; // by the pad or a finger

    // The on-screen buttons are PS2 buttons; the platform hands them over as a gamepad, which the player's own bindings (the
    // pad.<id> choices: a GamepadButton, 20 LT, 21 RT, -1 none) then change once more. So each goes in as the button bound to it.
    // Not while one of our menus reads the pad.
    void bindTouchButtons(bool menuOpen)
    {
        const auto bit = [](int source) { return source >= 0 && source < platform::GAMEPAD_BUTTON_COUNT ? source : source == 20 ? 14 : source == 21 ? 15 : -1; };
        uint32_t map[16];
        for (int i = 0; i < 16; ++i)
            map[i] = 1u << i;
        bool seen[16] = {};
        for (const settings::Spec &s : settings::all())
        {
            if (menuOpen)
                break;
            if (s.type != settings::Type::Choice || s.key.rfind("pad.", 0) != 0 || s.choices.empty() || s.choices.back().value != -1)
                continue; // the binding choices end with None
            const int from = bit(s.defaultValue), to = bit(settings::value(s.key));
            if (from < 0)
                continue;
            if (!seen[from])
                map[from] = 0;
            seen[from] = true;
            if (to >= 0)
                map[from] |= 1u << to;
        }
        input::setVirtualPadBindings(map);
    }

    // Where F2 lists Stories' own rows: by the page and heading they are registered under. The rows of "Advanced" are in the shared table.
    struct Place
    {
        const char *page, *section, *category, *sub;
    };
    constexpr Place kPlaces[] = {
        {"Display", "Presets", "Display", "Presets"},
        {"Display", "Screen", "Display", "Window"},
        {"Display", "Frame rate", "Display", "Frame rate"},
        {"Graphics", "Image quality", "Graphics", "Quality"},
        {"Graphics", "Renderer", "Graphics", "Hardware"},
        {"Audio", "Volume", "Audio", "Volume"},
        {"Audio", "Output", "Audio", "Output"},
        {"Audio", "User tracks", "Audio", "User tracks"},
        {"Keyboard", "Movement", "Controls", "Movement keys"},
        {"Keyboard", "Camera", "Controls", "Camera keys"},
        {"Keyboard", "Mouse", "Controls", "Mouse"},
        {"Keyboard", "Buttons", "Controls", "Action keys"},
        {"Keyboard", "D-pad", "Controls", "D-pad keys"},
        {"Keyboard", "Driving", "Controls", "Vehicle keys"},
        {"Keyboard", "Menus", "Controls", "Menu keys"},
        {"Gamepad", "Shortcuts (hold Back +)", "Controls", "Gamepad shortcuts (hold Back +)"},
        {"Gamepad", "Buttons", "Controls", "Pad buttons"},
        {"Gamepad", "Driving (with Triggers as pedals)", "Controls", "Pad in vehicles (Triggers as pedals)"},
        {"Gamepad", "Sticks and triggers", "Controls", "Sticks and triggers"},
        {"Gamepad", "Vibration", "Controls", "Vibration"},
        {"Enhancements", "Button prompts", "Interface", "Button prompts"},
        {"Enhancements", "World", "Gameplay", "World"},
        {"Enhancements", "Combat", "Gameplay", "Combat"},
        {"Enhancements", "Gameplay", "Gameplay", "Gameplay"},
        {"Enhancements", "Effects", "Graphics", "Effects"},
        {"Game", "Start-up", "System", "Start-up"},
        {"Game", "Window", "Display", "Window"},
        {"Display", "Phone heat", "Display", "Phone heat"},
        {"Phone", "Gyro aiming", "Controls", "Gyro aiming"},
        {"Phone", "Phone vibration", "Controls", "Vibration"},
    };

    // the switches of env.txt that matter to a player and are no setting of the menu already
    std::vector<core::envpage::Row> envRows()
    {
        using core::envpage::Kind;
        return {
            {"VCS_SAVE_SHOTS", "Game", "Pictures of your saves", "Takes a picture for each save, which the launcher's list of saves shows.", Kind::OnOff, {}},
            {"VCS_EVEN_RUN", "Game", "Run as fast diagonally", "On foot you are as fast on the diagonals as straight ahead. Off: slower there, as on the PS2.",
             Kind::OnOff, {}},
        };
    }

    void setOrder()
    {
        std::vector<settings::layout::GameRow> rows;
        for (const settings::Spec &s : settings::all())
            for (const Place &p : kPlaces)
                if (s.page == p.page && s.section == p.section)
                    rows.push_back({s.key, p.category, p.sub});
        for (const core::envpage::Row &r : envRows())
            rows.push_back({std::string("env.") + r.name, "System", "Advanced", "Overrides"}); // where the shared rows of that page are
        settings::layout::setGameRows(rows);
    }

    settings::Spec sessionRow(const char *key, const char *label, const char *help, const char *button, void (*run)())
    {
        settings::Spec s;
        s.key = key, s.label = label, s.help = help, s.button = button;
        s.type = settings::Type::Action;
        s.onChange = [run](int) { run(); };
        return s;
    }

    const char *weaponPicture() // by the games' weapon types (tools/modslots/mod_slots.txt)
    {
        static constexpr touch::WeaponIcon kVcs[] = {
            {1, 1, "fire_knuckles"}, {2, 2, "fire_knife"}, {4, 4, "fire_baton"}, {5, 5, "fire_knife"}, {6, 6, "fire_melee"}, {7, 7, "fire_axe"},
            {8, 8, "fire_hook"}, {9, 9, "fire_machete"}, {10, 10, "fire_katana"}, {11, 11, "fire_chainsaw"}, {3, 3, "fire_melee"},
            {12, 13, "fire_thrown"}, {14, 14, "fire_mine"}, {16, 16, "fire_gas"}, {17, 17, "fire_molotov"}, {19, 20, "fire_gun"},
            {21, 23, "fire_shotgun"}, {24, 27, "fire_smg"}, {28, 29, "fire_rifle"}, {30, 31, "fire_sniper"}, {32, 32, "fire_heavy"},
            {33, 33, "fire_flame"}, {34, 34, "fire_machinegun"}, {35, 35, "fire_minigun"}, {38, 38, "fire_camera"}};
        static constexpr touch::WeaponIcon kLcs[] = {
            {1, 1, "fire_knuckles"}, {2, 2, "fire_screwdriver"}, {4, 4, "fire_baton"}, {5, 5, "fire_knife"}, {6, 6, "fire_melee"}, {7, 7, "fire_hammer"},
            {8, 8, "fire_cleaver"}, {9, 9, "fire_machete"}, {10, 10, "fire_katana"}, {11, 11, "fire_chainsaw"}, {3, 3, "fire_melee"},
            {12, 13, "fire_thrown"}, {14, 14, "fire_gas"}, {15, 15, "fire_molotov"}, {17, 18, "fire_gun"}, {19, 21, "fire_shotgun"},
            {22, 25, "fire_smg"}, {26, 27, "fire_rifle"}, {28, 29, "fire_sniper"}, {30, 30, "fire_heavy"}, {31, 31, "fire_flame"},
            {32, 32, "fire_machinegun"}, {33, 33, "fire_minigun"}, {36, 36, "fire_camera"}};
        const int weapon = game::trainer::weaponInHand();
        return game::isLcs() ? touch::weaponIcon(kLcs, weapon) : touch::weaponIcon(kVcs, weapon);
    }

    touch::GameContext touchContext()
    {
        using Context = touch::GameContext;
        switch (vcs::input::situation())
        {
        case vcs::input::Situation::Menu: return Context::Menu;
        case vcs::input::Situation::Vehicle: return Context::Car;
        case vcs::input::Situation::OnFoot: break;
        }
        return Context::OnFoot;
    }
}

// ---- the menus are in English: no other language is built in ----
namespace ui::gametext
{
    const EmbeddedLang kEmbedded[] = {{""}};
    const int kEmbeddedCount = 0;
}

namespace ui::host
{
    void say(const std::string &text) { toast::show(text); }
    void drawOthers()
    {
        const bool key = wentDown(settings::value("controls.trainer_key")) || wentDown(platform::KEY_INSERT);
        stories::trainer::draw((key || g_trainerAsked) && !settingsMenuWaitingForKey());
        g_trainerAsked = false;
        toast::draw();
    }
    bool othersOpen() { return stories::trainer::isOpen(); }
    bool typing() { return false; }
    bool onSecondScreen() { return false; }
    // Save and load, as the old menu's Save page had them: the trainer's Save tab has the slots
    std::vector<const settings::Spec *> sessionRows()
    {
        static const settings::Spec save = [] {
            settings::Spec s = sessionRow("game.save_here", "Save game here", "Opens the game's own Save menu where you stand.", "Save", [] {
                closeSettingsMenu();
                game::saves::saveHere();
            });
            s.locked = [] { return game::saves::busy() || !game::saves::whyNot().empty(); };
            s.helpExtra = [] {
                const std::string why = game::saves::busy() ? "Busy" : game::saves::whyNot();
                return why.empty() ? std::string() : "Not now: " + why + ".";
            };
            return s;
        }();
        static const settings::Spec load = sessionRow("game.load_page", "Load a save", "Shows your eight save slots. Load any of them from wherever you are.", "Open", [] {
            closeSettingsMenu();
            returnToTab("save");
        });
        return {&save, &load};
    }
    const char *exitHelp(bool launcher)
    {
        return launcher ? "Ends the game and goes back to the launcher. Save your game first." : "Closes the game. Save your game first.";
    }
    void returnToTab(const std::string &tab)
    {
        stories::trainer::prepare();
        tabmenu::nav().openAt(tab);
    }
}

// ---- what the shared code of src/core asks (core/host.h); the capture's questions are in stories_capture.cpp ----
namespace core::host
{
    const core::GameInfo &game() { return g_liberty ? kLiberty : kViceCity; }
    bool keyboardInUse() { return core::prompts::active() == core::prompts::Device::Keyboard; }
    void sayFor(const std::string &text, float seconds) { ui::toast::show(text, seconds); }
    std::string promptKeyName(core::prompts::Button) { return {}; } // the menus show their own key caps
    std::string promptTouchWord(core::prompts::Button b)
    {
        using core::prompts::Button;
        return b == Button::Start ? "Pause" : b == Button::Select ? "Camera" : "";
    }

    // The upscalers (core/display/upscale_settings.h) are not offered here yet: Internal resolution is the renderer's scale.
    void sayNotice(const std::string &text) { ui::toast::show(text); }
    bool upscaleJitters(rhi::UpscalerKind) { return false; }
    void setRenderPercent(int percent)
    {
        if (percent > 0)
            gsHwSetRenderPercent(percent);
    }
    bool upscaleVerb(const std::string &, const std::string &) { return false; }
    std::string upscaleReport() { return {}; }
    std::string upscaleUsage() { return "upscale off | pct 25..100"; }
}

namespace stories
{
    void setLiberty(bool liberty) { g_liberty = liberty; }
    bool liberty() { return g_liberty; }

    void registerSharedSettings(const fs::path &envFile)
    {
        capture::registerSettings();
        setOrder();
        ui::menusettings::registerSize("How big the menus are. Also: the A- and A+ buttons on top of a menu, or L3 / R3 on a pad.");
        ui::menufit::registerSettings(false);
        ui::padnav::registerSettings();
        ui::touchsettings::registerSettings();
        ui::menusettings::registerKeys();
        core::prompts::registerSettings();
        settings::changeSpec("controls.prompts", [](settings::Spec &s) { // the game's own texts have a row of their own (enhance.prompts)
            s.label = "Button names in our menus";
            s.help = "Which button names the settings and the trainer show. Auto follows what you used last.";
        });
        core::padchoice::registerSettings();
        settings::profiles::useMembers({{core::host::game().settingsFile, false, false}, {"touch_controls.json", true, false}});
        core::profiles::registerSettings({[] { settings::reload(); }, "GTA Stories reads its settings file as it is; there is no start-up fill from a default profile."});
        core::envpage::registerSettings(envFile, envRows());
    }

    void prepareSettings(const fs::path &ini, const fs::path &data, bool readOnly)
    {
        core::profiles::start(ini.parent_path(), data, core::host::game().id, readOnly, false);
        if (readOnly)
            return;
        std::error_code failed;
        fs::path kept = ini;
        kept += ".bak";
        if (!fs::exists(ini, failed) || fs::exists(kept, failed))
            return;
        bool old = false; // it holds settings, and no version of the shared registry has written it
        {
            std::ifstream in(ini);
            for (std::string line; std::getline(in, line);)
            {
                if (line.rfind("defaults.version", 0) == 0)
                    return;
                old = old || (line.find('=') != std::string::npos && line.rfind("iso", 0) != 0 && line[0] != '#' && line[0] != ';');
            }
        }
        if (old && fs::copy_file(ini, kept, failed))
            std::fprintf(stderr, "[settings] the settings file of the older version is kept as %s\n", sa_util::u8(kept).c_str());
    }

    void installMenus(const fs::path &data, bool readOnly)
    {
        ui::touchsettings::start(data, readOnly);
        core::playtime::countIn(data, readOnly);
        ui::overlay::install();
        ui::padnav::install();
        ui::touchsettings::install();
        ui::installSettingsMenuCommand();
        core::padchoice::install();
        core::profiles::install();
        trainer::install();
    }

    bool menuOpen() { return ui::settingsMenuOpen() || trainer::isOpen(); }

    void drawMenus()
    {
        core::prompts::frame(); // the device used last: the menus' hints
        core::padchoice::frame();
        core::playtime::frame();
        core::display::aspect::frame(); // the window's shape followed
        const bool wasOpen = ui::settingsMenuOpen();
        ui::drawSettingsMenu();
        ui::touchsettings::frame();

        // What opens a menu besides its key. At the end, so that the menu does not take the same press for one of its own.
        const ui::padnav::Raw pad = ui::padnav::readPlatform();
        const bool free = !ui::settingsMenuBlocksInput(), front = !platform::windowHidden();
        bool settingsAsked = g_settingsButtons.pressed(pad) && free;
#if defined(__ANDROID__) // a controller's Home / Guide button
        static bool guideBefore = false;
        float axes[platform::AXIS_COUNT];
        const bool guide = (sa_android::realPad(axes) & sa_android::kGuideBit) != 0;
        settingsAsked = settingsAsked || (guide && !guideBefore);
        guideBefore = guide;
#endif
        const bool trainerAsked = g_trainerButtons.pressed(pad) && (free || trainer::isOpen());
        g_trainerAsked = trainerAsked || ((front || ps2control::hiddenMode()) && input::takeRequest(input::Request::Trainer));
        const bool cameraAsked = g_cameraButtons.pressed(pad) || wentDown(settings::value("controls.freecam_key"));
        if (cameraAsked && !ui::settingsMenuOpen())
            game::trainer::setToggle(game::trainer::FreeCamera, !game::trainer::toggle(game::trainer::FreeCamera));
        constexpr int kTouchAuto = 0, kTouchOff = 2; // touch.mode (ui/touch_settings.cpp)
        if (g_touchButtons.pressed(pad))
            settings::set("touch.mode", settings::value("touch.mode") == kTouchOff ? kTouchAuto : kTouchOff);
        if (g_fastButtons.pressed(pad) && free)
            trainer::toggleFastForward();
        if (ps2control::hiddenMode()) // there the settings do not look at their own key while they are closed
            settingsAsked = settingsAsked || input::takeRequest(input::Request::SettingsMenu) || (!wasOpen && wentDown(settings::value("controls.menu_key")));
        if (settingsAsked && !ui::settingsMenuWaitingForKey())
            ui::settingsMenuOpen() ? ui::closeSettingsMenu() : ui::openSettingsMenu("");

        const bool blocked = ui::settingsMenuBlocksInput();
        ps2control::setGameInputBlocked(blocked);
        bindTouchButtons(blocked);
        vcs::input::onHostFrame(blocked);

        if (!front && !ps2control::hiddenMode())
            return; // the city behind has no fingers on it
        touch::GameState state;
        state.game = true;
        state.context = touchContext();
        state.weaponIcon = weaponPicture();
        state.vehicleNear = state.context == touch::GameContext::OnFoot && game::trainer::nearVehicle();
        state.settingsMenu = ui::settingsMenuOpen();
        state.trainer = trainer::isOpen();
        state.inputBlocked = blocked;
        state.pictureAspect = present::displayAspect(true);
        state.lookRadPerCount = vcs::input::radiansPerCount();
        touch::setGameState(state);
#if defined(__ANDROID__) // gyro aiming "while aiming" (src/android/feel.h): free aim or R1, and Liberty City's drive-by look
        const bool lcs = game::isLcs();
        const bool aims = (lcs ? lcs::aim::aiming() || lcs::driveby::aiming() : vcs::aim::aiming()) || platform::gamepadButton(platform::GAMEPAD_RIGHT_SHOULDER);
        sa_android::noteGameState(sa_android::STATE_GAME | (aims ? sa_android::STATE_AIMING : 0));
#endif
    }
}
