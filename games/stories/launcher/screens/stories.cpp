// The GTA Stories tab's Home: both cities at once (docs/STORIES.md), Liberty City Stories in front and Vice City Stories behind it as
// the city across the sea. It says where each city stands (its disc, its build) and does what is still needed right here: the missing
// disc is chosen, "Build and play" builds each city that needs it, one after the other, then Play starts both.
#include "../stories_part.h"

#include "model/tasks_internal.h"
#include "platform/platform.h"
#include "screens/shell.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace screens
{
    using namespace render;
    using core::mix;
    using core::withAlpha;
    using ui::ButtonStyle;

    namespace
    {
        // where one city stands
        struct City
        {
            const core::Title *title;
            bool disc = false, built = false, current = false, checking = false;
            std::string discText, buildText;
        };

        City cityOf(App &app, const core::Title &title)
        {
            const stories::Part &part = stories::part();
            City c{&title};
            const bool front = app.gameId == title.id;
            const launcher::Json &report = front ? app.doctor : part.vice;
            c.disc = !app.knownDisc(title).empty();
            c.checking = front ? !app.doctorDone || app.doctorCached : !part.viceDone;
            c.built = report["build"]["built"].boolean();
            c.current = report["build"]["current"].boolean();
            c.discText = c.disc ? tr("Verified") : tr("Not chosen yet");
            c.buildText = !report.isObject() ? (c.checking ? tr("Checking") : tr("Couldn't check"))
                          : c.current        ? tr("Built, up to date")
                          : c.built          ? tr("Needs an update")
                                             : tr("Not built yet");
            return c;
        }

        ui::Status cityStatus(const City &c)
        {
            if (c.checking && !c.built)
                return ui::Status::Checking;
            if (!c.disc)
                return ui::Status::Missing;
            return c.current ? ui::Status::Good : c.built ? ui::Status::Warning : ui::Status::Missing;
        }

        // a glass card with a mark, a name and two lines; true when clicked
        bool markCard(const std::string &id, Rect r, std::string_view name, const std::string &line, const std::string &under, bool enabled,
                       const std::function<void(Rect, float)> &mark)
        {
            const ui::Interaction in = ui::interact(ui::id(id), r, enabled);
            const Rect box = glassPanel(r, in.w->hover, 0.80f, 0.72f);
            mark(box, in.w->hover);
            const float x = box.x + px(52), w = box.w - px(66);
            ui::label(kFontSemibold, px(theme::bodyText()), {x, box.y + px(16), w, px(28)}, theme::kText, name);
            ui::label(kFontBody, px(theme::smallText()), {x, box.y + px(42), w, px(20)}, theme::kDim, line);
            ui::label(kFontBody, px(theme::smallText()), {x, box.y + px(62), w, px(20)}, theme::kDim, under);
            if (in.w->focus > 0.01f)
                outline(box.inset(-px(3)), withAlpha(theme::kPink, in.w->focus), px(2), px(theme::kRadius + 3));
            return in.clicked;
        }

        void chooseDiscOf(const core::Title &title)
        {
            shell.pending = [&title] {
                std::filesystem::path picked;
                if (platform::openFileDialog(picked, trf("Choose your {0} disc (PS2, USA, {1})", {title.discName, title.version}).c_str(),
                                             {{tr("PS2 disc image (*.iso, *.chd)").c_str(), "*.iso;*.chd"}, {tr("All files").c_str(), "*"}}))
                    shell.app->chooseDisc(picked); // the part takes the other city's (Part::takeDisc)
            };
        }

        bool cityCard(const City &c, Rect r)
        {
            return markCard(std::string("#city-") + c.title->id, r, c.title->title, tr("Disc") + "  \xC2\xB7  " + c.discText,
                             tr("Game") + "  \xC2\xB7  " + c.buildText, !c.disc, [&](Rect box, float hover) {
                                 ui::statusBadge(ui::id(std::string("#badge-") + c.title->id), box.x + px(30), box.y + px(30), px(11), cityStatus(c));
                                 if (!c.disc)
                                     drawIcon(kFontIcons, px(13), box.right() - px(24), box.y + px(30), withAlpha(theme::kPink, 0.6f + 0.4f * hover),
                                              theme::icon::kFolder);
                             });
        }

        std::string packsLine(bool viceDisc)
        {
            const launcher::Json &r = stories::part().packs;
            if (!viceDisc)
                return tr("Made from your Vice City Stories disc");
            if (r["failed"].size())
                return trf("{0} couldn't be made", {std::to_string(r["failed"].size())});
            if (const size_t ready = r["built"].size() + r["current"].size())
                return trf("{0} ready", {std::to_string(ready)});
            return tr("Vic's swimming, Vice City's cars");
        }
    }
}

