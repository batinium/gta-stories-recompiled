// [sa] TOUCHICONS: see touch_icons.h.
#include "platform/touch/touch_icons.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

namespace touch::icons
{
    namespace
    {
        struct Builtin
        {
            const char *name;
            const char *svg;
        };
        const Builtin kBuiltin[] = {
#include "touch_icons.inc"
        };

        constexpr float kPi = 3.14159265358979f;

        struct Pt
        {
            float x, y;
        };
        using Contour = std::vector<Pt>;

        // the numbers and command letters of a path's d attribute
        struct Reader
        {
            const char *p, *end;
            void skip()
            {
                while (p < end && (std::isspace(static_cast<unsigned char>(*p)) || *p == ','))
                    ++p;
            }
            bool command(char &c)
            {
                skip();
                if (p >= end || !std::isalpha(static_cast<unsigned char>(*p)))
                    return false;
                c = *p++;
                return true;
            }
            // "1.5.5" is two numbers, "1-2" too
            bool number(float &v)
            {
                skip();
                char buf[48];
                size_t n = 0;
                bool dot = false, exp = false, digit = false;
                while (p < end && n + 1 < sizeof buf)
                {
                    const char c = *p;
                    if (std::isdigit(static_cast<unsigned char>(c)))
                        digit = true;
                    else if (c == '.' && !dot && !exp)
                        dot = true;
                    else if ((c == 'e' || c == 'E') && digit && !exp)
                        exp = true;
                    else if (!((c == '-' || c == '+') && (n == 0 || buf[n - 1] == 'e' || buf[n - 1] == 'E')))
                        break;
                    buf[n++] = c;
                    ++p;
                }
                buf[n] = 0;
                v = std::strtof(buf, nullptr);
                return digit;
            }
            // an arc's flag is one character and may touch the next number
            bool flag(bool &v)
            {
                skip();
                if (p >= end || (*p != '0' && *p != '1'))
                    return false;
                v = *p++ == '1';
                return true;
            }
        };

        void cubic(Contour &out, Pt a, Pt b, Pt c, Pt d)
        {
            constexpr int kSteps = 16;
            for (int i = 1; i <= kSteps; ++i)
            {
                const float t = static_cast<float>(i) / kSteps, u = 1.0f - t;
                out.push_back({u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x,
                               u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y});
            }
        }

        // the SVG elliptical svgArc (the specification's centre parameterisation) as line pieces
        void svgArc(Contour &out, Pt from, float rx, float ry, float degrees, bool large, bool sweep, Pt to)
        {
            rx = std::fabs(rx);
            ry = std::fabs(ry);
            if (rx < 1e-4f || ry < 1e-4f)
            {
                out.push_back(to);
                return;
            }
            const float phi = degrees * kPi / 180.0f, cs = std::cos(phi), sn = std::sin(phi);
            const float dx = (from.x - to.x) / 2, dy = (from.y - to.y) / 2;
            const float x = cs * dx + sn * dy, y = -sn * dx + cs * dy;
            const float grow = x * x / (rx * rx) + y * y / (ry * ry);
            if (grow > 1.0f)
            {
                rx *= std::sqrt(grow);
                ry *= std::sqrt(grow);
            }
            const float num = rx * rx * ry * ry - rx * rx * y * y - ry * ry * x * x;
            const float den = rx * rx * y * y + ry * ry * x * x;
            const float k = (large != sweep ? 1.0f : -1.0f) * std::sqrt(std::max(0.0f, num / std::max(den, 1e-9f)));
            const float cx1 = k * rx * y / ry, cy1 = -k * ry * x / rx;
            const float cx = cs * cx1 - sn * cy1 + (from.x + to.x) / 2, cy = sn * cx1 + cs * cy1 + (from.y + to.y) / 2;
            const float a0 = std::atan2((y - cy1) / ry, (x - cx1) / rx);
            float da = std::atan2((-y - cy1) / ry, (-x - cx1) / rx) - a0;
            if (sweep && da < 0)
                da += 2 * kPi;
            else if (!sweep && da > 0)
                da -= 2 * kPi;
            const int steps = std::max(2, static_cast<int>(std::ceil(std::fabs(da) / (kPi / 16))));
            for (int i = 1; i <= steps; ++i)
            {
                const float a = a0 + da * static_cast<float>(i) / steps;
                const float ex = rx * std::cos(a), ey = ry * std::sin(a);
                out.push_back({cx + cs * ex - sn * ey, cy + sn * ex + cs * ey});
            }
        }

