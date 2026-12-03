// [offline] The "Manual setup" sheet: the files the build downloads, for when an antivirus, a proxy or a company network
// blocks them. Each row names the file, the folder it goes in and whether it is there, with buttons to open the folder
// (made first) and to copy the address. The list is generated from the build tools' pins (model/offline_data.h, made by
// tools/offline_kit.py gen); the page checks the file system only, no hashes (the kit's `status --full` does).
// The design comes from the SA fork of this launcher (GPL-3.0, gothamor's launcher lineage).
#include "shell.h"

#include "model/offline.h"
#include "model/system.h"

#include <cstring>
#include <filesystem>
#include <set>
#include <string>

namespace screens
{
    using namespace render;
    using ui::ButtonStyle;

    namespace
    {
        bool g_phoneOpen = false;           // the phone's tools are folded until asked for
        std::set<std::string> g_showAddress; // ids whose address is shown as text (no clipboard tool on this system)

        void section(Rect r, float &y, std::string_view title)
        {
            ui::eyebrow(r.x, y, theme::kFaint, title);
            y += px(24);
        }

        void text(Rect r, float &y, std::string_view t, Color c = theme::kDim)
        {
            y += ui::paragraph(kFontBody, px(theme::kBody), {r.x, y, r.w, 0}, c, t) + px(8);
        }

        // one entry as a card; returns its height
        void entryCard(App &app, Rect r, float &y, const launcher::offline::EntryData &e, const launcher::offline::Dirs &dirs, int index)
        {
            using namespace launcher::offline;
            const bool deps = !std::strcmp(e.kind, "deps");
            const State state = stateOf(e, dirs);
            const std::filesystem::path folder = dirOf(dirs, e);
            const std::string folderText = launcher::pathText(folder);
            const bool showAddress = g_showAddress.count(e.id) > 0;
            const std::string address = deps ? std::string(e.command) : std::string(e.url);

            const float pad = px(14), inner = r.w - 2 * pad, small = px(theme::kSmall);
            const float titleH = px(24);
            const float whyH = ui::paragraphHeight(kFontBody, small, inner, e.why);
            const float fileH = ui::paragraphHeight(kFontBody, small, inner, std::string("File: ") + e.filename);
            const float folderH = ui::paragraphHeight(kFontBody, small, inner, "Folder: " + folderText);
            const float addrH = showAddress ? ui::paragraphHeight(kFontBody, small, inner, address) + px(4) : 0;
            const float height = pad + titleH + whyH + fileH + folderH + addrH + px(14) + px(38) + pad;

            const Rect box{r.x, y, r.w, height};
            ui::card(box, 0, state == State::Missing ? theme::kAmber : theme::kTeal);
            float cy = box.y + pad;
            const char *tag = stateText(state);
            const float tw = ui::pillWidth(tag);
            ui::label(kFontSemibold, px(theme::kBody), {box.x + pad, cy, inner - tw - px(8), titleH}, theme::kText, e.title);
            ui::pill({box.right() - pad - tw, cy + px(1), tw, px(22)}, tag, state == State::Missing ? theme::kAmber : theme::kTeal);
            cy += titleH;
            cy += ui::paragraph(kFontBody, small, {box.x + pad, cy, inner, 0}, theme::kDim, e.why);
            cy += ui::paragraph(kFontBody, small, {box.x + pad, cy, inner, 0}, theme::kFaint, std::string("File: ") + e.filename);
            cy += ui::paragraph(kFontBody, small, {box.x + pad, cy, inner, 0}, theme::kFaint, "Folder: " + folderText);
            if (showAddress)
                cy += ui::paragraph(kFontBody, small, {box.x + pad, cy + px(4), inner, 0}, theme::kText, address) + px(4);
            cy += px(14);

            float x = box.x + pad;
            const std::string openLabel = "Open folder##" + std::to_string(index);
            const float ow = ui::buttonWidth("Open folder", theme::icon::kFolder);
            if (ui::button(openLabel, {x, cy, ow, px(38)}, ButtonStyle::Secondary, theme::icon::kFolder))
            {
                std::error_code ec;
                std::filesystem::create_directories(folder, ec);
                launcher::openFolder(folder);
            }
            x += ow + px(8);
            const char *copy = deps ? "Copy command" : "Copy address";
            const std::string copyLabel = std::string(copy) + "##" + std::to_string(index);
            if (ui::button(copyLabel, {x, cy, ui::buttonWidth(copy, theme::icon::kLink), px(38)}, ButtonStyle::Secondary,
                           theme::icon::kLink))
            {
                if (launcher::copyText(address))
                    toast(deps ? "Command copied" : "Address copied");
                else
                    g_showAddress.insert(e.id); // no clipboard tool: the text is shown instead
            }
            (void)app;
            y += height + px(12);
        }

