#!/usr/bin/env python3
"""
Turns map props drawn in PixelLab into a C table of PropArt (src/gfx/props.h):
each picture's pixels mapped to the PROP_ inks by colour, so the scene still
colours every prop from the ground it lies on and the season (stone, bone,
wood and earth tinted by the ground, green that withers, a flower's petals
or a nest's eggs in the prop's own accent colour), shrunk by its scale and
cut to its inked box, at most PROP_MAX_W by PROP_MAX_H.

Input: a list file, one prop a line (blank lines and # comments skipped):

    NAME  KIND  SCALE  FILE  [green]

  KIND   rock, bones, nest, burrow, reeds, mound, log, flowers, grass or
         shore (shells and driftwood): which ground it lies on (props.c)
  SCALE  how much the picture is shrunk (1 keeps it)
  FILE   a PNG, beside the list file
  green  shown on green ground only (a spiky, twiggy prop that reads as an
         insect or a small animal on bare soil); flowers and grass tufts are
         green-only whatever the list says (props_shows)

Run:  python3 tools/art/props_to_c.py LIST --out FILE.c --table NAME
      (needs Pillow). The content pack's props:

      python3 tools/art/props_to_c.py ../veredas-content/art/props/props.txt \\
          --out ../veredas-content/src/content_props.c --table CONTENT_PROPS

How a pixel becomes an ink: first its colour family, by hue and lightness:
  outline (near black), grey (little colour), pale (light and little
  colour: bone, shell), green, brown (red above green above blue) or accent
  (the rest: a petal's red, yellow, purple or blue, an egg's pale blue).
Then the prop's kind says which ink set each family takes, the set split by
lightness (the darkest third of the family's pixels the dark ink, the
lightest quarter the light one, for a set of three; at the middle for two):

  family   rock    bones/shore  log    nest    burrow  mound  reeds/grass  flowers
  grey     stone   bone         wood   wood    stone   earth  stone        stone
  pale     stone   bone         bone   accent  bone    earth  accent       accent
  green    green   green        green  green   green   green  green        green
  brown    stone   bone         wood   wood    earth   earth  wood         accent
  accent   stone   bone         wood   accent  earth   earth  accent       accent

An outline pixel beside a clear one is the outline ink (the ground's
darkest colour, darker), and so is a pixel beside a clear one in its set's
darkest ink (a rim drawn dark green, not black); an outline pixel inside the picture takes the darkest ink of the
set its nearest other pixels take, or in a burrow is the hole. A prop's accent colour is the mean of its accent pixels' colours.
"""
import argparse
import os
import sys

from PIL import Image

# props.h's inks
(NONE, STONE_LIGHT, STONE, STONE_DARK, BONE_LIGHT, BONE_DARK, WOOD_LIGHT, WOOD_DARK,
 EARTH_LIGHT, EARTH_DARK, GREEN_LIGHT, GREEN, GREEN_DARK, ACCENT, ACCENT_DARK,
 HOLE, OUTLINE) = range(17)
MAX_W, MAX_H = 14, 14  # PROP_MAX_W, PROP_MAX_H
KINDS = ["rock", "bones", "nest", "burrow", "reeds", "mound", "log", "flowers",
         "grass", "shore"]  # props.h's PROP_ kinds, in order

# each ink set, light to dark
SETS = {
    "stone": (STONE_LIGHT, STONE, STONE_DARK),
    "bone": (BONE_LIGHT, BONE_DARK),
    "wood": (WOOD_LIGHT, WOOD_DARK),
    "earth": (EARTH_LIGHT, EARTH_DARK),
    "green": (GREEN_LIGHT, GREEN, GREEN_DARK),
    "accent": (ACCENT, ACCENT_DARK),
}
# which set each family takes, by kind (the table in the docstring)
FAMILY_SET = {
    "rock": dict(grey="stone", pale="stone", green="green", brown="stone", accent="stone"),
    "bones": dict(grey="bone", pale="bone", green="green", brown="bone", accent="bone"),
    "shore": dict(grey="bone", pale="bone", green="green", brown="bone", accent="bone"),
    "log": dict(grey="wood", pale="bone", green="green", brown="wood", accent="wood"),
    "nest": dict(grey="wood", pale="accent", green="green", brown="wood", accent="accent"),
    "burrow": dict(grey="stone", pale="bone", green="green", brown="earth", accent="earth"),
    "mound": dict(grey="earth", pale="earth", green="green", brown="earth", accent="earth"),
    "reeds": dict(grey="stone", pale="accent", green="green", brown="wood", accent="accent"),
    "grass": dict(grey="stone", pale="accent", green="green", brown="wood", accent="accent"),
    "flowers": dict(grey="stone", pale="accent", green="green", brown="accent", accent="accent"),
}


