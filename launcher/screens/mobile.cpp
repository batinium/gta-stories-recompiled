// [android] The Mobile page, step by step: building the Android app on this computer and installing it on a phone over a
// cable (and, on a Mac, the iPhone / iPad app). A rail of numbered steps that turn green as they are done, one card for the
// step you are on (what it does in a sentence, where it stands, the one button that does it), Back and Next, and a "Show
// details" fold with the commands. The steps already green are skipped when the page opens; any step can be looked at again
// from the rail. It replaces "Prepare for Android" as the way in (the game pack is its step 4; the old one-page sheet is
// still there, android_pack.cpp).
//
// What each step knows comes from model/mobile_flow.cpp (the tools' real answers); this file only draws it and starts the
// tasks (model/tasks_mobile.cpp). A long task takes the window; when it is over screens.cpp opens this page again, on the
// step that started it.
//
// Adapted from gta-sa-ps2-recomp (launcher/screens/mobile.cpp, same author, GPL-3.0) to this launcher's widgets.
#include "shell.h"

#include "model/mobile_flow.h"
#include "model/os.h"
#include "model/system.h"
#include "platform/platform.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

namespace screens
{
    using namespace render;
    using core::withAlpha;
    using ui::ButtonStyle;
    namespace mob = launcher::mobile;
    using mob::tr;
    using mob::trf;

    namespace
    {
        enum Platform
        {
            kAndroid,
            kIos
        };

        struct Page
        {
            int platform = kAndroid;
            int step[2] = {-1, -1};  // -1: not chosen yet; the first step that isn't done is where it opens
            bool details = false;    // the "Show details" fold of the step shown
            bool advanced = false;   // iPhone: copying the disc over the cable
            bool discAck = false;    // iPhone: the person has read that the disc is chosen in the app
            std::string confirm;     // a question asked inside the card: "licence", "install", "provision", "disc"
            std::string wantStep;    // a fixture asked for this step (its id)
            bool advanceAfter = false; // back from a task that went well: on to the next step once this one is done
            bool opened = false;     // the page has been drawn since the sheet opened
            int counter = 0;         // ids of the small widgets of one frame
        } g;

        // ---- small drawing helpers --------------------------------------------------------------------------------
        float body() { return px(theme::kBody); }
        float small() { return px(theme::kSmall); }

        void para(Rect r, float &y, std::string_view text, Color color = theme::kDim)
        {
            y += ui::paragraph(kFontBody, body(), {r.x, y, r.w, 0}, color, text) + px(8);
        }

        void smallHeading(Rect r, float &y, std::string_view text)
        {
            y += px(6);
            ui::eyebrow(r.x, y, theme::kFaint, text);
            y += px(24);
        }

        // a box that asks for a look: green for a result that went well, amber for something to do, red for what went wrong
        void notice(Rect r, float &y, Color color, std::string_view title, std::string_view text)
        {
            const float tx = px(44), textW = r.w - tx - px(14);
            const float titleH = title.empty() ? 0 : px(24);
            const float h = px(14) + titleH + ui::paragraphHeight(kFontBody, body(), textW, text) + px(14);
            const Rect box{r.x, y, r.w, h};
            rectEx(box, withAlpha(color, 0.08f), withAlpha(color, 0.05f), px(10), withAlpha(color, 0.25f), ui::hairline());
            drawIcon(kFontIcons, px(15), box.x + px(24), box.y + px(26), color,
                     color == theme::kRed ? theme::icon::kCancel : color == theme::kTeal ? theme::icon::kCheck : theme::icon::kWarning);
            float ty = box.y + px(14);
            if (!title.empty())
            {
                ui::label(kFontSemibold, body(), {box.x + tx, ty, textW, px(22)}, theme::kText, title);
                ty += titleH;
            }
            ui::paragraph(kFontBody, body(), {box.x + tx, ty, textW, 0}, theme::kDim, text);
            y += h + px(12);
        }

        // a line: a round mark (green: fine, grey: still to do), what it is and where it stands
        void statusRow(Rect r, float &y, bool ok, std::string_view name, std::string_view detail)
        {
            const float nameW = px(130);
            ui::statusBadge(ui::id("#msr", g.counter++), r.x + px(10), y + px(12), px(9), ok ? ui::Status::Good : ui::Status::Missing);
            ui::label(kFontSemibold, small(), {r.x + px(28), y, nameW, px(24)}, theme::kText, name);
            const float x = r.x + px(28) + nameW;
            const float h = ui::paragraph(kFontBody, small(), {x, y + px(2), r.w - (x - r.x), 0}, theme::kDim, detail);
            y += std::max(px(26), h + px(6));
        }

        struct Btn
        {
            std::string label;
            ButtonStyle style;
            char32_t icon;
            bool enabled;
        };
        // buttons side by side (wrapping); the number of the one pressed, or -1
        int buttonRow(Rect r, float &y, const std::vector<Btn> &buttons, std::string_view idSuffix = {})
        {
            int pressed = -1;
            float x = r.x;
            const float h = px(36);
            for (size_t i = 0; i < buttons.size(); ++i)
            {
                const Btn &b = buttons[i];
                const float w = ui::buttonWidth(b.label, b.icon);
                if (x > r.x && x + w > r.right())
                {
                    x = r.x;
                    y += h + px(8);
                }
                const std::string shown = b.label + "##" + std::string(idSuffix) + std::to_string(i);
                if (ui::button(shown, {x, y, w, h}, b.style, b.icon, b.enabled))
                    pressed = int(i);
                x += w + px(8);
            }
            y += h + px(10);
            return pressed;
        }

        bool inlineButton(Rect r, float &y, const std::string &label, ButtonStyle style, char32_t icon, bool enabled, std::string_view id)
        {
            return buttonRow(r, y, {{label, style, icon, enabled}}, id) == 0;
        }

        // why a step can't go on (an amber note) and the button that goes where it is cleared; true when pressed
        bool blockedBy(Rect r, float &y, std::string_view why, const std::string &label, bool enabled, std::string_view id)
        {
            notice(r, y, theme::kAmber, {}, why);
            return inlineButton(r, y, label, ButtonStyle::Secondary, theme::icon::kChevronRight, enabled, id);
        }

        // ---- what a step offers: the buttons of its footer --------------------------------------------------------
        struct Act
        {
            std::string label;
            char32_t icon = 0;
            bool enabled = true;
            std::function<void()> run;
        };
        struct Footer
        {
            bool hasMain = false;
            Act main;
            std::string againLabel;   // the main action's label once the step is done ("" = it isn't offered again)
            bool keepPrimary = false; // the last step: its own action stays the primary one
            std::vector<Act> side;
        } g_footer;
        // the buttons sit under the step's first sentence (the action is never below the fold of the sheet): their place is
        // kept here and filled after the step has said what it offers; the height is last frame's (it wraps on a narrow window)
        float g_footerY = 0, g_footerH = 0;