        void flatten(std::string_view d, std::vector<Contour> &out)
        {
            Reader r{d.data(), d.data() + d.size()};
            Contour cur;
            Pt at{0, 0}, start{0, 0}, ctrl{0, 0};
            char cmd = 0, last = 0;
            const auto close = [&] {
                if (cur.size() > 2)
                    out.push_back(cur);
                cur.clear();
            };
            while (true)
            {
                char c = 0;
                if (r.command(c))
                    cmd = c;
                else if (!cmd || r.p >= r.end)
                    break;
                const bool rel = std::islower(static_cast<unsigned char>(cmd)) != 0;
                const char op = static_cast<char>(std::toupper(static_cast<unsigned char>(cmd)));
                const Pt base = rel ? at : Pt{0, 0};
                float a = 0, b = 0, e = 0, f = 0, g = 0, h = 0;
                if (op == 'Z')
                {
                    close();
                    at = start;
                    cmd = 0;
                    last = op;
                    continue;
                }
                if (op != 'M' && cur.empty())
                    cur.push_back(at);
                if (op == 'M')
                {
                    if (!r.number(a) || !r.number(b))
                        break;
                    close();
                    at = start = {base.x + a, base.y + b};
                    cur.push_back(at);
                    cmd = rel ? 'l' : 'L'; // more pairs are lines
                }
                else if (op == 'L')
                {
                    if (!r.number(a) || !r.number(b))
                        break;
                    at = {base.x + a, base.y + b};
                    cur.push_back(at);
                }
                else if (op == 'H' || op == 'V')
                {
                    if (!r.number(a))
                        break;
                    if (op == 'H')
                        at.x = base.x + a;
                    else
                        at.y = base.y + a;
                    cur.push_back(at);
                }
                else if (op == 'C' || op == 'S')
                {
                    Pt c1{};
                    if (op == 'C')
                    {
                        if (!r.number(a) || !r.number(b))
                            break;
                        c1 = {base.x + a, base.y + b};
                    }
                    else
                        c1 = (last == 'C' || last == 'S') ? Pt{2 * at.x - ctrl.x, 2 * at.y - ctrl.y} : at;
                    if (!r.number(e) || !r.number(f) || !r.number(g) || !r.number(h))
                        break;
                    const Pt c2{base.x + e, base.y + f}, to{base.x + g, base.y + h};
                    cubic(cur, at, c1, c2, to);
                    ctrl = c2;
                    at = to;
                }
                else if (op == 'Q' || op == 'T')
                {
                    Pt q{};
                    if (op == 'Q')
                    {
                        if (!r.number(a) || !r.number(b))
                            break;
                        q = {base.x + a, base.y + b};
                    }
                    else
                        q = (last == 'Q' || last == 'T') ? Pt{2 * at.x - ctrl.x, 2 * at.y - ctrl.y} : at;
                    if (!r.number(g) || !r.number(h))
                        break;
                    const Pt to{base.x + g, base.y + h};
                    cubic(cur, at, {at.x + 2.0f / 3 * (q.x - at.x), at.y + 2.0f / 3 * (q.y - at.y)},
                          {to.x + 2.0f / 3 * (q.x - to.x), to.y + 2.0f / 3 * (q.y - to.y)}, to);
                    ctrl = q;
                    at = to;
                }
                else if (op == 'A')
                {
                    bool large = false, sweep = false;
                    if (!r.number(a) || !r.number(b) || !r.number(e) || !r.flag(large) || !r.flag(sweep) || !r.number(g) || !r.number(h))
                        break;
                    const Pt to{base.x + g, base.y + h};
                    svgArc(cur, at, a, b, e, large, sweep, to);
                    at = to;
                }
                else
                    break;
                last = op;
            }
            close();
        }

        // the value of attribute `name` inside one tag
        std::string_view attribute(std::string_view tag, const char *name)
        {
            const size_t n = std::strlen(name);
            for (size_t i = tag.find(name); i != std::string_view::npos; i = tag.find(name, i + 1))
            {
                if (i == 0 || !std::isspace(static_cast<unsigned char>(tag[i - 1])))
                    continue;
                size_t q = i + n;
                if (q + 1 >= tag.size() || tag[q] != '=' || (tag[q + 1] != '"' && tag[q + 1] != '\''))
                    continue;
                const size_t stop = tag.find(tag[q + 1], q + 2);
                if (stop != std::string_view::npos)
                    return tag.substr(q + 2, stop - q - 2);
            }
            return {};
        }
    }

    std::string iconName(std::string_view label)
    {
        std::string out;
        for (const char c : label)
            out += (c == ' ' || c == '-') ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    }

    const std::vector<std::string> &builtinNames()
    {
        static const std::vector<std::string> names = [] {
            std::vector<std::string> v;
            for (const Builtin &b : kBuiltin)
                v.emplace_back(b.name);
            return v;
        }();
        return names;
    }

