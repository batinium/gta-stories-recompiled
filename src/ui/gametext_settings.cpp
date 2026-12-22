// The F2 setting of the menu language (gametext.h). Apart from gametext.cpp so the lookups stand alone in a headless test.
#include "ui/gametext.h"

#include "runtime/ps2_control.h"
#include "settings/settings.h"
#include "util/env.h"
#include "util/settings_rows.h"

namespace ui::gametext
{
    void registerSettings()
    {
        const settings::Rows menus{"Display", "Menus"};
        settings::Spec s = menus.spec("ui.language", "Menu language",
                                      "The language of the menus, notices and hints. As in the launcher follows the launcher's choice "
                                      "(its Language tab; the system's by default). Mods, names and logs stay as they are.",
                                      settings::Type::Choice, 0);
        s.choices.push_back({"As in the launcher", 0});
        s.choices.push_back({"English", valueForCode("en")});
        for (const Language &l : languages())
            if (l.code != "en")
                s.choices.push_back({l.name, valueForCode(l.code)});
        // SA_MENU_LANG=<code> (tests) decides for the run; else the setting
        s.onChange = [](int v) {
            const std::string env = sa_env::strOr("SA_MENU_LANG");
            choose(!env.empty() ? env : v == valueForCode("en") ? "en" : codeForValue(v));
        };
        settings::add(s);

        // i18n | i18n lang CODE (live, tests) | i18n misses (the texts the screen asked for and the language lacks, after
        // `i18n trace on`) | i18n tr TEXT (what a text shows as) | i18n trace on|off
        ps2control::addCommand("i18n", [](const std::string &args, ps2control::Reply reply) {
            std::string verb = args, rest;
            if (const size_t sp = args.find(' '); sp != std::string::npos)
                verb = args.substr(0, sp), rest = args.substr(sp + 1);
            if (verb == "lang" && !rest.empty())
                choose(rest == "auto" ? "" : rest);
            else if (verb == "trace")
                traceMisses(rest != "off");
            else if (verb == "tr")
                return reply("ok " + rest + "\t" + trs(rest));
            else if (verb == "misses")
            {
                std::string out = "ok";
                for (const std::string &m : misses())
                    out += "\x1e" + m;
                return reply(out);
            }
            reply("ok lang=" + codeInUse() + " english=" + (english() ? "1" : "0") + " texts=" + std::to_string(textCount()) +
                  " languages=" + std::to_string(languages().size()) + " generation=" + std::to_string(generation()));
        });
    }
}
