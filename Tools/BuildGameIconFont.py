"""Builds Content/UI/Fonts/GameIcons.ttf: every icon in the game's UI and the letters of its wordmark, drawn here in code.

One line-icon family: a stroke of 2 on a 24-unit grid with round ends and joins, so a button, a list row and a menu
all speak the same way. Two exceptions are solid: weapons, side-on silhouettes with their parts cut in, because a kill
feed row is read by the gun's outline; and the four stances (sprint, jump, crouch, prone), found by shape under a thumb. Shapes are added to and cut from a mask in order, the mask's edge is traced and
stored as a TrueType glyph at a private-use codepoint from U+F300 up (IronveilIcons in IronveilUIResources.h).

Run from the project folder after changing an icon:  python -P Tools/BuildGameIconFont.py [output folder]
Needs fontTools, numpy and Pillow. Writes a list of names to GameIcons.codepoints.
"""
import math
import pathlib
import sys

import numpy as np
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from PIL import Image, ImageDraw

PROJECT = pathlib.Path(__file__).resolve().parent.parent
OUTPUT_FOLDER = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else PROJECT / "Content" / "UI" / "Fonts"
FIRST_CODEPOINT = 0xF300

# The em square is the icon's 24-unit box, sitting on the baseline.
UNITS_PER_EM = 1024
GRID = 24.0
STROKE = 2.0
# The mask is drawn this many times finer than the grid it is traced on, so the traced edge is smooth.
MASK = 1024
OVERSAMPLE = 3


# ---------------------------------------------------------------------------------------------------------------------
# Points along curves.

def arc_points(cx, cy, rx, start, end, ry=None):
    """Points on an arc from start to end degrees, clockwise on screen, 0 to the right."""
    ry = rx if ry is None else ry
    count = max(8, int(abs(end - start) / 4))
    return [(cx + rx * math.cos(math.radians(start + (end - start) * i / count)),
             cy + ry * math.sin(math.radians(start + (end - start) * i / count))) for i in range(count + 1)]


def bezier(*control, steps=24):
    """Points on a Bezier curve of any order."""
    points = []
    for i in range(steps + 1):
        t = i / steps
        work = list(control)
        while len(work) > 1:
            work = [((1 - t) * x1 + t * x2, (1 - t) * y1 + t * y2) for (x1, y1), (x2, y2) in zip(work, work[1:])]
        points.append(work[0])
    return points


def rounded(x1, y1, x2, y2, r):
    points = []
    for cx, cy, start in ((x2 - r, y1 + r, -90), (x2 - r, y2 - r, 0), (x1 + r, y2 - r, 90), (x1 + r, y1 + r, 180)):
        points += arc_points(cx, cy, r, start, start + 90) if r > 0 else [(cx, cy)]
    return points


def star_points(cx, cy, outer, inner, tips=5):
    return [(cx + (outer if i % 2 == 0 else inner) * math.cos(math.radians(-90 + i * 180 / tips)),
             cy + (outer if i % 2 == 0 else inner) * math.sin(math.radians(-90 + i * 180 / tips))) for i in range(tips * 2)]


# ---------------------------------------------------------------------------------------------------------------------
# The drawing: shapes added to and cut from one mask, in order.

class Drawing:
    def __init__(self, width=GRID, height=GRID):
        # Bigger grids (a weapon's 96 x 48) are fitted to the em's width and centred on its height.
        self.width = width
        self.height = height
        self.ops = []
        self.turn = (0.0, 12.0, 12.0)
        self.scale = (1.0, 12.0, 12.0)

    def turned(self, degrees, cx=12.0, cy=12.0):
        """Shapes added after this are turned about (cx, cy), clockwise on screen."""
        self.turn = (degrees, cx, cy)
        return self

    def scaled(self, factor, cx=12.0, cy=12.0):
        """Shapes added after this are scaled about (cx, cy); strokes keep their width."""
        self.scale = (factor, cx, cy)
        return self

    def placed(self, points):
        factor, sx, sy = self.scale
        degrees, cx, cy = self.turn
        c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
        out = []
        for x, y in points:
            x, y = sx + (x - sx) * factor, sy + (y - sy) * factor
            out.append((cx + (x - cx) * c - (y - cy) * s, cy + (x - cx) * s + (y - cy) * c))
        return out

    # Solid shapes.
    def fill(self, *points, cut=False):
        self.ops.append(("fill", self.placed(points), 0, cut))
        return self

    def box(self, x1, y1, x2, y2, r=0.0, cut=False):
        return self.fill(*rounded(x1, y1, x2, y2, r), cut=cut)

    def disc(self, cx, cy, r, cut=False):
        return self.fill(*arc_points(cx, cy, r, 0, 360), cut=cut)

    # Lines.
    def line(self, *points, w=STROKE, cut=False, closed=False):
        points = list(points) + ([points[0]] if closed else [])
        self.ops.append(("line", self.placed(points), w, cut))
        return self

    def limb(self, *joints):
        """A solid limb through ((x, y), thickness) joints, tapering from one to the next and round at each."""
        for (point, width) in joints:
            self.disc(*point, width / 2)
        for ((x1, y1), w1), ((x2, y2), w2) in zip(joints, joints[1:]):
            length = math.hypot(x2 - x1, y2 - y1)
            nx, ny = -(y2 - y1) / length / 2, (x2 - x1) / length / 2
            self.fill((x1 + nx * w1, y1 + ny * w1), (x2 + nx * w2, y2 + ny * w2), (x2 - nx * w2, y2 - ny * w2), (x1 - nx * w1, y1 - ny * w1))
        return self

    def ring(self, cx, cy, r, w=STROKE, cut=False):
        return self.line(*arc_points(cx, cy, r, 0, 360), w=w, cut=cut)

    def arc(self, cx, cy, r, start, end, w=STROKE, ry=None, cut=False):
        return self.line(*arc_points(cx, cy, r, start, end, ry), w=w, cut=cut)

    def frame(self, x1, y1, x2, y2, r=0.0, w=STROKE, cut=False):
        return self.line(*rounded(x1, y1, x2, y2, r), w=w, closed=True, cut=cut)

    def arrowhead(self, x, y, degrees, size=3.6, w=STROKE):
        """An open arrowhead with its tip at (x, y), pointing along degrees."""
        for side in (-1, 1):
            a = math.radians(degrees + 180 + side * 42)
            self.line((x, y), (x + size * math.cos(a), y + size * math.sin(a)), w=w)
        return self

    def mask(self):
        """The drawing as coverage (0..255) on a MASK-wide square."""
        size = MASK * OVERSAMPLE
        k = size / self.width
        lift = (size - self.height * k) / 2
        image = Image.new("L", (size, size), 0)
        draw = ImageDraw.Draw(image)
        for kind, points, width, cut in self.ops:
            ink = 0 if cut else 255
            pixels = [(x * k, y * k + lift) for x, y in points]
            if kind == "fill":
                draw.polygon(pixels, fill=ink)
                continue
            r = width * k / 2
            for (x1, y1), (x2, y2) in zip(pixels, pixels[1:]):
                length = math.hypot(x2 - x1, y2 - y1)
                if length < 1e-6:
                    continue
                nx, ny = -(y2 - y1) / length * r, (x2 - x1) / length * r
                draw.polygon([(x1 + nx, y1 + ny), (x2 + nx, y2 + ny), (x2 - nx, y2 - ny), (x1 - nx, y1 - ny)], fill=ink)
            for x, y in pixels:
                draw.ellipse((x - r, y - r, x + r, y + r), fill=ink)
        return np.asarray(image.resize((MASK, MASK), Image.BOX), dtype=np.float32)


# ---------------------------------------------------------------------------------------------------------------------
# Figures. People face right; weapons point right.

HEAD = 2.25


def fire():
    # One round, point up and tilted: the fire button.
    d = Drawing().turned(40)
    d.line(*bezier((8.4, 10.5), (8.4, 6.2), (10.4, 3.6), (12, 2)), *bezier((12, 2), (13.6, 3.6), (15.6, 6.2), (15.6, 10.5)), (15.6, 18.2), (8.4, 18.2), closed=True)
    d.line((8.4, 10.5), (15.6, 10.5)).line((7.6, 21.6), (16.4, 21.6))
    return d


def scope():
    d = Drawing().ring(12, 12, 7.4)
    for x, y in ((0, -1), (0, 1), (-1, 0), (1, 0)):
        d.line((12 + x * 4.4, 12 + y * 4.4), (12 + x * 10.4, 12 + y * 10.4))
    return d.disc(12, 12, 1.25)


def body(d, head, shoulder, hip, *limbs):
    """A solid figure, thick enough to read under a thumb: the head, the trunk, then each limb's joints from the trunk out."""
    d.disc(*head, 2.6)
    d.limb((shoulder, 5.0), (hip, 4.2))
    for limb in limbs:
        d.limb(*limb)
    return d


