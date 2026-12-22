// [sa] SA_FRAMEWATCH=<folder> (diagnostics, docs/DEBUGGING.md "Single-frame faults"): every shown picture is compared with the one
// before and the one after it, and so are the mod models' draws. A frame that differs a lot from both neighbours while those agree
// (a black frame, a surface over the whole view), and a host mesh drawn in frames N-1 and N+1 but not in N (a car's lights gone for
// one frame), are counted; the first ones are written out: the three pictures and what the frame drew that its neighbours did not.
// Included by gs_hw.cpp only (its Frame / NativeDrawCmd types). Main thread, between execute() and the present.
#pragma once

class FrameWatch
{
public:
    static const char *folder()
    {
        static const char *e = std::getenv("SA_FRAMEWATCH");
        return e && *e ? e : nullptr;
    }

    // before execute(): the boxes of the meshes the frame makes, and a copy of what it draws
    void record(const Frame &f)
    {
        for (const MeshCreate &m : f.meshes)
            if (m.stride >= 12u)
            {
                const uint32_t n = static_cast<uint32_t>(m.bytes.size() / m.stride);
                m_boxes[m.key] = boxOf(m.bytes.data(), m.stride, n);
                std::vector<float> &v = m_points[m.key];
                v.resize(size_t(n) * 3u);
                for (uint32_t i = 0; i < n; ++i)
                    std::memcpy(&v[size_t(i) * 3u], m.bytes.data() + size_t(m.stride) * i, 12u);
            }
        for (const Cmd &c : f.cmds)
        {
            ++m_next.cmds;
            if (c.type == CmdType::NativeDraw)
            {
                const NativeDrawCmd &n = f.nativeDraws[c.index];
                Draw d;
                d.key = n.meshKey;
                d.order = m_next.cmds;
                d.tex = n.s.texKey;
                d.count = n.drawCount;
                d.kind = n.kind;
                d.transient = n.transient;
                d.state = n.s;
                std::memcpy(d.m, n.constants, sizeof(d.m));
                std::memcpy(d.c, n.constants, sizeof(d.c));
                if (n.transient)
                {
                    const uint32_t stride = n.kind == GSNativeDraw::VcsLit ? 48u : 32u;
                    if (size_t(n.transientOffset) + size_t(stride) * n.vertexCount <= f.nativeBytes.size())
                        d.box = boxOf(f.nativeBytes.data() + n.transientOffset, stride, n.vertexCount);
                }
                else if (auto it = m_boxes.find(n.meshKey); it != m_boxes.end())
                    d.box = it->second;
                m_next.draws.push_back(d);
            }
            else if (c.type == CmdType::Draw)
            {
                const DrawCmd &g = f.draws[c.index];
                if (g.s.fbw != 10u)
                    continue;
                Gs q;
                q.s = g.s;
                q.order = m_next.cmds;
                q.count = g.count;
                for (uint32_t i = 0; i < g.count && g.first + i < f.vertices.size(); ++i)
                {
                    const HwVertex &v = f.vertices[g.first + i];
                    q.x0 = std::min(q.x0, v.x), q.x1 = std::max(q.x1, v.x);
                    q.y0 = std::min(q.y0, v.y), q.y1 = std::max(q.y1, v.y);
                }
                m_next.gs.push_back(q);
                // the game's picture is done: its copy into the display buffer (a recorded frame can end in the middle of one)
                if (g.s.fbp == 0u && g.s.texIsRt && q.x1 - q.x0 > 600.0f && q.y1 - q.y0 > 400.0f)
                {
                    m_next.serial = ++m_serial;
                    m_ring.push_back(std::move(m_next));
                    m_next = Shot{};
                    ++m_closed;
                }
            }
        }
    }

