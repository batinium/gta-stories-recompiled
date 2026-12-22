// [sa] The CRT filter (docs/SETTINGS.md "CRT filter"): the game's finished picture (its HUD in it) drawn to its place in the window
// through shaders/crt.hlsl instead of the plain present. The presenter draws the menus, the touch controls and the FPS text after it.
// Off, or a strength of 0: filterActive() is false and the presenter's own path runs as without it. Main thread; the settings any thread.
#pragma once

#include <string>

namespace rhi
{
    class Device;
    class Texture;
}

namespace render::crt
{
    enum class Look : int
    {
        Off = 0,
        Scanlines = 1, // the lines only
        FlatTv = 2,    // lines, colour mask, the soft colour of a composite cable, glow
        CurvedTv = 3,  // the same on bent glass with dark corners
    };
    void setLook(int look);
    void setStrength(float strength); // 0..1
    bool filterActive();

    // A picture to draw: the region (0, 0) .. (u, v) of `texture`, to x, y, w, h pixels of the target
    struct Source
    {
        rhi::Texture *texture = nullptr; // null: nothing to filter, the presenter draws the picture itself
        float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        bool window = false; // the window's picture: report() tells about this one, not a capture's
    };
    // Into the bound pass, whose target is targetW x targetH. False: not drawn (no pipeline here)
    bool draw(rhi::Device &device, const Source &source, int targetW, int targetH);
    // Makes the pipeline when needed. False: this device refused it, the filter stays off
    bool pipelineReady(rhi::Device &device);
    // A picture of its own the presenter puts together first (an upscaled picture and its HUD): one texture per slot, remade when
    // its size changes
    enum Slot
    {
        kWindow,
        kCapture,
        kHudless,
        kFull,
        kSlots
    };
    rhi::Texture *filterTarget(rhi::Device &device, Slot slot, int width, int height);
    void shutdown();

    void setPassTiming(bool on); // `crt time 1`: the GPU time of the filter alone, measured once more off-screen (a test mode: it costs)
    void measurePass(rhi::Device &device, const Source &source, int targetW, int targetH);
    std::string report();
}