def crouch():
    # Down on one knee: the back knee on the ground, the front shin upright, both hands forward.
    return body(Drawing(), (13.6, 4.4), (12.0, 9.9), (8.4, 14.8),
                (((8.4, 14.8), 3.9), ((15.6, 14.2), 3.3), ((15.2, 20.4), 2.6), ((18.2, 20.8), 2.2)),
                (((8.4, 14.8), 3.9), ((9.2, 20.2), 3.2), ((3.4, 20.8), 2.2)),
                (((12.4, 9.6), 2.9), ((16.2, 11.2), 2.5), ((20.4, 8.6), 2.1)))


def jump():
    # Straight up off the ground: both arms thrown high, the legs drawn up, and an arrow head under it all. At a thumb's size
    # the arrow and the arms are what tells it from sprint's runner.
    d = body(Drawing(), (12.4, 3.0), (11.8, 7.8), (11.2, 11.8),
             (((11.2, 11.8), 3.9), ((16.4, 10.8), 3.2), ((16.4, 15.0), 2.4)),
             (((11.2, 11.8), 3.9), ((13.2, 14.6), 3.0), ((9.4, 16.8), 2.2)),
             (((12.6, 7.2), 2.8), ((17.2, 7.2), 2.4), ((20.0, 3.8), 2.1)),
             (((11.2, 7.2), 2.8), ((7.0, 8.8), 2.4), ((4.4, 6.0), 2.1)))
    return d.line((6.8, 22.6), (12.0, 19.6), (17.2, 22.6), w=2.3)


def vault():
    # Over a wall: the front knee high, the rear leg stretched out behind, a hand on the wall's top.
    d = body(Drawing(), (17.0, 3.2), (14.6, 7.6), (11.0, 10.4),
             (((11.0, 10.4), 3.7), ((16.6, 11.4), 3.0), ((19.6, 14.6), 2.3)),
             (((11.0, 10.4), 3.7), ((6.4, 11.4), 2.9), ((2.6, 9.4), 2.2)),
             (((14.2, 7.6), 2.7), ((12.6, 11.4), 2.2), ((11.0, 14.6), 2.1)))
    return d.box(7.4, 15.8, 15.4, 22.6, 0.8)


def stand():
    # Upright, beside the arrow that takes the body up from the ground.
    d = body(Drawing(), (9.0, 3.8), (8.8, 9.2), (8.8, 13.4),
             (((8.8, 13.4), 3.9), ((7.6, 21.0), 2.6)), (((8.8, 13.4), 3.9), ((10.6, 21.0), 2.6)),
             (((8.0, 8.6), 2.6), ((5.0, 14.0), 2.1)), (((9.6, 8.6), 2.6), ((12.4, 14.0), 2.1)))
    return d.line((19.0, 21.0), (19.0, 5.6)).arrowhead(19.0, 4.6, -90, 4.4)


def reload():
    # An arrow's turn round a solid magazine, its top plate cut free: nothing inside it that could be read as a letter.
    d = Drawing().arc(12, 12, 9.4, -52, 226).arrowhead(12 + 9.4 * math.cos(math.radians(-52)), 12 + 9.4 * math.sin(math.radians(-52)), -140, 4.2)
    d.fill((8.8, 6.2), (13.6, 6.2), (13.9, 10.8), (15.4, 15.8), (10.9, 17.2), (9.2, 12.0))
    return d.line((7.6, 9.0), (15.4, 9.0), w=1.2, cut=True)


def medkit():
    d = Drawing().frame(2.8, 7.4, 21.2, 20.6, 2.6).line((8.2, 7.2), (8.2, 4.6), (9.2, 3.6), (14.8, 3.6), (15.8, 4.6), (15.8, 7.2))
    return d.line((12, 10.8), (12, 17.2)).line((8.8, 14), (15.2, 14))


def hand(d):
    """An open hand's outline: every finger's fat shape, less its thin one."""
    fingers = ((7.2, 6.4, 7.2, 14), (10.6, 3.4, 10.6, 14), (14.0, 3.8, 14.0, 14), (17.4, 6.8, 17.4, 14))
    for fat in (True, False):
        for x1, y1, x2, y2 in fingers:
            d.line((x1, y1), (x2, y2), w=3.4 + (2 if fat else -2), cut=not fat)
        d.line((7.4, 16.6), (3.6, 12.6), w=3.4 + (2 if fat else -2), cut=not fat)
        grow = 1 if fat else -1
        d.box(5.5 - grow, 12.6 - grow, 19.1 + grow, 20.6 + grow, 5.0 + grow, cut=not fat)
    for x in (8.9, 12.3, 15.7):
        d.line((x, 6.8), (x, 12.0))
    return d


def pick_up():
    return hand(Drawing())


def open_crate():
    # A crate, its lid raised: what is in it can be looked through. Not a hand, which takes.
    d = Drawing().frame(3.0, 13.0, 21.0, 21.6, 1.2).box(9.9, 12.6, 14.1, 17.0, 0.9)
    return d.turned(-20, 3.0, 10.6).frame(3.0, 6.8, 21.2, 10.2, 0.9)


def swap():
    d = Drawing().line((4, 8), (19.6, 8)).arrowhead(20, 8, 0, 4.6).line((20, 16), (4.4, 16)).arrowhead(4, 16, 180, 4.6)
    return d


def health():
    left = bezier((12, 20.6), (4.6, 15.6), (2.6, 12.2), (2.6, 8.8)) + bezier((2.6, 8.8), (2.6, 3.0), (9.6, 2.2), (12, 6.6))
    return Drawing().line(*left, *[(24 - x, y) for x, y in reversed(left)], closed=True)


def armor():
    # A plate carrier: shoulder straps, the open neck, the plate pocket and the pouches under it.
    d = Drawing().line((6.6, 2.8), (9.2, 2.8), *bezier((9.2, 2.8), (9.6, 6.6), (14.4, 6.6), (14.8, 2.8)), (17.4, 2.8), (17.4, 7.2),
                       (20, 9.8), (20, 20.8), (4, 20.8), (4, 9.8), (6.6, 7.2), closed=True)
    return d.line((4, 14.6), (20, 14.6)).line((9.4, 14.6), (9.4, 20.6)).line((14.6, 14.6), (14.6, 20.6)).line((9.6, 10.4), (14.4, 10.4))


def sprint():
    # Flat out, leaning into it, the air streaming off behind.
    d = body(Drawing(), (17.0, 3.8), (14.2, 8.7), (10.8, 13.4),
             (((10.8, 13.4), 3.9), ((16.6, 15.0), 3.2), ((14.6, 20.6), 2.5), ((17.0, 21.2), 2.2)),
             (((10.8, 13.4), 3.9), ((8.4, 18.4), 3.2), ((2.8, 19.2), 2.3)),
             (((14.6, 8.4), 2.9), ((17.8, 11.6), 2.5), ((21.4, 9.0), 2.1)),
             (((14.0, 8.0), 2.9), ((9.4, 8.4), 2.5), ((7.4, 11.6), 2.1)))
    return d.line((2.0, 5.4), (7.4, 5.4), w=1.7).line((1.6, 9.6), (4.4, 9.6), w=1.7).line((2.0, 13.8), (5.6, 13.8), w=1.7)


def trigger_guard(d, x, y, width=6.0, drop=4.4):
    d.line((x, y), (x, y + drop * 0.7), (x + 1.2, y + drop), (x + width - 1.4, y + drop), (x + width, y + drop * 0.6), (x + width, y), w=1.3)
    return d.line((x + width * 0.5, y), (x + width * 0.42, y + drop * 0.55), w=1.2)


def weapon():
    return Drawing(96, 48)


def rail(d, x1, x2, y, height=1.8):
    d.box(x1, y - height, x2, y)
    x = x1 + 2.2
    while x < x2 - 1.4:
        d.box(x, y - height, x + 0.9, y - height + 0.9, cut=True)
        x += 2.4
    return d


