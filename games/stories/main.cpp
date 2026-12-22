// GTA: Vice City Stories (PS2) native launcher.
//
// Finds the user's disc image, checks it holds the supported executable,
// maps it as cdrom0: and boots the recompiled game.
//
//   vcs.exe [path\to\Grand Theft Auto - Vice City Stories (USA).iso]
//
// Without an argument it uses "iso=" from vcs.ini next to the exe, then the
// first *.iso in the exe's folder or the current folder.
#include "ps2_runtime.h"
#include "runtime/gs/gs_hw.h"
#include "runtime/ps2_disc_image.h"
#include "runtime/ps2_perf.h"

#include "core/boot/start.h" // the start shared by every game: disc image, its executable, the window
#include "debug/crash.h"
#include "debug/crash_folder.h"
#include "game/game_info.h"
#include "debug/profiler.h"
#include "game/rig.h"
#include "game/env_alias.h"    // VCS_ switches under the shared code's names
#include "game/lcs_settings.h" // [lcs] the VCS-only settings greyed out in an LCS run
#include "game/lcs_audio.h"    // [lcs] LCS's music / effects levels both ways
#include "game/lcs_soundmods.h" // [lcs] the user-tracks station setting
#include "game/lcs_trainer.h"  // [lcs] the mission list's names
#include "game/player_control.h" // [lcs] the first-run keys notice waits for the player's control
#include "game/vcs_save_anywhere.h"
#include "game/vcs_trainer.h"
#include "game/selftest.h"
#include "debug/watch.h"
#include "debug/watchdog.h"
#include "debug/report_parts.h"
#include "disc/iso_image.h"
#include "game/vcs_disc_id.h"
#include "game/known_games.h" // [lcs] the game this run is (game() below)
#include "game/stories_capture.h"
#include "game/stories_menus.h"
#include "game/vcs_display.h"
#include "game/vcs_driveby.h"
#include "game/vcs_effects_timing.h"
#include "game/vcs_framerate.h"
#include "game/vcs_movie.h"
#include "game/vcs_hud.h"
#include "game/vcs_input.h"
#include "game/vcs_prompts.h"
#include "game/vcs_volume.h"
#include "game/vcs_world_detail.h"
#include "core/display/aspect.h"
#include "core/display/first_start.h"
#include "core/display/orientation.h"
#include "core/session/play_time.h"
#include "platform/env_file.h"
#include "platform/platform.h"
#include "render/presenter.h"
#include "rhi/rhi.h"
#include "settings/look.h" // setDefaults: the texture filtering San Andreas starts with
#include "settings/settings.h"
#include "ui/theme.h"
#include "runtime/ps2_audio_out.h"
#include "runtime/ps2_control.h"
#include "util/sa_home.h"
#include "util/settings_rows.h"
#include "util/sha1.h"

#include "imgui.h"

#if defined(__ANDROID__)
#include "android/stats.h" // [android] the stats overlay: the game's frame rate (src/android)
#include "android/feel.h"  // [android] gyro aiming and the phone's vibration
#include "android/cooling.h"    // [android] power and heat: Display > Phone heat, the step-down to 30 fps
#endif

#include <algorithm>
#include <cctype> // [lcs] std::toupper (dataDirectory)
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#if defined(PS2X_PGO_GEN)
extern "C" int __llvm_profile_write_file(void); // clang's profile runtime (instrumented build, tools/build.py --opt pgo)
#endif

namespace fs = std::filesystem;

#if defined(PS2X_SPLIT_RUNTIME) && PS2X_SPLIT_RUNTIME
namespace vcs_android
{
    const char *loadedGameId(); // [android] src/android/android_game.cpp: the city this start is ("vcs", "lcs")
}
#endif

namespace
{
    // [lcs] The game this run is (disc/known_games.h). A build of another game (CMake VCS_GAME=lcs: its generated code,
    // docs in internal notes) boots its ELF and none of VCS's game-specific code runs - the runtime's overrides match
    // each game's ELF, and main skips VCS's installs below. [android] The split runtime (the APK) hosts either game:
    // the game library's stamp names its game (game_library.cpp), so the same libmain.so boots VCS or LCS. Asked in
    // main (the library is loaded by then), never at static initialisation.
    const vcs::disc::KnownGame &game()
    {
#if defined(PS2X_SPLIT_RUNTIME) && PS2X_SPLIT_RUNTIME
        static const vcs::disc::KnownGame *const g = [] {
            const vcs::disc::KnownGame *known = vcs::disc::gameById(vcs_android::loadedGameId());
            return known ? known : &vcs::disc::kGameVcs;
        }();
        return *g;
#elif defined(VCS_GAME_LCS)
        return vcs::disc::kGameLcs;
#else
        return vcs::disc::kGameVcs;
#endif
    }

    // [android] /proc/self/exe is the system's app_process: the app's own folder instead (the activity sets it).
    // [ios] the app bundle is read-only: its Documents folder (src/ios/ios_main.mm sets it)
    fs::path exeDirectory() { return core::boot::exeDirectory("VCS_APP_DIR"); }

    fs::path defaultDataDirectory();

    fs::path dataDirectory()
    {
        // VCS_DATA_DIR: another save / cache folder (scripted test runs start from an empty memory card)
        if (const char *dir = std::getenv("VCS_DATA_DIR"); dir && *dir)
            return fs::path(dir);
        // [separate] this app is GTA Stories Recompiled, not upstream's VCS Recomp: its data lives in GTAStoriesRecomp (never
        // VCSRecomp, which upstream's Vice City Stories port uses), one folder per game (its own memory card, ELF cache and
        // card backups): .../GTAStoriesRecomp/VCS and .../GTAStoriesRecomp/LCS. Android gives them files/userdata and
        // files/userdata-lcs.
        const fs::path base = defaultDataDirectory();
        std::string id = game().id;
        for (char &c : id)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (base.filename() == "userdata") // no home folder: next to the executable
            return game().vcs ? base : base.parent_path() / ("userdata-" + std::string(game().id));
        return base / id;
    }

