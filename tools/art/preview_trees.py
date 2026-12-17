#!/usr/bin/env python3
"""
Draws a tree table written by trees_to_c.py back as a picture, to check a
conversion before building: one row a tier and kind, each tree at the
16-pixel size and, beside it, the 8-pixel one, in a spring green with its
fruit shown, on a ground colour, the foot marked under it in grey.

Run:  python3 tools/art/preview_trees.py TABLE.c OUT.png [ZOOM]   (needs Pillow)
"""
import re
import sys

from PIL import Image, ImageDraw

# a stand-in colour for each ink: none, trunk light, trunk dark, crown light,
# crown, crown dark, fleck, fruit, branch (the scene's trunk colours, a leaf
# green lit and shaded as palette_plant's is, its fruit red)
COLOUR = {1: (96, 62, 34), 2: (70, 44, 24), 3: (120, 178, 70), 4: (84, 142, 52),
          5: (44, 88, 34), 6: (60, 112, 42), 7: (214, 48, 48), 8: (70, 44, 24)}
GROUND = (52, 66, 40)
TIERS = ["density 1", "density 2", "density 3", "density 4", "big"]


def main():
    src, out = sys.argv[1], sys.argv[2]
    zoom = int(sys.argv[3]) if len(sys.argv) > 3 else 4
    text = open(src).read()
    inks = {m.group(1): [int(v) for v in re.findall(r"\d+", m.group(2))]
            for m in re.finditer(r"static const uint8_t (\w+)_ink\[\d+\] = \{(.*?)\};", text, re.S)}
    pic = r"\{(\d+), (\d+), (\d+), (\d+), (\d+), (\w+)_ink\}"
    rows = {}
    for m in re.finditer(r'\{"(\w+)", (\d+), (true|false), (true|false), %s, %s\}' % (pic, pic), text):
        tier, bare, fruit = int(m.group(2)), m.group(3) == "true", m.group(4) == "true"
        kind = "bare" if bare else ("fruit" if fruit else "leaf")
        p16 = tuple(int(v) for v in m.group(5, 6, 7, 8, 9)) + (inks[m.group(10)],)
        p8 = tuple(int(v) for v in m.group(11, 12, 13, 14, 15)) + (inks[m.group(16)],)
        rows.setdefault((tier, kind), []).append((m.group(1), p16, p8))
    cell_w, cell_h, label = 36, 30, 90
    most = max(len(v) for v in rows.values())
    sheet = Image.new("RGB", ((label + cell_w * most) * zoom, cell_h * len(rows) * zoom),
                      GROUND)
    draw = ImageDraw.Draw(sheet)
    kinds = ["leaf", "fruit", "bare"]
    for r, key in enumerate(sorted(rows, key=lambda k: (k[0], kinds.index(k[1])))):
        y0 = r * cell_h * zoom
        draw.text((4, y0 + 4), "%s %s" % (TIERS[key[0]], key[1]), fill=(230, 230, 230))
        for i, (name, p16, p8) in enumerate(rows[key]):
            x0 = label * zoom + i * cell_w * zoom
            draw.text((x0, y0 + 2), name, fill=(200, 200, 200))
            for p, fx_at in ((p16, 12), (p8, 30)):
                w, h, fx, fy, shadow, ink = p
                ox = x0 + (fx_at - fx) * zoom
                oy = y0 + (cell_h - 3 - fy) * zoom
                draw.ellipse([ox + (fx - shadow) * zoom, oy + (fy - 1) * zoom,
                              ox + (fx + shadow + 1) * zoom, oy + (fy + 2) * zoom],
                             fill=(36, 46, 28))
                for y in range(h):
                    for x in range(w):
                        k = ink[y * w + x]
                        if k:
                            draw.rectangle([ox + x * zoom, oy + y * zoom,
                                            ox + (x + 1) * zoom - 1, oy + (y + 1) * zoom - 1],
                                           fill=COLOUR[k])
                draw.rectangle([ox + fx * zoom, oy + (fy + 1) * zoom,
                                ox + (fx + 1) * zoom - 1, oy + (fy + 1) * zoom + 1],
                               fill=(150, 150, 150))
    sheet.save(out)


if __name__ == "__main__":
    main()
