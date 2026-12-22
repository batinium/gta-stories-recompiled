// The mark of GTA Stories: the two icons this project has had, joined. Liberty City's suspension bridge and amber moon at night on
// the left, its deck crossing the water to Vice City's striped neon sun and a palm at dusk on the right. The shapes and colours are
// icon.py's stories_scene() (its 108-unit grid, the 72-unit view from 18), drawn here with the renderer's primitives. Our own plain
// shapes: no game or Rockstar art.
#include "../stories_part.h"

#include "render/draw.h"
#include "ui/widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace screens
{
    using namespace render;
    using core::Color;
    using core::mix;
    using core::Rect;
    using core::rgb;
    using core::withAlpha;
    using ui::px;

    namespace
    {
        constexpr float kHorizon = 68.0f, kDeck = 65.4f, kTowerX = 27.0f, kTowerTop = 30.0f;

        struct Stop
        {
            float at;
            uint32_t color;
        };
        // icon.py STORIES_SKY_L / _R, STORIES_SEA_L / _R
        constexpr Stop kSkyL[] = {{0, 0x1C1838}, {0.42f, 0x4A1630}, {0.78f, 0xB02620}, {1, 0xF2683A}};
        constexpr Stop kSkyR[] = {{0, 0x120C2A}, {0.45f, 0x2A1446}, {0.8f, 0x6A2462}, {1, 0xE0508E}};
        constexpr Stop kSeaL[] = {{0, 0x7A2222}, {0.3f, 0x3A1428}, {1, 0x14102A}};
        constexpr Stop kSeaR[] = {{0, 0x4A1A56}, {0.3f, 0x2A1446}, {1, 0x0E0A22}};

        template <size_t N>
        Color stops(const Stop (&s)[N], float t)
        {
            t = core::clamp01(t);
            for (size_t i = 1; i < N; ++i)
                if (t <= s[i].at)
                    return mix(rgb(s[i - 1].color), rgb(s[i].color), (t - s[i - 1].at) / (s[i].at - s[i - 1].at));
            return rgb(s[N - 1].color);
        }

        float smoothstep(float u)
        {
            u = core::clamp01(u);
            return u * u * (3 - 2 * u);
        }

        // the sky's or the water's colour at grid (x, y): the left city's up to x 44, the right one's from 64
        Color skyAt(float x, float y)
        {
            const float u = smoothstep((x - 44.0f) / 20.0f);
            if (y < kHorizon)
                return mix(stops(kSkyL, y / kHorizon), stops(kSkyR, y / kHorizon), u);
            const float t = (y - kHorizon) / (108.0f - kHorizon);
            return mix(stops(kSeaL, t), stops(kSeaR, t), u);
        }

        struct Grid
        {
            float x0, y0, k; // grid unit -> pixels: x0 + (gx - 18) * k
            float x(float g) const { return x0 + (g - 18.0f) * k; }
            float y(float g) const { return y0 + (g - 18.0f) * k; }
            float d(float g) const { return g * k; }
            Rect r(float gx0, float gy0, float gx1, float gy1) const { return {x(gx0), y(gy0), d(gx1 - gx0), d(gy1 - gy0)}; }
        };

        // a band of the sky or the water from y0 to y1 (grid), its colour taken at its ends, in columns across the blend
        void band(const Grid &G, float y0, float y1, float rad, bool top, bool bottom)
        {
            const float cols[] = {18, 44, 46, 48, 50, 52, 54, 56, 58, 60, 62, 64, 90};
            constexpr int n = int(std::size(cols)) - 1;
            for (int i = 0; i < n; ++i)
            {
                const float a = cols[i], b = cols[i + 1], mid = (a + b) * 0.5f;
                const float cx = i == 0 ? 18 : i == n - 1 ? 90 : mid; // the flat ends: their own colour all the way
                Corners c{};
                if (i == 0)
                    c = Corners(top ? rad : 0, 0, 0, bottom ? rad : 0);
                if (i == n - 1)
                    c = Corners(0, top ? rad : 0, bottom ? rad : 0, 0);
                // a hair wider, so neighbouring columns never leave a seam
                Rect r = G.r(a, y0, b, y1);
                if (i < n - 1)
                    r.w += 0.75f;
                gradient(r, skyAt(cx, y0), skyAt(cx, y1), c);
            }
        }

        // a quadratic Bezier stroke, tapered from w0 to w1 (grid), as short lines
        void stroke(const Grid &G, float ax, float ay, float bx, float by, float cx, float cy, float w0, float w1, Color col,
                    int steps = 10)
        {
            float px0 = ax, py0 = ay;
            for (int i = 1; i <= steps; ++i)
            {
                const float t = float(i) / float(steps), s = 1 - t;
                const float qx = s * s * ax + 2 * s * t * bx + t * t * cx, qy = s * s * ay + 2 * s * t * by + t * t * cy;
                const float w = w0 + (w1 - w0) * (t - 0.5f / float(steps));
                line(G.x(px0), G.y(py0), G.x(qx), G.y(qy), std::max(1.0f, G.d(w)), col);
                px0 = qx;
                py0 = qy;
            }
        }

        // icon.py parabola(): the hanging cable through (xa, ya) and (xb, yb), lowest at ym, as a quadratic Bezier
        struct Cable
        {
            float ax, ay, bx, by, cx, cy, xm, a, ym;
        };
        Cable hang(float xa, float ya, float xb, float yb, float ym)
        {
            const float ra = std::sqrt(ym - ya), rb = std::sqrt(ym - yb);
            const float xm = (xa * rb + xb * ra) / (ra + rb);
            const float a = (ya - ym) / ((xa - xm) * (xa - xm));
            const float mx = (xa + xb) * 0.5f;
            return {xa, ya, mx, ya + 2 * a * (xa - xm) * (mx - xa), xb, yb, xm, a, ym};
        }
    }

    void storiesLogo(Rect box, bool rounded)
    {
        const float size = std::min(box.w, box.h);
        const Grid G{box.x + (box.w - size) * 0.5f, box.y + (box.h - size) * 0.5f, size / 72.0f};
        const bool small = size < px(40); // the title bar's: no stars, hangers, waves or windows' light
        const float rad = rounded ? 0.19f * 72.0f : 0.0f;

        // the sky and the water (the corners rounded on the outer columns)
        band(G, 18, 53.04f, rad * G.k, true, false);
        band(G, 53.04f, kHorizon, 0, false, false);
        band(G, kHorizon, 76.3f, 0, false, false);
        band(G, 76.3f, 90, rad * G.k, false, true);

        if (!small)
        {
            const float stars[][3] = {{23, 25, 0.5f}, {31, 22, 0.4f}, {52, 24, 0.45f}, {60, 31, 0.35f}, {86, 26, 0.45f}, {69, 21, 0.4f}};
            for (const auto &s : stars)
                circle(G.x(s[0]), G.y(s[1]), std::max(0.6f, G.d(s[2])), withAlpha(rgb(0xF4E8E0), 0.7f));
        }

        // the moon and its glow
        const float mx = 41.0f, my = 37.0f, mr = 7.5f;
        shadow({G.x(mx - mr - 2), G.y(my - mr - 2), G.d(2 * mr + 4), G.d(2 * mr + 4)}, withAlpha(rgb(0xF9B035), 0.45f), G.d(4.5f),
               G.d(mr + 2));
        gradient({G.x(mx - mr), G.y(my - mr), G.d(2 * mr), G.d(2 * mr)}, rgb(0xFFD98A), rgb(0xF08A1C), G.d(mr));

        // the neon sun: solid above its middle, then stripes thinning toward the horizon
        const float sx = 74.0f, sy = 59.5f, sr = 13.0f;
        shadow({G.x(sx - sr), G.y(sy - sr), G.d(2 * sr), G.d(2 * sr)}, withAlpha(rgb(0xFF5AAE), 0.40f), G.d(5), G.d(sr));
        {
            const Rect disc{G.x(sx - sr), G.y(sy - sr), G.d(2 * sr), G.d(2 * sr)};
            const float cuts[][2] = {{sy - sr, sy - 1.0f}, {sy + 0.4f, sy + 2.6f}, {sy + 3.6f, sy + 5.4f}, {sy + 6.3f, sy + 7.7f}};
            for (const auto &c : cuts)
            {
                const float b1 = std::min(c[1], kHorizon);
                pushClip({disc.x, G.y(c[0]), disc.w, G.d(b1 - c[0])});
                gradient({disc.x, disc.y, disc.w, G.d(kHorizon - (sy - sr))}, rgb(0xFFD27A), rgb(0xFF5AAE), Corners(G.d(sr)));
                popClip();
            }
        }

        // Liberty City's skyline, low behind the bridge
        {
            struct B
            {
                float x0, x1, top;
                int crown;
            };
            const B city[] = {{18.0f, 22.0f, 46.0f, 0}, {33.0f, 38.5f, 55.0f, 3}, {38.5f, 44.0f, 51.0f, 1},
                              {44.0f, 49.0f, 57.0f, 0}, {49.0f, 54.0f, 60.0f, 0}};
            const Color top = rgb(0x5A2648), bottom = rgb(0x2A1230), rim = withAlpha(rgb(0xF07A4A), 0.85f);
            for (const B &b : city)
            {
                const float w = b.x1 - b.x0;
                const float t0 = (b.top - 44.0f) / (kHorizon - 44.0f);
                gradient(G.r(b.x0, b.top, b.x1, kHorizon + 0.6f), mix(top, bottom, t0), bottom);
                if (b.crown == 1)
                {
                    rect(G.r(b.x0 + w * 0.2f, b.top - 2.4f, b.x1 - w * 0.2f, b.top + 0.1f), mix(top, bottom, t0));
                    rect(G.r(b.x0 + w * 0.2f, b.top - 2.4f, b.x1 - w * 0.2f, b.top - 1.65f), rim);
                }
                else if (b.crown == 3)
                {
                    const float q[8] = {G.x(b.x0), G.y(b.top + 0.1f), G.x(b.x0 + w * 0.5f), G.y(b.top - 3.4f),
                                        G.x(b.x0 + w * 0.5f), G.y(b.top - 3.4f), G.x(b.x1), G.y(b.top + 0.1f)};
                    quad(q, mix(top, bottom, t0));
                }
                rect(G.r(b.x0, b.top, b.x1, b.top + 0.75f), rim);
            }
        }

        // the light on the water: the moon's broken amber dashes, the sun's pink stripes, a teal wave
        {
            const float rows[][5] = {{0.0f, 16.0f, 1.5f, 0.9f, 0.62f}, {3.6f, 12.0f, 1.3f, 0.72f, 0.3f}, {7.0f, 8.5f, 1.15f, 0.55f, 0.7f},
                                     {10.2f, 5.5f, 1.0f, 0.42f, 0.4f}, {13.2f, 3.0f, 0.9f, 0.32f, -1}};
            for (const auto &rw : rows)
            {
                const float y0 = kHorizon + 2.2f + rw[0], x0 = mx - rw[1] * 0.5f, x1 = mx + rw[1] * 0.5f;
                const Color c = withAlpha(rgb(0xF9B035), rw[3] * 0.9f);
                if (rw[4] < 0)
                    rect(G.r(x0, y0, x1, y0 + rw[2]), c);
                else
                {
                    rect(G.r(x0, y0, x0 + rw[1] * rw[4] - 0.9f, y0 + rw[2]), c);
                    rect(G.r(x0 + rw[1] * rw[4] + 0.9f, y0, x1, y0 + rw[2]), c);
                }
            }
            const float lines[][3] = {{20.0f, 2.0f, 0.55f}, {15.0f, 5.0f, 0.42f}, {10.5f, 8.4f, 0.32f}, {6.5f, 12.0f, 0.24f}};
            for (const auto &l : lines)
                rect(G.r(sx - l[0] * 0.5f, kHorizon + l[1], sx + l[0] * 0.5f, kHorizon + l[1] + 1.2f), withAlpha(rgb(0xFF5AAE), l[2]));
            if (!small)
                for (int i = 0; i < 6; ++i)
                    stroke(G, 58.0f + 6 * i, 78.0f, 61.0f + 6 * i, i % 2 == 0 ? 76.0f : 80.0f, 64.0f + 6 * i, 78.0f, 1.3f, 1.3f,
                           withAlpha(rgb(0x3FE0CF), 0.85f), 4);
        }

        // the bridge: the near tower, its cables, the deck crossing the water to Vice City's shore
        {
            const Color steel = rgb(0x07061A);
            const float tx = kTowerX, T = kTowerTop;
            rect(G.r(18, kDeck, 72.0f, kHorizon + 0.6f), steel);
            rect(G.r(tx - 4.4f, T, tx - 1.6f, 84.0f), steel);
            rect(G.r(tx + 1.6f, T, tx + 4.4f, 84.0f), steel);
            rect(G.r(tx - 5.4f, T - 1.9f, tx + 5.4f, T + 1.5f), steel);
            rect(G.r(tx - 1.8f, T + 10.0f, tx + 1.8f, T + 12.2f), steel);
            rect(G.r(tx - 1.8f, T + 22.0f, tx + 1.8f, T + 24.0f), steel);
            const Cable main = hang(tx + 3.0f, T, 70.0f, kDeck + 0.2f, kDeck + 0.6f);
            const Cable side = hang(tx - 3.0f, T, -6.0f, 66.0f, 66.4f);
            stroke(G, main.ax, main.ay, main.bx, main.by, main.cx, main.cy, 1.7f, 1.7f, steel, 16);
            pushClip({G.x(18), G.y(18), G.d(72), G.d(72)});
            stroke(G, side.ax, side.ay, side.bx, side.by, side.cx, side.cy, 1.7f, 1.7f, steel, 10);
            popClip();
            if (!small)
            {
                for (int k = 0; k < 8; ++k)
                {
                    const float x = tx + 7.0f + 4.4f * float(k), y = main.a * (x - main.xm) * (x - main.xm) + main.ym;
                    if (y < kDeck - 0.8f)
                        rect(G.r(x - 0.4f, y, x + 0.4f, kDeck + 0.2f), steel);
                }
                for (int k = 0; k < 2; ++k)
                {
                    const float x = tx - 7.0f - 4.4f * float(k), y = side.a * (x - side.xm) * (x - side.xm) + side.ym;
                    rect(G.r(x - 0.4f, y, x + 0.4f, kDeck + 0.2f), steel);
                }
                circle(G.x(tx), G.y(T - 2.6f), std::max(0.8f, G.d(0.7f)), withAlpha(rgb(0xFF3B2B), 0.9f));
            }
        }

        // the palm against the sun (its trunk ends before the rounded corner)
        {
            const Color palm = rgb(0x0C0820);
            stroke(G, 80.5f, 88.0f, 81.5f, 70.0f, 77.5f, 50.5f, 2.6f, 1.5f, palm, small ? 4 : 10);
            const float fronds[][4] = {{64.5f, 55.5f, 69.5f, 44.5f}, {65.5f, 44.0f, 71.0f, 41.5f}, {73.5f, 37.0f, 75.0f, 40.5f},
                                       {85.5f, 39.5f, 82.0f, 39.0f}, {90.0f, 47.0f, 85.5f, 41.5f}, {87.5f, 55.5f, 85.5f, 48.0f}};
            pushClip({G.x(18), G.y(18), G.d(72), G.d(72)});
            for (const auto &f : fronds)
                stroke(G, 77.5f, 50.0f, f[2], f[3], f[0], f[1], 2.0f, 0.35f, palm, small ? 4 : 8);
            popClip();
            if (!small)
            {
                circle(G.x(76.8f), G.y(51.6f), G.d(1.0f), palm);
                circle(G.x(78.6f), G.y(51.9f), G.d(0.9f), palm);
            }
        }
    }
}