def luma(c):
    return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]


def family(c):
    """The colour family of one opaque colour."""
    r, g, b = c[:3]
    spread = max(r, g, b) - min(r, g, b)
    if luma(c) < 30:
        return "outline"
    if spread < 28:
        return "pale" if luma(c) > 170 else "grey"
    if luma(c) > 185 and spread < 70:
        return "pale"
    if g > r + 8 and g >= b:
        return "green"
    if r > g and g >= b - 8 and r - b > 25 and spread < 150:
        return "brown"
    return "accent"


def to_inks(img, kind):
    """({(x, y): ink}, accent colour) for one picture."""
    w, h = img.size
    px = img.load()
    fam = {}
    for y in range(h):
        for x in range(w):
            if px[x, y][3] >= 128:
                fam[(x, y)] = family(px[x, y])
    sets = {p: FAMILY_SET[kind].get(f) for p, f in fam.items()}
    # each set's colours ranked by lightness, cut by pixel share
    ink = {}
    for name, inks in SETS.items():
        cols = [px[p][:3] for p, s in sets.items() if s == name]
        if not cols:
            continue
        order = sorted(set(cols), key=luma)
        counts = {c: cols.count(c) for c in order}
        seen = 0
        for c in order:
            share = (seen + counts[c] / 2) / len(cols)
            if len(inks) == 3:
                k = inks[2] if share < 0.33 else (inks[0] if share > 0.75 else inks[1])
            else:
                k = inks[1] if share < 0.5 else inks[0]
            ink[(name, c)] = k
            seen += counts[c]
    out = {}
    for p, s in sets.items():
        if s is not None:
            out[p] = ink[(s, px[p][:3])]
    # outline: the darkest ink of the set its nearest pixels take
    for (x, y), f in fam.items():
        if f != "outline":
            continue
        clear = any(fam.get((x + dx, y + dy)) is None
                    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
        if clear:
            out[(x, y)] = OUTLINE
            continue
        if kind == "burrow":
            out[(x, y)] = HOLE
            continue
        near = []
        for d in range(1, 4):
            near = [sets[q] for q in ((x + dx, y + dy) for dx in range(-d, d + 1)
                                      for dy in range(-d, d + 1))
                    if sets.get(q) is not None]
            if near:
                break
        s = max(set(near), key=near.count) if near else "stone"
        out[(x, y)] = SETS[s][-1]
    # a rim drawn in a dark colour rather than near black (a grass tuft's
    # dark green): its darkest-ink pixels beside a clear one are outline too
    # (a flower's dark petal edge stays a petal: on dark grass a dark rim
    # round the petals hides them)
    darkest = {inks[-1] for name, inks in SETS.items()
               if not (kind == "flowers" and name == "accent")}
    for (x, y), k in list(out.items()):
        if k in darkest and any((x + dx, y + dy) not in fam
                                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
            out[(x, y)] = OUTLINE
    accents = [px[p][:3] for p, s in sets.items() if s == "accent"]
    if accents:
        accent = tuple(round(sum(c[i] for c in accents) / len(accents)) for i in range(3))
    else:
        accent = (200, 200, 200)
    return out, accent


def scaled(inks, w, h, scale, petals=False):
    """The inks shrunk by scale: each new pixel the ink most of its block's
    pixels have, an outline (dark) ink winning a tie so edges stay closed,
    left clear when fewer than a third of the block is inked. With petals
    (a flower), accent pixels count double and win ties, so the shrunk
    flower keeps its petals rather than its leaves and rim."""
    if scale >= 0.999:
        return inks
    nw, nh = max(1, round(w * scale)), max(1, round(h * scale))
    out = {}
    for y in range(nh):
        for x in range(nw):
            x0, x1 = int(x * w / nw), max(int(x * w / nw) + 1, int((x + 1) * w / nw))
            y0, y1 = int(y * h / nh), max(int(y * h / nh) + 1, int((y + 1) * h / nh))
            block = [inks.get((sx, sy)) for sx in range(x0, x1) for sy in range(y0, y1)]
            got = [k for k in block if k is not None]
            if len(got) * 3 < len(block):
                continue
            if petals and any(k in (ACCENT, ACCENT_DARK) for k in got):
                weight = lambda k: got.count(k) * (2 if k in (ACCENT, ACCENT_DARK) else 1)
                out[(x, y)] = max(sorted(set(got)), key=lambda k: (weight(k), k == ACCENT, k))
                continue
            # OUTLINE last: it wins every tie, so a shrunk prop keeps its rim
            out[(x, y)] = max(sorted(set(got)), key=lambda k: (got.count(k), k == OUTLINE, k))
    return out


def boxed(inks):
    """(w, h, rows) cut to the inked box."""
    xs = [x for x, _ in inks]
    ys = [y for _, y in inks]
    x0, y0 = min(xs), min(ys)
    w, h = max(xs) - x0 + 1, max(ys) - y0 + 1
    return w, h, [[inks.get((x0 + x, y0 + y), NONE) for x in range(w)] for y in range(h)]


def read_list(path):
    props = []
    for n, line in enumerate(open(path), 1):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split()
        if len(parts) not in (4, 5) or parts[1] not in KINDS or parts[4:] not in ([], ["green"]):
            sys.exit("%s:%d: want NAME KIND SCALE FILE [green], KIND one of %s" % (
                path, n, ", ".join(KINDS)))
        name, kind, scale, file = parts[:4]
        props.append((name, kind, float(scale), os.path.join(os.path.dirname(path), file),
                      len(parts) == 5))
    return props


def convert(props):
    """[(name, kind, accent, (w, h, rows), green)] for the list's props."""
    out = []
    for name, kind, scale, file, green in props:
        img = Image.open(file).convert("RGBA")
        inks, accent = to_inks(img, kind)
        while True:
            pic = boxed(scaled(inks, img.size[0], img.size[1], scale, kind == "flowers"))
            if pic[0] <= MAX_W and pic[1] <= MAX_H:
                break
            scale -= 0.05
            print("%s: shrunk to %.2f to fit" % (name, scale), file=sys.stderr)
        out.append((name, kind, accent, pic, green))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("list")
    ap.add_argument("--out", required=True)
    ap.add_argument("--table", default="CONTENT_PROPS")
    args = ap.parse_args()
    props = convert(read_list(args.list))
    decls, entries = [], []
    for name, kind, accent, (w, h, rows), green in props:
        flat = [k for row in rows for k in row]
        body = ",\n    ".join(", ".join(str(k) for k in flat[i:i + w])
                              for i in range(0, len(flat), w))
        decls.append("static const uint8_t %s_ink[%d] = {\n    %s\n};\n" % (name, len(flat), body))
        entries.append('    {"%s", PROP_%s, %d, %d, {%d, %d, %d}, %s_ink, %s},' % (
            name, kind.upper(), w, h, accent[0], accent[1], accent[2], name,
            "true" if green else "false"))
    with open(args.out, "w") as f:
        f.write("/* Written by the engine's tools/art/props_to_c.py from %s:\n"
                " * do not edit by hand. */\n" % os.path.relpath(args.list, os.path.dirname(args.out)))
        f.write('#include "props.h"\n\n')
        f.write("\n".join(decls))
        f.write("\nconst PropArt %s[] = {\n%s\n};\n" % (args.table, "\n".join(entries)))
        f.write("const int %s_COUNT = %d;\n" % (args.table, len(props)))
    by_kind = {}
    for name, kind, _, (w, h, _), green in props:
        by_kind.setdefault(kind, []).append("%s %dx%d%s" % (name, w, h, " green" if green else ""))
    for kind in KINDS:
        print("%-8s %s" % (kind, ", ".join(by_kind.get(kind, ["(none)"]))), file=sys.stderr)


if __name__ == "__main__":
    main()
