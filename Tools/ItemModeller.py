"""The modeller behind BuildWeapons.py and BuildItems.py: hard-surface and cloth parts with bevelled edges, every face laid
out on a sheet of its own model's, and the sheet painted from the model itself.

A Model is parts (extruded outlines, turned parts, lofts, bars), each face of them a Chart: a rectangle measured in
centimetres that details are put on (cuts, screws, ribs, lettering, stitches) in those centimetres. A Sheet packs the
charts of several models into one square, bakes how much sky every spot sees (depth maps from many sides), finds the edges
hands and slings rub, and paints each stuff by all of that: colour, roughness, bareness of metal and a height that becomes
the normal map.

Written out for IronveilItemModels.cpp under Local/Sources/Made/Items: <sheet>_color.png (roughness in alpha),
<sheet>_normal.png, <sheet>_mask.png (sky, metal), <sheet>.txt (its side in centimetres, its models), Grain.png (save_grain)
and a .mesh per model:
    'IVIM' int32 version, int32 corners, int32 triangles, int32 triangles of the second section (glass, last),
    int32 sockets, then per corner position, normal, uv, tangent, sign (float32 x 12), the triangles (int32 x 3), and per
    socket its name (32 bytes) and position (float32 x 3).

Centimetres; x right (or along an item), y forward along a barrel, z up. `render` draws a model in numpy, to judge a shape
without the engine.
"""
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from BuildVehicles import smooth_normals, step  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
OUT = os.path.join(ROOT, 'Local', 'Sources', 'Made', 'Items')
FONTS = os.path.join(ROOT, 'Content', 'UI', 'Fonts')
#: Pixels kept round every chart, painted on past its edge, so smaller mips never mix in a neighbour.
MARGIN = 4


# ---------------------------------------------------------------------------------------------------------------------
# Flat shapes on a chart: how far (cm) a spot lies outside one, negative inside.

def rect(a0, b0, a1, b1, r=0.0):
    ca, cb, ha, hb = (a0 + a1) / 2, (b0 + b1) / 2, abs(a1 - a0) / 2 - r, abs(b1 - b0) / 2 - r

    def far(a, b):
        da, db = np.abs(a - ca) - ha, np.abs(b - cb) - hb
        return np.hypot(np.maximum(da, 0), np.maximum(db, 0)) + np.minimum(np.maximum(da, db), 0) - r
    return far


def disc(a0, b0, r):
    return lambda a, b: np.hypot(a - a0, b - b0) - r


def ring(a0, b0, r, width):
    return lambda a, b: np.abs(np.hypot(a - a0, b - b0) - r) - width / 2


def line(points, width):
    points = np.asarray(points, float)

    def far(a, b):
        out = None
        for p, q in zip(points[:-1], points[1:]):
            along = q - p
            t = np.clip(((a - p[0]) * along[0] + (b - p[1]) * along[1]) / max(along @ along, 1e-9), 0, 1)
            d = np.hypot(a - p[0] - t * along[0], b - p[1] - t * along[1])
            out = d if out is None else np.minimum(out, d)
        return out - width / 2
    return far


def poly(points):
    points = np.asarray(points, float)

    def far(a, b):
        d = np.full(a.shape, 1e9)
        inside = np.zeros(a.shape, bool)
        for p, q in zip(points, np.roll(points, -1, 0)):
            along = q - p
            t = np.clip(((a - p[0]) * along[0] + (b - p[1]) * along[1]) / max(along @ along, 1e-9), 0, 1)
            d = np.minimum(d, np.hypot(a - p[0] - t * along[0], b - p[1] - t * along[1]))
            crosses = (p[1] > b) != (q[1] > b)
            with np.errstate(divide='ignore', invalid='ignore'):
                inside ^= crosses & (a < along[0] * (b - p[1]) / (along[1] if along[1] else 1e-9) + p[0])
        return np.where(inside, -d, d)
    return far


def turned(shape, a0, b0, degrees):
    c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
    return lambda a, b: shape(a0 + (a - a0) * c + (b - b0) * s, b0 - (a - a0) * s + (b - b0) * c)


def without(shape, hole):
    return lambda a, b: np.maximum(shape(a, b), -hole(a, b))


def both(one, other):
    return lambda a, b: np.minimum(one(a, b), other(a, b))


EVERYWHERE = lambda a, b: np.full(a.shape, -1.0)  # noqa: E731


# ---------------------------------------------------------------------------------------------------------------------
# Stuffs: what a surface is made of and its colour (sRGB 0..1). `wear` is how much its edges have been rubbed.

class Stuff:
    def __init__(self, kind, color, wear=1.0, **more):
        self.kind, self.color, self.wear, self.more = kind, np.asarray(color, float), wear, more

    def but(self, **changes):
        out = Stuff(self.kind, self.color, self.wear, **self.more)
        for key, value in changes.items():
            if key in ('kind', 'color', 'wear'):
                setattr(out, key, np.asarray(value, float) if key == 'color' else value)
            else:
                out.more[key] = value
        return out


GUNMETAL = Stuff('steel', (0.262, 0.270, 0.285))
BLACKENED = Stuff('steel', (0.190, 0.196, 0.208))
ALLOY = Stuff('steel', (0.225, 0.230, 0.240))
BARE = Stuff('bare', (0.62, 0.62, 0.61))
BRASS = Stuff('bare', (0.78, 0.60, 0.30))
COPPER = Stuff('bare', (0.72, 0.45, 0.30))
POLYMER = Stuff('polymer', (0.170, 0.173, 0.178))
RUBBER = Stuff('rubber', (0.125, 0.125, 0.128), 0.3)
HOLE = Stuff('hole', (0.035, 0.035, 0.038), 0.0)
LENS = Stuff('lens', (0.05, 0.07, 0.10), 0.0)
BLACK_CLOTH = Stuff('cloth', (0.165, 0.168, 0.175), 0.5)
WHITE_PLASTIC = Stuff('plastic', (0.80, 0.80, 0.77), 0.6)
CARD = Stuff('card', (0.62, 0.50, 0.35))
PAPER = Stuff('card', (0.86, 0.85, 0.80), 0.4)


def paint(color, wear=1.0, **more):
    return Stuff('paint', color, wear, **more)


def cloth(color, wear=0.5, **more):
    return Stuff('cloth', color, wear, **more)


def webbing(color, wear=0.6, **more):
    return Stuff('webbing', color, wear, **more)


# ---------------------------------------------------------------------------------------------------------------------
# Charts: a flat piece of the sheet and what is put on it.

class Chart:
    """low..high in centimetres (a to the right, b up, or along and across), its stuff and how finely it is painted."""

    def __init__(self, low, high, stuff, scale=1.0):
        self.low, self.high, self.stuff, self.scale = np.asarray(low, float), np.asarray(high, float), stuff, scale
        self.ops = []
        self.place = None
        self.start = self.ahead = self.outward = None

    def along(self, a, b):
        """On an extrusion's wall: how far along it a point of the outline's plane lies."""
        return float((np.array([a, b], float) - self.start) @ self.ahead)

    def _add(self, kind, *values, **more):
        self.ops.append((kind, values, more))
        return self

    def cut(self, shape, depth, soft=0.06):
        """Pressed in (cm), its sides `soft` wide."""
        return self._add('height', shape, -depth, soft)

    def lift(self, shape, height, soft=0.06):
        return self._add('height', shape, height, soft)

    def lay(self, shape, stuff):
        """Made of something else there."""
        return self._add('stuff', shape, stuff)

    def ink(self, shape, color, strength=1.0, worn=0.35):
        """Printed or painted on, worn off in spots."""
        return self._add('ink', shape, np.asarray(color, float), strength, worn)

    def shade(self, shape, amount, soft=0.3):
        """Darker there, fading over `soft`: what a shape above it hides."""
        return self._add('shade', shape, amount, soft)

    def text(self, words, a, b, size, color=None, depth=0.0, turn=0.0, font='BarlowSemiCondensed-Bold.ttf', anchor='mm', flip=False, worn=0.35, strength=1.0):
        """Letters `size` high (cm) at a, b, printed in `color` or engraved `depth` deep."""
        return self._add('text', words, (a, b), size, None if color is None else np.asarray(color, float), depth, turn, font, anchor, flip, worn, strength)

    def screw(self, a, b, r, kind='hex', stuff=None):
        self.lay(disc(a, b, r), stuff or BLACKENED)
        self.lift(disc(a, b, r * 0.93), 0.035, 0.03).cut(ring(a, b, r * 1.08, r * 0.24), 0.05, 0.03)
        if kind == 'hex':
            hexagon = [(a + r * 0.5 * np.cos(np.radians(60 * k + 17)), b + r * 0.5 * np.sin(np.radians(60 * k + 17))) for k in range(6)]
            self.cut(poly(hexagon), 0.09, 0.02).lay(poly(hexagon), HOLE)
        elif kind == 'slot':
            slot = turned(rect(a - r, b - r * 0.13, a + r, b + r * 0.13), a, b, 31)
            self.cut(slot, 0.07, 0.02)
        elif kind == 'cross':
            for degrees in (24, 114):
                self.cut(turned(rect(a - r * 0.55, b - r * 0.12, a + r * 0.55, b + r * 0.12), a, b, degrees), 0.07, 0.02)
        return self

    def pin(self, a, b, r, stuff=None):
        self.lay(disc(a, b, r), stuff or BLACKENED.but(wear=1.6))
        return self.cut(ring(a, b, r * 1.05, r * 0.3), 0.035, 0.03).lift(disc(a, b, r * 0.8), 0.02, r * 0.5)

    def ribs(self, shape, pitch, depth, degrees=0.0, share=0.5, shift=0.0):
        """Raised bars across the direction `degrees`, `share` of the pitch wide."""
        return self._add('ribs', shape, pitch, depth, degrees, share, shift)

    def knurl(self, shape, pitch, depth, degrees=30.0):
        return self._add('ribs', shape, pitch, depth, degrees, 0.5, 0.0)._add('ribs', shape, pitch, depth, -degrees, 0.5, 0.0)

    def stipple(self, shape, pitch=0.12, depth=0.02):
        """A moulded grip's fine pebbling."""
        return self._add('stipple', shape, pitch, depth)

    def stitch(self, points, color, spacing=0.42, width=0.07):
        """A sewn line: thread in dashes sunk into a pucker."""
        return self._add('stitch', np.asarray(points, float), np.asarray(color, float), spacing, width)

    def molle(self, a0, b0, a1, b1, stuff, rows, pitch=3.8, height=2.5, sew=(0.3, 0.3, 0.3)):
        """Rows of webbing sewn down every `pitch` along a, spread evenly over b."""
        gap = ((b1 - b0) - rows * height) / max(rows - 1, 1)
        for row in range(rows):
            low = b0 + row * (height + gap)
            band = rect(a0, low, a1, low + height, 0.1)
            self.shade(rect(a0 - 0.1, low - 0.25, a1 + 0.1, low + height), 0.55, 0.25).lay(band, stuff).lift(band, 0.12, 0.08)
            for at in np.arange(a0 + 0.35, a1, pitch):
                self.stitch([(at, low + 0.15), (at, low + height - 0.15)], sew, 0.25, 0.09)
                self.cut(line([(at, low), (at, low + height)], 0.25), 0.07, 0.25)
        return self


# ---------------------------------------------------------------------------------------------------------------------
# Outlines.

