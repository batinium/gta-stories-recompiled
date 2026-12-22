// [core] See script_draw.h.
#include "core/scripts/script_draw.h"

#include "core/rw/teximage.h"
#include "ui/theme.h"
#include "util/clock.h"

#include "imgui.h"
#include "imgui_internal.h" // ImGui::RegisterUserTexture

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>

namespace core::scriptdraw
{
    namespace
    {
        struct Item
        {
            enum Kind : uint8_t
            {
                Rect,
                Text,
                Image
            } kind = Rect;
            float x = 0, y = 0, w = 0, h = 0;
            uint32_t rgba = 0;
            std::string text;
            TextStyle style;
            int texture = 0;
            float u0 = 0, v0 = 0, u1 = 1, v1 = 1, degrees = 0;
        };
        struct Picture
        {
            int w = 0, h = 0;
            std::vector<uint8_t> rgba; // until the main thread made the texture
            ImTextureData *td = nullptr;
        };

        std::mutex g_mutex;
        std::vector<Item> g_next;  // game thread
        std::vector<Item> g_shown; // under g_mutex
        std::vector<Picture> g_pictures; // under g_mutex; id = index + 1
        std::atomic<int64_t> g_shownAt{0};
        std::atomic<float> g_winW{1280.0f}, g_winH{720.0f};
        std::shared_ptr<const std::vector<float>> g_widths; // under g_mutex: each letter's width for a text 1 high
        constexpr int64_t kStaleMs = 400;

        ImU32 imColour(uint32_t rgba) { return IM_COL32(rgba >> 24, (rgba >> 16) & 0xFF, (rgba >> 8) & 0xFF, rgba & 0xFF); }

        // in window heights; the widths are in pixels of a text 1 pixel high (no table yet: a guess)
        float lineWidth(const std::vector<float> *widths, const char *a, const char *b)
        {
            float w = 0.0f;
            for (const char *p = a; p < b;)
            {
                unsigned c = static_cast<unsigned char>(*p);
                int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
                if (n > 1 && p + n <= b) // UTF-8
                {
                    c &= 0xFFu >> (n + 1);
                    for (int i = 1; i < n; ++i)
                        c = (c << 6) | (static_cast<unsigned char>(p[i]) & 0x3Fu);
                }
                p += std::min<ptrdiff_t>(n, b - p);
                w += widths && c < widths->size() ? (*widths)[c] : 0.5f;
            }
            return w;
        }
        void measureWith(const std::vector<float> *widths, const std::string &text, const TextStyle &s, float &w, float &h)
        {
            const float aspect = g_winW.load() / std::max(1.0f, g_winH.load()); // a width in window widths
            float widest = 0.0f;
            int lines = 0;
            size_t at = 0;
            do
            {
                const size_t end = std::min(text.find('\n', at), text.size());
                float line = lineWidth(widths, text.data() + at, text.data() + end) * s.height / aspect;
                if (s.wrap > 0.0f && line > s.wrap)
                {
                    lines += static_cast<int>(std::ceil(line / s.wrap));
                    line = s.wrap;
                }
                else
                    ++lines;
                widest = std::max(widest, line);
                at = end + 1;
            } while (at <= text.size());
            w = widest, h = static_cast<float>(lines) * s.height;
            if (s.clipW > 0.0f)
                w = std::min(w, s.clipW);
            if (s.clipH > 0.0f)
                h = std::min(h, s.clipH);
        }

        // where a text's top left lies, from its anchor
        void textTopLeft(const TextStyle &s, float w, float h, float &x, float &y)
        {
            x = s.x - (s.alignX == 1 ? w * 0.5f : s.alignX == 2 ? w : 0.0f);
            y = s.y - (s.alignY == 1 ? h * 0.5f : s.alignY == 2 ? h : 0.0f);
        }

        void noteWidths(ImFont *font)
        {
            static ImFont *done = nullptr;
            if (done == font || !font)
                return;
            constexpr float kRef = 64.0f;
            ImFontBaked *baked = font->GetFontBaked(kRef);
            if (!baked)
                return;
            const bool before = baked->LoadNoRenderOnLayout;
            baked->LoadNoRenderOnLayout = true; // widths only
            auto all = std::make_shared<std::vector<float>>(0x3000);
            for (uint32_t c = 1; c < all->size(); ++c)
                (*all)[c] = (font->IsGlyphInFont(static_cast<ImWchar>(c)) ? baked->GetCharAdvance(static_cast<ImWchar>(c)) : baked->GetCharAdvance('?')) / kRef;
            baked->LoadNoRenderOnLayout = before;
            done = font;
            std::lock_guard<std::mutex> lock(g_mutex);
            g_widths = std::move(all);
        }
    }

    void drawRect(float x, float y, float w, float h, uint32_t rgba)
    {
        Item it;
        it.kind = Item::Rect, it.x = x, it.y = y, it.w = w, it.h = h, it.rgba = rgba;
        g_next.push_back(std::move(it));
    }