    // after composeDisplay()
    void shown(rhi::Device &dev, rhi::Texture *display)
    {
        if (!m_closed || !display)
            return;
        m_closed = 0;
        const auto &d = display->desc();
        m_ring.back().pixels = dev.readTextureAsync(*display, 0, 0, d.width, d.height);
        while (m_ring.size() >= 5u) // the middle one's neighbours have been read by now (two frames in flight)
        {
            compare(m_ring[0], m_ring[1], m_ring[2]);
            m_ring.pop_front();
        }
    }

private:
    struct Box
    {
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    };
    struct Draw
    {
        uint64_t key = 0, tex = 0;
        uint32_t count = 0, kind = 0;
        bool transient = false;
        HwState state{};
        float m[16] = {}, c[124] = {};
        uint32_t order = 0;
        Box box;
    };
    struct Gs
    {
        HwState s{};
        uint32_t count = 0, order = 0;
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    };
    static constexpr int kW = 64, kH = 40;
    struct Shot
    {
        uint64_t serial = 0;
        uint32_t cmds = 0;
        bool small = false;
        std::shared_ptr<rhi::Readback> pixels;
        std::vector<Draw> draws;
        std::vector<Gs> gs;
        std::array<std::array<float, 3>, kW * kH> cell{};
    };

    static Box boxOf(const uint8_t *p, uint32_t stride, uint32_t n)
    {
        Box b;
        for (uint32_t i = 0; i < n; ++i)
        {
            float v[3];
            std::memcpy(v, p + size_t(stride) * i, sizeof(v));
            for (int k = 0; k < 3; ++k)
                b.lo[k] = std::min(b.lo[k], v[k]), b.hi[k] = std::max(b.hi[k], v[k]);
        }
        return b;
    }

    static bool shrink(Shot &s)
    {
        if (s.small)
            return true;
        if (!s.pixels || !s.pixels->done() || s.pixels->failed())
            return false;
        const uint32_t w = s.pixels->width, h = s.pixels->height, pitch = s.pixels->rowPitch();
        std::array<uint32_t, kW * kH> n{};
        for (uint32_t y = 1; y < h; y += 4)
            for (uint32_t x = 1; x < w; x += 4)
            {
                const uint8_t *px = s.pixels->data() + size_t(pitch) * y + x * 4u;
                const size_t c = size_t(y * kH / h) * kW + x * kW / w;
                for (int k = 0; k < 3; ++k)
                    s.cell[c][size_t(k)] += px[k];
                ++n[c];
            }
        for (size_t c = 0; c < s.cell.size(); ++c)
            for (float &v : s.cell[c])
                v /= float(std::max(1u, n[c]));
        return s.small = true;
    }

    static float apart(const std::array<float, 3> &a, const std::array<float, 3> &b)
    {
        return std::max({std::fabs(a[0] - b[0]), std::fabs(a[1] - b[1]), std::fabs(a[2] - b[2])});
    }

    // the part of the picture (0..1) a draw's box covers, its 8 corners through the window matrix (GS pixels + XYOFFSET)
    static float cover(const Draw &d, float out[5])
    {
        float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f, wMin = 1e30f;
        bool behind = false;
        for (int i = 0; i < 8; ++i)
        {
            const float p[3] = {i & 1 ? d.box.hi[0] : d.box.lo[0], i & 2 ? d.box.hi[1] : d.box.lo[1], i & 4 ? d.box.hi[2] : d.box.lo[2]};
            float s[4];
            for (int k = 0; k < 4; ++k)
                s[k] = d.m[k] * p[0] + d.m[4 + k] * p[1] + d.m[8 + k] * p[2] + d.m[12 + k];
            wMin = std::min(wMin, s[3]);
            if (s[3] < 0.1f)
            {
                behind = true;
                continue;
            }
            x0 = std::min(x0, s[0] / s[3]), x1 = std::max(x1, s[0] / s[3]);
            y0 = std::min(y0, s[1] / s[3]), y1 = std::max(y1, s[1] / s[3]);
        }
        out[0] = x0, out[1] = y0, out[2] = x1, out[3] = y1, out[4] = wMin;
        if (behind)
            return 1.0f;
        const float w = std::max(0.0f, std::min(x1, 2368.0f) - std::max(x0, 1728.0f)), h = std::max(0.0f, std::min(y1, 2272.0f) - std::max(y0, 1824.0f));
        return w * h / (640.0f * 448.0f);
    }

