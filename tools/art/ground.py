"""
Where a back or front picture stands on the ground: its feet's row.

pixellab_to_c.py draws every clip seen from behind or from the front round
one anchor, the middle of the set's standing picture at its feet. Until
2026-12-19 the feet were taken to be the picture's lowest inked row, so a
tail lying on the ground toward the viewer (the otter, the beaver from
behind) or a snout reaching down in front of the feet (the armadillo from
the front) became the anchor, and every clip of that view stood that many
pixels above the ground the side view stands on.

The rule here: from the lowest row up, the rows that hold one run of pixels
each, narrow and lying between the feet on both sides, are something hanging
below the feet (a tail, a snout); the feet's row is the first row above them
that has a run of pixels wholly to the left of all of it and another wholly
to the right (two feet, what hangs coming down between them). A picture whose
lowest row already has two runs (two feet, most animals) stands on that row;
one with no such row within FEET_MOST_HANG rows (a body with no legs: a fish,
a bird up in the air) stands on its lowest row, as before.

No Pillow here, so the tests run anywhere (tests/test_art_tools.py): the
picture comes in as rows of true/false, true where a pixel is inked.
"""

FEET_MOST_HANG = 12  # the most rows a tail or a snout may hang below the feet
FEET_HANG_SHARE = 0.5  # the hanging part is at most this share of the feet's span


def runs(row):
    """The runs of inked pixels along one row, as [(first, last)] left to right."""
    out = []
    start = None
    for x, inked in enumerate(row):
        if inked and start is None:
            start = x
        elif not inked and start is not None:
            out.append((start, x - 1))
            start = None
    if start is not None:
        out.append((start, len(row) - 1))
    return out


def lowest_row(mask):
    """The lowest row with any inked pixel, or None for an empty picture."""
    for y in range(len(mask) - 1, -1, -1):
        if any(mask[y]):
            return y
    return None


def feet_row(mask):
    """The row the picture's feet stand on (see the module's note). mask is a
    list of rows, each a list of true/false; returns a row index of mask."""
    low = lowest_row(mask)
    if low is None:
        return 0
    hang_lo = hang_hi = None  # the columns the hanging part covers so far
    for y in range(low - 1, max(-1, low - 1 - FEET_MOST_HANG), -1):
        below = runs(mask[y + 1])
        if len(below) != 1:
            # two feet (or anything in two pieces) below: nothing hangs, or
            # what hangs is not one tail or snout
            return low
        a, b = below[0]
        hang_lo = a if hang_lo is None else min(hang_lo, a)
        hang_hi = b if hang_hi is None else max(hang_hi, b)
        here = runs(mask[y])
        if len(here) < 2:
            continue
        # a foot wholly left of what hangs and one wholly right of it: what
        # hangs comes down between the legs, not under one foot
        left_foot = any(b < hang_lo for _, b in here)
        right_foot = any(a > hang_hi for a, _ in here)
        span = here[-1][1] - here[0][0] + 1
        narrow = (hang_hi - hang_lo + 1) <= FEET_HANG_SHARE * span
        if left_foot and right_foot and narrow:
            return y
    return low
