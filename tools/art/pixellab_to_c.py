#!/usr/bin/env python3
"""
Turns a PixelLab character's side-view frames into src/gfx/art_data.c: every
frame cut to its inked box, each pixel one of the engine's inks (skeleton.h's
INK_ values), so a family's palette recolours the art as it does the drawn
bodies.

Input: a folder per species, holding a folder per clip (idle, walk, run,
graze, bite, attack, sleep) of numbered PNGs (0.png, 1.png, ...), as PixelLab's
east-facing frames come. Canvases may differ in size (68 for the template
clips, 84 for the custom ones): they share a centre, so each is put on one
128 x 128 canvas first.

Run:  python3 tools/art/pixellab_to_c.py ART_DIR > src/gfx/art_data.c
      (needs Pillow; ART_DIR holds wolf/idle/0.png ...)

New art goes to the private content pack, not here (the content rule of
2026-11-15): write it into the pack under a table name of its own, which the
pack's content_get hands to the engine (src/content.h):

      python3 tools/art/pixellab_to_c.py ART_DIR \
          --out ../veredas-content/src/content_art.c --sets CONTENT_ART_SETS
"""
import argparse
import os
import re
import sys

from PIL import Image

import gen_parts
import ground

CANVAS = 128  # larger than any PixelLab canvas (68 to 88 so far): only the margin changes
# skeleton.h's inks
NONE, DEEP, SHADOW, BASE, LIGHT, HIGH, BELLY, OUTLINE, MOUTH = range(9)
HORN0 = 11  # INK_HORN0: five horn shades, dark to light, fixed colours
MANE0 = 25  # INK_MANE0: five mane shades, dark to light, from the family's colour
SHELL1 = 21  # INK_SHELL1: four shell shades, dark to light, fixed colours

SEA_COVERS = "ART_COVERS_ARMOUR | ART_COVERS_WEAPON | ART_COVERS_SWIM"
# species name -> its SPECIES_ value and the parts its frames already show
# (art.h's ART_COVERS_ bits): a swimmer's body is its fin, an armoured one's
# its plates (and the elephant's tusks and the rhino's horn its weapon), so
# their genes for those do not send it back to the skeleton.
SPECIES = {
    "wolf": ("SPECIES_WOLF", "0"),
    "fox": ("SPECIES_FOX", "0"),
    "goat": ("SPECIES_GOAT", "0"),
    "otter": ("SPECIES_OTTER", "ART_COVERS_SWIM"),
    "armadillo": ("SPECIES_ARMADILLO", "ART_COVERS_ARMOUR"),
    "elephant": ("SPECIES_ELEPHANT", "ART_COVERS_ARMOUR | ART_COVERS_WEAPON"),
    "lion": ("SPECIES_LION", "0"),
    "tiger": ("SPECIES_TIGER", "0"),
    "beaver": ("SPECIES_BEAVER", "ART_COVERS_SWIM"),
    "hare": ("SPECIES_HARE", "0"),
    "lemur": ("SPECIES_LEMUR", "0"),
    "fennec": ("SPECIES_FENNEC", "0"),
    "hippo": ("SPECIES_HIPPO", "ART_COVERS_SWIM"),
    "rhino": ("SPECIES_RHINO", "ART_COVERS_ARMOUR | ART_COVERS_WEAPON"),
    "gazelle": ("SPECIES_GAZELLE", "0"),
    "deer": ("SPECIES_DEER", "ART_COVERS_WEAPON"),
    "zebra": ("SPECIES_ZEBRA", "0"),
    # The sea's bodies (frames in the content pack only): the skeleton draws
    # no part on a legless body, so their frames count as every part and no
    # layer is generated or painted over them.
    "shark": ("SPECIES_SHARK", SEA_COVERS),
    "dolphin": ("SPECIES_DOLPHIN", SEA_COVERS),
    "sea_turtle": ("SPECIES_SEA_TURTLE", SEA_COVERS),
    "manatee": ("SPECIES_MANATEE", SEA_COVERS),
    # The air's bodies (frames in the content pack only), the same: the
    # skeleton's bird body plan draws no part either. Each has a second set
    # of clips, <species>_air/, for its body up in the air.
    "eagle": ("SPECIES_EAGLE", SEA_COVERS),
    "vulture": ("SPECIES_VULTURE", SEA_COVERS),
    "parrot": ("SPECIES_PARROT", SEA_COVERS),
    "owl": ("SPECIES_OWL", SEA_COVERS),
}
# the game's actions and the clip each is cut from
ACTIONS = [
    ("ACTION_REST", "idle"),
    ("ACTION_WALK", "walk"),
    ("ACTION_RUN", "run"),
    ("ACTION_GRAZE", "graze"),
    ("ACTION_BITE", "bite"),
    ("ACTION_ATTACK", "attack"),
    ("ACTION_SLEEP", "sleep"),
]
# The fight's three clips (the longer fights plan): made after the content
# rule, so their frames are in the pack's art/fight/pixellab, read with
# --fight, beside a species' other clips. No layer is generated or painted for
# them: a body showing a part falls back to its rest and sleep (art.c).
FIGHT_ACTIONS = [
    ("ACTION_STANCE", "stance"),
    ("ACTION_HURT", "hurt"),
    ("ACTION_FALL", "fall"),
]
# A clip drawn from another clip's frames, when PixelLab's own came out
# broken: the armadillo's run had a blue blob and white chunks in it, the
# hippo's and the rhino's rest a skin so mottled it broke into specks (their
# rest is the eating clip's standing first frame).
CLIP_FROM = {"armadillo": {"run": "walk"}, "hippo": {"idle": "graze"},
             "rhino": {"idle": "graze"}}

# Species whose red-brown pixels are horn (drawn in the engine's fixed horn
# colours), not the inside of a mouth.
RED_IS_HORN = {"goat"}

# Species whose brown pixels are a shell, drawn in the engine's fixed shell
# colours as the skeleton's turtle is (the family colour tints only the skin):
# the sea turtle's shell, brown and tan against green skin.
BROWN_IS_SHELL = {"sea_turtle"}

# Species whose green pixels are feathers, not grass to drop: the parrot.
GREEN_IS_FUR = {"parrot"}

# A fixed base lightness for species whose skin spans more than the fur
# bands do: the turtle's runs from 80 (head) to 150 (flipper scales) and 190
# (the pale under-shell); its most common lightness, 80, put every flipper
# in the belly's shade. At 110 the head is shadow, the flippers the high
# shades, the seams deep and the under-shell belly.
SKIN_LEVEL = {"sea_turtle": 110}

