// Stories' mods page (tools/mods.py does the work): PC mods for GTA III, Vice City and San Andreas put into this game's own vehicle
// and weapon slots, the player's music and sounds, and what the mods change with the conflicts between them.
#include "../stories_part.h"

#include "model/caps.h"
#include "model/system.h"
#include "platform/platform.h"
#include "core/text.h"
#include "screens/shell.h"
#include "util/env.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace fs = std::filesystem;

namespace screens
{
    using namespace render;
    using core::withAlpha;
    using launcher::Json;
    using launcher::pathText;
    using ui::ButtonStyle;

    namespace
    {
        struct ModsUi
        {
            struct Pick // the slot list is open for this entry
            {
                std::string mod, family, what;
                int entry = -1, current = -1;
            } pick;
            std::string confirmRemove;     // Remove was pressed once
            std::vector<std::string> open; // mods whose values are shown
            bool inPlace = false;          // the next mod stays where it is, no copy
        };
        ModsUi g_mods;

        void small(Rect r, float &y, std::string_view text, Color color = theme::kDim, float gap = 4)
        {
            y += ui::paragraph(kFontBody, px(theme::smallText()), {r.x, y, r.w, 0}, color, text, 1.35f) + px(gap);
        }

        std::string joined(const Json &list, const char *key = nullptr)
        {
            std::string out;
            for (size_t i = 0; i < list.size(); ++i)
                out += (i ? ", " : "") + (key ? list[i][key].str() : list[i].str());
            return out;
        }

        bool shown(const std::string &id)
        {
            return std::find(g_mods.open.begin(), g_mods.open.end(), id) != g_mods.open.end() || sa_env::isSet("VCS_MODS_SHOW_VALUES");
        }

        // what an entry changes: how it drives or fires, or how it looks
        struct Tag
        {
            std::string text;
            Color color;
        };
        Tag changeTag(const std::string &kind)
        {
            if (kind == "handling")
                return {tr("DRIVES"), theme::kTeal};
            if (kind == "weapon")
                return {tr("FIRES"), theme::kAmber};
            if (kind == "model")
                return {tr("LOOKS"), theme::kPink};
            return {kind == "replace" ? tr("FILE") : tr("DATA"), theme::kDim};
        }

        // where an entry stands, and its colour
        std::pair<std::string, Color> entryState(const Json &e, bool modOn, bool loaderOn)
        {
            if (!loaderOn || !modOn)
                return {tr("Off"), theme::kFaint};
            if (e["conflict"].boolean())
                return {trf(e["wins"].boolean() ? "Two mods change this: it wins over {0}" : "Two mods change this: it loses to {0}", {joined(e["others"])}), theme::kAmber};
            if (e["off"].boolean())
                return {tr("Left out: another mod has this slot"), theme::kFaint};
            if (e["target"].num(-1) < 0)
                return {tr("Not used until you pick a slot"), theme::kAmber};
            const std::string s = e["state"].str();
            if (s == "missing")
                return {tr("Left out until its file is found"), theme::kAmber};
            if (s == "applied")
                return {tr("Was in the game at the last start"), theme::kTeal};
            if (s == "skipped")
            {
                const std::string why = e["applied"][0].str();
                const size_t colon = why.find(": ");
                return {trf("The game left it out at the last start: {0}", {colon == std::string::npos ? why : why.substr(colon + 2)}), theme::kAmber};
            }
            return {tr("In the game from the next start"), theme::kFaint};
        }

        std::vector<platform::FileType> storiesModFiles()
        {
            return {{tr("Mods").c_str(), "*.zip;*.vcm;*.cfg;*.dat;*.txt;*.dff;*.txd;*.gxt;*.rar;*.7z"},
                    {tr("All files").c_str(), "*"}};
        }

        // a file or folder from the dialog, then `then` with it
        void choose(bool folder, std::function<void(const fs::path &)> then)
        {
            const std::string title = folder ? tr("Add a mod: choose its folder") : tr("Add a mod: choose its file");
            if (folder)
                return pickFolder(title, launcher::knownFolder(launcher::Folder::Downloads), std::move(then));
            shell.pending = [title, then] {
                fs::path picked;
                if (platform::openFileDialog(picked, title.c_str(), storiesModFiles()))
                    then(picked);
            };
        }

