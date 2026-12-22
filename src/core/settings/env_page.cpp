// See env_page.h.
#include "core/settings/env_page.h"
#include "util/env.h" // environment switches: the one parser (docs/HELPERS.md)

#include "platform/env_file.h"
#include "settings/settings.h"
#include "ui/gametext.h"
#include "util/settings_rows.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace core::envpage
{
    namespace
    {
        std::vector<Row> g_rows; // the game's, copied by registerSettings

        std::filesystem::path g_file;
        bool g_synced = false; // the menu has read the file (refresh()): from then on a changed row is a player's edit

        // The file's value of `name` as a number, -1 when the line is absent or not a number.
        int fileValue(const char *name)
        {
            for (const auto &[n, v] : platform::readEnvFile(g_file))
                if (n == name)
                {
                    char *end = nullptr;
                    const long x = std::strtol(v.c_str(), &end, 10);
                    return (end && end != v.c_str() && *end == 0 && x >= 0) ? static_cast<int>(x) : -1;
                }
            return -1;
        }

        // dup-ok: the label of an environment page row; the others are launcher widgets and mod datafiles
        std::string label(const Row &r, int v)
        {
            if (v < 0)
                return "Default";
            if (r.kind == Kind::OnOff)
                return v ? "On" : "Off";
            return std::to_string(v);
        }
    }

    void registerSettings(const std::filesystem::path &envFile, std::vector<Row> rows)
    {
        g_file = envFile;
        g_rows = std::move(rows); // the rows' lambdas point into it: it is not changed again
        for (const Row &row : g_rows)
        {
            settings::Spec s = settings::Rows{"Overrides", row.section}.spec(
                std::string("env.") + row.name, row.label, std::string(row.help) + " Applies after a restart.",
                settings::Type::Choice, -1);
            s.transient = true; // lives in env.txt: never in sa.ini, never reset with the page
            s.choices.push_back({"Default", -1});
            if (row.kind == Kind::OnOff)
            {
                s.choices.push_back({"Off", 0});
                s.choices.push_back({"On", 1});
            }
            else
                for (int p : row.presets)
                    s.choices.push_back({std::to_string(p), p});
            const std::string name = row.name;
            const Row *rp = &row;
            s.read = [name, rp] {
                g_synced = true;
                const int v = fileValue(name.c_str());
                const auto &spec = settings::all();
                for (const settings::Spec &sp : spec)
                    if (sp.key == "env." + name)
                    {
                        const bool known = std::any_of(sp.choices.begin(), sp.choices.end(), [v](const settings::Choice &c) { return c.value == v; });
                        if (!known) // a number typed into the file by hand: the row shows it
                        {
                            auto choices = sp.choices;
                            choices.push_back({label(*rp, v) + " (from the file)", v});
                            settings::setChoices(sp.key, std::move(choices));
                        }
                    }
                return v;
            };
            s.onChange = [name](int v) {
                if (!g_synced || fileValue(name.c_str()) == v)
                    return; // start-up (applyAll) or nothing new: never rewrite the file for that
                const std::string text = std::to_string(v);
                if (!platform::writeEnvFileValue(g_file, name, v < 0 ? nullptr : &text))
                    std::fprintf(stderr, "[env] could not write %s\n", g_file.string().c_str());
                else
                    std::fprintf(stderr, "[env] %s %s in %s (applies after a restart)\n", name.c_str(), v < 0 ? "removed" : ("= " + text).c_str(), g_file.string().c_str());
            };
            // a variable of the real environment wins over the file: the row cannot change it
            s.locked = [name] { return platform::fromRealEnvironment(name); };
            s.lockedValueFn = [name] {
                const auto e = sa_env::optInt(name.c_str());
                return e ? std::max(0, *e) : -1;
            };
            s.lockedNote = "Set by the system environment for this run.";
            settings::add(std::move(s));
        }
        settings::setPageNote("Overrides", [] {
            const auto all = platform::readEnvFile(g_file);
            int other = 0;
            for (const auto &kv : all)
                if (std::none_of(g_rows.begin(), g_rows.end(), [&](const Row &r) { return kv.first == r.name; }))
                    ++other;
            return other ? ui::gametext::tagged("Changes apply after a restart; {0} more line(s) in the file are edited there", {std::to_string(other)})
                         : std::string(TR_NOOP("Changes apply after a restart"));
        });
    }
}