        void offer(std::string label, std::string again, char32_t icon, bool enabled, std::function<void()> run)
        {
            g_footer.hasMain = true;
            g_footer.main = {std::move(label), icon, enabled, std::move(run)};
            g_footer.againLabel = std::move(again);
        }
        void offerSide(std::string label, char32_t icon, bool enabled, std::function<void()> run)
        {
            g_footer.side.push_back({std::move(label), icon, enabled, std::move(run)});
        }

        struct Ctx
        {
            launcher::App &app;
            Rect body;
            float y = 0;
            bool free = true;
            int platform = kAndroid, step = 0;
            const mob::Wizard *wiz = nullptr;
            bool done() const { return wiz->steps[size_t(step)].done; }
            Rect r() const { return {body.x, y, body.w, 0}; }
            const mob::WStep &ws() const { return wiz->steps[size_t(step)]; }
        };

        void cardText(Ctx &c, std::string_view text, Color color = theme::kDim) { para(c.r(), c.y, text, color); }

        void go(Ctx &c, int step)
        {
            g.step[c.platform] = std::clamp(step, 0, int(c.wiz->steps.size()) - 1);
            g.confirm.clear();
            g.details = g.advanced = false;
        }

        // starts something from the page: when its long task is over the page is opened again here
        void run(launcher::App &app, const std::function<void()> &start)
        {
            start();
            if (app.busy())
                app.mobileReturn = true;
        }

        // the card's top: where you are, what the step is, and what it does in a sentence
        void stepHeader(Ctx &c, std::string_view sentence)
        {
            ui::eyebrow(c.body.x, c.y, theme::kPink, trf("STEP {0} OF {1}", {std::to_string(c.step + 1), std::to_string(c.wiz->steps.size())}));
            c.y += px(20);
            ui::label(kFontSemibold, px(21), {c.body.x, c.y, c.body.w - px(40), px(30)}, theme::kText, c.ws().title);
            c.y += px(34);
            if (!c.app.mobileNote.empty())
                notice(c.r(), c.y, theme::kTeal, {}, c.app.mobileNote);
            c.y += ui::paragraph(kFontBody, body(), {c.body.x, c.y, c.body.w, 0}, theme::kDim, sentence) + px(12);
            g_footerY = c.y;
            c.y += (g_footerH > 0 ? g_footerH : px(48)) + px(6);
        }

        // the fold under every step: the commands it runs and where the logs are
        void detailsFold(Ctx &c, const std::vector<std::string> &commands)
        {
            const std::string label = g.details ? tr("Hide details") : tr("Show details");
            const char32_t icon = g.details ? theme::icon::kChevronDown : theme::icon::kChevronRight;
            if (ui::button(label + "##wdetails", {c.body.x, c.y, ui::buttonWidth(label, icon), px(34)}, ButtonStyle::Ghost, icon))
                g.details = !g.details;
            c.y += px(42);
            if (!g.details)
                return;
            ui::label(kFontSemibold, small(), {c.body.x, c.y, c.body.w, px(20)}, theme::kFaint, tr("It runs"));
            c.y += px(22);
            for (const std::string &cmd : commands)
            {
                const float h = ui::paragraphHeight(kFontMono, small(), c.body.w - px(24), cmd) + px(14);
                rect({c.body.x, c.y, c.body.w, h}, theme::kLogFill, px(8));
                ui::paragraph(kFontMono, small(), {c.body.x + px(12), c.y + px(7), c.body.w - px(24), 0}, theme::kDim, cmd);
                c.y += h + px(6);
            }
            cardText(c, tr("Each task keeps its output in a log: Help > Logs has them, and Make a report packs them for help."), theme::kFaint);
        }

        // ---- the rail ---------------------------------------------------------------------------------------------
        // numbered circles on a line that fills in green; the step shown has a pink ring and its name on a pink plate
        int drawRail(Rect r, const mob::Wizard &w, int platform, int shown)
        {
            const int n = int(w.steps.size());
            const float slot = r.w / float(n);
            const float cy = r.y + px(14), radius = px(12);
            int done = 0;
            while (done < n && w.steps[size_t(done)].done)
                ++done;
            for (int i = 0; i + 1 < n; ++i)
            {
                const float a = r.x + slot * (float(i) + 0.5f) + radius + px(4), b = r.x + slot * (float(i) + 1.5f) - radius - px(4);
                rect({a, cy - px(1), b - a, px(2)}, i + 1 < done ? withAlpha(theme::kTeal, 0.8f) : theme::ink(0.10f), px(1));
            }
            int clicked = -1;
            for (int i = 0; i < n; ++i)
            {
                const mob::WStep &s = w.steps[size_t(i)];
                const float cx = r.x + slot * (float(i) + 0.5f);
                const Rect hit{r.x + slot * float(i), r.y - px(4), slot, px(58)};
                const ui::Interaction in = ui::interact(ui::id("#mrail", platform * 10 + i), hit, true);
                if (in.clicked)
                    clicked = i;
                const bool current = i == shown, next = i == w.first && !current && !s.done;
                ui::statusBadge(ui::id("#mbadge", platform * 10 + i), cx, cy, radius, s.done ? ui::Status::Good : ui::Status::Missing, i + 1);
                if (current)
                    arc(cx, cy, radius + px(3), px(2), 0, 2 * core::kPi, theme::kPink);
                else if (next)
                    arc(cx, cy, radius + px(3), px(1.5f), 0, 2 * core::kPi, withAlpha(theme::kPink, 0.55f));
                const float size = px(11.5f), plateW = std::min(slot - px(2), measure(kFontSemibold, size, s.title) + px(12));
                if (current)
                    rect({cx - plateW * 0.5f, cy + px(21), plateW, px(20)}, theme::kPink, px(10));
                ui::label(current ? kFontSemibold : kFontBody, size, {cx - slot * 0.5f + px(1), cy + px(21), slot - px(2), px(20)},
                          current ? theme::kOnPink : in.w->hover > 0.01f ? theme::kText : (s.done || next) ? theme::kDim : theme::kFaint,
                          s.title, ui::Align::Centre);
                ui::tooltip(ui::id("#mrailtip", platform * 10 + i), hit, s.detail);
                if (in.w->focus > 0.01f)
                    outline(hit.inset(-px(2), 0), withAlpha(theme::kText, in.w->focus), px(2), px(6));
            }
            return clicked;
        }