        void addMods(App &app, const std::vector<fs::path> &paths)
        {
            std::vector<std::string> args = {"import"};
            for (const fs::path &p : paths)
                args.push_back(pathText(p));
            if (g_mods.inPlace)
                args.push_back("--in-place");
            app.startModsCommand(args, trf("Installing {0}", {pathText(paths[0].filename())}));
        }

        // the file (or folder) an entry was made from, at its new place; asCopy: the launcher keeps a copy from now on
        void findOriginal(const std::string &id, bool folder, bool asCopy)
        {
            choose(folder, [id, asCopy](const fs::path &p) {
                std::vector<std::string> args = {"relocate", id, pathText(p)};
                if (asCopy)
                    args.push_back("--copy");
                shell.app->startModsCommand(args, tr("Looking at the mod's files"));
            });
        }

        void slotList(App &app, Rect r, float &y)
        {
            const bool vehicle = g_mods.pick.family == "vehicle";
            if (ui::button(tr("Back"), {r.x - px(4), y, ui::buttonWidth(tr("Back"), theme::icon::kBack), px(34)}, ButtonStyle::Ghost, theme::icon::kBack))
                return void(g_mods.pick = {});
            y += px(46);
            eyebrowRow(r, y, vehicle ? tr("PICK THE VEHICLE") : tr("PICK THE WEAPON"));
            para(r, y, trf("The one you pick gets {0}. The others stay as they are.", {g_mods.pick.what}));
            const Json &list = app.mods[vehicle ? "vehicleSlots" : "weaponSlots"];
            for (size_t i = 0; i < list.size(); ++i)
            {
                const Json &s = list[i];
                const int id = int(s["id"].num());
                const Rect item{r.x - px(10), y, r.w + px(20), px(34)};
                const ui::Interaction in = ui::interact(ui::id("#slot" + std::to_string(i)), item);
                const bool current = id == g_mods.pick.current;
                rect(item, current ? withAlpha(theme::kPink, 0.14f) : theme::ink(in.hovered ? 0.05f : 0.0f), px(8));
                ui::label(kFontSemibold, px(theme::bodyText()), {item.x + px(12), item.y, item.w - px(170), item.h}, current ? theme::kPink : theme::kText,
                          s["label"].str());
                ui::label(kFontBody, px(theme::smallText()), {item.right() - px(150), item.y, px(138), item.h}, theme::kFaint,
                          s["class"].str() + "  \xC2\xB7  " + std::to_string(id), ui::Align::Right);
                if (in.clicked && !app.busy())
                {
                    app.startModsCommand({"retarget", g_mods.pick.mod, std::to_string(g_mods.pick.entry), std::to_string(id)}, tr("Changing the slot"));
                    return void(g_mods.pick = {});
                }
                y += item.h + px(2);
            }
        }

        // what the last command did
        std::string doneText(const App &app)
        {
            const Json &r = app.modsResult;
            const std::string cmd = r["command"].str();
            if (cmd == "import")
                return trf("{0} is added. It is in the game from the next start.", {r["mod"]["name"].str()});
            if (cmd == "remove")
                return trf("{0} is removed.", {r["name"].str()});
            if (cmd == "music")
                return tr("The song is added.");
            if (r["failed"].size()) // the swim animations
                return trf("Couldn't make them: {0}", {r["failed"][0]["message"].str()});
            return app.modsNote;
        }