def rounded(points, radius, steps=3):
    """An outline with its corners cut round; a radius per corner or one for all (0 keeps a corner)."""
    points = np.asarray(points, float)
    radius = np.broadcast_to(radius, (len(points),))
    out = []
    for i, p in enumerate(points):
        before, after = points[i - 1], points[(i + 1) % len(points)]
        u, v = before - p, after - p
        lu, lv = np.linalg.norm(u), np.linalg.norm(v)
        u, v = u / lu, v / lv
        angle = np.arccos(np.clip(u @ v, -1, 1))
        if radius[i] <= 0 or angle > np.radians(172):
            out.append(p)
            continue
        back = min(radius[i] / np.tan(angle / 2), lu * 0.48, lv * 0.48)
        r = back * np.tan(angle / 2)
        middle = p + (u + v) / np.linalg.norm(u + v) * r / np.sin(angle / 2)
        start, end = p + u * back - middle, p + v * back - middle
        turn = np.arctan2(start[0] * end[1] - start[1] * end[0], start @ end)
        for k in range(steps + 1):
            t = turn * k / steps
            c, s = np.cos(t), np.sin(t)
            out.append(middle + [start[0] * c - start[1] * s, start[0] * s + start[1] * c])
    return np.array(out)


def cross2(p, q):
    return p[..., 0] * q[..., 1] - p[..., 1] * q[..., 0]


def area(points):
    x, y = points[:, 0], points[:, 1]
    return 0.5 * np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y)


def offset(points, amount):
    """An outline moved to its left (inward, counted anticlockwise) by amount, corners mitred."""
    ahead = np.roll(points, -1, 0) - points
    ahead /= np.maximum(np.linalg.norm(ahead, axis=1, keepdims=True), 1e-9)
    left = np.stack([-ahead[:, 1], ahead[:, 0]], 1)
    before = np.roll(left, 1, 0)
    return points + (left + before) / np.maximum(1 + (left * before).sum(1, keepdims=True), 0.35) * amount


def fill(outline, holes=()):
    """Triangles (corner numbers) over an outline counted anticlockwise less its holes counted clockwise."""
    points = [tuple(p) for p in outline]
    numbers = list(range(len(points)))
    everything = list(points)
    for hole in sorted(holes, key=lambda h: -max(p[0] for p in h)):
        base = len(everything)
        everything += [tuple(p) for p in hole]
        start = max(range(len(hole)), key=lambda i: hole[i][0])
        h = np.array(hole[start])
        best, seen = None, None
        for slot in range(len(numbers)):
            v = np.array(everything[numbers[slot]])
            if v[0] < h[0]:
                continue
            distance = np.hypot(*(v - h))
            if best is not None and distance >= best:
                continue
            clear = True
            for i in range(len(numbers)):
                p, q = np.array(everything[numbers[i]]), np.array(everything[numbers[(i + 1) % len(numbers)]])
                if min(np.abs(p - v).max(), np.abs(q - v).max()) < 1e-9:
                    continue
                d1, d2 = cross2(q - p, h - p), cross2(q - p, v - p)
                d3, d4 = cross2(v - h, p - h), cross2(v - h, q - h)
                if d1 * d2 < 0 and d3 * d4 < 0:
                    clear = False
                    break
            if clear:
                best, seen = distance, slot
        inner = [base + (start + k) % len(hole) for k in range(len(hole) + 1)]
        numbers = numbers[:seen + 1] + inner + numbers[seen:]
    everything = np.array(everything)
    out = []
    ring_ = list(numbers)
    guard = 0
    while len(ring_) > 3 and guard < 20000:
        guard += 1
        best = None
        n = len(ring_)
        corners = everything[ring_]
        a, b, c = np.roll(corners, 1, 0), corners, np.roll(corners, -1, 0)
        turn = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
        longest = np.maximum(np.linalg.norm(b - a, axis=1), np.maximum(np.linalg.norm(c - b, axis=1), np.linalg.norm(a - c, axis=1)))
        quality = turn / np.maximum(longest, 1e-9) ** 2
        for i in np.argsort(-quality):
            if turn[i] <= 1e-10:
                break
            pa, pb, pc = a[i], b[i], c[i]
            others = corners
            def side(p, q):
                return (q[0] - p[0]) * (others[:, 1] - p[1]) - (q[1] - p[1]) * (others[:, 0] - p[0])
            inside = (side(pa, pb) >= -1e-10) & (side(pb, pc) >= -1e-10) & (side(pc, pa) >= -1e-10)
            same = (np.abs(others - pa).max(1) < 1e-9) | (np.abs(others - pb).max(1) < 1e-9) | (np.abs(others - pc).max(1) < 1e-9)
            if not (inside & ~same).any():
                best = i
                break
        if best is None:
            # What is left is flat: drop its flattest corner.
            best = int(np.argmin(np.abs(turn)))
            ring_.pop(best)
            continue
        out.append((ring_[(best - 1) % n], ring_[best], ring_[(best + 1) % n]))
        ring_.pop(best)
    if len(ring_) == 3:
        out.append(tuple(ring_))
    return np.array(out, int).reshape(-1, 3), everything


# ---------------------------------------------------------------------------------------------------------------------
# Models.

AXES = {'x': np.array([[0, 1, 0], [0, 0, 1], [1, 0, 0]], float), 'y': np.array([[1, 0, 0], [0, 0, 1], [0, 1, 0]], float), 'z': np.array([[1, 0, 0], [0, 1, 0], [0, 0, 1]], float)}


class Faces:
    """What a part's maker gives back: its charts by name, to put details on."""

    def __init__(self, **charts):
        self.__dict__.update(charts)

    def wall(self, a, b):
        """An extrusion's wall that looks toward (a, b) in the outline's plane; the longest of those that do."""
        toward = np.array([a, b], float) / np.hypot(a, b)
        return max(self.walls, key=lambda c: (round(float(c.outward @ toward), 1), c.high[0]))


class Part:
    def __init__(self, points, uv, chart, crease, glass, group, baked=True):
        self.points, self.uv, self.chart, self.crease, self.glass, self.group, self.baked = points, uv, chart, crease, glass, group, baked
        # Only in the piece that comes off (Model.comes_off), never in the whole model.
        self.apart = False