    // only corners of the viewBox, and all four of them
    bool covers(const Contour &c, float x, float y, float w, float h)
    {
        int seen = 0;
        for (const Pt &p : c)
        {
            const bool left = std::abs(p.x - x) < w * 0.01f, right = std::abs(p.x - x - w) < w * 0.01f;
            const bool top = std::abs(p.y - y) < h * 0.01f, bottom = std::abs(p.y - y - h) < h * 0.01f;
            if (!(left || right) || !(top || bottom))
                return false;
            seen |= 1 << ((right ? 1 : 0) + (bottom ? 2 : 0));
        }
        return seen == 15;
    }

    bool rasterizeSvg(std::string_view svg, int size, std::vector<uint8_t> &alpha)
    {
        if (size <= 0)
            return false;
        float vx = 0, vy = 0, vw = 512, vh = 512;
        if (const size_t at = svg.find("<svg"); at != std::string_view::npos)
        {
            const std::string_view box = attribute(svg.substr(at, svg.find('>', at) - at), "viewBox");
            Reader r{box.data(), box.data() + box.size()};
            float a, b, c, d;
            if (!box.empty() && r.number(a) && r.number(b) && r.number(c) && r.number(d) && c > 0 && d > 0)
                vx = a, vy = b, vw = c, vh = d;
        }
        std::vector<Contour> contours;
        Contour background;
        for (size_t at = svg.find("<path"); at != std::string_view::npos; at = svg.find("<path", at + 5))
        {
            const size_t stop = svg.find('>', at);
            if (stop == std::string_view::npos)
                break;
            const std::string_view tag = svg.substr(at, stop - at);
            if (attribute(tag, "fill") == "none")
                continue;
            // a background square (one outline over the whole viewBox, with other shapes drawn on it) is left out:
            // colours are ignored, so it would hide the picture
            std::vector<Contour> shape;
            flatten(attribute(tag, "d"), shape);
            if (shape.size() == 1 && covers(shape[0], vx, vy, vw, vh))
                background = std::move(shape[0]);
            else
                contours.insert(contours.end(), shape.begin(), shape.end());
        }
        if (contours.empty() && !background.empty())
            contours.push_back(std::move(background)); // the square is the whole picture
        const float scale = static_cast<float>(size) / std::max(vw, vh);
        const float ox = (static_cast<float>(size) - vw * scale) / 2, oy = (static_cast<float>(size) - vh * scale) / 2;
        for (Contour &c : contours)
            for (Pt &p : c)
                p = {(p.x - vx) * scale + ox, (p.y - vy) * scale + oy};

        // four sample rows per pixel row, exact cover along x
        constexpr int kSub = 4;
        std::vector<float> row(static_cast<size_t>(size));
        std::vector<std::pair<float, int>> cuts;
        alpha.assign(static_cast<size_t>(size) * static_cast<size_t>(size), 0);
        bool any = false;
        for (int y = 0; y < size; ++y)
        {
            std::fill(row.begin(), row.end(), 0.0f);
            for (int s = 0; s < kSub; ++s)
            {
                const float sy = static_cast<float>(y) + (static_cast<float>(s) + 0.5f) / kSub;
                cuts.clear();
                for (const Contour &c : contours)
                    for (size_t i = 0; i < c.size(); ++i)
                    {
                        const Pt a = c[i], b = c[(i + 1) % c.size()];
                        if ((a.y <= sy) != (b.y <= sy))
                            cuts.push_back({a.x + (sy - a.y) / (b.y - a.y) * (b.x - a.x), b.y > a.y ? 1 : -1});
                    }
                std::sort(cuts.begin(), cuts.end());
                int wind = 0;
                for (size_t i = 0; i + 1 < cuts.size(); ++i)
                {
                    wind += cuts[i].second;
                    if (!wind)
                        continue;
                    const float x0 = std::max(cuts[i].first, 0.0f), x1 = std::min(cuts[i + 1].first, static_cast<float>(size));
                    for (int x = static_cast<int>(x0); x < size && static_cast<float>(x) < x1; ++x)
                        row[x] += std::max(0.0f, std::min(x1, x + 1.0f) - std::max(x0, static_cast<float>(x))) / kSub;
                }
            }
            for (int x = 0; x < size; ++x)
            {
                const uint8_t v = static_cast<uint8_t>(std::clamp(row[x], 0.0f, 1.0f) * 255.0f + 0.5f);
                alpha[static_cast<size_t>(y) * size + x] = v;
                any = any || v;
            }
        }
        return any;
    }

    bool load(const std::string &name, const std::string &packDir, int size, std::vector<uint8_t> &alpha)
    {
        if (!packDir.empty())
        {
            std::ifstream in(packDir + "/" + name + ".svg", std::ios::binary);
            if (in)
            {
                const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (rasterizeSvg(text, size, alpha))
                    return true;
            }
        }
        for (const Builtin &b : kBuiltin)
            if (name == b.name)
                return rasterizeSvg(b.svg, size, alpha);
        return false;
    }
}