# The most a back or front clip's own fur level may stray from its rest's
# (seen the same way) for a red-furred animal before the rest's is taken:
# PixelLab's shades drift by a few levels from clip to clip, a pale chest read
# as the fur is some 90 off (write_clips).
FUR_LEVEL_DRIFT = 40

# Species whose reddish pixels are fur whatever the fur's own colour: the
# hare's and the fennec's pink inner ears and the hippo's pink muzzle and
# belly would otherwise be drawn as the inside of a mouth.
RED_IS_FUR = {"hare", "fennec", "hippo", "eagle", "vulture", "parrot", "owl"}

# Species whose yellow pixels (a beak, legs, an owl's eye) are drawn in the
# engine's fixed horn colours, as a horn is: the birds. Their other reddish
# pixels (the eagle's red-brown wings, the vulture's pink neck) are fur
# (RED_IS_FUR above), so none is drawn as the inside of a mouth.
YELLOW_IS_HORN = {"eagle", "vulture", "parrot", "owl"}

# Rows at the top of the standing pose that are only ears, skipped when
# looking for the eye: a gap in the fennec's big ear's outline looked like one.
EAR_ROWS = {"fennec": 10}

# Species the game draws no eye on, because the finder took something else
# for it: a dark spot at the rhino's mouth, a nostril on the hippo's muzzle,
# the base of the gazelle's ear, the deer's antlers, the zebra's mane (their
# real eyes touch a fold, the outline or a stripe). PixelLab's own eye stays
# in the frames; it just does not blink.
NO_EYE = {"rhino", "hippo", "gazelle", "deer", "zebra", "owl", "vulture"}
# (The owl's eye is a big ringed disc that turns to face the viewer as the
# head turns in its rest: a game eye at the side picture's place would sit
# beside it. The vulture's was found in its pale ruff, not its head.)

# Species whose frames come mottled (the gazelle's head-butt, the deer's
# eating, the manatee's wrinkled skin): a lone
# shadow or light pixel with the base shade on at least three of its four
# sides becomes base, so the texture does not turn into specks.
SMOOTH = {"gazelle", "deer", "manatee"}

# Species with a mane much darker than their fur (the lion's): pixels between
# the outline and 60 below the fur's lightness are mane, drawn in the
# engine's mane inks as the skeleton's lion is, instead of the fur's deepest
# shade, which beside the outline read as a black blot.
DARK_IS_MANE = {"lion"}

# Which frames of a clip to use, (first, last) inclusive, last None for the
# end; a clip not listed uses all. Custom clips start with the standing pose
# PixelLab keeps as frame 0, which is not part of a loop; a lying-down clip
# is cut to the frames lying down. Set after looking at each clip.
FRAMES = {
    "wolf": {"graze": (1, None), "bite": (1, None), "sleep": (5, None)},
    "goat": {"bite": (1, None), "sleep": (5, None)},
    # the attack's last three frames carry a cyan swirl stuck to the head
    "otter": {"bite": (1, None), "attack": (0, 5), "sleep": (4, None)},
    # the bite's last two frames hold a box-like object on the ground
    "elephant": {"bite": (1, 2), "sleep": (6, None)},
    "armadillo": {"bite": (1, None), "sleep": (5, None)},
    "fox": {"graze": (1, None), "bite": (1, None), "sleep": (4, None)},
    "lion": {"bite": (1, None), "sleep": (6, None)},
    "tiger": {"bite": (1, None), "sleep": (6, None)},
    # the bite's frame 2 holds a white object at the mouth
    "beaver": {"bite": (3, None), "sleep": (5, None)},
    # the rest's frame 0 has a leaf at the mouth; the attack's last frame is smeared
    "hare": {"idle": (1, None), "bite": (1, None), "attack": (1, 7), "sleep": (6, None)},
    "lemur": {"bite": (1, None), "sleep": (5, None)},
    "fennec": {"graze": (1, None), "bite": (1, None), "sleep": (4, None)},
    "hippo": {"idle": (0, 0), "bite": (1, None), "sleep": (4, None)},
    "rhino": {"idle": (0, 0), "bite": (1, None), "sleep": (5, None)},
    "gazelle": {"bite": (1, None), "sleep": (5, None)},
    "deer": {"bite": (1, None), "sleep": (6, None)},
    "zebra": {"bite": (1, None), "sleep": (6, None)},
    # The sea's bodies: every clip a custom one started from the same side
    # picture, so loops leave out that frame 0; a sleep is a drift, all of it.
    "manatee": {"walk": (1, None), "run": (1, None), "graze": (1, None),
                "bite": (1, None), "sleep": (1, None)},
    # the graze's frames 1 to 3 hold a cyan blob of food at the mouth
    "shark": {"walk": (1, None), "run": (1, None), "graze": (4, None),
              "bite": (1, None), "sleep": (1, None)},
    "dolphin": {"walk": (1, None), "run": (1, None), "graze": (1, None),
                "bite": (1, None), "sleep": (1, None)},
    # the attack's last three frames turn the head pale and twisted
    "sea_turtle": {"walk": (1, None), "run": (1, None), "graze": (1, None),
                   "bite": (1, None), "attack": (0, 5), "sleep": (1, None)},
    # The air's bodies. On the ground, loops leave out the side picture's
    # frame 0 as for the sea, and the sleep is cut to the head tucked in.
    # Up in the air (<species>_air) every clip starts and, for the beats,
    # ends on the flying picture (PixelLab's end frame), so a beat leaves out
    # frame 0, which its last frame repeats; the glide keeps only the first
    # three frames, wings up: PixelLab beat the wings in every glide it drew.
    **{bird: {"walk": (1, None), "run": (1, None), "graze": (1, None),
              "bite": (1, None), "sleep": (4, None)}
       for bird in ("eagle", "vulture", "parrot", "owl")},
    **{bird + "_air": {"idle": (0, 2), "walk": (1, None), "run": (1, None)}
       for bird in ("eagle", "vulture", "parrot", "owl")},
    # the parrot's glide folds its wings down from frame 2
    "parrot_air": {"idle": (0, 1), "walk": (1, None), "run": (1, None)},
}
# The north- and south-facing clips (--facings; the engaging-animals plan,
# step 1): <species>_north/<clip>/ and <species>_south/<clip>/, a flyer's up
# in the air <species>_air_north/ and <species>_air_south/. Template clips
# (walk, run, idle) are loops from frame 0; custom ones start from the
# character's own rotation, which a loop or a held stance leaves out as the
# side clips do. A clip not made for a facing keeps the side view (art.c).
FACING_FRAMES = {"graze": (1, None), "bite": (1, None), "stance": (3, None)}
# A facing clip drawn from another's frames: the armadillo has no run of its
# own on any side (its side run came out broken).
FACING_FROM = {"armadillo": {"run": "walk"}}
# The sea's and the air's facing clips are custom ones from a rotated side
# picture, as their side clips are: a walk or a run leaves out that frame 0.
FACING_CUSTOM = {"walk": (1, None), "run": (1, None)}
CUSTOM_FACINGS = {"shark", "dolphin", "sea_turtle", "manatee",
                  "eagle", "vulture", "parrot", "owl"}