        void drawAddMod(App &app, Rect r, float &y, bool busy)
        {
            const bool files = launcher::caps().hasFileManager; // a phone: always a copy, and no folder to open
            int how = g_mods.inPlace ? 1 : 0;
            if (files && ui::segmented("#mod-store", {r.x, y, std::min(r.w, px(380)), px(36)}, {tr("Keep a copy"), tr("Read it where it is")}, how))
                g_mods.inPlace = how == 1;
            y += files ? px(44) : 0;
            small(r, y, g_mods.inPlace ? tr("Don't move or delete the file: the mod is left out when it is gone.") : tr("You can delete the file you added afterwards."), theme::kFaint, 10);
            const std::string folder = app.mods["folder"].str();
            std::vector<ui::RowButton> buttons = {{tr("Add a file"), ButtonStyle::Primary, theme::icon::kOpenFile, !busy},
                                                  {tr("Add a folder"), ButtonStyle::Ghost, theme::icon::kFolder, !busy}};
            if (files)
                buttons.push_back({tr("Open the folder"), ButtonStyle::Ghost, theme::icon::kOpen, !folder.empty()});
            switch (ui::buttonRow(r, y, buttons, 38))
            {
            case 0: choose(false, [](const fs::path &p) { addMods(*shell.app, {p}); }); break;
            case 1: choose(true, [](const fs::path &p) { addMods(*shell.app, {p}); }); break;
            case 2: launcher::openFolder(launcher::pathFrom(folder)); break;
            default: break;
            }
            y += px(8);
        }

        // Liberty City Stories reads music and sounds of the player's, and has no swimming animations of its own
        void musicAndSwimming(App &app, Rect r, float &y, bool busy)
        {
            divider(r, y);
            eyebrowRow(r, y, tr("YOUR MUSIC"));
            if (!launcher::caps().hasFileManager)
            {
                para(r, y, tr("Add .mp3, .ogg, .flac or .wav files to hear them on a radio station. In the game, Settings > Audio > User tracks picks the station."));
                if (ui::buttonRow(r, y, {{tr("Add a song"), ButtonStyle::Ghost, theme::icon::kOpenFile, !busy}}, 38) == 0)
                    shell.pending = [] {
                        fs::path picked;
                        if (platform::openFileDialog(picked, tr("Add a song").c_str(), {{tr("All files").c_str(), "*"}}))
                            shell.app->startModsCommand({"music", pathText(picked)}, tr("Copying the song"));
                    };
                return; // Toni's swimming animations are made by the tools on a computer
            }
            para(r, y, trf("Put .mp3, .ogg, .flac or .wav files in the music folder to hear them on a radio station. {0} > Audio > User tracks picks the station.", {core::kGame.settingsKey}));
            const std::string folder = app.mods["folder"].str();
            if (ui::buttonRow(r, y, {{tr("Open the music folder"), ButtonStyle::Ghost, theme::icon::kOpen, !folder.empty()}}, 38) == 0)
            {
                const fs::path music = launcher::pathFrom(folder).parent_path() / "music";
                std::error_code ec;
                fs::create_directories(music, ec);
                launcher::openFolder(music);
            }
            divider(r, y);
            eyebrowRow(r, y, tr("SWIMMING"));
            para(r, y, tr("Toni can swim with Vic's animations from your Vice City Stories disc. They are made before you play, or here."));
            bool have = false;
            for (size_t i = 0; i < app.mods["mods"].size(); ++i)
                have = have || app.mods["mods"][i]["id"].str() == "stories_vcs_swim";
            const bool disc = !app.knownDisc(*core::titleById("vcs")).empty();
            if (ui::buttonRow(r, y, {{have ? tr("Make them again") : tr("Make the animations"), have ? ButtonStyle::Ghost : ButtonStyle::Secondary, 0, !busy && disc}}, 38) == 0)
                stories::part().makeSwimPack(app);
            if (!disc)
                small(r, y, tr("Choose your Vice City Stories disc first, on its tab."), theme::kFaint);
        }

