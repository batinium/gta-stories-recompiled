// Upscaling, for both games (docs/UPSCALING.md): the `upscale` control command and the settings rows over render/upscaler.h (the
// presenter's upscaler) and gsHwSetRenderPercent (the native frame's render resolution). Everything is off by default: Upscaler Off
// draws the picture as before, render resolution 100 % keeps the frame at the window's size.
//
// What differs between the games comes through core/host.h: upscaleJitters, setRenderPercent, upscaleVerb, upscaleReport,
// upscaleUsage, notify. Frame generation (DLSS / MetalFX / Lossless Scaling) is San Andreas' own (src/game/sa_upscale.cpp); it tells
// this file only that it needs the motion vectors and the HUD-less copy (setFrameGenWanted).
#pragma once

#include "rhi/upscale.h"

namespace settings
{
    struct Rows;
    struct Spec;
}

namespace core::upscale
{
    // San Andreas' F2 rows: Image > Upscaling: display.upscaler (SA_UPSCALE), display.upscale_sharpness (SA_UPSCALE_SHARP),
    // display.render_pct (SA_RENDER_PCT; with Render scale "Match window" only), and the one-step action display.render_suggest.
    void registerSettings();
    // Two of those rows alone, for a game that places them itself and adds what it has besides (Bully: Display > Resolution, its
    // own render size and quality rows, an upscaler that needs another setting). Not added: the game calls settings::add().
    settings::Spec upscalerSpec(const settings::Rows &page);  // display.upscaler: this computer's upscalers (rhi::UpscalerKind values)
    settings::Spec sharpnessSpec(const settings::Rows &page); // display.upscale_sharpness 0..100 %
    // The motion source of the presenter's temporal upscalers and the `upscale [name|sharp N|pct N|time 0|1|mv ...|hud 0|1|mvstat|jsign]`
    // command (main thread, once). A game's own verbs: core::host::upscaleVerb.
    void install();

    // The upscaler in use, and the GS renderer's hand-over that goes with it (frame size, HUD-less copy, motion vectors, jitter).
    void useUpscaler(rhi::UpscalerKind kind);
    void useUpscalerValue(int kind); // a number that is no upscaler: Off
    void useSharpness(int percent); // 0..100
    // The hand-over again with what is set now (a game changed what core::host::upscaleJitters answers).
    void handOverAgain();
    // The game has a use for the motion vectors and the HUD-less copy with any upscaler (San Andreas' frame generation). Then handOverAgain().
    void setFrameGenWanted(bool needed);
    // `upscale hud 0|1` / SA_DLSS_HUD: the HUD goes over the upscaled picture (DLSS, MetalFX temporal, frame generation)
    bool hudAfterUpscale();
}