class Model:
    def __init__(self, name):
        self.name, self.parts, self.charts, self.sockets, self.groups = name, [], [], {}, 0
        self.fineness = 1.0
        self.favours = ()
        self.pieces = {}

    def chart(self, low, high, stuff, scale=1.0):
        out = Chart(low, high, stuff, scale * self.fineness)
        self.charts.append(out)
        return out

    def _put(self, points, uv, chart, crease, group, out=None, glass=False):
        """Triangles, turned to face `out` (one direction, or one per triangle)."""
        points, uv = np.asarray(points, float).reshape(-1, 3, 3), np.asarray(uv, float).reshape(-1, 3, 2)
        cross = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
        keep = np.linalg.norm(cross, axis=1) > 1e-7
        points, uv, cross = points[keep], uv[keep], cross[keep]
        if out is not None:
            out = np.broadcast_to(np.asarray(out, float), (len(keep), 3))[keep]
            wrong = (cross * out).sum(1) < 0
            points[wrong] = points[wrong][:, [0, 2, 1]]
            uv[wrong] = uv[wrong][:, [0, 2, 1]]
        if len(points):
            self.parts.append(Part(points, uv, chart, crease, glass, group))

    def _halves(self, points, uv, out, second, chart, crease, group, glass=False):
        """Rows of triangles round a part. Those `second` wear the first half's painting: painted from both, the two would mix."""
        for half in (~second, second):
            if half.any():
                before = len(self.parts)
                self._put(points[:, half], uv[:, half], chart, crease, group, out[:, half].reshape(-1, 3), glass)
                for part in self.parts[before:]:
                    part.baked = half is not second

    def _group(self):
        self.groups += 1
        return self.groups

    # -- Extruded outlines.

    def extrude(self, outline, low, high, stuff, bevel=0.08, holes=(), axis='x', edge=None, shared=True, caps=(True, True), crease=50.0, scale=1.0, walls=None, wall_scale=None, glass=False):
        """
        An outline pushed along an axis from low to high with bevelled rims: for 'x' it is drawn in (y, z), for 'y' in
        (x, z), for 'z' in (x, y). `edge` rounds the rims in steps of (inset, drop); `shared` lets both ends wear one
        chart, mirrored. Gives back .high and .low (the ends' charts, in the outline's own centimetres) and .walls, one
        chart for each smooth run of the outline from its first corner on: a along the outline, b along the axis.
        """
        turn = AXES[axis]
        loops = [np.asarray(outline, float)] + [np.asarray(h, float) for h in holes]
        loops = [p if (area(p) > 0) == (i == 0) else p[::-1] for i, p in enumerate(loops)]
        edge = edge or [(0.0, bevel), (bevel, 0.0)] if bevel > 0 or edge else [(0.0, 0.0)]
        group = self._group()
        walls = walls or stuff
        room = max(drop - inset for inset, drop in edge) + 0.02
        flat_low, flat_high = loops[0].min(0) - room, loops[0].max(0) + room
        ends = {}
        for sign, at, wanted in ((1, high, caps[1]), (-1, low, caps[0])):
            if sign == 1 or not shared or not caps[1]:
                chart = self.chart(flat_low, flat_high, stuff, scale) if wanted or len(edge) > 1 else None
            ends[sign] = chart
            if chart is None:
                continue
            first = len(self.parts)
            rows = [[np.concatenate([offset(p, inset), np.full((len(p), 1), at - sign * drop)], 1) for inset, drop in edge] for p in loops]
            flats = [[offset(p, inset - drop) for inset, drop in edge] for p in loops]
            for loop, flat in zip(rows, flats):
                for k in range(len(edge) - 1):
                    a, b = loop[k], loop[k + 1]
                    ua, ub = flat[k], flat[k + 1]
                    quad = np.stack([a, np.roll(a, -1, 0), np.roll(b, -1, 0), b], 1)
                    quad_uv = np.stack([ua, np.roll(ua, -1, 0), np.roll(ub, -1, 0), ub], 1)
                    # Outward from the material, and toward the end.
                    ahead = np.roll(loop[0], -1, 0) - loop[0]
                    out = np.stack([ahead[:, 1], -ahead[:, 0], np.zeros(len(a))], 1)
                    out = out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9) + [0, 0, sign]
                    for order in ([0, 1, 2], [0, 2, 3]):
                        self._put(quad[:, order] @ turn, quad_uv[:, order], chart, crease, group, out @ turn, glass)
            if wanted:
                rims = [loop[-1] for loop in rows]
                triangles, points = fill(rims[0][:, :2], [r[:, :2] for r in rims[1:]])
                solid = np.concatenate([points, np.full((len(points), 1), rims[0][0, 2])], 1)
                self._put(solid[triangles] @ turn, points[triangles], chart, crease, group, np.array([0, 0, sign]) @ turn, glass)
            if sign == -1 and chart is ends[1]:
                # The far end wears the near one's light: what lies on the floor would darken its top.
                for part in self.parts[first:]:
                    part.baked = False
        low_edge = low + (edge[0][1] if ends[-1] is not None else 0)
        high_edge = high - (edge[0][1] if ends[1] is not None else 0)
        sides, known = [], {}
        for p in loops:
            ahead = np.roll(p, -1, 0) - p
            length = np.linalg.norm(ahead, axis=1)
            heading = np.degrees(np.arctan2(ahead[:, 1], ahead[:, 0]))
            bend = np.abs((heading - np.roll(heading, 1) + 180) % 360 - 180)
            starts = [i for i in range(len(p)) if bend[i] > 28] or [0]
            for n, first in enumerate(starts):
                count = (starts[(n + 1) % len(starts)] - first - 1) % len(p) + 1
                run = [(first + k) % len(p) for k in range(count)]
                along = np.r_[0, np.cumsum(length[run])]
                key = (round(along[-1], 2), round(heading[run[0]], 0), count) if along[-1] < 1.6 else None
                if key is not None and key in known:
                    chart, baked = known[key], False
                else:
                    chart, baked = self.chart((0, low_edge), (along[-1], high_edge), walls, wall_scale or scale), True
                    known[key] = chart
                    widest = run[int(np.argmax(length[run]))]
                    chart.ahead = ahead[widest] / length[widest]
                    chart.outward = np.array([chart.ahead[1], -chart.ahead[0]])
                    chart.start = p[widest] - chart.ahead * along[run.index(widest)]
                    sides.append(chart)
                for k, i in enumerate(run):
                    a, b = p[i], p[(i + 1) % len(p)]
                    quad = np.array([[*a, low_edge], [*b, low_edge], [*b, high_edge], [*a, high_edge]])
                    uv = np.array([[along[k], low_edge], [along[k + 1], low_edge], [along[k + 1], high_edge], [along[k], high_edge]])
                    out = np.array([ahead[i][1], -ahead[i][0], 0.0])
                    self._put(quad[[[0, 1, 2], [0, 2, 3]]] @ turn, uv[[[0, 1, 2], [0, 2, 3]]], chart, crease, group, out @ turn, glass)
                    self.parts[-1].baked = baked
        return Faces(high=ends[1], low=ends[-1], walls=sides)

    def box(self, low, high, stuff, bevel=0.08, axis='x', corner=None, turns=3, **more):
        """A box from corner to corner, extruded along `axis`, its long edges cut back by `corner` (as its rims by bevel) in `turns`."""
        low, high = np.asarray(low, float), np.asarray(high, float)
        keep = {'x': (1, 2, 0), 'y': (0, 2, 1), 'z': (0, 1, 2)}[axis]
        a0, b0, a1, b1 = low[keep[0]], low[keep[1]], high[keep[0]], high[keep[1]]
        cut = bevel if corner is None else corner
        outline = rounded([(a0, b0), (a1, b0), (a1, b1), (a0, b1)], cut, 1 if cut <= 0.15 else turns) if cut > 0 else [(a0, b0), (a1, b0), (a1, b1), (a0, b1)]
        return self.extrude(outline, low[keep[2]], high[keep[2]], stuff, bevel, axis=axis, **more)

    # -- Turned parts.

    def lathe(self, origin, axis, profile, sides, stuff, crease=38.0, mirror=True, scale=1.0, faces=None, glass=False, phase=0.0, arc=360.0):
        """
        A turned part: profile of (along the axis, radius), its outside to the left of the way along (a barrel drawn from
        back to front). Gives back .runs, a chart for each run of the profile: a round it (cm at its widest), b along it;
        a run square to the axis is a flat disc, a and b across it.
        """
        axis = np.asarray(axis, float) / np.linalg.norm(axis)
        side = np.cross([0.0, 0.0, 1.0] if abs(axis[2]) < 0.9 else [0.0, 1.0, 0.0], axis)
        side /= np.linalg.norm(side)
        up = np.cross(axis, side)
        turn = np.radians(np.linspace(0, arc, sides + 1) + phase)
        ring_ = side * np.sin(turn)[:, None] + up * np.cos(turn)[:, None]
        profile = np.asarray(profile, float)
        points = np.asarray(origin, float) + axis * profile[:, 0][:, None, None] + ring_[None] * profile[:, 1][:, None, None]
        delta = np.diff(profile, axis=0)
        flat = np.abs(delta[:, 1]) > np.abs(delta[:, 0]) * 1.8
        group = self._group()
        runs, start = [], 0
        while start < len(delta):
            second = np.zeros(sides, bool)
            end = start + 1
            while end < len(delta) and flat[end] == flat[start]:
                bend = abs(np.degrees(np.arctan2(cross2(delta[end - 1], delta[end]), delta[end - 1] @ delta[end])))
                if bend > 50:
                    break
                end += 1
            rows = np.arange(start, end + 1)
            reach = profile[rows, 1].max()
            if flat[start]:
                chart = self.chart((-reach, -reach), (reach, reach), faces or stuff, scale)
                uv = np.stack([np.sin(turn)[None] * profile[rows, 1][:, None], np.cos(turn)[None] * profile[rows, 1][:, None]], -1)
            else:
                along = np.r_[0, np.cumsum(np.linalg.norm(delta[start:end], axis=1))]
                around = np.linspace(0, np.radians(arc), sides + 1) * reach
                second = (around[:-1] + around[1:]) / 2 > around[-1] / 2 if mirror else second
                if mirror:
                    half = around[-1] / 2
                    around = half - np.abs(around - half)
                chart = self.chart((0, 0), (around.max(), along[-1]), stuff, scale)
                uv = np.stack(np.broadcast_arrays(around[None], along[:, None]), -1)
            p = points[rows]
            quad = np.stack([p[:-1, :-1], p[1:, :-1], p[1:, 1:], p[:-1, 1:]], 2)
            quad_uv = np.stack([uv[:-1, :-1], uv[1:, :-1], uv[1:, 1:], uv[:-1, 1:]], 2)
            middle = (ring_[:-1] + ring_[1:]) / 2
            out = middle[None] * delta[start:end, 0][:, None, None] - axis * delta[start:end, 1][:, None, None]
            for order in ([0, 1, 2], [0, 2, 3]):
                self._halves(quad[:, :, order], quad_uv[:, :, order], out, second, chart, crease, group, glass)
            runs.append(chart)
            start = end
        return Faces(runs=runs)

    # -- Lofts and bars.

    def loft(self, rings, stuff, crease=50.0, caps=(True, True), mirror=False, scale=1.0, closed=False, cap_crease=None):
        """
        A skin over rings of points (rings, points round, 3), each ring open (its last point joins its first). Gives back
        .skin (a round it from the first point, centred; b along it), .start and .end (the caps, flat).
        """
        rings = np.asarray(rings, float)
        whole = np.concatenate([rings, rings[:, :1]], 1)
        group = self._group()
        around = np.concatenate([np.zeros((len(rings), 1)), np.cumsum(np.linalg.norm(np.diff(whole, axis=1), axis=2), 1)], 1)
        middle = rings.mean(1)
        # Along the skin, not the middle: a bent loft's stretch is shared out.
        gap = np.linalg.norm(np.diff(whole, axis=0), axis=2).mean(1)
        along = np.r_[0, np.cumsum(gap)]
        total = around[:, -1:]
        second = (around[0, :-1] + around[0, 1:]) / 2 > total[0] / 2 if mirror else np.zeros(rings.shape[1], bool)
        if mirror:
            around = total / 2 - np.abs(around - total / 2)
            around_low, around_high = 0.0, total.max() / 2
        else:
            around = around - total / 2
            around_low, around_high = -total.max() / 2, total.max() / 2
        chart = self.chart((around_low, 0), (around_high, along[-1]), stuff, scale)
        uv = np.stack(np.broadcast_arrays(around, along[:, None]), -1)
        quad = np.stack([whole[:-1, :-1], whole[1:, :-1], whole[1:, 1:], whole[:-1, 1:]], 2)
        quad_uv = np.stack([uv[:-1, :-1], uv[1:, :-1], uv[1:, 1:], uv[:-1, 1:]], 2)
        out = quad.mean(2) - ((middle[:-1] + middle[1:]) / 2)[:, None]
        for order in ([0, 1, 2], [0, 2, 3]):
            self._halves(quad[:, :, order], quad_uv[:, :, order], out, second, chart, crease, group)
        ends = []
        for wanted, at, inner in ((caps[0], 0, 1), (caps[1], -1, -2)):
            if not wanted or closed:
                ends.append(None)
                continue
            rim = rings[at]
            facing = middle[at] - middle[inner]
            normal = np.zeros(3)
            for p, q in zip(rim, np.roll(rim, -1, 0)):
                normal += np.cross(p - middle[at], q - middle[at])
            normal /= max(np.linalg.norm(normal), 1e-9)
            normal = normal if normal @ facing > 0 else -normal
            # The cap's own directions: to the first point, and across.
            first = rim[0] - middle[at]
            first = first - normal * (first @ normal)
            first /= max(np.linalg.norm(first), 1e-9)
            other = np.cross(normal, first)
            flat = np.stack([(rim - middle[at]) @ first, (rim - middle[at]) @ other], 1)
            cap = self.chart(flat.min(0), flat.max(0), stuff, scale)
            order = flat if area(flat) > 0 else flat[::-1]
            solid = rim if area(flat) > 0 else rim[::-1]
            triangles, points = fill(order)
            self._put(solid[triangles], points[triangles], cap, cap_crease or crease, group, normal)
            ends.append(cap)
        return Faces(skin=chart, start=ends[0], end=ends[1])

    def bar(self, path, radius, sides, stuff, flat=1.0, up=(0, 0, 1), crease=50.0, closed=False, mirror=True, **more):
        """A round bar along a path (flat < 1 makes a strap of it, `up` its thin way); radius one number or one a point."""
        path = np.asarray(path, float)
        radius = np.broadcast_to(np.asarray(radius, float), (len(path),))
        if closed:
            path, radius = np.concatenate([path, path[:1]]), np.r_[radius, radius[:1]]
        ahead = np.gradient(path, axis=0)
        if closed:
            ahead[0] = ahead[-1] = path[1] - path[-2]
        ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
        across = np.cross(ahead, np.asarray(up, float))
        across /= np.maximum(np.linalg.norm(across, axis=1, keepdims=True), 1e-9)
        thin = np.cross(across, ahead)
        turn = np.radians(np.arange(sides) * 360.0 / sides + (180.0 / sides if sides == 4 else 0))
        rings = path[:, None] + (across[:, None] * np.cos(turn)[None, :, None] + thin[:, None] * (np.sin(turn) * flat)[None, :, None]) * radius[:, None, None]
        return self.loft(rings, stuff, crease, (not closed, not closed), mirror and sides % 2 == 0, closed=closed, **more)

    def strap(self, path, width, thick, stuff, up=(0, 0, 1), crease=40.0, **more):
        """Flat webbing along a path, lying on what is below it: its face toward `up`."""
        path = np.asarray(path, float)
        ahead = np.gradient(path, axis=0)
        ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
        up = np.broadcast_to(np.asarray(up, float), path.shape)
        across = np.cross(ahead, up)
        across /= np.maximum(np.linalg.norm(across, axis=1, keepdims=True), 1e-9)
        face = np.cross(across, ahead)
        # Thin webbing has no rim worth its triangles.
        corners = [(-0.5, 0.0), (0.5, 0.0), (0.47, 1.0), (-0.47, 1.0)] if thick < 0.35 else [(-0.5, 0.0), (0.5, 0.0), (0.5, 0.7), (0.44, 1.0), (-0.44, 1.0), (-0.5, 0.7)]
        rings = np.stack([path + across * a * width + face * b * thick for a, b in corners], 1)
        return self.loft(rings, stuff, crease, **more)

    # -- Soft things.

    def cushion(self, ends, half, thick, stuff, low=None, back=None, rows=4, columns=3, edge=1.0, steps=2, puff=0.0, middle=None, scale=1.0, back_scale=0.4, crease=75.0):
        """
        A stuffed panel lying on its back from x = ends[0] to ends[1]: `half` its half width and `thick` its height, numbers or
        functions of x, its upper rims rounded by `edge`, swelling by `puff` in the middle; it stands on low(x, y), its
        middle line at y = middle(x). Gives back .front and .back, a along x and b along y in centimetres of cloth from
        the panel's middle.
        """
        def of(value):
            return value if callable(value) else (lambda x: np.full(np.shape(x), float(value)))
        half, thick, middle = of(half), of(thick), of(middle or 0.0)
        low = low or (lambda x, y: np.zeros(np.shape(x)))
        turn = np.linspace(0, np.pi / 2, steps + 1)
        rim = edge * (1 - np.cos(turn))
        lift = edge * (1 - np.sin(turn))
        # Stations along x: an end's foot, its rounding, the inner rows, and the other end's.
        inner = np.linspace(ends[0] + edge, ends[1] - edge, rows + 2)[1:-1]
        x = np.r_[ends[0], ends[0] + rim, inner, ends[1] - rim[::-1], ends[1]]
        down = np.r_[1e9, lift, np.zeros(len(inner)), lift[::-1], 1e9]
        slim = np.r_[lift[0], lift, np.zeros(len(inner)), lift[::-1], lift[0]] * 0.6
        points = []
        for x0, d, s in zip(x, down, slim):
            w, t, m = float(half(x0)) - s, float(thick(x0)), float(middle(x0))
            side = np.linspace(-1, 1, columns + 2)[1:-1] * (w - edge)
            y = np.r_[-w, -w + rim, side, w - rim[::-1], w]
            z = t - np.r_[1e9, lift, np.zeros(len(side)), lift[::-1], 1e9] - d
            z = z + puff * np.clip(1 - (y / w) ** 2, 0, 1) * np.clip(1 - (2 * (x0 - ends[0]) / (ends[1] - ends[0]) - 1) ** 2, 0, 1) * (z > 0)
            z = np.maximum(z, 0)
            points.append(np.stack([np.full(len(y), x0), y + m, z], 1))
        points = np.array(points)
        points[..., 2] += low(points[..., 0], points[..., 1])
        centre = points.shape[1] // 2
        gap = np.linalg.norm(np.diff(points[:, centre], axis=0), axis=1)
        a = np.r_[0, np.cumsum(gap)]
        a = a - a[-1] / 2 + (ends[0] + ends[1]) / 2
        step_ = np.linalg.norm(np.diff(points, axis=1), axis=2)
        b = np.concatenate([np.zeros((len(points), 1)), np.cumsum(step_, 1)], 1)
        b = b - b[:, -1:] / 2 + points[:, [0, -1], 1].mean(1, keepdims=True)
        chart = self.chart((a[0], b.min()), (a[-1], b.max()), stuff, scale)
        uv = np.stack(np.broadcast_arrays(a[:, None], b), -1)
        group = self._group()
        quad = np.stack([points[:-1, :-1], points[1:, :-1], points[1:, 1:], points[:-1, 1:]], 2)
        quad_uv = np.stack([uv[:-1, :-1], uv[1:, :-1], uv[1:, 1:], uv[:-1, 1:]], 2)
        for order in ([0, 1, 2], [0, 2, 3]):
            # Seen from above every quad of the sheet winds the same way.
            corner = quad[:, :, order].reshape(-1, 3, 3)[:, [0, 1, 2]]
            self._put(corner, quad_uv[:, :, order].reshape(-1, 3, 2), chart, crease, group)
        under = points[1:-1][:, [0, centre, -1]]
        under = np.concatenate([points[:1][:, [0, centre, -1]], under[1:-1], points[-1:][:, [0, centre, -1]]])
        lower = self.chart(under[..., :2].min((0, 1)), under[..., :2].max((0, 1)), back or stuff, back_scale)
        quad = np.stack([under[:-1, :-1], under[1:, :-1], under[1:, 1:], under[:-1, 1:]], 2)
        for order in ([0, 1, 2], [0, 2, 3]):
            corner = quad[:, :, order].reshape(-1, 3, 3)
            self._put(corner, corner[..., :2], lower, crease, self._group(), (0, 0, -1))
        return Faces(front=chart, back=lower)

    def dome(self, radii, rim, stuff, centre=(0, 0, 0), rows=7, sides=24, flare=0.0, square=2.15, inner=None, thick=0.9, scale=1.0, warp=None, crease=60.0):
        """
        A helmet's shell: an ellipsoid of `radii` about `centre`, cut off below at height rim(angle) (angle 0 toward x), its
        last row flaring out. Gives back .skin, a and b (cm of shell) toward x and y from the crown, and .place(angle,
        down, out), a spot on the shell `down` from the crown (0) to the rim (1), `out` proud of it, for what is fixed on it.
        """
        radii, centre = np.asarray(radii, float), np.asarray(centre, float)
        turn = np.radians(np.linspace(0, 360, sides + 1))

        def place(angle, down, out=0.0):
            angle, down = np.broadcast_arrays(np.asarray(angle, float), np.asarray(down, float))
            c, s = np.cos(angle), np.sin(angle)
            last = np.arccos(np.clip((np.vectorize(rim)(np.degrees(angle) % 360) - centre[2]) / radii[2], -1, 1))
            phi = last * down
            reach = np.abs(np.sin(phi)) ** (2 / square)
            high = np.sign(np.cos(phi)) * np.abs(np.cos(phi)) ** (2 / square)
            edge = 1 + flare * step(0.86, 1.0, down)
            p = np.stack([radii[0] * np.sign(c) * np.abs(c) ** (2 / 2.1) * reach * edge, radii[1] * np.sign(s) * np.abs(s) ** (2 / 2.1) * reach * edge, radii[2] * high], -1)
            normal = p / radii ** 2
            normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-9)
            p = p + centre + normal * np.asarray(out, float)[..., None] if np.ndim(out) else p + centre + normal * out
            return warp(p) if warp else p
        down = np.r_[0.0, np.linspace(0, 1, rows + 1)[1:]]
        points = place(turn[None], down[:, None])
        gap = np.linalg.norm(np.diff(points, axis=0), axis=2)
        reach = np.concatenate([np.zeros((1, sides + 1)), np.cumsum(gap, 0)])
        uv = np.stack([reach * np.cos(turn), reach * np.sin(turn)], -1)
        chart = self.chart(uv.min((0, 1)), uv.max((0, 1)), stuff, scale)
        group = self._group()

        def sheet(p, t, chart_, sign, group_):
            quad = np.stack([p[:-1, :-1], p[1:, :-1], p[1:, 1:], p[:-1, 1:]], 2)
            quad_uv = np.stack([t[:-1, :-1], t[1:, :-1], t[1:, 1:], t[:-1, 1:]], 2)
            out = (quad.mean(2) - centre + [0, 0, 2.0]) * sign
            for order in ([0, 1, 2], [0, 2, 3]):
                self._put(quad[:, :, order].reshape(-1, 3, 3), quad_uv[:, :, order].reshape(-1, 3, 2), chart_, crease, group_, out.reshape(-1, 3))
        sheet(points, uv, chart, 1.0, group)
        # Its lip, and the dark padding within.
        lip = np.stack([points[-1], place(turn, np.ones(sides + 1), -thick)])
        lip_chart = self.chart((0, 0), (float(np.cumsum(np.linalg.norm(np.diff(lip[0], axis=0), axis=1))[-1]) / 2, thick), stuff, scale * 0.7)
        run = np.r_[0, np.cumsum(np.linalg.norm(np.diff(lip[0], axis=0), axis=1))]
        run = run[-1] / 2 - np.abs(run - run[-1] / 2)
        lip_uv = np.stack(np.broadcast_arrays(run[None], np.array([[0.0], [thick]])), -1)
        quad = np.stack([lip[:-1, :-1], lip[1:, :-1], lip[1:, 1:], lip[:-1, 1:]], 2)
        quad_uv = np.stack([lip_uv[:-1, :-1], lip_uv[1:, :-1], lip_uv[1:, 1:], lip_uv[:-1, 1:]], 2)
        for order in ([0, 1, 2], [0, 2, 3]):
            self._put(quad[:, :, order].reshape(-1, 3, 3), quad_uv[:, :, order].reshape(-1, 3, 2), lip_chart, crease, self._group(), (0, 0, -1.0))
        within = place(turn[None], np.array([1.0, 0.72, 0.42, 0.0])[:, None], -thick)
        gap = np.r_[0, np.cumsum([5.0, 5.0, 8.0])]
        inside = self.chart((0, 0), (run.max(), gap[-1]), inner or Stuff('cloth', (0.10, 0.10, 0.10), 0.0), scale * 0.4)
        sheet(within, np.stack(np.broadcast_arrays(run[None], gap[:, None]), -1), inside, -1.0, self._group())
        return Faces(skin=chart, lip=lip_chart, place=place)

    # -- Moving what was made since a mark.

    def mark(self):
        return len(self.parts)

    def comes_off(self, name, mark):
        """
        The parts made since the mark are saved once more by themselves as <model>_<name>, their pivot the model's, and the
        model without them as <model>_Open: for a moment in which the two are seen apart. Both wear the model's own sheet.
        """
        self.pieces[name] = (mark, len(self.parts))

    def only_apart(self, mark):
        """The parts made since the mark show on the piece they belong to alone: in the whole model nobody could see them."""
        for part in self.parts[mark:]:
            part.apart, part.baked = True, False

    def warp(self, mark, move):
        for part in self.parts[mark:]:
            part.points = move(part.points.reshape(-1, 3)).reshape(-1, 3, 3)

    def place(self, mark, turn=None, shift=(0, 0, 0), about=(0, 0, 0)):
        turn, shift, about = np.eye(3) if turn is None else np.asarray(turn, float), np.asarray(shift, float), np.asarray(about, float)
        self.warp(mark, lambda p: (p - about) @ turn.T + about + shift)
        if np.linalg.det(turn) < 0:
            for part in self.parts[mark:]:
                part.points, part.uv = part.points[:, [0, 2, 1]], part.uv[:, [0, 2, 1]]

    def repeat(self, mark, turn=None, shift=(0, 0, 0), about=(0, 0, 0), until=None):
        """The parts made since the mark once more, elsewhere, wearing the same charts."""
        start, seen = len(self.parts), {}
        for part in self.parts[mark:until]:
            seen.setdefault(part.group, self._group() if part.group not in seen else None)
            self.parts.append(Part(part.points.copy(), part.uv.copy(), part.chart, part.crease, part.glass, seen[part.group], False))
        self.place(start, turn, shift, about)
        return start

    def mirrored(self, mark, axis=0, about=0.0):
        turn = np.eye(3)
        turn[axis, axis] = -1.0
        centre = np.zeros(3)
        centre[axis] = about
        return self.repeat(mark, turn, about=centre)

    # -- As drawn.

    def corners(self):
        """All triangles: points, normals (n, 3, 3), chart centimetres, their parts, glass last."""
        groups = {}
        for index, part in enumerate(self.parts):
            groups.setdefault(part.group, []).append(index)
        normals = [None] * len(self.parts)
        for members in groups.values():
            stacked = np.concatenate([self.parts[i].points for i in members])
            smooth = smooth_normals(stacked * 8.0, self.parts[members[0]].crease)
            at = 0
            for i in members:
                count = len(self.parts[i].points)
                normals[i] = smooth[at:at + count]
                at += count
        order = sorted(range(len(self.parts)), key=lambda i: self.parts[i].glass)
        return (np.concatenate([self.parts[i].points for i in order]), np.concatenate([normals[i] for i in order]),
                np.concatenate([self.parts[i].uv for i in order]), np.concatenate([np.full(len(self.parts[i].points), i) for i in order]))

    def favour_what_shows(self):
        """More of the sheet for the faces looked at from close by, `favours` (direction, factor), by which way each looks."""
        for chart in self.charts if self.favours else []:
            points = np.concatenate([p.points for p in self.parts if p.chart is chart] or [np.zeros((1, 3, 3))])
            cross = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
            whole = np.linalg.norm(cross, axis=1).sum()
            looks = cross.sum(0) / max(whole, 1e-9)
            for direction, factor in self.favours:
                if looks @ direction > 0.75:
                    chart.scale *= factor
        self.favours = ()

    def triangles(self):
        return sum(len(p.points) for p in self.parts)

    def bounds(self):
        points = np.concatenate([p.points.reshape(-1, 3) for p in self.parts])
        return points.min(0), points.max(0)


