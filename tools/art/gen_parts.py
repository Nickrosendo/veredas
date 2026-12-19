"""
Parts made from a frame's own pixels, with no PixelLab painting: a shell over
the back, a horn on the forehead. pixellab_to_c.py calls these for every
frame of a species listed in its GENERATED table and writes the results as
ordinary layers, so the game draws them like painted ones.

Both work on a frame's inks (skeleton.h's INK_ values, row by row, w * h)
and return the part's pixels as {(x, y): ink} in the same frame's pixels.
They may return pixels just outside the frame (a horn above the head, a
shell's raised edge): the caller cuts each layer to its own box.
"""
import math

# skeleton.h's inks
NONE, DEEP, SHADOW, BASE, LIGHT, HIGH, BELLY, OUTLINE = range(8)
HORN0 = 11  # five horn shades, dark to light


def body(inks, w, h, x, y):
    return 0 <= x < w and 0 <= y < h and inks[y * w + x] != NONE


def column_top(inks, w, h, x):
    """The highest body pixel in column x, or None."""
    for y in range(h):
        if inks[y * w + x] != NONE:
            return y
    return None


def column_run(inks, w, h, x, top):
    """How many body pixels follow one another down from top in column x:
    the trunk's thickness there, legs not counted once a gap opens."""
    n = 0
    while top + n < h and inks[(top + n) * w + x] != NONE:
        n += 1
    return n


# ---- Armour: a shell over the back ----

# Where the trunk is on each species' standing frame, as shares of its width
# from its back end (animals face east: the tail is on the left, the head on
# the right), set by hand after looking at each one. In other frames the
# trunk keeps its length in pixels and its distance behind the head, which
# is found in each frame (find_head): a share of each frame's own width
# slid onto the neck when the head went down or the tail swung out.
TRUNK = {
    "wolf": (0.30, 0.70), "otter": (0.25, 0.72), "fox": (0.35, 0.72),
    "fennec": (0.33, 0.62), "hare": (0.20, 0.62), "lemur": (0.25, 0.72),
    "lion": (0.22, 0.60), "tiger": (0.25, 0.70), "beaver": (0.30, 0.75),
    "hippo": (0.12, 0.60), "zebra": (0.15, 0.58), "goat": (0.12, 0.65),
    "gazelle": (0.15, 0.60), "deer": (0.12, 0.60),
}
BAND = 4         # a dark band line every this many columns
# Per size (the game's ART_SIZE_: a gene of 1 shows the full part, one from
# PART_FROM below it the medium one): the share of the trunk's thickness the
# shell covers, the pixels its middle stands above the back line, the share
# of the trunk's length it covers (centred), and the share of the horn's
# length.
SIZES = {
    "full": {"depth": 0.55, "raise": 1, "along": 1.0, "horn": 1.0},
    "medium": {"depth": 0.38, "raise": 0, "along": 0.75, "horn": 0.6},
}


def trunk_place(species, stand_w, template):
    """The trunk from the standing frame: (how far its front end is behind
    the head's middle, its length), in pixels."""
    lo, hi = TRUNK.get(species, (0.30, 0.70))
    x0, x1 = int(stand_w * lo), int(math.ceil(stand_w * hi))
    return template[0] - x1, x1 - x0


