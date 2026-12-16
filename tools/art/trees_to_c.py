#!/usr/bin/env python3
"""
Turns trees drawn in PixelLab into a C table of TreeArt (src/gfx/tiles.h):
each picture's pixels mapped to the TREE_ inks by hue and lightness, so the
scene still colours every tree from its plant (greenness, withering, fruit,
the bare trees of winter), cut to its inked box, with the foot at the bottom
of its trunk, at the 16-pixel size and halved for the 8-pixel one.

Input: a list file, one tree a line (blank lines and # comments skipped):

    NAME  TIER  KIND  SCALE  FILE

  TIER   1 to 4, the plant density it stands for, or "big" (a leaf tree that
         gives shade)
  KIND   leaf, fruit (for a plant offering fruit), bare (winter branches) or
         barebush (a leaf bush stripped for winter: its outline and its
         shaded crown pixels become twigs, the rest is dropped)
  SCALE  how much the picture is shrunk first (1 keeps it), so a tier's trees
         come out the size its density wants
  FILE   a PNG, beside the list file

Run:  python3 tools/art/trees_to_c.py LIST --out FILE.c --table NAME
      (needs Pillow). The content pack's trees:

      python3 tools/art/trees_to_c.py ../veredas-content/art/trees/trees.txt \\
          --out ../veredas-content/src/content_trees.c --table CONTENT_TREES

How a pixel becomes an ink:
  - fruit: clearly red (red well above green and blue)
  - wood: brown (red above green, green above blue, not too light); in a bare
    tree the lighter half is TREE_TRUNK_LIGHT and the rest TREE_BRANCH, in a
    leaf tree TREE_TRUNK_LIGHT and TREE_TRUNK_DARK
  - crown: the rest (green); its colours ranked by lightness, the darkest
    third of its pixels TREE_CROWN_DARK, the lightest quarter
    TREE_CROWN_LIGHT, the middle TREE_CROWN
  - outline (near black): the class of the nearest pixel that is not
    outline, in that class's darkest ink
"""
import argparse
import os
import sys

from PIL import Image

# tiles.h's inks
NONE, TRUNK_LIGHT, TRUNK_DARK, CROWN_LIGHT, CROWN, CROWN_DARK, FLECK, FRUIT, BRANCH = range(9)
TREE_W, TREE_H = 24, 28
REACH_X = TREE_W // 2 - 3  # TREE_ART_REACH_X
REACH_UP = TREE_H - 6      # TREE_ART_REACH_UP
VEG_MAX = 4
TIER_BIG = VEG_MAX         # TREE_TIER_BIG
CROWN_INKS = (CROWN_LIGHT, CROWN, CROWN_DARK, FLECK, FRUIT)


def luma(c):
    return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]


def pixel_class(c):
    """'outline', 'fruit', 'wood' or 'crown' for one opaque colour."""
    r, g, b = c[:3]
    if luma(c) < 30:
        return "outline"
    if r > 140 and r > g * 1.8 and r > b * 1.8:
        return "fruit"
    if r > g and g >= b - 8 and r - b > 25:
        return "wood"
    return "crown"


def classify(img):
    """{(x, y): class} for every opaque pixel, outline given its neighbour's."""
    w, h = img.size
    px = img.load()
    cls = {}
    for y in range(h):
        for x in range(w):
            c = px[x, y]
            if c[3] >= 128:
                cls[(x, y)] = pixel_class(c)
    # outline pixels take the class of the nearest other pixel; wood wins a
    # tie below the crown's bottom (the outline round the trunk)
    for (x, y), k in list(cls.items()):
        if k != "outline":
            continue
        best = None
        for d in range(1, 4):
            near = [cls.get((x + dx, y + dy)) for dx in range(-d, d + 1)
                    for dy in range(-d, d + 1)]
            near = [n for n in near if n not in (None, "outline")]
            if near:
                best = "wood" if "wood" in near and near.count("wood") * 2 >= len(near) \
                    else max(set(near), key=near.count)
                break
        cls[(x, y)] = ("outline-" + best) if best else "outline-crown"
    return cls


