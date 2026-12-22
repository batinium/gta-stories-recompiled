"""The scenes of GTA Stories Recompiled's icon, for launcher/make_icon.py (which rasterises them and writes the files):

    python3 launcher/make_icon.py --art games/stories/launcher/icon.py --out games/stories/res     launcher.ico, launcher.png

scene() is the launcher's icon: Liberty City at night from the water - a suspension bridge's tower close on the left, its cable
sagging past a big amber moon to a far tower, a lit skyline behind the deck, a crimson sky over navy water. stories_scene() is the
mixed logo of the GTA Stories tab (stories.cpp draws the same shapes itself). Our own drawing from plain shapes: no game, Rockstar
or console art.
"""
import math

from make_icon import each_tower, hash01, lit_windows, rgb, setback

NIGHT = dict(
    sky=[(0, 0x1C1838), (0.42, 0x4A1630), (0.78, 0xB02620), (1, 0xF2683A)],
    sea=[(0, 0x7A2222), (0.3, 0x3A1428), (1, 0x14102A)],
    far=0x6A1E2E, city_top=0x5A2648, city_bottom=0x2A1230, rim=0xF07A4A, window=0xFFC560, bridge=0x07061A,
    moon=[(0, 0xFFD98A), (0.55, 0xF9B035), (1, 0xF08A1C)], glow=0xF9B035, shimmer=0xF9B035, stars=True)

HORIZON = 68.0
MOON = (68.0, 35.5, 9.5)
# the skyline: (left, right, top, crown) - crown 0 flat, 1 a setback, 2 two setbacks and a spire, 3 a pyramid roof
BUILDINGS = [(13.5, 19.5, 50, 1), (19.5, 25.5, 43, 0), (25.5, 31.5, 53, 3),
             (46.5, 51.5, 46, 0), (51.5, 57.5, 37, 2), (57.5, 62.5, 49, 1), (62.5, 68.0, 53, 0),
             (68.0, 73.0, 47, 3), (73.0, 79.0, 41, 1), (84.5, 90.0, 46, 0), (90.0, 96.0, 52, 1)]


def parabola(xa, ya, xb, yb, ym):
    """The hanging cable y = a (x - xm)^2 + ym through (xa, ya) and (xb, yb), lowest at ym; returns its exact
    quadratic Bezier and (xm, a, ym)."""
    ra, rb = math.sqrt(ym - ya), math.sqrt(ym - yb)
    xm = (xa * rb + xb * ra) / (ra + rb)
    a = (ya - ym) / (xa - xm) ** 2
    cx = (xa + xb) / 2
    cy = ya + 2 * a * (xa - xm) * (cx - xa)
    return ((xa, ya), (cx, cy), (xb, yb)), (xm, a, ym)


def far_row():
    rects, x, i = [], 0.0, 0
    while x < 108:
        w = 3.0 + 3.5 * hash01(3 * 97 + i * 13)
        h = 1.5 + 5.5 * hash01(3 * 97 + i * 13 + 5)
        rects.append(("rect", x, HORIZON - h, min(108.0, x + w + 0.05), HORIZON + 0.5))
        x += w
        i += 1
    return rects


def skyline():
    bodies, rims, windows = [], [], []
    for b, x0, x1, top, crown, tops in each_tower(BUILDINGS, HORIZON + 0.6, bodies, rims, 0.75):  # rims: the sky's glow on the roofs
        w = x1 - x0
        if crown == 1:
            setback(bodies, tops, x0, x1, top, 0.2, 2.6)
        elif crown == 2:
            setback(bodies, tops, x0, x1, top, 0.15, 3.0)
            setback(bodies, tops, x0, x1, top, 0.32, 6.0)
            bodies.append(("rect", x0 + w * 0.5 - 0.45, top - 11.0, x0 + w * 0.5 + 0.45, top + 0.1))
        elif crown == 3:  # clockwise, as the rectangles are (one fill rule for all)
            bodies.append(("poly", [(x0, top + 0.1), (x0 + w / 2, top - 3.6), (x1, top + 0.1)]))
        windows += lit_windows(b, x0, w, top + 2.2, HORIZON - 2.0, 1.6, 1.9, (0.9, 1.25), 2.7, 3, 0.42)
    return bodies, rims, windows


def shimmer(cx, y0):
    """The moon on the water: broken dashes down a column, narrower and fainter going out."""
    rows = ((0.0, 16.0, 1.5, 0.9, 0.62), (3.6, 12.0, 1.3, 0.72, 0.3), (7.0, 8.5, 1.15, 0.55, 0.7),
            (10.2, 5.5, 1.0, 0.42, 0.4), (13.2, 3.0, 0.9, 0.32, None))
    out = []
    for dy, w, th, alpha, split in rows:
        x0, x1 = cx - w / 2, cx + w / 2
        pieces = [(x0, x1)] if split is None else [(x0, x0 + w * split - 0.9), (x0 + w * split + 0.9, x1)]
        out.append(([("rect", round(a, 2), y0 + dy, round(b, 2), round(y0 + dy + th, 2)) for a, b in pieces], alpha))
    return out