FACINGS = ["north", "south"]
# The fight's clips (--fight) start from the side picture too. The stance is
# held between hits, so it keeps only its last two frames, the body lowered;
# the hurt and the fall play once from the standing pose, all of them.
for _name in SPECIES:
    FRAMES.setdefault(_name, {})["stance"] = (3, None)


def lum(rgb):
    return (rgb[0] + rgb[1] + rgb[2]) / 3.0


def body_only(im):
    """The frame with everything but its largest group of touching pixels
    (corners count as touching) made transparent: a dream bubble or a loose
    dot of dust is not part of the body."""
    w, h = im.size
    alpha = im.getchannel("A").tobytes()
    seen = bytearray(w * h)
    best = []
    for start in range(w * h):
        if alpha[start] < 128 or seen[start]:
            continue
        group, todo = [], [start]
        seen[start] = 1
        while todo:
            i = todo.pop()
            group.append(i)
            x, y = i % w, i // w
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    nx, ny = x + dx, y + dy
                    j = ny * w + nx
                    if 0 <= nx < w and 0 <= ny < h and not seen[j] and alpha[j] >= 128:
                        seen[j] = 1
                        todo.append(j)
        if len(group) > len(best):
            best = group
    keep = set(best)
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    for i in keep:
        out.putpixel((i % w, i // w), im.getpixel((i % w, i // w)))
    return out


def no_green(im):
    """The frame with clearly green pixels made transparent: grass a custom
    graze drew at the mouth (the fennec's). Not used on GREEN_IS_FUR."""
    out = im.copy()
    w, h = im.size
    for y in range(h):
        for x in range(w):
            r, g, b, a = im.getpixel((x, y))
            if a >= 128 and g > r + 30 and g > b + 20:
                out.putpixel((x, y), (0, 0, 0, 0))
    return out


def raw_canvas(path):
    """The frame as drawn, on the canvas, nothing removed."""
    im = Image.open(path).convert("RGBA")
    big = Image.new("RGBA", (CANVAS, CANVAS), (0, 0, 0, 0))
    big.alpha_composite(im, ((CANVAS - im.width) // 2, (CANVAS - im.height) // 2))
    return big


def on_canvas(path, green=False):
    im = Image.open(path).convert("RGBA")
    if not green:  # green is fur on a green species (GREEN_IS_FUR)
        im = no_green(im)
    big = Image.new("RGBA", (CANVAS, CANVAS), (0, 0, 0, 0))
    big.alpha_composite(im, ((CANVAS - im.width) // 2, (CANVAS - im.height) // 2))
    return body_only(big)


def pixels(im):
    """Every pixel as (r, g, b, a), row by row."""
    raw = im.tobytes()
    return [tuple(raw[i:i + 4]) for i in range(0, len(raw), 4)]


def body_level(im, shell=False):
    """The most common lightness of the fur: the body's base shade. With
    shell, brown pixels are left out: the turtle's shell covers more of it
    than its skin, and the skin is what the family colour tints."""
    counts = {}
    for (r, g, b, a) in pixels(im):
        if shell and r > g + 8:
            continue
        if a >= 128 and lum((r, g, b)) >= 40:
            key = int(lum((r, g, b)))
            counts[key] = counts.get(key, 0) + 1
    return max(counts, key=counts.get)


def reddish(r, g, b):
    return r > g + 40 and r > b + 25


def red_body(im, m):
    """Whether the fur itself is reddish (the armadillo is): then red pixels
    are fur, not a mouth or a horn."""
    near = [(r, g, b) for (r, g, b, a) in pixels(im) if a >= 128 and abs(lum((r, g, b)) - m) <= 10]
    if not near:
        return False
    return reddish(*[sum(c[i] for c in near) / len(near) for i in range(3)])


def ink_of(px, m, red_is_horn=False, red_fur=False, mane=False, shell=False,
           yellow_horn=False):
    r, g, b, a = px
    if a < 128:
        return NONE
    v = lum((r, g, b))
    # a bird's yellow beak, legs or eye: strong yellow to orange, well above
    # blue (the owl's tan feathers are not)
    if yellow_horn and r > 150 and g > 90 and r > b + 90 and g > b + 50:
        return HORN0 + min(4, int(v / 40))
    # brown (red above green) and not outline-dark: four shades by lightness,
    # 40 to 160 covering the turtle's dark plates to its tan seams
    if shell and v >= 40 and r > g + 8:
        return SHELL1 + min(3, int((v - 40) / 30))
    if mane and 40 <= v < m - 60:
        return MANE0 + min(4, int((v - 40) * 5 / (m - 100)))
    if reddish(r, g, b) and not red_fur:
        if red_is_horn:
            return HORN0 + min(4, int(v / 40))
        return MOUTH
    if v < 40:
        return OUTLINE
    # Wide bands: PixelLab's fur is often mottled (the elephant's skin, the
    # otter's coat), and narrow ones turned that texture into speckles of
    # light and shadow. Only real shading leaves the base.
    if v > m + 50:
        return BELLY
    if v < m - 25:
        return DEEP
    if v < m - 10:
        return SHADOW
    if v <= m + 10:
        return BASE
    if v <= m + 30:
        return LIGHT
    return HIGH


def smooth(inks, w, h):
    """Lone shadow or light pixels inside base fur become base. Decided on a
    copy, so the order the pixels are visited in cannot matter."""
    before = list(inks)
    for y in range(1, h - 1):
        for x in range(1, w - 1):
            if before[y * w + x] not in (SHADOW, LIGHT):
                continue
            around = [before[y * w + x - 1], before[y * w + x + 1],
                      before[(y - 1) * w + x], before[(y + 1) * w + x]]
            if around.count(BASE) >= 3:
                inks[y * w + x] = BASE


def one_mane(inks, w, h):
    """Keeps only the largest patch of touching mane pixels: dark shadow on a
    leg or the belly can fall in the mane's band too, and specks of mane
    there go back to the fur's deepest shade."""
    seen, best = set(), []
    for start in range(w * h):
        if start in seen or not MANE0 <= inks[start] < MANE0 + 5:
            continue
        group, todo = [], [start]
        seen.add(start)
        while todo:
            i = todo.pop()
            group.append(i)
            x, y = i % w, i // w
            for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                j = ny * w + nx
                if 0 <= nx < w and 0 <= ny < h and j not in seen and MANE0 <= inks[j] < MANE0 + 5:
                    seen.add(j)
                    todo.append(j)
        if len(group) > len(best):
            best = group
    keep = set(best)
    for i in range(w * h):
        if MANE0 <= inks[i] < MANE0 + 5 and i not in keep:
            inks[i] = DEEP


def lone_dark(inks, w, h, x, y):
    """Whether (x, y) is outline-dark with fur all round it (one pixel, or
    two side by side): an eye, not an edge."""
    def at(px, py):
        return inks[py * w + px] if 0 <= px < w and 0 <= py < h else NONE
    if at(x, y) != OUTLINE:
        return None
    group = [(x, y)] + ([(x - 1, y)] if at(x - 1, y) == OUTLINE else [])
    ring = set()
    for gx, gy in group:
        for nx, ny in ((gx - 1, gy), (gx + 1, gy), (gx, gy - 1), (gx, gy + 1)):
            if (nx, ny) not in group:
                ring.add(at(nx, ny))
    return group if ring and all(v not in (NONE, OUTLINE) for v in ring) else None


def find_eye(inks, w, h, skip=0):
    """The standing frame's eye: the first lone dark pixel group in the front
    third and top half of the body. Returns its pixel, or None."""
    for y in range(skip, h // 2):
        for x in range(w - 1, w - 1 - w // 3, -1):
            group = lone_dark(inks, w, h, x, y)
            if group:
                return min(gx for gx, _ in group), y
    return None


def nose(inks, w, h):
    """The nose tip: the frontmost inked pixel above the feet (the last four
    rows), the highest one when several are as far forward."""
    for x in range(w - 1, -1, -1):
        for y in range(h - 4):
            if inks[y * w + x] != NONE:
                return x, y
    return w - 1, 0


def place_eye(inks, w, h, offset):
    """The eye at offset from this frame's nose. Any lone dark pixel within
    two of it becomes the base shade, since the game draws its own eye there
    (and blinks it). (-1, -1) when the place is not on the fur."""
    if offset is None:
        return -1, -1
    nx, ny = nose(inks, w, h)

    def fur(x, y):
        return 0 <= x < w and 0 <= y < h and inks[y * w + x] not in (NONE, OUTLINE)
    ex, ey = nx + offset[0], ny + offset[1]
    if not fur(ex, ey) and lone_dark(inks, w, h, ex, ey) is None:
        near = [(ex + dx, ey + dy) for dy in (0, -1, 1) for dx in (0, -1, 1)
                if fur(ex + dx, ey + dy)]
        if not near:
            return -1, -1
        ex, ey = near[0]
    for y in range(ey - 2, ey + 3):
        for x in range(ex - 2, ex + 3):
            group = lone_dark(inks, w, h, x, y) if 0 <= x < w and 0 <= y < h else None
            for gx, gy in group or []:
                inks[gy * w + gx] = BASE
    return ex, ey


# ---- Layers: parts PixelLab painted into the frames, or made from them ----

# The parts made from each species' own frames (gen_parts.py) instead of
# painted by PixelLab: no credits spent, and a generated part takes the place
# of a painted one. Every species gets a shell unless its frames are its
# armour, and a horn where gen_parts.HORN places one (not the rhino or the
# elephant, whose frames are their weapon).
GENERATED = {}
for _name, (_, _covers) in SPECIES.items():
    _parts = []
    if "ART_COVERS_ARMOUR" not in _covers:
        _parts.append("armour")
    if "ART_COVERS_WEAPON" not in _covers and _name in gen_parts.HORN:
        _parts.append("weapon")
    GENERATED[_name] = tuple(_parts)

PART_SLOTS = [("armour", "ART_PART_ARMOUR"), ("swim", "ART_PART_SWIM"),
              ("weapon", "ART_PART_WEAPON")]
SIZE_SLOTS = [("medium", "ART_SIZE_MEDIUM"), ("full", "ART_SIZE_FULL")]
CHANGED = 48   # a painted pixel this far from the base's colour (channel sum) is new
NEAR = 3       # changed pixels this close to the part's main group belong to it


def changed_pixels(base, painted):
    """Where painted differs from base: inked where the base was empty, or a
    clearly different colour. Both are 128 x 128 canvases."""
    w, h = base.size
    b, p = base.tobytes(), painted.tobytes()
    out = set()
    for i in range(w * h):
        pa = p[4 * i + 3]
        if pa < 128:
            continue
        if b[4 * i + 3] < 128 or sum(abs(p[4 * i + k] - b[4 * i + k]) for k in range(3)) > CHANGED:
            out.add((i % w, i // w))
    return out


def part_group(points):
    """The part's pixels among the changed ones: the largest group of touching
    ones (corners count) and any within NEAR of it. Returns (kept, far): the
    rest are body pixels PixelLab changed away from the part."""
    seen, best = set(), []
    for start in points:
        if start in seen:
            continue
        group, todo = [], [start]
        seen.add(start)
        while todo:
            x, y = todo.pop()
            group.append((x, y))
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    q = (x + dx, y + dy)
                    if q in points and q not in seen:
                        seen.add(q)
                        todo.append(q)
        if len(group) > len(best):
            best = group
    core = set(best)
    kept = set(core)
    for (x, y) in points:
        if (x, y) in core:
            continue
        if any((x + dx, y + dy) in core for dy in range(-NEAR, NEAR + 1)
               for dx in range(-NEAR, NEAR + 1)):
            kept.add((x, y))
    return kept, len(points) - len(kept)


FUR_SHADES = [DEEP, SHADOW, BASE, LIGHT, HIGH]


def part_ink(part, rgb, lo, hi, fur_level):
    """A layer pixel's ink. Armour in the fur's five shades by its own
    lightness across the part's range (lo..hi): the family's colour stays
    (the fixed shell colours turned a purple otter tan) and the bands between
    plates stay darker lines, as on the armadillo's frames. A horn in the
    five horn shades the same way. A fin in fur shades against the clip's
    fur. Outline-dark pixels are the outline."""
    v = lum(rgb)
    if v < 40:
        return OUTLINE
    if part == "swim":
        return ink_of(rgb + (255,), fur_level)
    t = 0.0 if hi <= lo else (v - lo) / (hi - lo)
    if part == "armour":
        return FUR_SHADES[min(4, int(t * 5))]
    return HORN0 + min(4, int(t * 5))


def layer_clips(w, root, name, anchor_x, anchor_y, levels):
    """Writes every painted layer of species name and returns
    {(part, size): C name of its clips} for the ones found. levels gives each
    action's fur level, for fins."""
    found = {}
    for part, _ in PART_SLOTS:
        for size, _ in SIZE_SLOTS:
            top = os.path.join(root, name, "parts", "%s-%s" % (part, size))
            if not os.path.isdir(top) or part in GENERATED.get(name, ()):
                continue
            # pass 1: each frame's part pixels, and the part's lightness range
            per_action = []
            all_v = []
            for action, clip in ACTIONS:
                source = CLIP_FROM.get(name, {}).get(clip, clip)
                span = FRAMES.get(name, {}).get(clip)
                base_dir = os.path.join(root, name, source)
                names = sorted((n for n in os.listdir(base_dir) if n.endswith(".png")),
                               key=lambda n: int(n.split(".")[0]))
                if span is not None:
                    names = names[span[0]:None if span[1] is None else span[1] + 1]
                frames = []
                for n in names:
                    ppath = os.path.join(top, source, n)
                    if not os.path.isfile(ppath):
                        sys.exit("%s: no painted frame %s" % (top, os.path.join(source, n)))
                    # Compared as drawn, both without grass: the base's
                    # dust and loose dots are in the painted frame too, so
                    # only what PixelLab added or changed differs.
                    base = no_green(raw_canvas(os.path.join(base_dir, n)))
                    painted = no_green(Image.open(ppath).convert("RGBA"))
                    kept, far = part_group(changed_pixels(base, painted))
                    if far:
                        print("%s %s-%s %s/%s: %d body pixels changed far from the part"
                              % (name, part, size, source, n, far), file=sys.stderr)
                    px = {q: painted.getpixel(q)[:3] for q in kept}
                    all_v.extend(lum(c) for c in px.values() if lum(c) >= 40)
                    frames.append(px)
                per_action.append((action, clip, frames))
            # A frame whose part is far bigger than the part's usual size is
            # most likely one where PixelLab recoloured the whole animal:
            # one big group, so the far-pixel count cannot catch it.
            sizes = sorted(len(px) for _, _, frames in per_action for px in frames)
            middle = sizes[len(sizes) // 2] if sizes else 0
            for _, clip, frames in per_action:
                for i, px in enumerate(frames):
                    if middle and len(px) > 2.5 * middle:
                        print("%s %s-%s %s frame %d: %d part pixels, the usual is %d"
                              " (recoloured?)" % (name, part, size, clip, i, len(px), middle),
                              file=sys.stderr)
            lo = min(all_v) if all_v else 0.0
            hi = max(all_v) if all_v else 0.0
            # pass 2: inks, then each frame written cut to its own box
            cname = "%s_%s_%s" % (name, part, size)
            inked = []
            for (action, clip, frames), level in zip(per_action, levels):
                inked.append((action, clip, [{q: part_ink(part, rgb, lo, hi, level)
                                              for q, rgb in px.items()} for px in frames]))
            write_layer(w, cname, inked, anchor_x, anchor_y)
            found[(part, size)] = "%s_clips" % cname
    return found


def write_layer(w, cname, actions, anchor_x, anchor_y):
    """Writes one part's layer clips: actions is [(ACTION_ value, clip name,
    [{(x, y): ink} per frame, on the canvas])]. Each frame is cut to its own
    box with the base anchor in its pixels; a frame with no part pixels gets
    one empty pixel, since every frame needs a size."""
    for action, clip, frames in actions:
        rows = []
        for i, px in enumerate(frames):
            if px:
                bx0 = min(x for x, _ in px)
                by0 = min(y for _, y in px)
                fw = max(x for x, _ in px) - bx0 + 1
                fh = max(y for _, y in px) - by0 + 1
            else:  # the part is hidden in this frame: one empty pixel
                bx0, by0, fw, fh = int(anchor_x), anchor_y, 1, 1
            inks = [NONE] * (fw * fh)
            for (x, y), ink in px.items():
                inks[(y - by0) * fw + (x - bx0)] = ink
            fname = "%s_%s_%d" % (cname, clip, i)
            w("static const uint8_t %s_ink[%d] = {" % (fname, fw * fh))
            for row in range(fh):
                w("    " + ",".join(str(v) for v in inks[row * fw:(row + 1) * fw]) + ",")
            w("};")
            rows.append((fname, fw, fh, int(anchor_x - bx0), anchor_y - by0))
        w("static const ArtFrame %s_%s_frames[%d] = {" % (cname, clip, len(rows)))
        for fname, fw, fh, ax, ay in rows:
            w("    {%d, %d, %d, %d, -1, -1, %s_ink}," % (fw, fh, ax, ay, fname))
        w("};")
    w("static const ArtClip %s_clips[ACTION_COUNT] = {" % cname)
    for action, clip, frames in actions:
        w("    [%s] = {%d, %s_%s_frames}," % (action, len(frames), cname, clip))
    w("};")


def generated_parts(inks, fw, fh, bx0, by0, name, stand):
    """The parts gen_parts.py makes for this frame, {(part, size): {(x, y):
    ink}} on the canvas (the frame's box starts at bx0, by0), both sizes.
    stand is the standing frame's (horn place, head template, trunk place)."""
    place, template, trunk = stand
    head = gen_parts.find_head(template, inks, fw, fh)  # once for every part
    out = {}
    for part in GENERATED.get(name, ()):
        for size in gen_parts.SIZES:
            if part == "armour":
                px = gen_parts.shell(inks, fw, fh, trunk, head[1], size)
            else:
                px = gen_parts.horn(inks, fw, fh, place, template, head, size)
            out[(part, size)] = {(x + bx0, y + by0): ink for (x, y), ink in px.items()}
    return out


# The back and front clips that get generated layers (gen_parts.facing_shell
# and facing_horn, 2026-12-17): the standing and travelling ones, where the
# head is at the top, by the rule on the frame alone; and since 2026-12-18
# the ones with the head lowered (FACING_FOLLOW_CLIPS), the trunk and head
# followed from the clip's start picture (gen_parts.facing_follow). The fight's
# stance and hurt need none: a body showing a part is drawn with its rest
# for them (art_action).
FACING_LAYER_CLIPS = {"idle", "walk", "run"}
FACING_FOLLOW_CLIPS = {"graze", "bite", "attack"}


def facing_parts(inks, fw, fh, bx0, by0, name, way):
    """The parts gen_parts.py makes for this back (way "north") or front
    ("south") frame, {(part, size): {(x, y): ink}} on the canvas, both sizes."""
    out = {}
    for part in GENERATED.get(name, ()):
        for size in gen_parts.SIZES:
            if part == "armour":
                px = gen_parts.facing_shell(inks, fw, fh, name, way, size)
            else:
                px = gen_parts.facing_horn(inks, fw, fh, name, way, size)
            out[(part, size)] = {(x + bx0, y + by0): ink for (x, y), ink in px.items()}
    return out


def facing_parts_follow(inks, fw, fh, bx0, by0, name, way, ref):
    """facing_parts for a frame with the head lowered (FACING_FOLLOW_CLIPS):
    the trunk's rows and the head where facing_follow finds the standing
    frame's in this one. ref is the clip's start picture: (inks, w, h, bx0, by0)."""
    rinks, rw, rh, rx0, ry0 = ref
    rows, trunk_x, head = gen_parts.facing_follow(rinks, rw, rh, inks, fw, fh,
                                                  rx0 - bx0, ry0 - by0, name, way)
    out = {}
    for part in GENERATED.get(name, ()):
        for size in gen_parts.SIZES:
            if part == "armour":
                px = gen_parts.facing_shell(inks, fw, fh, name, way, size, rows, trunk_x)
            else:
                px = gen_parts.facing_horn(inks, fw, fh, name, way, size, head)
            out[(part, size)] = {(x + bx0, y + by0): ink for (x, y), ink in px.items()}
    return out


def layer_table(found):
    """The ArtSet's layer initializer, by ART_PART_ and ART_SIZE_ slot."""
    parts = []
    for part, _ in PART_SLOTS:
        sizes = [found.get((part, size), "NULL") for size, _ in SIZE_SLOTS]
        parts.append("{%s}" % ", ".join(sizes))
    return "{%s}" % ", ".join(parts)


def frames_of(folder, span, green=False):
    names = sorted((n for n in os.listdir(folder) if n.endswith(".png")),
                   key=lambda n: int(n.split(".")[0]))
    if span is not None:
        first, last = span
        names = names[first:None if last is None else last + 1]
    return [on_canvas(os.path.join(folder, n), green) for n in names]


def write_clips(w, folder, name, cname, spans, sources, anchor_x, anchor_y, offset, made,
                stand, fight=None, way=None):
    """Writes the frames of every clip found in folder (one folder per clip),
    named after cname, and returns ([(ACTION_ value, C name or None, frame
    count)], each clip's fur level). name is the species, for its colour
    rules; spans and sources its FRAMES and CLIP_FROM entries; the anchor and
    the eye's offset from the nose come from the standing frame. made, when
    not empty, collects the generated parts' layers, by (part, size). fight,
    when given, is the folder holding this set's fight clips; their fur
    levels are not returned, as no painted layer is cut from them. way, when
    given ("north" or "south"), says the clips are seen from behind or the
    front: made then collects facing_parts' layers, for FACING_LAYER_CLIPS,
    and facing_parts_follow's for FACING_FOLLOW_CLIPS."""
    clips = []
    levels = []
    rest_fur = None  # the idle's (fur level, red fur), once read: it comes first
    todo = [(action, clip, os.path.join(folder, sources.get(clip, clip)), made)
            for action, clip in ACTIONS]
    if fight is not None:
        todo += [(action, clip, os.path.join(fight, clip), {})
                 for action, clip in FIGHT_ACTIONS]
    for action, clip, path, made in todo:
        span = spans.get(clip)
        ground = (action, clip) in ACTIONS
        if not os.path.isdir(path):
            clips.append((action, None))
            if ground:
                levels.append(0)
            continue
        frames = frames_of(path, span, name in GREEN_IS_FUR)
        # The fur's shade measured on the clip itself: PixelLab's colours
        # drift a little from clip to clip, and each clip's main fur
        # colour should be the family's base all the same.
        cm = SKIN_LEVEL.get(name) or body_level(frames[0], name in BROWN_IS_SHELL)
        horn = name in RED_IS_HORN
        red_fur = red_body(frames[0], cm) or name in RED_IS_FUR
        if (way is not None and rest_fur is not None and rest_fur[1] and
                (not red_fur or abs(cm - rest_fur[0]) > FUR_LEVEL_DRIFT)):
            # Seen from behind or the front, a red-brown animal (the fox,
            # the deer) can show more of its pale chest or rump than of its
            # fur in a clip's first frame: the level found is the pale one,
            # and the fur, not near it, reads as a mouth's red or a shade far
            # off. Such a clip takes the fur level its rest seen the same
            # way found
            # (2026-12-18: the fox's new front graze and attack, the deer's
            # back bite and front run).
            cm, red_fur = rest_fur
        if ground:
            levels.append(cm)
        if clip == "idle":
            rest_fur = (cm, red_fur)
        fnames = []

        def inks_of(im):
            """The frame's inks in its box, the fur's shades as the clip's."""
            bx0, by0, bx1, by1 = im.getbbox()
            fw, fh = bx1 - bx0, by1 - by0
            inks = [ink_of(im.getpixel((x, y)), cm, horn, red_fur, name in DARK_IS_MANE,
                           name in BROWN_IS_SHELL, name in YELLOW_IS_HORN)
                    for y in range(by0, by1) for x in range(bx0, bx1)]
            one_mane(inks, fw, fh)
            if name in SMOOTH:
                smooth(inks, fw, fh)
            return inks, fw, fh, bx0, by0

        # A clip with the head lowered seen from behind or the front follows
        # its own start picture (its 0.png, the character's standing
        # rotation, kept on disk even where FACING_FRAMES leaves it out of
        # the game), so the rule fits the body that clip was drawn from.
        ref = None
        if made and way is not None and clip in FACING_FOLLOW_CLIPS:
            ref = inks_of(frames_of(path, (0, 0), name in GREEN_IS_FUR)[0])
        # The game's eye for every frame of the clip or for none: an eye
        # that comes and goes would blink on its own.
        placed = []
        for im in frames:
            inks, fw, fh, bx0, by0 = inks_of(im)
            plain = list(inks)
            ex, ey = place_eye(inks, fw, fh, offset)
            placed.append((inks, plain, ex, ey))
        eyes = all(ex >= 0 for _, _, ex, _ in placed)
        for i, im in enumerate(frames):
            bx0, by0, bx1, by1 = im.getbbox()
            fw, fh = bx1 - bx0, by1 - by0
            inks, plain, ex, ey = placed[i]
            if not eyes:
                inks, ex, ey = plain, -1, -1
            follow = ref is not None
            if made and way is not None and clip not in FACING_LAYER_CLIPS and not follow:
                pass
            elif made:
                if way is None:
                    parts = generated_parts(plain, fw, fh, bx0, by0, name, stand)
                elif follow:
                    parts = facing_parts_follow(plain, fw, fh, bx0, by0, name, way, ref)
                else:
                    parts = facing_parts(plain, fw, fh, bx0, by0, name, way)
                for key, px in parts.items():
                    if i == 0:
                        made[key].append((action, clip, []))
                    made[key][-1][2].append(px)
            fname = "%s_%s_%d" % (cname, clip, i)
            w("static const uint8_t %s_ink[%d] = {" % (fname, fw * fh))
            for row in range(fh):
                w("    " + ",".join(str(v) for v in inks[row * fw:(row + 1) * fw]) + ",")
            w("};")
            # the anchor in the frame's pixels, rounded down: the middle
            # of an even width falls between two pixels
            fnames.append((fname, fw, fh, int(anchor_x - bx0), anchor_y - by0, ex, ey))
        w("static const ArtFrame %s_%s_frames[%d] = {" % (cname, clip, len(fnames)))
        for fname, fw, fh, ax, ay, ex, ey in fnames:
            w("    {%d, %d, %d, %d, %d, %d, %s_ink}," % (fw, fh, ax, ay, ex, ey, fname))
        w("};")
        clips.append((action, "%s_%s" % (cname, clip), len(fnames)))
    return clips, levels


def write_clip_table(w, cname, clips):
    w("static const ArtClip %s_clips[ACTION_COUNT] = {" % cname)
    for c in clips:
        if c[1] is None:
            w("    [%s] = {0, NULL}," % c[0])
        else:
            w("    [%s] = {%d, %s_frames}," % (c[0], c[2], c[1]))
    w("};")


# The sea's bodies, whose back and front sets stand on their lowest row.
SWIMMERS = {"shark", "dolphin", "sea_turtle", "manatee"}


def feet_row(im):
    """The canvas row a back or front standing picture's feet are on
    (ground.feet_row on its inked pixels)."""
    alpha = im.getchannel("A").load()
    mask = [[alpha[x, y] > 0 for x in range(im.width)] for y in range(im.height)]
    return ground.feet_row(mask)


def facing_tables(w, root, name, air):
    """Writes the north and south clips of species name (air "" on the ground,
    "_air" up in the air) found under root, and returns the ArtSet's
    initializers for them: ({north, south}, NULL where none was made, and
    the generated layers over them, {north, south} of layer_table's, only on
    the ground). Each facing has its own anchor, the middle of its first
    standing frame at its feet (ground.feet_row: a tail or a snout hanging
    below the feet is left out, so the view stands on the side view's
    ground), since a body seen from behind is narrower than from the side;
    no eye (the frames draw their own, or show the back of the head) and no
    painted layer."""
    tables = []
    layers = []
    for way in FACINGS:
        cname = "%s%s_%s" % (name, air, way)
        folder = None if root is None else os.path.join(root, cname)
        if folder is None or not os.path.isdir(folder):
            tables.append("NULL")
            layers.append(layer_table({}))
            continue
        first = next((c for c in ("idle", "walk", "run") if os.path.isdir(os.path.join(folder, c))),
                     None)
        if first is None:
            sys.exit("%s: no idle, walk or run to stand on" % folder)
        stand = frames_of(os.path.join(folder, first), (0, 0), name in GREEN_IS_FUR)[0]
        x0, y0, x1, y1 = stand.getbbox()
        # A swimmer has no feet: seen from the front a dolphin's flippers
        # stand out either side of its narrow body, which the feet rule would
        # take for a tail between two feet (2026-12-19). It keeps its lowest
        # row, as every set did before.
        feet = y1 - 1 if name in SWIMMERS else feet_row(stand)
        spans = dict(FACING_FRAMES, **FACING_CUSTOM) if name in CUSTOM_FACINGS else FACING_FRAMES
        if air:
            # the glide keeps its first three frames, wings up, as the side's
            spans = dict(spans, idle=(0, 2))
        made = {} if air else {(part, size): [] for part in GENERATED.get(name, ())
                               for size in gen_parts.SIZES}
        clips, _ = write_clips(w, folder, name, cname, spans, FACING_FROM.get(name, {}),
                               (x0 + x1) / 2.0, feet, None, made, None, folder, way)
        write_clip_table(w, cname, clips)
        tables.append("%s_clips" % cname)
        found = {}
        for (part, size), actions in made.items():
            if actions:
                lname = "%s_%s_%s" % (cname, part, size)
                write_layer(w, lname, actions, (x0 + x1) / 2.0, feet)
                found[(part, size)] = "%s_clips" % lname
        layers.append(layer_table(found))
    return "{%s}" % ", ".join(tables), "{%s}" % ", ".join(layers)


def main():
    ap = argparse.ArgumentParser(description="PixelLab frames to C art data")
    ap.add_argument("art_dir", nargs="+",
                    help="a folder per species, a folder per clip inside; several "
                         "folders go into one table (the pack's sea and air)")
    ap.add_argument("--out", help="the .c file to write (default: standard output)")
    ap.add_argument("--sets", default="ART_SETS",
                    help="the table's name; NAME_COUNT is its length (default ART_SETS)")
    ap.add_argument("--fight", help="a folder of fight clips, <species>/<clip>/ and "
                                    "<species>_air/<clip>/ (stance, hurt, fall)")
    ap.add_argument("--facings", help="a folder of north- and south-facing clips, "
                                      "<species>_north/<clip>/ and <species>_south/<clip>/")
    ap.add_argument("--species", help="only these species, comma separated: the pack "
                                      "takes a built-in species only with its fight clips")
    args = ap.parse_args()
    wanted = None if args.species is None else set(args.species.split(","))
    if wanted is not None and not wanted <= set(SPECIES):
        sys.exit("unknown species: %s" % ", ".join(sorted(wanted - set(SPECIES))))
    # species name -> the folder holding it, the first that does
    roots = {}
    for top in args.art_dir:
        for n in SPECIES:
            if wanted is not None and n not in wanted:
                continue
            if n not in roots and os.path.isdir(os.path.join(top, n)):
                roots[n] = top
    if args.facings is not None:
        for n in os.listdir(args.facings):
            base = re.sub(r"(_air)?_(north|south)$", "", n)
            if base not in SPECIES or (wanted is not None and base not in wanted):
                continue
            if base not in roots:
                sys.exit("%s: facing clips for %s, which no frame folder holds"
                         % (args.facings, n))
    if args.fight is not None:
        for n in os.listdir(args.fight):
            base = n[:-len("_air")] if n.endswith("_air") else n
            if base not in roots:
                sys.exit("%s: fight clips for %s, which no frame folder holds"
                         % (args.fight, n))
    table = args.sets
    out = []
    w = out.append
    w("/* Generated by tools/art/pixellab_to_c.py from PixelLab frames: do not edit.")
    w(" * Each frame's inks row by row, cut to its inked box; (ax, ay) is the anchor,")
    w(" * the standing pose's middle at its lowest row (from behind and the front at")
    w(" * its feet: a tail or snout hanging lower is left out), in the frame's own pixels;")
    w(" * (ex, ey) the eye, -1, -1 when none was found. */")
    w('#include "art.h"')
    w("")
    sets = []
    for name in sorted(roots):
        root = roots[name]
        folder = os.path.join(root, name)
        # the standing pose: the first rest frame used, from whichever clip
        # the rest is drawn from
        first = FRAMES.get(name, {}).get("idle", (0, None))[0]
        rest = CLIP_FROM.get(name, {}).get("idle", "idle")
        stand = on_canvas(os.path.join(folder, rest, "%d.png" % first), name in GREEN_IS_FUR)
        x0, y0, x1, y1 = stand.getbbox()
        anchor_x = (x0 + x1) / 2.0
        anchor_y = y1 - 1
        m = SKIN_LEVEL.get(name) or body_level(stand, name in BROWN_IS_SHELL)
        sx0, sy0, sx1, sy1 = stand.getbbox()
        sw, sh = sx1 - sx0, sy1 - sy0
        sinks = [ink_of(stand.getpixel((x, y)), m, name in RED_IS_HORN,
                        red_body(stand, m) or name in RED_IS_FUR,
                        name in DARK_IS_MANE, name in BROWN_IS_SHELL,
                        name in YELLOW_IS_HORN)
                 for y in range(sy0, sy1) for x in range(sx0, sx1)]
        eye = None if name in NO_EYE else find_eye(sinks, sw, sh, EAR_ROWS.get(name, 0))
        offset = None
        if eye is not None:
            nx, ny = nose(sinks, sw, sh)
            offset = (eye[0] - nx, eye[1] - ny)
        # the standing frame's head, found again in every frame for its horn
        place = gen_parts.horn_place(sinks, sw, sh, name)
        template = gen_parts.head_template(sinks, sw, sh, place)
        stand = (place, template, gen_parts.trunk_place(name, sw, template))
        # generated layers, by (part, size)
        made = {(part, size): [] for part in GENERATED.get(name, ())
                for size in gen_parts.SIZES}
        fight = None if args.fight is None else os.path.join(args.fight, name)
        clips, levels = write_clips(w, folder, name, name, FRAMES.get(name, {}),
                                    CLIP_FROM.get(name, {}), anchor_x, anchor_y, offset,
                                    made, stand,
                                    fight if fight and os.path.isdir(fight) else None)
        found = layer_clips(w, root, name, anchor_x, anchor_y, levels)
        for (part, size), actions in made.items():
            cname = "%s_%s_%s" % (name, part, size)
            write_layer(w, cname, actions, anchor_x, anchor_y)
            found[(part, size)] = "%s_clips" % cname
        write_clip_table(w, name, clips)
        # A flyer's clips up in the air, from <species>_air/: drawn around
        # the standing frame's anchor, as PixelLab's canvases share a centre;
        # an action with no folder there falls back to the ground's.
        aloft = "NULL"
        air = folder + "_air"
        if os.path.isdir(air):
            air_name = name + "_air"
            air_fight = None if args.fight is None else os.path.join(args.fight, air_name)
            air_clips, _ = write_clips(w, air, name, air_name, FRAMES.get(air_name, {}), {},
                                       anchor_x, anchor_y, offset, {}, stand,
                                       air_fight if air_fight and os.path.isdir(air_fight)
                                       else None)
            write_clip_table(w, air_name, air_clips)
            aloft = "%s_clips" % air_name
        facing, facing_layers = facing_tables(w, args.facings, name, "")
        aloft_facing, _ = facing_tables(w, args.facings, name, "_air")
        w("")
        value, covers = SPECIES[name]
        layers = layer_table(found)
        sets.append("    {%s, %s, %d, %d, %s_clips, %s, %s, %s, %s, %s}," % (
            value, covers, x1 - x0, y1 - y0, name, layers, aloft, facing, aloft_facing,
            facing_layers))
    if table != "ART_SETS":
        # The engine declares only the built-in table (art.h); a pack's table
        # is declared here, so the file compiles warning-free on its own.
        w("extern const ArtSet %s[];" % table)
        w("extern const int %s_COUNT;" % table)
    w("const ArtSet %s[] = {" % table)
    out.extend(sets)
    w("};")
    # ART_SETS' length is ART_SET_COUNT, named before the option existed
    count = "ART_SET_COUNT" if table == "ART_SETS" else table + "_COUNT"
    w("const int %s = (int)(sizeof %s / sizeof %s[0]);" % (count, table, table))
    text = "\n".join(out) + "\n"
    if args.out is None:
        sys.stdout.write(text)
    else:
        with open(args.out, "w") as f:
            f.write(text)


if __name__ == "__main__":
    main()