        // ---- the footer: Back, then the step's buttons, the one to press first ---------------------------------------
        void drawFooter(Ctx &c, bool last)
        {
            std::vector<Btn> row;
            std::vector<std::function<void()>> runs;
            auto push = [&](const std::string &label, ButtonStyle style, char32_t icon, bool enabled, std::function<void()> fn) {
                row.push_back({label, style, icon, enabled});
                runs.push_back(std::move(fn));
            };
            const bool done = c.done();
            if (c.step > 0)
                push(tr("Back"), ButtonStyle::Ghost, theme::icon::kBack, true, [&c] { go(c, c.step - 1); });
            if (done && !last)
                push(tr("Next"), ButtonStyle::Primary, theme::icon::kChevronRight, true, [&c] { go(c, c.step + 1); });
            if (g_footer.hasMain)
            {
                if (!done || g_footer.keepPrimary)
                    push(g_footer.main.label, ButtonStyle::Primary, g_footer.main.icon, g_footer.main.enabled, g_footer.main.run);
                else if (!g_footer.againLabel.empty())
                    push(g_footer.againLabel, ButtonStyle::Secondary, g_footer.main.icon, g_footer.main.enabled, g_footer.main.run);
            }
            for (const Act &a : g_footer.side)
                push(a.label, ButtonStyle::Secondary, a.icon, a.enabled, a.run);
            if (!done && !last)
                push(tr("Next"), ButtonStyle::Ghost, theme::icon::kChevronRight, true, [&c] { go(c, c.step + 1); });
            float y = g_footerY;
            const int pressed = buttonRow({c.body.x, y, c.body.w, 0}, y, row, "foot");
            const float h = y - g_footerY;
            if (std::abs(h - g_footerH) > 0.5f)
            {
                g_footerH = h;
                ui::keepAnimating();
            }
            rect({c.body.x, y - px(4), c.body.w, 1}, theme::ink(0.05f));
            if (pressed >= 0 && runs[size_t(pressed)])
                runs[size_t(pressed)]();
        }

        // ---- the USB debugging walk-through ------------------------------------------------------------------------
        std::vector<std::string> usbSteps()
        {
            return {tr("1. On the phone open Settings > About phone and tap Build number seven times. A message says you are a developer."),
                    tr("2. Go back to Settings > System > Developer options and turn on USB debugging."),
                    tr("3. Connect the phone to this computer with a data cable (some cables only charge). If the phone asks "
                       "how to use the USB connection, choose File transfer."),
                    tr("4. The phone asks 'Allow USB debugging?'. Tick Always allow and tap Allow. If you don't see the question, "
                       "unplug the cable and plug it in again."),
                    tr("5. Choose Look again. No cable? Wireless debugging works too (Developer options > Wireless debugging, "
                       "Android 11 or newer): once the phone is paired it appears here like a cabled one.")};
        }

        void chooseDisc()
        {
            shell.pending = [] {
                std::filesystem::path picked;
                if (platform::openFileDialog(picked, "Choose your PS2 disc image (Vice City Stories or Liberty City Stories, USA)",
                                             {{"PS2 disc image (*.iso)", "*.iso"}, {"All files", "*"}}))
                {
                    shell.app->chooseDisc(picked);
                    if (!shell.app->disc.ok)
                        toast("That isn't a disc the game can use: " + shell.app->disc.message, theme::kAmber);
                    else
                        shell.app->phoneAsked = false;
                }
            };
        }

        // [ios] A disc for the one iPhone / iPad app: checked first, filed under the game it is (the app holds both games)
        void chooseIosDisc(launcher::App &app, const std::string &wantGame)
        {
            shell.pending = [&app, wantGame] {
                std::filesystem::path picked;
                const std::string title = std::string("Choose your ") + launcher::gameTitle(wantGame) + " disc image (PS2, USA)";
                if (!platform::openFileDialog(picked, title.c_str(),
                                              {{"PS2 disc image (*.iso)", "*.iso"}, {"All files", "*"}}))
                    return;
                const launcher::DiscResult r = app.chooseIosDisc(picked);
                if (!r.ok)
                    toast("That isn't a disc the game can use: " + r.message, theme::kAmber);
                else if (r.game != wantGame)
                    toast(std::string("That is ") + launcher::gameTitle(r.game) + "'s disc: it was added for that game.", theme::kAmber);
            };
        }

        void chooseApk(launcher::App &app)
        {
            shell.pending = [&app] {
                std::filesystem::path picked;
                if (platform::openFileDialog(picked, "Choose an Android app (APK) you built yourself or were given",
                                             {{"Android app (*.apk)", "*.apk"}, {"All files", "*"}}))
                {
                    app.apkPath = launcher::pathText(picked);
                    app.phoneInstalledRun = false;
                    app.startPhoneStatus();
                }
            };
        }

        void chooseFolder(const char *title, std::function<void(const std::filesystem::path &)> then)
        {
            shell.pending = [title, then] {
                std::filesystem::path picked;
                if (platform::openFolderDialog(picked, title, launcher::knownFolder(launcher::Folder::Documents)))
                    then(picked);
            };
        }

