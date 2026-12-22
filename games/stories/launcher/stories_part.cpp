#include "stories_part.h"

#include "model/tasks_internal.h"
#include "screens/shell.h"

#ifdef __ANDROID__
#include "model/android_bridge.h"
#endif

#include <algorithm>

namespace fs = std::filesystem;

namespace launcher
{
    // shared-ok: the one function a game with a part of its own defines (model/game_part.h)
    GamePart &gamePart() { return stories::part(); }
}

namespace stories
{
    using launcher::App;
    using launcher::Json;
    using launcher::pathText;
    using launcher::toolPath;
    using launcher::os::exeName;

    namespace
    {
        const core::Title &lcs() { return *core::titleById("lcs"); }
        const core::Title &vcs() { return *core::titleById("vcs"); }

        bool there(const fs::path &p)
        {
            std::error_code ec;
            return fs::is_regular_file(p, ec);
        }
    }

    Part &part()
    {
        static Part one;
        return one;
    }

    // ---- launcher.ini ----------------------------------------------------------------------------------------------
    bool Part::readSetting(App &app, const std::string &key, const std::string &value)
    {
        auto oneOf = [&](std::string &into, std::initializer_list<const char *> good) {
            if (std::find(good.begin(), good.end(), value) != good.end())
                into = value;
            return true;
        };
        if (key == "opt")
            return oneOf(settings.opt, {"", "none", "lto", "pgo"});
        if (key == "stories_hero")
            return oneOf(settings.hero, {"vic", "toni", "city"});
        if (key == "stories_mission_border")
            return oneOf(settings.missionBorder, {"fail", "block"});
        if (key == "stories_save_sync")
            return settings.saveSync = value != "0", true;
        if (key == "stories_one_program")
            return settings.oneProgram = value == "1", true;
        if (key == "stories_both") // the switch from before the tab: on, with Liberty City shown, it was this tab
        {
            if (value == "1" && core::openTitle().id == std::string_view("lcs"))
                app.partTab = true;
            return true;
        }
        return false;
    }

    void Part::writeSettings(App &, std::vector<std::pair<std::string, std::string>> &out)
    {
        out.insert(out.end(), {{"opt", settings.opt},
                               {"stories_hero", settings.hero},
                               {"stories_mission_border", settings.missionBorder},
                               {"stories_save_sync", settings.saveSync ? "1" : "0"},
                               {"stories_one_program", settings.oneProgram ? "1" : "0"}});
    }

    // ---- the check of Vice City ------------------------------------------------------------------------------------
    void Part::checkVice(App &app, bool cached)
    {
        if (m_doctor || !app.toolsProblem.empty() || app.python.empty())
            return;
        if (cached && !viceDone) // the last answer first, as the launcher does for the open title
        {
            bool ok = false;
            const Json last = Json::parse(launcher::readFile(app.titleBuild(vcs()) / "launcher_state.json"), &ok);
            if (ok && last.isObject())
                vice = last;
        }
        std::vector<std::string> argv = app.python;
        argv.insert(argv.end(), {"-I", "-X", "utf8", toolPath(app.root, "doctor.py"), "--game", vcs().id, "--json"});
        if (const fs::path disc = app.knownDisc(vcs()); !disc.empty())
            argv.insert(argv.end(), {"--iso", pathText(disc)});
        launcher::Process::Options options;
        options.cwd = app.root;
        options.env = {{"PYTHONUTF8", "1"}, {"PYTHONIOENCODING", "utf-8"}};
        m_doctor = std::make_unique<launcher::Process>();
        m_doctorOut.clear();
        std::string error;
        viceChecking = m_doctor->start(argv, options, error);
        if (!viceChecking)
        {
            m_doctor.reset();
            viceDone = true;
        }
    }

    void Part::update(App &app)
    {
        if (m_doctor)
        {
            const bool ended = !m_doctor->running();
            for (std::string &line : m_doctor->takeLines())
                m_doctorOut.push_back(std::move(line));
            if (ended)
            {
                vice = Json();
                for (auto it = m_doctorOut.rbegin(); it != m_doctorOut.rend() && !vice.isObject(); ++it)
                    if (bool ok = false; !it->empty() && it->front() == '{')
                        if (const Json answer = Json::parse(*it, &ok); ok)
                            vice = answer;
                viceChecking = false;
                viceDone = true;
                m_doctor.reset();
            }
        }
        if (screens::shell.options.demo.empty() && app.partTab && !viceDone && !viceChecking)
            checkVice(app, true);
        if (stepBuild(app))
            screens::play(app);
        if (m_playAfter >= 0 && !app.busy()) // the packs are done, made or not: Play goes on
        {
            const int slot = m_playAfter;
            m_playAfter = -1;
            m_packsDone = true;
            screens::play(app, nullptr, slot);
            m_packsDone = false;
        }
    }