def rifle():
    # Traced from the rifle's own model: the open skeleton stock, the long rail, the straight magazine far forward.
    d = weapon()
    d.fill((4.8, 15.4), (27.2, 14.6), (30.8, 14.2), (33.4, 11.8), (77.4, 11.8), (78.6, 14.0), (78.6, 23.2), (77.2, 24.4), (57.0, 24.8), (55.4, 26.8), (47.0, 26.8),
           (44.0, 26.8), (38.8, 27.2), (34.4, 25.6), (34.8, 23.4), (33.8, 21.8), (29.4, 19.9), (23.8, 19.9), (11.2, 29.0), (5.4, 28.8), (5.6, 20.6))
    d.fill((8.8, 18.5), (18.6, 18.3), (18.8, 19.4), (10.0, 25.6), (8.8, 25.2), cut=True)
    d.fill((34.4, 25.0), (39.4, 26.6), (38.4, 29.4), (36.0, 34.6), (30.6, 33.4))
    d.fill((47.0, 26.4), (55.2, 26.4), (54.9, 28.4), (56.0, 37.8), (48.8, 39.8), (48.0, 38.8), (47.0, 32.6))
    trigger_guard(d, 39.4, 22.6, 5.6, 4.0)
    d.fill((40.6, 22.0), (43.8, 22.0), (43.6, 24.6), (41.4, 24.6), cut=True).line((42.4, 21.4), (41.8, 23.8), w=1.1)
    # The rail's teeth and the two sights on it.
    d.box(37.6, 10.4, 75.0, 12.0)
    for i in range(14):
        d.box(39.2 + i * 2.5, 10.4, 40.1 + i * 2.5, 11.3, cut=True)
    d.fill((35.4, 12.0), (36.2, 8.8), (38.0, 8.8), (38.2, 12.0)).fill((70.6, 12.0), (72.0, 7.6), (73.8, 7.6), (74.4, 12.0))
    # Barrel and muzzle brake, then the parting lines: handguard, ejection port, grip and magazine ribs.
    d.box(78.4, 14.8, 86.0, 17.6).box(84.6, 14.0, 91.4, 18.4, 0.6).box(78.2, 16.6, 81.0, 22.4, 0.5)
    d.box(86.4, 15.2, 87.4, 17.2, cut=True).box(88.8, 15.2, 89.8, 17.2, cut=True)
    d.line((36.0, 16.2), (45.8, 16.2), w=0.9, cut=True).box(46.8, 17.0, 54.6, 20.2, 0.5, cut=True)
    d.line((57.6, 17.6), (77.0, 17.6), w=0.9, cut=True)
    for i in range(6):
        d.line((59.6 + i * 2.9, 20.2), (59.6 + i * 2.9, 22.6), w=1.1, cut=True)
    d.line((34.6, 29.4), (37.4, 30.2), w=0.9, cut=True).line((33.4, 32.0), (36.2, 32.6), w=0.9, cut=True)
    return d.line((49.4, 31.0), (52.6, 30.6), w=0.9, cut=True).line((49.8, 34.4), (53.0, 33.8), w=0.9, cut=True)


def pistol():
    # Traced from the pistol's own model: the deep boxy frame, the lump under the muzzle, the raked round grip.
    d = weapon()
    d.fill((20.2, 8.2), (23.6, 6.8), (25.8, 3.6), (32.6, 3.2), (34.0, 4.2), (71.6, 4.2), (74.8, 5.2), (75.8, 6.4), (76.2, 13.2), (75.4, 15.6), (71.4, 16.0), (68.4, 19.8), (65.4, 20.8),
           (62.4, 25.6), (61.4, 26.6), (45.0, 26.6), (43.8, 27.4), (40.0, 28.2), (30.2, 26.0), (30.8, 23.6), (30.4, 20.6), (29.6, 19.2), (25.6, 17.4), (24.6, 16.0), (20.4, 13.6))
    d.fill((30.4, 22.0), (41.0, 27.8), (38.4, 31.0), (39.4, 33.4), (37.4, 34.0), (33.6, 42.6), (35.8, 44.6), (32.0, 45.6), (24.6, 44.2), (22.0, 43.0), (21.8, 41.0), (24.2, 35.0), (28.0, 28.4))
    d.fill((39.6, 17.4), (47.2, 17.4), (47.2, 23.4), (41.0, 23.4), (38.8, 21.0), (38.8, 18.6), cut=True).line((42.2, 16.8), (41.6, 19.6), (43.0, 22.4), w=1.4)
    d.box(69.0, 1.8, 71.6, 4.8, 0.4).box(62.2, 2.8, 65.0, 4.8, 0.4)
    # The slide's parting line, the port, the catch and the ribs on the grip.
    d.line((20.8, 9.8), (49.6, 9.8), w=0.9, cut=True).line((69.6, 6.4), (69.6, 14.6), w=0.9, cut=True).box(51.0, 7.6, 60.0, 11.8, 0.5, cut=True)
    d.line((43.0, 13.6), (66.0, 13.6), w=0.9, cut=True).line((53.6, 18.6), (60.6, 18.6), w=1.1, cut=True).line((50.2, 21.0), (50.2, 25.0), w=0.9, cut=True)
    for i in range(3):
        d.line((29.6 - i * 1.9, 31.4 + i * 3.6), (35.8 - i * 1.9, 33.4 + i * 3.6), w=1.0, cut=True)
    return d


def smg():
    d = weapon()
    d.line((24, 13.4), (6.4, 13.4), (4.6, 26.4), w=2.2).line((24, 19.8), (6.0, 20.6), w=1.9)
    d.box(22.6, 11.4, 56, 23.8, 1.4).box(35.6, 14.4, 43.6, 17.4, 0.6, cut=True).line((25.6, 19.8), (31.6, 19.8), w=1.0, cut=True)
    rail(d, 24.6, 66, 11.6)
    d.box(56.2, 12.6, 68, 22.4, 1.2)
    for x in (59.0, 63.4):
        d.line((x, 15.4), (x, 19.6), w=1.4, cut=True)
    d.box(55.5, 12.0, 56.2, 23.0, cut=True)
    d.box(67.6, 15.6, 78, 18.8).box(76.8, 14.6, 82.4, 19.8, 0.7).fill((27.4, 10.0), (28.4, 6.4), (31.0, 6.4), (31.6, 10.0)).box(63.0, 6.6, 64.8, 10.2)
    d.fill((26.4, 23.4), (33.8, 23.4), (31.8, 35.8), (29.8, 37.6), (24.2, 36.8)).line((27.4, 29.4), (30.6, 29.8), w=0.9, cut=True).line((26.8, 32.8), (30.0, 33.2), w=0.9, cut=True)
    trigger_guard(d, 34.2, 23.8, 6.2, 4.4)
    d.fill((41.4, 23.4), (48.2, 23.4), (50.6, 43.4), (43.8, 44.0))
    for y in (29.0, 34.0, 39.0):
        d.line((43.6 + (y - 29) * 0.12, y), (47.4 + (y - 29) * 0.12, y - 0.4), w=1.0, cut=True)
    return d


def headshot():
    # A helmeted head in a sight's ring.
    d = Drawing()
    for start in (20, 110, 200, 290):
        d.arc(12, 12, 9.4, start, start + 50)
    d.fill(*arc_points(12, 10.8, 5.0, 180, 360, 5.0), (17.4, 12.4), (6.6, 12.4)).fill(*bezier((7.8, 13.4), (7.8, 17.6), (10.2, 18.6), (12, 18.6)), *bezier((12, 18.6), (13.8, 18.6), (16.2, 17.6), (16.2, 13.4)))
    return d


def kill():
    # A skull: the mark between the eliminator and the eliminated.
    side = bezier((12, 2.4), (6.2, 2.4), (2.8, 6.0), (2.8, 10.8)) + bezier((2.8, 10.8), (2.8, 13.8), (4.4, 15.6), (6.8, 16.4)) + [(6.8, 19.6), (8.2, 21.2), (12, 21.2)]
    d = Drawing().line(*side, *[(24 - x, y) for x, y in reversed(side)])
    d.disc(8.4, 10.8, 2.1).disc(15.6, 10.8, 2.1).line((10.2, 18.0), (10.2, 20.6), w=1.7).line((13.8, 18.0), (13.8, 20.6), w=1.7)
    return d.fill((12, 13.0), (10.8, 15.4), (13.2, 15.4))


def prone():
    # Flat on the ground, up on the elbows.
    return body(Drawing(), (18.4, 9.4), (14.6, 13.6), (8.8, 15.6),
                (((8.8, 15.6), 4.0), ((2.8, 16.6), 2.4)),
                (((15.0, 13.8), 3.0), ((17.2, 17.0), 2.5), ((21.6, 16.2), 2.1))).line((2.4, 20.8), (21.6, 20.8), w=2.2)


def grenade():
    d = Drawing().arc(10.6, 14.8, 6.6, 0, 360, ry=6.8).frame(7.8, 4.6, 13.4, 7.8, 0.4)
    d.line((13.4, 5.0), (16.8, 5.6), (19.4, 8.6), (19.4, 12.6)).ring(5.0, 5.6, 1.9, w=1.7)
    return d.line((4.6, 12.8), (16.6, 12.8), w=1.7).line((4.8, 17.0), (16.4, 17.0), w=1.7)


def backpack():
    # A pack from the front: the grab handle and a flap that hangs in a curve, one buckle on it. No pair of straps over a
    # pocket: that was a face.
    d = Drawing().frame(4.8, 5.2, 19.2, 21.4, 4.6).line((9.2, 5.0), (9.2, 2.6), (14.8, 2.6), (14.8, 5.0), w=1.9)
    d.line(*bezier((5.0, 10.6), (7.6, 15.2), (16.4, 15.2), (19.0, 10.6)))
    return d.box(10.5, 12.2, 13.5, 17.6, 0.9)


