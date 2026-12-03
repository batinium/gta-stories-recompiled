// [android] The runners behind the Mobile page (screens/mobile.cpp): building the Android app, the signing key, installing
// over a cable, and the iPhone / iPad steps (tools/ios.py). Each is one tool run as a Task, like everything the launcher
// does; the quiet questions (phone.py status, android.py doctor, ...) chain one after the other and never take the window.
// Adapted from gta-sa-ps2-recomp (launcher/model/tasks_tools.cpp and tasks_core.cpp, same author, GPL-3.0): the same
// commands and the same shapes of their answers (see mobile_flow.h).
#include "mobile_flow.h"
#include "os.h"
#include "system.h"
#include "tasks.h"

#include <fstream>

namespace fs = std::filesystem;

namespace launcher
{
    namespace
    {
        std::string tool(const fs::path &root, const char *name) { return pathText(root / "tools" / name); }

        // the answer of a quiet tool: its @vcs result event when it has one of the keys, else the last JSON line it printed
        // (`--json` tools print the answer itself, and exit 1 when something is missing: that is an answer, not a failure)
        Json answerOf(const Task &t, std::initializer_list<const char *> keys)
        {
            if (t.result.isObject())
                for (const char *k : keys)
                    if (t.result.has(k))
                        return t.result;
            for (auto it = t.log.rbegin(); it != t.log.rend(); ++it)
            {
                if (it->empty() || ((*it)[0] != '{' && (*it)[0] != '['))
                    continue;
                bool ok = false;
                Json j = Json::parse(*it, &ok);
                if (ok)
                    return j;
            }
            return {};
        }
    }

    bool App::toolPresent(const char *name) const
    {
        std::error_code ec;
        return fs::is_regular_file(root / "tools" / name, ec);
    }

    bool App::mobileKind(const std::string &kind)
    {
        return kind.rfind("phone_", 0) == 0 || kind.rfind("android_", 0) == 0 || kind.rfind("ios_", 0) == 0;
    }

    bool App::mobileQuiet(const std::string &kind)
    {
        return kind == "phone_status" || kind == "phone_selected" || kind == "phone_select" || kind == "android_doctor" ||
               kind == "android_keystatus" || kind == "ios_devices" || kind == "ios_status";
    }

    void App::runMobile(const std::string &kind, const std::string &title, std::vector<std::string> args)
    {
        if (busy())
            return;
        if (!mobileQuiet(kind)) // a quiet question changes neither what Try again repeats nor the line about the last step
        {
            m_retry = {kind, title, args};
            mobileNote.clear();
        }
        runTool(kind, title, args);
    }

    bool App::retryMobile()
    {
        if (m_retry.kind.empty() || busy())
            return false;
        const MobileRetry again = m_retry;
        runMobile(again.kind, again.title, again.args);
        if (busy() && !mobileQuiet(again.kind))
            keepAwake(true);
        return true;
    }

    void App::startTaskTest(const std::string &script, const std::string &kind)
    {
        runTool(kind, "A fake step", {script});
    }

    // ---- Android ----
    void App::startPhoneStatus()
    {
        if (busy())
            return;
        phoneAsked = true;
        mobileError.clear();
        if (mobileFixture)
            return; // canned answers (tests, screenshots): no tool is asked
        if (!toolPresent("phone.py"))
        {
            phone = Json();
            mobileError = "tools/phone.py is not in this folder: update the program (Settings) to get the Mobile page's tools.";
            return;
        }
        std::vector<std::string> args = {tool(root, "phone.py"), "status", "--json"};
        if (!apkPath.empty())
            args.insert(args.end(), {"--apk", apkPath});
        runMobile("phone_status", "Looking for the phone", args);
    }

    void App::startAndroidBuild()
    {
        runMobile("android_apk", "Building the Android app", {tool(root, "android.py"), "build", "--progress", "json"});
        if (busy())
            keepAwake(true);
    }

    void App::startAndroidSetup(bool acceptLicences)
    {
        std::vector<std::string> args = {tool(root, "android.py"), "setup", "--json", "--progress", "json"};
        if (acceptLicences)
            args.push_back("--accept-licences"); // only from the button that says "I accept: install" (never automatic)
        runMobile("android_setup", "Setting up the Android tools", args);
        if (busy())
            keepAwake(true);
    }

    void App::startKeyCreate()
    {
        runMobile("android_key", "Making your signing key", {tool(root, "android.py"), "keygen", "--auto", "--json"});
    }

    void App::startKeyBackup(const fs::path &folder)
    {
        runMobile("android_keybackup", "Backing up your signing key", {tool(root, "android.py"), "key-backup", "--to", pathText(folder)});
    }

