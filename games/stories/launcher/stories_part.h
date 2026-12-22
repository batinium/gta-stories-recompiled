// What GTA Stories' launcher has beside the shared one (launcher/model/game_part.h): the GTA Stories tab, both cities at once
// with Liberty City in front (docs/STORIES.md), the packs each game gets from the other's disc before Play, the build type, and
// a mods page of its own (Stories' mods go into the game's own vehicle and weapon slots: tools/mods.py).
#pragma once

#include "model/caps.h"
#include "model/game_part.h"
#include "model/process.h"
#include "model/tasks.h"

#include <memory>
#include <string>
#include <vector>

namespace stories
{
    struct Settings // in launcher.ini
    {
        std::string opt;                    // the build type: lto, none or pgo; "": the build's own choice
        std::string hero = "vic";           // who is played in both cities: vic, toni, or city (each city's own)
        std::string missionBorder = "fail"; // the border while a mission runs: fail (the mission fails) or block
        bool saveSync = true;               // what is saved in Vice City from the joined game goes back to its own card
        bool oneProgram = false;            // both cities in one program (Windows, build.py --oneproc)
    };

    class Part final : public launcher::GamePart
    {
    public:
        const char *tab() const override { return launcher::caps().runsTools ? "GTA Stories" : nullptr; } // a phone plays one city at a time
        void drawTab(launcher::App &app, core::Rect r) override;
        bool readSetting(launcher::App &app, const std::string &key, const std::string &value) override;
        void writeSettings(launcher::App &app, std::vector<std::pair<std::string, std::string>> &out) override;
        float drawSettings(launcher::App &app, core::Rect r) override;
        void update(launcher::App &app) override;
        bool taskEnded(launcher::App &app, const launcher::Task &t) override;
        bool takeDisc(launcher::App &app, const std::filesystem::path &path, const launcher::DiscResult &disc) override;
        void buildArgs(launcher::App &app, const core::Title &title, std::vector<std::string> &args) override;
        bool beforePlay(launcher::App &app, int slot) override;
        bool drawPlay(launcher::App &app, core::Rect big, std::string &below) override;
        bool canStart(launcher::App &app, std::string &error) override;
        void changeLaunch(launcher::App &app, launcher::GameLaunch &launch) override;
        bool endsWhole(launcher::App &app) override { return app.partTab; } // the hidden city ends with the one in front
        std::function<launcher::modsnative::Outcome(const std::vector<std::string> &)> modsTool(launcher::App &app) override;
        bool drawMods(launcher::App &app, core::Rect r) override;
        bool installMods(launcher::App &app, const std::vector<std::filesystem::path> &paths) override;
        bool drawBackdrop(core::Rect r, float hero, bool alive) override;
        bool drawLogo(core::Rect r) override;

        Settings settings;

        // the check of Vice City Stories for the tab (the open title underneath is Liberty City Stories, checked by the launcher)
        launcher::Json vice;
        bool viceChecking = false, viceDone = false;
        void checkVice(launcher::App &app, bool cached);

        // "Build and play": each city that needs it built one after the other (the build tools first when they are missing)
        bool building() const { return m_plan.active; }
        void startBuild(launcher::App &app, bool thenPlay);
        bool toolsNeeded(const launcher::App &app) const;

        // the packs: what the last look at them said
        launcher::Json packs;
        std::string packsNote;

        bool oneProgramAvailable(const launcher::App &app) const;
        void makeSwimPack(launcher::App &app);

    private:
        struct Plan
        {
            bool active = false, play = false, started = false;
            std::vector<std::string> steps; // "tools", or a title's id
            size_t index = 0;
        };
        Plan m_plan;
        bool stepBuild(launcher::App &app); // true: all built, and Play was asked for
        bool needsBuild(const launcher::App &app, const std::string &id) const;

        std::unique_ptr<launcher::Process> m_doctor;
        std::vector<std::string> m_doctorOut;

        int m_playAfter = -1; // the save slot to start with once the packs are ready; -1: no Play waits
        bool m_packsDone = false;
    };

    Part &part();
}

namespace screens
{
    void drawStoriesBackdrop(core::Rect r, float hero, bool alive, float joined); // screens/backdrop.cpp
    void storiesLogo(core::Rect box, bool rounded = true);                         // screens/logo.cpp
}