        // ---- the Android steps ---------------------------------------------------------------------------------------
        void androidStep(Ctx &c, const mob::Flow &f)
        {
            launcher::App &app = c.app;
            const launcher::Json &p = app.phone;
            const launcher::Json &apk = p["apk"], &pk = p["pack"];
            const bool free = c.free;
            std::vector<std::string> commands;
            const std::string game = app.disc.ok && !app.disc.game.empty() ? app.disc.game : app.gameId;
            switch (c.step)
            {
            case 0: // your computer
            {
                stepHeader(c, tr("Java, Google's Android SDK and NDK and CMake build the app on this computer. This step installs what is "
                                 "missing into this program's own folder: no Android Studio, no administrator rights."));
                if (g.confirm == "licence" && !f.toolsOk)
                {
                    cardText(c, tr("The Android tools are Google's. Installing them means accepting Google's Android SDK licence and the "
                                   "NDK's (developer.android.com/studio/terms). Read it first. Everything goes into this program's own "
                                   "folder; nothing is installed on the whole computer. Nothing is accepted for you."), theme::kText);
                    if (f.licencesPending > 0)
                        cardText(c, trf("Google's licences to accept: {0}. They cover the SDK, its platform and build tools and the NDK.",
                                        {std::to_string(f.licencesPending)}), theme::kFaint);
                    if (!f.missingTools.empty())
                    {
                        std::string list;
                        for (const std::string &m : f.missingTools)
                            list += (list.empty() ? "" : ", ") + m;
                        cardText(c, trf("To install: {0}", {list}), theme::kFaint);
                    }
                    const int pressed = buttonRow(c.r(), c.y, {{tr("I accept: install"), ButtonStyle::Primary, theme::icon::kDownload, free},
                                                               {tr("Read the licence"), ButtonStyle::Ghost, theme::icon::kOpen, true},
                                                               {tr("Not now"), ButtonStyle::Ghost, 0, true}}, "lic");
                    if (pressed == 0)
                    {
                        g.confirm.clear();
                        run(app, [&app] { app.startAndroidSetup(true); });
                    }
                    else if (pressed == 1)
                        launcher::openUrl("https://developer.android.com/studio/terms");
                    else if (pressed == 2)
                        g.confirm.clear();
                }
                statusRow(c.r(), c.y, f.toolsOk || !f.toolsNeeded, tr("Computer"), c.ws().detail);
                if (g.details || !f.toolsOk)
                {
                    statusRow(c.r(), c.y, p["java"]["ok"].boolean(), "JDK 17+", p["java"]["ok"].boolean() ? tr("installed") : tr("missing"));
                    statusRow(c.r(), c.y, !p["sdk"].str().empty(), "Android SDK", p["sdk"].str().empty() ? tr("missing") : p["sdk"].str());
                    statusRow(c.r(), c.y, p["ndk"].boolean(), "NDK 28.2", p["ndk"].boolean() ? tr("installed") : tr("missing"));
                    statusRow(c.r(), c.y, p["cmake"].boolean(), "CMake 3.31.5", p["cmake"].boolean() ? tr("installed") : tr("missing"));
                    statusRow(c.r(), c.y, !p["adb"].str().empty(), "adb", p["adb"].str().empty() ? tr("missing") : tr("installed"));
                }
                if (!f.toolsOk)
                {
                    const std::string label = f.downloadMb > 0 ? trf("Set up the Android tools (about {0} MB)", {std::to_string(f.downloadMb)})
                                                               : tr("Set up the Android tools");
                    offer(label, {}, theme::icon::kDownload, free && g.confirm != "licence", [] { g.confirm = "licence"; });
                }
                // a blocked download (antivirus, proxy, company network): the files by hand
                notice(c.r(), c.y, theme::kAmber, tr("Downloads blocked?"),
                       tr("If the setup stops on a download, a certificate or the network, get the files yourself: Manual setup lists each "
                          "one with its link and the exact folder to put it in. Then come back and choose Check again."));
                offerSide(tr("Manual setup"), theme::icon::kFolder, true, [] {
                    showManualPhone();
                    openSheet(Sheet::Manual);
                });
                offerSide(tr("Check again"), theme::icon::kRefresh, free, [&app] {
                    app.mobileDoctorAsked = false;
                    app.startPhoneStatus();
                });
                commands = {"python3 tools/android.py doctor --json",
                            "python3 tools/android.py setup --accept-licences --json --progress json"};
                break;
            }
            case 1: // your disc
            {
                stepHeader(c, tr("The game pack is made from your own PS2 disc (USA): Vice City Stories or Liberty City Stories. "
                                 "Nothing is uploaded."));
                if (app.disc.ok)
                    statusRow(c.r(), c.y, true, tr("Your disc"), std::string(launcher::gameTitle(game)) + ": " + launcher::pathText(app.iso.filename()));
                else if (app.discChecked && !app.disc.message.empty())
                    notice(c.r(), c.y, theme::kAmber, {}, app.disc.message);
                else
                    statusRow(c.r(), c.y, false, tr("Your disc"), tr("Not chosen yet. The game pack is made from your own disc."));
                offer(tr("Choose your disc"), tr("Choose another"), theme::icon::kOpenFile, free, [] { chooseDisc(); });
                commands = {"python3 tools/vcs_disc.py check <your .iso>"};
                break;
            }
            case 2: // the app
            {
                stepHeader(c, tr("Makes the Android app on this computer. It has no game in it. The first time takes longer than later ones; "
                                 "it carries on where it stopped if you cancel."));
                statusRow(c.r(), c.y, f.appOk, tr("The app"), c.ws().detail);
                if (apk["present"].boolean() && apk["size"].num() > 0)
                    statusRow(c.r(), c.y, true, tr("Size"), mob::sizeText(apk["size"].num()));
                if (!f.appOk && !f.toolsOk)
                {
                    if (blockedBy(c.r(), c.y, tr("The Android tools are missing. Set them up first."), tr("Set up the Android tools"), true, "togo"))
                        go(c, 0);
                }
                smallHeading(c.r(), c.y, tr("BUILD IT, OR USE THE PROJECT'S APP"));
                cardText(c, tr("Each release also has the app ready-made (GTA-Stories-Recompiled-<version>-android.apk, with its "
                               ".sha256): signed by the project, with no game in it. Download it, check its sha256, then use it "
                               "with the button below instead of building. Play Protect may warn about an app from outside the "
                               "Play Store; installing it anyway is your choice."));
                cardText(c, tr("The one you build here is signed with your own key. The two can't update each other: to switch, "
                               "uninstall the app first (its saves go with it, so back them up)."), theme::kFaint);
                offer(tr("Build the app"), tr("Build again"), theme::icon::kChip, free && f.toolsOk, [&app] { run(app, [&app] { app.startAndroidBuild(); }); });
                offerSide(tr("Use an APK I already have"), theme::icon::kOpenFile, free, [&app] { chooseApk(app); });
                commands = {"python3 tools/android.py build --progress json"};
                break;
            }
            case 3: // the game pack
            {
                stepHeader(c, tr("Turns your disc into the game for the phone's processor. It takes a while, once, and carries on where it "
                                 "stopped. The pack is yours: never share it."));
                statusRow(c.r(), c.y, f.packOk && !f.mismatch, tr("Game pack"), c.ws().detail);
                if (pk["present"].boolean() && pk["size"].num() > 0)
                    statusRow(c.r(), c.y, true, tr("Size"), mob::sizeText(pk["size"].num()));
                if (f.mismatch)
                    cardText(c, tr("The app and the pack are from different versions. Prepare the pack again (or build the app again) before installing."), theme::kAmber);
                if (!app.disc.ok)
                {
                    if (blockedBy(c.r(), c.y, tr("Choose your disc first. The pack is made from it."), tr("Your disc"), true, "togo"))
                        go(c, 1);
                }
                cardText(c, tr("The pack holds your game's code. Keep it to yourself."), theme::kFaint);
                offer(f.mismatch ? tr("Prepare the game pack again") : tr("Prepare the game pack"), tr("Prepare the game pack again"), theme::icon::kChip,
                      free && app.disc.ok && !app.gameRunning, [&app] { run(app, [&app] { app.startAndroidPack(); }); });
                offerSide(tr("The one-page sheet"), theme::icon::kList, true, [] { openSheet(Sheet::Android); });
                commands = {"python3 tools/android_pack.py --game " + game + " <your .iso>"};
                break;
            }
            case 4: // your phone
            {
                stepHeader(c, tr("Connect the phone with its cable, unlock it, and follow the steps below."));
                for (const mob::PhoneRow &ph : f.phones)
                    statusRow(c.r(), c.y, ph.ready, ph.ready ? tr("Phone") : ph.unsupported ? tr("Phone (can't run the game)") : tr("Phone (not allowed)"),
                              ph.ready ? ph.name : ph.name + ": " + ph.problem);
                if (f.phones.empty())
                    cardText(c, f.adbMissing ? tr("adb is missing. It comes with the Android tools (step 1).") : tr("No phone found. Connect it with a cable."), theme::kFaint);
                if (f.ready > 1)
                {
                    cardText(c, tr("More than one phone is connected: choose the one to use."), theme::kAmber);
                    for (const mob::PhoneRow &ph : f.phones)
                    {
                        if (!ph.ready)
                            continue;
                        const bool chosen = ph.serial == f.phoneSerial;
                        if (inlineButton(c.r(), c.y, chosen ? trf("Using {0}", {ph.name}) : trf("Use {0}", {ph.name}),
                                         chosen ? ButtonStyle::Primary : ButtonStyle::Ghost, theme::icon::kCheck, free && !chosen, ph.serial))
                            run(app, [&app, &ph] { app.startPhoneSelect(ph.serial); });
                    }
                }
                bool unsupported = false;
                for (const mob::PhoneRow &ph : f.phones)
                    unsupported |= ph.unsupported;
                if (!f.phoneOk && f.ready <= 1 && !unsupported)
                {
                    smallHeading(c.r(), c.y, tr("CONNECT YOUR PHONE"));
                    const std::vector<std::string> steps = usbSteps();
                    for (size_t i = 0; i < steps.size(); ++i)
                        cardText(c, steps[i], i + 1 == steps.size() ? theme::kFaint : theme::kDim);
                }
                offer(f.ready > 1 ? tr("Look again") : tr("Look for the phone"), tr("Look again"), theme::icon::kRefresh, free, [&app] {
                    app.mobileDoctorAsked = false;
                    app.startPhoneStatus();
                });
                commands = {"python3 tools/phone.py status --json", "python3 tools/phone.py select --platform android --id <serial>"};
                break;
            }
            case 5: // key and install
            {
                stepHeader(c, tr("Puts the app on the phone and copies the game pack to it. Your saves on the phone stay. You are asked once before it starts."));
                const mob::Key &key = f.key;
                if (g.confirm == "install" && f.installBlocked.empty())
                {
                    cardText(c, trf("Install the app on {0} and copy the game pack to it? Your saves in the app stay. The app imports the "
                                    "pack when it starts.{1}", {f.phoneName, key.known && !key.present
                                        ? tr(" Your signing key is made first (see below).") : std::string()}), theme::kText);
                    const int pressed = buttonRow(c.r(), c.y, {{trf("Yes, install on {0}", {f.phoneName}), ButtonStyle::Primary, theme::icon::kDownload, free},
                                                               {tr("Not now"), ButtonStyle::Ghost, 0, true}}, "inst");
                    if (pressed == 0)
                    {
                        g.confirm.clear();
                        run(app, [&app] { app.startMobileInstall(); });
                    }
                    else if (pressed == 1)
                        g.confirm.clear();
                }
                statusRow(c.r(), c.y, f.appOk, tr("The app"), f.appOk ? mob::leafName(apk["path"].str()) : tr("Not built yet. Build it here, or use an APK you already have."));
                statusRow(c.r(), c.y, f.packOk && !f.mismatch, tr("Game pack"), f.packOk ? f.packName : tr("Not made yet. This takes a while, once."));
                statusRow(c.r(), c.y, f.phoneOk, tr("Phone"), f.phoneOk ? f.phoneName : tr("No phone is connected yet."));
                if (key.known)
                    statusRow(c.r(), c.y, key.present, tr("Signing key"),
                              key.present ? (key.fingerprint.empty() ? tr("Yours, on this computer") : trf("Yours, on this computer ({0})", {key.fingerprint}))
                                          : tr("Not made yet: made for you at the install"));
                if (!f.installBlocked.empty())
                {
                    int target = 4;
                    std::string label = tr("Your phone");
                    if (!f.appOk) { target = 2; label = tr("The app"); }
                    else if (!f.packOk || f.mismatch) { target = app.disc.ok ? 3 : 1; label = app.disc.ok ? tr("Game pack") : tr("Your disc"); }
                    if (blockedBy(c.r(), c.y, f.installBlocked, label, true, "togo"))
                        go(c, target);
                }
                smallHeading(c.r(), c.y, tr("YOUR SIGNING KEY"));
                cardText(c, tr("Android only installs apps that are signed. The key is made for you here, on this computer, the first time "
                               "you install: nothing to type, nothing uploaded. An update of the app has to be signed with the same key, "
                               "so back it up (a USB stick or a cloud drive you trust) and keep it private. Without it, nobody can update "
                               "your app: the old one has to be uninstalled first, and its saves go with it."));
                if (key.present)
                {
                    if (inlineButton(c.r(), c.y, tr("Back up the key"), ButtonStyle::Secondary, theme::icon::kSave, free, "keybackup"))
                        chooseFolder("Back up the signing key to", [&app](const std::filesystem::path &folder) {
                            run(app, [&app, &folder] { app.startKeyBackup(folder); });
                        });
                }
                cardText(c, tr("No USB? Copy the app and the game pack to a folder, move them to the phone any way you like, install the "
                               "APK and import the pack in the app (Disc > Import game library)."), theme::kFaint);
                offer(f.phoneName.empty() ? tr("Install on the phone") : trf("Install on {0}", {f.phoneName}), tr("Install again"), theme::icon::kDownload,
                      free && f.installBlocked.empty() && g.confirm != "install", [] { g.confirm = "install"; });
                offerSide(tr("Copy to a folder"), theme::icon::kFolder, free && (apk["present"].boolean() || f.packOk), [&app] {
                    chooseFolder("Copy the app and the game pack to", [&app](const std::filesystem::path &folder) {
                        run(app, [&app, &folder] { app.startPhoneCopy(folder); });
                    });
                });
                commands = {"python3 tools/android.py keygen --auto --json   (only when there is no key)",
                            "python3 tools/phone.py install [--serial <serial>]   (adb install --user 0: your own user, never a work profile)",
                            "python3 tools/phone.py copy-to <folder>"};
                break;
            }
            default: // ready
            {
                stepHeader(c, f.installed ? tr("The app and the game pack are on the phone. The rest happens on the phone.")
                                          : tr("Nothing to open yet: install the app first."));
                if (f.installed)
                    cardText(c, tr("Starts the app. The first time it imports the pack, then asks for your disc image: copy it to the phone's Downloads folder first."), theme::kText);
                cardText(c, tr("If something doesn't work, the phone's log says why. Help > Logs has the launcher's own."), theme::kFaint);
                offer(tr("Open the app on the phone"), tr("Open the app on the phone"), theme::icon::kPlay, free && f.installed, [&app] { run(app, [&app] { app.startPhoneOpen(); }); });
                g_footer.keepPrimary = true;
                offerSide(tr("Phone log"), theme::icon::kDocument, free && f.ready >= 1, [&app] {
                    shell.showLog = true;
                    run(app, [&app] { app.startPhoneLog(); });
                });
                commands = {"python3 tools/phone.py open", "python3 tools/phone.py log"};
                break;
            }
            }
            detailsFold(c, commands);
        }