namespace stories
{
    using namespace screens;
    using namespace render;

    // the packs being made before Play, in the place of the button (a title's Home and the tab)
    bool Part::drawPlay(App &app, Rect big, std::string &below)
    {
        if (m_playAfter < 0)
            return false;
        ui::spinner(big.x + px(14), big.cy(), px(9), theme::kPink, px(2.5f));
        std::string what = tr("Getting the packs ready");
        if (const launcher::Task *t = app.task.get(); t && t->total > 0)
            what += "  \xC2\xB7  " + trf("{0} of {1}", {std::to_string(std::min(t->done + 1, t->total)), std::to_string(t->total)});
        ui::label(kFontSemibold, px(16), {big.x + px(36), big.y, px(520), big.h}, theme::kText, what);
        below = tr("They are made from your own discs, once. The game starts right after.");
        ui::wakeAt(ui::state.wall + 0.25); // the spinner
        return true;
    }

    void Part::drawTab(App &app, Rect r)
    {
        const double since = shell.mode == Mode::Home ? shell.modeSince : ui::state.time;
        const float side = std::max(px(56), r.w * 0.07f), left = r.x + side;
        const float colW = std::min(px(540), r.w * 0.50f), optW = std::min(colW, px(420));
        const bool low = r.h < px(700);
        float y = r.y + std::max(px(low ? 18 : 28), r.h * (low ? 0.03f : 0.09f));

        City lcs = cityOf(app, core::kTitles[0]), vcs = cityOf(app, core::kTitles[1]);
        // the tab's states without discs or builds, for screenshots: --demo ready | storiesnone | storieslcs | storiesdiscs
        const std::string &demo = shell.options.demo;
        const bool ready = demo == "ready", canned = ready || demo.rfind("stories", 0) == 0;
        if (canned)
            for (City *c : {&lcs, &vcs})
            {
                c->disc = ready || demo == "storiesdiscs" || (demo == "storieslcs" && c == &lcs);
                c->built = c->current = ready;
                c->checking = false;
                c->discText = c->disc ? tr("Verified") : tr("Not chosen yet");
                c->buildText = ready ? tr("Built, up to date") : tr("Not built yet");
            }

        // the mark, the name beside it
        pushReveal(since, 0);
        const float logo = px(78);
        shadow({left, y + px(8), logo, logo}, theme::shade(0.5f), px(16), px(16));
        storiesLogo({left, y, logo, logo});
        const float tx = left + logo + px(22);
        ui::eyebrow(tx, y + px(4), theme::kPink, tr("BOTH CITIES  \xC2\xB7  EXPERIMENTAL"));
        {
            const float size = fontFound(kFontBrand) ? px(58) : px(50);
            const FontMetrics m = metrics(kFontBrand, size);
            const float base = y + px(24) + m.ascent;
            shadow({tx, y + px(24) + m.ascent * 0.35f, measure(kFontBrand, size, tab()), m.ascent * 0.6f}, core::withAlpha(theme::kPink, 0.16f), px(26), px(10));
            drawText(kFontBrand, size, tx - px(2), base, theme::kText, tab());
            y = std::max(y + logo, base + m.descent) + px(14);
        }
        popReveal();

        auto small = [&](const std::string &text, Color color, float gap) {
            y += ui::paragraph(kFontBody, px(theme::smallText()), {left, y, colW, 0}, color, text) + px(gap);
        };
        pushReveal(since, 1);
        y += ui::paragraph(kFontBody, px(low ? 14 : 16), {left, y, colW, 0}, theme::kDim,
                           tr("You start in Liberty City, and Vice City lies across the sea, east of Portland. Take the bridge or a boat. Missions in "
                              "Vice City go on from your own Vice City save; without one you can still roam it freely.")) +
             px(14);
        bool changed = false;
        int hero = settings.hero == "city" ? 2 : settings.hero == "toni" ? 1 : 0;
        if (ui::segmented("#stories-hero", {left, y, optW, px(36)}, {"Vic", "Toni", tr("Each city's own")}, hero))
            changed = true, settings.hero = hero == 2 ? "city" : hero ? "toni" : "vic";
        y += px(44);
        small(hero == 2 ? tr("Toni in Liberty City, Vic in Vice City.") : tr("You play as him in both cities. Cutscenes keep each city's own hero."), theme::kFaint, 12);
        int border = settings.missionBorder == "block" ? 1 : 0;
        if (ui::segmented("#stories-border", {left, y, optW, px(36)}, {tr("Leaving fails the mission"), tr("Border closed in missions")}, border))
            changed = true, settings.missionBorder = border ? "block" : "fail";
        y += px(50);
        Rect opt{left, y, optW, 0};
        if (optionRow(opt, y, "#stories-save-sync", tr("Save Vice City to its own card"), settings.saveSync,
                      settings.saveSync ? tr("Your Vice City card is backed up first.") : tr("Your Vice City saves stay as they are.")))
            changed = true;
        if (oneProgramAvailable(app) && !app.gameRunning)
            if (optionRow(opt, y, "#stories-one-program", tr("One window for both (experimental)"), settings.oneProgram, tr("No change of window at the border.")))
                changed = true;
        if (changed)
            app.saveSettings();
        y += px(8);
        popReveal();

        // the one thing to do next
        pushReveal(since, 2);
        const Rect big{left, y, px(232), px(56)};
        const float heroSize = fontFound(kFontBrand) ? px(31) : px(18);
        auto fit = [&](std::string_view label, char32_t icon) {
            return Rect{big.x, big.y, std::max(big.w, ui::buttonWidth(label, icon, heroSize, kFontBrand) + px(12)), big.h};
        };
        const bool enter = platform::input.key(platform::kKeyEnter) && !ui::state.focusVisible && ui::inputAllowed();
        auto bigButton = [&](const std::string &label, char32_t icon, bool enabled = true) {
            return ui::button(label, fit(label, icon), ButtonStyle::Primary, icon, enabled, heroSize, kFontBrand) || (enter && enabled);
        };
        std::string below;
        Color belowColor = theme::kDim;
        const bool checking = !canned && ((lcs.checking && !lcs.built) || (vcs.checking && !vcs.built) || app.doctorRunning || viceChecking);
        if (app.gameRunning)
        {
            const Rect line{big.x, big.y, px(320), big.h};
            rectEx(line, core::withAlpha(theme::kPink, 0.12f), core::withAlpha(theme::kPink, 0.08f), px(14), core::withAlpha(theme::kPink, 0.35f), ui::hairline());
            circle(line.x + px(28), line.cy(), px(5), theme::kPink);
            ui::label(kFontSemibold, px(17), {line.x + px(48), line.y, px(270), line.h}, theme::kText,
                      trf("Playing  \xC2\xB7  {0}", {duration(ui::state.wall - app.gameStart)}));
            stopGameButton(app, line);
            below = tr("Vice City shows up on the horizon after about a minute.");
            ui::wakeAt(std::floor(ui::state.wall) + 1.0);
        }
        else if (drawPlay(app, big, below))
            ;
        else if (building() || checking)
        {
            ui::spinner(big.x + px(14), big.cy(), px(9), building() ? theme::kPink : theme::kDim, px(2.5f));
            ui::label(kFontSemibold, px(16), {big.x + px(36), big.y, px(420), big.h}, theme::kDim, building() ? tr("Starting the next build") : tr("Checking both cities"));
            ui::wakeAt(ui::state.wall + 0.25);
        }
        else if (!canned && app.doctorFailed())
        {
            if (bigButton(tr("Check again"), theme::icon::kRefresh))
                app.refresh();
            below = tr("The check didn't finish. Try again.");
            belowColor = theme::kRed;
        }
        else if (!canned && cpuUnsupported(app))
        {
            ui::label(kFontSemibold, px(16), {big.x, big.y, px(480), big.h}, theme::kRed, tr("This PC's processor is too old"));
            below = tr("The game needs a processor with AVX2.");
            belowColor = theme::kRed;
        }
        else if (!lcs.disc || !vcs.disc)
        {
            const City &need = !lcs.disc ? lcs : vcs;
            if (bigButton(trf("Choose the {0} disc", {!lcs.disc ? "Liberty City" : "Vice City"}), theme::icon::kFolder) && !canned)
                chooseDiscOf(*need.title);
            below = tr("You need both discs. You can also drop an .iso on this window.");
        }
        else if (lcs.current && vcs.current)
        {
            if (bigButton(tr("Play"), theme::icon::kPlay) && !canned)
                play(app);
            below = packsNote.empty() ? tr("Two games run at once, so a strong computer helps.") : packsNote;
            if (!packsNote.empty())
                belowColor = theme::kAmber;
        }
        else
        {
            // both built, one of them out of date: Play stays the big button
            const bool first = !lcs.built || !vcs.built;
            const std::string mainL = first ? tr("Build and play") : tr("Play"), sideL = first ? tr("Build only") : tr("Update the build");
            const char32_t icon = first ? theme::icon::kRepair : theme::icon::kPlay;
            if (bigButton(mainL, icon, !app.busy()) && !canned)
            {
                if (first)
                    startBuild(app, true);
                else
                    play(app);
            }
            const Rect s{fit(mainL, icon).right() + px(14), big.cy() - px(20), ui::buttonWidth(sideL, theme::icon::kRepair), px(40)};
            if (ui::button(sideL, s, ButtonStyle::Secondary, theme::icon::kRepair, !app.busy()) && !canned)
                startBuild(app, false);
            below = first ? tr("Made from your discs, one city after the other. This happens once and takes a while.")
                          : tr("A newer build is ready. You can also play what you have.");
        }
        y += big.h + px(16);
        if (!below.empty())
        {
            // on a glass strip: readable over the skyline in light and dark
            const float size = px(theme::smallText());
            const float tw = std::min(colW, measure(kFontBody, size, below) + px(4)), th = ui::paragraphHeight(kFontBody, size, tw, below);
            rectEx({left - px(12), y - px(8), tw + px(24), th + px(16)}, core::withAlpha(theme::kSurface, 0.78f), core::withAlpha(theme::kSurface, 0.70f),
                   px(theme::kRadius), theme::ink(0.07f), ui::hairline());
            y += ui::paragraph(kFontBody, size, {left, y, tw, 0}, belowColor, below) + px(12);
        }
        popReveal();

        // the two cities and the packs, along the bottom; beside the column when the window is too low for it
        const float cardH = px(92), gap = px(16);
        const bool beside = r.bottom() - px(30) - cardH < y + px(8);
        const float rowW = r.right() - side - left;
        const float cw = beside ? std::min(px(330), r.right() - side - left - colW - px(40)) : (rowW - 2 * gap) / 3;
        if (cw < px(200))
            return;
        auto place = [&](int i) {
            return beside ? Rect{r.right() - side - cw, r.y + px(40) + float(i) * (cardH + gap), cw, cardH}
                          : Rect{left + float(i) * (cw + gap), r.bottom() - px(30) - cardH, cw, cardH};
        };
        for (int i = 0; i < 2; ++i)
        {
            const City &c = i ? vcs : lcs;
            pushReveal(since, 4 + i, 20);
            if (cityCard(c, place(i)) && !canned)
                chooseDiscOf(*c.title);
            popReveal();
        }
        pushReveal(since, 6, 20);
        if (markCard("#stories-packs", place(2), tr("Packs from your discs"), packsLine(vcs.disc), tr("Looked at before each Play"), true,
                      [](Rect box, float) {
                          circle(box.x + px(30), box.y + px(30), px(14), core::withAlpha(theme::kPink, 0.14f));
                          drawIcon(kFontIcons, px(14), box.x + px(30), box.y + px(30), theme::kPink, theme::icon::kList);
                      }))
            openSheet(Sheet::Mods);
        popReveal();
    }