    fs::path defaultDataDirectory()
    {
        // [recomplauncher] RecompLauncher's {data} folder (RECOMPLAUNCHER_DATA, set when it starts the game) holds each
        // game's folder (VCS, LCS), so saves and caches stay inside the install it manages; unset: nothing changes
        if (const char *managed = std::getenv("RECOMPLAUNCHER_DATA"); managed && *managed)
            return fs::path(managed);
        return sa_home::userDataFolder("GTAStoriesRecomp", nullptr, exeDirectory() / "userdata"); // or the folder the player chose
    }

    void setEnv(const char *name, const std::string &value)
    {
        vcs::env_alias::set(name, value.c_str());
    }

    // Internal resolution, MSAA, texture filtering and game timing change while playing (since 2026-11-18: the renderer
    // takes them between two frames, gsHwSetInternalScale ..., vcs::setTiming). The reference switches back to "next
    // start": VCS_LIVE_GRAPHICS=0 for the first three, VCS_LIVE_TIMING=0 for the timing.
    bool envOff(const char *name)
    {
        const char *e = std::getenv(name);
        return e && e[0] == '0';
    }
    bool liveGraphics()
    {
        static const bool on = !envOff("VCS_LIVE_GRAPHICS");
        return on;
    }
    bool liveTiming()
    {
        static const bool on = !envOff("VCS_LIVE_TIMING");
        return on;
    }

    // The picture's shape is the shared one's (core/display/aspect.h): wider than 4:3 is Hor+ (the view widens), narrower is Vert+ (the
    // 4:3 view's width kept, the view grows taller: docs/SETTINGS_MENU_WIDESCREEN.md "Vert+"), between 3:4 and 32:9.

    // Display > Cutscene black bars: always on at 4:3 (the PS2's picture; the menu greys the setting out), the player's
    // choice in widescreen and Vert+. "Match window" with a 4:3 window counts as 4:3.
    bool cutsceneBarsLocked() { return std::fabs(core::display::aspect::inForce() - core::display::aspect::kOriginal) < 0.01f; }
    // The menu's grey. Not without a window (--dump-settings-json): the launcher shows the row for the shape chosen there next.
    bool cutsceneBarsGrey()
    {
        float window = 0.0f;
        return core::display::aspect::windowShape(window) && cutsceneBarsLocked();
    }
    void applyCutsceneBars()
    {
        vcs::setCutsceneBars(cutsceneBarsLocked() || settings::value("display.cutscene_bars") != 0);
    }

    // The game's part of a new shape: its camera's widening (Vert+ below 4:3) and the HUD squeeze (game/vcs_display.h).
    void applyShape(float aspect)
    {
        const float wide = aspect / core::display::aspect::kOriginal;
        vcs::setAspectWidening(wide); // below 1: Vert+
        const int hud = settings::value("display.hud");
        // the HUD keeps its 4:3 shape: squeezed across in widescreen, up and down in Vert+ (1 = not squeezed)
        const float across = hud != 1 ? std::min(1.0f, 1.0f / wide) : 1.0f;
        const float down = hud != 1 ? std::min(1.0f, wide) : 1.0f;
        gsHwSetHudSqueeze(across);
        gsHwSetHudSqueezeVertical(down);
        vcs::setHudSqueeze(across, down); // the scope mask's and cutscene bars (game/vcs_hud.h)
        vcs::setHudAnchoring(hud == 2); // per-element placement (game/vcs_hud.h)
        applyCutsceneBars();
        std::fprintf(stderr, "[settings] display aspect %.3f, HUD %s\n", aspect, hud == 0 ? "4:3" : hud == 2 ? "screen edges" : "stretched");
    }

    // Each host frame: Alt+Enter switches between full screen and the window (the game's pad leaves Enter alone while
    // Alt is held, so it does not also press Start). An environment override (VCS_FULLSCREEN) switches for this run only.
    void altEnter()
    {
        auto down = [](int k) { return platform::keyDown(k) || ps2control::keyDown(k); };
        auto pressed = [](int k) { return platform::keyPressed(k) || ps2control::keyPressed(k); };
        if (!(down(platform::KEY_LEFT_ALT) || down(platform::KEY_RIGHT_ALT)) ||
            !(pressed(platform::KEY_ENTER) || pressed(platform::KEY_KP_ENTER)))
            return;
        const int next = platform::fullscreen() ? 0 : 1;
        if (!settings::set("display.window", next))
            platform::setFullscreen(next != 0);
        std::fprintf(stderr, "[settings] Alt+Enter: %s\n", next ? "full screen" : "windowed");
    }

    // Display / Graphics presets: the settings each one sets (the rest stay as they are).
    bool g_testRun = false; // main(): hidden, or VCS_KEEP_SETTINGS=1: the settings are the test's
    constexpr const char *kFirstPick = "defaults.first_pick"; // vcs.ini: the machine's own picture settings were chosen
    struct Preset
    {
        const char *key;
        int value;
    };
    // The defaults of the picture are San Andreas' since 2026-12-22 (docs/SETTINGS.md): the window's shape, the HUD at its edges, the
    // display's frame rate on a computer, sharper textures (settings/look.cpp's table) and a render scale for the machine
    // (core/display/first_start.h). Until then: 4:3, 1x, 60 fps with even pacing, which halved the rate of fast machines too.
    // Vertical sync's default: On on a computer, Off on Android (its levels turn it on). The presets that set it keep to it.
#if defined(__ANDROID__)
    constexpr int kVsyncDefault = 0;
#else
    constexpr int kVsyncDefault = 1;
#endif
#if defined(__ANDROID__) || defined(SA_IOS)
    constexpr int kFpsDefault = 60, kScaleDefault = 1;
#else
    constexpr int kFpsDefault = vcs::kCapRefresh, kScaleDefault = 2;
#endif
    constexpr int kEvenPaceDefault = 0; // [lcs] Display > Even frame pacing (docs/LCS.md "Smoothness"); on until 2026-12-22

    // What a phone or tablet starts with, by its level (San Andreas' values: game/sa_profile_pick.cpp)
    const std::vector<core::display::firststart::Value> &phoneValues(core::profile::Level level)
    {
        using Values = std::vector<core::display::firststart::Value>;
        static const Values battery = {{"display.fps", 30}, {"display.vsync", 1}, {"display.scale", 1}, {"display.aniso", 0}};
        static const Values balanced = {{"display.fps", 30}, {"display.vsync", 1}, {"display.scale", 2}, {"display.aniso", 2}};
        static const Values high = {{"display.fps", 60}, {"display.vsync", 1}, {"display.scale", 2}, {"display.aniso", 4}};
        return level == core::profile::kBattery ? battery : level == core::profile::kHigh ? high : balanced;
    }

