// The Vulkan 1.1 path (src/rhi/vulkan/legacy_vk.h) against the default one: the same draws through both must give the
// same pixels (the same shaders too, compiled for Vulkan 1.3 and for 1.1: shader_pair.h). Run by tools/vk_legacy_check.py, which compares the hashes of two runs (SA_VK_LEGACY unset and 1).
// Exits 77 without a Vulkan device.
#include <volk.h>
#include "rhi/rhi.h"
#include "gs_quad_vs.h"
#include "gs_blit_ps.h"
#include "gs_fill_color_ps.h"
#include "gs_fill_depth_ps.h"
#include "gs_draw_ps0.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
using namespace rhi;

static int g_failures = 0;
static void vkLegacyFail(const char *what)
{
    std::printf("FAIL %s\n", what);
    ++g_failures;
}

static bool headlessSurface(void *instance, uint64_t *out)
{
    auto make = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(vkGetInstanceProcAddr(static_cast<VkInstance>(instance), "vkCreateHeadlessSurfaceEXT"));
    VkHeadlessSurfaceCreateInfoEXT ci{VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
    VkSurfaceKHR s{};
    if (!make || make(static_cast<VkInstance>(instance), &ci, nullptr, &s) != VK_SUCCESS)
        return false;
    *out = (uint64_t)s;
    return true;
}
static const char *const *headlessExt(uint32_t *n)
{
    static const char *e[] = {"VK_KHR_surface", "VK_EXT_headless_surface"};
    *n = 2;
    return e;
}

struct Quad { float rect[4], uv[4], color[4], params[4]; };

int main(int argc, char **argv)
{
    const bool window = argc > 1 && std::string(argv[1]) == "window";
    DeviceDesc dd;
    dd.backend = Backend::Vulkan;
    dd.debug = true;
    dd.offscreen = !window;
    dd.width = dd.height = 64;
    if (window)
        dd.vulkan = {headlessExt, headlessSurface, nullptr};
    std::string error;
    auto dev = createDevice(dd, error);
    if (!dev)
    {
        std::printf("no device: %s\n", error.c_str());
        return 77;
    }

    auto tex = [&](uint32_t w, Format f, uint32_t usage, uint32_t samples = 1, uint32_t mips = 1, const void *data = nullptr) {
        TextureDesc t;
        t.width = t.height = w; t.format = f; t.usage = usage; t.samples = samples; t.mipLevels = mips;
        auto r = dev->createTexture(t, data);
        if (!r)
            vkLegacyFail("texture");
        return r;
    };
    auto pipe = [&](const unsigned char *ps, size_t n, DepthState ds) {
        PipelineDesc p;
        p.vertex = {kGsQuadVS_spv, sizeof(kGsQuadVS_spv)};
        p.pixel = {ps, n};
        p.topology = Topology::TriangleStrip;
        p.depth = ds;
        return dev->createPipeline(p);
    };
    auto fill = pipe(kGsFillColorPS_spv, sizeof(kGsFillColorPS_spv), {});
    auto fillGreater = pipe(kGsFillColorPS_spv, sizeof(kGsFillColorPS_spv), {true, false, Compare::Less});
    auto fillDepth = pipe(kGsFillDepthPS_spv, sizeof(kGsFillDepthPS_spv), {true, true, Compare::Always});
    auto blit = pipe(kGsBlitPS_spv, sizeof(kGsBlitPS_spv), {});
    auto cb = dev->createBuffer({sizeof(Quad), BufferUsage::Constant, true}, nullptr);
    auto sampler = dev->createSampler({});

    auto quad = [&](Pipeline &p, float x0, float y0, float x1, float y1, float r, float g, float b, float z = 0) {
        Quad q{{x0, y0, x1, y1}, {0, 0, 1, 1}, {r, g, b, 1}, {z, 1, 0, 0}};
        dev->updateBuffer(*cb, &q, sizeof(q));
        dev->setPipeline(p);
        dev->setConstants(0, *cb);
        dev->draw(4);
    };
    auto hash = [&](const char *name, Texture &t) {
        const uint32_t w = t.desc().width;
        std::vector<uint8_t> px(w * w * 4);
        if (!dev->readTexture(t, 0, 0, w, w, px.data())) {
            vkLegacyFail(name);
            return;
        }
        uint64_t h = 1469598103934665603ull;
        for (uint8_t c : px) h = (h ^ c) * 1099511628211ull;
        std::printf("hash %s %016llx\n", name, static_cast<unsigned long long>(h));
    };

    std::vector<uint32_t> checker(16 * 16);
    for (int i = 0; i < 256; ++i) checker[i] = ((i % 16) ^ (i / 16)) & 1 ? 0xff20c0f0u : 0xff802010u;

    for (int frame = 0; frame < 8; ++frame)
    {
        // targets made and destroyed every frame: framebuffers must follow their views
        auto color = tex(64, Format::RGBA8, UsageSampled | UsageRenderTarget);
        auto depth = tex(64, Format::D32F, UsageDepth);
        auto out = tex(64, Format::RGBA8, UsageSampled | UsageRenderTarget);
        auto msaa = tex(64, Format::RGBA8, UsageRenderTarget, 4);
        auto msaaZ = tex(64, Format::D32F, UsageDepth, 4);
        auto resolved = tex(64, Format::RGBA8, UsageSampled | UsageRenderTarget);
        auto mipped = tex(64, Format::RGBA8, UsageSampled | UsageRenderTarget, 1, 0);
        auto src = tex(16, Format::RGBA8, UsageSampled, 1, 1, checker.data());
        auto depthF = tex(64, Format::R32F, UsageSampled | UsageRenderTarget);

        dev->pushMarker("frame");
        PassDesc pd;
        pd.color = color.get(); pd.depth = depth.get();
        pd.clearColor = true; pd.clearRgba[2] = 0.5f; pd.clearDepth = true; pd.clearDepthValue = 0.0f;
        dev->beginPass(pd);
        quad(*fillDepth, -1, 1, 0.3f, -1, 0, 0, 0, 0.5f);       // depth 0.5 on the left
        quad(*fillGreater, -0.6f, 0.6f, 0.6f, -0.6f, 1, 0, 0);  // passes only where depth > 0
        dev->setTexture(0, src.get(), sampler.get());
        quad(*blit, -1, 1, -0.5f, 0.5f, 0, 0, 0);
        checker[0] ^= 0x00ffffff;
        dev->updateTexture(*src, 0, 0, 16, 16, checker.data()); // mid-pass: rendering stops and resumes
        checker[0] ^= 0x00ffffff;
        dev->setTexture(0, src.get(), sampler.get());
        quad(*blit, 0.5f, -0.5f, 1, -1, 0, 0, 0);
        dev->endPass();

        PassDesc clearOnly;
        clearOnly.color = out.get(); clearOnly.clearColor = true; clearOnly.clearRgba[1] = 1;
        dev->beginPass(clearOnly);
        dev->endPass();
        PassDesc load;
        load.color = out.get();
        dev->beginPass(load);
        dev->setTexture(0, color.get(), sampler.get());
        quad(*blit, -0.75f, 0.75f, 0.75f, -0.75f, 0, 0, 0);
        dev->endPass();

        PassDesc depthOnly;
        depthOnly.depthOnly = true; depthOnly.depth = depth.get();
        dev->beginPass(depthOnly);
        quad(*fillDepth, -0.2f, 0.2f, 0.9f, -0.9f, 0, 0, 0, 0.7f);
        dev->endPass();
        PassDesc after;
        after.color = color.get(); after.depth = depth.get();
        dev->beginPass(after);
        quad(*fillGreater, -1, 1, 1, -1, 0, 1, 1); // reads what the depth-only pass wrote
        dev->endPass();

        PassDesc ms;
        ms.color = msaa.get(); ms.depth = msaaZ.get(); ms.clearColor = true; ms.clearDepth = true;
        dev->beginPass(ms);
        quad(*fill, -0.33f, 0.41f, 0.57f, -0.77f, 1, 1, 0);
        dev->endPass();
        dev->resolveTexture(*resolved, *msaa);
        dev->copyTexture(*mipped, 0, 0, *color, 0, 0, 64, 64);
        dev->generateMips(*mipped);
        dev->gpuSpanBegin();
        PassDesc back; // the back buffer
        back.clearColor = true; back.clearRgba[0] = 0.25f;
        dev->beginPass(back);
        dev->setTexture(0, resolved.get(), sampler.get());
        quad(*blit, -1, 1, 0, 0, 0, 0, 0);
        dev->setTexture(0, mipped.get(), sampler.get());
        quad(*blit, 0, 0, 0.25f, -0.25f, 0, 0, 0);
        dev->endPass();
        dev->gpuSpanEnd(0);
        dev->popMarker();

        if (frame == 7)
        {
            hash("color", *color);
            hash("out", *out);
            hash("resolved", *resolved);
        }
        dev->present(Device::PresentMode::Immediate);
        if (frame == 3 && window)
            dev->resize(96, 96);
    }
    std::printf("adapter: %s\n", dev->adapterName().c_str());
    return g_failures ? 1 : 0;
}