def turn_about(axis, degrees):
    c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
    return {'x': np.array([[1, 0, 0], [0, c, -s], [0, s, c]]), 'y': np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]]), 'z': np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])}[axis]


def oval(centre, across, up, half_across, half_up, power=2.6, count=16):
    """A ring for a loft: a rounded rectangle (power 2 an ellipse) from `across`, anticlockwise toward `up`."""
    t = np.arange(count) * 2 * np.pi / count
    c, s = np.cos(t), np.sin(t)
    a = np.sign(c) * np.abs(c) ** (2 / power) * half_across
    b = np.sign(s) * np.abs(s) ** (2 / power) * half_up
    return np.asarray(centre, float) + np.outer(a, across) + np.outer(b, up)


# ---------------------------------------------------------------------------------------------------------------------
# Drawing triangles.

def raster(flat, depth, width, height, near=None, number=None):
    """Which triangle (flat: n, 3, 2 in pixels) covers each pixel's middle; with depth the nearest (smallest)."""
    if near is None:
        near = np.full((height, width), np.inf)
        number = np.full((height, width), -1, np.int32)
    low = np.maximum(np.ceil(flat.min(1) - 0.5), 0).astype(int)
    high = np.minimum(np.floor(flat.max(1) - 0.5), [width - 1, height - 1]).astype(int)
    a, b, c = flat[:, 0], flat[:, 1], flat[:, 2]
    double = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
    for i in np.nonzero((low <= high).all(1) & (np.abs(double) > 1e-9))[0]:
        x = np.arange(low[i, 0], high[i, 0] + 1) + 0.5
        y = (np.arange(low[i, 1], high[i, 1] + 1) + 0.5)[:, None]
        w1 = ((x - a[i, 0]) * (c[i, 1] - a[i, 1]) - (y - a[i, 1]) * (c[i, 0] - a[i, 0])) / double[i]
        w2 = ((b[i, 0] - a[i, 0]) * (y - a[i, 1]) - (b[i, 1] - a[i, 1]) * (x - a[i, 0])) / double[i]
        inside = (w1 >= -1e-6) & (w2 >= -1e-6) & (w1 + w2 <= 1 + 1e-6)
        if not inside.any():
            continue
        rows, columns = slice(low[i, 1], high[i, 1] + 1), slice(low[i, 0], high[i, 0] + 1)
        if depth is None:
            number[rows, columns][inside] = i
            continue
        z = depth[i, 0] * (1 - w1 - w2) + depth[i, 1] * w1 + depth[i, 2] * w2
        closer = inside & (z < near[rows, columns])
        near[rows, columns][closer] = z[closer]
        number[rows, columns][closer] = i
    return near, number