        void group(App &app, Rect r, float &y, const char *group, const char *title, const launcher::offline::Dirs &dirs, bool &open,
                   bool foldable)
        {
            using namespace launcher::offline;
            int shown = 0, there = 0;
            for (const EntryData *e : entriesHere())
                if (!std::strcmp(e->group, group))
                {
                    ++shown;
                    there += stateOf(*e, dirs) != State::Missing;
                }
            if (!shown)
                return;
            const std::string heading = std::string(title) + "  (" + std::to_string(there) + " of " + std::to_string(shown) + " there)";
            if (foldable)
            {
                const std::string label = heading + "##fold";
                if (ui::button(label, {r.x - px(4), y, r.w + px(8), px(36)}, ButtonStyle::Ghost,
                               open ? theme::icon::kChevronDown : theme::icon::kChevronRight))
                    open = !open;
                y += px(44);
                if (!open)
                    return;
            }
            else
                section(r, y, heading);
            for (const EntryData *e : entriesHere())
                if (!std::strcmp(e->group, group))
                    entryCard(app, r, y, *e, dirs, int(e - launcher::offline::kEntries));
        }
    }

    void showManualPhone() { g_phoneOpen = true; }

    float drawManualSetup(App &app, Rect r)
    {
        float y = r.y;
        // [android] the phone's tools: link, download, put it HERE, press Check again
        if (g_phoneOpen)
        {
            section(r, y, "FOR THE PHONE: THE ANDROID TOOLS");
            text(r, y, "1. Open the link of a file below (Copy address, paste it into a browser).  2. Download it.  3. Put it in the "
                       "folder written under it (Open folder makes it and shows it).  4. When the files are there, choose Check again.");
            text(r, y, "The Android NDK, CMake, the platform and platform-tools (adb) are not single files: Google's sdkmanager (inside the "
                       "command-line tools below) installs them. With the command-line tools in place, \"Set up the Android tools\" on the "
                       "Mobile page runs sdkmanager for you; if your network blocks Google's servers, run it on a network that doesn't "
                       "and copy the android-sdk folder shown here. No file is shared by this project: they all come from their makers.",
                 theme::kFaint);
            if (ui::button("Check again##phonecheck", {r.x, y, ui::buttonWidth("Check again", theme::icon::kRefresh), px(38)},
                           ButtonStyle::Primary, theme::icon::kRefresh, !app.busy()))
            {
                app.mobileDoctorAsked = false;
                app.startPhoneStatus();
                shell.sheet = Sheet::Mobile;
            }
            y += px(54);
        }
        const launcher::offline::Dirs dirs = launcher::offline::dirsFor(app);
        text(r, y, "When a download is blocked, the build stops with a network or certificate error. Save the files below by hand "
                   "(copy the address into a browser) in the folder shown. The next build uses them and does not go online for them.");
        text(r, y, std::string("This system: ") + launcher::offline::platformName() + ". A file with the wrong checksum is ignored.",
             theme::kFaint);
        // the release carries its own Python (python\python.exe on Windows): `python` is not on the PATH there
        const std::string py = app.pythonText.empty() ? std::string("python") : app.pythonText;
        text(r, y, "Check every file, or carry them all from a PC that can download: tools/offline_kit.py (status --full, make KIT_FOLDER, "
                   "install KIT_FOLDER), run with this Python: " + py + ". More: docs/OFFLINE_SETUP.md.",
             theme::kFaint);
        y += px(6);
        bool unused = true;
        group(app, r, y, "tools", "BUILD TOOLS", dirs, unused, false);
        group(app, r, y, "libs", "LIBRARIES", dirs, unused, false);
        group(app, r, y, "phone", "ANDROID BUILD TOOLS (ONLY FOR THE PHONE)", dirs, g_phoneOpen, true);
        std::error_code ec;
        if (std::filesystem::is_regular_file(app.root / "docs" / "OFFLINE_SETUP.md", ec))
            if (ui::button("Open the full list", {r.x, y, ui::buttonWidth("Open the full list", theme::icon::kDocument), px(38)},
                           ButtonStyle::Ghost, theme::icon::kDocument))
                launcher::openFile(app.root / "docs" / "OFFLINE_SETUP.md");
        y += px(48);
        return y;
    }
}