def shell(inks, w, h, trunk, head_x, size="full"):
    """A domed shell over the trunk, which ends trunk's distance behind the
    head's middle (head_x, this frame's) and runs back its length (a medium
    shell over the middle part of it): in each trunk column, from one pixel
    over the back (more in the middle, so the outline changes; none for a
    medium shell) down a share of the trunk's thickness. Its top row is the outline, then a light rim;
    a dark line every BAND columns splits it into plates; its lower edge is
    the outline again, so it stands apart from the fur under it. The inks
    are the fur's own shades, so the family's colour stays."""
    sz = SIZES[size]
    gap, length = trunk
    cut = int(round(length * (1.0 - sz["along"]) / 2))
    x1 = min(w, head_x - gap - cut)
    x0 = max(0, head_x - gap - length + cut)
    out = {}
    span = max(1, x1 - x0 - 1)
    for x in range(x0, x1):
        top = column_top(inks, w, h, x)
        if top is None:
            continue
        run = column_run(inks, w, h, x, top)
        # a dome: tallest in the middle of the trunk, nothing at its ends
        t = (x - x0) / span
        dome = math.sin(math.pi * t)
        lift = int(round(sz["raise"] * dome + 0.4)) if sz["raise"] else 0
        depth = max(2, int(round(run * sz["depth"] * (0.6 + 0.4 * dome))))
        first, last = top - lift, top + depth - 1
        band = (x - x0) % BAND == 0 and 0 < x - x0 < x1 - x0 - 1
        for y in range(first, last + 1):
            if y == first or y == last:
                ink = OUTLINE
            elif band:
                ink = DEEP
            elif y == first + 1:
                ink = LIGHT
            else:
                ink = SHADOW
            out[(x, y)] = ink
    # the ends: an outline column closes the shell at both sides
    for x in (x0 - 1, x1):
        top = column_top(inks, w, h, x) if 0 <= x < w else None
        if top is not None:
            out[(x, top)] = OUTLINE
    return out


# ---- Weapon: a horn on the forehead (its shape; where it goes is below) ----

HORN_LEN = 6     # pixels from base to tip, standing body
HORN_ANGLE = -45  # the horn's direction on a standing body, in degrees (0 east,
                 # -90 straight up): up and forward, like a rhino's
ANGLE_STEP = 22.5  # the horn's direction is rounded to this, so it does not jitter


def nose(inks, w, h):
    """The nose tip: the frontmost body pixel above the feet (the last four
    rows), the highest one when several are as far forward. The same rule as
    pixellab_to_c.nose."""
    for x in range(w - 1, -1, -1):
        for y in range(h - 4):
            if inks[y * w + x] != NONE:
                return x, y
    return w - 1, 0


# ---- Finding the head in any frame ----

MATCH_R = 6      # the head's picture: the standing frame's pixels this close to
                 # the head's middle, body and empty alike (the outline matters)
REFINE = 8       # coarse places looked at closely
FRONT_PULL = 2.0  # points lost per pixel the head's middle strays from its
                  # standing distance behind the front edge
FRONT_FREE = 3.0  # pixels it may stray for free
TURNS = range(-45, 106, 15)  # head turns tried, in degrees (positive is down,
                 # as y grows downwards): from raised to grazing


def shade(ink):
    """An ink's kind for matching: 0 empty, 1 dark, 2 middle, 3 light, 4
    anything else (mouth, horn, mane). PixelLab's head keeps its light muzzle
    and dark eye and outline from frame to frame, so these say more than the
    outline alone."""
    if ink == NONE:
        return 0
    if ink in (DEEP, OUTLINE):
        return 1
    if ink in (SHADOW, BASE):
        return 2
    if ink in (LIGHT, HIGH, BELLY):
        return 3
    return 4


def head_template(inks, w, h, place):
    """The standing frame's head: its middle, halfway between the nose and
    the horn's base, every pixel within MATCH_R of it as (dx, dy, kind), and
    how far the middle is behind the frame's front edge."""
    nx, ny = nose(inks, w, h)
    if place is None:
        cx, cy = nx - 3, ny
    else:
        cx, cy = (nx + place[0]) // 2, (ny + place[1]) // 2

    def kind(x, y):
        return shade(inks[y * w + x]) if 0 <= x < w and 0 <= y < h else 0
    pts = [(dx, dy, kind(cx + dx, cy + dy))
           for dy in range(-MATCH_R, MATCH_R + 1) for dx in range(-MATCH_R, MATCH_R + 1)
           if dx * dx + dy * dy <= MATCH_R * MATCH_R]
    return cx, cy, pts, (w - 1) - cx