def weights(flat, number, x, y):
    """Barycentric shares of pixel middles x, y in their triangles."""
    a, b, c = flat[number, 0], flat[number, 1], flat[number, 2]
    double = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
    w1 = ((x - a[:, 0]) * (c[:, 1] - a[:, 1]) - (y - a[:, 1]) * (c[:, 0] - a[:, 0])) / double
    w2 = ((b[:, 0] - a[:, 0]) * (y - a[:, 1]) - (b[:, 1] - a[:, 1]) * (x - a[:, 0])) / double
    return np.stack([1 - w1 - w2, w1, w2], 1)


def blend(values, number, share):
    return (values[number] * share[..., None]).sum(1)


def blur(values, radius):
    if radius < 0.3:
        return values
    low, high = float(values.min()), float(values.max())
    if high - low < 1e-9:
        return values
    # Three box runs are a Gaussian near enough, and keep the numbers' precision.
    size = max(int(radius * 1.05), 1)
    out = values.astype(np.float32)
    for axis in (0, 1):
        for _ in range(3):
            padded = np.concatenate([np.repeat(out.take([0], axis), size + 1, axis), out, np.repeat(out.take([-1], axis), size, axis)], axis)
            total = np.cumsum(padded, axis, dtype=np.float64)
            count = out.shape[axis]
            out = ((total.take(np.arange(2 * size + 1, 2 * size + 1 + count), axis) - total.take(np.arange(count), axis)) / (2 * size + 1)).astype(np.float32)
    return out


_LATTICE = np.random.default_rng(5).random((64, 64, 64)).astype(np.float32)


_ASKEW = np.array([[0.36, 0.48, -0.80], [-0.80, 0.60, 0.0], [0.48, 0.64, 0.60]])


def noise(points, size, seed=0, octaves=3):
    """Smooth noise from 0 to 1 in space, lumps about `size` centimetres (one number, or one for x, y and z)."""
    total, weight, amount = 0.0, 0.0, 1.0
    scale = 1.0 / np.broadcast_to(np.asarray(size, float), (3,))
    if np.ndim(size) == 0:
        # Off the axes, or the lattice shows as squares on flat sides.
        points = points @ _ASKEW
    for octave in range(octaves):
        p = points * scale * 2 ** octave + seed * 7.31 + octave * 3.7
        cell = np.floor(p).astype(np.int64)
        t = p - cell
        t = t * t * (3 - 2 * t)
        cell &= 63
        ahead = (cell + 1) & 63
        x0, y0, z0, x1, y1, z1 = cell[..., 0], cell[..., 1], cell[..., 2], ahead[..., 0], ahead[..., 1], ahead[..., 2]
        tx, ty, tz = t[..., 0], t[..., 1], t[..., 2]
        c00 = _LATTICE[x0, y0, z0] * (1 - tx) + _LATTICE[x1, y0, z0] * tx
        c10 = _LATTICE[x0, y1, z0] * (1 - tx) + _LATTICE[x1, y1, z0] * tx
        c01 = _LATTICE[x0, y0, z1] * (1 - tx) + _LATTICE[x1, y0, z1] * tx
        c11 = _LATTICE[x0, y1, z1] * (1 - tx) + _LATTICE[x1, y1, z1] * tx
        total = total + ((c00 * (1 - ty) + c10 * ty) * (1 - tz) + (c01 * (1 - ty) + c11 * ty) * tz) * amount
        weight += amount
        amount *= 0.55
    return np.clip((total / weight - 0.5) * 1.7 + 0.5, 0, 1)


# ---------------------------------------------------------------------------------------------------------------------
# Painting a chart.

class Field:
    """A chart's pixels: a, b (cm), where each lies on the model, the sky it sees, its worn edges and its corners."""

    def __init__(self, a, b, points, sky, rub, crevice, pixel):
        self.a, self.b, self.points, self.sky, self.rub, self.crevice, self.pixel = a, b, points, sky, rub, crevice, pixel

    def cover(self, shape, soft=0.0):
        width = max(soft, self.pixel)
        return np.clip(0.5 - shape(self.a, self.b) / width, 0, 1)


def mixed(one, other, share):
    return one + (np.asarray(other) - one) * share[..., None]


