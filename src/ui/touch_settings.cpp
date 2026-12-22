// See touch_settings.h.
#include "ui/touch_settings.h"

#include "platform/platform.h"
#include "platform/touch/touch.h"
#include "platform/touch/touch_icon_pack.h"
#include "ui/menu_host.h"
#include "ui/overlay_exit.h"
#include "ui/settings_menu.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace ui::touchsettings
{
    namespace
    {
        // The page's rows mirror the controls' own settings (the player's touch_controls.json, shared with the layout
        // editor and Android's launcher): applyAll's start-up call is not theirs to take, only the menu's changes.
        bool g_live = false;

        void change(void (*edit)(touch::Settings &, int), int v)
        {
            if (!g_live)
                return;
            touch::Settings s = touch::settings();
            edit(s, v);
            touch::setSettings(s);
        }

        // a row that shows and edits one field of the controls' settings: `read` gives the field, `edit` sets it (change())
        void addBound(settings::Spec s, std::function<int()> read, void (*edit)(touch::Settings &, int))
        {
            s.read = std::move(read);
            s.onChange = [edit](int v) { change(edit, v); };
            settings::add(std::move(s));
        }

        // ---- [sa] TOUCHICONS: icon packs ----
        std::vector<settings::Choice> iconChoices()
        {
            std::vector<settings::Choice> out = {{"Built-in", 0}, {"PS2 buttons", 1}};
            const std::vector<std::string> packs = touch::iconPacks();
            for (size_t i = 0; i < packs.size(); ++i)
                out.push_back({packs[i], static_cast<int>(i) + 2});
            return out;
        }

        int iconChoice()
        {
            const touch::Settings t = touch::settings();
            if (t.icons == 1)
                return 1;
            const std::vector<std::string> packs = touch::iconPacks();
            const auto it = std::find(packs.begin(), packs.end(), t.iconPack);
            return it == packs.end() ? 0 : static_cast<int>(it - packs.begin()) + 2;
        }

        std::mutex g_pickMutex;
        std::string g_picked; // the chooser answers from any thread, the frame imports

        void pickedPack(const std::string &path)
        {
            const std::lock_guard<std::mutex> lock(g_pickMutex);
            g_picked = path;
        }

        void importPicked()
        {
            std::string path;
            {
                const std::lock_guard<std::mutex> lock(g_pickMutex);
                path.swap(g_picked);
            }
            if (path.empty())
                return;
            std::string name;
            std::string bytes;
            if (!platform::readPicked(path, bytes))
                bytes.clear();
            const std::string why = touch::icons::importPack(
                bytes, touch::iconPacksDir(),
                [](const uint8_t *p, size_t n, size_t limit, std::vector<uint8_t> &out) { return platform::inflate(p, n, true, limit, out); }, name);
            if (!why.empty())
                return host::say(why);
            touch::Settings t = touch::settings();
            t.icons = 0;
            t.iconPack = name;
            touch::setSettings(t);
            touch::iconPacksChanged();
            settings::setChoices("touch.icons", iconChoices());
            settings::refresh();
            host::say("Icon pack in use: " + name);
        }
    }

    void registerSettings(void (*gameCamera)(const settings::Rows &))
    {
        const std::string page = "Touch controls";
        const settings::Rows controls{page, "On-screen controls"}, cameraDrag{page, "Camera drag"}, menus{page, "Menus"},
            layout{page, "Layout"};
        settings::Spec s = controls.spec("touch.mode", "On-screen controls",
                                         "On-screen controls. Auto shows them on phones and touch screens.",
                                         settings::Type::Choice);
        s.choices = {{"Auto", 0}, {"Always on", 1}, {"Off", 2}};
        addBound(s, [] { return static_cast<int>(touch::settings().mode); },
                 [](touch::Settings &t, int x) { t.mode = static_cast<touch::Mode>(x); });

        s = controls.spec("touch.hand", "Layout",
                          "Right-handed: the stick on the left, the buttons on the right. Left-handed: mirrored.",
                          settings::Type::Choice);
        s.choices = {{"Right-handed", 0}, {"Left-handed", 1}};
        addBound(s, [] { return touch::settings().leftHanded ? 1 : 0; },
                 [](touch::Settings &t, int x) { t.leftHanded = x != 0; });

        s = controls.spec("touch.scale", "Size",
                          "The buttons' size (100 % is the same size under the thumb on every screen).",
                          settings::Type::Integer, 100);
        s.min = 70;
        s.max = 140;
        s.format = "%d %%";
        addBound(s, [] { return touch::settings().scale; }, [](touch::Settings &t, int x) { t.scale = x; });

        s = controls.spec("touch.opacity", "Opacity", "How solid the buttons are drawn.", settings::Type::Integer, 65);
        s.min = 30;
        s.max = 100;
        s.format = "%d %%";
        addBound(s, [] { return touch::settings().opacity; }, [](touch::Settings &t, int x) { t.opacity = x; });

        s = controls.spec("touch.top_scale", "Top buttons: size",
                          "The size of the small buttons at the top (hide, pause, camera, settings, trainer, edit).",
                          settings::Type::Integer, 100);
        s.min = 60;
        s.max = 140;
        s.format = "%d %%";
        addBound(s, [] { return touch::settings().topScale; }, [](touch::Settings &t, int x) { t.topScale = x; });

        s = controls.spec("touch.top_opacity", "Top buttons: opacity", "How solid the small buttons at the top are drawn.",
                          settings::Type::Integer, 100);
        s.min = 20;
        s.max = 100;
        s.format = "%d %%";
        addBound(s, [] { return touch::settings().topOpacity; }, [](touch::Settings &t, int x) { t.topOpacity = x; });

        s = controls.spec("touch.haptics", "Vibrate on press",
                          "A short vibration when a button is pressed (phones and tablets that can).",
                          settings::Type::Toggle, 1);
        addBound(s, [] { return touch::settings().haptics ? 1 : 0; },
                 [](touch::Settings &t, int x) { t.haptics = x != 0; });

        s = controls.spec("touch.look", "Drag to look around",
                          "Drag an empty part of the screen to turn the camera.",
                          settings::Type::Toggle, 1);
        addBound(s, [] { return touch::settings().look ? 1 : 0; }, [](touch::Settings &t, int x) { t.look = x != 0; });

        s = cameraDrag.spec("touch.look_sens", "Camera sensitivity",
                            "How far the camera turns when you drag.",
                            settings::Type::Integer, 8);
        s.min = 1;
        s.max = 20;
        s.format = "%d";
        addBound(s, [] { return touch::settings().lookSens; }, [](touch::Settings &t, int x) { t.lookSens = x; });

        s = cameraDrag.spec("touch.look_smooth", "Camera smoothing",
                            "Smooths camera drags. Off follows your finger at once.",
                            settings::Type::Integer, 0);
        s.min = 0;
        s.max = 10;
        s.format = "%d";
        addBound(s, [] { return touch::settings().lookSmooth; }, [](touch::Settings &t, int x) { t.lookSmooth = x; });

        s = cameraDrag.spec("touch.look_invert", "Invert up / down", "On: a drag up looks down.",
                            settings::Type::Toggle, 0);
        addBound(s, [] { return touch::settings().lookInvert ? 1 : 0; },
                 [](touch::Settings &t, int x) { t.lookInvert = x != 0; });

        s = cameraDrag.spec("touch.look_fling", "Fling",
                            "On: a quick flick keeps the camera turning for a moment after the finger lifts (a touch "
                            "stops it).",
                            settings::Type::Toggle, 0);
        addBound(s, [] { return touch::settings().lookFling ? 1 : 0; },
                 [](touch::Settings &t, int x) { t.lookFling = x != 0; });

        s = controls.spec("touch.stick_float", "Floating stick",
                          "The stick moves to where your thumb lands.",
                          settings::Type::Toggle, 0);
        addBound(s, [] { return touch::settings().stickFloat ? 1 : 0; },
                 [](touch::Settings &t, int x) { t.stickFloat = x != 0; });

        if (gameCamera)
            gameCamera(cameraDrag);

        s = controls.spec("touch.style", "Style",
                          "The look of the touch buttons.",
                          settings::Type::Choice, 0);
        s.choices = {{"Neon", 0}, {"Minimal", 1}, {"Outline", 2}}; // [sa] TOUCHNEON: 0 was "Classic"
        addBound(s, [] { return touch::settings().style; }, [](touch::Settings &t, int x) { t.style = x; });

        // [sa] TOUCHICONS: 0 built-in pictures, 1 the PS2 buttons, 2.. the player's packs
        s = controls.spec("touch.icons", "Button icons",
                          "What the touch buttons show: built-in pictures, your icon pack, or the PS2 buttons.",
                          settings::Type::Choice, 0);
        s.choices = iconChoices();
        addBound(s, &iconChoice, [](touch::Settings &t, int x) {
            const std::vector<std::string> packs = touch::iconPacks();
            t.icons = x == 1 ? 1 : 0;
            t.iconPack = x >= 2 && x - 2 < static_cast<int>(packs.size()) ? packs[static_cast<size_t>(x - 2)] : std::string();
        });

        s = controls.spec("touch.icons_import", "Import icon pack",
                          "A zip of .svg pictures named after what the buttons do (docs: Icon packs).",
                          settings::Type::Action);
        s.button = "Choose file";
        s.onChange = [](int) {
            if (!platform::pickFile("Choose an icon pack (zip)", nullptr, &pickedPack))
                host::say("No file chooser here: put the pack's folder in icon_packs.");
        };
        settings::add(s);

        menus.choice("touch.menus", "Touch-friendly menus",
                     "Bigger rows and buttons in menus. Auto turns it on for touch screens.",
                     {{"Auto", 0}, {"Always", 1}, {"Off", 2}}, 0);

        s = layout.spec("touch.edit", "Edit layout",
                        "Move, resize and hide the touch buttons. Changes are saved at once.",
                        settings::Type::Action);
        s.button = "Edit";
        s.onChange = [](int) {
            closeSettingsMenu();
            touch::setEditing(true);
        };
        settings::add(s);

        s = layout.spec("touch.reset", "Reset layout",
                        "Every button back to its place and size on this screen shape, size and opacity to their "
                        "defaults.",
                        settings::Type::Action);
        s.button = "Reset";
        s.confirm = true;
        s.onChange = [](int) { touch::resetLayout(); };
        settings::add(s);

        s = layout.spec("touch.layout", "Load layout",
                        "Pick a ready layout or one you saved.",
                        settings::Type::Choice);
        for (int i = 0; i < touch::layoutCount(); ++i)
            s.choices.push_back({touch::layoutName(i), i});
        s.defaultValue = 0;
        s.read = [] { return std::max(0, touch::currentLayout()); };
        s.onChange = [](int v) {
            if (g_live && v != touch::currentLayout())
                touch::loadLayout(v);
        };
        settings::add(s);
    }

    // dup-ok: starts this module's own job (recording, profile page, touch editor); each is a different state machine
    void start(const std::filesystem::path &dataDir, bool keep)
    {
        const std::u8string u = dataDir.u8string(); // UTF-8 on every platform
        touch::setDataDir(std::string(u.begin(), u.end()));
        if (keep)
            touch::keepFile();
        if (const std::string err = touch::layoutError(); !err.empty())
            std::fprintf(stderr, "[touch] %s\n", err.c_str());
    }

    void install()
    {
        overlay::declare({"touch_editor", [] { return touch::editing(); }, [] { touch::setEditing(true); }, [] { touch::setEditing(false); }, nullptr});
    }

    void frame()
    {
        if (!g_live)
        {
            g_live = true;      // applyAll is behind us: the menu's changes are the player's
            settings::refresh(); // the page shows the controls' own values
        }
        // [exit] the layout editor leaves with Escape, B / Circle or Start as well as its Done button (no function keys on a tablet)
        if (touch::editing() && overlay::keys().any())
        {
            touch::setEditing(false);
            overlay::closed();
        }
        importPicked(); // [sa] TOUCHICONS
        static bool s_packsListed = false; // the data folder is known only after registration
        if (!s_packsListed)
        {
            s_packsListed = true;
            settings::setChoices("touch.icons", iconChoices());
            settings::refresh();
        }
    }
}
