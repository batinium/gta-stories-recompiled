// A rectangle of the menus and the overlays (plain C++): left, top, right, bottom, in whatever units its user works in (screen
// pixels, the guest's 640 x 448 frame). San Andreas' HUD layout (game/sa_hudplace.h) and the achievement pop-ups
// (ui/achievement_card_core.h) use this one type.
#pragma once

#include <algorithm>

namespace ui
{
    struct Rect
    {
        float l = 0.0f, t = 0.0f, r = 0.0f, b = 0.0f;
        float w() const { return r - l; }
        float h() const { return b - t; }
        bool valid() const { return r > l && b > t; }
        Rect grown(float g) const { return {l - g, t - g, r + g, b + g}; }
        Rect moved(float x, float y) const { return {l + x, t + y, r + x, b + y}; }
        Rect united(const Rect &o) const { return valid() ? Rect{std::min(l, o.l), std::min(t, o.t), std::max(r, o.r), std::max(b, o.b)} : o; }
    };
    inline bool overlaps(const Rect &a, const Rect &b) { return a.l < b.r && b.l < a.r && a.t < b.b && b.t < a.b; }
    inline bool inside(const Rect &a, const Rect &outer) { return a.l >= outer.l - 0.01f && a.t >= outer.t - 0.01f && a.r <= outer.r + 0.01f && a.b <= outer.b + 0.01f; }
}