    // the key is made for the player when there is none (the app is signed with it: an update must carry the same one)
    void App::startMobileInstall()
    {
        const mobile::Key key = mobile::keyOf(mobileKey, mobileDoctor);
        if (key.known && !key.present)
        {
            m_installAfterKey = true;
            startKeyCreate();
            if (!busy())
                m_installAfterKey = false;
            return;
        }
        startPhoneInstall();
    }

    void App::startPhoneInstall()
    {
        // phone.py install puts the app on the phone's main user (adb install --user 0) and the game pack next to it
        std::vector<std::string> args = {tool(root, "phone.py"), "install"};
        if (!apkPath.empty())
            args.insert(args.end(), {"--apk", apkPath});
        if (!phoneChosen.empty())
            args.insert(args.end(), {"--serial", phoneChosen});
        runMobile("phone_install", "Installing on the phone", args);
        if (busy())
            keepAwake(true);
    }

    void App::startPhoneCopy(const fs::path &folder)
    {
        runMobile("phone_copy", "Copying the app and the game pack", {tool(root, "phone.py"), "copy-to", pathText(folder)});
    }

    void App::startPhoneOpen()
    {
        std::vector<std::string> args = {tool(root, "phone.py"), "open"};
        if (!phoneChosen.empty())
            args.insert(args.end(), {"--serial", phoneChosen});
        runMobile("phone_open", "Opening the app on the phone", args);
    }

    void App::startPhoneLog() { runMobile("phone_log", "The phone's log", {tool(root, "phone.py"), "log"}); }

    void App::startPhoneSelect(const std::string &serial)
    {
        phoneChosen = serial;
        runMobile("phone_select", "Remembering the phone", {tool(root, "phone.py"), "select", "--platform", "android", "--id", serial, "--json"});
    }

    // ---- iPhone / iPad (tools/ios.py, written against gta-sa-ps2-recomp's contract; the page says "not available" without it) ----
    void App::startIosStatus()
    {
        if (busy())
            return;
        iosAsked = true;
        if (mobileFixture || !toolPresent("ios.py"))
            return;
        runMobile("ios_status", "Checking Xcode, signing and the device", {tool(root, "ios.py"), "setup", "--progress", "json"});
    }

    void App::startIosProvision()
    {
        runMobile("ios_status", "Creating the app's provisioning profile", {tool(root, "ios.py"), "setup", "--provision", "--progress", "json"});
    }

    void App::startIosSelect(const std::string &id, const std::string &name)
    {
        iosChosen = id;
        std::vector<std::string> args = {tool(root, "phone.py"), "select", "--platform", "ios", "--id", id, "--json"};
        if (!name.empty())
            args.insert(args.end(), {"--name", name});
        runMobile("phone_select", "Remembering the device", args);
    }

    void App::startIosBuild()
    {
        prefillIosDiscs();
        std::vector<std::string> args = {tool(root, "ios.py"), "build"};
        for (const char *game : {"vcs", "lcs"}) // one app, a library for each game whose disc was chosen
            if (const auto it = iosDiscs.find(game); it != iosDiscs.end())
                args.push_back(pathText(it->second));
        args.insert(args.end(), {"--progress", "json"});
        if (!iosOpt.empty())
            args.insert(args.end(), {"--opt", iosOpt});
        runMobile("ios_build", "Building for iPhone / iPad", args);
        if (busy())
            keepAwake(true);
    }

    void App::startIosInstall()
    {
        std::vector<std::string> args = {tool(root, "ios.py"), "install", "--progress", "json"};
        if (!iosOpt.empty())
            args.insert(args.end(), {"--opt", iosOpt});
        if (!iosChosen.empty())
            args.insert(args.end(), {"--device", iosChosen});
        runMobile("ios_install", "Installing on the iPhone / iPad", args);
    }

    void App::startIosRun()
    {
        std::vector<std::string> args = {tool(root, "ios.py"), "run", "--progress", "json"};
        if (!iosChosen.empty())
            args.insert(args.end(), {"--device", iosChosen});
        runMobile("ios_run", "Opening the game on the device", args);
    }

    void App::startIosPushDisc(const std::string &game)
    {
        const auto it = iosDiscs.find(game);
        if (it == iosDiscs.end())
            return;
        std::vector<std::string> args = {tool(root, "ios.py"), "push-disc", pathText(it->second), "--game", game, "--progress", "json"};
        if (!iosChosen.empty())
            args.insert(args.end(), {"--device", iosChosen});
        runMobile("ios_disc", std::string("Copying ") + gameTitle(game) + "'s disc to the iPhone / iPad", args);
        if (busy())
            keepAwake(true);
    }