def to_inks(img, bare, stripped=False):
    """{(x, y): ink} for one picture; stripped: a leaf bush made bare."""
    px = img.load()
    cls = classify(img)
    crown = [px[p] for p, k in cls.items() if k == "crown"]
    wood = [px[p] for p, k in cls.items() if k == "wood"]
    # the crown's colours ranked by lightness, cut by pixel share
    crown_ink = {}
    order = sorted(set(c[:3] for c in crown), key=luma)
    counts = {c: 0 for c in order}
    for c in crown:
        counts[c[:3]] += 1
    seen = 0
    for c in order:
        share = (seen + counts[c] / 2) / max(1, len(crown))
        crown_ink[c] = CROWN_DARK if share < 0.33 else (CROWN_LIGHT if share > 0.75 else CROWN)
        seen += counts[c]
    wood_mid = sorted(luma(c) for c in wood)[len(wood) // 2] if wood else 0
    out = {}
    for p, k in cls.items():
        c = px[p]
        if stripped:
            # winter twigs: the outline, the crown's shaded pixels and a
            # sparse diagonal lattice through the rest
            lattice = (p[0] + p[1]) % 3 == 0 and p[1] % 2 == 0
            if k.startswith("outline") or (k == "crown" and (
                    crown_ink[c[:3]] == CROWN_DARK or lattice)):
                out[p] = BRANCH
            elif k == "wood":
                out[p] = TRUNK_LIGHT
            continue
        if k == "fruit":
            out[p] = BRANCH if bare else FRUIT
        elif k == "crown":
            # a bare tree has no crown: stray green (a bud) goes as branch
            out[p] = BRANCH if bare else crown_ink[c[:3]]
        elif k == "wood":
            light = luma(c) >= wood_mid
            out[p] = TRUNK_LIGHT if light else (BRANCH if bare else TRUNK_DARK)
        elif k == "outline-wood":
            out[p] = BRANCH if bare else TRUNK_DARK
        elif k == "outline-fruit":
            out[p] = BRANCH if bare else CROWN_DARK
        else:
            out[p] = BRANCH if bare else CROWN_DARK
    return out


def scaled(inks, w, h, scale):
    """The inks shrunk by scale, each new pixel the old one under its middle."""
    if scale >= 0.999:
        return inks, w, h
    nw, nh = max(1, round(w * scale)), max(1, round(h * scale))
    out = {}
    for y in range(nh):
        for x in range(nw):
            sx = min(w - 1, int((x + 0.5) * w / nw))
            sy = min(h - 1, int((y + 0.5) * h / nh))
            if (sx, sy) in inks:
                out[(x, y)] = inks[(sx, sy)]
    return out, nw, nh


def halved(inks):
    """The 8-pixel picture: each 2 by 2 block one pixel, inked when two or
    more of the four are, as its most common ink (fruit first on a tie)."""
    blocks = {}
    for (x, y), k in inks.items():
        blocks.setdefault((x // 2, y // 2), []).append(k)
    out = {}
    for p, ks in blocks.items():
        if len(ks) >= 2:
            out[p] = max(sorted(set(ks), key=lambda k: (k != FRUIT, k)), key=ks.count)
    return out


def boxed(inks):
    """(w, h, foot_x, foot_y, rows) cut to the inked box: the foot on the box's
    last row, under the trunk (the middle of that row's wood, else of the row)."""
    xs = [x for x, _ in inks]
    ys = [y for _, y in inks]
    x0, y0, x1, y1 = min(xs), min(ys), max(xs), max(ys)
    w, h = x1 - x0 + 1, y1 - y0 + 1
    rows = [[inks.get((x0 + x, y0 + y), NONE) for x in range(w)] for y in range(h)]
    # the trunk's middle, from the lowest rows that hold trunk
    for y in range(h - 1, -1, -1):
        trunk = [x for x in range(w) if rows[y][x] in (TRUNK_LIGHT, TRUNK_DARK, BRANCH)]
        if trunk:
            foot_x = (min(trunk) + max(trunk)) // 2
            break
    else:
        foot_x = w // 2
    return w, h, foot_x, h - 1, rows


def fits(pic):
    w, h, fx, fy, rows = pic
    return fx <= REACH_X and w - 1 - fx <= REACH_X and fy <= REACH_UP


def picture_c(name, pic, shadow_rx):
    w, h, fx, fy, rows = pic
    flat = [k for row in rows for k in row]
    body = ",\n    ".join(", ".join(str(k) for k in flat[i:i + w]) for i in range(0, len(flat), w))
    decl = "static const uint8_t %s_ink[%d] = {\n    %s\n};\n" % (name, len(flat), body)
    return decl, "{%d, %d, %d, %d, %d, %s_ink}" % (w, h, fx, fy, shadow_rx, name)


def crown_count(pic):
    return sum(1 for row in pic[4] for k in row if k in CROWN_INKS)


def read_list(path):
    trees = []
    for n, line in enumerate(open(path), 1):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split()
        if len(parts) != 5:
            sys.exit("%s:%d: want NAME TIER KIND SCALE FILE" % (path, n))
        name, tier, kind, scale, file = parts
        tier = TIER_BIG if tier == "big" else int(tier) - 1
        if not 0 <= tier <= TIER_BIG or kind not in ("leaf", "fruit", "bare", "barebush"):
            sys.exit("%s:%d: tier 1..4 or big, kind leaf, fruit, bare or barebush" % (path, n))
        trees.append((name, tier, kind, float(scale), os.path.join(os.path.dirname(path), file)))
    return trees


def convert(trees):
    """[(name, tier, kind, pic16, pic8)] for the list's trees."""
    out = []
    for name, tier, kind, scale, file in trees:
        img = Image.open(file).convert("RGBA")
        inks = to_inks(img, kind in ("bare", "barebush"), kind == "barebush")
        # shrunk a little more while it reaches past what the scene's picture
        # holds (the foot is not always the box's middle: roots, a lean)
        while True:
            small, w, h = scaled(inks, img.size[0], img.size[1], scale)
            pic16 = boxed(small)
            if fits(pic16):
                break
            scale -= 0.05
            print("%s: shrunk to %.2f to fit" % (name, scale), file=sys.stderr)
        pic8 = boxed(halved(small))
        out.append((name, tier, kind, pic16, pic8))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("list")
    ap.add_argument("--out", required=True)
    ap.add_argument("--table", default="CONTENT_TREES")
    args = ap.parse_args()
    trees = convert(read_list(args.list))
    decls, entries = [], []
    for name, tier, kind, pic16, pic8 in trees:
        # the shadow's reach: two fifths of the picture's width, as the built
        # trees' is of their crowns
        d16, e16 = picture_c(name + "_16", pic16, max(2, round(pic16[0] * 0.4)))
        d8, e8 = picture_c(name + "_8", pic8, max(1, round(pic8[0] * 0.4)))
        decls += [d16, d8]
        entries.append('    {"%s", %d, %s, %s, %s, %s},' % (
            name, tier, "true" if kind in ("bare", "barebush") else "false",
            "true" if kind == "fruit" else "false", e16, e8))
    with open(args.out, "w") as f:
        f.write("/* Written by the engine's tools/art/trees_to_c.py from %s:\n"
                " * do not edit by hand. */\n" % os.path.relpath(args.list, os.path.dirname(args.out)))
        f.write('#include "tiles.h"\n\n')
        f.write("\n".join(decls))
        f.write("\nconst TreeArt %s[] = {\n%s\n};\n" % (args.table, "\n".join(entries)))
        f.write("const int %s_COUNT = %d;\n" % (args.table, len(trees)))
    # each tier's crowns should grow with it: say so when they do not
    by_tier = {}
    for name, tier, kind, pic16, _ in trees:
        if kind not in ("bare", "barebush"):
            by_tier.setdefault(tier, []).append(crown_count(pic16))
    for tier in sorted(by_tier):
        c = by_tier[tier]
        print("tier %s: %d in leaf, crown pixels %d..%d (mean %.0f)" % (
            "big" if tier == TIER_BIG else tier + 1, len(c), min(c), max(c), sum(c) / len(c)),
            file=sys.stderr)


if __name__ == "__main__":
    main()
