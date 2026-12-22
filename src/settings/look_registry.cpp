// See look_registry.h.
#include "settings/look_registry.h"
#include "settings/settings.h"
#include "util/settings_rows.h"

#include <cstdio>

namespace settings::look
{
    namespace
    {
        std::function<bool()> g_card;

        Values registryValues()
        {
            Values v;
            for (const Setting &s : lookTable())
                v[s.key] = value(s.key);
            return v;
        }

        // the card of the last choice (so a look the launcher set is judged as it was set), else what this computer has
        Machine machine()
        {
            Machine m;
            const std::string saved = state(kCardLine);
            m.card = saved.empty() ? g_card && g_card() : saved == "1";
            return m;
        }
    }

    Look currentLook() { return lookOf(registryValues(), machine(), overridden); }

    bool chosen() { return !state(kCardLine).empty(); }

    void chooseLook(Look to)
    {
        Machine m;
        m.card = g_card && g_card();
        const Change c = changesFor(to, registryValues(), parseOwn(state(kOwnLine)), m, overridden);
        setState({{kOwnLine, ownText(c.own)}, {kCardLine, m.card ? "1" : "0"}}); // first: a stop half way loses nothing
        for (const auto &[key, v] : c.set)
            set(key, v);
        std::fprintf(stderr, "[look] %s: %zu settings changed\n", to == kPs2 ? "PS2" : to == kPcLike ? "PC-like" : "My own", c.set.size());
    }

    void firstStart(bool newInstall)
    {
        if (kDefaultLook != kOwn && newInstall && !chosen())
            chooseLook(kDefaultLook);
    }

    void registerRow(std::function<bool()> separateCard)
    {
        g_card = std::move(separateCard);
        const Rows rows{"Image", "Look"};
        Spec s = rows.spec(kKey, "Look", "Changes effects and detail only. Picture shape, resolution and frame rate stay as you set them.", Type::Choice, kDefaultLook);
        s.choices = {{"PS2", kPs2}, {"PC-like", kPcLike}, {"My own", kOwn}};
        s.transient = true; // the settings below hold it
        s.derived = [] { return static_cast<int>(currentLook()); };
        s.onChange = [](int v) { chooseLook(static_cast<Look>(v)); };
        add(std::move(s));
    }
}
