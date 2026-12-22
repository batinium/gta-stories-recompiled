// The Graphics block of the Settings sheet and Setup's optional DLSS row (Windows; model/graphics.h): the renderer and the
// upscaler the game starts with (its own sa.ini keys, the same as its F2 rows), what DLSS needs here, and Get DLSS files,
// which first says what is downloaded and whose licence it is under, and runs only when the player presses the button.
#include <algorithm>
#include "shell.h"

#include "core/i18n.h"
#include "model/graphics.h"
#include "model/os.h"
#include "model/system.h"

namespace screens
{
    using namespace render;
    using ui::ButtonStyle;
    namespace gfx = launcher::graphics;

    namespace
    {
        bool g_dlssAsk = false; // Get DLSS files was pressed: the panel with what it is and the licence is open

        void told(bool saved)
        {
            if (!saved)
                toast(trf("Couldn't save the choice. Is {0} read-only?", {core::kGame.settingsFile}), theme::kAmber);
            else
                toast(tr("Saved. It applies the next time the game starts."), 0);
        }

        void saveChoices(App &app, const gfx::Choices &c) { told(app.setGraphics(c)); }

        // a field's label above its control; moves y under it
        void fieldLabel(Rect r, float &y, const std::string &text)
        {
            ui::label(kFontBody, px(theme::bodyText()), {r.x, y, r.w, px(theme::tap(30))}, theme::kText, text);
            y += px(theme::tap(30) + 2);
        }

        // a row of buttons at y (each width its label's); returns the index pressed, -1 for none; moves y under the row
        int buttons(Rect r, float &y, const std::vector<std::pair<std::string, ButtonStyle>> &list, bool enabled)
        {
            float x = r.x;
            int pressed = -1;
            const float h = px(theme::tap(38));
            for (size_t i = 0; i < list.size(); ++i)
            {
                const std::string label = list[i].first + "##gfx"; // Cancel and the like have twins on other pages
                const float w = ui::buttonWidth(label);
                if (x > r.x && x + w > r.right()) // wrap
                {
                    x = r.x;
                    y += h + px(8);
                }
                if (ui::button(label, {x, y, w, h}, list[i].second, 0, enabled))
                    pressed = static_cast<int>(i);
                x += w + px(8);
            }
            y += h + px(10);
            return pressed;
        }

        // what Get DLSS files downloads, whose licence it is, and the buttons; the download only on the player's press
        void dlssGet(App &app, Rect r, float &y, const gfx::Status &st)
        {
            const bool running = app.busy() && app.task->kind == "dlss_get";
            if (running)
            {
                busyLine(r, y, tr("Getting the DLSS files..."));
                y += px(30);
                return;
            }
            if (!st.offerGet)
                return;
            if (!g_dlssAsk)
            {
                if (buttons(r, y, {{tr("Get DLSS files..."), ButtonStyle::Secondary}}, !app.busy() && !app.gameRunning) == 0)
                    g_dlssAsk = true;
                return;
            }
            para(r, y, trf("Downloads NVIDIA Streamline {0} ({1} MB) from {2} and copies its DLLs next to the game.",
                           {gfx::kSdkVersion, std::to_string(gfx::kSdkBytes / 1000000), gfx::kSdkSource}),
                 theme::kText);
            para(r, y, tr("These are NVIDIA's files, under NVIDIA's licences. Download only if you accept them."),
                 theme::kAmber);
            const int pick = buttons(r, y,
                                     {{tr("Read NVIDIA's DLSS licence"), ButtonStyle::Ghost},
                                      {tr("Read Streamline's licence"), ButtonStyle::Ghost}},
                                     true);
            if (pick == 0)
                launcher::openUrl(gfx::kDlssLicenceUrl);
            else if (pick == 1)
                launcher::openUrl(gfx::kStreamlineLicenceUrl);
            const int go = buttons(r, y,
                                   {{trf("Accept and download ({0} MB)", {std::to_string(gfx::kSdkBytes / 1000000)}), ButtonStyle::Primary},
                                    {tr("Cancel"), ButtonStyle::Ghost},
                                    {tr("Have the file? Install manually"), ButtonStyle::Ghost}},
                                   !app.busy() && !app.gameRunning);
            if (go == 0)
            {
                g_dlssAsk = false;
                app.startDlssGet();
            }
            else if (go == 1)
                g_dlssAsk = false;
            else if (go == 2)
                offlineOpen(app, gfx::kManualEntry);
        }