    // Balanced (until 2026-11-14 "Widescreen, light" at 1x; the user asked for the name and 2x).
    const Preset kBalanced[] = {{"display.aspect", 0}, {"display.hud", 2},    {"display.scale", 2},  {"display.msaa", 1},
                                {"display.aniso", 4},  {"display.timing", 1}, {"display.fps", 60}, {"display.vsync", kVsyncDefault}};
    template <size_t N> void applyPreset(const char *name, const Preset (&values)[N])
    {
        for (const Preset &p : values)
            settings::set(p.key, p.value);
        std::fprintf(stderr, "[settings] preset %s\n", name);
    }

    // The PS2's picture and timing
    const Preset kAuthentic[] = {{"display.aspect", core::display::aspect::k4x3}, {"display.hud", 0}, {"display.cutscene_bars", 1},
                                 {"display.scale", 1}, {"display.msaa", 1}, {"display.aniso", 0}, {"display.timing", 0},
                                 {"display.fps", 30}, {"display.vsync", kVsyncDefault}};

    // After settings::load(): a player who applied Authentic before 2026-12-22 has only its timing in the file, the rest were the
    // defaults then. Their picture stays the PS2's.
    void keepAuthentic()
    {
        if (settings::state("display.timing") != "0" || settings::state("display.fps") != "30" ||
            !settings::state(kFirstPick).empty())
            return;
        for (const Preset &p : kAuthentic)
            if (settings::state(p.key).empty())
                settings::set(p.key, p.value);
    }

    // Each host frame: the frame-rate counter (Display > Show frame rate) - game frames per second, measured over half
    // a second, in the corner the setting names.
    void drawFrameRateCounter()
    {
        const int corner = settings::value("display.fps_counter");
        if (corner == 0 || ps2control::hiddenMode())
            return;
        static auto since = std::chrono::steady_clock::now();
        static uint64_t framesThen = vcs::rig::gameFrames();
        static float fps = 0.0f;
        const auto now = std::chrono::steady_clock::now();
        const double seconds = std::chrono::duration<double>(now - since).count();
        if (seconds >= 0.5)
        {
            const uint64_t frames = vcs::rig::gameFrames();
            fps = static_cast<float>((frames - framesThen) / seconds);
            framesThen = frames;
            since = now;
        }
        char text[32];
        std::snprintf(text, sizeof(text), "%.0f fps", fps);
        const ImGuiViewport *vp = ImGui::GetMainViewport();
        const float size = std::max(16.0f, vp->Size.y / 40.0f);
        ImFont *font = ImGui::GetFont();
        const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
        const float margin = size * 0.6f;
        const float x = corner == 1 || corner == 3 ? vp->Pos.x + margin : vp->Pos.x + vp->Size.x - margin - extent.x;
        const float y = corner == 1 || corner == 2 ? vp->Pos.y + margin : vp->Pos.y + vp->Size.y - margin - extent.y;
        ImDrawList *draw = ImGui::GetForegroundDrawList();
        draw->AddText(font, size, ImVec2(x + 1.5f, y + 1.5f), IM_COL32(0, 0, 0, 200), text);
        draw->AddText(font, size, ImVec2(x, y), ui::theme::palette().fps, text); // [lcs] per game
    }