        // one change of a mod
        void entryRows(App &app, const Json &md, const Json &e, Rect in, float &cy, bool on, bool loaderOn, bool open, bool busy)
        {
            const Tag tag = changeTag(e["kind"].str());
            const float pw = ui::pillWidth(tag.text);
            ui::pill({in.x, cy + px(2), pw, px(20)}, tag.text, on && !e["off"].boolean() ? tag.color : theme::kFaint);
            const std::string family = e["family"].str(), pc = e["pcName"].str();
            const bool slotted = family == "vehicle" || family == "weapon";
            const std::string from = pc == "VCMCAR" ? tr("this car") : pc, change = tr("Change slot");
            const float bw = slotted ? ui::buttonWidth(change, 0, px(theme::smallText())) : 0;
            const Rect body{in.x + pw + px(8), cy, in.w - pw - px(8), 0};
            ui::label(kFontSemibold, px(theme::bodyText()), {body.x, cy, body.w - bw - px(8), px(24)}, e["target"].num(-1) < 0 ? theme::kAmber : theme::kText,
                      from + "  \xE2\x86\x92  " + e["targetName"].str());
            if (slotted && ui::button(change, {in.right() - bw, cy - px(2), bw, px(28)}, ButtonStyle::Ghost, 0, !busy, px(theme::smallText())))
            {
                g_mods.pick = {md["id"].str(), family, from, int(e["index"].num()), -1};
                // vehicles and weapons by their own id; a weapon's model by the model's
                const Json &table = app.mods[family == "vehicle" ? "vehicleSlots" : "weaponSlots"];
                const char *key = e["kind"].str() == "model" && family == "weapon" ? "modelId" : "id";
                for (size_t s = 0; s < table.size(); ++s)
                    if (table[s][key].num() == e["target"].num(-1))
                        g_mods.pick.current = int(table[s]["id"].num());
            }
            cy += px(26);
            small(body, cy, e["changes"].str() + (slotted ? "  \xC2\xB7  " + e["matchText"].str() : std::string()), theme::kDim, 0);
            const auto [state, color] = entryState(e, on, loaderOn);
            small(body, cy, state, color, 0);
            if (open)
            {
                std::string values;
                const Json &fields = e["fields"];
                for (size_t f = 0; f < fields.size(); ++f)
                {
                    values += (f ? ",  " : "") + fields[f]["name"].str() + " " + fields[f]["value"].str();
                    if (fields[f]["stock"].type() == Json::Type::String && fields[f]["stock"].str() != fields[f]["value"].str())
                        values += " (" + fields[f]["stock"].str() + ")";
                }
                if (!values.empty())
                    small(body, cy, trf("New values (the game's own): {0}", {values}), theme::kText, 2);
                std::string game;
                for (size_t a = 0; a < e["applied"].size() && a < 8; ++a)
                    game += "\n" + e["applied"][a].str();
                if (!game.empty())
                    small(body, cy, tr("What the game said at its last start:") + game, theme::kFaint, 2);
                if (e["skipped"].size())
                    small(body, cy, trf("Not used: {0}", {joined(e["skipped"])}), theme::kFaint, 2);
            }
            cy += px(10);
        }