# ---------------------------------------------------------------------------------------------------------------------
# The lobby: currencies, sections, the social buttons and the emotes.

def iron():
    # The everyday currency: a hex nut.
    return Drawing().line(*[(12 + 9.6 * math.cos(math.radians(60 * i)), 12 + 9.6 * math.sin(math.radians(60 * i))) for i in range(6)], closed=True).ring(12, 12, 3.6)


def veil():
    # The premium currency: a cut shard.
    d = Drawing().line((7, 3.8), (17, 3.8), (21.6, 9.4), (12, 20.8), (2.4, 9.4), closed=True)
    return d.line((2.6, 9.4), (21.4, 9.4), w=1.7).line((8.2, 9.4), (12, 20.4), (15.8, 9.4), w=1.6)


def mail():
    return Drawing().frame(2.6, 4.8, 21.4, 19.2, 1.8).line((3.2, 6.2), (12, 13.2), (20.8, 6.2))


def friends():
    d = Drawing().ring(9, 7.8, 3.7).arc(9, 20.6, 6.6, 180, 360, ry=5.8)
    return d.arc(16.0, 7.8, 3.7, -70, 90).arc(16.4, 20.6, 5.4, -66, 0, ry=5.6)


def store():
    d = Drawing().line((4.6, 7.4), (19.4, 7.4), (20.8, 21), (3.2, 21), closed=True)
    return d.line((8.2, 10.6), (8.2, 6.4), *arc_points(12, 6.4, 3.8, 180, 360), (15.8, 10.6))


def armory():
    # Rounds standing in an open case.
    d = Drawing().frame(2.8, 13, 21.2, 20.8, 1.4).line((9.4, 16.8), (14.6, 16.8))
    for x in (6.8, 12, 17.2):
        d.line((x - 1.5, 12.6), (x - 1.5, 7), *bezier((x - 1.5, 7), (x - 1.3, 4.6), (x, 3.2)), *bezier((x, 3.2), (x + 1.3, 4.6), (x + 1.5, 7)), (x + 1.5, 12.6), w=1.7)
    return d


def operator():
    # A helmeted head and shoulders, facing the viewer.
    d = Drawing().line((5.8, 9.2), *arc_points(12, 9.0, 5.8, 180, 360, 6.0), (18.2, 9.2)).line((4.8, 9.4), (19.2, 9.4))
    d.line(*bezier((8, 9.8), (8, 13.6), (10, 14.8), (12, 14.8)), *bezier((12, 14.8), (14, 14.8), (16, 13.6), (16, 9.8)))
    return d.line(*bezier((3, 21.4), (3.4, 18.0), (6.4, 17.2), (8.6, 16.8))).line(*bezier((21, 21.4), (20.6, 18.0), (17.6, 17.2), (15.4, 16.8))).line((8.6, 16.8), (12, 20.4), (15.4, 16.8))


def veil_pass():
    d = Drawing().line((6, 3.4), (18, 3.4), (18, 20.8), (12, 16.8), (6, 20.8), closed=True).line((3.6, 3.4), (20.4, 3.4))
    return d.line((9, 8.6), (12, 11), (15, 8.6))


def missions():
    d = Drawing().frame(4.4, 4.4, 19.6, 21.2, 2).line((9, 4.4), (9, 2.8), (15, 2.8), (15, 4.4))
    d.line((7.8, 10.2), (9.2, 11.6), (11.6, 8.8), w=1.8).line((14, 10.2), (16.4, 10.2), w=1.8)
    return d.line((7.8, 16), (9.2, 17.4), (11.6, 14.6), w=1.8).line((14, 16), (16.4, 16), w=1.8)


def event():
    d = Drawing().frame(3, 5, 21, 20.8, 2).line((8, 2.8), (8, 7)).line((16, 2.8), (16, 7)).line((3, 10), (21, 10), w=1.8)
    return d.fill(*star_points(12, 15.4, 3.8, 1.7))


def rank():
    d = Drawing()
    for y in (5, 10.4, 15.8):
        d.line((4, y), (12, y + 4.4), (20, y))
    return d


def clan():
    d = Drawing().line((12, 2.4), (20.4, 5.2), *bezier((20.4, 11.4), (20.4, 16.6), (16.6, 19.8), (12, 21.8)), *bezier((12, 21.8), (7.4, 19.8), (3.6, 16.6), (3.6, 11.4)), (3.6, 5.2), closed=True)
    return d.line((8, 9.6), (12, 12.4), (16, 9.6)).line((8, 13.8), (12, 16.6), (16, 13.8), w=1.8)


def turntable():
    # Turn the operator round: an arrow circling a standing figure.
    d = Drawing().ring(12, 5.0, 2.7).line(*bezier((7.0, 14.2), (7.2, 10.6), (9.6, 10.2), (12, 10.2)), *bezier((12, 10.2), (14.4, 10.2), (16.8, 10.6), (17.0, 14.2)))
    ring = arc_points(12, 16.4, 10.0, -14, 194, 4.6)
    d.line(*ring)
    return d.arrowhead(ring[0][0], ring[0][1], -78, 4.0).arrowhead(ring[-1][0], ring[-1][1], -102, 4.0)


def wave():
    return hand(Drawing().scaled(0.86, 12, 13).turned(-16)).turned(0).scaled(1).arc(12, 12, 10.6, -28, 8, w=1.8).arc(12, 12, 10.6, 172, 200, w=1.8)


def salute():
    d = Drawing().ring(10.4, 8.0, 3.9).line(*bezier((3, 20.8), (3.2, 15.8), (7.4, 15.0), (10.4, 15.0)), *bezier((10.4, 15.0), (13.6, 15.0), (17.6, 15.4), (18.8, 17.6)))
    return d.line((18.8, 17.6), (21, 11.6), (14.4, 5.4))


def cheer():
    d = Drawing().ring(12, 6.6, HEAD).line((12, 11), (12, 15.6)).line((12, 11.2), (7.2, 9.4), (5.4, 3.6)).line((12, 11.2), (16.8, 9.4), (18.6, 3.6))
    return d.line((12, 15.6), (8.8, 21.4)).line((12, 15.6), (15.2, 21.4))


def spar():
    d = Drawing().frame(4.2, 5.4, 19.8, 16.6, 3.8)
    for x in (8.2, 12, 15.8):
        d.line((x, 5.6), (x, 9.6), w=1.8)
    return d.line((4.6, 12.4), (13.4, 12.4), w=1.8).line((8, 16.8), (8, 21.4)).line((16, 16.8), (16, 21.4))


def invite():
    return Drawing().ring(9.6, 7.8, 3.9).arc(9.6, 20.8, 7, 180, 360, ry=6).line((18.8, 7.4), (18.8, 13.8)).line((15.6, 10.6), (22, 10.6))


def chat():
    d = Drawing().line(*rounded(2.8, 3.8, 21.2, 16.8, 3)[:-1], closed=True).fill((6.4, 16), (12, 16), (6.4, 21.6))
    for x in (7.6, 12, 16.4):
        d.disc(x, 10.3, 1.25)
    return d


def manual():
    # An open book.
    left = [(12, 6.2)] + bezier((12, 6.2), (9.6, 3.8), (5.6, 3.8), (2.6, 4.6)) + [(2.6, 18.6)] + bezier((2.6, 18.6), (5.6, 17.8), (9.6, 17.8), (12, 20.2))
    return Drawing().line(*left).line(*[(24 - x, y) for x, y in left]).line((12, 6.2), (12, 20.2))


# ---------------------------------------------------------------------------------------------------------------------
# Gear.

def helmet():
    # A combat helmet from the side: the dome, the brim, the rail along it and the chin strap.
    d = Drawing().line((3, 14.8), *arc_points(12, 13.0, 9.0, 180, 350, 9.4), (21.4, 14.8), closed=True)
    d.line((2.2, 17.2), (3, 14.8)).line((7.2, 15.2), (9.2, 20.6), (14.4, 20.6), (17.2, 15.2), w=1.8)
    return d.line((7.6, 10.4), (13.4, 10.4)).line((17.6, 7.8), (20.0, 7.8))


def shotgun():
    d = weapon()
    d.fill((3, 15.4), (9, 14.4), (26, 15.4), (31, 16.8), (31, 24.0), (25.4, 24.6), (12, 31.8), (4, 32.8)).line((6.8, 18.8), (6.2, 28.8), w=1.0, cut=True)
    d.fill((29.6, 13.6), (52, 13.6), (52, 24.0), (47.4, 26.4), (34, 26.4), (29.6, 24.0)).box(38.6, 16.2, 47.4, 19.6, 0.7, cut=True)
    d.box(51.6, 13.8, 93, 17.2).box(51.6, 18.8, 82, 22.6, 0.8).box(79.4, 13.4, 82.0, 23.2, 0.4)
    d.box(56.4, 17.8, 75.4, 25.2, 1.6)
    for x in (60.2, 63.6, 67.0, 70.4):
        d.line((x, 20.0), (x, 23.0), w=1.1, cut=True)
    d.box(89.8, 11.8, 91.4, 14.0).fill((31.4, 24.4), (37.6, 26.0), (33.6, 34.6), (31.6, 36.0), (27.0, 34.0))
    return trigger_guard(d, 37.4, 26.0, 7.0, 4.6)