        // ---- the iPhone / iPad steps -------------------------------------------------------------------------------
        void iosStep(Ctx &c, const mob::IosFlow &f)
        {
            launcher::App &app = c.app;
            const bool free = c.free;
            std::vector<std::string> commands;
            switch (c.step)
            {
            case 0: // your Mac
            {
                stepHeader(c, tr("The iPhone / iPad app is built on this Mac with Xcode, so Xcode and its command line tools have to be installed."));
                statusRow(c.r(), c.y, f.xcodeOk, tr("Xcode"), c.ws().detail);
                if (!f.xcodeOk)
                {
                    for (const std::string &m : f.macProblems)
                        cardText(c, m, theme::kAmber);
                    cardText(c, tr("Install Xcode from the App Store, open it once so it finishes installing, then check again."));
                    cardText(c, tr("The command line tools come with it. If they are missing, run xcode-select --install in Terminal."), theme::kFaint);
                }
                smallHeading(c.r(), c.y, tr("DEVELOPER MODE"));
                cardText(c, tr("Developer Mode is a switch on the iPhone or iPad that lets it run apps you build yourself. You turn it on "
                               "later, on the device: Settings > Privacy & Security > Developer Mode. It restarts the device once."), theme::kFaint);
                offer(tr("Check again"), tr("Check again"), theme::icon::kRefresh, free, [&app] { app.startIosStatus(); });
                commands = {"python3 tools/ios.py setup --progress json"};
                break;
            }
            case 1: // your Apple ID
            {
                stepHeader(c, tr("iOS only runs apps signed by a developer. Your Apple ID is enough: add it in Xcode > Settings > Accounts. "
                                 "A free Apple ID works, but the app then stops opening after 7 days."));
                if (g.confirm == "provision")
                {
                    cardText(c, tr("Xcode registers this app and your connected device with your Apple ID's team and makes a "
                                   "provisioning profile: the permission to install the app on your device. Nothing else is sent."), theme::kText);
                    const int pressed = buttonRow(c.r(), c.y, {{tr("Yes, create the profile"), ButtonStyle::Primary, theme::icon::kCheck, free},
                                                               {tr("Not now"), ButtonStyle::Ghost, 0, true}}, "prov");
                    if (pressed == 0)
                    {
                        g.confirm.clear();
                        run(app, [&app] { app.startIosProvision(); });
                    }
                    else if (pressed == 1)
                        g.confirm.clear();
                }
                statusRow(c.r(), c.y, f.signingOk, tr("Signing"), c.ws().detail);
                for (size_t i = 1; i < f.signingProblems.size(); ++i)
                    cardText(c, f.signingProblems[i], theme::kAmber);
                if (f.freeAccount)
                    cardText(c, tr("This is a free Apple ID: the app stops opening after 7 days. Build and install it again then; your saves stay."), theme::kFaint);
                if (f.needProfile)
                    offer(tr("Create the provisioning profile..."), tr("Create the provisioning profile..."), theme::icon::kCheck,
                          free && g.confirm != "provision", [] { g.confirm = "provision"; });
                else
                    offer(tr("Check again"), tr("Check again"), theme::icon::kRefresh, free, [&app] { app.startIosStatus(); });
                if (f.needProfile && !f.signingOk)
                    offerSide(tr("Check again"), theme::icon::kRefresh, free, [&app] { app.startIosStatus(); });
                commands = {"python3 tools/ios.py setup --progress json", "python3 tools/ios.py setup --provision --progress json"};
                break;
            }
            case 2: // your iPhone / iPad
            {
                stepHeader(c, tr("Choose the iPhone or iPad to put the app on. Simulators are not offered: the app is for a real device."));
                for (const mob::IosDevice &d : f.devices)
                {
                    std::string detail = d.model + "  \xC2\xB7  iOS " + d.os;
                    if (!d.usable)
                        detail += "  \xC2\xB7  " + d.problem;
                    statusRow(c.r(), c.y, d.usable, d.name.empty() ? tr("Device") : d.name, detail);
                }
                if (f.devices.empty())
                    cardText(c, tr("No iPhone or iPad found. Connect it with a cable, unlock it, tap Trust and turn on Developer Mode "
                                   "(Settings > Privacy & Security)."), theme::kFaint);
                if (f.usable > 1)
                {
                    cardText(c, tr("More than one iPhone or iPad is connected: choose the one to use."), theme::kAmber);
                    for (const mob::IosDevice &d : f.devices)
                    {
                        if (!d.usable)
                            continue;
                        const bool chosen = d.id == f.deviceId && f.deviceOk;
                        if (inlineButton(c.r(), c.y, chosen ? trf("Using {0}", {d.name}) : trf("Use {0}", {d.name}),
                                         chosen ? ButtonStyle::Primary : ButtonStyle::Ghost, theme::icon::kCheck, free && !chosen, d.id))
                            run(app, [&app, &d] { app.startIosSelect(d.id, d.name); });
                    }
                }
                offer(tr("Look again"), tr("Look again"), theme::icon::kRefresh, free, [&app] { app.startIosStatus(); });
                commands = {"python3 tools/ios.py devices --progress json", "python3 tools/phone.py select --platform ios --id <id>"};
                break;
            }
            case 3: // your disc(s)
            {
                stepHeader(c, tr("One app holds both games. Its game code is made on this Mac from your own PS2 disc (USA), one disc for each game "
                                 "you want in it: Vice City Stories, Liberty City Stories, or both. Nothing is uploaded and no disc is put in the app."));
                app.prefillIosDiscs();
                for (const char *game : {"vcs", "lcs"})
                {
                    const auto it = app.iosDiscs.find(game);
                    const bool have = it != app.iosDiscs.end();
                    statusRow(c.r(), c.y, have, launcher::gameTitle(game),
                              have ? launcher::pathText(it->second.filename()) : tr("No disc: this game will not be in the app"));
                    const std::string id = std::string("iosdisc-") + game;
                    float x = c.body.x;
                    const std::string chooseLabel = have ? tr("Choose another") : tr("Choose the disc");
                    if (ui::button(chooseLabel + "##" + id, {x, c.y, ui::buttonWidth(chooseLabel, theme::icon::kOpenFile), px(34)},
                                   ButtonStyle::Secondary, theme::icon::kOpenFile) && free)
                        chooseIosDisc(app, game);
                    x += ui::buttonWidth(chooseLabel, theme::icon::kOpenFile) + px(10);
                    if (have)
                    {
                        const std::string leave = tr("Leave it out");
                        if (ui::button(leave + "##x" + id, {x, c.y, ui::buttonWidth(leave, 0), px(34)}, ButtonStyle::Ghost, 0) && free)
                            app.forgetIosDisc(game);
                    }
                    c.y += px(46);
                }
                if (!f.discOk)
                    cardText(c, tr("Choose at least one disc. A game you leave out can be added later: choose its disc and build again."), theme::kAmber);
                else
                    cardText(c, tr("Each game takes a few minutes to recompile the first time. Games already recompiled are reused."), theme::kFaint);
                commands = {"python3 tools/vcs_disc.py check <your .iso>"};
                break;
            }
            case 4: // build the app
            {
                stepHeader(c, tr("Builds the one app on this Mac: the runtime, and a game library for each disc you chose, made from your disc and "
                                 "signed with your Apple ID. The first build takes a while; later ones are quicker and carry on where they stopped."));
                statusRow(c.r(), c.y, f.built, tr("The app"), c.ws().detail);
                const bool quick = app.iosOpt == "quick";
                const float cw = std::min(c.body.w, px(620));
                if (ui::choiceRow("#iosopt-lto", {c.body.x, c.y, cw, px(54)}, tr("Optimised (recommended)"),
                                  tr("Takes longer to build. The game runs best: use this for playing."), !quick, free))
                    app.iosOpt = "lto";
                c.y += px(58);
                if (ui::choiceRow("#iosopt-quick", {c.body.x, c.y, cw, px(54)}, tr("Quick"),
                                  tr("A much shorter build, for trying changes. The game runs a little slower."), quick, free))
                    app.iosOpt = "quick";
                c.y += px(66);
                bool blocked = false;
                if (!f.xcodeOk || !f.signingOk)
                {
                    blocked = true;
                    if (blockedBy(c.r(), c.y, !f.xcodeOk ? tr("Xcode needs a look first.") : tr("Signing isn't set up yet"),
                                  !f.xcodeOk ? tr("Your Mac") : tr("Your Apple ID"), true, "togo"))
                        go(c, !f.xcodeOk ? 0 : 1);
                }
                else if (!f.discOk)
                {
                    blocked = true;
                    if (blockedBy(c.r(), c.y, tr("The app is built from your disc(s): the game code is made on this Mac. Choose a disc first."),
                                  tr("Your disc(s)"), true, "togo"))
                        go(c, 3);
                }
                offer(tr("Build for iPhone / iPad"), tr("Build again"), theme::icon::kChip, free && !blocked, [&app] { run(app, [&app] { app.startIosBuild(); }); });
                std::string cmd = "python3 tools/ios.py build";
                for (const char *game : {"vcs", "lcs"})
                    if (app.iosDiscs.count(game))
                        cmd += std::string(" <") + game + " .iso>";
                commands = {cmd + " --opt " + (quick ? "quick" : "lto") + " --progress json"};
                break;
            }
            case 5: // install
            {
                stepHeader(c, tr("Installs the app on the device and starts it. Keep the device unlocked and plugged in."));
                statusRow(c.r(), c.y, f.built, tr("The app"), f.built ? tr("The app is built") : tr("Not built yet"));
                statusRow(c.r(), c.y, f.deviceOk, tr("Device"), f.deviceOk ? f.deviceName : c.wiz->steps[2].detail);
                bool blocked = false;
                if (!f.built)
                {
                    blocked = true;
                    if (blockedBy(c.r(), c.y, tr("The app isn't built yet"), tr("Build the app"), true, "togo"))
                        go(c, 4);
                }
                else if (!f.deviceOk)
                {
                    blocked = true;
                    if (blockedBy(c.r(), c.y, c.wiz->steps[2].detail, tr("Your iPhone / iPad"), true, "togo"))
                        go(c, 2);
                }
                cardText(c, tr("The first time the device may ask you to trust your developer certificate, and Developer Mode must be on. The last step says how."), theme::kFaint);
                offer(tr("Install and open"), tr("Install again"), theme::icon::kDownload, free && !blocked, [&app] { run(app, [&app] { app.startIosInstall(); }); });
                offerSide(tr("Show log"), theme::icon::kDocument, free && f.deviceOk, [&app] {
                    shell.showLog = true;
                    run(app, [&app] { app.startIosLog(); });
                });
                commands = {"python3 tools/ios.py install --opt <quick|lto> --progress json", "python3 tools/ios.py run --progress json"};
                break;
            }
            default: // ready
            {
                stepHeader(c, f.installed ? tr("The app is on the device. A few things on the device itself, once.")
                                          : tr("Nothing to open yet: install the app first."));
                cardText(c, tr("1. Open Settings > General > VPN & Device Management on the device, choose your Apple ID and tap Trust."), theme::kText);
                cardText(c, tr("2. Developer Mode has to be on: Settings > Privacy & Security > Developer Mode. The device restarts once."), theme::kText);
                cardText(c, tr("3. Open the app, choose the game at the top (Vice City Stories or Liberty City Stories). The app asks for its "
                               "disc: choose the .iso in Files, iCloud Drive or a USB drive. A game that was not built into the app says so there."), theme::kText);
                cardText(c, tr("A free Apple ID's app stops opening after 7 days. Build and install it again then; your saves stay."), theme::kFaint);
                const std::string foldLabel = g.advanced ? tr("Hide") : tr("Copy a disc to the device over the cable (advanced)");
                const char32_t foldIcon = g.advanced ? theme::icon::kChevronDown : theme::icon::kChevronRight;
                if (ui::button(foldLabel + "##iosadv", {c.body.x, c.y, ui::buttonWidth(foldLabel, foldIcon), px(34)}, ButtonStyle::Ghost, foldIcon))
                    g.advanced = !g.advanced;
                c.y += px(42);
                if (g.advanced)
                {
                    notice(c.r(), c.y, theme::kAmber, tr("This takes a while"),
                           tr("It copies a disc image into the app's folder on the device (about 4.5 GB each). The device needs that much free "
                              "space. Do not stop it: a half-copied file stays on the device and the app refuses it as incomplete. Copy it "
                              "again, or delete the file in Files."));
                    for (const char *game : {"vcs", "lcs"})
                    {
                        if (!app.iosDiscs.count(game))
                            continue;
                        const std::string label = trf("Copy {0}'s disc", {launcher::gameTitle(game)});
                        if (inlineButton(c.r(), c.y, label, ButtonStyle::Secondary, theme::icon::kDisc, free && f.deviceOk && f.installed,
                                         std::string("iosdisc-") + game))
                            run(app, [&app, game] { app.startIosPushDisc(game); });
                    }
                    if (!f.installed)
                        cardText(c, tr("Install the app first: the disc goes into its folder."), theme::kAmber);
                }
                offer(tr("Open the app on the device"), tr("Open the app on the device"), theme::icon::kPlay, free && f.installed && f.deviceOk,
                      [&app] { run(app, [&app] { app.startIosRun(); }); });
                g_footer.keepPrimary = true;
                offerSide(tr("Show log"), theme::icon::kDocument, free && f.deviceOk, [&app] {
                    shell.showLog = true;
                    run(app, [&app] { app.startIosLog(); });
                });
                commands = {"python3 tools/ios.py run --progress json", "python3 tools/ios.py log",
                            "python3 tools/ios.py push-disc <your .iso> --game <vcs|lcs> --progress json"};
                break;
            }
            }
            detailsFold(c, commands);
        }

