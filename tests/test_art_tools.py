#!/usr/bin/env python3
"""
Tests for the art converter's rules that need no Pillow (2026-12-19): where a
back or front picture's feet are (tools/art/ground.py) and where the head of
an animal holding it low in front of a shell is seen from the front
(gen_parts.facing_head_of). Run by make test when python3 is there:

    python3 tests/test_art_tools.py
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "art"))

import gen_parts  # noqa: E402
import ground  # noqa: E402


def mask(picture):
    """Rows of '#' (inked) and '.' (empty) as ground.feet_row takes them."""
    return [[c == "#" for c in row] for row in picture]


class FeetRow(unittest.TestCase):
    def test_two_feet_on_the_lowest_row(self):
        # most animals: the lowest row has both feet, nothing hangs
        m = mask(["########",
                  "########",
                  ".##..##.",
                  ".##..##."])
        self.assertEqual(ground.feet_row(m), 3)

    def test_tail_between_the_feet_is_left_out(self):
        # a tail lying toward the viewer between the hind feet (the otter, the
        # beaver from behind): the feet's row, not the tail's tip
        m = mask(["##########",
                  "##..##..##",
                  "##..##..##",
                  "....##....",
                  "....##....",
                  ".....#...."])
        self.assertEqual(ground.feet_row(m), 2)

    def test_snout_between_the_front_feet_is_left_out(self):
        # the armadillo's front picture as PixelLab drew it: feet either side,
        # the long snout reaching lower between them
        m = mask([".##########.",
                  "###..##..###",
                  "###..##..###",
                  ".....##.....",
                  ".....##.....",
                  "......#....."])
        self.assertEqual(ground.feet_row(m), 2)

    def test_tail_wider_lower_down_still_counts(self):
        # the beaver's paddle tail widens below the feet
        m = mask(["############",
                  "###..##..###",
                  "....####....",
                  "....####....",
                  ".....##....."])
        self.assertEqual(ground.feet_row(m), 1)

    def test_body_with_no_legs_stands_on_its_lowest_row(self):
        # a bird up in the air or a fish: one blob narrowing downward
        m = mask(["##########",
                  ".########.",
                  "..######..",
                  "...####...",
                  "....##...."])
        self.assertEqual(ground.feet_row(m), 4)

    def test_something_under_one_foot_is_not_a_tail(self):
        # what hangs lies under one foot, not between the two: a claw or a
        # flipper, so the lowest row stays
        m = mask(["##########",
                  "###....###",
                  "........##"])
        self.assertEqual(ground.feet_row(m), 2)

    def test_too_long_a_hang_is_not_a_tail(self):
        rows = ["##########", "##..##..##"] + ["....##...."] * (ground.FEET_MOST_HANG + 1)
        m = mask(rows)
        self.assertEqual(ground.feet_row(m), len(rows) - 1)

    def test_too_wide_a_hang_is_not_a_tail(self):
        # a hanging part as wide as the stance is the body, not a tail
        m = mask(["############",
                  "#..........#",
                  ".##########."])
        self.assertEqual(ground.feet_row(m), 2)

    def test_two_pieces_below_stop_the_search(self):
        # the lowest row has two pieces: feet, whatever is above them
        m = mask(["##.##.##",
                  "###..###",
                  "....#...",
                  "..#..#.."])
        self.assertEqual(ground.feet_row(m), 3)

    def test_empty_rows_under_the_picture_are_skipped(self):
        m = mask(["########",
                  ".##..##.",
                  "........",
                  "........"])
        self.assertEqual(ground.feet_row(m), 1)
        self.assertEqual(ground.feet_row(mask(["....", "...."])), 0)


N, B, L, O = gen_parts.NONE, gen_parts.BASE, gen_parts.LIGHT, gen_parts.OUTLINE


def low_head_frame():
    """A 9 x 9 front picture: a shell (base and outline) on top, a pale face
    in its lower middle with its top at row 5, two feet either side."""
    rows = ["..OOOOO..",
            ".OBBBBBO.",
            "OBBBBBBBO",
            "OBBBBBBBO",
            "OBBOOOBBO",
            "OBOLLLOBO",
            "OBOLLLOBO",
            "OO.OLO.OO",
            "OO..L..OO"]
    ink = {".": N, "B": B, "L": L, "O": O}
    return [ink[c] for row in rows for c in row], 9, 9


class FrontHead(unittest.TestCase):
    def test_low_head_found_from_the_face(self):
        inks, w, h = low_head_frame()
        # the figure's top is the shell
        self.assertEqual(gen_parts.facing_head(inks, w, h), (4, 0))
        # the armadillo from the front: the face's middle and top
        self.assertEqual(gen_parts.facing_head_of(inks, w, h, "armadillo", "south"), (4, 5))

    def test_other_species_and_back_view_keep_the_top(self):
        inks, w, h = low_head_frame()
        self.assertEqual(gen_parts.facing_head_of(inks, w, h, "wolf", "south"), (4, 0))
        self.assertEqual(gen_parts.facing_head_of(inks, w, h, "armadillo", "north"), (4, 0))

    def test_no_face_keeps_the_top(self):
        inks, w, h = low_head_frame()
        inks = [B if v == L else v for v in inks]
        self.assertEqual(gen_parts.facing_head_of(inks, w, h, "armadillo", "south"), (4, 0))

    def test_front_horn_stands_on_the_face(self):
        inks, w, h = low_head_frame()
        horn = gen_parts.facing_horn(inks, w, h, "armadillo", "south")
        self.assertTrue(horn)
        # its base two rows under the face's top (the forehead), in the
        # face's column (two pixels thick, the second on its right, as
        # horn_line draws every horn); it rises from there
        self.assertEqual(max(y for _, y in horn), 5 + 2)
        self.assertEqual({x for x, _ in horn}, {4, 5})
        self.assertIn((4, 5 + 2), horn)


if __name__ == "__main__":
    unittest.main()