def dmr():
    d = weapon()
    d.fill((3, 14.2), (17, 13.2), (20, 15.6), (20, 24.0), (13.6, 25.2), (10, 31.6), (4, 32.2)).fill((7, 18.6), (14.8, 18.0), (12.0, 23.8), (7.4, 25.2), cut=True).line((7.0, 11.4), (16.0, 11.0), w=2.0)
    d.box(18, 16.4, 28, 21.4).fill((26, 13.6), (50, 13.6), (50, 24.2), (46.6, 27.2), (28.6, 27.2), (26, 24.2)).box(36.6, 16.4, 44.0, 19.0, 0.6, cut=True)
    rail(d, 27.4, 74, 13.8)
    d.box(50.4, 14.6, 74, 23.2, 1.0)
    for x in (53.6, 59.4, 65.2):
        d.line((x, 19.4), (x + 3.0, 19.4), w=1.5, cut=True)
    d.box(49.8, 14.0, 50.5, 24.0, cut=True)
    d.box(73, 17.4, 90, 19.8).box(88.6, 16.4, 94, 20.8, 0.7).box(76.0, 15.0, 78.4, 20.8, 0.4)
    d.box(33.4, 5.0, 55, 9.4, 1.6).box(29.2, 3.9, 36.0, 10.5, 1.2).box(52.4, 3.2, 60.6, 11.2, 1.2).box(42.6, 3.0, 46.4, 5.4).box(36.8, 9.0, 39.0, 12.6).box(49.0, 9.0, 51.2, 12.6)
    d.fill((30.0, 26.6), (36.8, 26.6), (35.0, 38.0), (32.8, 39.8), (27.4, 38.8))
    trigger_guard(d, 37.2, 27.0, 6.2, 4.4)
    return d.fill((43.6, 26.6), (51.2, 26.6), (52.2, 36.4), (44.8, 37.2)).line((45.8, 31.6), (50.0, 31.2), w=1.0, cut=True)


def sniper():
    d = weapon()
    d.fill((2.4, 16.0), (8, 14.6), (22, 14.6), (28, 17.4), (31, 18.0), (31, 25.4), (24.6, 25.4), (21.6, 33.8), (15.8, 33.8), (15.4, 29.6), (9.4, 33.2), (3, 33.6))
    d.fill((13.8, 21.6), (22.2, 21.6), (19.6, 27.4), (15.0, 27.4), cut=True).line((5.8, 18.6), (5.8, 30.4), w=1.0, cut=True).line((9.0, 12.2), (20.0, 12.2), w=2.2)
    d.box(29.6, 15.8, 57, 23.6, 1.0).box(36.4, 17.6, 44.4, 19.8, 0.5, cut=True).box(56.4, 16.4, 68, 22.4, 1.0).line((59.0, 20.0), (64.8, 20.0), w=1.3, cut=True)
    d.box(67.4, 17.6, 90, 20.2).box(88.4, 16.2, 95, 21.6, 0.8).box(90.4, 17.2, 91.2, 20.6, cut=True).box(92.4, 17.2, 93.2, 20.6, cut=True)
    d.box(34.6, 6.0, 56, 10.8, 1.6).box(29.0, 4.8, 37.4, 12.0, 1.3).box(53.0, 3.6, 63.4, 13.0, 1.4).box(43.2, 3.6, 47.6, 6.4, 0.4).box(37.8, 10.4, 40.2, 16.2).box(50.0, 10.4, 52.4, 16.2)
    d.line((41.6, 20.6), (38.2, 26.4), w=1.7).disc(37.8, 27.2, 1.7).fill((44.4, 23.2), (51.4, 23.2), (51.8, 30.6), (45.0, 31.0))
    trigger_guard(d, 31.0, 24.4, 6.0, 4.0)
    return d.line((66.0, 22.0), (75.6, 36.6), w=1.7).line((67.4, 22.0), (61.0, 36.6), w=1.7)


def canister(d, holes=False):
    """A throwable's body with its fuze, lever and ring."""
    d.frame(4.2, 9.4, 13.2, 21.4, 1.8).line((6.4, 9.2), (6.4, 6.2), (11, 6.2), (11, 9.2)).line((11, 6.4), (14.4, 7.4), (16.2, 10.4), (16.2, 14.2))
    if holes:
        for y in (13.4, 17.4):
            d.disc(7.2, y, 1.05).disc(10.2, y, 1.05)
    else:
        d.line((4.2, 13.4), (13.2, 13.4), w=1.7)
    return d


def smoke():
    d = canister(Drawing())
    return d.line(*arc_points(16.0, 5.0, 2.0, 100, 270), *arc_points(18.6, 3.6, 2.2, 200, 330), *arc_points(20.4, 6.0, 1.9, -70, 110), closed=False, w=1.7)


def flash():
    d = canister(Drawing(), holes=True)
    for degrees in (-80, -40, 0, 40):
        a = math.radians(degrees)
        d.line((17.6 + 1.9 * math.cos(a), 4.8 + 1.9 * math.sin(a)), (17.6 + 4.0 * math.cos(a), 4.8 + 4.0 * math.sin(a)), w=1.7)
    return d


def incendiary():
    # A fire bottle with a flame at its neck.
    d = Drawing().turned(28).line((9.8, 8.6), (9.8, 11.4), *bezier((9.8, 11.4), (7.4, 13.0), (7.4, 15.2)), (7.4, 21.6), (8.6, 22.6), (15.4, 22.6), (16.6, 21.6), (16.6, 15.2),
                                  *bezier((16.6, 15.2), (16.6, 13.0), (14.2, 11.4)), (14.2, 8.6), closed=True)
    d.line((7.6, 17.6), (16.4, 17.6), w=1.7).turned(0)
    return d.fill(*bezier((15.6, 8.6), (11.6, 6.6), (14.8, 3.8), (16.2, 0.8)), *bezier((16.2, 0.8), (17.4, 3.4), (21.6, 6.2), (17.6, 9.4)))


def bandage():
    # A dressing: the strip with its pad, laid on the diagonal.
    d = Drawing().turned(-45).frame(1.6, 8.0, 22.4, 16.0, 3.9).line((8.2, 8.2), (8.2, 15.8), w=1.8).line((15.8, 8.2), (15.8, 15.8), w=1.8)
    for x, y in ((10.7, 10.7), (13.3, 10.7), (10.7, 13.3), (13.3, 13.3)):
        d.disc(x, y, 0.85)
    return d


def first_aid():
    # A flat box, wide and low, with the seam of its lid: by its outline alone never the med kit's case with the handle.
    d = Drawing().frame(1.8, 6.0, 22.2, 18.4, 3.0).line((1.8, 9.6), (7.6, 9.6), w=1.7).line((16.4, 9.6), (22.2, 9.6), w=1.7)
    return d.line((12, 9.0), (12, 15.4)).line((8.8, 12.2), (15.2, 12.2))


def energy_drink():
    d = Drawing().line((8.4, 2.8), (15.6, 2.8), (17.4, 5.4), (17.4, 18.8), (15.6, 21.2), (8.4, 21.2), (6.6, 18.8), (6.6, 5.4), closed=True).line((6.8, 5.8), (17.2, 5.8), w=1.6)
    return d.fill((12.9, 8.0), (9.2, 14.2), (11.8, 14.2), (11.1, 18.8), (14.8, 12.4), (12.2, 12.4))


def ammo():
    d = Drawing()
    for x in (4.8, 12, 19.2):
        d.line((x - 1.9, 18), (x - 1.9, 8.6), *bezier((x - 1.9, 8.6), (x - 1.8, 5.2), (x, 3.2)), *bezier((x, 3.2), (x + 1.8, 5.2), (x + 1.9, 8.6)), (x + 1.9, 18), closed=True, w=1.7)
        d.line((x - 1.9, 9.6), (x + 1.9, 9.6), w=1.5).line((x - 2.1, 21), (x + 2.1, 21), w=1.8)
    return d


def red_dot():
    d = Drawing().line((4.8, 16.6), (4.8, 9.4), (8, 5), (16, 5), (19.2, 9.4), (19.2, 16.6), closed=True).line((3, 20.4), (21, 20.4)).line((7, 17), (7, 20)).line((17, 17), (17, 20))
    return d.disc(12, 11.2, 1.5)


def scope_sight():
    d = Drawing().frame(1.8, 7.8, 6.0, 15.0, 1).frame(17.6, 6.4, 22.2, 16.4, 1).line((6.2, 9.4), (17.4, 9.4)).line((6.2, 13.4), (17.4, 13.4))
    return d.line((10, 9.2), (10, 6), (14, 6), (14, 9.2)).line((8.6, 13.6), (8.6, 18.6)).line((15.2, 13.6), (15.2, 18.6)).line((6, 18.8), (17.8, 18.8))


