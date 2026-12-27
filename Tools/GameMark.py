"""The game's own mark, an outlined octagon with two chevrons in it, and the letters that stand beside it: one place for all
that wears them (the transport's fin, the bunker's gate and its flag).

As shapes for the modellers' charts, far(a, b) in centimetres and below 0 inside, as ItemModeller's own are:
    chart.lay(patch(a, b, 40.0), plain).ink(mark(a, b, 40.0), PALE)
    chart.text('07', a, b, 66.0, color)                  the numerals are what a chart writes in by itself: LETTERS
As pictures, 0 to 1, for whoever paints a sheet without charts:
    mark_picture(256)                                    the mark, 256 pixels high
    letters_picture('01', 256)                           its capitals and numerals 256 pixels high
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ItemModeller import letters, line  # noqa: E402

#: The letters on gates, aircraft and signs.
LETTERS = 'BarlowSemiCondensed-Bold.ttf'
#: All as shares of half the mark's height: how much its corners are cut, how broad its rim is, the chevrons' arms, their
#: breadth, and how high the point of each stands.
CORNER, RIM, CHEVRON_WIDE, CHEVRON_HIGH, CHEVRON_BROAD, CHEVRONS_AT = 0.575, 0.225, 0.425, 0.35, 0.175, (-0.425, 0.0875)


def octagon(a0, b0, half, corner):
    """A square `half` to each side with `corner` cut off its corners."""
    def far(a, b):
        da, db = np.abs(a - a0), np.abs(b - b0)
        return np.maximum(np.maximum(da, db) - half, (da + db - (2 * half - corner)) / np.sqrt(2))
    return far


def patch(a0, b0, half):
    """The whole ground the mark stands on, for paint of its own under it."""
    return octagon(a0, b0, half, CORNER * half)


def mark(a0, b0, half):
    """What is drawn of the mark: its rim and the two chevrons, which point down (b goes up)."""
    outside, rim = patch(a0, b0, half), RIM * half / 2
    wide, high = CHEVRON_WIDE * half, CHEVRON_HIGH * half
    chevrons = [line([(a0 - wide, b0 + at * half + high), (a0, b0 + at * half), (a0 + wide, b0 + at * half + high)], CHEVRON_BROAD * half) for at in CHEVRONS_AT]
    return lambda a, b: np.minimum.reduce([np.abs(outside(a, b) + rim) - rim] + [shape(a, b) for shape in chevrons])


def mark_picture(high, margin=0.04):
    """The mark `high` pixels high, 0 to 1, with `margin` of its height left free round it."""
    half = high / 2 / (1 + 2 * margin)
    down, right = np.mgrid[0:high, 0:high] + 0.5
    return np.clip(0.5 - mark(high / 2, high / 2, half)(right, high - down), 0, 1)


def letters_picture(words, high):
    """Words whose capitals are `high` pixels high, 0 to 1."""
    return letters(words, high, 4.0, LETTERS)[0]