        void dlssStatusLines(App &app, Rect r, float &y, const gfx::Status &st, const gfx::Probe &p)
        {
            statusRow(r, y, st.good, tr("DLSS"), st.text);
            if (!st.detail.empty())
                para(r, y, st.detail, theme::kFaint);
            if (st.guessed)
                para(r, y, tr("Build again to check for DLSS."), theme::kFaint);
            if (st.state == gfx::Dlss::NeedsVulkan &&
                buttons(r, y, {{tr("Use Vulkan"), ButtonStyle::Secondary}}, !app.gameRunning) == 0)
            {
                gfx::Choices c = p.choices;
                c.renderer = gfx::kVulkan;
                saveChoices(app, c);
            }
            dlssGet(app, r, y, st);
            std::error_code ec;
            if (p.sdkReady && std::filesystem::is_regular_file(gfx::licenceFile(app.root), ec) &&
                buttons(r, y, {{tr("Open NVIDIA's licence"), ButtonStyle::Ghost}}, true) == 0)
                launcher::openFile(gfx::licenceFile(app.root));
        }
    }

    // The Renderer choice (Windows), one function for Setup's build step and Settings > Graphics: Direct3D 11 (the default, in
    // every build) or Vulkan (added to the build when chosen). It writes display.renderer, the game's own setting (src/main.cpp
    // "Render backend"; model/graphics.h writeChoices keeps the first-install mark). `setup`: the eyebrow of its own and no
    // Build button (Setup's footer has the build)
    void drawRendererChoice(App &app, Rect r, float &y, bool setup)
    {
        const gfx::Probe &p = app.graphicsProbe();
        if (!p.windows)
            return;
        const bool locked = app.gameRunning;
        if (setup)
            eyebrowRow(r, y, tr("RENDERER"));
        else
            fieldLabel(r, y, tr("Renderer"));
        // two radio rows, not a segmented control: "Direct3D 11 (recommended)" does not fit half of a narrow window (and is longer
        // in other languages)
        const bool vulkanNow = p.choices.renderer == gfx::kVulkan;
        const float rowH = px(theme::tap(40)), rowW = std::min(r.w, px(440));
        const char *const ids[] = {"#gfx-renderer-d3d11", "#gfx-renderer-vulkan"};
        const std::string names[] = {tr("Direct3D 11 (recommended)"), "Vulkan"};
        for (int i = 0; i < 2; ++i)
        {
            if (ui::choiceRow(ids[i], {r.x, y, rowW, rowH}, names[i], "", (i == 1) == vulkanNow, !locked) && (i == 1) != vulkanNow)
            {
                gfx::Choices c = p.choices;
                c.renderer = i == 1 ? gfx::kVulkan : gfx::kD3D11;
                saveChoices(app, c);
            }
            y += rowH + px(4);
        }
        y += px(6);
        para(r, y, tr("Direct3D 11: works on every PC."), theme::kFaint);
        para(r, y, tr("Vulkan: for DLSS and frame generation, or when Direct3D 11 gives you trouble."), theme::kFaint);
        const bool chosen = p.choices.renderer == gfx::kVulkan;
        if (p.vulkanDriver == 0) // vulkan-1.dll missing: the game would start with Direct3D 11 (src/render/presenter.cpp)
            para(r, y, tr("No Vulkan driver was found on this PC. The game starts with Direct3D 11."), theme::kAmber);
        const gfx::Vulkan need = gfx::vulkanState(p);
        if (!chosen && need == gfx::Vulkan::NeedsBuild)
            para(r, y, tr("Choosing Vulkan needs a new build (a few minutes)."), theme::kFaint);
        else if (chosen && need == gfx::Vulkan::BuildAdds)
            para(r, y, tr("The first build adds Vulkan: a few more downloads and a few more minutes."), theme::kFaint);
        else if (chosen && need == gfx::Vulkan::NeedsBuild)
        {
            para(r, y, tr("Needs a new build (a few minutes)"), theme::kAmber);
            if (!setup && !app.gameRunning && buttons(r, y, {{tr("Build with Vulkan"), ButtonStyle::Primary}},
                                                       !app.busy() && app.disc.ok) == 0)
                app.startBuild();
        }
        if (setup)
            y += px(12); // air before the DLSS row
    }

