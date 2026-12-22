// See crt.h.
#include "render/crt.h"

#include "rhi/rhi.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>

#if defined(SA_HAVE_D3D11)
using BYTE = unsigned char;
#include "dxbc/crt_ps.h"
#include "dxbc/crt_vs.h"
#endif
#if defined(SA_HAVE_VULKAN)
#include "spirv/crt_ps.h"
#include "spirv/crt_vs.h"
#endif
#if defined(SA_HAVE_METAL)
#include "msl/crt_ps.h"
#include "msl/crt_vs.h"
#endif

namespace render::crt
{
    namespace
    {
        constexpr float kLines = 224.0f;  // one field of the PS2's 448 lines, what a TV drew at a time
        constexpr int kTimingSpan = 3;    // Device::gpuSpanMs slot (0 and 1: the upscaler's)

        constexpr float kBendAcross = 0.042f, kBendDown = 0.062f; // how far the glass of Curved TV is bent

        struct Params // crt.hlsl
        {
            float rect[4], uvRect[4], uvLimit[4], size[4], scan[4], tube[4], tone[4];
        };

        std::atomic<int> g_look{0};
        std::atomic<float> g_strength{1.0f};
        std::atomic<bool> g_timing{false};
        rhi::Device *g_device = nullptr; // the device the objects below belong to
        bool g_failed = false;
        std::unique_ptr<rhi::Pipeline> g_pipeline;
        std::unique_ptr<rhi::Buffer> g_params;
        std::unique_ptr<rhi::Sampler> g_linear;
        std::array<std::unique_ptr<rhi::Texture>, kSlots> g_targets;
        std::unique_ptr<rhi::Texture> g_timed;
        uint64_t g_drawn = 0;
        float g_perLine = 0.0f, g_fade = 0.0f;

        bool crtShaders(rhi::Backend backend, rhi::PipelineDesc &pd)
        {
#if defined(SA_HAVE_D3D11)
            if (backend == rhi::Backend::D3D11)
                return pd.vertex = {kCrtVS, sizeof(kCrtVS)}, pd.pixel = {kCrtPS, sizeof(kCrtPS)}, true;
#endif
#if defined(SA_HAVE_VULKAN)
            if (backend == rhi::Backend::Vulkan)
                return pd.vertex = {kCrtVS_spv, sizeof(kCrtVS_spv)}, pd.pixel = {kCrtPS_spv, sizeof(kCrtPS_spv)}, true;
#endif
#if defined(SA_HAVE_METAL)
            if (backend == rhi::Backend::Metal)
                return pd.vertex = {kCrtVS_msl, sizeof(kCrtVS_msl)}, pd.pixel = {kCrtPS_msl, sizeof(kCrtPS_msl)}, true;
#endif
            (void)backend, (void)pd;
            return false;
        }
    }

    void setLook(int look) { g_look.store(std::clamp(look, 0, static_cast<int>(Look::CurvedTv))); }
    void setStrength(float strength) { g_strength.store(std::clamp(strength, 0.0f, 1.0f)); }
    bool filterActive() { return g_look.load(std::memory_order_relaxed) != 0 && g_strength.load(std::memory_order_relaxed) > 0.0f; }
    void setPassTiming(bool on) { g_timing.store(on); }

    void shutdown()
    {
        g_pipeline.reset(), g_params.reset(), g_linear.reset(), g_timed.reset();
        for (auto &t : g_targets)
            t.reset();
        g_device = nullptr;
        g_failed = false;
    }

    bool pipelineReady(rhi::Device &device)
    {
        if (g_device != &device)
        {
            shutdown();
            g_device = &device;
        }
        if (g_pipeline || g_failed)
            return !g_failed;
        rhi::PipelineDesc pd;
        pd.topology = rhi::Topology::TriangleStrip;
        pd.name = "crt";
        if (crtShaders(device.backend(), pd))
            g_pipeline = device.createPipeline(pd);
        g_params = device.createBuffer({sizeof(Params), rhi::BufferUsage::Constant, true, "crt params"});
        g_linear = device.createSampler({rhi::Filter::Linear, rhi::Wrap::Clamp, rhi::Wrap::Clamp});
        g_failed = !g_pipeline || !g_params || !g_linear;
        if (g_failed)
        {
            g_pipeline.reset();
            std::fprintf(stderr, "[crt] the filter could not be made on this device: it stays off\n");
        }
        return !g_failed;
    }