def surface(stuff, field, height):
    """Colour, roughness, metal and a fine height (cm) of one stuff over a field."""
    p, seed = field.points, float(np.sum(stuff.color) * 10 % 7)
    shape = field.a.shape
    base = np.broadcast_to(stuff.color, shape + (3,)).copy()
    # Standing details are rubbed like edges, hollows gather dirt.
    fine = height - blur(height, 0.12 / field.pixel)
    rub = np.clip(field.rub + np.clip(fine * 14, 0, 0.8), 0, 1.4)
    crevice = np.clip(field.crevice + np.clip(-fine * 16, 0, 0.9), 0, 1.2)
    broad = noise(p, 5.0, seed)
    patchy = noise(p, 0.9, seed + 1)
    speck = noise(p, 0.16, seed + 2, 2)
    micro = np.zeros(shape)
    metal = np.zeros(shape)
    kind = stuff.kind

    if kind == 'steel':
        base *= (0.90 + 0.20 * broad + 0.10 * (patchy - 0.5))[..., None]
        rough = 0.50 + 0.16 * (patchy - 0.5) + 0.08 * (broad - 0.5)
        metal[:] = 0.55
        # Fine hairlines from handling, along the barrel.
        lines = step(0.70, 0.86, noise(p, (0.05, 1.8, 0.05), seed + 3, 2)) * step(0.45, 0.75, patchy)
        base = mixed(base, base * 1.35, lines * 0.5)
        worn = step(0.42, 0.95, rub * (0.55 + 0.75 * patchy) * stuff.wear + (speck - 0.5) * 0.5 * np.minimum(rub * 2, 1))
        base = mixed(base, np.array((0.60, 0.59, 0.57)), worn * 0.85)
        rough = rough - worn * 0.16
        metal += worn * 0.4
        dust = crevice * (0.3 + 0.4 * broad)
        base = mixed(base, np.array((0.20, 0.18, 0.155)), dust * 0.35)
        rough = rough + dust * 0.25
        micro += (speck - 0.5) * 0.004
    elif kind == 'bare':
        base *= (0.90 + 0.2 * broad)[..., None]
        rough = 0.30 + 0.22 * patchy
        metal[:] = 0.95
        lines = step(0.62, 0.80, noise(p, (0.9, 0.05, 0.05), seed + 3, 2))
        base = mixed(base, base * 0.8, lines * 0.4)
        base = mixed(base, base * 0.45, np.clip(crevice, 0, 1) * 0.7 + 0.0)
        rough = rough + crevice * 0.2
    elif kind == 'polymer':
        base *= (0.93 + 0.14 * broad)[..., None]
        rough = 0.62 + 0.10 * (patchy - 0.5)
        worn = step(0.45, 1.0, rub * (0.6 + 0.6 * patchy) * stuff.wear)
        base = mixed(base, base * 1.45 + 0.035, worn * 0.8)
        rough = rough - worn * 0.10
        dust = np.clip(crevice, 0, 1) * (0.35 + 0.5 * broad)
        base = mixed(base, np.array((0.36, 0.32, 0.26)), dust * 0.28)
        rough = rough + dust * 0.15
        micro += (speck - 0.5) * 0.007
    elif kind == 'rubber':
        base *= (0.9 + 0.2 * broad)[..., None]
        rough = 0.86 + 0.1 * (patchy - 0.5)
        dust = np.clip(np.clip(crevice, 0, 1) * 0.8 + 0.25 * step(0.5, 0.8, broad), 0, 1)
        base = mixed(base, np.array((0.34, 0.31, 0.26)), dust * 0.25)
        base = mixed(base, base * 1.5, np.clip(rub, 0, 1) * 0.3)
    elif kind == 'paint':
        base *= (0.92 + 0.13 * broad + 0.06 * (patchy - 0.5))[..., None]
        rough = 0.56 + 0.14 * (patchy - 0.5)
        chip = rub * (0.45 + 0.9 * patchy) * stuff.wear + (speck - 0.5) * 0.55 * np.minimum(rub * 2, 1)
        primer, bare = step(0.50, 0.62, chip), step(0.66, 0.80, chip)
        under = np.asarray(stuff.more.get('under', (0.30, 0.29, 0.27)))
        base = mixed(base, under, primer * 0.8)
        base = mixed(base, np.array((0.58, 0.57, 0.55)), bare * 0.9)
        metal = bare * 0.85
        rough = rough - bare * 0.18
        # Scuffs over the flats.
        scuff = step(0.74, 0.90, noise(p, (0.10, 1.6, 0.6), seed + 3, 3)) * step(0.4, 0.7, broad)
        base = mixed(base, base * 1.25 + 0.03, scuff * 0.5)
        dust = np.clip(crevice, 0, 1) * (0.4 + 0.5 * broad)
        base = mixed(base, np.array((0.28, 0.25, 0.20)), dust * 0.45)
        rough = rough + dust * 0.2
        micro += -primer * 0.006 + (speck - 0.5) * 0.003
    elif kind == 'plastic':
        base *= (0.95 + 0.08 * broad)[..., None]
        rough = 0.42 + 0.14 * patchy
        dirt = np.clip(np.clip(crevice, 0, 1) * 0.7 + rub * 0.35 * step(0.35, 0.8, patchy) + 0.16 * step(0.5, 0.9, broad), 0, 1) * stuff.wear
        base = mixed(base, base * np.array((0.62, 0.57, 0.48)), dirt)
        rough = rough + dirt * 0.25
        micro += (speck - 0.5) * 0.002
    elif kind == 'card':
        fibre = noise(p, (0.5, 0.05, 0.3), seed + 3, 2)
        base *= (0.92 + 0.10 * broad + 0.10 * (fibre - 0.5))[..., None]
        rough = np.full(shape, 0.86)
        worn = step(0.35, 0.9, rub * (0.5 + 0.8 * patchy) * stuff.wear)
        base = mixed(base, base * 0.55 + np.array((0.62, 0.55, 0.45)) * 0.5, worn * 0.7)
        stain = step(0.62, 0.85, broad) * 0.4 + np.clip(crevice, 0, 1) * 0.5
        base = mixed(base, base * np.array((0.68, 0.62, 0.52)), stain)
        micro += (fibre - 0.5) * 0.006 + (patchy - 0.5) * 0.01
    elif kind in ('cloth', 'webbing'):
        # Yarn over and under yarn; webbing's rib runs across the strap.
        pitch = stuff.more.get('weave', 0.115 if kind == 'cloth' else 0.17)
        # Where the sheet is too coarse for the yarn only a trace of a wider weave is left.
        seen = np.clip(pitch / (field.pixel * 2.6), 0.3, 1.0)
        pitch = max(pitch, field.pixel * 2.6)
        u, v = field.a / pitch, field.b / pitch
        if kind == 'cloth':
            over = ((np.floor(u) + np.floor(v)) % 2) > 0.5
            yarn = np.where(over, np.abs(np.sin(np.pi * u)) * (0.6 + 0.4 * np.abs(np.sin(np.pi * v))), np.abs(np.sin(np.pi * v)) * (0.6 + 0.4 * np.abs(np.sin(np.pi * u))))
            depth = 0.016
        else:
            along = v if stuff.more.get('along', 'b') == 'b' else u
            cross = u if stuff.more.get('along', 'b') == 'b' else v
            yarn = np.abs(np.sin(np.pi * (along + 0.25 * np.abs((cross % 2) - 1)))) * (0.75 + 0.25 * np.abs(np.sin(np.pi * cross)))
            depth = 0.024
        fuzz = noise(p, 0.35, seed + 3, 2)
        base *= (0.92 + 0.30 * seen * (yarn - 0.6) + 0.16 * (broad - 0.5) + 0.16 * (fuzz - 0.5))[..., None]
        rough = 0.90 - 0.08 * yarn
        fade = np.clip(rub * (0.5 + 0.7 * patchy) * stuff.wear, 0, 1)
        base = mixed(base, base * 1.45 + 0.035, fade * 0.65)
        dust = np.clip(np.clip(crevice, 0, 1) * 0.5 + 0.30 * step(0.55, 0.9, broad), 0, 1)
        base = mixed(base, np.array((0.33, 0.29, 0.22)), dust * 0.22)
        micro += yarn * depth * seen + (patchy - 0.5) * 0.02
    elif kind == 'wood':
        # Growth rings of a plank cut along the barrel, pores, an oiled finish worn pale at the edges.
        warp = noise(p, (3.5, 30.0, 3.5), seed + 3, 2)
        rings = np.sin((p[..., 2] * 0.8 + p[..., 0] * 0.4 + warp * 5.0) * 3.0) * 0.5 + 0.5
        pores = step(0.58, 0.82, noise(p, (0.08, 2.6, 0.08), seed + 4, 2))
        fibre = noise(p, (0.10, 9.0, 0.10), seed + 5, 3)
        base *= (0.86 + 0.14 * rings + 0.24 * (fibre - 0.5) + 0.2 * (broad - 0.5))[..., None]
        base = mixed(base, base * 0.62, pores * 0.22)
        rough = 0.42 + 0.14 * patchy + pores * 0.08
        worn = step(0.40, 1.0, rub * (0.5 + 0.8 * patchy) * stuff.wear)
        base = mixed(base, base * 1.35 + 0.06, worn * 0.6)
        base = mixed(base, base * 0.45, np.clip(crevice, 0, 1) * 0.6)
        micro += -pores * 0.002
    elif kind == 'lens':
        # Coated glass: dark, with a violet to green sheen across it.
        reach = np.hypot(field.a - field.a.mean(), field.b - field.b.mean())
        reach = reach / max(reach.max(), 1e-6)
        sheen = np.clip(0.5 + 0.6 * (field.a + field.b) / max(np.abs(field.a).max(), 1e-6) * 0.5, 0, 1)
        base = mixed(np.broadcast_to(np.array((0.30, 0.13, 0.36)), shape + (3,)), np.array((0.07, 0.24, 0.24)), sheen)
        base = mixed(base * 0.75, np.array((0.03, 0.035, 0.05)), step(0.55, 1.0, reach) * 0.8)
        rough = np.full(shape, 0.09)
        metal[:] = 0.65
    elif kind == 'hole':
        rough = np.full(shape, 0.95)
    else:
        rough = np.full(shape, 0.7)
    return base, np.clip(rough, 0.06, 1.0), np.clip(metal, 0, 1), micro


def letters(words, size, pixel, font):
    """Words as a picture, `size` cm high capitals, drawn four times finer than the sheet; its middle is the anchor."""
    fine = pixel / 4
    face = ImageFont.truetype(os.path.join(FONTS, font), max(int(size / fine / 0.70), 4))
    box = face.getbbox(words)
    image = Image.new('L', (box[2] - box[0] + 8, box[3] - box[1] + 8))
    ImageDraw.Draw(image).text((4 - box[0], 4 - box[1]), words, 255, face)
    return np.asarray(image, float) / 255.0, fine


def sample(image, x, y):
    """Bilinear, 0 outside."""
    rows, columns = image.shape
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    tx, ty = x - x0, y - y0

    def at(i, j):
        inside = (i >= 0) & (j >= 0) & (i < columns) & (j < rows)
        return np.where(inside, image[np.clip(j, 0, rows - 1), np.clip(i, 0, columns - 1)], 0.0)
    return (at(x0, y0) * (1 - tx) + at(x0 + 1, y0) * tx) * (1 - ty) + (at(x0, y0 + 1) * (1 - tx) + at(x0 + 1, y0 + 1) * tx) * ty


def paint_chart(chart, field):
    """Runs a chart's details, then paints its stuffs: colour, roughness, metal, shade and height (cm)."""
    shape = field.a.shape
    height = np.zeros(shape)
    shade = np.ones(shape)
    layers = [(chart.stuff, np.ones(shape))]
    inks = []
    for kind, values, _ in chart.ops:
        if kind == 'height':
            outline, amount, soft = values
            height += amount * step(0, 1, field.cover(outline, max(soft, field.pixel * 1.5)))
        elif kind == 'stuff':
            layers.append((values[1], field.cover(values[0])))
        elif kind == 'ink':
            inks.append((field.cover(values[0]), values[1], values[2], values[3]))
        elif kind == 'shade':
            shade *= 1 - values[1] * step(0, 1, field.cover(values[0], values[2]))
        elif kind == 'text':
            words, (a0, b0), size, color, depth, degrees, font, anchor, flip, worn, strength = values
            image, fine = letters(words, size, field.pixel, font)
            c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
            a = (field.a - a0) * c + (field.b - b0) * s
            b = -(field.a - a0) * s + (field.b - b0) * c
            a = -a if flip else a
            shift = {'l': 0.0, 'm': image.shape[1] / 2, 'r': float(image.shape[1])}[anchor[0]]
            mask = sum(sample(image, a / fine + shift + dx, image.shape[0] / 2 - b / fine + dy) for dx in (-1, 1) for dy in (-1, 1)) / 4
            if depth:
                height -= mask * depth
            if color is not None:
                inks.append((mask, color, strength, worn))
        elif kind == 'ribs':
            outline, pitch, depth, degrees, share, shift = values
            c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
            phase = ((field.a * c + field.b * s - shift) / pitch) % 1.0
            away = np.abs(phase - 0.5) * pitch
            bar = np.clip((share * pitch / 2 - away) / max(pitch * 0.16, field.pixel) + 0.5, 0, 1)
            height += (bar - 1) * depth * field.cover(outline, 0.05)
        elif kind == 'stipple':
            outline, pitch, depth = values
            u, v = field.a / pitch, field.b / pitch * 1.1547
            row = np.floor(v)
            du, dv = (u + 0.5 * (row % 2)) % 1 - 0.5, v % 1 - 0.5
            height += (np.clip(1 - np.hypot(du, dv) * 2.4, 0, 1) - 0.5) * depth * field.cover(outline, 0.08)
        elif kind == 'stitch':
            points, color, spacing, width = values
            far = np.full(shape, 1e9)
            run = np.zeros(shape)
            start = 0.0
            for p, q in zip(points[:-1], points[1:]):
                along = q - p
                length = max(np.hypot(*along), 1e-6)
                t = np.clip(((field.a - p[0]) * along[0] + (field.b - p[1]) * along[1]) / length ** 2, 0, 1)
                d = np.hypot(field.a - p[0] - t * along[0], field.b - p[1] - t * along[1])
                closer = d < far
                far = np.where(closer, d, far)
                run = np.where(closer, start + t * length, run)
                start += length
            dash = np.clip((0.36 - np.abs((run / spacing) % 1 - 0.5)) * spacing / field.pixel + 0.5, 0, 1)
            thread = np.clip((width / 2 - far) / field.pixel + 0.5, 0, 1) * dash
            height += -0.05 * np.exp(-(far / 0.14) ** 2) + 0.05 * thread
            shade *= 1 - 0.30 * np.exp(-(far / 0.13) ** 2) * (1 - thread)
            inks.append((thread, color, 0.95, 0.0))
    color, rough, metal, micro = None, None, None, None
    for stuff, share in layers:
        if share.max() <= 0:
            continue
        painted = surface(stuff, field, height)
        if color is None:
            color, rough, metal, micro = painted
            continue
        color = color + (painted[0] - color) * share[..., None]
        rough = rough + (painted[1] - rough) * share
        metal = metal + (painted[2] - metal) * share
        micro = micro + (painted[3] - micro) * share
    if inks:
        chipped = noise(field.points, max(0.35, field.pixel * 7), 11, 3)
        for mask, ink, strength, worn in inks:
            left = mask * strength * (1 - worn * step(0.60, 0.72, chipped)) * (1 - worn * np.clip(field.rub, 0, 1))
            color = mixed(color, ink, left)
            rough = rough + (0.62 - rough) * left * 0.6
            metal = metal * (1 - left)
    # A hollow's own shadow: how far a spot lies under what is round it.
    for reach, amount in ((0.10, 5.0), (0.35, 2.4)):
        shade *= 1 - np.clip((blur(height, reach / field.pixel) - height) * amount, 0, 0.75)
    return color, rough, metal, shade, height + micro