        void modCard(App &app, const Json &md, Rect r, float &y, bool loaderOn, bool busy)
        {
            const std::string id = md["id"].str(), original = md["original"].str();
            const bool on = md["enabled"].boolean(), inPlace = md["storage"].str() == "in_place", open = shown(id), several = md["sources"].size() > 1;
            const float top = y;
            const Rect in{r.x + px(14), y + px(12), r.w - px(28), 0};
            float cy = in.y;
            ui::label(kFontSemibold, px(theme::bodyText() + 1), {in.x, cy, in.w - px(60), px(24)}, on ? theme::kText : theme::kDim, md["name"].str());
            bool value = on;
            if (ui::toggle("#on", {in.right() - px(44), cy - px(2), px(44), px(28)}, value, !busy))
                app.startModsCommand({value ? "enable" : "disable", id}, value ? tr("Turning a mod on") : tr("Turning a mod off"));
            cy += px(26);
            small(in, cy, inPlace ? trf("Read from {0}", {joined(md["places"])}) : trf("From {0}", {md["source"].str()}) + "  \xC2\xB7  " + core::sizeText(md["stored"].num()), theme::kFaint, 6);
            if (inPlace && (original == "missing" || original == "changed"))
            {
                small(in, cy, original == "missing" ? trf("Its file is gone: {0}. The game leaves the mod out until you find it.", {joined(md["missing"])})
                                                    : trf("Its file is not the one you added: {0}.", {joined(md["changed"])}), theme::kRed, 4);
                std::vector<ui::RowButton> buttons = {{tr("Find it"), ButtonStyle::Primary, 0, !busy}};
                if (launcher::caps().hasFileManager) // a phone always copies
                    buttons.push_back({tr("Find it and keep a copy"), ButtonStyle::Ghost, 0, !busy});
                if (const int b = ui::buttonRow(in, cy, buttons, 30); b >= 0)
                    findOriginal(id, several, b == 1);
            }
            cy += px(4);
            for (size_t k = 0; k < md["entries"].size(); ++k)
            {
                ui::pushId(int(k));
                entryRows(app, md, md["entries"][k], in, cy, on, loaderOn, open, busy);
                ui::popId();
            }
            for (size_t n = 0; open && n < md["notes"].size(); ++n)
                small(in, cy, md["notes"][n].str(), theme::kFaint, 2);
            const bool sure = g_mods.confirmRemove == id, files = launcher::caps().hasFileManager;
            std::vector<ui::RowButton> buttons = {{open ? tr("Hide values") : tr("Show values")},
                                                  {sure ? tr("Remove: sure?") : tr("Remove"), sure ? ButtonStyle::Danger : ButtonStyle::Ghost, 0, !busy}};
            if (files)
                buttons.push_back({tr("Files")});
            if (files || inPlace)
                buttons.push_back({inPlace ? tr("Keep a copy") : tr("Read it where it is"), ButtonStyle::Ghost, 0, !busy && (!inPlace || original == "ok")});
            int pressed = ui::buttonRow(in, cy, buttons, 30);
            pressed += !files && pressed == 2 ? 1 : 0; // no "Files" there
            switch (pressed)
            {
            case 0:
                if (const auto it = std::find(g_mods.open.begin(), g_mods.open.end(), id); it != g_mods.open.end())
                    g_mods.open.erase(it);
                else
                    g_mods.open.push_back(id);
                break;
            case 1:
                if (sure)
                    app.startModsCommand({"remove", id}, tr("Removing a mod"));
                g_mods.confirmRemove = sure ? std::string() : id;
                break;
            case 2: launcher::openFolder(launcher::pathFrom(md["folder"].str())); break;
            case 3:
                if (inPlace)
                    app.startModsCommand({"store", id, "copy"}, tr("Looking at the mod's files"));
                else
                    findOriginal(id, several, false);
                break;
            default: break;
            }
            const Rect card{r.x, top, r.w, cy - top + px(8)};
            rectEx(card, theme::ink(on ? 0.035f : 0.015f), theme::ink(on ? 0.02f : 0.01f), px(12), theme::ink(0.07f), ui::hairline());
            y = card.bottom() + px(10);
        }

        // every slot the mods change, and who wins where two change the same one
        void modified(App &app, Rect r, float &y, bool busy)
        {
            const Json &slots = app.mods["slots"];
            if (!slots.size())
                return;
            divider(r, y);
            eyebrowRow(r, y, tr("WHAT IS CHANGED"));
            para(r, y, tr("When two mods change the same thing, the one added later wins. You can pick the other one here."), theme::kFaint);
            const Rect body{r.x + px(86), y, r.w - px(86), 0};
            for (size_t i = 0; i < slots.size(); ++i)
            {
                const Json &s = slots[i], &by = s["by"];
                const bool conflict = s["conflict"].boolean();
                ui::pushId(4000 + int(i));
                const Tag tag = changeTag(s["kind"].str());
                ui::pill({r.x, y + px(2), ui::pillWidth(tag.text), px(20)}, tag.text, conflict ? theme::kAmber : tag.color);
                ui::label(kFontSemibold, px(theme::bodyText()), {body.x, y, px(190), px(24)}, theme::kText, s["targetName"].str());
                std::string who, winner;
                std::vector<ui::RowButton> others;
                std::vector<const Json *> otherOf;
                for (size_t b = 0; b < by.size(); ++b)
                {
                    const bool wins = by[b]["mod"].str() == s["winner"].str();
                    if (wins)
                        winner = by[b]["name"].str();
                    if (!by[b]["enabled"].boolean())
                        continue;
                    who += (who.empty() ? "" : ", ") + by[b]["name"].str();
                    if (conflict || !wins)
                    {
                        others.push_back({by[b]["name"].str(), ButtonStyle::Secondary, 0, !busy});
                        otherOf.push_back(&by[b]);
                    }
                }
                y += ui::paragraph(kFontBody, px(theme::smallText()), {body.x + px(198), y + px(3), body.w - px(198), 0}, conflict ? theme::kAmber : theme::kDim,
                                   who.empty() ? tr("Off") : who, 1.35f) + px(4);
                if ((conflict || s["resolved"].boolean()) && !others.empty())
                {
                    small(body, y, trf("{0} is used. Take this one instead:", {winner}), conflict ? theme::kAmber : theme::kFaint);
                    if (const int b = ui::buttonRow(body, y, others, 30); b >= 0)
                        app.startModsCommand({"prefer", (*otherOf[size_t(b)])["mod"].str(), std::to_string(int((*otherOf[size_t(b)])["entry"].num()))}, tr("Changing the slot"));
                }
                ui::popId();
                y += px(4);
            }
        }

