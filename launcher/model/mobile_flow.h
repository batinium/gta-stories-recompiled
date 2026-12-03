// [android] The Mobile page's guided flow: what has to be true before the game runs on a phone, as a checklist, and the
// one thing to do next. Pure logic over the tools' real answers (tools/phone.py status --json, tools/android.py doctor
// --json and key-status --json, tools/ios.py setup / devices; fixtures of them in tests/mobile_flow/), so the page, the
// tests and the screenshots read the same rules. The parser is tolerant: a missing doctor answer (an older tools folder)
// falls back on the status alone, and unknown fields are ignored.
//
// Adapted from gta-sa-ps2-recomp (launcher/model/mobile_flow.h, same author, GPL-3.0): the same shapes of the tools'
// answers, this launcher's words (no translation tables here: tr() / trf() are plain text, kept so strings stay easy to
// move over).
#pragma once

#include "json.h"

#include <string>
#include <vector>

namespace launcher
{
namespace mobile
{
    // the words as written (a translation layer would hook in here); {0}, {1}... are replaced by the arguments
    inline std::string tr(const char *text) { return text; }
    inline std::string trf(const char *text, const std::vector<std::string> &args)
    {
        std::string out;
        for (const char *p = text; *p; ++p)
        {
            if (p[0] == '{' && p[1] >= '0' && p[1] <= '9' && p[2] == '}')
            {
                const size_t i = size_t(p[1] - '0');
                if (i < args.size())
                    out += args[i];
                p += 2;
            }
            else
                out += *p;
        }
        return out;
    }
    std::string leafName(const std::string &path); // the last part of a path (either separator)
    std::string sizeText(double bytes);            // "212 MB"

    enum class Step
    {
        Tools,     // Java, the Android SDK and NDK, CMake on this computer
        Disc,      // the player's own disc: the game pack is made from it
        App,       // the Android app (APK)
        Pack,      // the game pack made from the disc
        Phone,     // a phone connected and allowed
        Installed, // the app and the pack are on the phone
    };

    enum class Mark
    {
        Ok,   // green
        Todo, // amber
    };

    // what the primary button does
    enum class Do
    {
        SetupTools,
        ChooseDisc,
        BuildApp,
        PreparePack,
        FindPhone,
        Install,
        OpenApp,
    };

    struct Item
    {
        Step step;
        Mark mark;
        std::string title;  // "Computer ready"
        std::string detail; // what is the case, in words
    };

    struct PhoneRow
    {
        std::string serial, name, state, problem, kind, android, note;
        bool ready = false;
        bool unsupported = false; // adb sees it, but the app can't run on it (the tool's verdict says why in `problem`)
    };

    // the signing key (android.py key-status --json): present, fingerprint
    struct Key
    {
        bool known = false, present = false, keystoreExists = false; // present: the key and its password are both usable
        std::string fingerprint;
    };
    Key keyOf(const Json &keyStatus, const Json &doctor);

    struct Inputs
    {
        Json status;                // tools/phone.py status --json (null: not asked yet)
        Json doctor;                // tools/android.py doctor --json (null: not available)
        Json key;                   // tools/android.py key-status --json (null: not available)
        bool discOk = false;        // the disc was chosen and checked
        bool installedThisRun = false; // the install ran from this page since the pack / app last changed
        std::string chosenSerial;   // the phone picked on this page (several connected)
        // the game pack the launcher's own "Prepare the game pack" made (android-export/<game>/libvcs_game.so.gz), when the
        // file is there: counts as the pack when phone.py status does not list one
        std::string packFile;
    };