def turned(pts, degrees):
    """The template's offsets turned by degrees, rounded to whole pixels."""
    a = math.radians(degrees)
    c, s = math.cos(a), math.sin(a)
    return [(int(round(dx * c - dy * s)), int(round(dx * s + dy * c)), k) for dx, dy, k in pts]


def find_head(template, inks, w, h):
    """Where the standing frame's head is in this frame: (turn in degrees, x,
    y of its middle). Each template pixel scores 1 where the frame has the
    same kind there (empty on empty too), -1 where one is body and the other
    empty, 0 for two different body kinds; the place and turn with the best
    sum, less a cost for straying from the front (FRONT_PULL), win. Only the front of the frame is searched, two pixels at a time
    first, then one pixel around the REFINE best places and seven degrees
    either side of their turns."""
    _, _, pts, reach = template
    kinds = [shade(v) for v in inks]

    def score(offsets, x, y):
        # The middle should be about as far behind the frame's front edge as
        # on the standing frame: a back's top edge looks like a head's
        # outline, but it is far from the front. Only across: a lowered head
        # is lower, and its front edge may be an ear, so a few pixels either
        # way cost nothing.
        off = abs((w - 1 - x) - reach)
        sc = -FRONT_PULL * max(0.0, off - FRONT_FREE)
        for dx, dy, k in offsets:
            px, py = x + dx, y + dy
            f = kinds[py * w + px] if 0 <= px < w and 0 <= py < h else 0
            if f == k:
                sc += 1
            elif f == 0 or k == 0:
                sc -= 1
        return sc

    coarse = []
    x_from = max(0, w - 4 * MATCH_R)
    for turn in TURNS:
        offsets = turned(pts, turn)
        for y in range(0, h, 2):
            for x in range(x_from, w, 2):
                coarse.append((score(offsets, x, y), turn, x, y))
    # The best few coarse places are each looked at closely: the true place
    # can fall between two coarse ones and score less than a wrong one there.
    coarse.sort(reverse=True)
    best = coarse[0]
    for _, t0, x0, y0 in coarse[:REFINE]:
        for turn in (t0 - 7, t0, t0 + 7):
            offsets = turned(pts, turn)
            for y in range(y0 - 1, y0 + 2):
                for x in range(x0 - 1, x0 + 2):
                    sc = score(offsets, x, y)
                    if sc > best[0]:
                        best = (sc, turn, x, y)
    return best[1], best[2], best[3]


# ---- Weapon: a horn on the forehead ----

# Where the horn stands on each species' standing frame, set by hand after
# looking at each one: (x, y) of its base from the nose tip (nose()), and
# optionally its direction in degrees (0 east, -90 straight up) and its
# length; without them, HORN_ANGLE and HORN_LEN. Goat, gazelle and deer
# already have horns:
# theirs is drawn along their own and longer, so the old one sits inside the
# new (layers cannot erase). The game's eye is no help here: it is missing
# for most species. Rhino and elephant are not listed: their frames are
# their weapon. The deer's frames are its weapon too since 2026-11-13 (a
# straight horn along branched antlers read as a stick laid over them), so
# pixellab_to_c draws no horn on it; its entry stays because the head is
# found from the point between the nose and the horn's base, and the shell
# sits behind the head.
HORN = {
    "wolf": (-5, -4), "otter": (-5, -3), "fox": (-3, -3), "fennec": (-3, -3),
    "hare": (-4, -3), "lemur": (-3, -4), "lion": (-3, -4), "tiger": (-5, -5),
    "beaver": (-4, -4), "armadillo": (-7, -7), "hippo": (-8, -5),
    "zebra": (-5, -6),
    "goat": (-6, -7, -120, 9), "gazelle": (-7, -6, -100, 10),
    "deer": (-8, -7, -95, 10),
}
CLIMB = 4        # the most pixels a moved base climbs to the head's top edge
HORN_FOLLOWS = 0.5  # the share of the head's turn the horn's direction takes