def scene():
    """The launcher's icon, back to front."""
    p = NIGHT
    S = lambda name, prims, fill, alpha=1.0, min_size=0: dict(
        name=name, prims=prims, fill=fill, alpha=alpha, min_size=min_size)
    solid = lambda v: ("solid", rgb(v))
    bg = [S("the sky: night up high, a crimson glow down to the horizon", [("rect", 0, 0, 108, HORIZON)],
            ("vgrad", 0, HORIZON, [(o, rgb(c)) for o, c in p["sky"]])),
          S("the water", [("rect", 0, HORIZON, 108, 108)],
            ("vgrad", HORIZON, 108, [(o, rgb(c)) for o, c in p["sea"]])),
          S("the far shore: a low row of buildings in the haze", far_row(), solid(p["far"]), 0.9)]
    if p["stars"]:
        bg.append(S("a few stars", [("circle", x, y, r) for x, y, r in
                                    ((27, 25, 0.55), (23, 36, 0.4), (49, 23, 0.45), (86, 27, 0.4), (57, 29, 0.3))],
                    ("solid", rgb(0xF4E8E0)), 0.7, min_size=64))

    mx, my, mr = MOON
    g = rgb(p["glow"])
    R = mr + 12
    bodies, rims, windows = skyline()
    deck = 65.4  # the deck hides the horizon line
    T, F = 27.0, 47.5  # the near and far towers' tops
    main, (xm, a, ym) = parabola(39.0, T, 82.4, F, 63.0)
    side, (xs, as_, ys) = parabola(39.0, T, -6.0, 66.0, 66.4)
    tail, _ = parabola(82.4, F, 112.0, 66.0, 66.4)
    hangers = []
    for x in [48.6 + 4.6 * k for k in range(7)]:
        y = a * (x - xm) ** 2 + ym
        hangers.append(("rect", round(x - 0.42, 2), round(y, 2), round(x + 0.42, 2), deck + 0.2))
    for x in [29.4 - 4.6 * k for k in range(7)]:
        y = as_ * (x - xs) ** 2 + ys
        hangers.append(("rect", round(x - 0.42, 2), round(y, 2), round(x + 0.42, 2), deck + 0.2))
    steel = [("rect", 0, deck, 108, HORIZON + 0.6),
             # the near tower: two legs into the water, a cap, two cross beams
             ("rect", 33.2, T, 36.6, 92), ("rect", 41.4, T, 44.8, 92), ("rect", 32.2, T - 1.9, 45.8, T + 1.5),
             ("rect", 35.6, T + 10.0, 42.4, T + 12.4), ("rect", 35.6, T + 23.0, 42.4, T + 25.2),
             # the far tower
             ("rect", 79.2, F, 80.9, HORIZON), ("rect", 83.9, F, 85.6, HORIZON), ("rect", 78.6, F - 1.6, 86.2, F + 0.4),
             ("rect", 80.4, F + 6.5, 84.4, F + 7.7),
             ("quad",) + main + (1.9,), ("quad",) + side + (1.9,), ("quad",) + tail + (1.5,)]
    fg = [S("the moon's glow", [("circle", mx, my, R)],
            ("radial", mx, my, R, [(0, g, 0.42), (mr / R, g, 0.42), (0.62, g, 0.16), (1, g, 0.0)])),
          S("the moon", [("circle", mx, my, mr)], ("vgrad", my - mr, my + mr, [(o, rgb(c)) for o, c in p["moon"]])),
          S("the skyline", bodies, ("vgrad", 36, HORIZON, [(0, rgb(p["city_top"])), (1, rgb(p["city_bottom"]))])),
          S("the sky's light on the roofs", rims, solid(p["rim"]), 0.85),
          S("lit windows", windows, solid(p["window"]), 0.9, min_size=40)]
    for i, (prims, alpha) in enumerate(shimmer(mx, HORIZON + 2.2)):
        fg.append(S("the moon on the water" if i == 0 else None, prims, solid(p["shimmer"]), alpha))
    fg += [S("the bridge: deck, towers and cables", steel, solid(p["bridge"])),
           S("the hangers", hangers, solid(p["bridge"]), min_size=40)]
    return bg + fg


