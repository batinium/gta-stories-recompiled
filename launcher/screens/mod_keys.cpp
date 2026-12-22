#include "mod_keys.h"

#include "core/i18n.h"
#include "core/mods/control_keys.h"
#include "core/mods/mod_keymap_core.h"
#include "core/mods/mod_keys_files.h"
#include "core/input/tool_keys_core.h"
#include "core/input/vk.h"
#include "model/caps.h"
#include "model/mod_about.h"
#include "util/file_io.h"
#include "util/str.h"
#include "util/u8path.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <filesystem>

namespace screens::modkeys
{
    using namespace render;
    using ui::ButtonStyle;
    namespace fs = std::filesystem;
    namespace km = core::modkeymap;
    using core::mix;
    using core::withAlpha;
    using launcher::Json;

    namespace
    {
        // the file as the game keeps it, re-read when it changes on disk
        struct Cache
        {
            fs::path path;
            fs::file_time_type time{};
            km::Doc doc;
            bool have = false;
        } g;

        const km::Doc &docOf(const fs::path &path)
        {
            std::error_code ec;
            const fs::file_time_type t = fs::last_write_time(path, ec);
            if (!g.have || g.path != path || (!ec && t != g.time) || (ec && g.time != fs::file_time_type{}))
            {
                g.path = path, g.time = ec ? fs::file_time_type{} : t, g.have = true;
                g.doc = km::readKeyDoc(sa_util::readFile(path));
            }
            return g.doc;
        }
        void saveText(const fs::path &path, const std::string &text)
        {
            sa_util::writeFileAtomic(path, text);
            g.have = false;
        }
        // the keys the mod's scripts ask for (read once per folder; the files do not change under an open page)
        const std::vector<km::Rule> &askedKeys(const std::string &folder, const fs::path &dir)
        {
            static std::map<std::string, std::vector<km::Rule>> seen;
            const auto found = seen.find(sa_util::u8(dir));
            if (found != seen.end())
                return found->second;
            std::vector<km::Rule> &out = seen[sa_util::u8(dir)];
            namespace mk = core::modkeys;
            mk::forEachKeyFile(dir, [&](const std::string &rel, bool ini, bool, const std::vector<mk::Hit> &hits) {
                char name[16];
                for (const mk::Hit &h : hits)
                {
                    km::Rule r;
                    r.mod = folder, r.file = rel;
                    if (h.how == mk::How::Cheat)
                    {
                        r.kind = km::Kind::Word, r.ask = h.text;
                        std::transform(r.ask.begin(), r.ask.end(), r.ask.begin(), [](unsigned char c) { return char(std::toupper(c)); });
                    }
                    else if (!ini && h.key && (h.how == mk::How::ScriptKey || h.how == mk::How::PadDigit))
                        r.kind = km::Kind::Key, r.ask = platform::keyNameOf(mk::sameKey(h.key), name);
                    else if (h.key && h.how == mk::How::LuaKey)
                        r.kind = km::Kind::Lua, r.ask = platform::keyNameOf(mk::sameKey(h.key), name), r.file.clear();
                    else
                        continue;
                    if (std::find(out.begin(), out.end(), r) == out.end())
                        out.push_back(r);
                }
            });
            return out;
        }

        // one line of the section: the rules of every script of the mod that asks for this key (a change goes to all of them)
        struct Row
        {
            std::vector<km::Rule> rules;
            bool word = false, mine = false;
            const std::string &ask() const { return rules.front().ask; }
            const std::string &target() const { return rules.front().target; }
        };
        std::vector<Row> keyRowsOf(const std::string &folder, const fs::path &dir, const km::Doc &doc)
        {
            std::vector<km::Rule> rules = askedKeys(folder, dir);
            for (km::Rule &r : rules)
                r.target = r.kind == km::Kind::Word ? std::string() : r.ask; // as the mod has it
            for (const km::Rule &changed : doc.rules)
                if (changed.mod == folder)
                {
                    const auto at = std::find(rules.begin(), rules.end(), changed);
                    if (at == rules.end())
                        rules.push_back(changed);
                    else
                        at->target = changed.target;
                }
            std::vector<Row> rows;
            for (const km::Rule &r : rules)
            {
                const bool word = r.kind == km::Kind::Word;
                auto at = std::find_if(rows.begin(), rows.end(), [&](const Row &o) { return o.word == word && o.ask() == r.ask && o.target() == r.target; });
                if (at == rows.end())
                    at = rows.insert(rows.end(), {{}, word});
                at->rules.push_back(r);
                at->mine = at->mine || km::findRule(doc, r.mod, r.file, r.kind, r.ask);
            }
            return rows;
        }