    // Settings > LOOK: PS2, PC-like or the player's own values, the same choice as F2 > Graphics > Look in the game
    // (src/settings/look.h has the values of each)
    void drawLookSettings(App &app, Rect r, float &y)
    {
        namespace look = settings::look;
        eyebrowRow(r, y, tr("LOOK"));
        const look::Look order[] = {look::kPs2, look::kPcLike, look::kOwn};
        const look::Look now = app.lookState().look;
        int pick = static_cast<int>(std::find(order, order + 3, now) - order);
        if (ui::segmented("#look", {r.x, y, std::min(r.w, px(440)), px(theme::tap(38))}, {"PS2", tr("PC-like"), tr("My own")}, pick, !app.gameRunning) &&
            order[pick] != now)
            told(app.setLook(order[pick]));
        y += px(theme::tap(38) + 10);
        para(r, y, now == look::kPs2      ? tr("Motion blur, heat haze, glow and rain grain, as on the PS2.")
                   : now == look::kPcLike ? tr("No blur, haze, glow or grain. Sharper textures and a longer view.")
                                          : tr("Your own graphics settings. Trying a look keeps them."),
             theme::kFaint);
        para(r, y, tr("Picture shape, resolution and frame rate stay the same."), theme::kFaint);
        para(r, y, app.gameRunning ? tr("The game is running. Change this in the game: F2 > Graphics.")
                                   : tr("Each setting is in the game: F2 > Graphics."),
             theme::kFaint);
    }

    // Settings > GRAPHICS (Windows): the renderer, the upscaler and DLSS
    void drawGraphicsSettings(App &app, Rect r, float &y)
    {
        const gfx::Probe &p = app.graphicsProbe();
        if (!p.windows)
            return;
        const gfx::Status st = gfx::dlssStatus(p);
        const bool locked = app.gameRunning;
        eyebrowRow(r, y, tr("GRAPHICS"));
        para(r, y, tr("Applies the next time the game starts."),
             theme::kFaint);

        drawRendererChoice(app, r, y, false);

        fieldLabel(r, y, tr("Upscaler"));
        const bool dlssOffered = gfx::dlssBuiltIn(p);
        std::vector<std::string> names = {tr("Off"), "FSR 1"};
        std::vector<int> values = {gfx::kUpscaleOff, gfx::kUpscaleFsr1};
        if (dlssOffered || p.choices.upscaler == gfx::kUpscaleDlss)
        {
            names.push_back("DLSS");
            values.push_back(gfx::kUpscaleDlss);
        }
        int upscaler = 0;
        for (size_t i = 0; i < values.size(); ++i)
            if (values[i] == p.choices.upscaler)
                upscaler = static_cast<int>(i);
        if (ui::segmented("#gfx-upscaler", {r.x, y, std::min(r.w, px(340)), px(theme::tap(38))}, names, upscaler, !locked))
        {
            gfx::Choices c = p.choices;
            c.upscaler = values[static_cast<size_t>(upscaler)];
            saveChoices(app, c);
        }
        y += px(theme::tap(38) + 10);
        para(r, y, tr("How a smaller picture is scaled up."),
             theme::kFaint);
        dlssStatusLines(app, r, y, st, p);
        if (st.state == gfx::Dlss::Ready) // [sa] P3: DLSS Frame Generation where the NVIDIA files, an RTX card and Vulkan are there (any upscaler)
        {
            fieldLabel(r, y, tr("Frame generation"));
            const int fgValues[] = {0, 2, 3, 4};
            int fg = 0;
            for (int i = 0; i < 4; ++i)
                if (fgValues[i] == p.choices.framegen)
                    fg = i;
            const bool fgFiles = p.fgDllsPresent == gfx::kFrameGenDllCount;
            if (ui::segmented("#gfx-framegen", {r.x, y, std::min(r.w, px(420)), px(theme::tap(38))},
                              {tr("Off"), "DLSS 2x", "DLSS 3x", "DLSS 4x"}, fg, !locked && fgFiles))
            {
                gfx::Choices c = p.choices;
                c.framegen = fgValues[fg]; // with any upscaler (Off, FSR 1, DLSS)
                saveChoices(app, c);
            }
            y += px(theme::tap(38) + 10);
            para(r, y, tr("Best at 60 FPS or more. 3x and 4x need an RTX 50 card."),
                 theme::kFaint);
            para(r, y, tr("V-sync is off while it runs: use a G-Sync or FreeSync display."),
                 theme::kFaint);
            if (!fgFiles)
                para(r, y, trf("Only {0} of {1} frame generation files are there. Download the DLSS files again.",
                               {std::to_string(p.fgDllsPresent), std::to_string(gfx::kFrameGenDllCount)}),
                     theme::kAmber);
            // [sa] NVIDIA Reflex: its own setting, with or without frame generation (the game's default is On)
            fieldLabel(r, y, tr("NVIDIA Reflex"));
            const int reflexNow = p.choices.reflex < 0 ? 1 : std::clamp(p.choices.reflex, 0, 2);
            int reflexPick = reflexNow;
            if (ui::segmented("#gfx-reflex", {r.x, y, std::min(r.w, px(420)), px(theme::tap(38))},
                              {tr("Off"), tr("On"), tr("On + Boost")}, reflexPick, !locked && fgFiles))
            {
                gfx::Choices c = p.choices;
                c.reflex = reflexPick;
                saveChoices(app, c);
            }
            y += px(theme::tap(38) + 10);
            para(r, y, tr("Less input delay on an NVIDIA RTX card. Frame generation turns it on by itself."),
                 theme::kFaint);
        }
        if (locked)
            para(r, y, tr("The game is running. Change these after you quit it."), theme::kFaint);
    }