    // ---- the discs -------------------------------------------------------------------------------------------------
    bool Part::takeDisc(App &app, const fs::path &path, const launcher::DiscResult &disc)
    {
        if (!app.partTab)
            return false;
        const core::Title &title = *core::titleById(disc.game);
        if (app.rememberDisc(title, path))
            app.say(trf("Disc verified: {0}", {title.title}));
        m_doctor.reset(); // a check still out did not know it
        viceChecking = false;
        checkVice(app, false);
        return true;
    }

    // ---- building --------------------------------------------------------------------------------------------------
    void Part::buildArgs(App &, const core::Title &title, std::vector<std::string> &args)
    {
        if (settings.opt.empty())
            return;
        // the tuned build plays Vice City Stories to learn: there is no such run for Liberty City Stories yet
        const bool tuned = settings.opt == "pgo" && title.id != std::string_view("vcs");
        args.insert(args.end(), {"--opt", tuned ? "lto" : settings.opt});
    }

    bool Part::needsBuild(const App &app, const std::string &id) const
    {
        const Json &report = id == "vcs" ? vice : app.doctor;
        // no answer: a build that has nothing to do is quick
        return !report.isObject() || !report["build"]["built"].boolean() || !report["build"]["current"].boolean();
    }

    bool Part::toolsNeeded(const App &app) const
    {
        return app.doctor.isObject() && (!app.doctor["compiler"]["ok"].boolean() || !app.doctor["downloads"]["ok"].boolean());
    }

    void Part::startBuild(App &app, bool thenPlay)
    {
        if (app.busy() || app.gameRunning || m_plan.active || app.knownDisc(lcs()).empty() || app.knownDisc(vcs()).empty())
            return;
        Plan plan;
        plan.active = true;
        plan.play = thenPlay;
        for (const core::Title &t : core::kTitles)
            if (needsBuild(app, t.id))
                plan.steps.push_back(t.id);
        if (!plan.steps.empty() && toolsNeeded(app))
            plan.steps.insert(plan.steps.begin(), "tools");
        app.dismissTask();
        m_plan = plan;
    }

    bool Part::stepBuild(App &app)
    {
        Plan &p = m_plan;
        if (!p.active || app.busy())
            return false;
        if (const launcher::Task *t = app.task.get())
        {
            if (!p.started || (t->kind != "build" && t->kind != "tools"))
                return false; // another task's end is on screen
            if (t->cancelled)
                p = Plan(); // its card says so
            if (!t->ok())
                return false; // its error card: "Try again" goes on from here
            app.dismissTask();
            p.started = false;
            ++p.index;
        }
        else if (p.started) // the error card was closed
        {
            p = Plan();
            return false;
        }
        if (p.index >= p.steps.size())
        {
            const bool play = p.play;
            p = Plan();
            return play;
        }
        if (p.steps[p.index] == "tools")
            app.startInstallTools();
        else
            app.startBuildOf(*core::titleById(p.steps[p.index]));
        p.started = true;
        return false;
    }

    // ---- the packs -------------------------------------------------------------------------------------------------
    bool Part::taskEnded(App &app, const launcher::Task &t)
    {
        if (t.kind == "build" && viceDone)
        {
            m_doctor.reset();
            viceChecking = false;
            checkVice(app, false);
        }
        if (t.kind != "packs")
            return false;
        packs = t.result; // a pack that can't be made never stops the game: it plays without it
        packsNote.clear();
        const Json &failed = t.result["failed"], &built = t.result["built"];
        if (!t.ok() && !t.cancelled)
            packsNote = trf("The packs couldn't be checked, so the game plays without them: {0}", {t.errorMessage});
        else if (failed.size())
            packsNote = trf("The game plays without {0}: {1}", {failed[0]["title"].str(), failed[0]["message"].str()});
        if (!packsNote.empty())
            app.say(packsNote);
        else if (built.size())
            app.say(trf("Made from your disc: {0}", {built[0]["title"].str()}));
        if (t.cancelled)
            m_playAfter = -1;
        return true;
    }