# ------------------------------------------------------------------------------------------------- the mixed logo
# Liberty City's suspension bridge and amber moon at night on the left, its deck crossing the water to Vice City's striped neon sun
# and a palm at dusk on the right. The skies and the water blend from one city's colours into the other's between x 44 and 64.
STORIES_SKY_L = [(0, 0x1C1838), (0.42, 0x4A1630), (0.78, 0xB02620), (1, 0xF2683A)]
STORIES_SKY_R = [(0, 0x120C2A), (0.45, 0x2A1446), (0.8, 0x6A2462), (1, 0xE0508E)]
STORIES_SEA_L = [(0, 0x7A2222), (0.3, 0x3A1428), (1, 0x14102A)]
STORIES_SEA_R = [(0, 0x4A1A56), (0.3, 0x2A1446), (1, 0x0E0A22)]
STORIES_BLEND = (44.0, 64.0)
STORIES_MOON = (41.0, 37.0, 7.5)
STORIES_SUN = (74.0, 59.5, 13.0)
STORIES_TOWER = 27.0  # the near tower's centre (its top: 30)
STORIES_PALM = 0x0C0820
# the palm: its trunk (a tapered quadratic: base, control, top, width at the base, at the top) and fronds (each a
# tapered quadratic from the crown)
STORIES_TRUNK = ((80.5, 89.0), (81.5, 70.0), (77.5, 50.5), 2.6, 1.5)
STORIES_CROWN = (77.5, 50.0)
STORIES_FRONDS = [((64.5, 55.5), (69.5, 44.5)), ((65.5, 44.0), (71.0, 41.5)), ((73.5, 37.0), (75.0, 40.5)),
                  ((85.5, 39.5), (82.0, 39.0)), ((90.0, 47.0), (85.5, 41.5)), ((87.5, 55.5), (85.5, 48.0))]


