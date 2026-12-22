// See swap.h.
#include "swap.h"

#include "rhi/rhi.h" // maxTextureSide
#include "runtime/gs/gs_backend.h"
#include "runtime/gs/gs_frontend.h"
#include "runtime/gs/gs_hw.h"
#include "util/bytes.h"
#include "util/strfmt.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <exception>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace core::modelswap
{
    namespace
    {
        // the RenderWare chunks that hold others on the way to a geometry's Native Data PLG
        bool holdsOthers(uint32_t type) { return type == 0x10u || type == 0x1Au || type == 0x0Fu || type == 0x03u || type == 0x510u; }

        void eachNative(const uint8_t *p, size_t size, uint32_t parent, std::vector<std::pair<const uint8_t *, size_t>> &out, int depth)
        {
            for (size_t at = 0; at + 12 <= size && depth < 8;)
            {
                const uint32_t type = sa_util::le32(p + at), bytes = sa_util::le32(p + at + 4);
                if (bytes > size - at - 12)
                    return;
                if (parent == 0x510u && type == 0x01u)
                    out.emplace_back(p + at + 12, bytes);
                else if (holdsOthers(type))
                    eachNative(p + at + 12, bytes, type, out, depth + 1);
                at += 12 + size_t{bytes};
            }
        }

        // the VIF stream a mesh packet sends: each DMA tag's two VIF codes, then its data (after the tag, or at a REF's offset)
        std::vector<uint8_t> vifStream(const uint8_t *pkt, size_t size)
        {
            std::vector<uint8_t> s;
            for (size_t at = 0; at + 16 <= size;)
            {
                const uint32_t lo = sa_util::le32(pkt + at), addr = sa_util::le32(pkt + at + 4), id = lo >> 28 & 7u, qwc = lo & 0xFFFFu;
                s.insert(s.end(), pkt + at + 8, pkt + at + 16);
                const size_t n = size_t{qwc} * 16u;
                if (id == 3u)
                {
                    if (size_t{addr} * 16u + n > size)
                        break;
                    s.insert(s.end(), pkt + size_t{addr} * 16u, pkt + size_t{addr} * 16u + n);
                    at += 16;
                }
                else if (id == 1u || id == 6u)
                {
                    if (at + 16 + n > size)
                        break;
                    s.insert(s.end(), pkt + at + 16, pkt + at + 16 + n);
                    if (id == 6u)
                        break;
                    at += 16 + n;
                }
                else
                    break;
            }
            return s;
        }

        // the key of the stream's first UNPACK before its first MSCAL; false when there is none
        bool firstKey(const std::vector<uint8_t> &s, uint64_t &key)
        {
            for (size_t i = 0; i + 4 <= s.size();)
            {
                const uint32_t code = sa_util::le32(s.data() + i), cmd = code >> 24 & 0x7Fu, num = code >> 16 & 0xFFu, imm = code & 0xFFFFu;
                i += 4;
                if ((cmd & 0x60u) == 0x60u)
                {
                    const uint32_t vn = cmd >> 2 & 3u, vl = cmd & 3u, n = num ? num : 256u, parts = vn + 1u;
                    const size_t bytes = (size_t{32u >> vl} * parts * n + 31u) / 32u * 4u;
                    if (i + bytes > s.size() || parts < 3u || vl == 3u)
                        return false;
                    const bool unsignedValues = (imm >> 14 & 1u) != 0u;
                    key = kKeyStart;
                    for (uint32_t v = 0; v < n; ++v)
                        for (uint32_t lane = 0; lane < 3u; ++lane)
                        {
                            const size_t k = size_t{v} * parts + lane;
                            uint32_t w;
                            if (vl == 0u)
                                w = sa_util::le32(s.data() + i + k * 4u);
                            else if (vl == 1u)
                            {
                                uint16_t h;
                                std::memcpy(&h, s.data() + i + k * 2u, 2);
                                w = unsignedValues ? h : static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(h)));
                            }
                            else
                            {
                                const uint8_t b = s[i + k];
                                w = unsignedValues ? b : static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(b)));
                            }
                            key = keyStep(key, w);
                        }
                    return true;
                }
                switch (cmd)
                {
                case 0x14: case 0x15: case 0x17: return false; // a program started without positions
                case 0x20: i += 4; break;                       // STMASK
                case 0x30: case 0x31: i += 16; break;           // STROW / STCOL
                case 0x4A: i += size_t{num ? num : 256u} * 8u; break; // MPG
                case 0x50: case 0x51: i += size_t{imm ? imm : 65536u} * 16u; break; // DIRECT(HL)
                default: break;
                }
            }
            return false;
        }

        enum State : int { Idle, Loading, Ready, Failed };
        struct Entry
        {
            std::string name;
            Loader load;
            std::atomic<int> state{Idle};
            std::shared_ptr<const HostModel> model;
            std::atomic<uint64_t> drawn{0};
        };
        struct Key
        {
            Entry *entry;
            bool first;
        };
        std::vector<std::unique_ptr<Entry>> g_entries;
        std::unordered_map<uint64_t, Key> g_keys; // made before the game draws, read only after
        std::atomic<uint64_t> g_textureId{1}, g_textureBytes{0}, g_left{0};
        std::atomic<bool> g_on{true};

        std::mutex g_queueLock;
        std::condition_variable g_queueWake;
        std::deque<Entry *> g_queue;
        bool g_worker = false;

        void loadingThread()
        {
            for (;;)
            {
                Entry *e;
                {
                    std::unique_lock<std::mutex> lock(g_queueLock);
                    g_queueWake.wait(lock, [] { return !g_queue.empty(); });
                    e = g_queue.front();
                    g_queue.pop_front();
                }
                std::string why;
                std::shared_ptr<const HostModel> m;
                try // a model that cannot be read or does not fit in memory: the console model stays
                {
                    m = e->load ? e->load(why) : nullptr;
                }
                catch (const std::exception &x)
                {
                    m = nullptr, why = x.what();
                }
                if (m && !m->meshes.empty())
                {
                    e->model = std::move(m);
                    e->state.store(Ready, std::memory_order_release);
                    std::fprintf(stderr, "[models] %s: %zu meshes, %zu KB of pictures\n", e->name.c_str(), e->model->meshes.size(), e->model->textureBytes >> 10);
                }
                else
                {
                    e->state.store(Failed, std::memory_order_release);
                    std::fprintf(stderr, "[models] %s: not used (%s)\n", e->name.c_str(), why.empty() ? "nothing to draw" : why.c_str());
                }
            }
        }

        void startLoading(Entry &e)
        {
            int idle = Idle;
            if (!e.state.compare_exchange_strong(idle, Loading))
                return;
            std::lock_guard<std::mutex> lock(g_queueLock);
            if (!g_worker)
            {
                std::thread(loadingThread).detach();
                g_worker = true;
            }
            g_queue.push_back(&e);
            g_queueWake.notify_one();
        }
    }

    std::vector<uint64_t> firstBatchKeys(const uint8_t *file, size_t size)
    {
        std::vector<std::pair<const uint8_t *, size_t>> natives;
        eachNative(file, size, 0, natives, 0);
        std::vector<uint64_t> keys;
        for (const auto &[p, n] : natives)
        {
            if (n < 4 || sa_util::le32(p) != 4u) // the PS2's platform number
                continue;
            for (size_t at = 4; at + 8 <= n;)
            {
                const uint32_t bytes = sa_util::le32(p + at);
                if (bytes > n - at - 8)
                    break;
                uint64_t key;
                if (firstKey(vifStream(p + at + 8, bytes), key))
                    keys.push_back(key);
                at += 8 + size_t{bytes};
            }
        }
        return keys;
    }

    uint64_t uploadPicture(core::rw::teximage::Image image, uint32_t side)
    {
        uint32_t w = image.width, h = image.height;
        core::rw::teximage::fitSide(w, h, image.rgba, side ? std::min(side, rhi::maxTextureSide()) : rhi::maxTextureSide());
        for (uint32_t &v : image.rgba) // alpha into the PS2's 0..128
            v = (v & 0x00FFFFFFu) | (((v >> 24) * 128u + 127u) / 255u) << 24;
        auto pixels = std::make_shared<std::vector<uint32_t>>(std::move(image.rgba));
        auto mips = std::make_shared<std::vector<uint32_t>>();
        gsHwBuildMipChain(*pixels, w, h, *mips);
        g_textureBytes += (pixels->size() + mips->size()) * 4u;
        const uint64_t key = 0xF2F7ull << 48 | g_textureId.fetch_add(1);
        gsHwRegisterHostTextureMips(key, w, h, std::move(pixels), std::move(mips));
        return key;
    }

    HostMesh meshOf(const nif::Mesh &mesh, uint64_t texture, float colourScale)
    {
        HostMesh out;
        out.texture = texture;
        out.blend = mesh.blend;
        const auto vertex = [&](uint32_t i) {
            Vertex v{};
            std::copy_n(&mesh.positions[size_t{i} * 3u], 3, v.pos);
            v.uv[0] = mesh.uvs[size_t{i} * 2u], v.uv[1] = mesh.uvs[size_t{i} * 2u + 1u], v.uv[2] = 1.0f;
            const uint32_t c = mesh.colours[i];
            for (int lane = 0; lane < 3; ++lane)
                v.colour[lane] = static_cast<uint8_t>(std::min(255.0f, static_cast<float>(c >> (8 * lane) & 0xFFu) * colourScale));
            v.colour[3] = static_cast<uint8_t>(c >> 24);
            return v;
        };
        uint64_t key = kKeyStart;
        for (size_t t = 0; t + 2 < mesh.triangles.size(); t += 3)
        {
            const Vertex a = vertex(mesh.triangles[t]), b = vertex(mesh.triangles[t + 1]), c = vertex(mesh.triangles[t + 2]);
            if (!out.strip.empty()) // two degenerate triangles to the next one
            {
                const Vertex last = out.strip.back();
                out.strip.push_back(last);
                out.strip.push_back(a);
            }
            out.strip.insert(out.strip.end(), {a, b, c});
        }
        for (const Vertex &v : out.strip)
        {
            uint32_t w[8];
            std::memcpy(w, &v, sizeof(w));
            for (const uint32_t x : w)
                key = keyStep(key, x);
        }
        out.meshKey = 0xF3ull << 56 | (key & 0x00FFFFFFFFFFFFFFull); // a host model's mesh: never evicted
        return out;
    }

    void addModel(const std::string &name, const std::vector<uint64_t> &keys, Loader load)
    {
        auto e = std::make_unique<Entry>();
        e->name = name;
        e->load = std::move(load);
        for (size_t i = 0; i < keys.size(); ++i)
            g_keys.try_emplace(keys[i], Key{e.get(), i == 0});
        g_entries.push_back(std::move(e));
    }

    size_t modelCount() { return g_entries.size(); }

    void setDrawing(bool on) { g_on = on; }

    Hit findBatch(uint64_t key)
    {
        if (g_keys.empty() || !g_on.load(std::memory_order_relaxed))
            return {};
        const auto it = g_keys.find(key);
        if (it == g_keys.end())
            return {};
        Entry &e = *it->second.entry;
        const int state = e.state.load(std::memory_order_acquire);
        if (state == Idle)
            startLoading(e);
        if (state != Ready)
            return {};
        if (it->second.first)
            e.drawn.fetch_add(1, std::memory_order_relaxed);
        return {e.model.get(), it->second.first};
    }

    bool submit(GS &gs, const HostModel &model, const float *constants, const float *colour, uint64_t prim)
    {
        bool any = false;
        for (const HostMesh &m : model.meshes)
        {
            if (!m.texture || m.strip.size() < 3)
            {
                g_left.fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            GSNativeDraw d;
            d.kind = GSNativeDraw::VcsWorld;
            d.vertexStride = sizeof(Vertex);
            d.vertexCount = d.drawCount = static_cast<uint32_t>(m.strip.size());
            d.meshKey = m.meshKey;
            d.vertices = m.strip.data(); // read only when the renderer does not have the mesh yet
            d.hostTexture = m.texture;
            std::copy_n(constants, 60, d.constants);
            for (int lane = 0; lane < 4; ++lane)
                d.constants[28 + lane] = colour[lane], d.constants[32 + lane] = 0.0f, d.constants[36 + lane] = 255.0f;
            d.constantCount = 60;
            any = gs.submitNative((prim & ~7ull) | 4u | (m.blend ? 1ull << 6 : 0ull), d) || any;
        }
        return any;
    }

    std::string report()
    {
        std::string s = sa_str::fmt("ok %s, %zu models, %zu batch keys, %llu MB of pictures, %llu meshes without a picture;", g_on ? "on" : "off", g_entries.size(), g_keys.size(),
                                    static_cast<unsigned long long>(g_textureBytes.load() >> 20), static_cast<unsigned long long>(g_left.load()));
        for (const auto &e : g_entries)
        {
            const int state = e->state.load();
            if (state != Idle)
                s += sa_str::fmt(" %s %s %llu;", e->name.c_str(), state == Ready ? "drawn" : state == Loading ? "loading" : "failed",
                                 static_cast<unsigned long long>(e->drawn.load()));
        }
        return s;
    }
}