    // Settings > GRAPHICS (macOS, [sa] M1): the upscaler (Off, FSR 1, MetalFX, MetalFX temporal) and MetalFX frame generation
    void drawMacGraphicsSettings(App &app, Rect r, float &y)
    {
        const gfx::Probe &p = app.graphicsProbe();
        if (!p.mac)
            return;
        const bool locked = app.gameRunning;
        eyebrowRow(r, y, tr("GRAPHICS"));
        para(r, y, tr("Applies the next time the game starts."),
             theme::kFaint);

        fieldLabel(r, y, tr("Upscaler"));
        const std::vector<std::string> names = {tr("Off"), "FSR 1", "MetalFX", tr("MetalFX temporal")};
        const int values[] = {gfx::kUpscaleOff, gfx::kUpscaleFsr1, gfx::kUpscaleMetalFx, gfx::kUpscaleMetalFxTemporal};
        int upscaler = 0;
        for (int i = 0; i < 4; ++i)
            if (values[i] == p.choices.upscaler)
                upscaler = i;
        if (ui::segmented("#gfx-upscaler", {r.x, y, std::min(r.w, px(560)), px(theme::tap(38))}, names, upscaler, !locked))
        {
            gfx::Choices c = p.choices;
            c.upscaler = values[upscaler];
            saveChoices(app, c);
        }
        y += px(theme::tap(38) + 10);
        para(r, y, tr("How a smaller picture is scaled up. MetalFX temporal is sharpest."),
             theme::kFaint);

        fieldLabel(r, y, tr("Frame generation"));
        int fg = p.choices.framegen >= 2 ? 1 : 0;
        if (ui::segmented("#gfx-framegen", {r.x, y, std::min(r.w, px(340)), px(theme::tap(38))}, {tr("Off"), "MetalFX 2x"}, fg, !locked))
        {
            gfx::Choices c = p.choices;
            c.framegen = fg == 1 ? 2 : 0; // with any upscaler
            saveChoices(app, c);
        }
        y += px(theme::tap(38) + 10);
        para(r, y, tr("Adds a frame between two game frames. Needs macOS 26; best at 45 FPS or more."),
             theme::kFaint);
        if (fg == 1) // [sa] the interpolation runs at the window's size: heavy on a Retina-size window, the render resolution helps
            para(r, y, tr("If frame rate drops, set Render resolution to 67 % in the game (F2 > Display)."),
                 theme::kFaint);
        if (locked)
            para(r, y, tr("The game is running. Change these after you quit it."), theme::kFaint);
    }

    // Setup's build step: the Renderer choice, then one optional row, "NVIDIA DLSS (optional, RTX GPUs)" (not on a PC without an RTX card)
    void drawDlssSetupRow(App &app, Rect r, float &y)
    {
        const gfx::Probe &p = app.graphicsProbe();
        const gfx::Status st = gfx::dlssStatus(p);
        if (!p.windows)
            return;
        drawRendererChoice(app, r, y, true);
        if (st.state == gfx::Dlss::NoRtx)
            return;
        eyebrowRow(r, y, tr("NVIDIA DLSS (OPTIONAL, RTX GPUS)"));
        dlssStatusLines(app, r, y, st, p);
        para(r, y, tr("Optional. Also in Settings > Graphics."), theme::kFaint);
    }
}
