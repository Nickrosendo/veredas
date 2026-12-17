#!/usr/bin/env python3
"""
Draws a prop table written by props_to_c.py back as a picture, to check a
conversion before building: one row a kind, each prop in a 16-pixel cell on
four grounds side by side (spring grass, summer dry dirt, autumn grass,
winter snow), coloured as the engine's props_colours does, and left out
where props_shows leaves it out (src/gfx/props.c:
the same base colours and mixes, copied here).

Run:  python3 tools/art/preview_props.py TABLE.c OUT.png [ZOOM]   (needs Pillow)
"""
import re
import sys

from PIL import Image, ImageDraw

KINDS = ["ROCK", "BONES", "NEST", "BURROW", "REEDS", "MOUND", "LOG", "FLOWERS",
         "GRASS", "SHORE"]
# props.c's base colours, light to dark
STONE = [(172, 168, 160), (128, 126, 122), (84, 84, 88)]
BONE = [(226, 216, 194), (170, 156, 134)]
WOOD = [(130, 94, 58), (86, 58, 36)]
EARTH = [(168, 118, 74), (118, 80, 50)]
GREEN = [(126, 170, 70), (82, 134, 52), (44, 86, 38)]
HOLE = (30, 24, 20)
WITHERED = (196, 168, 84)
SEASON_WITHER = [0.0, 0.1, 0.5, 0.8]
# four grounds (dark, middle, light) and their season: ramp_soil's grass,
# dry dirt, grass again, and grass under snow
GRASS = [(0x2c, 0x4a, 0x2a), (0x36, 0x5a, 0x31), (0x41, 0x69, 0x3a)]
DIRT = [(0x8a, 0x6c, 0x46), (0x9c, 0x7e, 0x55), (0xae, 0x90, 0x64)]
SNOW = [(0xd2, 0xd6, 0xdc), (0xdc, 0xe0, 0xe6), (0xe6, 0xea, 0xf0)]
GROUNDS = [("spring", GRASS, 0), ("summer, dry", DIRT, 1), ("autumn", GRASS, 2),
           ("winter, snow", SNOW, 3)]


def mix(a, b, t):
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))


def shade(c, k):
    return mix(c, (255, 255, 255), k) if k >= 0 else mix(c, (0, 0, 0), -k)


def greenness(g):
    c = g[1]
    v = (c[1] - (c[0] + c[2]) / 2 - 4) / 28
    return max(0.0, min(1.0, v))


def colours(g, kind, accent, season):
    dark, mid, light = g
    out = {1: mix(STONE[0], light, .25), 2: mix(STONE[1], mid, .25),
           3: mix(STONE[2], dark, .25), 4: mix(BONE[0], light, .15),
           5: mix(BONE[1], mid, .15), 6: mix(WOOD[0], mid, .2), 7: mix(WOOD[1], dark, .2),
           8: mix(EARTH[0], mid, .4), 9: mix(EARTH[1], dark, .4), 15: mix(HOLE, dark, .15),
           16: shade(dark, -.55)}
    green = greenness(g)
    wither = max(SEASON_WITHER[season], (1 - green) * 0.7)
    for k, (step, sh) in enumerate(((light, .1), (mid, 0), (dark, -.35))):
        out[10 + k] = mix(mix(GREEN[k], shade(WITHERED, sh), wither), step, .2)
    blooms = season in (0, 1) and green > 0.3
    if kind == "FLOWERS" and not blooms:
        out[13], out[14] = out[10], out[11]
    elif kind == "FLOWERS":
        out[13], out[14] = shade(accent, .2), shade(accent, -.1)
    else:
        out[13] = mix(accent, mid, .1)
        out[14] = mix(shade(accent, -.35), dark, .1)
    return out


def main():
    src, out = sys.argv[1], sys.argv[2]
    zoom = int(sys.argv[3]) if len(sys.argv) > 3 else 4
    text = open(src).read()
    inks = {m.group(1): [int(v) for v in re.findall(r"\d+", m.group(2))]
            for m in re.finditer(r"static const uint8_t (\w+)_ink\[\d+\] = \{(.*?)\};", text, re.S)}
    rows = {}
    for m in re.finditer(r'\{"(\w+)", PROP_(\w+), (\d+), (\d+), \{(\d+), (\d+), (\d+)\}, (\w+)_ink, (true|false)\}',
                         text):
        accent = tuple(int(v) for v in m.group(5, 6, 7))
        rows.setdefault(m.group(2), []).append(
            (m.group(1), int(m.group(3)), int(m.group(4)), accent, inks[m.group(8)],
             m.group(9) == "true"))
    cell, gap, label = 16, 6, 40
    most = max(len(v) for v in rows.values())
    group = len(GROUNDS) * cell + gap
    kinds = [k for k in KINDS if k in rows]
    sheet = Image.new("RGB", ((label + group * most) * zoom, (cell + 4) * len(kinds) * zoom + 12),
                      (20, 20, 24))
    draw = ImageDraw.Draw(sheet)
    draw.text((4, 1), "each prop on: " + ", ".join(g[0] for g in GROUNDS), fill=(230, 230, 230))
    for r, kind in enumerate(kinds):
        y0 = 12 + r * (cell + 4) * zoom
        draw.text((4, y0 + 4), kind.lower(), fill=(230, 230, 230))
        for i, (name, w, h, accent, ink, green_only) in enumerate(rows[kind]):
            for gi, (_, ground, season) in enumerate(GROUNDS):
                x0 = (label + i * group + gi * cell) * zoom
                draw.rectangle([x0, y0, x0 + cell * zoom - 1, y0 + cell * zoom - 1], fill=ground[1])
                if (kind in ("FLOWERS", "GRASS") or green_only) and greenness(ground) < 0.25:
                    continue  # props_shows: not on ground that is not green
                col = colours(ground, kind, accent, season)
                ox = x0 + (16 - w) // 2 * zoom
                oy = y0 + (15 - h) * zoom
                for y in range(h):
                    for x in range(w):
                        k = ink[y * w + x]
                        if k:
                            draw.rectangle([ox + x * zoom, oy + y * zoom,
                                            ox + (x + 1) * zoom - 1, oy + (y + 1) * zoom - 1],
                                           fill=col[k])
    sheet.save(out)


if __name__ == "__main__":
    main()