# ---------------------------------------------------------------------------------------------------------------------
# The sheet.

def spread_directions(count):
    i = np.arange(count) + 0.5
    z = 1 - 2 * i / count
    turn = np.pi * (1 + 5 ** 0.5) * i
    r = np.sqrt(1 - z * z)
    return np.stack([r * np.cos(turn), r * np.sin(turn), z], 1)


def sky_seen(model_points, points, normals, count=48, size=220):
    """The share of the sky every point sees past the model, more for what lies along its normal."""
    lit, total = np.zeros(len(points)), np.zeros(len(points))
    for direction in spread_directions(count):
        facing = normals @ direction
        use = np.nonzero(facing > 0.05)[0]
        total[use] += facing[use]
        if len(use) == 0:
            continue
        side = np.cross(direction, [0.0, 0.0, 1.0] if abs(direction[2]) < 0.9 else [1.0, 0.0, 0.0])
        side /= np.linalg.norm(side)
        up = np.cross(side, direction)
        flat = np.stack([model_points @ side, model_points @ up], -1)
        low, high = flat.reshape(-1, 2).min(0), flat.reshape(-1, 2).max(0)
        zoom = (size - 2) / max((high - low).max(), 1e-6)
        near, _ = raster((flat - low) * zoom + 1, -(model_points @ direction), size, size)
        p = points[use] + normals[use] * 0.10
        at = np.clip(((np.stack([p @ side, p @ up], 1) - low) * zoom + 1).astype(int), 0, size - 1)
        free = -(p @ direction) <= near[at[:, 1], at[:, 0]] + 0.9 / zoom + 0.03
        lit[use] += facing[use] * free
    return np.where(total > 0, lit / np.maximum(total, 1e-6), 1.0)


def pack(sizes, side):
    """Rows of rectangles (width, height) into a square, tallest first; None when they do not fit."""
    order = np.argsort([-h for _, h in sizes], kind='stable')
    # Skyline: each goes where its top ends lowest.
    line_x, line_y, line_w = [0], [0], [side]
    out = [None] * len(sizes)
    for index in order:
        w, h = sizes[index]
        best = None
        for i in range(len(line_x)):
            if line_x[i] + w > side:
                break
            y, left, j = 0, w, i
            while left > 0:
                y = max(y, line_y[j])
                left -= line_w[j]
                j += 1
            if y + h <= side and (best is None or y + h < best[0]):
                best = (y + h, i, line_x[i], y)
        if best is None:
            return None
        top, i, x, y = best
        out[index] = (x, y)
        line_x.insert(i, x)
        line_y.insert(i, top)
        line_w.insert(i, w)
        j = i + 1
        while j < len(line_x):
            over = line_x[j - 1] + line_w[j - 1] - line_x[j]
            if over <= 0:
                break
            if line_w[j] <= over:
                del line_x[j], line_y[j], line_w[j]
                continue
            line_x[j] += over
            line_w[j] -= over
            break
        j = 0
        while j < len(line_x) - 1:
            if line_y[j] == line_y[j + 1]:
                line_w[j] += line_w[j + 1]
                del line_x[j + 1], line_y[j + 1], line_w[j + 1]
            else:
                j += 1
    return out