        // the port's own keys (a script never sees them) and what the game's controls use now
        const char *const kPortKeyNames[] = {TR_NOOP("Settings menu"), TR_NOOP("Trainer menu"), TR_NOOP("Map"), TR_NOOP("Quick save"), TR_NOOP("Quick load"),
                                             TR_NOOP("Screenshot"), TR_NOOP("Bug capture"), TR_NOOP("Record video"), TR_NOOP("Report a problem"),
                                             TR_NOOP("Debug overlay"), TR_NOOP("Performance log (CSV)")};
        int gameSetting(App &app, const std::string &setting, int def)
        {
            for (const auto &[k, v] : app.gameIni())
                if (k == setting)
                    return std::atoi(v.c_str());
            return def;
        }
        // "F5 is taken: Trainer menu"; "" when a mod can have the key
        std::string takenBy(App &app, int key)
        {
            (void)kPortKeyNames;
            namespace tk = core::toolkeys;
            bool legacy = false;
            const tk::Setup setup = tk::setupFromIni(app.gameIni(&legacy), legacy);
            char name[16];
            for (const tk::Reserved &r : tk::reservedKeysFrom([&app](const char *setting, int def) { return gameSetting(app, setting, def); }, setup.mode, setup.key, true))
                if (!r.control && r.key == key)
                    return trf("{0} is taken: {1}", {platform::keyNameOf(key, name), tr(r.what)});
            return {};
        }
        // what else reacts to the key: controls of the game, scripts of other mods that are on
        std::string alsoUsed(App &app, const Json &list, const std::string &folder, const km::Doc &doc, int key)
        {
            std::vector<std::string> who;
            auto add = [&](const std::string &w) {
                if (std::find(who.begin(), who.end(), w) == who.end())
                    who.push_back(w);
            };
            const bool ps2Layout = gameSetting(app, "controls.keymap", 0) == 1;
            for (int i = 0; i < core::controlkeys::kControlCount; ++i)
            {
                const core::controlkeys::ControlBinding &b = core::controlkeys::kControlBindings[i];
                if (key == (ps2Layout ? core::controlkeys::legacyKeyOf(i) : gameSetting(app, std::string("controls.k_") + b.id, b.def)))
                    add(tr(b.label));
            }
            for (size_t i = 0; i < list.size(); ++i)
            {
                const Json &o = list[i];
                const std::string name = o["name"].str(), path = o["path"].str();
                bool scripts = o["wants_script"].boolean();
                for (size_t k = 0; k < o["kinds"].size(); ++k)
                    scripts = scripts || o["kinds"][k].str() == "script";
                if (name == folder || path.empty() || !scripts || !o["enabled"].boolean())
                    continue;
                for (const Row &r : keyRowsOf(name, sa_util::pathOf(path), doc))
                    if (core::modkeys::keyFromName(r.target()) == key)
                        add(o["title"].str().empty() ? name : o["title"].str());
            }
            return sa_util::join(who, ", ");
        }

        // ---- the key cap ----
        struct Waiting
        {
            std::string row; // which cap waits ("": none)
            km::KeyCapture keys;
            std::string note;               // why the last key was not taken
            bool pad = false;               // the pad's buttons are open under the row
            std::vector<std::string> held;  // the ones chosen there
            uint64_t frame = 0;             // drawn last: another page ends the waiting
        } g_wait;

        // a key as it looks on a keyboard: a raised top on a darker edge, sinking when pressed
        bool keyCap(const char *idLabel, Rect r, const std::string &text, Color ink, bool waiting, bool enabled, bool flat = false)
        {
            const ui::Interaction in = flat ? ui::Interaction() : ui::interact(ui::id(idLabel), r, true, enabled);
            const float edge = flat ? 0.0f : px(3), hover = in.w ? in.w->hover : 0.0f, press = in.w ? in.w->press : 0.0f, radius = px(7);
            render::pushOpacity(enabled || flat ? 1.0f : 0.5f);
            if (!flat)
            {
                rect(r, theme::kSurfaceTop, radius);
                rect(r, theme::shade(0.45f), radius);
            }
            const Rect top{r.x, r.y + press * px(2), r.w, r.h - edge};
            const float pulse = 0.55f + 0.45f * (ui::state.motion > 0 ? float(0.5 + 0.5 * std::sin(ui::state.time * 4.0)) : 1.0f);
            rectEx(top, mix(theme::kSurfaceTop, theme::kText, 0.05f + 0.06f * hover), theme::kSurfaceHi, radius,
                   waiting ? withAlpha(theme::kPink, pulse) : theme::ink(0.12f + 0.10f * hover), waiting ? px(1.5f) : ui::hairline());
            if (waiting && ui::state.motion > 0)
                ui::keepAnimating();
            if (in.w && in.w->focus > 0.01f)
                outline({r.x - px(3), r.y - px(3), r.w + px(6), r.h + px(6)}, withAlpha(theme::kPink, 0.85f * in.w->focus), px(2), radius + px(3));
            ui::label(kFontSemibold, px(theme::smallText()), top.inset(px(6), 0), ink, text, ui::Align::Centre);
            render::popOpacity();
            return in.clicked && enabled;
        }
        float keyCapWidth(const std::string &text) { return std::max(px(theme::tap(36)), std::ceil(measure(kFontSemibold, px(theme::smallText()), text)) + px(22)); }