        void modsBody(App &app, Rect r, float &y)
        {
            const Json &m = app.mods;
            if (!g_mods.pick.mod.empty())
                return slotList(app, r, y);
            const bool busy = app.busy(), loaderOn = !m.isObject() || m["loader"].boolean(true);
            y += header(r, "", theme::kPink, tr("Mods"),
                        tr("PC mods for GTA III, Vice City and San Andreas: a car, a weapon, or how one drives and fires. Changes are in the game from the next start; your saves stay as they are.")) - r.y;
            y += px(10);
            drawAddMod(app, r, y, busy);
            if (app.modsBusy())
            {
                busyLine(r, y, app.task->title);
                y += px(34);
            }
            else if (!app.modsError.empty())
                para(r, y, app.modsError, theme::kRed);
            else if (!app.modsNote.empty())
                para(r, y, doneText(app), theme::kTeal);
            bool on = loaderOn;
            if (m.isObject() && optionRow(r, y, "#mod-loader", tr("Mods on"), on, loaderOn ? std::string() : tr("Off: the game starts without any mod.")) && !busy)
                app.startModsCommand({"loader", on ? "on" : "off"}, on ? tr("Turning a mod on") : tr("Turning a mod off"));
            if (app.gameId == std::string_view("lcs"))
                musicAndSwimming(app, r, y, busy);
            divider(r, y);
            const Json &mods = m["mods"];
            eyebrowRow(r, y, tr("YOUR MODS"));
            if (!m.isObject() || !mods.size())
                para(r, y, m.isObject() ? tr("None yet.") : app.modsBusy() ? tr("Reading...") : "", theme::kFaint);
            for (size_t i = 0; i < mods.size(); ++i)
            {
                ui::pushId(2000 + int(i));
                modCard(app, mods[i], r, y, loaderOn, busy);
                ui::popId();
            }
            modified(app, r, y, busy);
            if (!m["applied"].str().empty())
            {
                divider(r, y);
                eyebrowRow(r, y, tr("AT THE LAST START"));
                para(r, y, m["applied"].str());
            }
        }
    }
}

namespace stories
{
    using namespace screens;

    bool Part::installMods(App &app, const std::vector<std::filesystem::path> &paths)
    {
        addMods(app, paths);
        return true;
    }

    bool Part::drawMods(App &app, Rect r)
    {
        if (app.mods.isObject() && app.mods["game"].str() != app.gameId)
            app.mods = launcher::Json(); // the other game's
        if (!shell.modsAsked && !app.busy())
        {
            shell.modsAsked = true;
            app.startModsList();
        }
        // VCS_MODS_PICK=<mod>:<entry>:<vehicle|weapon>: the slot list open at the start (screenshots)
        static bool asked = false;
        if (const std::string p = sa_env::strOr("VCS_MODS_PICK"); !asked && !p.empty() && app.mods.isObject())
        {
            asked = true;
            const size_t a = p.find(':'), b = p.rfind(':');
            if (a != std::string::npos && b > a)
                g_mods.pick = {p.substr(0, a), p.substr(b + 1), p.substr(0, a), std::atoi(p.substr(a + 1, b - a - 1).c_str()), -1};
        }
        const float w = std::min(px(760), r.w - px(80));
        const Rect view{r.x + (r.w - w) * 0.5f, r.y, w, r.h};
        const ui::Id id = ui::id("#stories-mods");
        const float offset = ui::beginScroll(id, {view.x - px(20), view.y, view.w + px(40), view.h});
        Rect body{view.x, view.y + px(28) - offset, view.w, 0};
        float y = body.y;
        modsBody(app, body, y);
        ui::endScroll(id, y + px(40));
        return true;
    }
}