class Sheet:
    def __init__(self, name, models, size=2048, density=60.0):
        """The finest density (pixels a cm, up to `density`) at which everything fits."""
        self.name, self.models, self.size = name, models, size
        charts = [c for m in models for c in m.charts]
        for model in models:
            model.favour_what_shows()
        low, high = 1.0, density

        def sizes(d):
            out = []
            for c in charts:
                w, h = np.ceil((c.high - c.low) * d * c.scale).astype(int) + 2 * MARGIN
                out.append((max(w, h), min(w, h)))
            return out
        for _ in range(12):
            middle = (low + high) / 2
            if pack(sizes(middle), size):
                low = middle
            else:
                high = middle
        self.density = low
        for chart, (x, y), (w, h) in zip(charts, pack(sizes(low), size), sizes(low)):
            span = np.ceil((chart.high - chart.low) * low * chart.scale).astype(int) + 2 * MARGIN
            chart.place = (x, y, w, h, span[0] < span[1])
            chart.density = low * chart.scale

    def uv(self, chart, flat):
        """A chart's centimetres to the sheet's pixels (y down)."""
        x, y, w, h, lying = chart.place
        a = (flat[..., 0] - chart.low[0]) * chart.density + MARGIN
        b = (chart.high[1] - flat[..., 1]) * chart.density + MARGIN
        # A tall chart is laid on its side.
        return np.stack([x + b, y + h - a] if lying else [x + a, y + b], -1)

    def bake(self, directions=48):
        size = self.size
        where = np.zeros((size, size, 3), np.float32)
        sky = np.ones((size, size), np.float32)
        filled = np.zeros((size, size), bool)
        rub, crevice = Image.new('L', (size, size)), Image.new('L', (size, size))
        draw_rub, draw_crevice = ImageDraw.Draw(rub), ImageDraw.Draw(crevice)
        self.meshes = {}
        for model in self.models:
            points, normals, flat, part = model.corners()
            pixels = np.zeros(flat.shape)
            for i, p in enumerate(model.parts):
                mine = part == i
                pixels[mine] = self.uv(p.chart, flat[mine])
            self.meshes[model.name] = (points, normals, pixels / size, np.array([model.parts[i].glass for i in part]))
            self._edges(points, pixels, np.array([p.group for p in model.parts])[part], np.array([p.chart.density for p in model.parts])[part], draw_rub, draw_crevice)
            baked = np.nonzero(np.array([model.parts[i].baked and not model.parts[i].glass for i in part]))[0]
            _, number = raster(pixels[baked], None, size, size)
            rows, columns = np.nonzero(number >= 0)
            index = baked[number[rows, columns]]
            share = weights(pixels, index, columns + 0.5, rows + 0.5)
            spots, facing = blend(points, index, share), blend(normals, index, share)
            facing /= np.maximum(np.linalg.norm(facing, axis=1, keepdims=True), 1e-9)
            where[rows, columns] = spots
            # The sky changes slowly: every other pixel each way is plenty, the rest take their neighbour's.
            coarse = (rows % 2 == 0) & (columns % 2 == 0)
            solid = points[~self.meshes[model.name][3]]
            seen = np.full((size // 2, size // 2), np.nan, np.float32)
            seen[rows[coarse] // 2, columns[coarse] // 2] = sky_seen(solid, spots[coarse], facing[coarse], directions)
            seen = grown(seen, np.isfinite(seen), 3)
            sky[rows, columns] = seen[rows // 2, columns // 2]
            filled[rows, columns] = True
        sky = grown(np.where(filled, sky, np.nan), filled, MARGIN + 2)
        sky = np.where(np.isfinite(sky), sky, 1.0)
        for axis in range(3):
            where[..., axis] = np.nan_to_num(grown(where[..., axis], filled, MARGIN + 2))
        rub, crevice = np.asarray(rub, np.float32) / 255, np.asarray(crevice, np.float32) / 255
        self.color = np.zeros((size, size, 3), np.float32)
        self.rough, self.metal, self.shade = np.full((size, size), 0.7, np.float32), np.zeros((size, size), np.float32), np.ones((size, size), np.float32)
        self.height, self.scale = np.zeros((size, size), np.float32), np.ones((size, size), np.float32)
        slope = np.zeros((size, size, 2), np.float32)
        for chart in {id(c): c for m in self.models for c in m.charts}.values():
            x, y, w, h, lying = chart.place
            rows, columns = slice(y, y + h), slice(x, x + w)
            here = np.arange(w) + 0.5 - MARGIN, np.arange(h) + 0.5 - MARGIN
            if lying:
                b = chart.high[1] - here[0][None] / chart.density * np.ones((h, 1))
                a = chart.low[0] + (h - 2 * MARGIN - here[1])[:, None] / chart.density * np.ones((1, w))
            else:
                a = chart.low[0] + here[0][None] / chart.density * np.ones((h, 1))
                b = chart.high[1] - here[1][:, None] / chart.density * np.ones((1, w))
            near = blur(rub[rows, columns], 0.05 * chart.density) + 0.7 * blur(rub[rows, columns], 0.16 * chart.density)
            deep = 1.3 * blur(crevice[rows, columns], 0.14 * chart.density)
            field = Field(a, b, where[rows, columns].astype(float), sky[rows, columns], near, np.clip(deep + (1 - sky[rows, columns]) * 0.7, 0, 1.2), 1.0 / chart.density)
            color, rough, metal, shade, height = paint_chart(chart, field)
            shade = shade * (0.25 + 0.75 * sky[rows, columns])
            # Half of the shade goes into the colour: phones only darken the sky's light by the mask.
            self.color[rows, columns] = np.clip(color, 0, 1) * (0.42 + 0.58 * shade)[..., None]
            self.rough[rows, columns], self.metal[rows, columns], self.shade[rows, columns] = rough, metal, shade
            down, right = np.gradient(height)
            slope[rows, columns] = np.stack([right, down], -1) * chart.density
            filled[rows, columns] = True
        normal = np.stack([-slope[..., 0], -slope[..., 1], np.ones((size, size))], -1)
        self.normal = normal / np.linalg.norm(normal, axis=-1, keepdims=True)
        # Unused sheet takes a middling colour, so small mips do not go dark.
        self.color[~filled] = self.color[filled].mean(0)
        return self

    def _edges(self, points, pixels, group, density, rub, crevice):
        """Draws the edges two faces of a part meet at: outer ones where they are rubbed, inner ones where dirt sits."""
        cross = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
        unit = cross / np.maximum(np.linalg.norm(cross, axis=1, keepdims=True), 1e-12)
        keys = np.round(points * 200).astype(np.int64)
        middle = points.mean(1)
        known = {}
        for t in range(len(points)):
            corner = [(group[t],) + tuple(keys[t, k]) for k in range(3)]
            for k in range(3):
                p, q = corner[k], corner[(k + 1) % 3]
                known.setdefault((p, q) if p < q else (q, p), []).append((t, k))
        for faces in known.values():
            if len(faces) != 2:
                continue
            (s, i), (t, j) = faces
            bend = np.degrees(np.arccos(np.clip(unit[s] @ unit[t], -1, 1)))
            if bend < 18:
                continue
            outer = unit[s] @ (middle[t] - middle[s]) < 0
            strength = int(255 * min(bend / 60.0, 1.0))
            for f, k in faces:
                a, b = pixels[f, k], pixels[f, (k + 1) % 3]
                (rub if outer else crevice).line([tuple(a), tuple(b)], fill=strength, width=max(int(round((0.055 if outer else 0.09) * density[f])), 1))

    def save(self, folder=OUT):
        os.makedirs(folder, exist_ok=True)

        def write(values, name):
            Image.fromarray((np.clip(values, 0, 1) * 255 + 0.5).astype(np.uint8)).save(os.path.join(folder, '%s_%s.png' % (self.name, name)))
        write(np.concatenate([self.color, self.rough[..., None]], -1), 'color')
        write(self.normal * 0.5 + 0.5, 'normal')
        half = np.stack([self.shade, self.metal, np.zeros_like(self.metal)], -1).reshape(self.size // 2, 2, self.size // 2, 2, 3).mean((1, 3))
        write(half, 'mask')
        names = []

        def mesh(name, model, keep, sockets):
            names.append(name)
            write_mesh(os.path.join(folder, name + '.mesh'), *(values[keep] for values in self.meshes[model.name]), sockets)
        for model in self.models:
            if not model.pieces:
                mesh(model.name, model, slice(None), model.sockets)
                continue
            part = model.corners()[3]
            whole = ~np.array([p.apart for p in model.parts])[part]
            mesh(model.name, model, whole, model.sockets)
            for name, (first, until) in model.pieces.items():
                piece = (part >= first) & (part < until)
                mesh(model.name + '_' + name, model, piece, {})
                mesh(model.name + '_Open', model, whole & ~piece, model.sockets)
        # What the importer needs to know: the sheet's side in centimetres, and who wears it.
        with open(os.path.join(folder, self.name + '.txt'), 'w', encoding='utf-8', newline='\n') as out:
            out.write('\n'.join(['%.3f' % (self.size / self.density)] + names) + '\n')


def save_grain(folder=OUT, size=256):
    """
    A tile of fine cast grain that every sheet wears over its own pixels, for a gun held to the eye: its slope in red and
    green (as a normal map's), light against dark in blue.
    """
    random = np.random.default_rng(12)
    wave = np.hypot(*np.meshgrid(np.fft.fftfreq(size) * size, np.fft.fftfreq(size) * size))

    def lumps(middle, spread):
        band = np.exp(-((np.log2(np.maximum(wave, 1e-3) / middle)) / spread) ** 2)
        out = np.fft.ifft2(np.fft.fft2(random.normal(size=(size, size))) * band).real
        return out / out.std()
    height = np.tanh(lumps(34, 0.45) * 0.9) + 0.45 * lumps(70, 0.5)
    down = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / 2
    right = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) / 2
    tile = np.stack([0.5 - right * 0.28, 0.5 - down * 0.28, 0.5 + height * 0.16 + lumps(7, 0.6) * 0.05], -1)
    os.makedirs(folder, exist_ok=True)
    Image.fromarray((np.clip(tile, 0, 1) * 255 + 0.5).astype(np.uint8)).save(os.path.join(folder, 'Grain.png'))


def grown(values, filled, steps):
    """Fills outward from what is filled, `steps` pixels, each new pixel its filled neighbours' mean."""
    values = np.where(filled, values, 0).astype(np.float32)
    filled = filled.copy()
    for _ in range(steps):
        total, count = np.zeros_like(values), np.zeros_like(values)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            total += np.roll(values * filled, (dy, dx), (0, 1))
            count += np.roll(filled, (dy, dx), (0, 1))
        new = ~filled & (count > 0)
        values[new] = total[new] / count[new]
        filled |= new
    return np.where(filled, values, np.nan)


def tangents(points, uv, normals):
    """The direction of the sheet's right on the surface for every corner, and the side its down lies on."""
    e1, e2 = points[:, 1] - points[:, 0], points[:, 2] - points[:, 0]
    d1, d2 = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
    double = d1[:, 0] * d2[:, 1] - d1[:, 1] * d2[:, 0]
    double = np.where(np.abs(double) < 1e-14, 1e-14, double)
    right = (e1 * d2[:, 1:2] - e2 * d1[:, 1:2]) / double[:, None]
    down = (e2 * d1[:, 0:1] - e1 * d2[:, 0:1]) / double[:, None]
    right = np.repeat(right[:, None], 3, 1)
    down = np.repeat(down[:, None], 3, 1)
    square = right - normals * (right * normals).sum(-1, keepdims=True)
    square /= np.maximum(np.linalg.norm(square, axis=-1, keepdims=True), 1e-9)
    sign = np.where((np.cross(normals, square) * down).sum(-1) < 0, -1.0, 1.0)
    return square, sign


def write_mesh(path, points, normals, uv, glass, sockets):
    right, sign = tangents(points, uv, normals)
    rows = np.concatenate([points.reshape(-1, 3), normals.reshape(-1, 3), uv.reshape(-1, 2), right.reshape(-1, 3), sign.reshape(-1, 1)], 1).astype(np.float32)
    # One corner for all that share a place, a normal and a spot on the sheet; the tangent of the first.
    keys = np.concatenate([np.round(rows[:, :3] * 1000), np.round(rows[:, 3:6] * 200), np.round(rows[:, 6:8] * 16384), rows[:, 11:12]], 1)
    _, first, inverse = np.unique(keys, axis=0, return_index=True, return_inverse=True)
    triangles = inverse.reshape(-1, 3).astype(np.int32)
    assert not glass.any() or not glass[:int(np.argmax(glass))].any()
    with open(path, 'wb') as out:
        out.write(b'IVIM' + struct.pack('<5i', 1, len(first), len(triangles), int(glass.sum()), len(sockets)))
        out.write(rows[first].tobytes())
        out.write(triangles.tobytes())
        for name, place in sockets.items():
            out.write(name.encode().ljust(32, b'\0') + struct.pack('<3f', *place))


# ---------------------------------------------------------------------------------------------------------------------
# A look without the engine.

def render(sheet, name, eye, target, width=1200, height=700, fov=30.0, up=(0, 0, 1), background=(0.30, 0.31, 0.32), sun=(-0.5, -0.45, 0.75), extra=(), fine=2, plain=False):
    """One model as a phone would light it: a sun, the sky by the mask, and a rim light from behind."""
    w, h = width * fine, height * fine
    points, normals, uv, glass = sheet.meshes[name]
    eye, target = np.asarray(eye, float), np.asarray(target, float)
    ahead = target - eye
    ahead /= np.linalg.norm(ahead)
    # The engine's space is left-handed: right is up x ahead.
    right = np.cross(np.asarray(up, float), ahead)
    right /= np.linalg.norm(right)
    over = np.cross(ahead, right)
    local = points - eye
    z = local @ ahead
    ok = (z > 0.5).all(1)
    points, normals, uv, local, z = points[ok], normals[ok], uv[ok], local[ok], z[ok]
    zoom = w / 2 / np.tan(np.radians(fov / 2))
    flat = np.stack([w / 2 + local @ right / z * zoom, h / 2 - local @ over / z * zoom], -1)
    # In the engine a face is seen from the side it winds round clockwise in left-handed space: drawn faces only.
    double = cross2(flat[:, 1] - flat[:, 0], flat[:, 2] - flat[:, 0])
    face = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
    toward = (face * (eye - points[:, 0])).sum(1) > 0
    index = np.nonzero(toward & (np.abs(double) > 1e-9))[0]
    near, number = raster(flat[index], -1.0 / z[index], w, h)
    rows, columns = np.nonzero(number >= 0)
    image = np.broadcast_to(np.asarray(background, float) ** 2.2, (h, w, 3)).copy()
    if len(rows):
        at = index[number[rows, columns]]
        share = weights(flat, at, columns + 0.5, rows + 0.5) / z[at]
        share /= share.sum(1, keepdims=True)
        n, t = blend(normals, at, share), blend(uv, at, share)
        frames, sign = tangents(points, uv, normals)
        tangent, turn = blend(frames, at, share), sign[at, 0]
        n /= np.linalg.norm(n, axis=1, keepdims=True)
        x = np.clip((t[:, 0] * sheet.size).astype(int), 0, sheet.size - 1)
        y = np.clip((t[:, 1] * sheet.size).astype(int), 0, sheet.size - 1)
        bump = sheet.normal[y, x]
        down = np.cross(n, tangent) * turn[:, None]
        n = tangent * bump[:, :1] + down * bump[:, 1:2] + n * bump[:, 2:]
        n /= np.linalg.norm(n, axis=1, keepdims=True)
        color, rough, metal, shade = sheet.color[y, x].astype(float) ** 2.2, sheet.rough[y, x], sheet.metal[y, x], sheet.shade[y, x]
        if plain:
            color, rough, metal, shade = np.full_like(color, 0.35), np.full_like(rough, 0.5), metal * 0, shade * 0 + 1
        view = eye - blend(points, at, share)
        view /= np.linalg.norm(view, axis=1, keepdims=True)
        facing = np.clip((n * view).sum(1), 0.02, 1)
        spec = 0.04 * (1 - metal)[:, None] + color * metal[:, None]
        body = color * (1 - metal)[:, None]
        light = np.zeros((len(rows), 3))
        behind = -view.mean(0) * [1, 1, 0]
        for direction, strength, tint in ((np.asarray(sun, float), 3.0, (1.0, 0.95, 0.86)), (behind * 1.0 + right * 0.9 + [0, 0, 0.8], 1.6, (0.8, 0.9, 1.0))):
            direction = direction / np.linalg.norm(direction)
            lit = np.clip(n @ direction, 0, 1)
            half = view + direction
            half /= np.linalg.norm(half, axis=1, keepdims=True)
            nh = np.clip((n * half).sum(1), 0, 1)
            a2 = np.maximum(rough, 0.1) ** 4
            d = a2 / (np.pi * (nh * nh * (a2 - 1) + 1) ** 2)
            k = (rough + 1) ** 2 / 8
            g = 1 / ((facing * (1 - k) + k) * (lit * (1 - k) + k) * 4)
            f = spec + (1 - spec) * ((1 - np.clip((view * half).sum(1), 0, 1)) ** 5)[:, None]
            light += (body / np.pi + (d * g)[:, None] * f) * (lit * strength)[:, None] * np.asarray(tint)
        # A plain sky over brown ground, in the mirror and all round.
        def sky(v, blur_):
            t = np.clip(v[:, 2] / (0.25 + blur_) * 0.5 + 0.5, 0, 1)[:, None]
            return np.array((0.16, 0.14, 0.12)) * (1 - t) + np.array((0.62, 0.72, 0.86)) * t
        light += body * sky(n, 1.0) * 0.8 * shade[:, None]
        mirror = 2 * (n * view).sum(1)[:, None] * n - view
        f = spec + (np.maximum(1 - rough[:, None], spec) - spec) * ((1 - facing) ** 5)[:, None]
        light += f * sky(mirror, rough) * (shade * (1 - 0.35 * rough))[:, None]
        image[rows, columns] = light * 1.35
    image = np.clip((image * (2.51 * image + 0.03)) / (image * (2.43 * image + 0.59) + 0.14), 0, 1) ** (1 / 2.2)
    small = image.reshape(height, fine, width, fine, 3).mean((1, 3))
    return Image.fromarray((small * 255 + 0.5).astype(np.uint8))
