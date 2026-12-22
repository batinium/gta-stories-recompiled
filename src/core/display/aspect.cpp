// [core] The shape of the picture (aspect.h). The setting's table, the window following and the presenter calls were San Andreas'
// in src/main.cpp; Bully's games/bully/widescreen.cpp had the same with its own limits. The order of the calls is theirs.
#include "core/display/aspect.h"

#include "platform/platform.h"
#include "render/presenter.h"
#include "runtime/gs/gs_hw.h"
#include "settings/settings.h"
#include "util/settings_rows.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace core::display::aspect
{
    namespace
    {
        constexpr int kFixed = -1; // setFixed(): a shape that is no code
        constexpr const char *kKey = "display.aspect";

        Game g_game;
        std::atomic<int> g_chosen{k4x3};
        std::atomic<float> g_applied{0.0f}; // 0: none yet

        void apply(float aspect)
        {
            g_applied.store(aspect, std::memory_order_relaxed);
            present::setDisplayAspect(aspect);
            if (g_game.menusWide)
                present::setMenusWide(aspect > kOriginal); // the game squeezes those as well
            gsHwSetAspectWidening(aspect / kOriginal); // post effects keep their 4:3 proportions
            if (g_game.applied)
                g_game.applied(aspect);
        }
    }

    void setGame(const Game &game) { g_game = game; }

    float inForce()
    {
        const float a = g_applied.load(std::memory_order_relaxed);
        return a > 0.0f ? a : kOriginal;
    }

    bool following() { return g_chosen.load(std::memory_order_relaxed) == kWindow; }

    bool windowShape(float &aspect)
    {
        int w = 0, h = 0;
        platform::windowSize(w, h);
        if (w <= 0 || h <= 0)
            return false;
        aspect = std::clamp(static_cast<float>(w) / static_cast<float>(h), g_game.narrowest, g_game.widest);
        return true;
    }

    float forCode(int code)
    {
        switch (code)
        {
        case k5x4: // Vert+ (narrower than 4:3)
            return 5.0f / 4.0f;
        case k1x1:
            return 1.0f;
        case k3x4:
            return 3.0f / 4.0f;
        case k16x10:
            return 16.0f / 10.0f;
        case k16x9:
            return 16.0f / 9.0f;
        case k21x9:
            return 21.0f / 9.0f;
        case k32x9:
            return 32.0f / 9.0f;
        case kWindow:
        {
            float a = g_game.noWindow > 0.0f ? g_game.noWindow : inForce(); // no window yet: frame() follows it later
            windowShape(a);
            return a;
        }
        default:
            return kOriginal;
        }
    }

    void chooseCode(int code)
    {
        g_chosen.store(code, std::memory_order_relaxed);
        apply(forCode(code));
    }

    void setFixed(float aspect)
    {
        g_chosen.store(kFixed, std::memory_order_relaxed);
        apply(std::clamp(aspect, g_game.narrowest, g_game.widest));
    }

    void frame()
    {
        float aspect = 0.0f;
        if (following() && windowShape(aspect) && std::fabs(aspect - g_applied.load(std::memory_order_relaxed)) > g_game.tolerance)
            apply(aspect);
    }

    settings::Spec settingSpec(const settings::Rows &page)
    {
        // default 0: [sa] new installs follow the window; players with an sa.ini keep 4:3 until they choose
        settings::Spec s = page.spec(kKey, "Picture shape", "The shape of the picture. Match window follows your screen.",
                                     settings::Type::Choice, kWindow, "SA_ASPECT");
        s.choices = {{"4:3 (original)", k4x3}, {"16:10", k16x10}, {"16:9", k16x9}, {"21:9", k21x9}, {"32:9", k32x9},
                     {"5:4", k5x4},            {"1:1", k1x1},      {"3:4", k3x4},  {"Match window", kWindow}};
        s.legacyDefault = k4x3;
        s.onChange = [](int) { chooseCode(settings::value(kKey)); };
        return s;
    }

    void registerSetting(const settings::Rows &page) { settings::add(settingSpec(page)); }
}