def suppressor():
    d = Drawing().frame(6.6, 8, 22, 16, 2).frame(2, 10, 6.6, 14, 0.4)
    for x in (10.8, 14.4, 18):
        d.line((x, 10.8), (x, 13.2), w=1.8)
    return d


def grip():
    d = Drawing().frame(2.8, 3.4, 21.2, 7.6, 1).line((8.4, 7.8), (8.4, 18.4), *arc_points(12, 18, 3.6, 180, 0), (15.6, 7.8))
    for y in (11.6, 14.8, 18):
        d.line((11, y), (13, y), w=1.6)
    return d


def magazine():
    d = Drawing().line((7.4, 5.4), (14.4, 5.4), *bezier((14.4, 5.4), (14.8, 11.8), (17.8, 18.6)), (10.8, 21.4), *bezier((10.8, 21.4), (7.8, 14.6), (7.4, 5.4)), closed=True)
    return d.line((9.2, 5.0), (9.8, 2.6), (12.4, 2.6), (13, 5.0), w=1.7).line((8.6, 10.6), (14.2, 10.0), w=1.6).line((9.8, 15.4), (15.4, 14.2), w=1.6)


def stock():
    d = Drawing().line((2.8, 8), (13.6, 8.8), (16, 10.4), (16, 13.6), (11.6, 15), (7.4, 18.4), (2.8, 18.8), closed=True).line((16.2, 10.4), (21.6, 10.4), (21.6, 13.4), (16.2, 13.4))
    return d.line((6, 11.6), (6, 15.4), w=1.7)


# ---------------------------------------------------------------------------------------------------------------------
# Menus and system marks.

def pause():
    return Drawing().line((8.4, 5), (8.4, 19), w=2.6).line((15.6, 5), (15.6, 19), w=2.6)


def play():
    return Drawing().line((7.2, 4), (19.4, 12), (7.2, 20), closed=True)


def replay():
    d = Drawing().arc(12, 12.6, 8.4, -140, 170)
    x, y = 12 + 8.4 * math.cos(math.radians(-140)), 12.6 + 8.4 * math.sin(math.radians(-140))
    return d.line((x - 0.4, y - 4.6), (x - 0.2, y + 0.2), (x + 4.6, y + 0.2))


def home():
    return Drawing().line((2.8, 11.4), (12, 3.4), (21.2, 11.4)).line((5.4, 9.6), (5.4, 20.6), (18.6, 20.6), (18.6, 9.6)).line((9.8, 20.4), (9.8, 14.4), (14.2, 14.4), (14.2, 20.4))


def power():
    return Drawing().line((12, 2.8), (12, 11.4)).arc(12, 13, 8.2, -56, 236)


def group():
    d = Drawing().ring(12, 7.6, 3.5).arc(12, 20.6, 6, 180, 360, ry=6)
    d.arc(4.6, 9.0, 2.5, 60, 330, w=1.8).arc(19.4, 9.0, 2.5, -150, 120, w=1.8)
    return d.line(*bezier((1.6, 18.2), (1.8, 15.8), (3.2, 14.8), (4.6, 14.6)), w=1.8).line(*bezier((22.4, 18.2), (22.2, 15.8), (20.8, 14.8), (19.4, 14.6)), w=1.8)


def person():
    return Drawing().ring(12, 7.6, 4.2).arc(12, 21, 7.6, 180, 360, ry=6.4)


def trophy():
    d = Drawing().line((7, 3.4), (17, 3.4), (17, 8.6), *arc_points(12, 8.6, 5, 0, 180), closed=True).line((12, 13.8), (12, 18.6)).line((7.6, 20.6), (16.4, 20.6)).line((9.4, 18.8), (14.6, 18.8), w=1.6)
    d.line((6.8, 5.4), (3.2, 5.4), *bezier((3.2, 5.4), (3.2, 9.4), (5.2, 10.6), (7.2, 10.6)))
    return d.line((17.2, 5.4), (20.8, 5.4), *bezier((20.8, 5.4), (20.8, 9.4), (18.8, 10.6), (16.8, 10.6)))


def medal():
    return Drawing().ring(12, 15, 5.8).line((8.6, 9.8), (5.4, 2.8), (10, 2.8), (12, 7)).line((15.4, 9.8), (18.6, 2.8), (14, 2.8), (12, 7)).fill(*star_points(12, 15.1, 3.3, 1.45))


def hourglass():
    d = Drawing().line((5, 2.8), (19, 2.8)).line((5, 21.2), (19, 21.2)).line((6.8, 3), (6.8, 6.8), (17.2, 17.2), (17.2, 21)).line((17.2, 3), (17.2, 6.8), (6.8, 17.2), (6.8, 21))
    return d.fill((9.2, 19.8), (14.8, 19.8), (12, 16.4))


def touch():
    # A fingertip and the ripple of its tap.
    d = Drawing().arc(10, 8.2, 5.8, 140, 400, w=1.8)
    d.line((9.0, 15.2), (7.2, 13.4), (5.2, 15.2), (9.6, 21.2), (17.4, 21.2), (19.2, 14.6), (18.0, 13.4), (12.2, 12.0), (12.2, 8.4), *arc_points(10.6, 8.2, 1.6, 0, -180), (9.0, 15.2))
    return d


def mouse():
    return Drawing().frame(6.4, 2.8, 17.6, 21.2, 5.6).line((12, 6.6), (12, 10.4))


def keyboard():
    d = Drawing().frame(2, 5.4, 22, 18.6, 2)
    for x in (6, 10, 14, 18):
        d.disc(x, 9.6, 1.1)
    return d.line((7.4, 14.4), (16.6, 14.4))


def leaderboard():
    return Drawing().line((3, 20.4), (21, 20.4)).frame(9, 4.4, 15, 20.2, 0.8).line((9, 11), (4, 11), (4, 20.2)).line((15, 13.8), (20, 13.8), (20, 20.2))


def spectate():
    top = bezier((1.8, 12), (6.4, 3.4), (17.6, 3.4), (22.2, 12))
    return Drawing().line(*top, *[(x, 24 - y) for x, y in reversed(top)], closed=True).ring(12, 12, 3.4)


def timer():
    return Drawing().ring(12, 13.4, 8).line((12, 9), (12, 13.6), (15, 15.6)).line((9.4, 2.4), (14.6, 2.4))


def previous():
    return Drawing().line((15, 5), (8, 12), (15, 19), w=2.2)


def following():
    return Drawing().line((9, 5), (16, 12), (9, 19), w=2.2)


def flag():
    return Drawing().line((5.4, 2.8), (5.4, 21.4)).line((5.4, 4.2), (19.4, 4.2), (16, 9), (19.4, 13.8), (5.4, 13.8))


def zoom_in():
    return Drawing().ring(10.6, 10.6, 7.4).line((16.2, 16.2), (21.4, 21.4)).line((10.6, 7.6), (10.6, 13.6)).line((7.6, 10.6), (13.6, 10.6))


def settings():
    # Two sliders: what the screen behind it is made of.
    d = Drawing()
    for y, knob in ((6, 15.4), (12, 8.2), (18, 14)):
        d.line((3, y), (21, y)).disc(knob, y, 3.4, cut=True).ring(knob, y, 2.3)
    return d


def lock():
    return Drawing().frame(4.6, 10.4, 19.4, 21, 2).line((7.8, 10.2), (7.8, 7), *arc_points(12, 7, 4.2, 180, 360), (16.2, 10.2)).line((12, 14.4), (12, 17))


def pointer(degrees):
    return lambda: Drawing().turned(degrees).fill((12, 6.6), (18.4, 16.4), (5.6, 16.4))


def add():
    return Drawing().line((12, 4.4), (12, 19.6)).line((4.4, 12), (19.6, 12))


def close():
    return Drawing().line((5.6, 5.6), (18.4, 18.4), w=2.2).line((18.4, 5.6), (5.6, 18.4), w=2.2)


def check():
    return Drawing().line((4.4, 12.6), (9.6, 17.8), (19.8, 6.8), w=2.2)


def leave():
    return Drawing().line((14, 3.4), (4.4, 3.4), (4.4, 20.6), (14, 20.6)).line((9.6, 12), (20.6, 12)).arrowhead(21, 12, 0, 4.8)


def distance():
    # A ruler.
    d = Drawing().frame(1.8, 7.6, 22.2, 16.4, 1.2)
    for x, y in ((6, 11), (10, 12.4), (14, 11), (18, 12.4)):
        d.line((x, 7.8), (x, y), w=1.7)
    return d


def world():
    # A mountain: the world itself, for a fall.
    return Drawing().line((1.8, 19.6), (9.2, 6), (16.6, 19.6), closed=True).line((13.4, 13.4), (16.2, 9.4), (22.2, 19.6), (16.8, 19.6))