def horn_place(inks, w, h, species):
    """The horn on the standing frame: (base x, base y, direction, length),
    or None for a species with no HORN entry."""
    if species not in HORN:
        return None
    entry = HORN[species]
    nx, ny = nose(inks, w, h)
    if len(entry) == 4:
        angle, length = entry[2], entry[3]
    else:
        angle, length = HORN_ANGLE, HORN_LEN
    return nx + entry[0], ny + entry[1], angle, length


def horn(inks, w, h, place, template, head, size="full"):
    """A horn on the forehead of this frame. place is horn_place's answer on
    the standing frame, template its head_template and head where find_head
    found the head in this frame: the base is moved and turned with the
    head, so the horn stays on it when it goes down to graze, and the
    direction turns HORN_FOLLOWS as far. The base then climbs straight up to
    the head's top edge (at most CLIMB steps), or steps down onto it when it
    landed just off it. The direction is rounded to ANGLE_STEP so it does not
    jitter. Drawn as a line two pixels thick for two thirds of its length
    (the size's share of the standing length, at least 3) and one at the
    tip, dark at the base and light at the tip, so it reads at the game's
    sizes."""
    if place is None:
        return {}
    px, py, pangle, length = place
    length = max(3, int(round(length * SIZES[size]["horn"])))
    cx, cy, _, _ = template
    turn, hx, hy = head
    a = math.radians(turn)
    dx0, dy0 = px - cx, py - cy
    bx = int(round(hx + dx0 * math.cos(a) - dy0 * math.sin(a)))
    by = int(round(hy + dx0 * math.sin(a) + dy0 * math.cos(a)))
    # the horn turns half as far as the head: turned all the way, a grazing
    # head's horn points straight ahead and reads as a beak
    angle = round((pangle + turn * HORN_FOLLOWS) / ANGLE_STEP) * ANGLE_STEP
    # the base climbs straight up to the head's top edge
    ux, uy = 0.0, -1.0
    if not body(inks, w, h, bx, by):
        for i in range(1, 4):
            q = (int(round(bx - ux * i)), int(round(by - uy * i)))
            if body(inks, w, h, *q):
                bx, by = q
                break
        else:
            return {}
    top = (bx, by)
    for i in range(1, CLIMB + 1):
        q = (int(round(bx + ux * i)), int(round(by + uy * i)))
        if not body(inks, w, h, *q):
            break
        top = q
    bx, by = top
    dx, dy = math.cos(math.radians(angle)), math.sin(math.radians(angle))
    out = {}
    for i in range(length + 1):
        x = int(round(bx + dx * i))
        y = int(round(by + dy * i))
        out[(x, y)] = HORN0 + min(4, 1 + i * 4 // length)
        if i < length * 2 // 3:
            # the thick part: one more pixel on the back side of the line
            out[(x + int(round(dy)), y - int(round(dx)))] = HORN0 + min(4, i * 4 // length)
    # the base sits on the head: only pixels off the body or on its top row
    return {p: ink for p, ink in out.items() if not body(inks, w, h, *p) or p[1] <= by}


# ---- The same parts seen from behind (north) and from the front (south) ----
#
# The back and front frames (the engaging-animals plan, step 1) are drawn
# from above at a slant: from behind the head is at the top and the back runs
# down the middle to the rump; from the front the face is at the top, the
# chest under it and the back hidden but for the shoulders either side of
# the neck. The parts are made from these frames' own pixels as the side
# ones are, so no PixelLab painting is needed (2026-12-17).

# The rows the trunk takes in each species' standing back and front frames,
# as shares of the frame's height from its top, set by hand after looking at
# each one: from behind the back from the shoulders to the rump, from the
# front the shoulders beside the neck. Each frame uses its own height, so a
# walk's bob moves the shell with the body.
FACING_TRUNK = {
    "north": {"wolf": (0.30, 0.72), "fox": (0.28, 0.62), "goat": (0.30, 0.62),
              "otter": (0.30, 0.75), "lion": (0.28, 0.70), "tiger": (0.28, 0.72),
              "beaver": (0.32, 0.75), "hare": (0.42, 0.75), "lemur": (0.35, 0.65),
              "fennec": (0.40, 0.65), "hippo": (0.15, 0.62), "gazelle": (0.38, 0.62),
              "deer": (0.32, 0.60), "zebra": (0.30, 0.62)},
    "south": {"wolf": (0.32, 0.55), "fox": (0.40, 0.62), "goat": (0.40, 0.62),
              "otter": (0.38, 0.62), "lion": (0.38, 0.62), "tiger": (0.40, 0.62),
              "beaver": (0.40, 0.65), "hare": (0.45, 0.70), "lemur": (0.40, 0.62),
              "fennec": (0.45, 0.68), "hippo": (0.58, 0.85), "gazelle": (0.40, 0.62),
              "deer": (0.38, 0.60), "zebra": (0.35, 0.58)},
}
FACING_TRUNK_DEFAULT = {"north": (0.30, 0.70), "south": (0.38, 0.60)}
# Per size: the share of the back's width the shell covers from behind
# (centred), and the share of each side's half width it covers from the
# front (the shoulders; the neck and chest between them stay bare).
FACING_SIZES = {
    "full": {"across": 0.9, "side": 0.45},
    "medium": {"across": 0.65, "side": 0.38},
}
FACING_HORN_SHOWN = 0.75  # the share of a horn's length that shows above the
                          # head from behind or in front: it points forward


def facing_head(inks, w, h):
    """The head of a back or front frame: (x of its middle column, y of the
    skull's top there). The middle is the median column of the body pixels in
    the frame's top quarter, so ears or horns either side do not move it; the
    skull's top is the first body pixel down that column, below any ears or
    horns, which stand either side of it."""
    top = next((y for y in range(h) if any(inks[y * w + x] != NONE for x in range(w))), 0)
    rows = range(top, min(h, top + max(4, h // 4)))
    xs = sorted(x for y in rows for x in range(w) if inks[y * w + x] != NONE)
    cx = xs[len(xs) // 2] if xs else w // 2
    skull = column_top(inks, w, h, cx)
    return cx, top if skull is None else skull


# Seen from the front, a head held low in front of a shell (the armadillo's
# since its low front picture, 2026-12-18) is not the figure's top: the top is
# the shell. For these the head is found from its own pixels: the face's pale
# inks (light, high, belly; the shell has none) in one touching group near
# the middle, its top row the skull's (2026-12-19).
FACING_HEAD_LOW = {"south": {"armadillo"}}
FACE_INKS = (LIGHT, HIGH, BELLY)


def face_group(inks, w, h):
    """The largest touching group of face inks whose middle column is within
    a quarter of the width of the frame's middle, as a list of (x, y), or []
    when there is none."""
    seen = set()
    best = []
    for y0 in range(h):
        for x0 in range(w):
            if (x0, y0) in seen or inks[y0 * w + x0] not in FACE_INKS:
                continue
            group = []
            todo = [(x0, y0)]
            seen.add((x0, y0))
            while todo:
                x, y = todo.pop()
                group.append((x, y))
                for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                    if (0 <= nx < w and 0 <= ny < h and (nx, ny) not in seen and
                            inks[ny * w + nx] in FACE_INKS):
                        seen.add((nx, ny))
                        todo.append((nx, ny))
            xs = sorted(x for x, _ in group)
            if abs(xs[len(xs) // 2] - w / 2.0) <= w / 4.0 and len(group) > len(best):
                best = group
    return best


def facing_head_low(inks, w, h):
    """facing_head for a head held low in front of a shell, seen from the
    front: (the face's median column, the face's top row), or None when no
    face is found (the caller then keeps the top of the figure)."""
    group = face_group(inks, w, h)
    if not group:
        return None
    xs = sorted(x for x, _ in group)
    return xs[len(xs) // 2], min(y for _, y in group)


def facing_head_of(inks, w, h, species, way):
    """The head of a back or front frame for this species and way: the
    figure's top (facing_head), or for FACING_HEAD_LOW the face found from
    its own pixels."""
    if species in FACING_HEAD_LOW.get(way, ()):
        found = facing_head_low(inks, w, h)
        if found is not None:
            return found
    return facing_head(inks, w, h)


def row_run(inks, w, y, x):
    """The body pixels touching one another along row y through column x, as
    (first, last), or None when (x, y) is empty: the trunk at that row, a
    tail or a leg off to one side left out."""
    if not (0 <= x < w) or inks[y * w + x] == NONE:
        return None
    a = x
    while a > 0 and inks[y * w + a - 1] != NONE:
        a -= 1
    b = x
    while b + 1 < w and inks[y * w + b + 1] != NONE:
        b += 1
    return a, b


def plate_ink(x, y, x0, x1, y0, y1, band):
    """A shell pixel's ink within its box: the outline round the edge, a deep
    line every BAND rows from the top (band), a light rim under the top, the
    shadow shade elsewhere; the fur's own shades, as the side shell's."""
    if y == y0 or y == y1 or x == x0 or x == x1:
        return OUTLINE
    if band:
        return DEEP
    if y == y0 + 1:
        return LIGHT
    return SHADOW


def facing_shell(inks, w, h, species, way, size="full", rows=None, head_x=None):
    """A shell seen from behind or from the front, over this frame's trunk
    rows (FACING_TRUNK). From behind (north) plates across the back, centred
    on the trunk and as wide as the size's share of it, a full one a pixel
    wider than the body either side in its middle rows so the outline
    changes; a deep line every BAND rows splits it into plates. From the
    front (south) the same plates on the two shoulders only, each the size's
    share of its half, so the face and chest stay bare. rows (y0, y1) and
    head_x, when given, are the trunk's rows and the middle column found by
    facing_follow, for a frame whose head is lowered (graze, bite, attack)."""
    lo, hi = FACING_TRUNK[way].get(species, FACING_TRUNK_DEFAULT[way])
    sz = FACING_SIZES[size]
    cx = facing_head(inks, w, h)[0] if head_x is None else head_x
    if rows is None:
        y0 = int(round(h * lo))
        y1 = min(h - 1, int(round(h * hi)))
    else:
        y0, y1 = max(0, rows[0]), min(h - 1, rows[1])
    if size == "medium":  # the middle part of the band, as the side shell's
        cut = (y1 - y0) // 8
        y0, y1 = y0 + cut, y1 - cut
    out = {}
    if y1 - y0 < 2:
        return out
    # Each row's run cut to the band's middle width (half of it either side
    # of the head's middle, and a pixel): a tail held out to the side, as the
    # fox's from the front, touches the trunk in a few rows and would be
    # plated with it.
    runs = {y: row_run(inks, w, y, cx) for y in range(y0, y1 + 1)}
    widths = sorted(r[1] - r[0] + 1 for r in runs.values() if r is not None)
    if not widths:
        return out
    reach = widths[len(widths) // 2] // 2 + 1
    for y in range(y0, y1 + 1):
        if runs[y] is None:
            continue
        a, b = max(runs[y][0], cx - reach), min(runs[y][1], cx + reach)
        band = (y - y0) % BAND == 0 and y0 < y < y1
        if way == "north":
            margin = int(round((b - a + 1) * (1.0 - sz["across"]) / 2))
            s0, s1 = a + margin, b - margin
            middle = y0 + 1 < y < y1 - 1
            if size == "full" and middle:
                s0, s1 = s0 - 1, s1 + 1
            for x in range(s0, s1 + 1):
                out[(x, y)] = plate_ink(x, y, s0, s1, y0, y1, band)
        else:
            half = max(2, int(round((b - a + 1) / 2 * sz["side"])))
            for s0, s1 in ((a, a + half - 1), (b - half + 1, b)):
                if size == "full":
                    s0, s1 = (s0 - 1, s1) if s0 == a else (s0, s1 + 1)
                for x in range(s0, s1 + 1):
                    out[(x, y)] = plate_ink(x, y, s0, s1, y0, y1, band)
    return out


def horn_line(bx, by, tx, ty, length):
    """A horn from (bx, by) towards (tx, ty), length pixels long: two pixels
    thick for its first two thirds (the second pixel on the line's right as
    it goes up) and one at the tip, dark at the base and light at the tip, as
    the side horn is drawn."""
    d = math.hypot(tx - bx, ty - by) or 1.0
    ux, uy = (tx - bx) / d, (ty - by) / d
    out = {}
    for i in range(length + 1):
        x = int(round(bx + ux * i))
        y = int(round(by + uy * i))
        out[(x, y)] = HORN0 + min(4, 1 + i * 4 // length)
        if i < length * 2 // 3:
            out[(x + int(round(-uy)), y + int(round(ux)))] = HORN0 + min(4, i * 4 // length)
    return out


def facing_horn(inks, w, h, species, way, size="full", head=None):
    """A horn seen from behind or from the front. A species with horns of its
    own (a four-value HORN entry: the goat, the gazelle) gets two, each drawn
    along one of its own, from beside the skull's top through the own horn's
    tip and on to the size's share of the side horn's length, so the old one
    sits inside the new, as on the side. Any other gets one, straight up from
    the middle of the skull: from behind its base is the skull's top, from
    the front two pixels lower, on the forehead between the eyes (a head
    held low in front of a shell, FACING_HEAD_LOW, found from the face's
    own pixels, facing_head_of). Only
    FACING_HORN_SHOWN of its length shows: it points forward. head, when
    given, is (middle column, skull's top) as facing_follow found it, for a
    frame whose head is lowered; a head it lost (hidden behind the body)
    is passed as False, and there is no horn."""
    if species not in HORN or head is False:
        return {}
    entry = HORN[species]
    full = entry[3] if len(entry) == 4 else HORN_LEN
    length = max(3, int(round(full * SIZES[size]["horn"])))
    cx, skull = facing_head_of(inks, w, h, species, way) if head is None else head
    if len(entry) == 4:
        out = {}
        for side in (-1, 1):
            # the own horn's tip: the highest body pixel above the skull on
            # this side of the middle
            tip = None
            for y in range(0, skull):
                xs = [x for x in range(w) if (x - cx) * side > 0 and inks[y * w + x] != NONE]
                if xs:
                    tip = (min(xs, key=lambda x: abs(x - cx)), y)
                    break
            if tip is None:
                continue
            bx = int(round(tip[0] + (cx - tip[0]) * 0.5))
            out.update(horn_line(bx, skull, tip[0], tip[1], length))
        return out
    shown = max(3, int(round(length * FACING_HORN_SHOWN)))
    by = skull if way == "north" else skull + 2
    return horn_line(cx, by, cx, by - 1, shown + (by - skull))


# ---- Graze, bite and attack seen from behind or from the front ----
# (2026-12-18) With the head lowered the rules above cannot find the head or
# the trunk from the frame alone: from behind the head goes out of sight and
# the rump becomes the frame's top, from the front the head comes down over
# the chest. So the trunk and the head are found in the standing picture the
# clip was drawn from (its own frame 0) and followed into each frame: the trunk
# by sliding its rows' pixels until they fit the frame's best, the head by
# sliding a small picture of it. From behind, a head that fits nowhere well
# is hidden (lowered behind the body), and its horn with it.

FOLLOW_TRUNK_X = 3    # pixels the trunk may slide across, either way
FOLLOW_TRUNK_Y = 10   # and up or down (a crouch, a lunge)
FOLLOW_HEAD_X = 8     # the head's slide across, either way
FOLLOW_HEAD_UP = 4    # up, and down (a lowered head)
FOLLOW_HEAD_DOWN = 24
FOLLOW_HEAD_SIDE = 5  # the head's picture: this many columns either side of its middle
FOLLOW_HEAD_BELOW = 3  # and rows below the skull's top
FOLLOW_HEAD_FIT = 0.5  # the least share of its pixels that must fit, else hidden


def facing_follow(ref, rw, rh, inks, w, h, ox, oy, species, way):
    """Where the standing picture's trunk and head are in this frame. ref is
    the standing picture's inks (rw x rh), inks this frame's (w x h); (ox, oy)
    is the standing picture's box origin minus this frame's, so a standing
    pixel (x, y) sits at (x + ox, y + oy) here when nothing moved. Returns
    ((y0, y1) the trunk's rows here, the trunk's middle column here, head)
    with head (x, skull top) here, or False when the head is hidden."""
    lo, hi = FACING_TRUNK[way].get(species, FACING_TRUNK_DEFAULT[way])
    ty0 = int(round(rh * lo))
    ty1 = min(rh - 1, int(round(rh * hi)))
    rcx, rskull = facing_head_of(ref, rw, rh, species, way)
    band = [(x, y) for y in range(ty0, ty1 + 1) for x in range(rw) if ref[y * rw + x] != NONE]

    def trunk_fit(dx, dy):
        hit = sum(1 for x, y in band if body(inks, w, h, x + ox + dx, y + oy + dy))
        rows = range(ty0 + oy + dy, ty1 + oy + dy + 1)
        here = sum(1 for y in rows if 0 <= y < h for x in range(w) if inks[y * w + x] != NONE)
        union = len(band) + here - hit
        return hit / union if union else 0.0

    best = max(((trunk_fit(dx, dy), -abs(dx) - abs(dy), dx, dy)
                for dy in range(-FOLLOW_TRUNK_Y, FOLLOW_TRUNK_Y + 1)
                for dx in range(-FOLLOW_TRUNK_X, FOLLOW_TRUNK_X + 1)))
    _, _, tdx, tdy = best
    rows = (ty0 + oy + tdy, ty1 + oy + tdy)
    trunk_x = rcx + ox + tdx

    # The head's picture: the skull's top and a few rows below it, and
    # whatever stands above (ears, horns), round the middle column.
    top = next((y for y in range(rh) if any(ref[y * rw + x] != NONE for x in range(rw))), 0)
    if species in FACING_HEAD_LOW.get(way, ()):
        # a low head's picture starts just above the face (its ears), not
        # at the shell's top
        top = max(top, rskull - FOLLOW_HEAD_BELOW)
    cells = [(x, y, ref[y * rw + x])
             for y in range(top, min(rh, rskull + FOLLOW_HEAD_BELOW + 1))
             for x in range(rcx - FOLLOW_HEAD_SIDE, rcx + FOLLOW_HEAD_SIDE + 1)
             if 0 <= x < rw]

    def head_fit(dx, dy):
        same = both = 0
        for x, y, ink in cells:
            hx, hy = x + ox + dx, y + oy + dy
            here = inks[hy * w + hx] if 0 <= hx < w and 0 <= hy < h else NONE
            if ink == NONE and here == NONE:
                continue
            both += 1
            # from the front a lowered head is seen from above: its shading
            # changes, so only its shape is compared
            same += ink == here if way == "north" else (ink != NONE) == (here != NONE)
        return same / both if both else 0.0

    fit, _, hdx, hdy = max(((head_fit(dx, dy), -abs(dx) - abs(dy), dx, dy)
                            for dy in range(-FOLLOW_HEAD_UP, FOLLOW_HEAD_DOWN + 1)
                            for dx in range(-FOLLOW_HEAD_X, FOLLOW_HEAD_X + 1)))
    # From behind a lowered head can go out of sight behind the body; from
    # the front it comes down towards the viewer and stays in sight.
    # A head found from behind below the top of the back is the back's own
    # pixels fitting by chance: hidden all the same.
    seen = way == "south" or (fit >= FOLLOW_HEAD_FIT and rskull + oy + hdy < rows[0])
    head = (rcx + ox + hdx, rskull + oy + hdy) if seen else False
    return rows, trunk_x, head
