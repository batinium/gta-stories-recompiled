// [sa] See-through sprites (smoke, fire, glows) cut to the part of their texture that shows (gs_hw.cpp trimEffects). A sprite is a square
// with a round picture in it: half of it or more is empty, and near the camera every one of 50 layers shaded the whole screen. The cut is an
// octagon around the texels that can change a pixel at the sprite's own alpha, so the fainter the smoke the smaller it gets, and the colours
// are the same.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace fxtrim
{
    constexpr int kDirs = 8;
    constexpr float kDiag = 0.70710678f;
    constexpr float kDir[kDirs][2] = {{1, 0}, {kDiag, kDiag}, {0, 1}, {-kDiag, kDiag}, {-1, 0}, {-kDiag, -kDiag}, {0, -1}, {kDiag, -kDiag}};
    constexpr uint8_t kLevels[] = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128};
    constexpr int kLevelCount = static_cast<int>(sizeof(kLevels));
    constexpr uint32_t kMaxSize = 128; // larger textures are no particles

    // per level, how far the texels of that value or more reach in each direction (texels; with the reach of the bilinear filter)
    struct Reach
    {
        std::array<std::array<float, kDirs>, kLevelCount> at;
        int levels = 0; // levels with any texel
    };
    struct Shape
    {
        uint32_t w = 0, h = 0;
        Reach alpha, colour; // by alpha; by the largest of r, g, b (a sprite that is added whatever its alpha)
    };

    inline Reach reachOf(const uint32_t *texels, uint32_t w, uint32_t h, bool byColour)
    {
        Reach r;
        for (auto &l : r.at)
            l.fill(-1e9f);
        const auto add = [&](int level, int x, int y) {
            for (int d = 0; d < kDirs; ++d) // the texel's centre, and one texel around it
            {
                const float v = kDir[d][0] * (x + 0.5f) + kDir[d][1] * (y + 0.5f) + std::fabs(kDir[d][0]) + std::fabs(kDir[d][1]);
                r.at[level][d] = std::max(r.at[level][d], v);
            }
        };
        for (uint32_t y = 0; y < h; ++y)
        {
            int first[kLevelCount], last[kLevelCount];
            std::fill(first, first + kLevelCount, -1);
            for (uint32_t x = 0; x < w; ++x)
            {
                const uint32_t t = texels[y * w + x];
                const uint32_t v = byColour ? std::max({t & 0xFFu, (t >> 8) & 0xFFu, (t >> 16) & 0xFFu}) : t >> 24;
                for (int l = 0; l < kLevelCount && v >= kLevels[l]; ++l)
                {
                    if (first[l] < 0)
                        first[l] = static_cast<int>(x);
                    last[l] = static_cast<int>(x);
                }
            }
            for (int l = 0; l < kLevelCount && first[l] >= 0; ++l)
            {
                r.levels = std::max(r.levels, l + 1);
                // a texture that repeats: the filter takes the texel on the other side for a neighbour
                const int x0 = last[l] == static_cast<int>(w) - 1 ? -1 : first[l], x1 = first[l] == 0 ? static_cast<int>(w) : last[l];
                for (int x : {x0, x1})
                {
                    add(l, x, static_cast<int>(y));
                    if (y == 0)
                        add(l, x, static_cast<int>(h));
                    if (y == h - 1)
                        add(l, x, -1);
                }
            }
        }
        return r;
    }

    inline Shape shapeOf(const uint32_t *texels, uint32_t w, uint32_t h)
    {
        return {w, h, reachOf(texels, w, h, false), reachOf(texels, w, h, true)};
    }

    // Vertex: x, y, z, s, t, q, fog (float), r, g, b, a (uint8_t)
    template <class V>
    V mix(const V &a, const V &b, float k)
    {
        V v = a;
        v.x += (b.x - a.x) * k, v.y += (b.y - a.y) * k, v.z += (b.z - a.z) * k;
        v.s += (b.s - a.s) * k, v.t += (b.t - a.t) * k, v.q += (b.q - a.q) * k, v.fog += (b.fog - a.fog) * k;
        return v;
    }

    template <class V>
    struct Polygon
    {
        V v[16];
        int n = 0;
    };

    // keeps the side where side(v) >= 0 (linear over the triangle, as s, t, q and the position are)
    template <class V, class F>
    void clip(Polygon<V> &p, F side)
    {
        Polygon<V> out;
        for (int i = 0; i < p.n; ++i)
        {
            const V &a = p.v[i], &b = p.v[(i + 1) % p.n];
            const float da = side(a), db = side(b);
            if (da >= 0.0f)
                out.v[out.n++] = a;
            if ((da >= 0.0f) != (db >= 0.0f))
            {
                // always from the same end, so the two triangles of a sprite get the same point on the edge they share
                const bool swap = a.x != b.x ? a.x > b.x : a.y > b.y;
                out.v[out.n++] = swap ? mix(b, a, db / (db - da)) : mix(a, b, da / (da - db));
            }
        }
        p = out;
    }

    template <class V>
    float areaOf(const Polygon<V> &p)
    {
        float a = 0.0f;
        for (int i = 0; i < p.n; ++i)
            a += p.v[i].x * p.v[(i + 1) % p.n].y - p.v[(i + 1) % p.n].x * p.v[i].y;
        return std::fabs(a) * 0.5f;
    }

    struct Result
    {
        float area = 0.0f;      // PS2 pixels inside the picture, what is left
        float largeArea = 0.0f; // ... of it in sprites whose texels are larger than a pixel of a half-size picture
    };

    // One draw's triangles from `in` to the end of `out`. byColour: the sprite is added whatever its alpha. x1, y1: the picture's size. halfScale: the
    // pixels of a half-size picture per PS2 pixel.
    // shape null: only the area
    template <class V>
    Result trim(const V *in, size_t count, uint32_t tw, uint32_t th, const Shape *shape, bool byColour, float x1, float y1, float halfScale, std::vector<V> *out)
    {
        Result r;
        for (size_t i = 0; i + 2 < count; i += 3)
        {
            const V *t = in + i;
            const auto keep = [&] {
                if (out)
                    out->insert(out->end(), t, t + 3);
            };
            const float area2 = std::fabs((t[1].x - t[0].x) * (t[2].y - t[0].y) - (t[2].x - t[0].x) * (t[1].y - t[0].y));
            if (!(area2 >= 512.0f)) // small: not worth it (and never NaN)
            {
                r.area += area2 * 0.5f;
                keep();
                continue;
            }
            float edge = 0.0f;
            bool plain = true;
            for (int k = 0; k < 3; ++k)
            {
                const V &a = t[k], &b = t[(k + 1) % 3];
                edge = std::max(edge, std::hypot(b.x - a.x, b.y - a.y));
                plain = plain && a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a && a.q > 1e-6f && a.s >= -1e-4f * a.q &&
                        a.s <= 1.0001f * a.q && a.t >= -1e-4f * a.q && a.t <= 1.0001f * a.q;
            }
            // larger than the texture's own pixels both ways: level 0, the filter reaches one texel
            const bool large = edge * static_cast<float>(std::max(tw, th)) <= area2;
            Polygon<V> p;
            std::copy(t, t + 3, p.v);
            p.n = 3;
            bool cut = false;
            if (shape && plain && large)
            {
                const uint32_t c = byColour ? std::max({t[0].r, t[0].g, t[0].b}) : t[0].a;
                const Reach &reach = byColour ? shape->colour : shape->alpha;
                const uint32_t need = c ? (127u + c) / c : 256u; // texel * c / 128 is 1 or more
                int level = -1;
                while (level + 1 < kLevelCount && kLevels[level + 1] <= need)
                    ++level;
                cut = true;
                if (!c || level >= reach.levels)
                    p.n = 0; // nothing of it shows
                for (int d = 0; d < kDirs && p.n; ++d)
                {
                    const float far = reach.at[level][d] + 0.02f, ds = kDir[d][0] * shape->w, dt = kDir[d][1] * shape->h;
                    clip(p, [&](const V &v) { return far * v.q - ds * v.s - dt * v.t; });
                }
            }
            if (!cut)
                keep();
            else if (out)
                for (int k = 2; k < p.n; ++k)
                {
                    out->push_back(p.v[0]);
                    out->push_back(p.v[k - 1]);
                    out->push_back(p.v[k]);
                }
            if (p.n)
                clip(p, [](const V &v) { return v.x; });
            if (p.n)
                clip(p, [](const V &v) { return v.y; });
            if (p.n)
                clip(p, [&](const V &v) { return x1 - v.x; });
            if (p.n)
                clip(p, [&](const V &v) { return y1 - v.y; });
            const float a = areaOf(p);
            r.area += a;
            if (edge * static_cast<float>(std::max(tw, th)) <= area2 * halfScale)
                r.largeArea += a;
        }
        return r;
    }
}