def map_sheet():
    d = Drawing().line((2.6, 5.6), (8.8, 3.2), (15.2, 5.6), (21.4, 3.2), (21.4, 18.4), (15.2, 20.8), (8.8, 18.4), (2.6, 20.8), closed=True)
    return d.line((8.8, 3.6), (8.8, 18.2), w=1.8).line((15.2, 5.8), (15.2, 20.4), w=1.8)


def heading():
    # You on the map: a blade pointing the way you face. Solid, so it reads at any size.
    return Drawing().fill((12, 1.8), (20, 21.4), (12, 17.2), (4, 21.4))


def pin():
    d = Drawing().line(*bezier((12, 21.6), (7.2, 16.4), (4.6, 13.2), (4.6, 9.6)), *arc_points(12, 9.6, 7.4, 180, 360), *bezier((19.4, 9.6), (19.4, 13.2), (16.8, 16.4), (12, 21.6)), closed=True)
    return d.ring(12, 9.6, 2.6)


def down():
    # Knocked down: a figure fallen back on one hand.
    d = Drawing().ring(6.6, 8.6, HEAD).line((8.6, 12.4), (13.4, 16.6), (17.2, 13.2), (20.8, 19.4)).line((8.4, 12.6), (4.6, 19.4)).line((2.6, 21.4), (21.4, 21.4), w=1.6)
    return d


def canopy():
    # The parachute from the front: a full wing, its lines, and the player hanging in them.
    d = Drawing().fill(*(arc_points(12, 13.4, 11.4, -168, -12, ry=11.6) + arc_points(12, 14.6, 9.0, -24, -156, ry=7.4)))
    for degrees in (-134, -105, -75, -46):
        a = math.radians(degrees)
        d.line((12 + 6.0 * math.cos(a), 13.4 + 6.0 * math.sin(a)), (12 + 13.0 * math.cos(a), 13.4 + 13.0 * math.sin(a)), w=0.9, cut=True)
    d.line((2.6, 10.2), (11.2, 16.2), w=1.4).line((21.4, 10.2), (12.8, 16.2), w=1.4).line((8.6, 7.4), (11.6, 15.6), w=1.2).line((15.4, 7.4), (12.4, 15.6), w=1.2)
    return d.disc(12, 16.4, 1.9).limb(((12, 18.6), 3.4), ((12, 21.4), 2.6))


def descend():
    # Down, fast: two solid chevrons.
    return Drawing().line((4.4, 4.6), (12, 11.6), (19.6, 4.6), w=3.4).line((4.4, 12.4), (12, 19.4), (19.6, 12.4), w=3.4)


def aircraft():
    # The transport from above, nose up: high straight wings with an engine on each, and a wide tail.
    d = Drawing().limb(((12, 3.4), 2.6), ((12, 8.0), 3.4), ((12, 15.0), 3.0), ((12, 21.0), 1.6))
    d.fill((12, 7.6), (22.8, 9.4), (22.8, 11.6), (12, 12.6), (1.2, 11.6), (1.2, 9.4))
    d.limb(((7.0, 6.4), 2.0), ((7.0, 11.4), 1.8)).limb(((17.0, 6.4), 2.0), ((17.0, 11.4), 1.8))
    return d.fill((12, 18.2), (17.4, 19.6), (17.4, 21.4), (12, 21.8), (6.6, 21.4), (6.6, 19.6))


def warning():
    # A solid triangle with its corners cut, the mark cut out of it.
    d = Drawing().fill((10.6, 2.6), (13.4, 2.6), (23.0, 19.2), (21.6, 21.6), (2.4, 21.6), (1.0, 19.2))
    return d.fill((10.7, 8.0), (13.3, 8.0), (12.8, 15.0), (11.2, 15.0), cut=True).disc(12, 17.9, 1.35, cut=True)


def skydive():
    # Out of the aircraft: one foot still on the ramp's edge, the other already over nothing.
    d = Drawing().line((1.6, 16.4), (9.4, 16.4), (9.4, 21.8))
    d.ring(14.0, 4.0, HEAD).line((13.0, 8.4), (11.8, 12.6), (8.8, 16.2)).line((11.8, 12.6), (16.4, 13.8), (17.8, 19.2))
    return d.line((8.4, 11.6), (9.4, 8.6), (13.0, 8.4), (16.2, 10.0), (19.2, 8.4))


def way_to():
    return Drawing().fill((12, 1.6), (21.6, 12.4), (15.4, 12.4), (15.4, 22.2), (8.6, 22.2), (8.6, 12.4), (2.4, 12.4))


def landing():
    # The ring on the ground under the canopy, as the picture shows it.
    return Drawing().ring(12, 12, 9.2, w=3.4).disc(12, 12, 2.7)


def bolt():
    return Drawing().fill((13.8, 2), (5, 13.4), (11, 13.4), (9.6, 22), (19, 10), (12.8, 10))


def revive():
    # The health heart with a plus in it: what a teammate on the ground needs.
    return health().line((12, 10.2), (12, 16)).line((9.1, 13.1), (14.9, 13.1))


def sound():
    d = Drawing().line((3, 9), (7, 9), (12, 4.6), (12, 19.4), (7, 15), (3, 15), closed=True)
    return d.arc(12.4, 12, 4.2, -48, 48).arc(12.4, 12, 8.2, -48, 48)


def display():
    return Drawing().frame(2.6, 4, 21.4, 16.8, 1.4).line((12, 16.8), (12, 20.6)).line((7.6, 20.8), (16.4, 20.8))


def layout():
    # A control inside the screen's corners: where each button stands.
    d = Drawing().line((2.8, 8), (2.8, 3.8), (7, 3.8)).line((17, 3.8), (21.2, 3.8), (21.2, 8))
    return d.line((21.2, 16), (21.2, 20.2), (17, 20.2)).line((7, 20.2), (2.8, 20.2), (2.8, 16)).ring(12, 12, 3.6)


# ---------------------------------------------------------------------------------------------------------------------
# The wordmark's letters: one weight, every corner cut at 45 degrees like the octagons of the controls, and a slash of
# daylight through the O and the V: the veil. Drawn on a 24-tall grid; the width is each letter's own.

LETTER_STEM = 4.4
LETTER_CUT = 5.0


def letter_i():
    return Drawing().fill((0, 2), (4.4, 2), (4.4, 22), (0, 22)), 4.4


def letter_r():
    d = Drawing().fill((0, 2), (12.0, 2), (16.6, 6.6), (16.6, 10.4), (12.6, 14.4), (17.4, 22), (12.2, 22), (7.8, 14.8), (4.4, 14.8), (4.4, 22), (0, 22))
    return d.fill((4.4, 6.0), (10.4, 6.0), (12.2, 7.8), (12.2, 9.2), (10.4, 10.9), (4.4, 10.9), cut=True), 17.4


def letter_o():
    d = Drawing().fill((5.8, 2), (14.2, 2), (20, 7.8), (20, 16.2), (14.2, 22), (5.8, 22), (0, 16.2), (0, 7.8))
    d.fill((7.6, 6.2), (12.4, 6.2), (15.6, 9.4), (15.6, 14.6), (12.4, 17.8), (7.6, 17.8), (4.4, 14.6), (4.4, 9.4), cut=True)
    return d.line((-1, 19.6), (21, 4.4), w=1.7, cut=True), 20.0


def letter_n():
    return Drawing().fill((0, 2), (4.8, 2), (13.0, 14.4), (13.0, 2), (17.4, 2), (17.4, 22), (12.6, 22), (4.4, 9.6), (4.4, 22), (0, 22)), 17.4


def letter_v():
    d = Drawing().fill((0, 2), (4.8, 2), (10.0, 16.2), (15.2, 2), (20, 2), (12.4, 22), (7.6, 22))
    return d, 20.0


def letter_e():
    return Drawing().fill((0, 2), (15.0, 2), (15.0, 6.2), (4.4, 6.2), (4.4, 9.9), (12.6, 9.9), (12.6, 14.0), (4.4, 14.0), (4.4, 17.8), (15.0, 17.8), (15.0, 22), (0, 22)), 15.0


def letter_l():
    return Drawing().fill((0, 2), (4.4, 2), (4.4, 17.8), (14.4, 17.8), (14.4, 22), (0, 22)), 14.4