    // the part of the picture a draw's triangles cover (overlaps count twice), each cut where the depth w is under `nearW` and at the
    // picture's edges, as the GPU's homogeneous clip does
    float covered(const Draw &d, float nearW) const
    {
        const auto it = m_points.find(d.key);
        if (it == m_points.end() || it->second.size() < 9u)
            return 0.0f;
        const float planes[5][3] = {{0, 0, 1}, {1, 0, -1728.0f}, {-1, 0, 2368.0f}, {0, 1, -1824.0f}, {0, -1, 2272.0f}};
        const size_t n = std::min<size_t>(d.count, it->second.size() / 3u), step = d.state.mode == 5u ? 3u : 1u;
        std::vector<std::array<float, 3>> p(n), poly, next;
        for (size_t i = 0; i < n; ++i)
            for (int k = 0; k < 3; ++k)
            {
                const int r = k == 2 ? 3 : k;
                const float *v = &it->second[i * 3u];
                p[i][size_t(k)] = d.m[r] * v[0] + d.m[4 + r] * v[1] + d.m[8 + r] * v[2] + d.m[12 + r];
            }
        double area = 0.0;
        for (size_t i = 0; i + 2u < n; i += step)
        {
            poly.assign({p[i], p[i + 1u], p[i + 2u]});
            for (int q = 0; q < 5 && poly.size() >= 3u; ++q)
            {
                auto side = [&](const std::array<float, 3> &v) { return v[0] * planes[q][0] + v[1] * planes[q][1] + v[2] * planes[q][2] - (q == 0 ? nearW : 0.0f); };
                next.clear();
                for (size_t j = 0; j < poly.size(); ++j)
                {
                    const auto &u = poly[j], &v = poly[(j + 1u) % poly.size()];
                    const float a = side(u), b = side(v);
                    if (a >= 0.0f)
                        next.push_back(u);
                    if ((a >= 0.0f) != (b >= 0.0f))
                    {
                        const float t = a / (a - b);
                        next.push_back({u[0] + (v[0] - u[0]) * t, u[1] + (v[1] - u[1]) * t, u[2] + (v[2] - u[2]) * t});
                    }
                }
                poly.swap(next);
            }
            double s = 0.0;
            for (size_t j = 0; j < poly.size() && poly.size() >= 3u; ++j)
            {
                const auto &u = poly[j], &v = poly[(j + 1u) % poly.size()];
                s += double(u[0] / u[2] - 2048.0f) * (v[1] / v[2] - 2048.0f) - double(v[0] / v[2] - 2048.0f) * (u[1] / u[2] - 2048.0f);
            }
            area += std::fabs(s) * 0.5;
        }
        return static_cast<float>(area / (640.0 * 448.0));
    }

    uint32_t atEye(const Draw &d) const
    {
        float r[5];
        if (cover(d, r) < 1.0f || r[4] > 0.0f)
            return 0u;
        const auto it = m_points.find(d.key);
        uint32_t n = 0;
        for (size_t i = 0; it != m_points.end() && i + 2u < it->second.size(); i += 3u)
        {
            const float *v = &it->second[i];
            const float w = d.m[3] * v[0] + d.m[7] * v[1] + d.m[11] * v[2] + d.m[15];
            n += std::fabs(w) < 1e-6f;
        }
        return n;
    }

    // the mod models' draws; SA_FRAMEWATCH_ALL=1: the disc's own models too (does the game itself leave a part out?)
    static bool watched(const Draw &d)
    {
        static const char *e = std::getenv("SA_FRAMEWATCH_ALL");
        static const bool all = e && *e == '1';
        return all || (d.key >> 56) == 0xF3u;
    }