    bool Part::beforePlay(App &app, int slot)
    {
        if (m_packsDone || app.gameRunning || !launcher::caps().runsTools)
            return false;
        if (m_playAfter >= 0)
            return true; // pressed twice
        if (app.busy() || app.python.empty() || !there(toolPath(app.root, "stories_auto.py")))
            return false;
        const fs::path l = app.knownDisc(lcs()), v = app.knownDisc(vcs());
        if ((app.gameId == "vcs" ? l : v).empty()) // they are made from the other game's disc
            return false;
        std::vector<std::string> args = {toolPath(app.root, "stories_auto.py"), "--for", app.partTab ? "stories" : app.gameId};
        if (!l.empty())
            args.insert(args.end(), {"--lcs-iso", pathText(l)});
        if (!v.empty())
            args.insert(args.end(), {"--vcs-iso", pathText(v)});
        app.dismissTask();
        app.runTool("packs", tr("Getting the packs ready"), args);
        if (!app.busy())
            return false;
        m_playAfter = slot;
        return true;
    }

    // the phone's app has no Python: ModStore.java does what tools/mods.py does, with the same answers
    std::function<launcher::modsnative::Outcome(const std::vector<std::string> &)> Part::modsTool(App &app)
    {
#ifdef __ANDROID__
        std::vector<std::string> start = {"mods", app.gameId, pathText(app.modsFolder().parent_path())};
        return [start](const std::vector<std::string> &args) {
            std::vector<std::string> all = start;
            all.insert(all.end(), args.begin(), args.end());
            launcher::modsnative::Outcome out;
            out.json = launcher::android::gameTool(all);
            const Json answer = Json::parse(out.json, &out.ok);
            if (out.ok && answer["error"].str().empty())
                return out;
            out.ok = false;
            out.errorCode = answer["error"].str();
            out.errorMessage = answer["message"].str();
            return out;
        };
#else
        (void)app;
        return {};
#endif
    }

    void Part::makeSwimPack(App &app)
    {
        app.modsNote.clear();
        app.runTool("mods", tr("Making the swim animations"),
                    {toolPath(app.root, "stories_auto.py"), "--for", "lcs", "--only", "swim", "--force", "--vcs-iso", pathText(app.knownDisc(vcs()))});
    }

    // ---- both cities ------------------------------------------------------------------------------------------------
    bool Part::oneProgramAvailable(const App &app) const
    {
        const fs::path dir = app.build / "oneproc";
        return launcher::os::kWindows && there(dir / "lcs" / "lcs_game.dll") && there(dir / "vcs" / "vcs_game.dll") && there(dir / "lcs" / "stories.exe");
    }

    bool Part::canStart(App &app, std::string &error)
    {
        for (const core::Title &t : core::kTitles)
        {
            if (app.knownDisc(t).empty())
                error = trf("Choose the {0} disc first", {t.title});
            else if (!there(app.titleBuild(t) / exeName(t.program)))
                error = trf("Build {0} first", {t.title});
            if (!error.empty())
                return false;
        }
        return true;
    }

    // tools/stories.py starts Liberty City shown and Vice City hidden behind it, and ends when Liberty City does
    void Part::changeLaunch(App &app, launcher::GameLaunch &launch)
    {
        if (!app.partTab || app.python.empty())
            return;
        launch.exe = launcher::pathFrom(app.python[0]);
        launch.args.assign(app.python.begin() + 1, app.python.end());
        launch.args.insert(launch.args.end(), {"-I", toolPath(app.root, "stories.py"), "--lcs-iso", pathText(app.knownDisc(lcs())),
                                               "--vcs-iso", pathText(app.knownDisc(vcs()))});
        if (settings.oneProgram && oneProgramAvailable(app))
            launch.args.push_back("--oneproc");
        launch.cwd = app.root;
        launch.outputFile = app.gameBuild() / "run" / "launcher_stories.log";
        launch.env.push_back({"STORIES_HERO", settings.hero});
        launch.env.push_back({"STORIES_DW_MISSION_BORDER", settings.missionBorder});
        if (!settings.saveSync)
            launch.env.push_back({"STORIES_SAVE_SYNC", "0"});
    }

    // ---- the pictures ----------------------------------------------------------------------------------------------
    bool Part::drawBackdrop(core::Rect r, float hero, bool alive)
    {
        const App *app = screens::shell.app;
        const float want = app && app->partTab ? 1.0f : 0.0f;
        static float joined = want;
        ui::animate(joined, want, 9);
        screens::drawStoriesBackdrop(r, hero, alive, joined);
        return true;
    }

    bool Part::drawLogo(core::Rect r)
    {
        screens::storiesLogo(r);
        return true;
    }
}
