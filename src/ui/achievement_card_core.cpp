// [sa] See achievement_card_core.h.
#include "util/str.h"
#include "ui/achievement_card_core.h"

#include <algorithm>
#include <cmath>

namespace ui::achcard
{
    // ---- cards ----
    Card lockedCard()
    {
        Card c;
        c.kind = Kind::Locked;
        c.description = lockedText();
        return c;
    }
    Card signedInCard(const std::string &user, int unlocked, int total)
    {
        Card c;
        c.kind = Kind::SignedIn;
        c.title = user;
        c.unlocked = unlocked;
        c.total = total;
        c.description = std::to_string(unlocked) + " of " + std::to_string(total) + " unlocked";
        return c;
    }
    Card connectionCard(bool back)
    {
        Card c;
        c.kind = Kind::Connection;
        c.ok = back;
        c.title = back ? "Back online" : "Connection lost";
        return c;
    }
    const char *cardHeading(Kind kind)
    {
        static const char *const kHeads[] = {"Achievement unlocked", "Achievement progress", "Signed in", "Achievements off", "Achievements"};
        const size_t i = static_cast<size_t>(kind);
        return i < sizeof kHeads / sizeof *kHeads ? kHeads[i] : "";
    }
    float ease(float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        const float u = 1.0f - t;
        return 1.0f - u * u * u;
    }
    float slideOffset(float slide, float h, float margin) { return -(1.0f - std::clamp(slide, 0.0f, 1.0f)) * (h + margin); }