    // The first time the player has control (game/player_control.h: no cutscene or script camera, controls not
    // disabled, the player ped there - held for 2 s, so a cutscene's single frames of follow camera don't count), a
    // notice names the keys of the overlay menus - the settings exist only there on the PC. vcs.ini's hints.keys=1
    // (a state line, settings::setState) remembers it was shown. Never in a hidden run (PS2X_HIDDEN=1: other tests read
    // `trainer notices`) unless VCS_KEYS_HINT=1, which also shows it whatever hints.keys says (tests of the hint);
    // VCS_KEYS_HINT=0 never. The keys are the bound ones (Keyboard & mouse > Menus). Not on Android (no keyboard there).
#if !defined(__ANDROID__)
    void firstRunKeysHint(const uint8_t *rdram)
    {
        static bool done = false;
        static std::chrono::steady_clock::time_point since{};
        if (done)
            return;
        const char *force = std::getenv("VCS_KEYS_HINT");
        const bool forced = force && force[0] == '1';
        if ((force && force[0] == '0') || (!forced && (ps2control::hiddenMode() || settings::state("hints.keys") == "1")))
        {
            done = true;
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (!player::hasControl(rdram))
        {
            since = {};
            return;
        }
        if (since == std::chrono::steady_clock::time_point{})
            since = now;
        if (now - since < std::chrono::seconds(2))
            return;
        done = true;
        auto key = [](const char *setting) {
            const int k = settings::value(setting);
            const char *name = k > 0 ? platform::keyName(k) : nullptr;
            return std::string(name && *name ? name : "");
        };
        std::string text = "Press " + key("controls.menu_key") + " for settings";
        if (const std::string t = key("controls.trainer_key"); !t.empty())
            text += ", " + t + " for the trainer";
        if (const std::string f = key("controls.freecam_key"); !f.empty())
            text += ", " + f + " for the free camera";
        vcs::trainer::notify(text);
        settings::setState({{"hints.keys", "1"}});
    }
#endif

    // The player settings (settings/settings.h). The menu shows pages (tabs) in the order they first appear here, each
    // page's sections likewise, and the rows of a section in this order. vcs.ini next to vcs.exe holds them along
    // with iso=; a setting's vcs.ini key stays the same when it moves to another page.
    void registerSettings()
    {
        using settings::Apply;
        using settings::Type;
        settings::Spec s;

        s = {};
        s.key = "presets.authentic";
        s.page = "Display";
        s.section = "Presets";
        s.label = "Authentic (PS2)";
        s.help = "The PS2's picture and timing: 4:3, original resolution, no anti-aliasing, 30 fps. Sets the Display and "
                 "Graphics pages; controls, sound and the window mode stay as they are.";
        s.type = Type::Action;
        s.button = "Apply";
        s.onChange = [](int) { applyPreset("Authentic", kAuthentic); };
        settings::add(s);

        s = {};
        s.key = "presets.balanced";
        s.page = "Display";
        s.section = "Presets";
        s.label = "Balanced";
        s.help = "Widescreen in the window's shape with the HUD at the screen edges, 60 fps with frame-rate independent "
                 "timing, twice the original resolution, no anti-aliasing, 4x texture filtering. Resolution and timing "
                 "apply after a restart.";
        s.type = Type::Action;
        s.button = "Apply";
        s.onChange = [](int) { applyPreset("Balanced", kBalanced); };
        settings::add(s);

        s = {};
        s.key = "display.window";
        s.page = "Display";
        s.section = "Screen";
        s.label = "Window mode";
        s.help = "Full screen covers the monitor the window is on, at the desktop's resolution (borderless: switching "
                 "and Alt+Tab are instant). Alt+Enter switches too.";
        s.type = Type::Choice;
        s.choices = {{"Windowed", 0}, {"Full screen", 1}};
        s.defaultValue = 1; // full screen since 2026-11-13 (the user's choice); test runs pin VCS_FULLSCREEN=0
        s.env = "VCS_FULLSCREEN";
        s.onChange = [](int v) { platform::setFullscreen(v != 0); };
        s.read = [] { return platform::fullscreen() ? 1 : 0; };
        settings::add(s);

        core::display::aspect::setGame({.applied = &applyShape});
        s = core::display::aspect::settingSpec({"Display", "Screen"});
        s.help = "Widescreen and ultrawide show more to the sides; 4:3 is the original picture; 5:4, 1:1 and 3:4 show more above and below. Match window "
                 "follows the window's shape (between 3:4 and 32:9), for monitors that are not exactly 21:9, tablets and foldables.";
        s.legacyDefault = -1;
        s.env = "VCS_ASPECT";
        settings::add(s);
        core::display::orientation::registerOrientation({"Display", "Screen"}, platform::Orientation::Landscape); // phones and tablets

        s = {};
        s.key = "display.hud";
        s.page = "Display";
        s.section = "Screen";
        s.label = "HUD";
        s.help = "In widescreen (and narrower than 4:3): keep the HUD, text and menus at 4:3 in the middle, move each HUD "
                 "element to the screen edge or corner it is near (keeping its 4:3 shape), or stretch them to the screen.";
        s.type = Type::Choice;
        s.choices = {{"Keep 4:3", 0}, {"Screen edges", 2}, {"Stretch", 1}};
        s.env = "VCS_HUD";
        s.defaultValue = 2;
        s.onChange = [](int) { applyShape(core::display::aspect::inForce()); };
        settings::add(s);

        s = {};
        s.key = "display.cutscene_bars";
        s.page = "Display";
        s.section = "Screen";
        s.label = "Cutscene black bars";
        s.help = "The black bars above and below cutscenes, as on the PS2. Off shows the whole picture in widescreen "
                 "and narrower than 4:3 (the PS2's own widescreen mode had none).";
        s.type = Type::Toggle;
        s.defaultValue = 1;
        s.env = "VCS_CUTSCENE_BARS";
        s.onChange = [](int) { applyCutsceneBars(); };
        s.locked = [] { return cutsceneBarsGrey(); };
        s.lockedValue = 1;
        s.lockedNote = "Always on at 4:3, as on the PS2: choose another aspect ratio to change it.";
        settings::add(s);

        s = {};
        s.key = "display.scale";
        s.alias = "scale";
        s.page = "Graphics";
        s.section = "Image quality";
        s.label = "Internal resolution";
        s.help = "Renders the game at a multiple of 640x448 (in widescreen as many times wider as the view: 1x at 16:9 "
                 "is 853x448), or at the window's own resolution (sharpest; the effects keep the original's look). "
                 "Costs GPU time.";
        s.type = Type::Choice;
        s.choices = {{"1x (original)", 1}, {"2x", 2}, {"3x", 3}, {"4x", 4}, {"6x", 6}, {"8x", 8}, {"Match window", 0}};
        s.defaultValue = kScaleDefault; // the first start picks one for the machine
        s.apply = liveGraphics() ? Apply::Live : Apply::Restart;
        s.env = "PS2X_HW_SCALE";
        s.onChange = [](int v) {
            setEnv("PS2X_HW_SCALE", std::to_string(v)); // read when the renderer starts
            gsHwSetInternalScale(v);                    // while playing: from the next frame
        };
        settings::add(s);

        auto applyVolume = [](int) {
            auto gain = [](int percent) { return (percent / 100.0f) * (percent / 100.0f); }; // even steps to the ear
            ps2AudioSetVolume(gain(settings::value("audio.volume")), gain(settings::value("audio.movie_volume")));
        };
        s = {};
        s.key = "audio.volume";
        s.page = "Audio";
        s.section = "Volume";
        s.label = "Master volume";
        s.help = "Everything the game plays, movies included.";
        s.type = Type::Integer;
        s.min = 0;
        s.max = 100;
        s.format = "%d%%";
        s.defaultValue = 100;
        s.onChange = applyVolume;
        settings::add(s);

        vcs::volume::registerSettings(); // music / sound effects: the game's own levels (game/vcs_volume.h)

        s = {};
        s.key = "audio.movie_volume";
        s.page = "Audio";
        s.section = "Volume";
        s.label = "Movie volume";
        s.help = "The intro movie and the other full-motion videos, relative to the master volume.";
        s.type = Type::Integer;
        s.min = 0;
        s.max = 100;
        s.format = "%d%%";
        s.defaultValue = 100;
        s.onChange = applyVolume;
        settings::add(s);

        s = {};
        s.key = "audio.output";
        s.page = "Audio";
        s.section = "Output";
        s.label = "Speakers";
        s.help = "Mono mixes left and right together (one speaker or ear); Swapped exchanges them (headphones worn the other "
                 "way round).";
        s.type = Type::Choice;
        s.choices = {{"Stereo", 0}, {"Mono", 1}, {"Stereo, swapped", 2}};
        s.defaultValue = 0;
        s.onChange = [](int v) { ps2AudioSetOutputMode(v); };
        settings::add(s);

        s = {};
        s.key = "display.timing";
        s.page = "Display";
        s.section = "Frame rate";
        s.label = "Game timing";
        s.help = "Frame-rate independent (the default): paced by the PC's clock to the frame rate cap, game time follows "
                 "real time. Original: the game paces itself on the PS2's 60 Hz VBlank (30 fps, or 60 with a cap of 60 or "
                 "more) and slows down when the PC can't keep up. Behaviour at high frame rates is still being fixed.";
        s.type = Type::Choice;
        s.choices = {{"Original (PS2)", 0}, {"Frame-rate independent", 1}};
        s.defaultValue = 1;
        s.apply = liveTiming() ? Apply::Live : Apply::Restart; // switched at the game's next timer read (vcs_framerate.cpp)
        s.env = "VCS_TIMING";
        s.onChange = [](int v) { vcs::setTiming(v == 1 ? vcs::Timing::Independent : vcs::Timing::Original); };
        settings::add(s);

        s = {};
        s.key = "display.fps";
        s.page = "Display";
        s.section = "Frame rate";
        s.label = "Frame rate cap";
        s.help = "Display refresh is the default on a computer, 60 on a phone, 30 the original. With original timing anything above 30 runs at 60 (the VBlank "
                 "allows no more); "
                 "with frame-rate independent timing the game runs up to the cap - at most 240 (above that the game's "
                 "shortest time step makes it run slightly fast).";
        s.type = Type::Choice;
        s.choices = {{"30 (original)", 30},
                     {"60", 60},
                     {"100", 100},
                     {"120", 120},
                     {"144", 144},
                     {"165", 165},
                     {"240", 240},
                     {"Display refresh (up to 240)", vcs::kCapRefresh},
                     {"Unlimited (up to 240)", vcs::kCapUnlimited}};
        s.defaultValue = kFpsDefault;
        s.env = "VCS_FPS";
        s.onChange = [](int v) { vcs::setFrameCap(v); };
        settings::add(s);

        s = {};
        s.key = "display.vsync";
        s.page = "Display";
        s.section = "Frame rate";
        s.label = "Vertical sync";
        s.help = "Off: each frame is shown as soon as it is ready, never torn. On: frames wait for the monitor's refresh "
                 "(smoothest with a cap of Display refresh, at a little more input delay). Off, allow tearing: the lowest "
                 "delay, and for G-Sync / FreeSync monitors (with a cap a few fps below the refresh rate).";
        s.type = Type::Choice;
        s.choices = {{"Off", 0}, {"On", 1}, {"Off, allow tearing (VRR)", 2}};
        s.defaultValue = kVsyncDefault;
        s.env = "VCS_VSYNC";
        s.onChange = [](int v) { present::setPresentMode(v); };
        settings::add(s);

        // [lcs] even pacing (vcs_framerate.cpp evenPaceUpdate; docs/LCS.md "Smoothness")
        s = {};
        s.key = "display.even_pace";
        s.page = "Display";
        s.section = "Frame rate";
        s.label = "Even frame pacing";
        s.help = "When the game can't keep up with the frame rate cap, run it at a lower rate it can hold steadily (half "
                 "or a third of your display's refresh) instead of jumping between rates - smoother motion; it goes back "
                 "up when the frames are quick again. Off: as fast as each frame allows. Frame-rate independent timing "
                 "only.";
        s.type = Type::Choice;
        s.choices = {{"Off", 0}, {"On", 1}};
        s.defaultValue = kEvenPaceDefault;
        s.env = "VCS_EVEN_PACE";
        s.onChange = [](int v) { vcs::setEvenPace(v); };
        settings::add(s);

        s = {};
        s.key = "display.fps_counter";
        s.page = "Display";
        s.section = "Frame rate";
        s.label = "Show frame rate";
        s.help = "The game's frames per second in a corner of the screen (F3 shows the full performance overlay).";
        s.type = Type::Choice;
        s.choices = {{"Off", 0}, {"Top left", 1}, {"Top right", 2}, {"Bottom left", 3}, {"Bottom right", 4}};
        s.defaultValue = 0;
        settings::add(s);

        s = {};
        s.key = "display.skip_intro";
        s.page = "Game";
        s.section = "Start-up";
        s.label = "Skip intro movies";
        s.help = "The Rockstar logos and the intro movie at start-up. Off plays them as on the PS2 (Start or Cross skips the "
                 "intro, not the logos); on goes straight to the game.";
        s.type = Type::Toggle;
        s.defaultValue = 0;
        s.env = "VCS_SKIP_MOVIES";
        s.onChange = [](int v) { vcs::setSkipIntroMovies(v != 0); };
        settings::add(s);

        s = {};
        s.key = "game.background";
        s.page = "Game";
        s.section = "Window";
        s.label = "In the background";
        s.help = "When another window is in front (Alt+Tab): the game keeps running and playing sound as on a console, runs "
                 "silently, or pauses until you come back.";
        s.type = Type::Choice;
        s.choices = {{"Keep running", 0}, {"Mute", 1}, {"Pause", 2}};
#if defined(__ANDROID__) || defined(SA_IOS)
        s.defaultValue = 2; // [android] [ios] a phone game stops when it is left (power: nothing runs unseen)
#else
        s.defaultValue = 0;
#endif
        settings::add(s);

        s = {};
        s.key = "display.msaa";
        s.page = "Graphics";
        s.section = "Image quality";
        s.label = "Anti-aliasing (MSAA)";
        s.help = "Smooths the edges of the 3D picture. Off is the original. Costs GPU time.";
        s.type = Type::Choice;
        s.choices = {{"Off (original)", 1}, {"2x", 2}, {"4x", 4}, {"8x", 8}};
        s.defaultValue = 1;
        s.apply = liveGraphics() ? Apply::Live : Apply::Restart;
        s.env = "PS2X_HW_MSAA";
        s.onChange = [](int v) {
            setEnv("PS2X_HW_MSAA", std::to_string(v));
            gsHwSetMsaa(v);
        };
        settings::add(s);

        s = {};
        s.key = "display.aniso";
        s.page = "Graphics";
        s.section = "Image quality";
        s.label = "Texture filtering";
        s.help = "Anisotropic filtering keeps textures sharp at a slant (roads, walls into the distance). Off is the "
                 "original bilinear filtering.";
        s.type = Type::Choice;
        s.choices = {{"Bilinear (original)", 0}, {"Anisotropic 2x", 2}, {"Anisotropic 4x", 4}, {"Anisotropic 8x", 8},
                     {"Anisotropic 16x", 16}};
        settings::look::setDefaults(s); // the value and its variable (PS2X_HW_ANISO), as San Andreas
        s.legacyDefault = -1;
        s.apply = liveGraphics() ? Apply::Live : Apply::Restart;
        s.onChange = [](int v) {
            setEnv("PS2X_HW_ANISO", std::to_string(v));
            gsHwSetAnisotropy(v);
        };
        settings::add(s);

        // The reflection on car paint (docs/game-internals.md 6g): the PS2 samples the frame once per spot, so a panel
        // flickers as the camera moves - the same at every resolution, but plainer to see when the rest of the picture is
        // sharp. Always Auto: the original at 1x, Smooth above it - no setting (the user's choice, DECISIONS.md
        // 2026-11-06). VCS_REFLECTIONS=0|1|2 (Original / Smooth / Auto) picks for one run, for comparisons.
        {
            int mode = 2;
            if (const char *e = std::getenv("VCS_REFLECTIONS"); e && *e >= '0' && *e <= '2' && !e[1])
                mode = *e - '0';
            vcs::setReflectionFilter(mode);
        }

        // The graphics API, when the build has more than one (Windows with VCS_RHI_VULKAN); VCS_RHI=d3d11|vulkan|null
        // chooses for one run (render/presenter.h).
        s = {};
        s.key = "display.renderer";
        s.page = "Graphics";
        s.section = "Renderer";
        s.label = "Graphics API";
        s.help = "The graphics API the game draws with. D3D11 is the reference on Windows; Vulkan is the one on Linux. "
                 "Takes effect at the next start: the window's device and everything made on it (the textures, shaders, "
                 "the picture's targets, this menu) belong to one API.";
        s.type = Type::Choice;
        for (rhi::Backend b : {rhi::Backend::D3D11, rhi::Backend::Vulkan, rhi::Backend::Metal})
            if (rhi::backendBuilt(b))
                s.choices.push_back({rhi::backendName(b), static_cast<int>(b)});
        s.defaultValue = static_cast<int>(rhi::defaultBackend());
        s.apply = Apply::Restart;
        s.onChange = [](int v) { present::setBackend(v); };
        if (s.choices.size() > 1)
            settings::add(s);

        // The graphics card, on a PC with more than one (GitHub issue 112: a laptop started the game on its integrated
        // chip): the cards this PC has, by name, the fastest first and the default. vcs.ini keeps the card's id (rhi::Gpu);
        // a card no longer there falls back to the fastest. The log's "[rhi] graphics cards" line names them with their
        // ids (VCS_GPU=<id> for one run), "[present] ... on ..." the one in use.
        if (const std::vector<rhi::Gpu> gpus = rhi::listGpus(); !gpus.empty())
        {
            s = {};
            s.key = "display.gpu";
            s.page = "Graphics";
            s.section = "Renderer";
            s.label = "Graphics card";
            s.help = "The graphics card the game draws with, on a PC with more than one (most gaming laptops). The first "
                     "is the fastest, and the default. Takes effect at the next start: the window's device and everything "
                     "made on it live on one card.";
            s.type = Type::Choice;
            for (const rhi::Gpu &g : gpus)
                s.choices.push_back({g.name + (g.integrated ? " (integrated)" : ""), g.id});
            s.defaultValue = gpus[0].id;
            s.apply = Apply::Restart;
            s.env = "VCS_GPU";
            s.onChange = [](int v) { present::setGpu(v); };
            settings::add(s);
        }

        vcs::input::registerSettings(); // the Keyboard & mouse and Gamepad pages (game/vcs_input.h)
        vcs::prompts::registerSettings(); // the Enhancements page: button prompts by device (game/vcs_prompts.h)
        vcs::world::registerSettings();   // Enhancements > World: density, draw distance (game/vcs_world_detail.h)
        vcs::driveby::registerSettings(); // Enhancements > Combat: drive-by fire rate (game/vcs_driveby.h)
        vcs::registerEffectsSettings();   // Enhancements > Effects: Reduce Post Processing Effects (game/vcs_effects_timing.h)
#if defined(__ANDROID__)
        vcs_android::registerPowerSettings(); // [android] Display > Phone heat (android/cooling.h)
        sa_android::registerFeelSettings();   // [android] gyro aiming, the phone's vibration (src/android/feel.h)
#endif

        s = {};
        s.key = "graphics.perf_overlay";
        s.page = "Advanced";
        s.section = "Diagnostics";
        s.label = "Performance overlay";
        s.help = "Frame times and counters in the corner (F3 toggles it too; F4 records a CSV).";
        s.type = Type::Toggle;
        s.env = "VCS_PERF_OVERLAY";
        s.onChange = [](int v) { ps2perf::setOverlay(v != 0); };
        s.read = [] { return ps2perf::overlayOn() ? 1 : 0; };
        settings::add(s);

        s = {};
        s.key = "advanced.reset_all";
        s.page = "Advanced";
        s.section = "Reset";
        s.label = "Reset all settings";
        s.help = "Every setting on every page back to its default, the controls too. The disc path and the window's place are kept.";
        s.type = Type::Action;
        s.button = "Reset everything";
        s.confirm = true;
        s.onChange = [](int) {
            for (const settings::Spec &each : settings::all())
                if (each.type != Type::Action && !each.transient && !each.derived)
                    settings::set(each.key, each.defaultValue);
            std::fprintf(stderr, "[settings] all reset to defaults\n");
        };
        settings::add(s);
    }

    // the disc image: the first argument, iso= in vcs.ini next to the program, the first one next to the program or in the current folder
    fs::path locateIso(int argc, char *argv[])
    {
        return core::boot::locateIso(argc, argv, {nullptr, exeDirectory() / "vcs.ini", {exeDirectory(), fs::current_path()}});
    }
}

int main(int argc, char *argv[])
{
    // env.txt next to vcs.ini (docs/ENV_OVERRIDES.md; VCS_ENV_FILE: another file): its lines become environment variables, a real one wins
    platform::allowGamePrefix("VCS_", {"VCS_DATA_DIR", "VCS_ENV_FILE", "VCS_SETTINGS_INI", "VCS_APP_DIR"});
    const char *otherEnv = std::getenv("VCS_ENV_FILE");
    const fs::path envFile = otherEnv && *otherEnv ? fs::u8path(otherEnv) : exeDirectory() / "env.txt";
    for (const std::string &line : platform::applyEnvFile(envFile).logLines(envFile))
        std::cerr << line << std::endl;
    vcs::env_alias::applyAll(); // before anything reads a switch
    gtasa::installCrashHandlers(sa_debug::crashfolder::hooks()); // crashes/crash-<time>/ once keepIn() below ran
    stories::setLiberty(!game().vcs);
    try
    {
        // the hardware (D3D11) renderer unless PS2X_GS says otherwise: the runtime's own default is the software GS
        // (~5 fps), which only tools/run.py and the test tools used to override - vcs.exe started on its own got it
        if (const char *gs = std::getenv("PS2X_GS"); !gs || !*gs)
            setEnv("PS2X_GS", "hw");
        registerSettings();
        if (!game().vcs) // [lcs] (game/lcs_settings.h; LCS's own effects volume default: game/lcs_audio.h)
        {
            lcs::settings_menu::lockVcsOnly();
            lcs::volumeDefaults();
            lcs::usertracks::registerSettings(); // Audio > User tracks (game/lcs_soundmods.h)
        }
        // [parity] VCS_SETTINGS_INI=<file>: the settings from another file than vcs.ini next to the exe (tools/stories.py:
        // the background game of "both cities" takes the front game's settings from a file made for it; iso= is still
        // read from vcs.ini next to the exe)
        const char *settingsIni = std::getenv("VCS_SETTINGS_INI");
        const fs::path iniPath = settingsIni && *settingsIni ? fs::u8path(settingsIni) : exeDirectory() / "vcs.ini";
        const bool dumping = core::boot::isSettingsDump(argc, argv); // --dump-settings-json, below
        // a test run never changes the player's files: hidden, or shown (VCS_KEEP_SETTINGS=1 from toolchain.test_window when
        // VCS_TEST_VISIBLE=1); nor does the city behind, which has the front's settings
        const char *keep = std::getenv("VCS_KEEP_SETTINGS");
        g_testRun = ps2control::hiddenMode() || (keep && keep[0] == '1');
        const bool readOnly = dumping || ps2control::hiddenMode() || (keep && keep[0] == '1') || (settingsIni && *settingsIni);
        stories::registerSharedSettings(envFile);
        stories::prepareSettings(iniPath, dataDirectory(), readOnly);
        settings::load(iniPath);
        if (!dumping)
            keepAuthentic();
        // --dump-settings-json [FILE]: the settings registry (this game's, with this run's locks and ranges) and the
        // values vcs.ini holds, as JSON on stdout or into FILE, then exit - nothing else starts (no window, no disc).
        // The PC launcher's Game settings sheet reads it (launcher/model/game_settings.cpp): one source for keys,
        // labels, help, ranges and choices.
        if (dumping)
        {
            const auto utf8 = [](const fs::path &p) {
                const std::u8string u = p.u8string();
                return std::string(u.begin(), u.end());
            };
            core::boot::dumpSettingsAndExit(argc, argv, {{"game", game().id}, {"title", game().title}, {"ini", utf8(iniPath)},
                                                         {"data", utf8(dataDirectory())}});
        }
        if (ps2control::hiddenMode() || (keep && keep[0] == '1'))
            settings::keepFile();
        sa_debug::report::installLogTail(); // for the problem capture and the crash report
        sa_debug::crashfolder::keepIn(iniPath.parent_path() / "crashes", "game: " + std::string(game().title) + "\nlog: " +
                                                                            sa_debug::report::logSource() + "\n");
        settings::applyAll();
        { // [lcs] the played game above normal priority (docs/LCS.md "Smoothness"); VCS_PRIORITY=0 normal, -1 below.
            // Stories' background city starts below normal (dualworld.cpp moves it with the front / back swap)
            const char *p = std::getenv("VCS_PRIORITY");
            const char *dw = std::getenv("STORIES_DUALWORLD");
            const int level = p && *p ? std::atoi(p) : dw && std::string(dw) == "back" ? -1 : 1;
            platform::setProcessPriority(level < 0 ? -1 : level > 0 ? 1 : 0);
        }
        core::boot::restoreWindowPlacement();
        const fs::path isoPath = locateIso(argc, argv);
        if (isoPath.empty())
        {
            std::cerr << "No disc image found. Pass your Vice City Stories (USA) .iso as the first argument,\n"
                         "put iso=<path> in vcs.ini next to vcs.exe, or place the .iso next to vcs.exe."
                      << std::endl;
            return vcs::disc::kExitNoDisc;
        }

        gtasa::IsoImage iso;
        if (!iso.open(isoPath))
        {
            std::cerr << "Cannot read disc image " << isoPath.string() << ": " << iso.error() << std::endl;
            return vcs::disc::kExitDiscUnreadable;
        }
        // a file still being copied is mapped at the size it has now: the game would run on and fail every read past it
        if (iso.declaredSectors() > iso.totalSectors())
        {
            std::cerr << "Cannot read disc image " << isoPath.string() << ": the image is incomplete (" << iso.totalSectors() << " of " << iso.declaredSectors()
                      << " sectors): is the copy still running?" << std::endl;
            return vcs::disc::kExitDiscUnreadable;
        }

        const fs::path data = dataDirectory();
        if (!game().vcs) // [lcs] its own folder (dataDirectory): say which, VCS's saves are elsewhere
            std::cout << "[" << game().id << "] data folder: " << data.string() << std::endl;
        const fs::path elfPath = data / "cache" / game().elfName;
        std::string error;
        if (const int code = core::boot::stageElf(iso, {game().title, game().elfName, game().elfSha1}, elfPath, error))
        {
            std::cerr << error << std::endl;
            return code;
        }

        core::boot::MappedDisc disc(iso);
        ps2_disc::setImage(&disc);

        // the trainer's mission list names each mission from MAIN.SCM (game/vcs_trainer.h)
        if (gtasa::IsoEntry scm; game().vcs && iso.find("MAIN.SCM", scm) && !scm.isDirectory)
        {
            std::vector<uint8_t> bytes((scm.size + gtasa::IsoImage::kSectorSize - 1) / gtasa::IsoImage::kSectorSize *
                                       gtasa::IsoImage::kSectorSize);
            if (iso.readSectors(scm.lba, static_cast<uint32_t>(bytes.size() / gtasa::IsoImage::kSectorSize), bytes.data()))
            {
                bytes.resize(scm.size);
                vcs::trainer::setMissionScript(bytes);
            }
        }
        // [lcs] LCS's is DATA/MAIN.SCM (game/lcs_trainer.h)
        if (gtasa::IsoEntry scm; !game().vcs && iso.find("DATA/MAIN.SCM", scm) && !scm.isDirectory)
        {
            std::vector<uint8_t> bytes((scm.size + gtasa::IsoImage::kSectorSize - 1) / gtasa::IsoImage::kSectorSize *
                                       gtasa::IsoImage::kSectorSize);
            if (iso.readSectors(scm.lba, static_cast<uint32_t>(bytes.size() / gtasa::IsoImage::kSectorSize), bytes.data()))
            {
                bytes.resize(scm.size);
                lcs::trainer::setMissionScript(bytes);
            }
        }

        // the card in our data folder from the start: the runtime's default (the working directory) left empty mc0 / mc1
        // folders next to vcs.exe, made before loadELF below set the paths
        {
            PS2Runtime::IoPaths early = PS2Runtime::getIoPaths();
            early.mcRoot = data / "mc0";
            PS2Runtime::setIoPaths(early);
        }

        stories::capture::install(iniPath.parent_path(), data);
        stories::installMenus(data, readOnly);

        PS2Runtime runtime;
        // the settings menu draws in the runtime's UI hook (registered before initialize(), which runs the init hook)
        runtime.setDebugUiCallbacks([](PS2Runtime &, void *) {},
                                    [](PS2Runtime &rt, void *) {
                                        altEnter();
                                        stories::capture::frame(); // F8
                                        core::display::firststart::frame(kFirstPick, &phoneValues, true, g_testRun);
                                        vcs::saveanywhere::onHostFrame(); // [android] save pictures
                                        stories::drawMenus(); // F2, F5, the toasts; the bindings follow what is open
                                        if (!game().vcs)
                                        {
                                            lcs::volumeHostFrame(); // [lcs] a pause-menu step into the setting
                                        }
                                        else
                                        {
                                            vcs::volume::onHostFrame();
                                            vcs::prompts::onHostFrame();
                                        }
                                        drawFrameRateCounter();
                                        stories::capture::lateFrame(); // F9, F12
#if !defined(__ANDROID__)
                                        firstRunKeysHint(rt.memory().getRDRAM()); // the PC's settings are in F2 only: say so once
#endif
#if defined(__ANDROID__)
                                        if (!platform::windowHidden())
                                        {
                                        sa_android::noteGameFrames(vcs::rig::gameFrames()); // [android] the stats overlay
                                        vcs_android::coolingHostFrame(); // [android] the step-down to 30 fps when hot
                                        }
#endif
                                    },
                                    nullptr, nullptr);
        if (!runtime.initialize(game().title))
        {
            std::cerr << "Failed to initialize runtime" << std::endl;
            return vcs::disc::kExitInitFailed;
        }
        if (!runtime.loadELF(elfPath.string()))
        {
            std::cerr << "Failed to load " << elfPath.string() << std::endl;
            return 1;
        }

        // loadELF points every root at the cache folder; keep saves in our data folder
        // and route cdrom0: through the mapped disc (cdImage is used by the IOP fallback).
        PS2Runtime::IoPaths paths = PS2Runtime::getIoPaths();
        paths.cdImage = isoPath;
        paths.mcRoot = data / "mc0";
        PS2Runtime::setIoPaths(paths);

        vcs::rig::install(runtime); // control-channel automation commands (debug/rig.h)
        vcs::input::install(runtime); // the player's bindings feed the pad (game/vcs_input.h; [lcs] LCS's side: game/lcs_input.h)
        if (game().vcs) // VCS's addresses: another game gets nothing else
        {
            vcs::trainer::install(runtime); // the trainer's control-channel command (game/vcs_trainer.h)
            vcs::volume::install(runtime);  // the game's music / effects levels follow the settings (game/vcs_volume.h)
            vcs::gameinfo::install(runtime); // the F3 overlay's game-state panel, the `gameinfo` command (debug/game_info.h)
        }
        // setting <key> [value] -> ok <value>: a setting read or changed (a hidden run never writes vcs.ini)
        ps2control::addCommand("setting", [](const std::string &args, ps2control::Reply reply) {
            const size_t space = args.find(' ');
            const std::string key = args.substr(0, space);
            const auto spec = std::find_if(settings::all().begin(), settings::all().end(), [&](const settings::Spec &s) { return s.key == key; });
            if (spec == settings::all().end())
                return reply("error unknown setting " + key);
            if (spec->type == settings::Type::Action) // a button: pressed (presets, reset)
            {
                spec->onChange(0);
                return reply("ok pressed");
            }
            if (space != std::string::npos && !settings::set(key, std::atoi(args.c_str() + space + 1)))
                return reply("error refused");
            reply("ok " + std::to_string(settings::value(key)));
        });
        stories::capture::setMemory(runtime.memory().getRDRAM());
        // VCS_WATCH / VCS_RWATCH, both cities: the range their code lies in (VCS_WATCH_STACK lists the return addresses in it)
        gtasa::configureWatch(runtime.memory().getRDRAM(), 0x00100000u, 0x00480000u);
        if (game().vcs)
            vcs::runSelfTest(runtime);
        gtasa::startWatchdog(runtime);
        sa_debug::crashfolder::watchFreeze(runtime, &vcs::rig::gameFrames,
                                           [] { return vcs::rig::paused() || vcs::input::heldInBackground(); });
        gtasa::startProfiler(runtime);
        runtime.run();
        core::playtime::shutdown();
        stories::capture::shutdown(); // a video in progress is closed properly
#if defined(PS2X_PGO_GEN)
        __llvm_profile_write_file(); // instrumented build: _Exit skips the atexit handler that writes the profile
#endif
        std::cout.flush();
        std::cerr.flush();
        platform::exitNow(0); // [launcherfix] TerminateProcess: no DLL detach (a driver's can hang) - the window is already gone
    }
    catch (const std::exception &e)
    {
        std::cerr << "[main] fatal exception: " << e.what() << std::endl;
    }
    std::cout.flush();
    std::cerr.flush();
    platform::exitNow(1);
}