    DiscResult App::chooseIosDisc(const fs::path &path)
    {
        const DiscResult result = checkDisc(path);
        if (result.ok && (result.game == "vcs" || result.game == "lcs"))
        {
            iosDiscs[result.game] = path;
            iosBuilt = iosInstalledRun = false; // what is built and on the device has other games in it
        }
        return result;
    }

    void App::forgetIosDisc(const std::string &game)
    {
        if (iosDiscs.erase(game))
            iosBuilt = iosInstalledRun = false;
    }

    // The discs Setup / the game tabs already know are the page's starting point: the person sees them and can change them
    void App::prefillIosDiscs()
    {
        if (iosDiscsPrefilled || mobileFixture)
            return;
        iosDiscsPrefilled = true;
        for (const char *game : {"vcs", "lcs"})
            if (iosDiscs.count(game) == 0)
                if (const fs::path known = knownDisc(game); !known.empty())
                    iosDiscs[game] = known;
    }

    void App::startIosLog() { runMobile("ios_log", "The iPhone / iPad's log", {tool(root, "ios.py"), "log", "--progress", "json"}); }

    // ---- what a finished task changes ----
    // true: dealt with (the task is gone); false: the normal flow goes on (an error card, a done card)
    bool App::finishMobileTask(Task &t)
    {
        const std::string kind = t.kind;
        if (!mobileKind(kind))
            return false;

        // the game pack the page's own "Prepare the game pack" made: it counts without phone.py having to know the folder
        if (kind == "android_pack" && t.ok())
        {
            mobilePackFile = t.result["file"].str();
            phoneAsked = false;
            phoneInstalledRun = false;
            return false; // its own done card (the warning that it holds your game)
        }
        if (kind == "android_pack")
            return false;

        // ---- the quiet questions: a failure is said on the page, never as an error card ----
        if (mobileQuiet(kind))
        {
            const std::string code = t.errorCode, message = t.errorMessage;
            if (kind == "phone_status")
            {
                phone = answerOf(t, {"devices", "apk", "sdk"});
                task.reset();
                if (!phone.isObject())
                    mobileError = message.empty() ? "tools/phone.py status gave no answer. Open the log or try again." : message;
                else if (!mobileDoctorAsked)
                {
                    mobileDoctorAsked = true;
                    runMobile("android_doctor", "Checking this computer for Android", {tool(root, "android.py"), "doctor", "--json"});
                }
            }
            else if (kind == "android_doctor")
            {
                mobileDoctor = answerOf(t, {"items", "missing"}); // null in an older tools folder: the status alone then says it
                task.reset();
                runMobile("android_keystatus", "Looking for your signing key", {tool(root, "android.py"), "key-status", "--json"});
            }
            else if (kind == "android_keystatus")
            {
                mobileKey = answerOf(t, {"exists"});
                task.reset();
                if (toolPresent("phone.py"))
                    runMobile("phone_selected", "Looking up the phone you chose", {tool(root, "phone.py"), "selected", "--json"});
            }
            else if (kind == "phone_selected")
            {
                // {android: {id, name, present} | null, ios: {id, name} | null}: what phone.py select remembered
                const Json j = answerOf(t, {"android", "ios"});
                if (phoneChosen.empty() && j["android"]["present"].boolean())
                    phoneChosen = j["android"]["id"].str();
                if (iosChosen.empty())
                    iosChosen = j["ios"]["id"].str();
                task.reset();
            }
            else if (kind == "phone_select")
            {
                task.reset();
                phoneAsked = false;
            }
            else if (kind == "ios_status")
            {
                ios = t.result.isObject() && t.result.has("result") ? t.result : Json();
                if (!ios.isObject() && !code.empty())
                    ios = Json::parse("{\"result\":\"error\"}");
                iosLines.assign(t.log.begin(), t.log.end());
                task.reset();
                if (!code.empty() && code != "python_failed")
                    mobileError = message;
                runMobile("ios_devices", "Looking for iPhones and iPads", {tool(root, "ios.py"), "devices", "--progress", "json"});
            }
            else // ios_devices: {"devices": [...]} as an event, or the plain list (--json)
            {
                iosDevices = t.result.has("devices") ? t.result["devices"] : answerOf(t, {"devices"});
                task.reset();
            }
            return true;
        }

        if (!t.ok())
        {
            if (kind == "android_key")
                m_installAfterKey = false;
            return false; // the error card, with Try again (retryMobile)
        }

        // ---- what went well and ends quietly: the page comes back with a line about it ----
        if (kind == "android_key")
        {
            mobileNote = "Your signing key is made. Back it up now (Back up the key): without it, nobody can update your app.";
            task.reset();
            mobileDoctorAsked = false;
            if (m_installAfterKey)
            {
                m_installAfterKey = false;
                startPhoneInstall();
                return true;
            }
            startPhoneStatus();
            return true;
        }
        if (kind == "android_keybackup")
        {
            mobileNote = "The key was copied. Keep that copy safe and private: " + t.result["path"].str();
            task.reset();
            return true;
        }
        if (kind == "android_apk" || kind == "android_setup" || kind == "phone_install" || kind == "phone_copy" || kind == "phone_open")
        {
            const char *note = kind == "android_apk"       ? "The Android app is built."
                               : kind == "android_setup"   ? "The Android tools are ready."
                               : kind == "phone_install"   ? "Installed. Open the app on the phone."
                               : kind == "phone_copy"      ? "Copied. Install the APK on the phone and import the game pack in the app."
                                                           : "The app is starting on the phone.";
            task.reset();
            mobileNote = note;
            if (kind == "phone_install")
                phoneInstalledRun = true;
            if (kind == "android_apk")
                phoneInstalledRun = false; // what is on the phone is not this one
            mobileDoctorAsked = kind != "android_setup" && kind != "android_apk" ? mobileDoctorAsked : false;
            startPhoneStatus();
            return true;
        }
        if (kind == "ios_build")
        {
            iosBuilt = true;
            iosInstalledRun = false;
            task.reset();
            mobileNote = "The app is built.";
            return true;
        }
        if (kind == "ios_install") // install and start are one thing for the person: the start ends it
        {
            task.reset();
            startIosRun();
            return true;
        }
        if (kind == "ios_run")
        {
            iosInstalledRun = true;
            task.reset();
            mobileNote = "Installed and started on the device.";
            return true;
        }
        if (kind == "ios_disc")
        {
            iosDiscPushed = true;
            task.reset();
            mobileNote = "The disc is on the device.";
            return true;
        }
        return false; // phone_log, ios_log: their own done card with the log
    }