# Codepoints follow this order from U+F300; append new icons at the end so existing codepoints never move.
ICONS = [
    ("fire", fire), ("scope", scope), ("crouch", crouch), ("jump", jump), ("reload", reload), ("medkit", medkit),
    ("pick_up", pick_up), ("swap", swap), ("health", health), ("armor", armor), ("sprint", sprint),
    ("rifle", rifle), ("pistol", pistol), ("smg", smg), ("headshot", headshot), ("kill", kill),
    ("prone", prone), ("grenade", grenade), ("backpack", backpack),
    ("iron", iron), ("veil", veil), ("mail", mail), ("friends", friends), ("store", store), ("armory", armory),
    ("operator", operator), ("veil_pass", veil_pass), ("missions", missions), ("event", event), ("rank", rank),
    ("clan", clan), ("turntable", turntable), ("wave", wave), ("salute", salute), ("cheer", cheer), ("spar", spar),
    ("invite", invite), ("chat", chat), ("manual", manual),
    ("helmet", helmet), ("shotgun", shotgun), ("dmr", dmr), ("sniper", sniper), ("smoke", smoke), ("flash", flash),
    ("incendiary", incendiary), ("bandage", bandage), ("first_aid", first_aid), ("energy_drink", energy_drink),
    ("ammo", ammo), ("red_dot", red_dot), ("scope_sight", scope_sight), ("suppressor", suppressor), ("grip", grip),
    ("magazine", magazine), ("stock", stock),
    ("pause", pause), ("play", play), ("replay", replay), ("home", home), ("power", power), ("group", group),
    ("person", person), ("trophy", trophy), ("medal", medal), ("hourglass", hourglass), ("touch", touch),
    ("mouse", mouse), ("keyboard", keyboard), ("leaderboard", leaderboard), ("spectate", spectate), ("timer", timer),
    ("previous", previous), ("next", following), ("flag", flag), ("zoom_in", zoom_in), ("settings", settings),
    ("lock", lock), ("arrow_up", pointer(0)), ("arrow_down", pointer(180)), ("arrow_left", pointer(-90)),
    ("arrow_right", pointer(90)), ("add", add), ("close", close), ("check", check), ("leave", leave),
    ("distance", distance), ("world", world), ("map", map_sheet), ("heading", heading), ("pin", pin), ("down", down),
    ("bolt", bolt), ("revive", revive), ("sound", sound), ("display", display), ("layout", layout),
    ("canopy", canopy), ("descend", descend), ("aircraft", aircraft), ("warning", warning),
    ("skydive", skydive), ("way_to", way_to), ("landing", landing), ("vault", vault), ("stand", stand),
    ("open_crate", open_crate),
]

# The wordmark's letters have codepoints of their own, clear of the icons, and their own widths.
FIRST_LETTER_CODEPOINT = 0xF3E0
LETTER_GAP = 4.6
LETTERS = [("letter_i", letter_i), ("letter_r", letter_r), ("letter_o", letter_o), ("letter_n", letter_n), ("letter_v", letter_v),
           ("letter_e", letter_e), ("letter_l", letter_l)]


# ---------------------------------------------------------------------------------------------------------------------
# Tracing: the mask's edge as closed contours, by marching squares.

LEVEL = 127.5
# In mask pixels: points closer to the line between their neighbours than this are dropped.
SIMPLIFY = 0.22


def trace(mask):
    """Closed contours of the area above LEVEL, the filled side on the right of the direction of travel."""
    grid = np.pad(mask, 1)
    inside = grid > LEVEL
    code = inside[:-1, :-1] * 1 + inside[:-1, 1:] * 2 + inside[1:, 1:] * 4 + inside[1:, :-1] * 8
    rows, columns = np.nonzero((code > 0) & (code < 15))

    def crossing(ax, ay, bx, by):
        a, b = grid[ay, ax], grid[by, bx]
        t = float((LEVEL - a) / (b - a))
        return (ax + (bx - ax) * t, ay + (by - ay) * t)

    # Edges of a cell: 0 top, 1 right, 2 bottom, 3 left. Each case lists (from, to) with the inside on the right.
    cases = {1: [(0, 3)], 2: [(1, 0)], 3: [(1, 3)], 4: [(2, 1)], 5: [(0, 3), (2, 1)], 6: [(2, 0)], 7: [(2, 3)], 8: [(3, 2)], 9: [(0, 2)],
             10: [(1, 0), (3, 2)], 11: [(1, 2)], 12: [(3, 1)], 13: [(0, 1)], 14: [(3, 0)]}
    following_edge = {}
    points = {}
    for y, x in zip(rows.tolist(), columns.tolist()):
        # A cell's edge is named by the grid line it lies on, so two neighbours share the name.
        names = {0: (x, y, 0), 1: (x + 1, y, 1), 2: (x, y + 1, 0), 3: (x, y, 1)}
        ends = {0: (x, y, x + 1, y), 1: (x + 1, y, x + 1, y + 1), 2: (x, y + 1, x + 1, y + 1), 3: (x, y, x, y + 1)}
        for start, end in cases[int(code[y, x])]:
            following_edge[names[start]] = names[end]
            for edge in (start, end):
                if names[edge] not in points:
                    points[names[edge]] = crossing(*ends[edge])
    contours = []
    while following_edge:
        first = next(iter(following_edge))
        contour, name = [], first
        while name in following_edge:
            contour.append(points[name])
            name = following_edge.pop(name)
        contours.append([(x - 1, y - 1) for x, y in contour])
    return contours


def simplify(points, tolerance):
    """Douglas-Peucker on a closed contour, split at its two farthest points."""
    def reduce(part):
        keep = [False] * len(part)
        keep[0] = keep[-1] = True
        stack = [(0, len(part) - 1)]
        array = np.asarray(part)
        while stack:
            low, high = stack.pop()
            if high - low < 2:
                continue
            a, b = array[low], array[high]
            direction = b - a
            length = math.hypot(direction[0], direction[1])
            between = array[low + 1:high] - a
            if length < 1e-9:
                away = np.hypot(between[:, 0], between[:, 1])
            else:
                away = np.abs(between[:, 0] * direction[1] - between[:, 1] * direction[0]) / length
            index = int(np.argmax(away))
            if away[index] > tolerance:
                middle = low + 1 + index
                keep[middle] = True
                stack += [(low, middle), (middle, high)]
        return [point for point, kept in zip(part, keep) if kept]

    array = np.asarray(points)
    far = int(np.argmax(np.hypot(array[:, 0] - array[0, 0], array[:, 1] - array[0, 1])))
    return reduce(points[:far + 1])[:-1] + reduce(points[far:] + points[:1])[:-1]


def signed_area(contour):
    return sum(x1 * y2 - x2 * y1 for (x1, y1), (x2, y2) in zip(contour, contour[1:] + contour[:1])) / 2


def glyph_from(drawing):
    pen = TTGlyphPen(None)
    scale = UNITS_PER_EM / MASK
    for contour in trace(drawing.mask()):
        if abs(signed_area(contour)) < 6:
            continue
        points = []
        for x, y in simplify(contour, SIMPLIFY):
            # The mask samples pixel centres; the font's y points up from the baseline.
            point = (round((x + 0.5) * scale), round(UNITS_PER_EM - (y + 0.5) * scale))
            if not points or point != points[-1]:
                points.append(point)
        if len(points) < 3:
            continue
        pen.moveTo(points[0])
        for point in points[1:]:
            pen.lineTo(point)
        pen.closePath()
    return pen.glyph()


def main():
    names = [".notdef"]
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    widths = {".notdef": UNITS_PER_EM}
    cmap = {}
    for index, (name, draw) in enumerate(ICONS):
        names.append(name)
        glyphs[name] = glyph_from(draw())
        widths[name] = UNITS_PER_EM
        cmap[FIRST_CODEPOINT + index] = name
    for index, (name, draw) in enumerate(LETTERS):
        drawing, width = draw()
        names.append(name)
        glyphs[name] = glyph_from(drawing)
        widths[name] = round((width + LETTER_GAP) * UNITS_PER_EM / GRID)
        cmap[FIRST_LETTER_CODEPOINT + index] = name

    font = FontBuilder(UNITS_PER_EM, isTTF=True)
    font.setupGlyphOrder(names)
    font.setupCharacterMap(cmap)
    font.setupGlyf(glyphs)
    glyf = font.font["glyf"]
    font.setupHorizontalMetrics({name: (widths[name], getattr(glyf[name], "xMin", 0)) for name in names})
    font.setupHorizontalHeader(ascent=UNITS_PER_EM, descent=0)
    font.setupNameTable({"familyName": "Ironveil Game Icons", "styleName": "Regular"})
    font.setupOS2(sTypoAscender=UNITS_PER_EM, sTypoDescender=0, sTypoLineGap=0, usWinAscent=UNITS_PER_EM, usWinDescent=0)
    font.setupPost()
    OUTPUT_FOLDER.mkdir(parents=True, exist_ok=True)
    font.save(str(OUTPUT_FOLDER / "GameIcons.ttf"))
    (OUTPUT_FOLDER / "GameIcons.codepoints").write_text("".join("%s %x\n" % (name, cp) for cp, name in sorted(cmap.items())), encoding="utf-8")
    print("wrote %s (%d icons, %d letters)" % (OUTPUT_FOLDER / "GameIcons.ttf", len(ICONS), len(LETTERS)))


if __name__ == "__main__":
    main()