        // one short line under a row, with a small mark
        float noteLine(Rect r, float y, Color c, char32_t icon, const std::string &text)
        {
            drawIcon(kFontIcons, px(11), r.x + px(6), y + px(8.5f), c, icon);
            return ui::paragraph(kFontBody, px(theme::smallText() - 1), {r.x + px(17), y, r.w - px(17), 0}, theme::kDim, text, 1.3f) + px(2);
        }
    } // namespace

    float keysSection(App &app, Rect r, float y, const Json &list, const Json &m, const std::string &readme)
    {
        namespace mk = core::modkeys;
        const std::string folder = m["name"].str();
        const fs::path dir = sa_util::pathOf(m["path"].str()), path = app.build / "modkeys.ini";
        const km::Doc doc = docOf(path);
        const std::vector<Row> rows = keyRowsOf(folder, dir, doc);
        // what the mod says its keys do (mod.ini `keys = F7:Open the menu`)
        std::error_code ec;
        std::vector<mk::Hit> named = fs::is_regular_file(dir / "mod.ini", ec) ? mk::scanDeclared(sa_util::readFile(dir / "mod.ini"), mk::keyFromName) : std::vector<mk::Hit>();
        if (rows.empty() && named.empty())
            return y;
        const float capH = px(theme::tap(30)), small = px(theme::smallText());
        const bool touch = launcher::caps().touchFirst;
        char keyName[16];

        // what is written when a key is chosen: the mod's own key again is no change
        auto store = [&](const Row &row, const std::string &target) {
            std::string text = sa_util::readFile(path);
            for (km::Rule rule : row.rules)
            {
                rule.target = target;
                text = target.empty() || (!row.word && target == rule.ask) ? km::withoutRule(text, rule) : km::withRule(text, rule);
            }
            saveText(path, text);
            g_wait = Waiting();
        };

        if (g_wait.frame + 2 < ui::state.frame)
            g_wait = Waiting();
        const int changed = int(std::count_if(rows.begin(), rows.end(), [](const Row &row) { return row.mine; }));
        const float headH = px(changed > 1 ? theme::tap(28) : 26);
        ui::label(kFontSemibold, small, {r.x, y - px(2), r.w, headH}, theme::kText, tr("Keys"));
        if (changed > 1)
        {
            const std::string all = tr("Reset all");
            const float w = ui::buttonWidth(all, 0, small);
            if (ui::button(all, {r.right() - w + px(18), y - px(2), w, headH}, ButtonStyle::Ghost, 0, !app.busy(), small))
                saveText(path, km::withoutMod(sa_util::readFile(path), folder));
        }
        y += headH;

        for (size_t i = 0; i < rows.size(); ++i)
        {
            const Row &row = rows[i];
            const std::string id = folder + "|" + (row.word ? "w|" : "k|") + row.ask() + "|" + row.target();
            const bool waiting = g_wait.row == id;
            const int ask = row.word ? 0 : mk::keyFromName(row.ask());
            std::string what;
            for (mk::Hit &h : named)
                if (ask && mk::sameKey(h.key) == ask)
                    what = h.text, h.key = -1; // said here
            if (what.empty())
                what = launcher::modabout::shortened(km::mentionIn(readme, row.ask()), 70);
            if (what.empty())
                what = row.word ? trf("Type {0}", {row.ask()}) : trf("Key {0}", {row.ask()});

            ui::pushId(int(i));
            const std::string cap = waiting ? (touch ? tr("Choose buttons") : tr("Press a key")) : row.target().empty() ? tr("Choose a key") : km::targetLabel(row.target());
            const float w = std::min(keyCapWidth(cap), r.w * 0.6f), icon = px(theme::tap(28));
            const bool side = row.mine || (waiting && !touch); // one small button left of the cap
            const float textW = r.w - w - (side ? icon + px(2) : 0.0f) - px(10);
            const float textH = ui::paragraphHeight(kFontBody, small, textW, what, 1.3f), rowH = std::max(capH, textH);
            ui::paragraph(kFontBody, small, {r.x, y + (rowH - textH) * 0.5f, textW, 0}, theme::kText, what, 1.3f);
            const Rect capR{r.right() - w, y + (rowH - capH) * 0.5f, w, capH};
            const Rect sideR{capR.x - icon - px(2), y + (rowH - icon) * 0.5f, icon, icon};
            const bool pressed = keyCap("#cap", capR, cap, waiting ? theme::kPink : row.mine ? theme::kTeal : theme::kText, waiting, !app.busy());
            if (waiting && !touch)
            {
                if (ui::iconButton("#pad", theme::icon::kGame, sideR, tr("Controller buttons"), true, px(15)))
                    g_wait.pad = !g_wait.pad, g_wait.held.clear();
            }
            else if (row.mine && ui::iconButton("#reset", theme::icon::kUndo, sideR, row.word ? tr("Reset") : trf("Back to {0}", {row.ask()}), !app.busy(), px(14)))
                store(row, std::string());
            const float top = y;
            y += rowH + px(2);

            if (waiting)
            {
                g_wait.frame = ui::state.frame;
                if (!g_wait.note.empty())
                    y += noteLine(r, y, theme::kAmber, theme::icon::kWarning, g_wait.note);
                bool use = false;
                if (g_wait.pad || touch)
                { // the buttons held together, pressed one by one
                    float x = r.x;
                    y += px(4);
                    for (const std::string &b : km::padButtonNames())
                    {
                        const std::string text = km::targetLabel("pad:" + b);
                        const auto at = std::find(g_wait.held.begin(), g_wait.held.end(), b);
                        const bool on = at != g_wait.held.end();
                        const float bw = keyCapWidth(text);
                        if (x > r.x && x + bw > r.right())
                            x = r.x, y += capH + px(6);
                        if (keyCap(("#" + b).c_str(), {x, y, bw, capH}, text, on ? theme::kPink : theme::kText, false, true))
                        {
                            if (on)
                                g_wait.held.erase(at);
                            else
                                g_wait.held.push_back(b);
                        }
                        x += bw + px(6);
                    }
                    y += capH + px(8);
                    use = ui::button(tr("Use these buttons"), {r.x, y, r.w, px(theme::tap(32))}, ButtonStyle::Secondary, theme::icon::kCheck, !g_wait.held.empty());
                    y += px(theme::tap(32)) + px(4);
                }
                // the keyboard: everything goes to the cap while it waits
                std::vector<int> keys;
                for (int vk : ui::grabKeys())
                    if (const int k = mk::sameKey(core::vk::toKey(uint32_t(vk))))
                        keys.push_back(k);
                const bool held = std::any_of(std::begin(platform::input.keyDown), std::end(platform::input.keyDown), [](bool d) { return d; });
                const km::KeyCapture::Step step = g_wait.keys.frame(keys, platform::KEY_ESCAPE, 0, held);
                const bool elsewhere = !touch && platform::input.pressed[platform::kMouseLeft] && !ui::mouseOver({r.x, top, r.w, y - top});
                if (use)
                    store(row, km::padTarget(g_wait.held));
                else if (step == km::KeyCapture::Step::Key)
                {
                    if (const std::string why = takenBy(app, g_wait.keys.key); !why.empty())
                        g_wait.note = why;
                    else
                        store(row, platform::keyNameOf(g_wait.keys.key, keyName));
                }
                else if (pressed || elsewhere || step == km::KeyCapture::Step::Cancelled)
                    g_wait = Waiting();
            }
            else
            {
                if (pressed)
                {
                    g_wait = Waiting();
                    g_wait.row = id, g_wait.frame = ui::state.frame;
                    ui::grabKeys();
                }
                const int key = km::isPadTarget(row.target()) || row.target().empty() ? 0 : mk::keyFromName(row.target());
                if (const std::string why = key ? takenBy(app, key) : std::string(); !why.empty())
                    y += noteLine(r, y, theme::kAmber, theme::icon::kWarning, why);
                else if (const std::string who = key ? alsoUsed(app, list, folder, doc, key) : std::string(); !who.empty())
                    y += noteLine(r, y, theme::kFaint, theme::icon::kInfo, trf("Also: {0}", {who}));
            }
            ui::popId();
            y += px(6);
        }
        // keys the mod names and no script asks for: said, not changed here
        for (const mk::Hit &h : named)
            if (h.key >= 0)
            {
                const std::string key = h.key ? platform::keyNameOf(h.key, keyName) : std::string();
                const float w = key.empty() ? 0.0f : keyCapWidth(key), textH = ui::paragraphHeight(kFontBody, small, r.w - w - px(10), h.text, 1.3f), rowH = std::max(capH, textH);
                ui::paragraph(kFontBody, small, {r.x, y + (rowH - textH) * 0.5f, r.w - w - px(10), 0}, theme::kText, h.text, 1.3f);
                if (!key.empty())
                    keyCap("", {r.right() - w, y + (rowH - capH) * 0.5f, w, capH}, key, theme::kDim, false, true, true);
                y += rowH + px(8);
            }
        return y + px(8);
    }
}
