// See stories_trainer.h. The rows are the old trainer's (docs/TRAINER.md), in San Andreas' menu: a tab for each of its first pages.
#include "game/stories_trainer.h"

#include "game/stories_menus.h"
#include "game/trainer_select.h"
#include "game/vcs_framerate.h" // fast forward

#include "runtime/ps2_control.h"
#include "ui/overlay_exit.h"
#include "ui/pad_nav.h"
#include "ui/settings_menu.h"
#include "ui/tab_menu.h"
#include "ui/toast.h"
#include "util/strfmt.h"

#include "imgui.h"

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace
{
    namespace tr = game::trainer;
    namespace sa = game::saves;
    using sa_str::fmt;
    using Row = ui::tabmenu::Row;

    enum class Id
    {
        Player,
        Weapons,
        WeaponList,
        Vehicles,
        VehicleList, // which: 0 this city's, 1 the other city's (from the player's own disc)
        Teleport,
        Camera,
        World,
        Missions,
        MissionList, // which: 1 the story, 0 the side jobs
        Save,
    };
    struct Page
    {
        Id id = Id::Player;
        int which = 0;
        std::string title;
        ui::tabmenu::Cursor place;
    };
    std::deque<Page> g_pages(1); // the first one is the tab's; a page stays where it is in memory while others come and go

    // what the rows that ask for a value stand at
    int g_fastForward = 2; // how fast, when it is on
    int g_stars = 3, g_moneyAt = 1, g_loadout = 0, g_hour = 12, g_weather = 0;
    constexpr int kMoney[] = {1000, 10000, 100000, 1000000};
    constexpr const char *kMoneyNames[] = {"$1,000", "$10,000", "$100,000", "$1,000,000"};
    constexpr int kFlySpeeds[] = {5, 10, 20, 40, 80};

    // a row that needs a second Enter within three seconds
    std::string g_sure;
    double g_sureUntil = 0.0;
    bool sure(const std::string &what) { return g_sure == what && ImGui::GetTime() < g_sureUntil; }
    bool confirmed(const std::string &what)
    {
        const bool yes = sure(what);
        g_sure = yes ? "" : what;
        g_sureUntil = ImGui::GetTime() + 3.0;
        return yes;
    }

    std::vector<Row> g_rows; // of the page being built

    Row &add(Row::Kind kind, const std::string &label, const std::string &help)
    {
        Row r;
        r.kind = kind;
        r.label = label;
        r.help = help;
        g_rows.push_back(std::move(r));
        return g_rows.back();
    }
    void addPage(const std::string &label, const std::string &help, Id id, int which = 0, int stripe = -1)
    {
        Row &r = add(Row::Sub, label, help);
        r.stripe = stripe;
        r.enter = [=] { g_pages.push_back({id, which, label, {}}); };
    }
    Row &addAction(const std::string &label, const std::string &help, std::function<void()> act, bool enabled = true)
    {
        Row &r = add(Row::Item, label, help);
        r.enter = std::move(act);
        r.enabled = enabled;
        return r;
    }
    void addSwitch(const std::string &label, tr::Toggle which, const std::string &help)
    {
        Row &r = add(Row::Toggle, label, help);
        r.on = tr::toggle(which);
        r.enter = [which] { tr::setToggle(which, !tr::toggle(which)); };
    }
    void addValue(const std::string &label, const std::string &value, const std::string &help, std::function<void(int)> change, std::function<void()> apply)
    {
        Row &r = add(Row::Adjust, label, help);
        r.value = value;
        r.left = [change] { change(-1); };
        r.right = [change] { change(1); };
        r.enter = std::move(apply);
    }
    int turned(int at, int by, size_t count) { return count ? static_cast<int>((at + by + static_cast<int>(count)) % static_cast<int>(count)) : 0; }

    // ---- the pages ----
    void playerPage()
    {
        addSwitch("God mode", tr::GodMode, "No damage from bullets, fire, explosions, falls or fists; no drowning; health kept full.");
        addAction("Heal", "Health and armour to full.", tr::heal);
        addSwitch("Never wanted", tr::NeverWanted, "The police forget you as soon as they notice you.");
        addValue("Set wanted level", g_stars ? fmt("%d star%s", g_stars, g_stars == 1 ? "" : "s") : "none", "Left / Right: how many stars. Enter: set it.",
                 [](int d) { g_stars = std::clamp(g_stars + d, 0, 6); }, [] { tr::setWanted(g_stars); });
        addValue("Add money", kMoneyNames[g_moneyAt], "Left / Right: how much. Enter: add it.", [](int d) { g_moneyAt = turned(g_moneyAt, d, std::size(kMoney)); },
                 [] { tr::addMoney(kMoney[g_moneyAt]); });
        addSwitch("Infinite sprint", tr::InfiniteSprint, "Run as long as you like.");
        addSwitch("Police ignore you", tr::PoliceIgnore, "Cops leave you alone, whatever you do.");
        addSwitch("Everyone ignores you", tr::EveryoneIgnores, "Nobody reacts to you: cops, gangs, people.");
    }

    void weaponsPage()
    {
        addPage("Give weapon", "Any of the game's weapons, with ammunition.", Id::WeaponList);
        const std::vector<tr::Entry> loadouts = tr::loadouts();
        if (!loadouts.empty())
        {
            g_loadout = std::clamp(g_loadout, 0, static_cast<int>(loadouts.size()) - 1);
            addValue("Give loadout", loadouts[static_cast<size_t>(g_loadout)].name,
                     "Street: bat, molotovs, pistol, shotgun, micro SMG. Military: machete, grenades, Equalizer, Spaz, AK, sniper, rocket launcher. "
                     "Heavy: chainsaw, grenades, Equalizer, Spaz, SMG, assault rifle, laser sniper, minigun.",
                     [n = loadouts.size()](int d) { g_loadout = turned(g_loadout, d, n); }, [] { tr::giveLoadout(g_loadout); });
        }
        addSwitch("Unlimited ammo", tr::UnlimitedAmmo, "Every weapon you carry stays full.");
        addSwitch("No reload", tr::NoReload, "The clip never runs out: fire without reloading.");
        addSwitch("Fast reload", tr::FastReload, "The game's own quick reload.");
        addAction("Remove all weapons", "Empty hands.", tr::removeWeapons);
    }

    // The list of vehicles may hold the other city's too (from the player's own disc); each city has its page and its colour
    const char *cityName(bool other) { return stories::liberty() != other ? "Liberty City Stories" : "Vice City Stories"; }
    int cityTone(bool other) { return stories::liberty() != other ? 4 : 6; } // red, purple (ui/tab_menu.h Row::stripe)
    bool bothCities(const std::vector<tr::Entry> &list)
    {
        return std::any_of(list.begin(), list.end(), [](const tr::Entry &e) { return e.other; });
    }

    void vehiclesPage()
    {
        const std::vector<tr::Entry> list = tr::vehicles();
        if (bothCities(list))
            for (const bool other : {false, true})
            {
                const auto n = static_cast<int>(std::count_if(list.begin(), list.end(), [&](const tr::Entry &e) { return e.other == other; }));
                addPage(std::string(cityName(other)) + (other ? " vehicles (from your disc)" : " vehicles"),
                        other ? fmt("%d vehicles of %s, read once from your own disc; their names end in (%s).", n, cityName(true), stories::liberty() ? "VCS" : "LCS")
                              : fmt("%d vehicles of this game.", n),
                        Id::VehicleList, other, cityTone(other));
            }
        else
            addPage("Spawn vehicle", "Every car, bike, boat and aircraft in the game.", Id::VehicleList);
        addSwitch("Get in spawned vehicles", tr::WarpIntoSpawned, "On: you are put behind the wheel. Off: it appears ahead of you.");
        addSwitch("Vehicle invincible", tr::VehicleInvincible, "The vehicle you drive takes no damage and does not burn.");
        const bool driving = tr::inVehicle();
        const auto forDriver = [driving](const char *label, const char *help, void (*act)()) {
            addAction(label, driving ? help : "Get in a vehicle first.", act, driving);
        };
        forDriver("Repair vehicle", "Engine and health to full; puts a fire out. (The dents stay: a Pay 'n' Spray fixes those.)", [] { tr::repairVehicle(); });
        forDriver("Flip upright", "Back on its wheels, facing the same way.", [] { tr::flipVehicle(); });
        forDriver("Boost", "A shove forward.", [] { tr::boostVehicle(); });
        forDriver("Random paint", "New colours.", [] { tr::paintVehicle(); });
    }

    // the categories of a list of vehicles are the chips above it
    constexpr const char *kKinds[] = {"Cars", "Bikes", "Boats", "Aircraft"};
    size_t kindOf(const std::string &cls) { return cls == "bike" ? 1u : cls == "boat" ? 2u : cls == "heli" || cls == "plane" ? 3u : 0u; }
    std::vector<size_t> g_kinds; // those the page has; one or none: no chips
    int g_kind = 0;              // the chosen one, an index into them

    void vehicleList(bool other)
    {
        const std::vector<tr::Entry> list = tr::vehicles();
        for (size_t k = 0; k < std::size(kKinds); ++k)
            if (std::any_of(list.begin(), list.end(), [&](const tr::Entry &e) { return e.other == other && kindOf(e.cls) == k; }))
                g_kinds.push_back(k);
        if (g_kinds.empty())
            return void(addAction("(the game's names are not loaded yet)", "Try again in a moment.", {}, false));
        const size_t kind = g_kinds[static_cast<size_t>(std::clamp(g_kind, 0, static_cast<int>(g_kinds.size()) - 1))];
        const bool both = bothCities(list);
        const std::string help = std::string(both ? cityName(other) : "") + (both ? (other ? " (from your disc). " : ". ") : "") +
                                 (tr::toggle(tr::WarpIntoSpawned) ? "Enter: spawn it and get in." : "Enter: spawn it ahead of you.");
        for (const tr::Entry &e : list)
            if (e.other == other && kindOf(e.cls) == kind)
            {
                Row &r = addAction(e.name, help, [id = e.id] { tr::spawnVehicle(id); });
                if (both)
                    r.stripe = cityTone(other);
            }
    }

    void teleportPage()
    {
        addAction("Save position", "Remember where you are now.", tr::savePosition);
        addAction("Note position for the bridge", "Appends x y z (and Liberty City's x y z) to stories/bridge_points.txt in the data folder.", tr::notePosition);
        const bool saved = tr::hasSavedPosition();
        addAction("Return to saved position", saved ? "Back to the position you saved." : "Save a position first.", tr::returnToSaved, saved);
        for (const tr::Entry &e : tr::landmarks())
            addAction(e.name, "Enter: go there (in your vehicle, if you drive one).", [id = e.id] { tr::teleport(id); });
    }

    void cameraPage()
    {
        addSwitch("Free camera", tr::FreeCamera,
                  "Fly: W / A / S / D, E up, Q down, the mouse looks, Shift faster, Ctrl slower, Z / X zoom. Gamepad: sticks, RT / LT, A / B, D-pad. The player "
                  "waits. Its key and its pad shortcut are in the settings (F2 > Controls).");
        int at = 0;
        while (at + 1 < static_cast<int>(std::size(kFlySpeeds)) && kFlySpeeds[at] < tr::freeCameraSpeed())
            ++at;
        addValue("Free camera speed", fmt("%d m/s", kFlySpeeds[at]), "Left / Right: slower or faster. Enter: 20 m/s.",
                 [at](int d) { tr::setFreeCameraSpeed(kFlySpeeds[std::clamp(at + d, 0, static_cast<int>(std::size(kFlySpeeds)) - 1)]); }, [] { tr::setFreeCameraSpeed(20); });
        const bool flying = tr::toggle(tr::FreeCamera);
        addAction("Teleport player here", flying ? "Puts you on the ground below the camera and ends it." : "Turn the free camera on first.", tr::teleportToCamera, flying);
        addSwitch("Hide HUD", tr::HideHud, "No radar, money, weapon or stars: for clean pictures.");
    }

    void worldPage()
    {
        addValue("Time of day", fmt("%02d:00", g_hour), "Left / Right: an hour back or on.",
                 [](int d) {
                     g_hour = turned(g_hour, d, 24);
                     tr::setTime(g_hour);
                 },
                 [] { tr::setTime(g_hour); });
        addSwitch("Freeze time", tr::FreezeTime, "The clock stands still at the time it shows now.");
        const std::vector<tr::Entry> weathers = tr::weathers();
        if (!weathers.empty())
        {
            g_weather = std::clamp(g_weather, 0, static_cast<int>(weathers.size()) - 1);
            addValue("Weather", weathers[static_cast<size_t>(g_weather)].name, "Left / Right: change it now. Normal lets it change by itself again.",
                     [weathers](int d) {
                         g_weather = turned(g_weather, d, weathers.size());
                         tr::setWeather(weathers[static_cast<size_t>(g_weather)].id);
                     },
                     [id = weathers[static_cast<size_t>(g_weather)].id] { tr::setWeather(id); });
        }
        addValue("Game speed", fmt("%d%%", tr::gameSpeed()), "Left / Right: slower or faster. Enter: normal speed.",
                 [](int d) { tr::setGameSpeed(std::clamp(tr::gameSpeed() + d * 25, 25, 200)); }, [] { tr::setGameSpeed(100); });
        addValue("Fast forward", vcs::fastForward() > 1.0f ? fmt("%dx", g_fastForward) : fmt("off (%dx)", g_fastForward),
                 "Left / Right: how fast. Enter: on or off. On a pad: Back + right stick click.",
                 [](int d) {
                     g_fastForward = std::clamp(g_fastForward + d, 2, 4);
                     if (vcs::fastForward() > 1.0f)
                         vcs::setFastForward(static_cast<float>(g_fastForward));
                 },
                 [] { stories::trainer::toggleFastForward(); });
    }

    // A mission is what the player wants to see now, the game's Save menu needs the buttons, a load ends what is on screen: the trainer closes first
    void closeAnd(std::function<void()> act);

    void missionList(bool story)
    {
        const std::vector<tr::Entry> list = tr::missions(story);
        if (list.empty())
            addAction("(the game's names are not loaded yet)", "Try again in a moment.", {}, false);
        const bool running = tr::missionRunning();
        for (const tr::Entry &e : list)
            addAction(e.name,
                      running ? "A mission is running: finish or fail it first."
                              : "Enter: start it here, as its marker would. Saving after a mission played out of turn keeps what it changed.",
                      [id = e.id] { closeAnd([id] { tr::launchMission(id); }); }, !running);
    }

    void savePage()
    {
        const std::string why = sa::busy() ? "Saving..." : sa::whyNot().empty() ? "" : sa::whyNot() + ".";
        const bool can = why.empty();
        const std::string quickSlot = std::to_string(sa::kQuickSlot);
        addAction("Save game here", can ? "The game's own Save menu, here: pick a slot (1-8); it asks before overwriting. Load Game brings you back to this spot." : why,
                  [] { closeAnd(sa::saveHere); }, can);
        const std::vector<sa::Slot> slots = sa::slots();
        const std::string held = static_cast<int>(slots.size()) >= sa::kQuickSlot ? slots[static_cast<size_t>(sa::kQuickSlot) - 1].name : std::string();
        const bool asked = sure("quick");
        addAction(asked ? "Quick save - sure?" : "Quick save (slot " + quickSlot + ")",
                  !can           ? why
                  : asked        ? "Enter again to overwrite slot " + quickSlot + " (" + held + ")."
                  : held.empty() ? "Saves to slot " + quickSlot + " (empty) at once, without the menu."
                                 : "Saves to slot " + quickSlot + " at once, over \"" + held + "\" (Enter twice).",
                  [used = !held.empty()] {
                      if (!used || confirmed("quick"))
                          sa::quickSave();
                  },
                  can);
        Row &back = add(Row::Toggle, "Put me back after loading", "After loading a save made here: if the game's load put you elsewhere, the trainer moves you to where you saved.");
        back.on = sa::restoreAfterLoad();
        back.enter = [] { sa::setRestoreAfterLoad(!sa::restoreAfterLoad()); };
        for (const sa::Slot &s : slots)
        {
            const std::string slot = "Slot " + std::to_string(s.slot), key = "load " + slot;
            const bool empty = s.name.empty(), again = sure(key);
            addAction(empty ? slot + ": (empty)" : again ? "Load " + slot + " - sure?" : slot + ": " + s.name,
                      empty   ? slot + " is empty."
                      : again ? "Enter again to load it; what was not saved is lost."
                              : "Enter twice: loads this save, from wherever you are.",
                      [key, n = s.slot] {
                          if (confirmed(key))
                              closeAnd([n] { sa::load(n); });
                      },
                      !empty && !sa::busy());
        }
    }

    void buildPage(const Page &page)
    {
        g_rows.clear();
        g_kinds.clear();
        switch (page.id)
        {
        case Id::Player: playerPage(); break;
        case Id::Weapons: weaponsPage(); break;
        case Id::WeaponList:
            for (const tr::Entry &e : tr::weapons())
                addAction(e.name, "Enter: give it, with ammunition, and hold it.", [id = e.id] { tr::giveWeapon(id); });
            break;
        case Id::Vehicles: vehiclesPage(); break;
        case Id::VehicleList: vehicleList(page.which != 0); break;
        case Id::Teleport: teleportPage(); break;
        case Id::Camera: cameraPage(); break;
        case Id::World: worldPage(); break;
        case Id::Missions:
            addPage("Story missions", "Every story mission, in story order.", Id::MissionList, 1);
            addPage("Side jobs", "Paramedic, Vigilante, Fire Truck, Air Rescue, Taxi.", Id::MissionList, 0);
            break;
        case Id::MissionList: missionList(page.which != 0); break;
        case Id::Save: savePage(); break;
        }
        std::erase_if(g_rows, [](const Row &r) { return !tr::shown(r.label); }); // what this city does not have
        const bool ready = tr::ready();
        for (Row &r : g_rows)
        {
            r.help = tr::help(r.label, r.help);
            if (!ready && r.kind != Row::Sub)
                r.enabled = false, r.help = "Available once you are in the game.";
            if (!r.enabled) // it says why instead
                r.enter = r.left = r.right = [why = r.help] { ui::toast::show(why); };
        }
    }

    // ---- the menu ----
    constexpr struct
    {
        const char *name, *title, *help;
        Id page;
    } kTabs[] = {
        {"player", "Player", "God mode, health, wanted level, money.", Id::Player},
        {"weapons", "Weapons", "Any weapon, loadouts, unlimited ammo.", Id::Weapons},
        {"vehicles", "Vehicles", "Spawn any vehicle; repair, flip and boost the one you drive.", Id::Vehicles},
        {"teleport", "Teleport", "Every district of Vice City, and a position of your own.", Id::Teleport},
        {"camera", "Camera", "Free camera: fly anywhere. Hide the HUD.", Id::Camera},
        {"world", "World", "Time of day, weather, game speed.", Id::World},
        {"missions", "Missions", "Start any story mission or side job.", Id::Missions},
        {"save", "Save and load", "Save here, away from a safehouse; load any save.", Id::Save},
    };

    class Pages final : public ui::tabmenu::Model
    {
    public:
        bool isOpen() const override { return ui::tabmenu::nav().open(); }
        void close() override
        {
            ui::tabmenu::closed();
            ui::overlay::closed();
        }
        void reset() override
        {
            const auto *tab = std::find_if(std::begin(kTabs), std::end(kTabs), [](const auto &t) { return t.name == ui::tabmenu::nav().tab(); });
            if (tab == std::end(kTabs))
                tab = kTabs;
            g_pages.clear();
            g_pages.push_back({tab->page, 0, tab->title, {}});
            g_sure.clear();
        }
        size_t depth() const override { return g_pages.size(); }
        ui::tabmenu::Cursor &cursor() override { return g_pages.back().place; }
        void pop() override { g_pages.pop_back(); }
        void link(const std::string &) override // the settings
        {
            close();
            ui::openSettingsMenu("");
        }
        std::string help(const Row &row) override { return row.help; }
        std::string path() override
        {
            std::string all;
            for (size_t i = 1; i < g_pages.size(); ++i)
                all += (i > 1 ? "  \xE2\x80\xBA  " : "") + g_pages[i].title; // U+203A
            return all;
        }
        std::string pageKey() override { return fmt("%d/%d", static_cast<int>(g_pages.back().id), g_pages.back().which); }

        int chipCount() override { return g_kinds.size() > 1 ? static_cast<int>(g_kinds.size()) : 0; }
        int chip() override { return std::clamp(g_kind, 0, std::max(0, chipCount() - 1)); }
        std::string chipName(int i) override { return kKinds[g_kinds[static_cast<size_t>(i)]]; }
        void chooseChip(int i) override { g_kind = turned(i, 0, g_kinds.size()); }

        void rows(std::vector<Row> &out) override
        {
            buildPage(Page(g_pages.back()));
            out = g_rows;
        }
    } g_menu;

    void closeAnd(std::function<void()> act)
    {
        g_menu.close();
        act();
    }

    void setUpMenu()
    {
        std::vector<ui::unified::Tab> tabs;
        for (const auto &t : kTabs)
        {
            const std::string own = stories::liberty() ? lcs::trainer::help(t.title) : std::string();
            tabs.push_back({t.name, t.title, "Game", own.empty() ? t.help : own, "", ui::unified::TabKind::Page, {}});
        }
        tabs.push_back({"settings", "Settings", "More", "Picture, sound, keys and touch buttons.", "F2", ui::unified::TabKind::Link, {}});
        ui::unified::setTabs(std::move(tabs));
        ui::overlay::declare({"trainer", [] { return g_menu.isOpen(); }, [] { ui::tabmenu::nav().openAt(ui::tabmenu::nav().lastPageTab()); }, [] { g_menu.close(); },
                              [] { return g_menu.depth() > 1 ? (g_menu.pop(), true) : false; }});
    }
}