    rhi::Texture *filterTarget(rhi::Device &device, Slot slot, int width, int height)
    {
        std::unique_ptr<rhi::Texture> &t = g_targets[slot];
        if (width <= 0 || height <= 0)
            return nullptr;
        if (!t || t->desc().width != static_cast<uint32_t>(width) || t->desc().height != static_cast<uint32_t>(height))
        {
            rhi::TextureDesc d;
            d.width = static_cast<uint32_t>(width), d.height = static_cast<uint32_t>(height);
            d.usage = rhi::UsageRenderTarget | rhi::UsageSampled;
            d.name = "crt source";
            t = device.createTexture(d);
        }
        return t.get();
    }

    bool draw(rhi::Device &device, const Source &s, int targetW, int targetH)
    {
        if (!s.texture || s.w <= 0.0f || s.h <= 0.0f || targetW <= 0 || targetH <= 0 || !pipelineReady(device))
            return false;
        const Look look = static_cast<Look>(g_look.load(std::memory_order_relaxed));
        const float k = g_strength.load(std::memory_order_relaxed);
        const bool tv = look == Look::FlatTv || look == Look::CurvedTv;
        const float curve = look == Look::CurvedTv ? k : 0.0f;
        const float perLine = s.h / (kLines * (1.0f + curve * kBendDown)); // output pixels for a line where the glass packs them most
        // under two pixels a line the pattern would fold into moire: nothing left there, all of it from 2.6 on
        const float t = std::clamp((perLine - 1.95f) / 0.65f, 0.0f, 1.0f);
        const float fade = t * t * (3.0f - 2.0f * t);
        if (s.window)
            g_perLine = perLine, g_fade = fade;
        const float tw = static_cast<float>(s.texture->desc().width), th = static_cast<float>(s.texture->desc().height);
        const float hx = 0.5f / tw, hy = 0.5f / th;
        const Params p{
            {s.x / targetW * 2.0f - 1.0f, 1.0f - s.y / targetH * 2.0f, (s.x + s.w) / targetW * 2.0f - 1.0f, 1.0f - (s.y + s.h) / targetH * 2.0f},
            {s.u0, s.v0, s.u1, s.v1},
            {s.u0 + hx, s.v0 + hy, s.u1 - hx, s.v1 - hy},
            {s.w, s.h, s.x, s.y},
            {kLines, (tv ? 0.7f : 1.0f) * k * fade, (tv ? 0.5f : 0.0f) * k * fade, std::max(1.0f, std::round(s.h / 600.0f))},
            {curve * kBendAcross, curve * kBendDown, tv ? k : 0.0f, tv ? k : 0.0f},
            {tv ? k : 0.0f, tv ? k : 0.0f, 0.6f * curve, (tv ? 0.3f : 0.2f) * k * fade}};
        device.updateBuffer(*g_params, &p, sizeof(p));
        device.setPipeline(*g_pipeline);
        device.setConstants(0, *g_params);
        device.setTexture(0, s.texture, g_linear.get());
        device.draw(4);
        device.setTexture(0, nullptr, nullptr);
        ++g_drawn;
        return true;
    }

    void measurePass(rhi::Device &device, const Source &source, int targetW, int targetH)
    {
        if (!g_timing.load(std::memory_order_relaxed))
            return;
        if (!g_timed || g_timed->desc().width != static_cast<uint32_t>(targetW) || g_timed->desc().height != static_cast<uint32_t>(targetH))
        {
            rhi::TextureDesc d;
            d.width = static_cast<uint32_t>(targetW), d.height = static_cast<uint32_t>(targetH);
            d.usage = rhi::UsageRenderTarget | rhi::UsageSampled;
            d.name = "crt timing";
            g_timed = device.createTexture(d);
        }
        if (!g_timed)
            return;
        rhi::PassDesc pass;
        pass.color = g_timed.get();
        pass.clearColor = true;
        pass.name = "crt timing";
        device.gpuSpanBegin();
        device.beginPass(pass);
        draw(device, source, targetW, targetH);
        device.endPass();
        device.gpuSpanEnd(kTimingSpan);
    }

    std::string report()
    {
        char b[200];
        std::snprintf(b, sizeof(b), "ok look=%d strength=%.2f active=%d drawn=%llu px_per_line=%.2f fade=%.2f failed=%d ms=%.3f", g_look.load(),
                      static_cast<double>(g_strength.load()), filterActive() ? 1 : 0, static_cast<unsigned long long>(g_drawn),
                      static_cast<double>(g_perLine), static_cast<double>(g_fade), g_failed ? 1 : 0,
                      g_device && g_timing.load() ? g_device->gpuSpanMs(kTimingSpan) : -1.0);
        return b;
    }
}