        // a card with a line and, when it makes sense, the button that asks again
        float waiting(Rect area, const std::string &line, const std::string &button, std::function<void()> action, bool busy)
        {
            const float h = px(button.empty() ? 90 : 140);
            const Rect box{area.x, area.y, area.w, h};
            ui::card(box);
            float y = box.y + px(24);
            const Rect r{box.x + px(20), y, box.w - px(40), 0};
            if (busy)
                ui::spinner(r.x + px(9), y + px(11), px(7), theme::kDim, px(1.8f));
            y += ui::paragraph(kFontBody, body(), {r.x + (busy ? px(26) : 0), y, r.w - (busy ? px(26) : 0), 0}, theme::kDim, line) + px(12);
            if (!button.empty() && inlineButton(r, y, button, ButtonStyle::Secondary, theme::icon::kRefresh, !busy, "check"))
                action();
            return box.bottom();
        }

        void unavailable(Rect area, const std::string &title, const std::string &text)
        {
            const float tw = area.w - px(40);
            const float h = px(26) + px(40) + ui::paragraphHeight(kFontBody, body(), tw, text) + px(26);
            ui::card({area.x, area.y, area.w, h});
            ui::label(kFontSemibold, px(19), {area.x + px(20), area.y + px(24), tw, px(30)}, theme::kText, title);
            ui::paragraph(kFontBody, body(), {area.x + px(20), area.y + px(64), tw, 0}, theme::kDim, text);
        }