    void measureText(const std::string &text, const TextStyle &style, float &w, float &h)
    {
        std::shared_ptr<const std::vector<float>> widths;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            widths = g_widths;
        }
        measureWith(widths.get(), text, style, w, h);
    }

    void drawScriptText(const std::string &text, const TextStyle &style, float &w, float &h)
    {
        measureText(text, style, w, h);
        Item it;
        it.kind = Item::Text, it.text = text, it.style = style, it.w = w, it.h = h;
        g_next.push_back(std::move(it));
    }

    int loadTexture(const std::vector<uint8_t> &file, const std::string &name, int &w, int &h, std::string &why)
    {
        core::rw::teximage::Image img;
        if (!core::rw::teximage::decode(file.data(), file.size(), name, img, why) || !img.width || !img.height)
            return 0;
        core::rw::teximage::fitSide(img.width, img.height, img.rgba, 2048);
        Picture p;
        p.w = w = static_cast<int>(img.width), p.h = h = static_cast<int>(img.height);
        p.rgba.resize(img.rgba.size() * 4);
        std::memcpy(p.rgba.data(), img.rgba.data(), p.rgba.size());
        std::lock_guard<std::mutex> lock(g_mutex);
        g_pictures.push_back(std::move(p));
        return static_cast<int>(g_pictures.size());
    }

    void textureSize(int id, int &w, int &h)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        w = h = 0;
        if (id >= 1 && static_cast<size_t>(id) <= g_pictures.size())
            w = g_pictures[id - 1].w, h = g_pictures[id - 1].h;
    }

    void drawImage(int id, float x, float y, float w, float h, uint32_t rgba, float u0, float v0, float u1, float v1, float degrees)
    {
        Item it;
        it.kind = Item::Image, it.texture = id, it.x = x, it.y = y, it.w = w, it.h = h, it.rgba = rgba;
        it.u0 = u0, it.v0 = v0, it.u1 = u1, it.v1 = v1, it.degrees = degrees;
        g_next.push_back(std::move(it));
    }

    void frameDone()
    {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_shown.swap(g_next);
        }
        g_next.clear();
        g_shownAt = sa_clock::nowMs();
    }

    void clear()
    {
        g_next.clear();
        std::lock_guard<std::mutex> lock(g_mutex);
        g_shown.clear();
    }

    void viewSize(float &w, float &h) { w = g_winW, h = g_winH; }

    void paint()
    {
        const ImGuiViewport *vp = ImGui::GetMainViewport();
        g_winW = vp->Size.x, g_winH = vp->Size.y;
        ImFont *font = ui::theme::font();
        noteWidths(font);
        if (sa_clock::nowMs() - g_shownAt.load() > kStaleMs)
            return;
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_shown.empty())
            return;
        ImDrawList *dl = ImGui::GetBackgroundDrawList();
        const float W = vp->Size.x, H = vp->Size.y;
        const ImVec2 o = vp->Pos;
        const auto at = [&](float x, float y) { return ImVec2(o.x + x * W, o.y + y * H); };
        for (const Item &it : g_shown)
            switch (it.kind)
            {
            case Item::Rect: dl->AddRectFilled(at(it.x, it.y), at(it.x + it.w, it.y + it.h), imColour(it.rgba)); break;
            case Item::Text:
            {
                const TextStyle &s = it.style;
                float x = 0, y = 0;
                textTopLeft(s, it.w, it.h, x, y);
                const float px = std::max(4.0f, s.height * H), wrap = s.wrap > 0.0f ? s.wrap * W : 0.0f;
                const bool clip = s.clipW > 0.0f || s.clipH > 0.0f;
                if (clip)
                    dl->PushClipRect(at(x, y), at(x + (s.clipW > 0.0f ? s.clipW : 4.0f), y + (s.clipH > 0.0f ? s.clipH : 4.0f)), true);
                const ImVec2 p = at(x, y);
                const auto put = [&](float dx, float dy, ImU32 c) {
                    dl->AddText(font, px, ImVec2(p.x + dx, p.y + dy), c, it.text.c_str(), nullptr, wrap);
                    if (s.bold)
                        dl->AddText(font, px, ImVec2(p.x + dx + 1.0f, p.y + dy), c, it.text.c_str(), nullptr, wrap);
                };
                const float d = std::max(1.0f, px / 24.0f);
                if (s.shadow)
                    put(d, d, imColour(s.shadowRgba));
                if (s.outline)
                    for (const ImVec2 off : {ImVec2(-d, 0), ImVec2(d, 0), ImVec2(0, -d), ImVec2(0, d)})
                        put(off.x, off.y, imColour(s.outlineRgba));
                put(0, 0, imColour(s.rgba));
                if (clip)
                    dl->PopClipRect();
                break;
            }
            case Item::Image:
            {
                if (it.texture < 1 || static_cast<size_t>(it.texture) > g_pictures.size())
                    break;
                Picture &pic = g_pictures[it.texture - 1];
                if (!pic.td)
                {
                    pic.td = IM_NEW(ImTextureData)();
                    pic.td->Create(ImTextureFormat_RGBA32, pic.w, pic.h);
                    std::memcpy(pic.td->Pixels, pic.rgba.data(), pic.rgba.size());
                    ImGui::RegisterUserTexture(pic.td);
                    pic.rgba.clear();
                    pic.rgba.shrink_to_fit();
                }
                const ImVec2 c = at(it.x + it.w * 0.5f, it.y + it.h * 0.5f);
                const float hw = it.w * W * 0.5f, hh = it.h * H * 0.5f, r = it.degrees * 3.14159265f / 180.0f;
                const float cs = std::cos(r), sn = std::sin(r);
                const auto turn = [&](float dx, float dy) { return ImVec2(c.x + dx * cs - dy * sn, c.y + dx * sn + dy * cs); };
                dl->AddImageQuad(pic.td->GetTexRef(), turn(-hw, -hh), turn(hw, -hh), turn(hw, hh), turn(-hw, hh), ImVec2(it.u0, it.v0),
                                 ImVec2(it.u1, it.v0), ImVec2(it.u1, it.v1), ImVec2(it.u0, it.v1), imColour(it.rgba));
                break;
            }
            }
    }
}