    struct Flow
    {
        std::vector<Item> items;
        std::vector<PhoneRow> phones;
        Do next = Do::SetupTools;
        std::string label;    // the primary button
        std::string why;      // one or two sentences under it: why this step, what happens
        std::string hint;     // a longer help for the phone steps (USB debugging, the Allow prompt), may be empty
        int ready = 0;        // phones that can be used
        std::string phoneName, phoneSerial; // the one that will be used
        bool toolsOk = false, appOk = false, packOk = false, phoneOk = false, installed = false, mismatch = false;
        int downloadMb = 0;
        int licencesPending = 0;      // Google's SDK licences still to accept (the doctor's licences.pending)
        std::vector<std::string> missingTools; // names, for the licence panel and the detail
        // the plain-words reason the install button can't act, or "" when it can
        std::string installBlocked;
        Do installFix = Do::SetupTools; // the step that clears it
        bool toolsNeeded = false;       // the Android tools are asked for now (something still has to be built, or adb is missing)
        Key key;                        // the player's signing key (made for them at the install when it is not there yet)
        bool adbMissing = false;
        bool prebuilt = false;          // the app is a ready-made APK, not built here
        std::string packName;           // the pack file's name, for the checklist
    };

    Flow evaluate(const Inputs &in);

    // ---- the wizard: the same facts as pages, one step each, for each platform ---------------------------------------
    // The Mobile page walks a person through the steps (screens/mobile.cpp); this is what it needs to know about each:
    // its name, whether it is done and in a line where it stands. The first step that is not done is where the page opens.
    struct WStep
    {
        std::string id;     // Android: "computer", "disc", "app", "pack", "phone", "install", "ready"
                            // iPhone: "mac", "signing", "device", "disc", "build", "install", "ready"
        std::string title;  // the rail's name for it
        std::string detail; // where it stands, in words
        bool done = false;
    };
    struct Wizard
    {
        std::vector<WStep> steps;
        int first = 0; // the first step not done (the last one when all are)
    };
    Wizard androidWizard(const Flow &flow, bool discOk);

    // iPhone / iPad (tools/ios.py setup, devices; written against gta-sa-ps2-recomp's contract): what the setup found,
    // sorted into the steps it belongs to. tools/ios.py may not exist in this build: `available` says so.
    struct IosInputs
    {
        bool available = true;          // tools/ios.py is in this build
        Json setup;                     // ios.py setup's last event: {result: ok|problems|error, team, problems: [...]}; null: not asked
        Json devices;                   // ios.py devices --json (simulators are never offered)
        std::vector<std::string> lines; // what setup printed (Xcode, signing identity, profile, the 7-day note)
        std::string chosen;             // the device picked when several are connected
        bool discVcs = false, discLcs = false; // a disc was chosen and checked for the game (the build recompiles it into the app;
                                        // one app holds both games: one disc is enough, both are fine)
        bool built = false;             // the app is built
        bool installed = false;         // the app was installed (and started) from the page
        bool discCopied = false;        // a disc was copied over the cable (optional: the app can also pick it in Files)
    };
    struct IosDevice
    {
        std::string id, name, model, os, state, problem;
        bool usable = false;
    };
    struct IosFlow
    {
        bool available = true;      // tools/ios.py exists
        bool checked = false;       // setup answered
        bool xcodeOk = false;       // Xcode, its iOS platform and the build tools
        std::string xcode;          // "Xcode 27.0"
        bool signingOk = false;
        bool needProfile = false;   // no app-specific provisioning profile yet: Xcode can make one (asked first)
        bool freeAccount = false;   // a Personal Team profile: the app stops opening after 7 days
        std::vector<std::string> macProblems, signingProblems, deviceProblems;
        std::vector<IosDevice> devices;
        int usable = 0;
        bool deviceOk = false;      // exactly one device is in use (the only one, or the chosen one)
        std::string deviceId, deviceName;
        bool built = false, installed = false, discCopied = false, discVcs = false, discLcs = false;
        bool discOk = false;        // at least one disc: the build has something to make the app from
        std::string team;
    };
    IosFlow iosEvaluate(const IosInputs &in);
    Wizard iosWizard(const IosFlow &flow);
}
}
