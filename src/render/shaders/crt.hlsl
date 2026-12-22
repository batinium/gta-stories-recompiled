// [sa] The CRT filter (docs/SETTINGS.md "CRT filter", render/crt.cpp): the finished game picture, drawn to its place in the
// window as an old TV shows it. One pass. The idea of each step, and the form of warp() and of the striped mask, come from
// Timothy Lottes' CRT shader ("crt-lottes", public domain: THIRD_PARTY_NOTICES.md). Different here:
//  - the scan lines are the 224 of one PS2 field whatever the render scale and the window are, so they are as coarse on a phone
//    as on a 4K screen, and a cosine in linear light (its square only from about four pixels a line on), which cannot make
//    moire down to two pixels a line. With too few pixels for a line crt.cpp fades the lines and the mask out;
//  - the picture keeps the detail of its render scale: it is darkened between the lines, not read line by line;
//  - the mask's stripes are whole output pixels, wider on a bigger picture, and the glow is a few wide reads;
//  - the beam that widens with the light, the extra light for dark places and the colour that runs further than the brightness
//    are ideas of guest.r's crt-guest-advanced-ntsc, as Retro Crisis' presets use it. The code here is its own.
// Linear light is taken as the square of the value: cheap on a phone, and exact there and back.

cbuffer Params : register(b0)
{
    float4 rect;    // the quad: NDC left, top, right, bottom
    float4 uvRect;  // the picture inside the texture: left, top, right, bottom
    float4 uvLimit; // the same half a texel further in: no read leaves the picture
    float4 size;    // xy: the picture in output pixels; zw: its top-left in the target
    float4 scan;    // x: lines; y: how dark between them (0..1); z: mask strength (0..1); w: one mask stripe in pixels
    float4 tube;    // x: curvature across, y: down; z: glow (0..1); w: softness across (0..1)
    float4 tone;    // x: more colour, y: more contrast, z: darker corners (each 0..1); w: more light
};

struct VSOut
{
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0; // 0..1 over the picture
};

VSOut vs_main(uint id : SV_VertexID)
{
    const float2 c = float2(id & 1, id >> 1);
    VSOut o;
    o.pos = float4(lerp(rect.x, rect.z, c.x), lerp(rect.y, rect.w, c.y), 0.0, 1.0);
    o.uv = c;
    return o;
}

static const float3 kLuma = float3(0.25, 0.6, 0.15);

Texture2D picture : register(t0);
SamplerState pictureSampler : register(s0);

// the picture at p (0..1), in linear light
float3 fetch(float2 p)
{
    const float4 c = picture.SampleLevel(pictureSampler, clamp(lerp(uvRect.xy, uvRect.zw, p), uvLimit.xy, uvLimit.zw), 0.0);
    const float3 v = c.rgb * c.a; // over black, as the plain present blends it
    return v * v;
}

// the bent glass: the middles of the edges stay, the corners move in
float2 warp(float2 p)
{
    p = p * 2.0 - 1.0;
    p *= float2(1.0 + p.y * p.y * tube.x, 1.0 + p.x * p.x * tube.y);
    return p * 0.5 + 0.5;
}

float4 ps_main(VSOut i) : SV_Target
{
    const float2 p = warp(i.uv);
    float3 c = fetch(p);
    if (tube.w > 0.0) // the composite cable: the brightness is a little soft over one PS2 pixel (1/640), the colour runs over four
    {
        const float px = 1.0 / 640.0;
        const float3 side = fetch(p - float2(px, 0.0)) + fetch(p + float2(px, 0.0));
        const float3 wide = fetch(p - float2(px * 3.5, 0.0)) + fetch(p + float2(px * 3.5, 0.0));
        const float3 blurred = (c + side + wide) * 0.2;
        const float lightness = dot(c * 0.8 + side * 0.1, kLuma);
        c = lerp(c, blurred * (lightness / (dot(blurred, kLuma) + 0.0001)), tube.w);
    }
    if (tube.z > 0.0) // light spreads in the glass: two rings of four reads
    {
        const float a = size.y / size.x; // the rings are round on the screen
        const float r1 = 2.5 / 448.0, r2 = 6.5 / 448.0;
        float3 g = fetch(p + float2(r1 * a, r1 * 0.4)) + fetch(p + float2(-r1 * a, -r1 * 0.4));
        g += fetch(p + float2(-r1 * a * 0.4, r1)) + fetch(p + float2(r1 * a * 0.4, -r1));
        g *= 1.5;
        g += fetch(p + float2(r2 * a * 0.7, r2 * 0.7)) + fetch(p + float2(-r2 * a * 0.7, r2 * 0.7));
        g += fetch(p + float2(r2 * a * 0.7, -r2 * 0.7)) + fetch(p + float2(-r2 * a * 0.7, -r2 * 0.7));
        g *= 0.1;
        c = lerp(c, g, 0.05 * tube.z) + g * dot(g, kLuma) * (0.35 * tube.z); // bright light spreads most
    }
    const float grey = dot(c, kLuma);
    c = max(lerp(float3(grey, grey, grey), c, 1.0 + 0.15 * tone.x), 0.0);
    const float bright = saturate(max(c.r, max(c.g, c.b)));
    // the scan lines: a narrow beam in dark places, next to black between two, and a wide one where it is bright. Each keeps its
    // mean. The narrow one needs its pixels: below five a line it goes over into the wide one, which cannot beat with them
    const float w = 0.5 - 0.5 * cos(p.y * scan.x * 6.2831853);
    const float wide = saturate(max(bright * 1.2, (5.0 - size.y / scan.x) * 0.67));
    const float beam = lerp(w * w / 0.375, (0.3 + 0.7 * w) / 0.65, wide);
    c *= lerp(1.0, beam, scan.y);
    // the mask: red, green and blue stripes; the mean stays, so it does not tint
    const int stripe = int(floor((i.pos.x - size.z) / scan.w)) % 3;
    const float3 on = float3(stripe == 0, stripe == 1, stripe == 2);
    c *= lerp(float3(1.0, 1.0, 1.0), on * 2.4 + 0.2, scan.z * (1.0 - 0.3 * bright));
    c *= 1.0 + tone.w * (1.0 - 0.6 * bright); // and more light, most of it in the dark places
    if (tone.z > 0.0) // the corners of the tube are darker
    {
        const float2 q = p * 2.0 - 1.0;
        c *= 1.0 - tone.z * smoothstep(0.35, 2.0, dot(q, q));
    }
    c = sqrt(saturate(c));
    c = lerp(c, c * c * (3.0 - 2.0 * c), 0.2 * tone.y);
    if (tube.x > 0.0) // outside the bent glass: black, with round corners and a smooth edge
    {
        const float r = size.y * 0.045;
        const float2 d = abs(p - 0.5) * size.xy - size.xy * 0.5 + r;
        c *= saturate(0.5 - (length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r));
    }
    return float4(c, 1.0);
}