    // --mobile-fixture FILE: the Mobile page's answers from a file (tests, screenshots, docs): {"status": phone.py status --json,
    // "doctor": android.py doctor --json, "key": android.py key-status --json, "ios_devices": ios.py devices --json,
    // "ios_setup": ios.py setup's last event, "ios_lines": [...], "ios_built", "ios_installed", "ios_disc_done", "ios_opt",
    // "ios_discs": ["vcs", "lcs"] (the games whose disc is chosen for the one iPhone app),
    // "disc": bool, "installed": bool, "chosen": serial, "ios_chosen": id, "pack_file": a name, "ios_missing": bool, "open": words}.
    // Nothing is asked of the tools. The real answers of the tools are in tests/mobile_flow/.
    bool App::loadMobileFixture(const fs::path &file)
    {
        std::ifstream in(file, std::ios::binary);
        if (!in)
            return false;
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        bool ok = false;
        const Json j = Json::parse(text, &ok);
        if (!ok || !j.isObject())
            return false;
        phone = j["status"];
        mobileDoctor = j["doctor"];
        mobileKey = j["key"];
        iosDevices = j["ios_devices"];
        iosChosen = j["ios_chosen"].str();
        if (iosDevices.type() == Json::Type::Array || j["ios_setup"].isObject())
        {
            ios = j["ios_setup"].isObject() ? j["ios_setup"] : Json::parse("{\"result\": \"ok\", \"team\": \"TEAMID0000\"}");
            iosAsked = true;
        }
        iosLines.clear();
        for (size_t i = 0; i < j["ios_lines"].size(); ++i)
            iosLines.push_back(j["ios_lines"][i].str());
        iosBuilt = j["ios_built"].boolean();
        iosInstalledRun = j["ios_installed"].boolean();
        iosDiscPushed = j["ios_disc_done"].boolean();
        if (!j["ios_opt"].str().empty())
            iosOpt = j["ios_opt"].str();
        iosDiscs.clear();
        for (size_t i = 0; i < j["ios_discs"].size(); ++i) // ["vcs", "lcs"]: those games' discs are chosen
            iosDiscs[j["ios_discs"][i].str()] = fs::path("/fixture") / (j["ios_discs"][i].str() + ".iso");
        iosDiscsPrefilled = true;
        disc.ok = j["disc"].boolean();
        if (disc.ok && disc.game.empty())
            disc.game = gameId;
        phoneInstalledRun = j["installed"].boolean();
        phoneChosen = j["chosen"].str();
        mobilePackFile = j["pack_file"].str();
        mobileError = j["error"].str();
        iosToolMissing = j["ios_missing"].boolean();
        mobileOpen = j["open"].str();
        phoneAsked = mobileDoctorAsked = mobileFixture = true;
        return true;
    }
}