    void compare(Shot &a, Shot &b, Shot &c)
    {
        ++m_frames;
        const bool pictures = shrink(a) && shrink(b) && shrink(c);
        int bad = 0;
        float dark = 0.0f;
        if (pictures)
            for (size_t i = 0; i < b.cell.size(); ++i)
            {
                const float one = std::min(apart(a.cell[i], b.cell[i]), apart(b.cell[i], c.cell[i])) - apart(a.cell[i], c.cell[i]);
                bad += one > 14.0f ? 1 : 0;
                dark += (b.cell[i][1] - a.cell[i][1]) / float(b.cell.size());
            }
        else
            ++m_unread;
        // the host meshes (mod models) and their textures: in a and c, not in b
        auto keys = [](const Shot &s) {
            std::unordered_map<uint64_t, uint32_t> k;
            for (const Draw &d : s.draws)
                if (!d.transient && watched(d))
                    ++k[d.key ^ (d.tex * 0x9E3779B97F4A7C15ull)];
            return k;
        };
        const auto ka = keys(a), kb = keys(b), kc = keys(c);
        std::vector<const Draw *> gone;
        for (const Draw &d : a.draws)
            if (!d.transient && watched(d))
            {
                const uint64_t k = d.key ^ (d.tex * 0x9E3779B97F4A7C15ull);
                if (kc.count(k) && !kb.count(k))
                    gone.push_back(&d);
            }
        const bool big = bad > kW * kH / 6, holes = !gone.empty();
        // vertices on the plane through the eye (w = 0), and mod models whose alpha test is another one than in the frames around
        uint32_t onEye = 0;
        std::unordered_map<uint64_t, const Draw *> first;
        for (const Draw &d : a.draws)
            if ((d.key >> 56) == 0xF3u && d.c[120] > 0.0f)
                first.emplace(d.key, &d);
        bool flip = false;
        auto test = [](const HwState &x) { return x.ate ? uint32_t(x.atst) << 16 | uint32_t(x.aref) << 8 | x.afail | 1u << 20 : 0u; };
        std::unordered_map<uint64_t, const Draw *> last;
        for (const Draw &d : c.draws)
            if ((d.key >> 56) == 0xF3u && d.c[120] > 0.0f)
                last.emplace(d.key, &d);
        for (const Draw &d : b.draws)
        {
            if (!d.transient && (d.state.mode == 4u ? d.c[47] == 1.0f : d.c[59] == 1.0f && d.c[58] == 0.0f)) // not cut at the near plane
                onEye += atEye(d);
            if ((d.key >> 56) != 0xF3u || d.c[120] <= 0.0f)
                continue;
            ++m_tests[test(d.state)];
            const auto p = first.find(d.key), n = last.find(d.key);
            flip |= p != first.end() && n != last.end() && test(p->second->state) == test(n->second->state) && test(d.state) != test(p->second->state);
        }
        m_flips += flip;
        m_eye += onEye != 0u;
        m_eyeBig += onEye != 0u && big;
        if (onEye)
            std::fprintf(stderr, "[framewatch] frame %llu: %u vertices on the plane through the eye%s\n", (unsigned long long)b.serial, onEye, big ? ", single-frame picture" : "");
        m_big += big, m_holes += holes;
        if (big || holes)
            report(a, b, c, bad, dark, gone, big);
        if (m_frames % 1000u == 0u)
            std::fprintf(stderr, "[framewatch] %llu frames compared: %llu single-frame pictures, %llu with a mod model part missing (%llu not read), %llu with another alpha test on a mod model for one frame, "
                                 "%llu with a vertex at w = 0 (%llu of them single-frame pictures)\n",
                         (unsigned long long)m_frames, (unsigned long long)m_big, (unsigned long long)m_holes, (unsigned long long)m_unread, (unsigned long long)m_flips,
                         (unsigned long long)m_eye, (unsigned long long)m_eyeBig);
        if (m_frames % 1000u == 0u)
            for (const auto &[t, n] : m_tests)
                std::fprintf(stderr, "[framewatch] mod model draws with alpha test atst %u aref %u afail %u%s: %llu\n", t >> 16 & 15u, t >> 8 & 255u, t & 255u, t ? "" : " (off)", (unsigned long long)n);
    }