    // ---- untrusted text ----
    namespace
    {
        // one UTF-8 character at s[i]: its code point and length, or length 0 for a bad byte
        size_t decodeOne(const std::string &s, size_t i, uint32_t &cp)
        {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x80)
            {
                cp = c;
                return 1;
            }
            size_t n = 0;
            uint32_t v = 0, lo = 0;
            if (c >= 0xC2 && c <= 0xDF) n = 2, v = c & 0x1Fu, lo = 0x80;
            else if (c >= 0xE0 && c <= 0xEF) n = 3, v = c & 0x0Fu, lo = 0x800;
            else if (c >= 0xF0 && c <= 0xF4) n = 4, v = c & 0x07u, lo = 0x10000;
            else return 0;
            if (i + n > s.size())
                return 0;
            for (size_t k = 1; k < n; ++k)
            {
                const unsigned char cc = static_cast<unsigned char>(s[i + k]);
                if ((cc & 0xC0) != 0x80)
                    return 0;
                v = (v << 6) | (cc & 0x3Fu);
            }
            if (v < lo || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF))
                return 0;
            cp = v;
            return n;
        }
        bool invisibleMark(uint32_t cp)
        {
            return (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069) || cp == 0xFEFF || cp == 0x061C;
        }
    }

    std::string sanitizeText(const std::string &text, size_t maxBytes)
    {
        std::string out;
        out.reserve(std::min(text.size(), maxBytes + 4));
        bool pendingSpace = false;
        auto put = [&](const char *p, size_t n) {
            if (pendingSpace && !out.empty())
                out += ' ';
            pendingSpace = false;
            out.append(p, n);
        };
        for (size_t i = 0; i < text.size();)
        {
            uint32_t cp = 0;
            size_t n = decodeOne(text, i, cp);
            if (n == 0)
            {
                put("\xEF\xBF\xBD", 3); // one U+FFFD per bad byte
                ++i;
                continue;
            }
            const std::string ch = text.substr(i, n);
            i += n;
            if (cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0x2028 || cp == 0x2029 || cp == 0x00A0)
                pendingSpace = true;
            else if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp < 0xA0) || invisibleMark(cp))
                continue;
            else
                put(ch.data(), ch.size());
        }
        if (out.size() > maxBytes)
        {
            const char *ell = "\xE2\x80\xA6";
            size_t keep = maxBytes >= 3 ? maxBytes - 3 : 0;
            while (keep > 0 && (static_cast<unsigned char>(out[keep]) & 0xC0) == 0x80) // not inside a character
                --keep;
            out.resize(keep);
            while (!out.empty() && out.back() == ' ')
                out.pop_back();
            out += ell;
            if (out.size() > maxBytes)
                out.clear();
        }
        return out;
    }

    void sanitizeCard(Card &c)
    {
        c.title = sanitizeText(c.title, kMaxTitleBytes);
        c.description = sanitizeText(c.description, kMaxDescriptionBytes);
        c.progress = sanitizeText(c.progress, kMaxProgressBytes);
        if (!(c.fraction >= 0.0f))
            c.fraction = -1.0f; // also a NaN
        else if (c.fraction > 1.0f)
            c.fraction = 1.0f;
        if (c.points < 0)
            c.points = 0;
        if (c.badgeW <= 0 || c.badgeH <= 0 || c.badgeW > 256 || c.badgeH > 256 ||
            c.badgeRgba.size() != static_cast<size_t>(c.badgeW) * static_cast<size_t>(c.badgeH) * 4u)
        {
            c.badgeRgba.clear();
            c.badgeW = c.badgeH = 0;
        }
    }

    // ---- text ----
    namespace
    {
        const char *const kEllipsis = "\xE2\x80\xA6"; // U+2026, as ui::theme::ellipsize
        // the UTF-8 characters of `s`
        std::vector<std::string> chars(const std::string &s)
        {
            std::vector<std::string> out;
            for (size_t i = 0; i < s.size();)
            {
                size_t n = 1;
                const unsigned char c = static_cast<unsigned char>(s[i]);
                if (c >= 0xF0) n = 4;
                else if (c >= 0xE0) n = 3;
                else if (c >= 0xC0) n = 2;
                n = std::min(n, s.size() - i);
                out.push_back(s.substr(i, n));
                i += n;
            }
            return out;
        }
        using sa_util::splitWords; // blank-separated words (src/util/str.h)
        // `line` + "..." fitting `maxW`: whole words dropped first, then characters
        std::string withEllipsis(std::string line, float size, float maxW, const Measure &m)
        {
            auto trimEnd = [](std::string &s) {
                while (!s.empty() && (s.back() == ' ' || s.back() == ',' || s.back() == ';' || s.back() == ':'))
                    s.pop_back();
            };
            trimEnd(line);
            while (!line.empty() && m(size, line + kEllipsis) > maxW)
            {
                const size_t sp = line.find_last_of(' ');
                if (sp != std::string::npos && sp > 0)
                    line.erase(sp);
                else
                {
                    std::vector<std::string> cs = chars(line);
                    cs.pop_back();
                    line.clear();
                    for (const std::string &c : cs)
                        line += c;
                }
                trimEnd(line);
            }
            return line + kEllipsis;
        }
    }

    std::vector<std::string> wrapLines(const std::string &text, float size, float maxW, int maxLines, const Measure &measure, bool &cut)
    {
        cut = false;
        std::vector<std::string> lines;
        if (maxLines < 1)
            return lines;
        std::string cur;
        auto flush = [&] {
            if (!cur.empty())
                lines.push_back(cur);
            cur.clear();
        };
        for (const std::string &w : splitWords(text))
        {
            const std::string trial = cur.empty() ? w : cur + " " + w;
            if (measure(size, trial) <= maxW)
            {
                cur = trial;
                continue;
            }
            flush();
            if (measure(size, w) <= maxW)
            {
                cur = w;
                continue;
            }
            for (const std::string &c : chars(w)) // a word wider than a line
            {
                if (!cur.empty() && measure(size, cur + c) > maxW)
                    flush();
                cur += c;
            }
        }
        flush();
        if (static_cast<int>(lines.size()) > maxLines)
        {
            cut = true;
            lines.resize(static_cast<size_t>(maxLines));
            // the cut text is what comes after the last whole line: the last line ends with the ellipsis
            lines.back() = withEllipsis(lines.back(), size, maxW, measure);
        }
        return lines;
    }

    // ---- the queue ----
    Queue::Timing Queue::timingFor(Kind kind, size_t waiting)
    {
        Timing t;
        switch (kind)
        {
        case Kind::Unlocked: t.life = 5.0f; break;
        case Kind::Progress: t.life = 3.0f, t.in = 0.25f, t.out = 0.3f; break;
        case Kind::SignedIn: t.life = 4.0f; break;
        case Kind::Locked: t.life = 6.0f; break;
        case Kind::Connection: t.life = 3.5f; break;
        }
        const float k = waiting == 0 ? 1.0f : waiting == 1 ? 0.85f : waiting == 2 ? 0.7f : waiting <= 4 ? 0.58f : waiting <= 8 ? 0.46f : 0.36f;
        t.life = std::max(1.3f, t.life * k);
        const float ks = std::max(0.6f, k);
        t.in *= ks;
        t.out *= ks;
        return t;
    }

    void Queue::push(Card card)
    {
        if (card.kind == Kind::Progress)
        {
            m_pending.erase(std::remove_if(m_pending.begin(), m_pending.end(), [](const Card &c) { return c.kind == Kind::Progress; }), m_pending.end());
            if (m_active && m_card.kind == Kind::Progress)
            {
                m_card = std::move(card); // the card on show shows the newer number and holds again
                m_age = std::min(m_age, m_timing.in);
                return;
            }
        }
        m_pending.push_back(std::move(card));
        if (!m_active && m_gap <= 0.0f)
            start();
    }

    void Queue::reset()
    {
        m_pending.clear();
        m_card = Card();
        m_active = false;
        m_age = m_gap = 0.0f;
    }

    void Queue::start()
    {
        if (m_pending.empty())
            return;
        m_card = std::move(m_pending.front());
        m_pending.erase(m_pending.begin());
        m_timing = timingFor(m_card.kind, m_pending.size());
        m_age = 0.0f;
        m_active = true;
        ++m_started;
    }

    void Queue::advance(float dt, bool visible)
    {
        if (!visible || dt <= 0.0f)
            return;
        dt = std::min(dt, 0.25f); // a stalled frame does not eat a card
        if (m_active)
        {
            m_age += dt;
            if (m_age >= m_timing.life)
            {
                m_active = false;
                m_card = Card();
                m_gap = 0.12f;
            }
        }
        else if (m_gap > 0.0f)
            m_gap -= dt;
        if (!m_active && m_gap <= 0.0f)
            start();
    }

    Queue::View Queue::view() const
    {
        View v;
        if (!m_active)
            return v;
        v.card = &m_card;
        v.age = m_age;
        v.life = m_timing.life;
        const float leave = m_timing.life - m_timing.out;
        if (m_age < m_timing.in)
        {
            v.slide = ease(m_age / m_timing.in);
            v.alpha = std::clamp(m_age / (m_timing.in * 0.8f), 0.0f, 1.0f);
        }
        else if (m_age > leave)
        {
            const float u = std::clamp((m_timing.life - m_age) / m_timing.out, 0.0f, 1.0f);
            v.slide = ease(u);
            v.alpha = u;
        }
        else
            v.slide = v.alpha = 1.0f;
        return v;
    }

    // ---- size ----
    Layout layoutCard(const Card &card, float fs, float availW, const Measure &measure)
    {
        Layout L;
        L.progress = card.kind == Kind::Progress;
        const float k = L.progress ? 0.86f : 1.0f;
        L.pad = std::round(0.7f * fs * k);
        L.titleSize = std::round(fs * k);
        L.headSize = std::round(fs * 0.7f * k);
        L.descSize = std::round(fs * 0.84f * k);
        L.lineH[0] = std::round(L.headSize * 1.25f);
        L.lineH[1] = std::round(L.titleSize * 1.25f);
        L.lineH[2] = std::round(L.descSize * 1.25f);
        L.badge = std::round(fs * (L.progress ? 2.3f : 3.4f));
        const float gap = std::round(0.7f * fs * k);
        L.w = std::min(availW, std::round(fs * (L.progress ? 19.0f : 27.0f)));
        L.head = L.progress ? "" : card.head.empty() ? cardHeading(card.kind) : card.head;
        if (card.kind == Kind::Unlocked && card.points > 0)
            L.ptsW = std::max(measure(L.titleSize * 1.15f, std::to_string(card.points)), measure(L.headSize, card.pointsWord)) + gap;
        else if (L.progress && !card.progress.empty())
            L.ptsW = measure(L.descSize, card.progress) + gap;
        L.textX = L.pad + L.badge + gap;
        L.textW = std::max(fs * 4.0f, L.w - L.textX - L.pad - L.ptsW);
        bool cutT = false, cutD = false;
        L.titleLines = wrapLines(card.title, L.titleSize, L.textW, L.progress ? 1 : 2, measure, cutT);
        L.descLines = wrapLines(card.description, L.descSize, L.textW, card.kind == Kind::Locked ? 3 : L.progress ? 1 : 2, measure, cutD);
        L.cut = cutT || cutD;
        float th = 0.0f;
        if (!L.head.empty())
            th += L.lineH[0] + std::round(fs * 0.08f);
        th += L.lineH[1] * static_cast<float>(L.titleLines.size());
        th += L.lineH[2] * static_cast<float>(L.descLines.size());
        if (L.progress && card.fraction >= 0.0f)
        {
            L.barH = std::max(3.0f, std::round(fs * 0.3f));
            th += std::round(fs * 0.25f) + L.barH;
        }
        L.h = std::max(L.badge, th) + L.pad * 2.0f;
        return L;
    }

    // ---- place ----
    namespace
    {
        Rect grown(const Rect &r, float g) { return {r.l - g, r.t - g, r.r + g, r.b + g}; }

        // x of a w-wide card in [xl, xr] clear of `blockers` over the rows y0..y1, nearest `want`; false when none
        bool freeX(float xl, float xr, float y0, float y1, float w, float want, const std::vector<Rect> &blockers, float &x)
        {
            std::vector<std::pair<float, float>> busy;
            for (const Rect &b : blockers)
                if (b.t < y1 && b.b > y0 && b.r > xl && b.l < xr)
                    busy.push_back({std::max(b.l, xl), std::min(b.r, xr)});
            std::sort(busy.begin(), busy.end());
            std::vector<std::pair<float, float>> gaps;
            float at = xl;
            for (const auto &b : busy)
            {
                if (b.first > at)
                    gaps.push_back({at, b.first});
                at = std::max(at, b.second);
            }
            if (xr > at)
                gaps.push_back({at, xr});
            bool found = false;
            float best = 0.0f, bestD = 1e30f;
            for (const auto &g : gaps)
            {
                if (g.second - g.first < w - 0.5f)
                    continue;
                const float cx = std::clamp(want, g.first, g.second - w);
                const float d = std::fabs(cx - want);
                if (d < bestD)
                    bestD = d, best = cx, found = true;
            }
            x = best;
            return found;
        }
    }

    bool tryPlace(const Env &env, float w, float h, Rect &out, int *rule, bool topOnly)
    {
        auto done = [&](float x, float y, int r) {
            out = {x, y, x + w, y + h};
            if (rule)
                *rule = r;
            return true;
        };
        const float margin = std::round(0.6f * env.fs), g = std::round(0.25f * env.fs);
        Rect area = env.safe.valid() ? env.safe : env.screen;
        if (env.screen.valid())
            area = {std::max(area.l, env.screen.l), std::max(area.t, env.screen.t), std::min(area.r, env.screen.r), std::min(area.b, env.screen.b)};
        std::vector<Rect> block;
        for (const Rect &b : env.blockers)
            block.push_back(grown(b, g));
        const float top = std::max(area.t + margin, env.topRowBottom > 0.0f ? env.topRowBottom + margin : 0.0f);
        const Rect pic = env.pic.valid() ? env.pic : area;
        const float wantMid = (area.l + area.r) * 0.5f;
        float x = 0.0f;

        // 1. a band outside the picture (above it, below it): a portrait phone's room under the picture
        if (env.pic.valid())
        {
            const float yTop = top, yBot = pic.b + margin;
            if (pic.t - area.t >= h + margin * 2.0f && freeX(area.l + margin, area.r - margin, yTop, yTop + h, w, wantMid - w * 0.5f, block, x))
                return done(x, yTop, 1);
            if (area.b - pic.b >= h + margin * 2.0f && freeX(area.l + margin, area.r - margin, yBot, yBot + h, w, wantMid - w * 0.5f, block, x))
                return done(x, yBot, 1);
        }
        // 2. / 3. inside the picture: its top, then under each HUD zone
        std::vector<Rect> avoid = block;
        const float pw = pic.w(), ph = pic.h();
        for (const Rect &z : env.hud)
            avoid.push_back(grown({pic.l + z.l / 640.0f * pw, pic.t + z.t / 448.0f * ph, pic.l + z.r / 640.0f * pw, pic.t + z.b / 448.0f * ph}, g));
        std::vector<float> ys = {std::max(top, pic.t + margin)};
        std::vector<float> below;
        for (const Rect &a : avoid)
            below.push_back(a.b + g);
        std::sort(below.begin(), below.end());
        for (float y : below)
            if (y > ys.back() + 1.0f)
                ys.push_back(y);
        const float xl = std::max(area.l, pic.l) + margin, xr = std::min(area.r, pic.r) - margin;
        const float yMax = std::min(area.b, pic.b) - margin;
        for (size_t i = 0; i < ys.size() && !(topOnly && i > 0); ++i)
        {
            if (ys[i] + h > yMax)
                break;
            const float mid = (std::max(area.l, pic.l) + std::min(area.r, pic.r)) * 0.5f;
            if (freeX(xl, xr, ys[i], ys[i] + h, w, mid - w * 0.5f, avoid, x))
                return done(x, ys[i], i == 0 ? 2 : 3);
        }
        return false;
    }

    Placed arrange(const Env &env, const Card &card, const Measure &measure)
    {
        Placed p;
        const Rect area = env.safe.valid() ? env.safe : env.screen;
        const float availW = std::max(env.fs * 8.0f, area.w() - 2.0f * std::round(0.6f * env.fs));
        p.layout = layoutCard(card, env.fs, availW, measure);
        if (tryPlace(env, p.layout.w, p.layout.h, p.rect, &p.rule, true))
            return p;
        // a narrower card at the top: the text wraps more, the card is taller
        for (const float f : {0.78f, 0.62f})
        {
            const Layout n = layoutCard(card, env.fs, std::max(env.fs * 12.0f, p.layout.w * f), measure);
            if (tryPlace(env, n.w, n.h, p.rect, &p.rule, true))
            {
                p.layout = n;
                p.rule = 4;
                return p;
            }
        }
        // under a HUD zone, full width, then narrower
        if (tryPlace(env, p.layout.w, p.layout.h, p.rect, &p.rule))
            return p;
        for (const float f : {0.78f, 0.62f})
        {
            const Layout n = layoutCard(card, env.fs, std::max(env.fs * 12.0f, p.layout.w * f), measure);
            if (tryPlace(env, n.w, n.h, p.rect, &p.rule))
            {
                p.layout = n;
                return p;
            }
        }
        // nothing clear (a tiny window): the top, centred on the picture
        const float x = std::clamp((env.pic.valid() ? (env.pic.l + env.pic.r) * 0.5f : (area.l + area.r) * 0.5f) - p.layout.w * 0.5f, area.l, std::max(area.l, area.r - p.layout.w));
        const float y = std::max(area.t + std::round(0.6f * env.fs), env.topRowBottom > 0.0f ? env.topRowBottom + std::round(0.6f * env.fs) : 0.0f);
        p.rect = {x, y, x + p.layout.w, y + p.layout.h};
        p.rule = 5;
        return p;
    }
}