namespace stories::trainer
{
    void toggleFastForward()
    {
        const bool on = vcs::fastForward() <= 1.0f;
        vcs::setFastForward(on ? static_cast<float>(g_fastForward) : 1.0f);
        ui::toast::show(on ? fmt("Fast forward %dx", g_fastForward) : "Fast forward off");
    }

    void prepare()
    {
        static const bool ready = (setUpMenu(), true);
        static_cast<void>(ready);
    }

    bool isOpen() { return g_menu.isOpen(); }

    void install()
    {
        ps2control::addCommand("trainermenu", [](const std::string &args, ps2control::Reply reply) {
            prepare(); // the tabs, before `open` asks for one
            reply(ui::tabmenu::runControlVerb(g_menu, args));
        });
    }

    void draw(bool toggle)
    {
        prepare();
        ui::tabmenu::keys().begin(ui::padnav::menuBits(ui::padnav::tracker().now));
        const bool covered = ui::settingsMenuOpen(); // the settings are over it
        if (toggle && !covered)
        {
            if (g_menu.isOpen())
                g_menu.close();
            else
                ui::tabmenu::nav().toggle();
        }
        static bool before = false;
        if (g_menu.isOpen() && !before)
            g_hour = tr::clockHour();
        before = g_menu.isOpen();
        ui::tabmenu::follow(g_menu);
        if (g_menu.isOpen() && !covered)
            ui::tabmenu::frame(g_menu);
    }
}