    void report(const Shot &a, const Shot &b, const Shot &c, int bad, float dark, const std::vector<const Draw *> &gone, bool big)
    {
        float nearest = 1e30f, widest = 0.0f, rect[5];
        for (const Draw *d : gone)
            widest = std::max(widest, cover(*d, rect)), nearest = std::min(nearest, rect[4]);
        std::fprintf(stderr, "[framewatch] frame %llu: %d of %d cells changed for one frame (green %+.1f), %zu mod model draws missing (nearest %.0f m, largest %.4f%% of the view), natives %zu / %zu / %zu\n",
                     (unsigned long long)b.serial, bad, kW * kH, dark, gone.size(), gone.empty() ? 0.0f : nearest, widest * 100.0f, a.draws.size(), b.draws.size(), c.draws.size());
        int &left = big ? m_leftBig : m_leftHoles;
        if (left-- <= 0)
            return;
        const std::string base = std::string(folder()) + "/f" + std::to_string(b.serial) + (big ? "_big" : "_hole");
        const Shot *three[3] = {&a, &b, &c};
        for (int i = 0; i < 3; ++i)
            if (three[i]->pixels && three[i]->pixels->done())
            {
                const auto &p = *three[i]->pixels;
                std::vector<uint8_t> px(size_t(p.width) * p.height * 4u);
                for (uint32_t y = 0; y < p.height; ++y)
                    std::memcpy(px.data() + size_t(p.width) * 4u * y, p.data() + size_t(p.rowPitch()) * y, size_t(p.width) * 4u);
                writePpm(base + "_" + std::to_string(i) + ".ppm", px.data(), p.width, p.height);
            }
        FILE *out = std::fopen((base + ".txt").c_str(), "w");
        if (!out)
            return;
        auto line = [&](const char *what, const Draw &d) {
            float r[5];
            const float k = cover(d, r);
            std::fprintf(out, "%s cover %.2f k%u mode%u tr%d mesh %016llx tex %016llx %ux%u n%u abe%u ate%u atst%u aref%u zte%u ztst%u zmsk%u box (%.1f %.1f %.1f)..(%.1f %.1f %.1f) "
                              "screen (%.0f %.0f)..(%.0f %.0f) wmin %.2f\n   m",
                         what, k, d.kind, d.state.mode, d.transient ? 1 : 0, (unsigned long long)d.key, (unsigned long long)d.tex, d.state.tw, d.state.th, d.count,
                         d.state.abe, d.state.ate, d.state.atst, d.state.aref, d.state.zte, d.state.ztst, d.state.zmsk, d.box.lo[0], d.box.lo[1], d.box.lo[2],
                         d.box.hi[0], d.box.hi[1], d.box.hi[2], r[0], r[1], r[2], r[3], r[4]);
            for (float v : d.m)
                std::fprintf(out, " %.3f", v);
            std::fprintf(out, "\n   col");
            for (int i = 48; i < 88; ++i)
                std::fprintf(out, " %.2f", d.c[i]);
            std::fprintf(out, "\n");
        };
        for (const Draw *d : gone)
            line("GONE", *d);
        // the same draw (key, how many of that key before it) in the frame before: what changed of its state, and how much of the
        // picture its triangles cover now and then
        std::unordered_map<uint64_t, std::vector<const Draw *>> before;
        for (const Draw &d : a.draws)
            before[d.key].push_back(&d);
        std::unordered_map<uint64_t, size_t> seen;
        for (const Draw &d : b.draws)
        {
            const auto it = before.find(d.key);
            const size_t nth = seen[d.key]++;
            const Draw *o = it != before.end() && nth < it->second.size() ? it->second[nth] : nullptr;
            const float k = covered(d, 1e-4f), was = o ? covered(*o, 1e-4f) : 0.0f;
            if (big && k > 0.1f && k > was * 1.3f)
            {
                std::fprintf(out, "@%u covers %.2f (before %.2f; cut at w 0.1: %.2f, at 0.3: %.2f)\n", d.order, k, was, covered(d, 0.1f), covered(d, 0.3f));
                line(o ? "BIG GROWN" : "BIG NEW", d);
            }
            if (d.transient || (d.key >> 56) != 0xF3u || !o)
                continue;
            const uint8_t *x = reinterpret_cast<const uint8_t *>(&d.state), *y = reinterpret_cast<const uint8_t *>(&o->state);
            std::string diff;
            char t[64];
            for (size_t i = 0; i < sizeof(HwState); ++i)
                if (x[i] != y[i])
                    std::snprintf(t, sizeof(t), " s%zu:%u>%u", i, y[i], x[i]), diff += t;
            for (int i = 16; i < 100; ++i)
                if (std::fabs(d.c[i] - o->c[i]) > 8.0f + 0.2f * std::fabs(o->c[i]))
                    std::snprintf(t, sizeof(t), " c%d:%.1f>%.1f", i, o->c[i], d.c[i]), diff += t;
            if (!diff.empty())
                std::fprintf(out, "DIFF @%u mesh %016llx%s\n", d.order, (unsigned long long)d.key, diff.c_str());
        }
        for (int i = 0; i < 3; ++i)
        {
            std::fprintf(out, "GS draws of frame %d (%u commands)\n", i, three[i]->cmds);
            for (const Gs &g : three[i]->gs)
                if ((g.x1 - g.x0) * (g.y1 - g.y0) > 640.0f * 448.0f * 0.3f)
                    std::fprintf(out, "  @%u fbp%u tex %016llx rt%u %ux%u n%u abe%u (%u%u%u%u fix%u) ate%u zte%u ztst%u zmsk%u box %.0f %.0f %.0f %.0f\n", g.order, g.s.fbp, (unsigned long long)g.s.texKey,
                                 g.s.texIsRt, g.s.tw, g.s.th, g.count, g.s.abe, g.s.ba, g.s.bb, g.s.bc, g.s.bd, g.s.fix, g.s.ate, g.s.zte, g.s.ztst, g.s.zmsk, g.x0, g.y0, g.x1, g.y1);
        }
        for (int i = 0; i < 3; ++i) // the mod models' parts in drawing order: chain, game frame and display frame each came from
        {
            std::fprintf(out, "HOST draws of frame %d\n", i);
            uint64_t last = 0;
            for (const Draw &d : three[i]->draws)
            {
                if ((d.key >> 56) != 0xF3u || d.c[120] <= 0.0f || (d.key >> 16 == last >> 16 && d.m[12] == d.m[14]))
                    continue;
                if (d.key >> 16 == last >> 16)
                    continue;
                last = d.key;
                const int path = static_cast<int>(d.c[123]);
                std::fprintf(out, "  @%u mesh %012llx tex %llx chain %.0f frame %.0f disp %.0f %c%c w %.3f x %.1f y %.1f\n", d.order, (unsigned long long)(d.key >> 16 & 0xFFFFFFFFFFull),
                             (unsigned long long)d.tex & 0xFFFFFFu, d.c[120], d.c[121], d.c[122], path & 0xFF ? path & 0xFF : '-', path >> 8 ? path >> 8 : '-', d.m[15],
                             d.m[12] / (d.m[15] ? d.m[15] : 1.0f), d.m[13] / (d.m[15] ? d.m[15] : 1.0f));
            }
        }
        std::fclose(out);
    }

    std::unordered_map<uint64_t, Box> m_boxes;
    std::unordered_map<uint64_t, std::vector<float>> m_points;
    std::deque<Shot> m_ring;
    Shot m_next;
    uint64_t m_serial = 0, m_frames = 0, m_big = 0, m_holes = 0, m_unread = 0;
    uint64_t m_flips = 0, m_eye = 0, m_eyeBig = 0;
    std::map<uint32_t, uint64_t> m_tests;
    uint32_t m_closed = 0;
    int m_leftBig = 40, m_leftHoles = 40;
};