    // Settings > Game: how the game is built
    float Part::drawSettings(App &app, Rect r)
    {
        if (!launcher::caps().runsTools)
            return 0; // nothing is built on a phone
        float y = r.y;
        divider(r, y);
        eyebrowRow(r, y, tr("BUILD TYPE"));
        struct Choice
        {
            const char *id, *opt, *title, *detail;
        };
        const Choice choices[] = {
            {"#opt-lto", "lto", TR_NOOP("Normal"), TR_NOOP("The right one for almost everyone.")},
            {"#opt-none", "none", TR_NOOP("Quick to build"), TR_NOOP("Builds faster, but the game runs a little slower.")},
            {"#opt-pgo", "pgo", TR_NOOP("Fastest game"), TR_NOOP("Takes about 30 minutes more: Vice City Stories is played once in the background to tune it.")},
        };
        for (const Choice &c : choices)
        {
            const bool now = settings.opt == c.opt || (settings.opt.empty() && c.opt == std::string_view("lto"));
            if (ui::choiceRow(c.id, {r.x - px(10), y, r.w + px(20), px(58)}, tr(c.title), tr(c.detail), now) && !now)
            {
                settings.opt = c.opt;
                app.saveSettings();
            }
            y += px(60);
        }
        para(r, y, tr("The next build uses it."), theme::kFaint);
        return y - r.y;
    }
}