def stories_scene():
    """The mixed logo's shapes (one list, back to front)."""
    S = lambda name, prims, fill, alpha=1.0, min_size=0: dict(
        name=name, prims=prims, fill=fill, alpha=alpha, min_size=min_size)
    solid = lambda v: ("solid", rgb(v))
    vg = lambda y0, y1, stops: ("vgrad", y0, y1, [(o, rgb(c)) for o, c in stops])
    x0, x1 = STORIES_BLEND
    shapes = [
        S("the sky: Liberty City's night on the left, Vice City's dusk on the right", [("rect", 0, 0, 108, HORIZON)],
          ("hblend", x0, x1, vg(0, HORIZON, STORIES_SKY_L), vg(0, HORIZON, STORIES_SKY_R))),
        S("the water, the same", [("rect", 0, HORIZON, 108, 108)],
          ("hblend", x0, x1, vg(HORIZON, 108, STORIES_SEA_L), vg(HORIZON, 108, STORIES_SEA_R))),
        S("stars", [("circle", x, y, r) for x, y, r in
                    ((23, 25, 0.5), (31, 22, 0.4), (52, 24, 0.45), (60, 31, 0.35), (86, 26, 0.45), (69, 21, 0.4))],
          solid(0xF4E8E0), 0.7, min_size=64)]
    # the moon and its glow
    mx, my, mr = STORIES_MOON
    g = rgb(0xF9B035)
    R = mr + 10
    shapes += [S("the moon's glow", [("circle", mx, my, R)],
                 ("radial", mx, my, R, [(0, g, 0.4), (mr / R, g, 0.4), (0.62, g, 0.14), (1, g, 0.0)])),
               S("the moon", [("circle", mx, my, mr)], vg(my - mr, my + mr, NIGHT["moon"]))]
    # the sun: solid above its middle, then stripes thinning toward the horizon (de712bd's)
    sx, sy, sr = STORIES_SUN
    shapes.append(S("the sun's glow", [("circle", sx, sy, sr + 9)],
                    ("radial", sx, sy, sr + 9, [(0, rgb(0xFF5AAE), 0.35), (sr / (sr + 9), rgb(0xFF5AAE), 0.3),
                                                (1, rgb(0xFF5AAE), 0.0)])))
    bands = [(sy - sr, sy - 1.0), (sy + 0.4, sy + 2.6), (sy + 3.6, sy + 5.4), (sy + 6.3, sy + 7.7)]
    sun = []
    for b0, b1 in bands:
        b1 = min(b1, HORIZON)
        if b1 <= b0:
            continue
        # the disc's slice between b0 and b1: a polygon along the circle
        pts = []
        for i in range(17):
            y = b0 + (b1 - b0) * i / 16
            pts.append((sx + math.sqrt(max(0.0, sr * sr - (y - sy) ** 2)), y))
        for i in range(17):
            y = b1 - (b1 - b0) * i / 16
            pts.append((sx - math.sqrt(max(0.0, sr * sr - (y - sy) ** 2)), y))
        sun.append(("poly", pts))
    shapes.append(S("the neon sun, setting in stripes", sun,
                    vg(sy - sr, HORIZON, [(0, 0xFFD27A), (0.5, 0xFF8A7A), (1, 0xFF5AAE)])))
    # Liberty City's skyline behind the bridge, low (the left of the icon)
    bodies, rims = [], []
    for x0_, x1_, top, crown in ((10.0, 16.0, 50.0, 1), (16.0, 22.0, 46.0, 0), (33.0, 38.5, 55.0, 3), (38.5, 44.0, 51.0, 1),
                                 (44.0, 49.0, 57.0, 0), (49.0, 54.0, 60.0, 0)):
        w = x1_ - x0_
        bodies.append(("rect", x0_, top, x1_, HORIZON + 0.6))
        rims.append(("rect", x0_, top, x1_, top + 0.75))
        if crown == 1:
            bodies.append(("rect", x0_ + w * 0.2, top - 2.4, x1_ - w * 0.2, top + 0.1))
            rims.append(("rect", x0_ + w * 0.2, top - 2.4, x1_ - w * 0.2, top - 1.65))
        elif crown == 3:
            bodies.append(("poly", [(x0_, top + 0.1), (x0_ + w / 2, top - 3.4), (x1_, top + 0.1)]))
    shapes += [S("Liberty City's skyline", bodies, vg(44, HORIZON, [(0, 0x5A2648), (1, 0x2A1230)])),
               S("the sky's light on its roofs", rims, solid(0xF07A4A), 0.85)]
    # the light on the water: the moon's broken amber dashes, the sun's pink stripes, a teal wave
    for i, (prims, alpha) in enumerate(shimmer(mx, HORIZON + 2.2)):
        shapes.append(S("the moon on the water" if i == 0 else None, [p for p in prims], solid(0xF9B035), alpha * 0.9))
    for k, (w, dy, a) in enumerate(((20.0, 2.0, 0.55), (15.0, 5.0, 0.42), (10.5, 8.4, 0.32), (6.5, 12.0, 0.24))):
        shapes.append(S("the sun on the water" if k == 0 else None,
                        [("rect", sx - w / 2, HORIZON + dy, sx + w / 2, HORIZON + dy + 1.2)], solid(0xFF5AAE), a))
    waves = [("quad", (58 + 6 * i, 78.0), (61 + 6 * i, 76.0 if i % 2 == 0 else 80.0), (64 + 6 * i, 78.0), 1.3)
             for i in range(6)]
    shapes.append(S("a wave", waves, solid(0x3FE0CF), 0.85, min_size=40))
    # the bridge: the near tower on the left, its cables, the deck crossing the water to Vice City's shore
    T = 30.0
    deck = 65.4
    tx = STORIES_TOWER
    main, (xm, a, ym) = parabola(tx + 3.0, T, 70.0, deck + 0.2, deck + 0.6)  # it meets the deck at its end
    side, (xs, as_, ys) = parabola(tx - 3.0, T, -6.0, 66.0, 66.4)
    hangers = []
    for x in [tx + 7.0 + 4.4 * k for k in range(8)]:
        y = a * (x - xm) ** 2 + ym
        if y < deck - 0.8:
            hangers.append(("rect", round(x - 0.4, 2), round(y, 2), round(x + 0.4, 2), deck + 0.2))
    for x in [tx - 7.0 - 4.4 * k for k in range(5)]:
        y = as_ * (x - xs) ** 2 + ys
        hangers.append(("rect", round(x - 0.4, 2), round(y, 2), round(x + 0.4, 2), deck + 0.2))
    steel = [("rect", 0, deck, 72.0, HORIZON + 0.6),
             ("rect", tx - 4.4, T, tx - 1.6, 84.0), ("rect", tx + 1.6, T, tx + 4.4, 84.0),
             ("rect", tx - 5.4, T - 1.9, tx + 5.4, T + 1.5),
             ("rect", tx - 1.8, T + 10.0, tx + 1.8, T + 12.2), ("rect", tx - 1.8, T + 22.0, tx + 1.8, T + 24.0),
             ("quad",) + main + (1.7,), ("quad",) + side + (1.7,)]
    shapes += [S("the bridge", steel, solid(0x07061A)), S("its hangers", hangers, solid(0x07061A), min_size=40)]
    # the towers' red lights
    shapes.append(S("the tower's light", [("circle", tx, T - 2.6, 0.7)], solid(0xFF3B2B), 0.9, min_size=48))
    # the palm against the sun
    (b, c, t, w0, w1) = STORIES_TRUNK
    palm = [("taper", b, c, t, w0, w1)]
    for end, ctrl in STORIES_FRONDS:
        palm.append(("taper", STORIES_CROWN, ctrl, end, 2.0, 0.35))
    palm += [("circle", 76.8, 51.6, 1.0), ("circle", 78.6, 51.9, 0.9)]
    shapes.append(S("the palm", palm, solid(STORIES_PALM)))
    return shapes


app_scene = stories_scene  # the phone app: both cities (launcher/make_icon.py --art)