        // what the page needs at its first frame after being closed, and the words a test fixture gives it ("open": ...)
        void arrive(launcher::App &app)
        {
            if (!g.opened)
            {
                g.opened = true;
                if (!shell.app->mobileReturn)
                {
                    g.step[0] = g.step[1] = -1; // the page opens at the first step that isn't done
                    g.confirm.clear();
                    g.details = g.advanced = false;
                }
                else // back from a task that went well: on to the next step if this one is now done
                    g.advanceAfter = true;
                app.mobileReturn = false;
            }
            const std::string words = app.mobileOpen;
            if (words.empty())
                return;
            size_t at = 0;
            while (at < words.size())
            {
                size_t end = words.find(' ', at);
                if (end == std::string::npos)
                    end = words.size();
                const std::string w = words.substr(at, end - at);
                at = end + 1;
                if (w == "ios")
                    g.platform = kIos;
                else if (w == "android")
                    g.platform = kAndroid;
                else if (w.rfind("step:", 0) == 0)
                    g.wantStep = w.substr(5);
                else if (w.rfind("confirm:", 0) == 0)
                    g.confirm = w.substr(8);
                else if (w == "advanced")
                    g.advanced = true;
                else if (w == "details")
                    g.details = true;
            }
            app.mobileOpen.clear();
        }
    }

    void mobileClosed() { g.opened = false; }

    // the Manual setup sheet, opened from here, shows the phone's tools unfolded
    // (showManualPhone is in offline_page.cpp)

    float drawMobile(launcher::App &app, Rect r)
    {
        g.counter = 0;
        arrive(app);
        float y = r.y;
        // ---- Android | iPhone / iPad ----
        {
            std::vector<std::string> options = {tr("Android"), tr("iPhone / iPad")};
            int selected = g.platform;
            if (ui::segmented("#mplatform", {r.x, y, px(300), px(36)}, options, selected) && selected != g.platform)
            {
                g.platform = selected;
                g.confirm.clear();
                g.details = false;
            }
            if (!launcher::os::kMac)
                ui::label(kFontBody, small(), {r.x + px(312), y, r.w - px(312), px(36)}, theme::kFaint, tr("iPhone / iPad builds need a Mac"));
            y += px(52);
        }
        Rect area{r.x, y, r.w, 0};
        const int p = g.platform;
        const bool fixture = app.mobileFixture;
        mob::Flow flow;
        mob::IosFlow ios;
        mob::Wizard wiz;
        bool ready = false;
        if (p == kAndroid)
        {
            if (!fixture && !app.phoneAsked && !app.busy())
                app.startPhoneStatus();
            if (app.phone.isObject())
            {
                std::string packFile = app.mobilePackFile;
                if (!fixture && !packFile.empty())
                {
                    std::error_code ec;
                    if (!std::filesystem::exists(launcher::pathFrom(packFile), ec))
                        packFile.clear();
                }
                flow = mob::evaluate({app.phone, app.mobileDoctor, app.mobileKey, app.disc.ok, app.phoneInstalledRun, app.phoneChosen, packFile});
                wiz = mob::androidWizard(flow, app.disc.ok);
                ready = true;
            }
            else
                return waiting(area, !app.mobileError.empty() ? app.mobileError
                                     : app.busy() && launcher::App::mobileKind(app.task->kind) ? tr("Checking the Android tools and the phone...")
                                                                                              : tr("Not checked yet."),
                               tr("Check"), [&app] { app.startPhoneStatus(); }, app.busy());
        }
        else if (!launcher::os::kMac)
        {
            unavailable(area, tr("You need a Mac with Xcode to build for iPhone / iPad"),
                        tr("The iPhone / iPad app is built and signed with Xcode, with the game recompiled from your disc inside it. "
                           "That only works on a Mac."));
            return area.y + px(150);
        }
        else if (fixture ? app.iosToolMissing : !app.toolPresent("ios.py"))
        {
            unavailable(area, tr("The iPhone / iPad app is not available in this build"),
                        tr("It needs tools/ios.py, which isn't in this folder. Update the program (Settings), or use the Android steps."));
            return area.y + px(150);
        }
        else
        {
            if (!fixture && !app.iosAsked && !app.busy())
                app.startIosStatus();
            app.prefillIosDiscs();
            ios = mob::iosEvaluate({true, app.ios, app.iosDevices, app.iosLines, app.iosChosen, app.iosDiscs.count("vcs") > 0,
                                    app.iosDiscs.count("lcs") > 0, app.iosBuilt, app.iosInstalledRun, app.iosDiscPushed});
            if (ios.checked)
            {
                wiz = mob::iosWizard(ios);
                ready = true;
            }
            else
                return waiting(area, app.busy() && launcher::App::mobileKind(app.task->kind) ? tr("Checking Xcode, signing and your device...")
                                                                                            : tr("Not checked yet."),
                               tr("Check again"), [&app] { app.startIosStatus(); }, app.busy());
        }
        if (!ready)
            return y;

        // a fixture asked for a step; else the first one that is not done
        if (!g.wantStep.empty())
        {
            for (size_t i = 0; i < wiz.steps.size(); ++i)
                if (wiz.steps[i].id == g.wantStep)
                    g.step[p] = int(i);
            g.wantStep.clear();
        }
        if (g.step[p] < 0 || g.step[p] >= int(wiz.steps.size()))
            g.step[p] = wiz.first;
        if (g.advanceAfter)
        {
            // a task that went well: on to the next step when this one is now done (unless it was left on purpose)
            g.advanceAfter = false;
            const size_t at = size_t(g.step[p]);
            if (wiz.steps[at].done && at + 1 < wiz.steps.size() && !app.mobileNote.empty())
                g.step[p] = int(at + 1);
        }
        const int cur = g.step[p];

        // ---- the rail, then the card ----
        Ctx c{app, {}, 0, !app.busy(), p, cur, &wiz};
        const int clicked = drawRail({r.x, y, r.w, px(56)}, wiz, p, cur);
        if (clicked >= 0 && clicked != cur)
        {
            go(c, clicked);
            app.mobileNote.clear();
        }
        y += px(62);
        // the card's height is known only after its content is drawn: the content first, the card behind it a frame later
        // would flicker, so the card is the page's own surface: a faint panel the same width
        c.body = {r.x + px(18), y + px(18), r.w - px(36), 0};
        c.y = y + px(18);
        g_footer = Footer();
        static float cardH = 400;
        ui::card({r.x, y, r.w, cardH});
        if (p == kAndroid)
            androidStep(c, flow);
        else
            iosStep(c, ios);
        drawFooter(c, cur + 1 == int(wiz.steps.size()));
        const float h = c.y + px(14) - y;
        if (std::abs(h - cardH) > 0.5f)
        {
            cardH = h;
            ui::keepAnimating();
        }
        // the step's state, in the card's top right corner
        ui::statusBadge(ui::id("#mstepbadge", p * 10 + cur), r.right() - px(36), y + px(34), px(14),
                        app.busy() ? ui::Status::Running : wiz.steps[size_t(cur)].done ? ui::Status::Good : ui::Status::Missing, cur + 1);
        return y + cardH;
    }
}
