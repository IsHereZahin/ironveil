"""Models the farm pickup, its trailer, the burnt-out saloon and their wheel, all of original design, the straw bale and the yard's stacks, skip and gravel heap, and paints their sheets.

    python -E -P Tools/BuildVehicles.py [vehicles|wheel|bale|yard ...]

Writes Local/Sources/Made/<Name>/<Name>.gltf with its .bin and textures/ (diff, arm, nor_gl), which
IronveilMapScans.cpp imports like the downloaded scans: `vehicles` holds the pickup, the wreck
and the farm trailer on one sheet. The panels' paint, rust and scratches come from CC0 scans under
Local/Sources/CC0 (ambientCG PaintedMetal004 and Rust009), the wheel is the scanned tyre on the scanned rim (Poly Haven
old_tyre, rusted_wheel_rim_01), and the yard's bark, sawn wood and stone from ambientCG Bark001, Bark014, Planks023A,
Planks037A and Gravel022; Local/Sources/fetch_models.py downloads them.

Built in centimetres, x forward, y to the left, z up, one half and its mirror. A body is one skin swept round the car's
plan: every upright station runs from the sill (or the wheel arch's edge, so an arch is cut as a true curve) over the
shoulder to the bonnet.
"""
import json
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageFilter

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
CC0 = os.path.join(ROOT, 'Local', 'Sources', 'CC0')
OUT = os.path.join(ROOT, 'Local', 'Sources', 'Made')
SHEET = 2048
DENSITY = 3.2


# ---------------------------------------------------------------------------------------------------------------------
# Triangles.

class Shape:
    """Triangle corners with their places on the sheet; `glass` marks the panes."""

    def __init__(self):
        self.points, self.uvs, self.glass = [], [], []

    def add(self, points, uvs, glass=False):
        points, uvs = np.asarray(points, float), np.asarray(uvs, float)
        area = np.linalg.norm(np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0]), axis=1)
        keep = area > 1e-3
        self.points.append(points[keep])
        self.uvs.append(uvs[keep])
        self.glass.append(np.full(int(keep.sum()), glass))

    def grid(self, points, uvs, out, keep=None, glass=False):
        """A sheet of quads through points[row, column], facing the direction `out` on the whole."""
        a, b, c, d = points[:-1, :-1], points[1:, :-1], points[1:, 1:], points[:-1, 1:]
        ua, ub, uc, ud = uvs[:-1, :-1], uvs[1:, :-1], uvs[1:, 1:], uvs[:-1, 1:]
        keep = np.ones(a.shape[:2], bool) if keep is None else keep
        normal = np.cross(b - a, c - a) + np.cross(c - a, d - a)
        out = np.broadcast_to(np.asarray(out, float), normal.shape)
        turned = (normal * out)[keep].sum() < 0
        first = np.stack([a, b, c], 2)[keep]
        second = np.stack([a, c, d], 2)[keep]
        first_uv = np.stack([ua, ub, uc], 2)[keep]
        second_uv = np.stack([ua, uc, ud], 2)[keep]
        order = [0, 2, 1] if turned else [0, 1, 2]
        self.add(np.concatenate([first, second])[:, order], np.concatenate([first_uv, second_uv])[:, order], glass)

    def append(self, other, mirrored=False):
        for points, uvs, glass in zip(other.points, other.uvs, other.glass):
            if mirrored:
                points = (points * [1.0, -1.0, 1.0])[:, [0, 2, 1]]
                uvs = uvs[:, [0, 2, 1]]
            self.points.append(points)
            self.uvs.append(uvs)
            self.glass.append(glass)

    def move(self, turn):
        self.points = [turn(p.reshape(-1, 3)).reshape(p.shape) for p in self.points]

    def merged(self):
        return np.concatenate(self.points), np.concatenate(self.uvs), np.concatenate(self.glass)


def smooth_normals(points, crease=42.0):
    """A normal for every corner: the mean of the faces that meet there within the crease angle, by their area."""
    cross = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
    unit = cross / np.maximum(np.linalg.norm(cross, axis=1, keepdims=True), 1e-9)
    keys = np.round(points.reshape(-1, 3) * 20).astype(np.int64)
    _, place = np.unique(keys, axis=0, return_inverse=True)
    place = place.ravel()
    order = np.argsort(place, kind='stable')
    starts = np.nonzero(np.r_[True, np.diff(place[order]) != 0])[0]
    out = np.zeros((len(place), 3))
    limit = np.cos(np.radians(crease))
    for start, end in zip(starts, np.r_[starts[1:], len(order)]):
        corners = order[start:end]
        faces = corners // 3
        near = (unit[faces] @ unit[faces].T) > limit
        out[corners] = near @ cross[faces]
    out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)
    return out.reshape(-1, 3, 3)


def sweep(shape, path, radius, sides, patch, closed=False):
    """A round bar along a path; `radius` one number or one per point."""
    path = np.asarray(path, float)
    radius = np.broadcast_to(np.asarray(radius, float), (len(path),))
    along = np.roll(path, -1, 0) - np.roll(path, 1, 0) if closed else np.gradient(path, axis=0)
    along /= np.linalg.norm(along, axis=1, keepdims=True)
    up = np.array([0.0, 0.0, 1.0]) if abs(along[:, 2]).max() < 0.9 else np.array([1.0, 0.0, 0.0])
    side = np.cross(along, up)
    side /= np.linalg.norm(side, axis=1, keepdims=True)
    up = np.cross(side, along)
    turn = np.linspace(0, 2 * np.pi, sides + 1)
    rows = np.arange(len(path) + 1) % len(path) if closed else np.arange(len(path))
    points = path[rows, None] + (side[rows, None] * np.cos(turn)[None, :, None] + up[rows, None] * np.sin(turn)[None, :, None]) * radius[rows, None, None]
    uv = patch.spread(np.linspace(0, 1, len(rows))[:, None] * np.ones(sides + 1), np.linspace(0, 1, sides + 1)[None] * np.ones((len(rows), 1)))
    shape.grid(points, uv, (points[:-1, :-1] + points[1:, 1:]) / 2 - (path[rows[:-1], None] + path[rows[1:], None]) / 2)
    if not closed:
        for end, sign in ((0, -1.0), (-1, 1.0)):
            fan = np.stack([np.repeat(path[end][None], sides, 0), points[end, :-1], points[end, 1:]], 1)
            facing = (np.cross(fan[:, 1] - fan[:, 0], fan[:, 2] - fan[:, 0]) @ along[end] * sign).sum() > 0
            shape.add(fan if facing else fan[:, [0, 2, 1]], np.repeat(patch.spread(np.array([[0.4, 0.5, 0.6]]), np.array([[0.4, 0.6, 0.5]])), sides, 0))


def lathe(shape, origin, axis, profile, sides, patch):
    """A turned part: profile of (along the axis, radius) from its front to its back, seen from outside."""
    axis = np.asarray(axis, float) / np.linalg.norm(axis)
    side = np.cross(axis, [0.0, 0.0, 1.0] if abs(axis[2]) < 0.9 else [1.0, 0.0, 0.0])
    side /= np.linalg.norm(side)
    up = np.cross(side, axis)
    turn = np.linspace(0, 2 * np.pi, sides + 1)
    ring = side[None] * np.cos(turn)[:, None] + up[None] * np.sin(turn)[:, None]
    profile = np.asarray(profile, float)
    points = np.asarray(origin, float) + axis * profile[:, 0][:, None, None] + ring[None] * profile[:, 1][:, None, None]
    reach = profile[:, 1].max()
    uv = patch.spread(0.5 + 0.49 * np.cos(turn)[None] * profile[:, 1][:, None] / reach, 0.5 - 0.49 * np.sin(turn)[None] * profile[:, 1][:, None] / reach)
    step = np.diff(profile, axis=0)
    # Out of the turned solid: across the profile's run, away from the axis.
    middle = (ring[:-1] + ring[1:]) / 2
    out = middle[None] * -step[:, 0][:, None, None] + axis * step[:, 1][:, None, None]
    for row in range(len(profile) - 1):
        shape.grid(points[row:row + 2], uv[row:row + 2], out[row:row + 1])


def box(shape, center, half, patch, bevel=0.0, turn=None, scale=None):
    """A box, its edges cut back by `bevel`, each face spread over its patch."""
    half = np.asarray(half, float)
    lines = [np.array([-h, -h + bevel, h - bevel, h]) if bevel > 0 else np.array([-h, h]) for h in half]
    for axis in range(3):
        for sign in (-1.0, 1.0):
            a, b = [k for k in range(3) if k != axis]
            points = np.zeros((len(lines[a]), len(lines[b]), 3))
            points[..., a] = lines[a][:, None]
            points[..., b] = lines[b][None]
            points[..., axis] = sign * half[axis]
            if bevel > 0:
                # Onto the bevel: the outer ring of each face pulled to where the three faces' cuts meet.
                core = np.clip(points, -(half - bevel), half - bevel)
                away = points - core
                length = np.linalg.norm(away, axis=-1, keepdims=True)
                points = core + away / np.maximum(length, 1e-9) * bevel
            uv = patch.spread((points[..., a] / half[a] + 1) / 2, (1 - points[..., b] / half[b]) / 2)
            out = np.zeros(3)
            out[axis] = sign
            placed = points if turn is None else points @ np.asarray(turn).T
            shape.grid(placed + center, uv, out if turn is None else np.asarray(turn) @ out)


def tilt(axis, degrees):
    c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
    return {'x': np.array([[1, 0, 0], [0, c, -s], [0, s, c]]), 'y': np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]]), 'z': np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])}[axis]


# ---------------------------------------------------------------------------------------------------------------------
# The sheet: the body's side, top, front and back laid flat, and patches of what the small parts are made of.

class Patch:
    """A rectangle of the sheet (pixels) that small parts are spread over."""

    def __init__(self, x, y, width, height):
        self.box = (x, y, width, height)

    def spread(self, u, v):
        x, y, width, height = self.box
        return np.stack(np.broadcast_arrays((x + 3 + np.clip(u, 0, 1) * (width - 6)) / SHEET, (y + 3 + np.clip(v, 0, 1) * (height - 6)) / SHEET), -1)


class Flat:
    """A body's flat drawing from the sheet's row `row` down: side over top, front over back at the right; both sides share one."""

    def __init__(self, tail, nose, top, low, row=0):
        self.row = row
        self.tail, self.nose, self.top, self.low = tail - 4.0, nose + 4.0, top + 2.0, low - 4.0
        self.width = (self.nose - self.tail) * DENSITY
        self.height = (self.top - self.low) * DENSITY
        self.half = 100.0 * DENSITY

    def side(self, p):
        return np.stack([(p[..., 0] - self.tail) * DENSITY, self.row + (self.top - p[..., 2]) * DENSITY], -1) / SHEET

    def over(self, p):
        return np.stack([(p[..., 0] - self.tail) * DENSITY, self.row + self.height + np.abs(p[..., 1]) * DENSITY], -1) / SHEET

    def front(self, p):
        return np.stack([self.width + np.abs(p[..., 1]) * DENSITY, self.row + (self.top - p[..., 2]) * DENSITY], -1) / SHEET

    def back(self, p):
        return np.stack([self.width + (self.top - p[..., 2]) * DENSITY, self.row + self.height + np.abs(p[..., 1]) * DENSITY], -1) / SHEET


PATCHES_Y = 1470
STEEL = Patch(0, PATCHES_Y, 256, 256)
RUBBER = Patch(256, PATCHES_Y, 128, 128)
UNDER = Patch(384, PATCHES_Y, 128, 128)
PLASTIC = Patch(256, PATCHES_Y + 128, 128, 128)
LAMP = Patch(384, PATCHES_Y + 128, 128, 128)
SEAT = Patch(512, PATCHES_Y, 256, 256)
TAIL = Patch(768, PATCHES_Y, 64, 128)
AMBER = Patch(832, PATCHES_Y, 64, 64)
PLATE = Patch(768, PATCHES_Y + 128, 128, 64)
LINING = Patch(896, PATCHES_Y, 128, 256)
WOOD = Patch(1024, PATCHES_Y, 640, 512)
PAINT = Patch(1664, PATCHES_Y, 256, 256)
BURNT = Patch(1664, PATCHES_Y + 256, 384, 256)
BOARDS = Patch(0, PATCHES_Y + 256, 1024, 256)
BOARD_ROWS = 5


def shrink(image, width, height):
    return np.asarray(Image.fromarray(image).resize((width, height), Image.LANCZOS), float) / 255.0


def scan(folder, name, size, mode='RGB'):
    return np.asarray(Image.open(os.path.join(CC0, 'ambientCG', folder, '%s_2K-JPG_%s.jpg' % (folder, name))).convert(mode).resize((size, size), Image.LANCZOS), float) / 255.0


def tiled(image, height, width, shift=(0, 0)):
    rows = (np.arange(height) + shift[0]) % image.shape[0]
    columns = (np.arange(width) + shift[1]) % image.shape[1]
    return image[rows][:, columns]


def clouds(height, width, size, seed, octaves=5):
    """Noise from 0 to 1 with blobs about `size` pixels across."""
    random = np.random.default_rng(seed)
    total, weight, amount = np.zeros((height, width)), 0.0, 1.0
    for octave in range(octaves):
        cell = max(size / 2 ** octave, 1.5)
        cells = random.random((int(height / cell) + 3, int(width / cell) + 3)).astype(np.float32)
        big = np.asarray(Image.fromarray(cells).resize((int(cells.shape[1] * cell), int(cells.shape[0] * cell)), Image.BICUBIC))
        total += big[:height, :width] * amount
        weight += amount
        amount *= 0.55
    total /= weight
    return np.clip((total - 0.5) * 2.0 + 0.5, 0, 1)


def step(low, high, value):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def mix(a, b, share):
    return a + (np.asarray(b) - a) * share[..., None]


def blurred(mask, radius):
    return np.asarray(Image.fromarray((np.clip(mask, 0, 1) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(radius)), float) / 255.0


def smeared(mask, length):
    """Run downward, as rust and rain do: each pixel keeps the most of what is above it, fading over `length`."""
    out = mask.copy()
    fade = np.exp(-1.0 / length)
    for row in range(1, len(out)):
        out[row] = np.maximum(out[row], out[row - 1] * fade)
    return out


class Canvas:
    """The sheet being painted: colour (0..1, sRGB), roughness, occlusion and height (cm)."""

    def __init__(self):
        self.color = np.full((SHEET, SHEET, 3), 0.3)
        self.rough = np.full((SHEET, SHEET), 0.8)
        self.shade = np.ones((SHEET, SHEET))
        self.height = np.zeros((SHEET, SHEET))

    def lay(self, x, y, color, rough, shade, height):
        rows, columns = color.shape[:2]
        rows, columns = min(rows, SHEET - y), min(columns, SHEET - x)
        self.color[y:y + rows, x:x + columns] = color[:rows, :columns]
        self.rough[y:y + rows, x:x + columns] = np.broadcast_to(rough, color.shape[:2])[:rows, :columns]
        self.shade[y:y + rows, x:x + columns] = np.broadcast_to(shade, color.shape[:2])[:rows, :columns]
        self.height[y:y + rows, x:x + columns] = np.broadcast_to(height, color.shape[:2])[:rows, :columns]

    def save(self, folder, name):
        textures = os.path.join(folder, 'textures')
        os.makedirs(textures, exist_ok=True)

        def write(values, kind):
            Image.fromarray((np.clip(values, 0, 1) * 255 + 0.5).astype(np.uint8)).save(os.path.join(textures, '%s_%s_2k.jpg' % (name, kind)), quality=95, subsampling=0)
        write(self.color, 'diff')
        write(np.stack([self.shade, self.rough, np.zeros_like(self.rough)], -1), 'arm')
        # Height in centimetres to a slope per pixel; OpenGL's green points up the image.
        down, right = np.gradient(self.height * DENSITY)
        normal = np.stack([-right, down, np.ones_like(down)], -1)
        write(normal / np.linalg.norm(normal, axis=-1, keepdims=True) * 0.5 + 0.5, 'nor_gl')


# ---------------------------------------------------------------------------------------------------------------------
# A car's body.

def arch_floor(x, arches, sill):
    """The body's lower edge over x: the sill, or a wheel arch's curve."""
    floor = np.full(np.shape(x), float(sill))
    for center, middle, radius in arches:
        inside = np.abs(x - center) < radius
        rise = middle + np.sqrt(np.maximum(radius ** 2 - (x - center) ** 2, 0))
        floor = np.where(inside, np.maximum(floor, rise), floor)
    return floor


def arch_gap(x, z, arches):
    """How far (cm) a point lies outside the nearest arch's edge."""
    gap = np.full(np.broadcast(x, z).shape, 1e3)
    for center, middle, radius in arches:
        gap = np.minimum(gap, np.hypot(x - center, z - middle) - radius)
    return gap


class Skin:
    """
    The skin from tail to nose along one side and round both ends to the middle: `stations` along x between the corners,
    `rows` heights, `width(z)` half the car's breadth, `deck(x)` the shoulder's height, `lean_nose(z)` and `lean_tail(z)`
    how far the ends stand back at a height.
    """

    def __init__(self, tail, nose, stations, across, rows, width, taper, deck, arches, sill, lean_nose=lambda z: 0 * z, lean_tail=lambda z: 0 * z, corner=8.0, front_low=None, back_low=None):
        self.tail, self.nose, self.corner = tail, nose, corner
        turns = np.radians([22.5, 45.0, 67.5])
        # A station: its x, how much of the breadth it has, how far round the corner, and whether it is an end's face.
        plan = [('back', f, 0) for f in across] + [('back turn', 0, a) for a in turns[::-1]] + [('side', x, 0) for x in [tail + corner] + list(stations) + [nose - corner]] \
            + [('front turn', 0, a) for a in turns] + [('front', f, 0) for f in across[::-1]]
        self.plan = plan
        self.kinds = np.array([p[0] for p in plan])
        shoulder = [(0.0, -4.5), (0.6, -2.3), (2.2, -0.6), (4.5, 0.0)]
        heights = [('row', z) for z in rows] + [('shoulder', s) for s in shoulder]
        self.points = np.zeros((len(plan), len(heights), 3))
        top_row = rows[-1]
        for i, (kind, value, angle) in enumerate(plan):
            for j, (what, amount) in enumerate(heights):
                x_here = {'back': tail, 'back turn': tail + corner * (1 - np.sin(angle)), 'front turn': nose - corner * (1 - np.sin(angle)), 'front': nose}.get(kind, value)
                top = deck(x_here)
                inset = 0.0
                if what == 'row':
                    # Rows above the last fixed one are squeezed under the shoulder where the deck falls.
                    z = min(amount, top - 5.0 - 0.4 * (top_row - amount)) if amount > top - 5.0 - 0.4 * (top_row - amount) else amount
                else:
                    inset, drop = amount
                    z = top + drop
                low = sill
                if kind == 'side':
                    low = float(arch_floor(np.array(x_here), arches, sill))
                elif kind.startswith('front'):
                    low = front_low or sill
                else:
                    low = back_low or sill
                z = max(z, low)
                half = float(width(z)) * float(taper(x_here)) - inset
                front_x, back_x = nose - lean_nose(z) - inset, tail + lean_tail(z) + inset
                round_ = max(corner - inset, 0.5)
                if kind == 'side':
                    x, y = value, half
                    # The ends' lean fades in over the last 40 cm.
                    x = x - lean_nose(z) * step(nose - 48.0, nose - corner, value) + lean_tail(z) * step(tail + 48.0, tail + corner, value) * (value < 0)
                elif kind == 'front':
                    x, y = front_x, value * (half - round_)
                elif kind == 'back':
                    x, y = back_x, value * (half - round_)
                elif kind == 'front turn':
                    x, y = front_x - round_ * (1 - np.sin(angle)), half - round_ * (1 - np.cos(angle))
                else:
                    x, y = back_x + round_ * (1 - np.sin(angle)), half - round_ * (1 - np.cos(angle))
                self.points[i, j] = x, y, z
        # The arches' lips stand out a little.
        gap = arch_gap(self.points[..., 0], self.points[..., 2], arches)
        side = self.kinds == 'side'
        self.points[side, :, 1] += (2.4 * np.exp(-np.maximum(gap, 0) ** 2 / 45.0))[side]
        self.rim = self.points[:, -1]

    def draw(self, shape, flat, keep):
        """The skin's faces where keep(kind, middle of the face) holds."""
        points = self.points
        middle = (points[:-1, :-1] + points[1:, 1:]) / 2
        half = len(self.kinds) - 1
        faces = np.array(['back' if self.kinds[i].startswith('back') and self.kinds[i + 1] != 'side' else 'front' if self.kinds[i + 1].startswith('front') and self.kinds[i] != 'side'
                          else 'side' for i in range(half)])
        kept = np.array([[keep(faces[i], middle[i, j]) for j in range(middle.shape[1])] for i in range(half)])
        for face, project in (('back', flat.back), ('side', flat.side), ('front', flat.front)):
            rows = np.nonzero(faces == face)[0]
            if len(rows) == 0:
                continue
            block = points[rows[0]:rows[-1] + 2]
            out = {'back': [-1.0, 0.3, 0.2], 'front': [1.0, 0.3, 0.2], 'side': [0.0, 1.0, 0.2]}[face]
            shape.grid(block, project(block), out, kept[rows[0]:rows[-1] + 1])

    def deck(self, shape, flat, low, high, columns, height):
        """The top between two x, from the shoulder in to the middle: height(x, share of the breadth) over the shoulder's."""
        rim = self.rim
        side = [i for i, kind in enumerate(self.kinds) if low - 0.1 <= rim[i, 0] <= high + 0.1 and kind in ('side', 'front turn', 'back turn')]
        ends = [i for i, kind in enumerate(self.kinds) if kind in ('front', 'back') and low - 0.1 <= rim[i, 0] <= high + 0.1 and abs(self.plan[i][1] - max(columns)) < 1e-6]
        rows = sorted(side + ends, key=lambda i: rim[i, 0])
        points = np.zeros((len(rows), len(columns), 3))
        for r, i in enumerate(rows):
            for c, share in enumerate(columns):
                points[r, c] = rim[i, 0], rim[i, 1] * share / max(columns), rim[i, 2] + height(rim[i, 0], share)
        shape.grid(points, flat.over(points), [0.0, 0.0, 1.0])

    def underside(self, shape, arches, sill, depth=34.0):
        """The sill turned in under the body and the wheel wells' dark shells."""
        side = np.nonzero(self.kinds == 'side')[0]
        edge = self.points[side, 0]
        turned = edge - [0.0, 3.5, 0.0]
        strip = np.stack([edge, turned], 1)
        shape.grid(strip, UNDER.spread(np.linspace(0, 1, len(edge))[:, None] * np.ones(2), np.array([[0.1, 0.4]]) * np.ones((len(edge), 1))), [0.0, 0.0, -1.0])
        for center, middle, radius in arches:
            # From just under the sill, over the wheel.
            foot = np.arcsin(np.clip((sill - 3.0 - middle) / (radius + 1.5), -1, 1))
            turn = np.linspace(foot, np.pi - foot, 15)
            curve = np.stack([center + (radius + 1.5) * np.cos(turn), np.zeros(15), middle + (radius + 1.5) * np.sin(turn)], -1)
            outer = float(np.interp(center, edge[:, 0], edge[:, 1])) - 3.0
            rows = np.stack([curve + [0.0, outer, 0.0], curve + [0.0, outer - depth, 0.0], curve * [0.0, 0.0, 0.0] + [center, outer - depth, middle]], 0)
            uv = UNDER.spread(np.linspace(0, 1, 15)[None] * np.ones((3, 1)), np.array([[0.0], [0.6], [1.0]]) * np.ones((1, 15)))
            shape.grid(rows[:2], uv[:2], np.array([center, 0.0, middle]) * [1, 0, 1] - (curve[:-1] + curve[1:])[None] / 2)
            shape.grid(rows[1:], uv[1:], [0.0, 1.0, 0.0])


class Cabin:
    """The glasshouse: a ring of pillars between the belt and the roof, its windows cut out, glazed and lined, and the roof."""

    def __init__(self, low, high, low_z, high_z, bulge=1.5):
        # Each ring: nose x at the middle, its bow, half breadth, front corner radius, back x, back corner radius.
        self.low, self.high, self.low_z, self.high_z, self.bulge = low, high, low_z, high_z, bulge
        seam = 0.022
        self.front = [0.0, 0.35, 0.7, 0.93, 0.93 + seam]
        self.side = [0.055 - seam, 0.055, 0.35, 0.65, 0.87, 0.87 + seam]
        self.back = [0.86 + seam, 0.86, 0.5, 0.0]
        self.levels = [0.0, 0.055, 0.085, 0.3, 0.6, 0.885, 0.915, 1.0]

    def ring(self, spec, inset=0.0):
        nose, bow, half, front_round, tail, back_round = spec
        nose, half, tail = nose - inset, half - inset, tail + inset
        points = []
        wide = half - front_round
        for share in self.front:
            points.append((nose - bow * share ** 2, wide * share))
        corner = np.array([nose - bow - front_round, wide])
        for angle in np.radians([67.5, 45, 22.5]):
            points.append(tuple(corner + front_round * np.array([np.sin(angle), np.cos(angle)])))
        start, end = corner[0], tail + back_round
        for share in self.side:
            points.append((start + (end - start) * share, half))
        for angle in np.radians([22.5, 45, 67.5]):
            points.append((end - back_round * np.sin(angle), half - back_round * (1 - np.cos(angle))))
        for share in self.back:
            points.append((tail, (half - back_round) * share))
        return np.array(points)

    def wall(self, inset):
        low, high = self.ring(self.low, inset), self.ring(self.high, inset)
        rows = []
        for level in self.levels:
            flat_ring = low + (high - low) * level
            swell = 1.0 + self.bulge / 80.0 * np.sin(np.pi * level)
            rows.append(np.column_stack([flat_ring[:, 0], flat_ring[:, 1] * swell, np.full(len(low), self.low_z + (self.high_z - self.low_z) * level)]))
        return np.array(rows).transpose(1, 0, 2)

    def draw(self, shape, flat, glazed, lining, seal=RUBBER):
        front, side, back = len(self.front), len(self.side), len(self.back)
        outer, inner, pane = self.wall(0.0), self.wall(4.0), self.wall(1.6)
        first_side = front + 3
        first_back = first_side + side + 3
        columns = {'front': (0, 3), 'side': (first_side + 1, first_side + 4), 'back': (first_back + 1, first_back + 3)}
        hole = np.zeros((len(outer) - 1, len(self.levels) - 1), bool)
        for low, high in columns.values():
            hole[low:high, 2:5] = True
        frame = np.zeros_like(hole)
        for low, high in columns.values():
            frame[max(low - 1, 0):high + 1, 1:6] = True
        frame &= ~hole
        place = np.arange(len(outer) - 1)
        for project, chosen, out in ((flat.front, place < front + 1, [1.0, 0.2, 0.1]), (flat.side, (place >= front + 1) & (place < first_back - 2), [0.0, 1.0, 0.1]), (flat.back, place >= first_back - 2, [-1.0, 0.2, 0.1])):
            shape.grid(outer, project(outer), out, ~hole & ~frame & chosen[:, None])
            shape.grid(outer, seal.spread(np.full(outer.shape[:2], 0.5), np.full(outer.shape[:2], 0.5)), out, frame & chosen[:, None])
            shape.grid(inner, lining.spread(np.linspace(0, 1, len(inner))[:, None] * np.ones(len(self.levels)), np.linspace(1, 0, len(self.levels))[None] * np.ones((len(inner), 1))), -np.array(out), ~hole & chosen[:, None])
        for name, (low, high) in columns.items():
            # The reveal round each opening, from the skin in to the lining, and the pane set in it.
            loop = [(low, j) for j in range(2, 6)] + [(i, 5) for i in range(low + 1, high + 1)] + [(high, j) for j in range(4, 1, -1)] + [(i, 2) for i in range(high - 1, low - 1, -1)]
            if name in ('front', 'back'):
                # The half's edge at the middle has no reveal: the other half carries on.
                loop = [(i, 2) for i in range(low, high + 1)] + [(high, j) for j in range(3, 6)] + [(i, 5) for i in range(high - 1, low - 1, -1)] if name == 'front' else \
                    [(i, 2) for i in range(high, low - 1, -1)] + [(low, j) for j in range(3, 6)] + [(i, 5) for i in range(low + 1, high + 1)]
            edge = np.array([[outer[i, j], inner[i, j]] for i, j in loop])
            middle = outer[low:high + 1, 2:6].reshape(-1, 3).mean(0) * ([1, 0, 1] if name != 'side' else [1, 1, 1])
            spot = np.full(edge.shape[:2], 0.5)
            shape.grid(edge, seal.spread(spot, spot), middle - (edge[:-1, :-1] + edge[1:, 1:]) / 2)
            if glazed.get(name):
                sheet = pane[low:high + 1, 2:6]
                u = np.linspace(0, 1, high - low + 1)[:, None] * np.ones(4)
                v = np.array([1.0, 1 - 0.35, 1 - 0.7, 0.0])[None] * np.ones((high - low + 1, 1))
                corner_u, corner_v, width, height = glazed[name]
                shape.grid(sheet, np.stack([corner_u + u * width, corner_v + v * height], -1), {'front': [1.0, 0.0, 0.4], 'side': [0.0, 1.0, 0.1], 'back': [-1.0, 0.0, 0.1]}[name], glass=True)
        # The roof: the ring drawn in to the middle line over a rounded edge, a rain gutter's lip along its foot.
        top = outer[:, -1]
        middle_x = (self.high[0] + self.high[4]) / 2
        steps = [(0.0, 0.0), (-0.012, 0.8), (-0.004, 2.4), (0.03, 4.4), (0.08, 5.8), (0.2, 7.2), (0.5, 8.6), (0.8, 9.2), (1.0, 9.4)]
        roof = np.array([np.column_stack([top[:, 0] + (middle_x - top[:, 0]) * share, top[:, 1] * (1 - share), top[:, 2] + rise]) for share, rise in steps])
        shape.grid(roof, flat.over(roof), [0.0, 0.0, 1.0])
        under = inner[:, -1]
        ceiling = np.array([under, np.column_stack([np.full(len(under), middle_x), under[:, 1] * 0, under[:, 2] + 2.0])])
        shape.grid(ceiling, lining.spread(np.linspace(0, 1, len(under))[None] * np.ones((2, 1)), np.array([[0.1], [0.4]]) * np.ones((1, len(under)))), [0.0, 0.0, -1.0])


# ---------------------------------------------------------------------------------------------------------------------
# The pickup.

PICKUP_ARCHES = ((148.0, 35.0, 44.0), (-146.0, 35.0, 44.0))
PICKUP_FLAT = Flat(-262.0, 246.0, 180.0, 40.0)
GLASS_FRONT = (0.0, 0.0, 0.5, 0.5)
GLASS_SIDE = (0.5, 0.0, 0.5, 0.5)
GLASS_BACK = (0.0, 0.5, 0.5, 0.5)


def arch_stations(center, radius, sill, middle):
    """Columns round an arch, closest where its edge is steepest."""
    reach = np.sqrt(radius ** 2 - (sill - middle) ** 2)
    turn = np.linspace(0, np.pi, 17)
    return [center - reach * np.cos(a) for a in turn]


def pickup():
    flat = PICKUP_FLAT
    sill = 44.0
    half = Shape()
    rows = [44.0, 50.0, 58.0, 66.0, 74.0, 82.0, 86.5, 88.0, 94.0, 95.5]
    width = lambda z: np.interp(z, [44.0, 50.0, 60.0, 75.0, 86.5, 88.0, 94.0, 95.5, 106.0], [90.0, 92.0, 93.3, 94.2, 94.5, 93.1, 93.1, 94.2, 91.8])
    front_arch, back_arch = PICKUP_ARCHES
    # Cab and front end.
    taper = lambda x: 1.0 - 0.035 * step(110.0, 236.0, x)
    deck = lambda x: 106.0 - 5.0 * step(60.0, 236.0, x)
    across = [0.0, 0.3, 0.56, 0.6, 0.66, 0.8, 0.94, 1.0]
    stations = [-60.0, -30.0, 0.0, 30.0, 52.0, 58.0, 72.0, 90.0] + arch_stations(front_arch[0], front_arch[2], sill, front_arch[1]) + [204.0, 214.0]
    lean = lambda z: np.interp(z, [44.0, 60.0, 90.0, 106.0], [3.0, 0.5, 0.0, 2.5])
    body = Skin(-83.0, 234.0, stations, across, rows, width, taper, deck, (front_arch,), sill, lean_nose=lean, corner=9.0, front_low=52.0)
    grille = lambda kind, p: not (kind == 'front' and 66.0 < p[2] < 91.0 and p[1] < 0.96 * 81.0)
    body.draw(half, flat, lambda kind, p: grille(kind, p) and not (kind == 'back' and p[2] > 100.0))
    bonnet = lambda x, share: (4.2 * (1 - share ** 2) + 1.8 * step(0.64, 0.56, share)) * step(226.0, 196.0, x)
    body.deck(half, flat, 52.0, 226.0, across, bonnet)
    body.underside(half, (front_arch,), sill)
    # The cab's top behind the bonnet, seen only as a rim round the glasshouse.
    body.deck(half, flat, -80.0, 52.5, [0.93, 0.97, 1.0], lambda x, share: 0.0 * share)
    # The grille: a recess, its bars and frame, a round lamp in its own panel, a sidelight in the valance.
    face = 234.0
    deep = 226.5
    corners = np.array([[[face - 0.5, 0.0, 91.0], [deep, 0.0, 91.0]], [[face - 0.5, 80.5, 91.0], [deep, 80.5, 91.0]]])
    half.grid(corners, PLASTIC.spread(corners[..., 1] / 90, (corners[..., 0] - 220) / 20), [0.0, 0.0, -1.0])
    half.grid(corners - [0.0, 0.0, 25.0], PLASTIC.spread(corners[..., 1] / 90, (corners[..., 0] - 220) / 20), [0.0, 0.0, 1.0])
    ends = np.array([[[face - 1.0, 80.5, 66.0], [deep, 80.5, 66.0]], [[face - 1.0, 80.5, 91.0], [deep, 80.5, 91.0]]])
    half.grid(ends, PLASTIC.spread(ends[..., 2] / 100, (ends[..., 0] - 220) / 20), [0.0, -1.0, 0.0])
    plate = np.array([[[deep, 0.0, 66.0], [deep, 81.0, 66.0]], [[deep, 0.0, 91.0], [deep, 81.0, 91.0]]])
    half.grid(plate, UNDER.spread(plate[..., 1] / 90, (plate[..., 2] - 60) / 40), [1.0, 0.0, 0.0])
    for z in np.linspace(69.0, 88.0, 6):
        box(half, [face - 2.2, 26.5, z], [1.6, 26.5, 0.75], STEEL)
    for y in (18.0, 36.0, 53.5):
        box(half, [face - 2.6, y, 78.5], [1.6, 0.7, 12.0], STEEL)
    lamp = np.array([face - 2.0, 68.0, 78.5])
    box(half, lamp - [1.6, 0.0, 0.0], [1.4, 13.0, 12.2], STEEL, 0.6)
    lathe(half, lamp, [1.0, 0.0, 0.0], [(3.0, 8.7), (3.6, 10.2), (2.8, 11.4), (-1.0, 11.6)], 20, STEEL)
    lathe(half, lamp, [1.0, 0.0, 0.0], [(4.2, 0.0), (3.8, 4.0), (3.0, 7.0), (1.6, 9.0)], 20, LAMP)
    box(half, [face - 1.0, 68.0, 60.0], [1.4, 9.0, 2.6], AMBER, 0.5)
    # Bumpers: a bent steel section wrapping the corners, on two irons.
    bumper(half, [(244.0, 0.0), (244.0, 40.0), (242.5, 72.0), (239.0, 88.0), (233.0, 95.0), (218.0, 97.0)], 48.5, 61.5)
    bumper(half, [(-264.0, 0.0), (-264.0, 60.0), (-262.5, 84.0), (-257.0, 93.0), (-246.0, 95.5)], 50.0, 61.0)
    box(half, [238.0, 38.0, 54.0], [6.0, 3.0, 4.0], UNDER)
    box(half, [-258.0, 38.0, 55.0], [6.0, 3.0, 4.0], UNDER)

    # The glasshouse.
    cabin = Cabin((62.0, 9.0, 85.5, 9.0, -80.0, 6.0), (24.0, 5.0, 73.0, 8.0, -74.0, 6.0), 105.5, 168.0)
    cabin.draw(half, flat, {'front': GLASS_FRONT, 'side': GLASS_SIDE, 'back': GLASS_BACK}, LINING)
    # Inside: floor, the wall under each window, the bulkhead, the dash, the bench.
    floor = np.array([[[-78.0, 0.0, 60.0], [-78.0, 86.0, 60.0]], [[52.0, 0.0, 60.0], [52.0, 86.0, 60.0]]])
    half.grid(floor, UNDER.spread(floor[..., 0] / 140 + 0.5, floor[..., 1] / 90), [0.0, 0.0, 1.0])
    door = np.array([[[-78.0, 86.5, 60.0], [-78.0, 84.0, 107.0]], [[52.0, 86.5, 60.0], [52.0, 84.0, 107.0]]])
    half.grid(door, LINING.spread(door[..., 0] / 140 + 0.5, 1 - (door[..., 2] - 60) / 48), [0.0, -1.0, 0.0])
    for x, out in ((-78.0, 1.0), (52.0, -1.0)):
        wall = np.array([[[x, 0.0, 60.0], [x, 87.0, 60.0]], [[x, 0.0, 107.0], [x, 87.0, 107.0]]])
        half.grid(wall, LINING.spread(wall[..., 1] / 90, 1 - (wall[..., 2] - 60) / 48), [out, 0.0, 0.0])
    box(half, [44.0, 41.0, 98.0], [14.0, 42.0, 9.0], PLASTIC, 3.0)
    box(half, [-40.0, 36.0, 74.0], [25.0, 36.5, 9.0], SEAT, 4.0)
    box(half, [-66.0, 36.0, 101.0], [7.0, 36.5, 24.0], SEAT, 4.0, tilt('y', -12.0))
    # A mirror on its arm, the door handle, a wiper.
    sweep(half, [(43.0, 91.0, 105.0), (45.0, 99.0, 109.0), (46.0, 104.0, 114.0)], 0.9, 6, STEEL)
    box(half, [45.5, 105.0, 122.0], [2.6, 7.0, 9.5], PLASTIC, 1.5, tilt('z', -8.0))
    box(half, [-46.0, 95.6, 98.6], [7.0, 1.1, 1.3], STEEL, 0.5)
    sweep(half, [(60.0, 12.0, 108.0), (47.0, 40.0, 126.0)], 0.6, 5, PLASTIC)

    # The bed: its skin, the rolled top edge, the inside, the wheel boxes, the plank floor, the tailgate's lamps.
    bed_stations = [-240.0, -222.0, -206.0] + arch_stations(back_arch[0], back_arch[2], sill + 4.0, back_arch[1]) + [-96.0]
    bed = Skin(-252.0, -87.0, bed_stations, across, [48.0] + rows[1:], width, lambda x: 1.0 + 0.0 * x, lambda x: 106.0 + 0.0 * x, (back_arch,), 48.0, corner=5.0)
    bed.draw(half, flat, lambda kind, p: True)
    bed.underside(half, (back_arch,), 48.0)
    inward = np.array([[np.clip(p[0], -246.0, -93.0), min(p[1], 84.0), 106.4] for p in bed.rim])
    lip = np.array([bed.rim, inward])
    half.grid(lip, flat.over(lip), [0.0, 0.0, 1.0])
    down = np.array([inward, inward * [1, 1, 0] + [0.0, 0.0, 66.0]])
    along = np.linspace(0, 1, len(inward))
    half.grid(down, PAINT.spread(along[None] * np.ones((2, 1)), np.array([[0.05], [0.95]]) * np.ones((1, len(inward)))),
              np.array([-170.0, 0.0, 86.0]) - (down[:-1, :-1] + down[1:, 1:]) / 2)
    planks = np.array([[[x, y, 66.0] for y in (0.0, 42.0, 84.0)] for x in (-246.0, -170.0, -93.0)])
    half.grid(planks, WOOD.spread((planks[..., 0] + 246.0) / 153.0, planks[..., 1] / 168.0), [0.0, 0.0, 1.0])
    box(half, [-146.0, 73.0, 75.0], [43.0, 11.5, 10.0], PAINT, 3.0)
    box(half, [-251.5, 88.3, 84.0], [2.0, 4.0, 10.0], TAIL, 0.6)
    # Under it: the frame's rails, the axles.
    box(half, [-10.0, 40.0, 45.0], [236.0, 4.0, 5.0], UNDER)
    tray = np.array([[[-250.0, 0.0, 50.0], [-250.0, 58.0, 50.0]], [[228.0, 0.0, 50.0], [228.0, 58.0, 50.0]]])
    half.grid(tray, UNDER.spread(tray[..., 0] / 500 + 0.5, tray[..., 1] / 60), [0.0, 0.0, -1.0])
    for x in (148.0, -146.0):
        sweep(half, [(x, 0.0, 35.0), (x, 70.0, 35.0)], 4.5, 8, UNDER)

    car = Shape()
    car.append(half)
    car.append(half, mirrored=True)
    # What there is one of: the wheel, its column, the number plates, the filler cap, the exhaust.
    hub = np.array([22.0, 38.0, 112.0])
    lean_back = tilt('y', 28.0)
    ring = np.array([hub + lean_back @ np.array([0.0, 18.5 * np.cos(a), 18.5 * np.sin(a)]) for a in np.linspace(0, 2 * np.pi, 17)[:-1]])
    sweep(car, ring, 1.3, 6, PLASTIC, closed=True)
    sweep(car, [hub, hub + [22.0, 0.0, -14.0]], 2.4, 6, PLASTIC)
    for a in np.radians([90.0, 210.0, 330.0]):
        sweep(car, [hub, hub + lean_back @ np.array([0.0, 18.0 * np.cos(a), 18.0 * np.sin(a)])], 0.9, 5, PLASTIC)
    box(car, [246.0, 0.0, 55.0], [0.5, 20.0, 5.0], PLATE)
    box(car, [-266.0, 0.0, 55.5], [0.5, 20.0, 5.0], PLATE)
    lathe(car, [-100.0, 93.6, 92.0], [0.0, 1.0, 0.0], [(1.2, 0.0), (1.2, 4.2), (0.6, 5.0), (-0.6, 5.2)], 14, STEEL)
    sweep(car, [(-60.0, -30.0, 42.0), (-200.0, -34.0, 42.0), (-262.0, -52.0, 40.0)], 2.6, 7, UNDER)
    return car


# ---------------------------------------------------------------------------------------------------------------------
# The burnt-out saloon.

WRECK_ARCHES = ((130.0, 23.0, 36.0), (-126.0, 23.0, 36.0))
WRECK_FLAT = Flat(-224.0, 220.0, 134.0, 18.0, row=775)


def wreck():
    flat = WRECK_FLAT
    sill = 20.0
    half = Shape()
    front_arch, back_arch = WRECK_ARCHES
    rows = [20.0, 26.0, 34.0, 44.0, 52.0, 60.0, 67.0, 68.5, 74.0, 75.5]
    width = lambda z: np.interp(z, [20.0, 28.0, 45.0, 60.0, 67.0, 68.5, 74.0, 75.5, 86.0], [77.5, 80.0, 82.6, 83.6, 83.4, 82.0, 82.0, 82.8, 79.5])
    taper = lambda x: 1.0 - 0.05 * step(100.0, 214.0, x) - 0.04 * step(-120.0, -218.0, x)
    deck = lambda x: 84.5 - 7.0 * step(55.0, 214.0, x) - 2.5 * step(-125.0, -218.0, x)
    across = [0.0, 0.3, 0.56, 0.62, 0.8, 0.94, 1.0]
    lean_nose = lambda z: np.interp(z, [20.0, 34.0, 62.0, 78.0], [5.0, 0.0, 0.5, 4.5])
    lean_tail = lambda z: np.interp(z, [20.0, 40.0, 66.0, 84.0], [6.0, 0.5, 0.0, 5.0])
    stations = [-206.0, -188.0, -170.0] + arch_stations(back_arch[0], back_arch[2], sill, back_arch[1]) + [-80.0, -50.0, -26.0, 5.0, 35.0, 57.0, 74.0, 88.0] \
        + arch_stations(front_arch[0], front_arch[2], sill, front_arch[1]) + [178.0, 192.0]
    body = Skin(-218.0, 214.0, stations, across, rows, width, taper, deck, WRECK_ARCHES, sill, lean_nose, lean_tail, corner=11.0, front_low=26.0, back_low=28.0)

    def solid(kind, p):
        lamps = 52.0 < p[2] < 67.0
        return not (lamps and ((kind == 'front' and p[1] < 66.0) or (kind == 'back' and 38.0 < p[1] < 66.0)))
    body.draw(half, flat, solid)
    body.underside(half, WRECK_ARCHES, sill, 30.0)
    # The bonnet sprung from its catch and lying a hand open; under it the black of the engine's bay.
    ajar = lambda x: 0.10 * np.maximum(x - 62.0, 0.0)
    body.deck(half, flat, 55.0, 204.0, across[:-2], lambda x, share: 3.4 * (1 - share ** 2) * step(206.0, 170.0, x) + ajar(x))
    rim = body.rim[(body.kinds == 'side') & (body.rim[:, 0] > 55.0)]
    gutter = np.array([rim, rim * [1.0, 0.0, 1.0] + np.column_stack([np.zeros(len(rim)), rim[:, 1] * 0.86, np.full(len(rim), -1.0)])])
    half.grid(gutter, flat.over(gutter), [0.0, 0.0, 1.0])
    bay = np.array([[[x, y, 64.0] for y in (0.0, 70.0)] for x in (58.0, 206.0)])
    half.grid(bay, BURNT.spread((bay[..., 0] - 50) / 170, bay[..., 1] / 90), [0.0, 0.0, 1.0])
    walls = np.array([gutter[1], gutter[1] * [1.0, 1.0, 0.0] + [0.0, 0.0, 64.0]])
    half.grid(walls, BURNT.spread(np.linspace(0, 1, len(rim))[None] * np.ones((2, 1)), np.array([[0.0], [0.2]]) * np.ones((1, len(rim)))), [0.0, -1.0, 0.0])
    skirt = [[x, 0.86 * float(np.interp(x, rim[:, 0], rim[:, 1])), float(np.interp(x, rim[:, 0], rim[:, 2])) + ajar(x)] for x in np.linspace(62.0, 203.0, 8)]
    skirt = np.array([skirt, np.array(skirt) - [0.0, 1.5, 3.5]])
    half.grid(skirt, BURNT.spread(np.linspace(0, 1, 8)[None] * np.ones((2, 1)), np.array([[0.3], [0.4]]) * np.ones((1, 8))), [0.0, 1.0, 0.0])
    lip = np.array([[[203.0, y, 0.0] for y in (0.0, 35.0, 64.0)]] * 2) + np.array([[[0.0, 0.0, float(deck(203.0)) + ajar(203.0)]], [[-1.0, 0.0, float(deck(203.0)) + ajar(203.0) - 3.5]]])
    half.grid(lip, BURNT.spread(lip[..., 1] / 80, np.array([[0.5], [0.6]]) * np.ones((1, 3))), [1.0, 0.0, 0.0])
    # The engine's top, a block and its cover, low in the bay.
    box(half, [128.0, 9.0, 68.0], [26.0, 11.0, 7.0], BURNT, 2.0)
    body.deck(half, flat, -216.0, -118.0, across, lambda x, share: 2.6 * (1 - share ** 2) * step(-214.0, -190.0, x))
    body.deck(half, flat, -122.0, 57.5, [0.92, 0.96, 1.0], lambda x, share: 0.0 * share)
    # Where the lamps and the grille were: dark holes with a rusted sheet at their back.
    for x, low, high, out in ((205.0, 0.0, 66.0, 1.0), (-209.0, 38.0, 66.0, -1.0)):
        sheet = np.array([[[x, low, 52.0], [x, high, 52.0]], [[x, low, 67.0], [x, high, 67.0]]])
        half.grid(sheet, BURNT.spread(sheet[..., 1] / 80, (sheet[..., 2] - 50) / 20), [out, 0.0, 0.0])
        for z, up in ((52.0, 1.0), (67.0, -1.0)):
            shelf = np.array([[[x, low, z], [x, high, z]], [[x + out * 8.5, low, z], [x + out * 8.5, high, z]]])
            half.grid(shelf, BURNT.spread(shelf[..., 1] / 80, (shelf[..., 0] - x) / 20 + 0.5), [0.0, 0.0, up])
    lathe(half, [207.0, 54.0, 59.5], [1.0, 0.0, 0.0], [(-1.0, 2.0), (0.0, 6.0), (4.5, 7.4), (5.2, 7.9), (4.0, 8.2), (-1.5, 8.2)], 14, BURNT)
    for z in (55.5, 59.5, 63.5):
        box(half, [210.5, 21.0, z], [0.8, 21.5, 0.6], BURNT)
    bumper(half, [(221.0, 0.0), (221.0, 40.0), (218.0, 66.0), (211.0, 78.0), (196.0, 82.0)], 32.0, 43.0, BURNT)
    bumper(half, [(-226.0, 0.0), (-226.0, 45.0), (-223.0, 68.0), (-215.0, 78.0), (-198.0, 82.0)], 34.0, 45.0, BURNT)

    cabin = Cabin((62.0, 8.0, 76.0, 8.0, -121.0, 8.0), (14.0, 5.0, 62.0, 8.0, -78.0, 8.0), 84.0, 126.0, bulge=1.2)
    cabin.draw(half, flat, {}, BURNT, seal=BURNT)
    # The post between the doors.
    sweep(half, [(-26.0, 75.0, 84.0), (-26.5, 70.0, 106.0), (-27.0, 63.0, 127.0)], 3.2, 6, BURNT)
    floor = np.array([[[-118.0, 0.0, 30.0], [-118.0, 77.0, 30.0]], [[58.0, 0.0, 30.0], [58.0, 77.0, 30.0]]])
    half.grid(floor, BURNT.spread(floor[..., 0] / 190 + 0.62, floor[..., 1] / 80), [0.0, 0.0, 1.0])
    door = np.array([[[-118.0, 77.0, 30.0], [-118.0, 75.0, 85.0]], [[58.0, 77.0, 30.0], [58.0, 75.0, 85.0]]])
    half.grid(door, BURNT.spread(door[..., 0] / 190 + 0.62, 1 - (door[..., 2] - 30) / 56), [0.0, -1.0, 0.0])
    for x, out in ((-118.0, 1.0), (58.0, -1.0)):
        wall = np.array([[[x, 0.0, 30.0], [x, 78.0, 30.0]], [[x, 0.0, 85.0], [x, 78.0, 85.0]]])
        half.grid(wall, BURNT.spread(wall[..., 1] / 80, 1 - (wall[..., 2] - 30) / 56), [out, 0.0, 0.0])
    box(half, [48.0, 37.0, 76.0], [10.0, 38.0, 7.0], BURNT, 3.0)
    # Seats burnt to their frames: a bent tube, a few springs across it, the pan under it.
    for x, middle, breadth in ((-6.0, 36.0, 22.0), (-92.0, 34.0, 34.0)):
        back = [(x, middle - breadth, 42.0), (x - 9.0, middle - breadth, 72.0), (x - 13.0, middle - breadth + 5.0, 92.0), (x - 13.0, middle + breadth - 5.0, 92.0), (x - 9.0, middle + breadth, 72.0), (x, middle + breadth, 42.0)]
        sweep(half, back, 1.5, 5, BURNT)
        for z, lean in ((52.0, 3.0), (61.0, 6.0), (70.0, 8.5), (79.0, 10.5)):
            box(half, [x - lean, middle, z], [0.5, breadth - 1.0, 0.5], BURNT)
        box(half, [x + 24.0, middle, 46.0], [24.0, breadth, 3.0], BURNT, 1.0)
    tray = np.array([[[-214.0, 0.0, 26.0], [-214.0, 48.0, 26.0]], [[206.0, 0.0, 26.0], [206.0, 48.0, 26.0]]])
    half.grid(tray, UNDER.spread(tray[..., 0] / 440 + 0.5, tray[..., 1] / 60), [0.0, 0.0, -1.0])
    for x in (130.0, -126.0):
        sweep(half, [(x, 0.0, 21.5), (x, 60.0, 21.5)], 4.0, 7, UNDER)

    car = Shape()
    car.append(half)
    car.append(half, mirrored=True)
    hub = np.array([26.0, 36.0, 88.0])
    lean_back = tilt('y', 26.0)
    ring = np.array([hub + lean_back @ np.array([0.0, 17.5 * np.cos(a), 17.5 * np.sin(a)]) for a in np.linspace(0, 2 * np.pi, 15)[:-1]])
    sweep(car, ring, 0.9, 5, BURNT, closed=True)
    sweep(car, [hub, hub + [20.0, 0.0, -10.0]], 2.0, 6, BURNT)
    for a in np.radians([90.0, 210.0, 330.0]):
        sweep(car, [hub, hub + lean_back @ np.array([0.0, 17.0 * np.cos(a), 17.0 * np.sin(a)])], 0.7, 4, BURNT)

    def bent(p):
        """What heat and a shunt did to it: sheets buckled a finger's breadth, the roof sagging, the near front corner pushed in."""
        p = p.copy()
        x, y, z = p[:, 0], p[:, 1], p[:, 2]
        high = step(28.0, 60.0, z)
        p[:, 1] += high * (0.8 * np.sin(x / 17.0 + 1.0) * np.cos(z / 13.0) + 0.5 * np.sin(x / 8.3 + z / 9.0)) * np.sign(y)
        p[:, 2] += high * (0.9 * np.sin(x / 23.0 + 0.7) * np.sin(y / 19.0 + 0.4) + 0.4 * np.sin(x / 9.0 + y / 11.0))
        p[:, 2] -= 6.5 * step(110.0, 126.0, z) * np.exp(-((x + 34.0) / 34.0) ** 2 - ((y - 14.0) / 36.0) ** 2)
        push = np.exp(-((x - 216.0) / 40.0) ** 2 - ((y - 74.0) / 34.0) ** 2) * high
        p[:, 0] -= 17.0 * push
        p[:, 1] -= 7.0 * push
        p[:, 2] += 3.0 * push * np.sin(y / 7.0)
        return p
    car.move(bent)
    return car


# ---------------------------------------------------------------------------------------------------------------------
# The farm trailer.

def board(shape, random, start, end, up, out, width, thick, steps=4, bend=0.7):
    """One sawn board from start to end, `width` across along `up`, its face to `out`: its own strip of the boards' patch, a little bowed, its ends not quite square."""
    start, end, up, out = (np.asarray(v, float) for v in (start, end, up, out))
    x, y, wide, high = BOARDS.box
    row = random.integers(BOARD_ROWS)
    strip = Patch(x, y + int(high * row / BOARD_ROWS), wide, high // BOARD_ROWS)
    length = np.linalg.norm(end - start)
    span = min(1.0, length / 420.0)
    first = random.random() * (1.0 - span)
    flip = random.random() < 0.5
    stations = np.linspace(0, 1, steps)
    bow = random.uniform(-bend, bend) * np.sin(np.pi * stations) + random.uniform(-0.25, 0.25)
    line = start + (end - start) * stations[:, None] + out * bow[:, None]
    loop = [(-0.5, 0.5), (0.5, 0.5), (0.5, -0.5), (-0.5, -0.5), (-0.5, 0.5)]
    ring = np.array([up * width * a + out * thick * b for a, b in loop])
    points = line[:, None] + ring[None]
    u = first + stations * span
    u = 1 - u if flip else u
    for side in range(4):
        face = points[:, side:side + 2]
        across = np.array([0.04, 0.96]) if side in (0, 2) else np.array([0.0, 0.1])
        middle = (ring[side] + ring[side + 1]) / 2
        shape.grid(face, strip.spread(u[:, None] * np.ones(2), across[None] * np.ones((steps, 1))), middle)
    for index, sign in ((0, -1.0), (steps - 1, 1.0)):
        cap = points[index, :4].reshape(2, 2, 3)[:, :].copy()
        cap[1] = cap[1, ::-1]
        shape.grid(cap, strip.spread(np.array([[0.0, 0.0], [0.02, 0.02]]), np.array([[0.1, 0.9], [0.1, 0.9]])), (end - start) * sign)


def trailer():
    """A two-wheeled farm trailer, 4.2 by 2 m, its deck 80 cm up: a channel frame, a deck and slatted sides of grey boards between steel stakes, its drawbar (to -x) down on a jack. Its wheels are placed with it."""
    random = np.random.default_rng(7)
    out = Shape()
    deck, half_length, half_width = 80.0, 210.0, 100.0
    for y in (-70.0, 70.0):
        box(out, [0.0, y, deck - 14.0], [half_length + 6.0, 3.5, 8.0], BURNT, 1.0)
    for y in (-half_width + 2.0, half_width - 2.0):
        box(out, [0.0, y, deck - 9.0], [half_length, 2.0, 5.5], BURNT, 0.8)
    for x in np.linspace(-half_length + 2.0, half_length - 2.0, 7):
        box(out, [x, 0.0, deck - 9.5], [2.0, half_width - 3.0, 4.0], BURNT)
    # The deck's boards, a finger apart.
    count = 10
    pitch = (2 * half_width - 8.0) / count
    for index in range(count):
        y = -half_width + 4.0 + pitch * (index + 0.5)
        lift = random.uniform(-0.3, 0.3)
        board(out, random, [-half_length + random.uniform(0, 2), y, deck - 2.0 + lift], [half_length - random.uniform(0, 2), y, deck - 2.0 + lift], [0, 1, 0], [0, 0, 1], pitch - 1.0, 4.0)
    # Stakes and slats: three boards a side, the off side's middle one gone at one end; four at the head.
    stakes = np.linspace(-half_length + 8.0, half_length - 8.0, 6)
    for side in (-1.0, 1.0):
        for x in stakes:
            box(out, [x, side * (half_width + 1.5), deck + 22.0], [2.2, 1.6, 34.0], BURNT, 0.5)
        for index, z in enumerate((11.0, 29.0, 47.0)):
            start, end = -half_length + 1.0, half_length - 1.0
            if side > 0 and index == 1:
                end = 74.0
            tilt_by = random.uniform(-0.8, 0.8)
            board(out, random, [start, side * (half_width - 1.6), deck + z + tilt_by], [end, side * (half_width - 1.6), deck + z - tilt_by], [0, 0, 1], [0, side, 0], 15.0, 2.6)
    for x, boards in ((-half_length - 1.0, (11.0, 29.0, 47.0, 65.0)), (half_length + 1.0, (11.0, 29.0, 47.0))):
        for y in (-62.0, 0.0, 62.0):
            box(out, [x + np.sign(x) * 3.0, y, deck + (31.0 if x < 0 else 22.0)], [1.6, 2.2, 43.0 if x < 0 else 34.0], BURNT, 0.5)
        for z in boards:
            board(out, random, [x, -half_width + 1.0, deck + z + random.uniform(-0.6, 0.6)], [x, half_width - 1.0, deck + z + random.uniform(-0.6, 0.6)], [0, 0, 1], [np.sign(x), 0, 0], 15.0, 2.6)
    # Axle, leaf springs, and a bent guard over each wheel on two irons.
    sweep(out, [(-10.0, -112.0, 42.0), (-10.0, 112.0, 42.0)], 4.0, 8, UNDER)
    for side in (-1.0, 1.0):
        for leaf, reach in enumerate((44.0, 33.0, 22.0)):
            bend = np.linspace(-1, 1, 7)
            top = np.array([[-10.0 + reach * b, side * 70.0, 49.0 - leaf * 1.6 + 7.0 * (b * reach / 44.0) ** 2] for b in bend])
            strip = np.stack([top - [0, 3.0, 0], top + [0, 3.0, 0]], 1)
            uv = UNDER.spread(np.linspace(0, 1, 7)[:, None] * np.ones(2), np.array([[0.2, 0.5]]) * np.ones((7, 1)))
            out.grid(strip, uv, [0, 0, 1])
            out.grid(strip - [0, 0, 1.4], uv, [0, 0, -1])
            for edge, way in ((0, -1.0), (1, 1.0)):
                out.grid(np.stack([strip[:, edge], strip[:, edge] - [0, 0, 1.4]], 1), uv, [0, way, 0])
        turn = np.radians(np.linspace(18, 162, 11))
        arc = np.array([[-10.0 + 50.0 * np.cos(a), 0.0, 42.0 + 50.0 * np.sin(a)] for a in turn])
        near, far = arc + [0, side * 102.5, 0], arc + [0, side * 131.0, 0]
        guard = np.stack([near, far, far + [0, 0, -2.5]], 1)
        uv = BURNT.spread(np.linspace(0, 1, 11)[:, None] * np.ones(3), np.array([[0.1, 0.6, 0.65]]) * np.ones((11, 1)))
        away = (arc[:-1] + arc[1:]) / 2 - [-10.0, 0.0, 42.0]
        out.grid(guard[:, :2], uv[:, :2], away[:, None])
        out.grid(guard[:, :2] - [0, 0, 0.6], uv[:, :2], -away[:, None])
        out.grid(guard[:, 1:], uv[:, 1:], [0, side, 0])
        box(out, [half_length + 6.0, side * 80.0, deck - 15.0], [1.6, 9.0, 5.0], TAIL, 0.6)
    # The drawbar: two channels to the hitch, its eye, the jack on its foot.
    hitch = np.array([-half_length - 132.0, 0.0, 50.0])
    for side in (-1.0, 1.0):
        start = np.array([-half_length + 4.0, side * 66.0, deck - 14.0])
        run = hitch - start
        along = run / np.linalg.norm(run)
        across = np.cross([0, 0, 1.0], along)
        across /= np.linalg.norm(across)
        turn = np.column_stack([along, across, np.cross(along, across)])
        box(out, (start + hitch) / 2, [np.linalg.norm(run) / 2, 3.2, 5.0], BURNT, 0.8, turn)
    box(out, hitch - [6.0, 0, 0], [12.0, 5.5, 5.5], BURNT, 1.0)
    ring = np.array([hitch + [-24.0 + 6.0 * np.cos(a), 6.0 * np.sin(a), 0.0] for a in np.linspace(0, 2 * np.pi, 13)[:-1]])
    sweep(out, ring, 1.7, 6, BURNT, closed=True)
    sweep(out, [hitch + [16.0, 9.5, 14.0], hitch + [16.0, 9.5, -46.0]], 2.8, 9, UNDER)
    sweep(out, [hitch + [16.0, 9.5, 14.0], hitch + [16.0, 9.5, 20.0], hitch + [28.0, 9.5, 20.0], hitch + [28.0, 9.5, 26.0]], 0.8, 5, UNDER)
    box(out, hitch + [16.0, 9.5, -48.5], [9.0, 9.0, 1.2], BURNT, 0.4)
    return out


# ---------------------------------------------------------------------------------------------------------------------
# Pallets, of the trailer's own weathered boards.

def pallet(out, random, lift=0.0, shift=(0.0, 0.0), turn=0.0):
    """One pallet, 1.2 by 1 m and 16 cm high: three boards under, nine blocks, three bearers across, seven boards on top with gaps between."""
    one = Shape()

    def sawn(start, end, up, face, width, thick):
        board(one, random, start, end, up, face, width, thick, 2, 0.0)
    for y in (-42.5, 0.0, 42.5):
        sawn([-60.0, y, 1.1], [60.0, y, 1.1], [0, 1, 0], [0, 0, 1], 13.0, 2.2)
        for x in (-52.5, 0.0, 52.5):
            sawn([x - 7.0, y, 7.0], [x + 7.0, y, 7.0], [0, 0, 1], [0, 1, 0], 9.6, 12.0)
    for x in (-52.5, 0.0, 52.5):
        sawn([x, -50.0, 12.9], [x, 50.0, 12.9], [1, 0, 0], [0, 0, 1], 13.0, 2.2)
    for index, y in enumerate(np.linspace(-44.0, 44.0, 7)):
        skew = random.uniform(-0.5, 0.5)
        sawn([-60.0 + random.uniform(-0.6, 0.6), y + skew, 15.1], [60.0 + random.uniform(-0.6, 0.6), y - skew, 15.1], [0, 1, 0], [0, 0, 1], 11.0 if index % 3 else 12.5, 2.2)
    one.move(lambda p: p @ tilt('z', turn).T + [shift[0], shift[1], lift])
    out.append(one)


def pallets(count):
    """`count` pallets stacked a little untidily."""
    random = np.random.default_rng(11 + count)
    out = Shape()
    for layer in range(count):
        pallet(out, random, layer * 16.2, random.uniform(-3.5, 3.5, 2) if layer else (0.0, 0.0), random.uniform(-2.5, 2.5) if layer else 0.0)
    return out


# ---------------------------------------------------------------------------------------------------------------------
# A round bale of straw, on a sheet of its own: the wrap across the top half, the two wound faces under it.

BALE_RADIUS, BALE_HALF = 75.0, 60.0
WRAP = Patch(0, 0, SHEET, SHEET // 2)
FACES = (Patch(0, SHEET // 2, SHEET // 2, SHEET // 2), Patch(SHEET // 2, SHEET // 2, SHEET // 2, SHEET // 2))


def bale():
    """1.5 m across and 1.2 m long along y, lying on the ground: fuller round the middle, sagged a little on to its foot, its faces domed and frayed at the rim."""
    random = np.random.default_rng(23)
    out = Shape()
    sides = 30
    turn = np.linspace(0, 2 * np.pi, sides + 1)
    dents = random.uniform(-1.3, 1.3, (8, sides + 1))
    dents[:, -1] = dents[:, 0]

    def ring(y, radius, row):
        r = radius + dents[row] * (radius / BALE_RADIUS)
        points = np.stack([np.cos(turn) * r, np.full(sides + 1, float(y)), BALE_RADIUS + np.sin(turn) * r], -1)
        # It sits: the lowest hand's breadth pressed flat.
        points[:, 2] = np.where(points[:, 2] < 6.0, 2.5 + (points[:, 2] - 2.5) * 0.35, points[:, 2]) - 1.6
        return points
    stations = [(-BALE_HALF, 69.0), (-BALE_HALF + 5.0, 74.0), (-30.0, 76.0), (0.0, 77.0), (30.0, 76.0), (BALE_HALF - 5.0, 74.0), (BALE_HALF, 69.0)]
    wrap = np.stack([ring(y, r, row) for row, (y, r) in enumerate(stations)])
    uv = WRAP.spread(turn[None] / (2 * np.pi) * np.ones((len(stations), 1)), np.array([[(y + BALE_HALF) / (2 * BALE_HALF)] for y, _ in stations]) * np.ones(sides + 1))
    away = (wrap[:-1, :-1] + wrap[1:, 1:]) / 2 - [0.0, 0.0, BALE_RADIUS]
    out.grid(wrap, uv, away * [1.0, 0.0, 1.0])
    for sign, patch in ((-1.0, FACES[0]), (1.0, FACES[1])):
        rings = [ring(sign * BALE_HALF, 69.0, 0 if sign < 0 else 6), ring(sign * (BALE_HALF + 1.6), 48.0, 1), ring(sign * (BALE_HALF + 2.6), 22.0, 2), ring(sign * (BALE_HALF + 2.0), 0.5, 3)]
        face = np.stack(rings)
        out.grid(face, patch.spread(0.5 + face[..., 0] / 156.0, 0.5 - (face[..., 2] - BALE_RADIUS) / 156.0), [0.0, sign, 0.0])
    return out


def paint_bale(canvas):
    """The ground's own scanned straw, drawn out round the bale: stalks and twine along the wrap, wound in rings on the faces."""
    straw = np.asarray(Image.open(os.path.join(ROOT, 'Local', 'Sources', 'Ground', 'ground_dry_c.png')).convert('RGB').resize((1024, 1024), Image.LANCZOS), float) / 255.0
    half = SHEET // 2
    tone = np.array([0.60, 0.49, 0.30])

    def dressed(rows, columns, light):
        layers = []
        for shift, scale in ((0, 1.0), (377, 0.8)):
            r, c = (rows * scale + shift) % 1024, (columns * scale + shift * 2) % 1024
            layers.append(straw[r.astype(int), c.astype(int)])
        grey = np.maximum(layers[0].mean(-1), layers[1].mean(-1))
        grey = (grey - grey.mean()) / max(grey.std(), 1e-6)
        color = tone * np.clip(1.0 + 0.27 * grey, 0.3, 1.7)[..., None] * light[..., None]
        # Old straw greys where the weather gets at it.
        grizzled = clouds(*grey.shape, 260, 5) * 0.45
        return mix(color, color.mean(-1, keepdims=True) * [1.0, 0.95, 0.86], grizzled), grey
    # The wrap: u once round (471 cm), v along the bale (120 cm).
    v, u = np.mgrid[0:half, 0:SHEET].astype(float)
    wander = (clouds(half, SHEET, 300, 9) - 0.5) * 26.0
    twine = np.abs(((v + wander) / half * 15.0) % 1.0 - 0.5) * half / 15.0
    string = 1.0 - step(1.2, 3.0, twine)
    pinch = np.exp(-(twine / 9.0) ** 2)
    end = np.minimum(v, half - 1 - v) / half
    color, grey = dressed(v * 1.15 + wander, u * 0.30, (0.88 + 0.12 * step(0.0, 0.06, end)) * (1.0 - 0.2 * pinch))
    canvas.lay(0, 0, mix(color, np.array([0.50, 0.44, 0.31]), string * 0.75), 0.93, 1.0 - 0.25 * pinch, grey * 0.22 - pinch * 0.9 + string * 0.35)
    # The faces: rings from the rim to the core, the straw lying along them.
    y, x = (np.mgrid[0:half, 0:half].astype(float) - half / 2) / (half / 2) * 78.0
    for index in range(2):
        far, angle = np.hypot(x, y), np.arctan2(y, x) / (2 * np.pi)
        coil = far / 5.5 + angle * (1 if index else -1) + (clouds(half, half, 200, 31 + index) - 0.5) * 0.7
        groove = 0.5 + 0.5 * np.cos(2 * np.pi * coil)
        color, grey = dressed(far * 9.0 + 200 * index, angle * 2048.0, 0.7 + 0.3 * groove ** 0.6)
        color = color * (0.72 + 0.28 * step(0.0, 9.0, far))[..., None]
        canvas.lay(index * half, half, color * [1.04, 1.0, 0.92], 0.94, 0.72 + 0.28 * groove, grey * 0.26 + groove * 0.7)


# ---------------------------------------------------------------------------------------------------------------------
# Yard things on a sheet of their own: cordwood, firewood, the shop's skip and a tipped gravel heap.

CUTS = [Patch(256 * i, 0, 256, 256) for i in range(6)]
SPLIT = Patch(1536, 0, 512, 256)
BARKS = (Patch(0, 256, 1024, 256), Patch(0, 512, 1024, 256))
SKIP_LONG = Patch(0, 768, 1024, 512)
SKIP_END = Patch(0, 1280, 512, 512)
SKIP_IRON = Patch(512, 1280, 512, 256)
SKIP_LID = Patch(512, 1536, 512, 256)
SKIP_WHEEL = Patch(0, 1792, 256, 256)
GRAVEL = Patch(1024, 256, 1024, 1024)
CUT_REACH = 0.47


def packed(random, width, height, sizes):
    """Circles dropped one by one between two stakes `width` apart, each rolling to the lowest place it finds: (x, z, radius, kind)."""
    placed = []
    while True:
        radius, kind = sizes(random)
        spots = [(x, radius) for x in np.linspace(-width / 2 + radius, width / 2 - radius, 40)]
        for i, (ax, az, ar, _) in enumerate(placed):
            for wall in (-width / 2 + radius, width / 2 - radius):
                reach = (ar + radius) ** 2 - (wall - ax) ** 2
                if reach > 0:
                    spots.append((wall, az + np.sqrt(reach)))
            for bx, bz, br, _ in placed[:i]:
                away = np.hypot(bx - ax, bz - az)
                if away >= ar + br + 2 * radius or away < 1e-6:
                    continue
                along = ((ar + radius) ** 2 - (br + radius) ** 2 + away ** 2) / (2 * away)
                rise = (ar + radius) ** 2 - along ** 2
                if rise > 0:
                    ux, uz = (bx - ax) / away, (bz - az) / away
                    for sign in (-1.0, 1.0):
                        spots.append((ax + ux * along - uz * np.sqrt(rise) * sign, az + uz * along + ux * np.sqrt(rise) * sign))
        fit = [(z, x) for x, z in spots if z >= radius - 1e-3 and abs(x) <= width / 2 - radius + 1e-3
               and all(np.hypot(x - ax, z - az) >= ar + radius - 0.05 for ax, az, ar, _ in placed)]
        z, x = min(fit)
        if z + radius > height:
            return placed
        placed.append((x, z, radius, kind))


def billet(out, random, x, z, radius, kind, length, sides):
    """One piece of cordwood lying along y: a round, or a wedge split from a bigger one (bark on its outside, its heart at the point)."""
    turn = random.uniform(0, 2 * np.pi)
    cut = CUTS[random.integers(len(CUTS))]
    bark = BARKS[int(random.random() < 0.45)]
    shift = random.uniform(-4.0, 4.0)
    ends = (-length / 2 + shift, length / 2 + shift)
    skew = random.uniform(-0.05, 0.05, (2, 2))
    if kind == 'round':
        angle = np.linspace(0, 2 * np.pi, sides + 1)
        reach = radius * (1.0 + 0.05 * np.sin(2 * angle + turn) + 0.03 * np.sin(3 * angle + 2 * turn))
        outline = np.stack([np.cos(angle), np.sin(angle)], -1) * reach[:, None]
        on_cut = np.stack([np.cos(angle + turn), np.sin(angle + turn)], -1) * CUT_REACH + 0.5
        parts = [(outline, bark, np.linspace(0, 1, sides + 1))]
        middle, heart = np.zeros(2), np.array([0.5, 0.5])
        cap, cap_uv = outline, on_cut
    else:
        # The point at the log's heart, the arc its bark; the wedge's own middle sits on the circle it was packed as.
        open_by = np.radians(random.uniform(62.0, 88.0))
        big = radius * 1.72
        arc = np.linspace(-open_by / 2, open_by / 2, 5)
        shape = np.concatenate([[[0.0, 0.0]], np.stack([np.cos(arc), np.sin(arc)], -1) * big])
        shape = shape - [big * 0.57, 0.0]
        rotate = np.array([[np.cos(turn), np.sin(turn)], [-np.sin(turn), np.cos(turn)]])
        shape = shape @ rotate
        aim = random.uniform(0, 2 * np.pi)
        cap = np.concatenate([shape, shape[:1]])
        cap_uv = np.concatenate([[[0.5, 0.5]], np.stack([np.cos(arc + aim), np.sin(arc + aim)], -1) * CUT_REACH + 0.5, [[0.5, 0.5]]])
        parts = [(shape[1:], bark, np.linspace(0.1, 0.5, 5)), (shape[[0, 1]], SPLIT, np.array([0.05, 0.95])), (shape[[5, 0]], SPLIT, np.array([0.95, 0.05]))]
        middle, heart = shape.mean(0), np.array([0.5, 0.5]) + np.array([np.cos(aim), np.sin(aim)]) * 0.3
    first = random.random() * 0.4
    for line, patch, across in parts:
        rows = []
        for index, y in enumerate(ends):
            rows.append(np.stack([line[:, 0] + x, y + line[:, 0] * skew[index, 0] + line[:, 1] * skew[index, 1], line[:, 1] + z], -1))
        points = np.stack(rows)
        uv = patch.spread(np.array([[first], [first + min(0.6, length / 160.0)]]) * np.ones(len(line)), across[None] * np.ones((2, 1)))
        face = (points[0, :-1] + points[1, 1:]) / 2 - [x + middle[0], 0.0, z + middle[1]]
        out.grid(points, uv, (face * [1.0, 0.0, 1.0])[None])
    for index, sign in ((0, -1.0), (1, 1.0)):
        y = ends[index]
        ring = np.stack([cap[:, 0] + x, y + cap[:, 0] * skew[index, 0] + cap[:, 1] * skew[index, 1], cap[:, 1] + z], -1)
        center = np.array([middle[0] + x, y + middle @ skew[index], middle[1] + z])
        fan = np.stack([np.repeat(center[None], len(ring) - 1, 0), ring[:-1], ring[1:]], 1)
        uvs = np.stack([np.repeat(heart[None], len(ring) - 1, 0), cap_uv[:-1], cap_uv[1:]], 1)
        flip = np.cross(fan[:, 1] - fan[:, 0], fan[:, 2] - fan[:, 0])[:, 1].sum() * sign < 0
        order = [0, 2, 1] if flip else [0, 1, 2]
        out.add(fan[:, order], cut.spread(uvs[..., 0], uvs[..., 1])[:, order])


def stacked(seed, width, height, length, sizes, sides, stakes):
    """Wood stacked across x between stakes, its sawn ends to -y and +y."""
    random = np.random.default_rng(seed)
    out = Shape()
    lift = 7.0 if stakes else 3.0
    for y in (-length * 0.3, length * 0.3):
        # Two bearers keep it off the wet.
        sweep(out, [(-width / 2 - (9.0 if stakes else 0.0), y, lift / 2), (width / 2 + (9.0 if stakes else 0.0), y, lift / 2)], lift / 2 + 0.5, 6, BARKS[0])
    for x, z, radius, kind in packed(random, width, height - lift, sizes):
        billet(out, random, x, z + lift, radius, kind, length, sides)
    if stakes:
        for x in (-width / 2 - 4.5, width / 2 + 4.5):
            for y in (-length * 0.3, length * 0.3):
                lean = np.sign(x) * random.uniform(1.0, 5.0)
                sweep(out, [(x, y, -12.0), (x + lean, y + random.uniform(-2, 2), height + random.uniform(4.0, 14.0))], [4.4, 3.6], 7, BARKS[1])
    return out


def cordwood():
    """2.1 m of cordwood, 1 m long and as high, stacked between stakes to be hauled out: rounds and split halves."""
    return stacked(41, 196.0, 104.0, 96.0, lambda r: (r.uniform(8.5, 14.5), 'round') if r.random() < 0.62 else (r.uniform(8.5, 11.5), 'split'), 9, True)


def firewood():
    """Split firewood, in the drawn stack's place and box (120 x 60 x 62 cm)."""
    return stacked(43, 119.0, 62.0, 52.0, lambda r: (r.uniform(4.2, 7.0), 'round') if r.random() < 0.35 else (r.uniform(5.2, 7.4), 'split'), 7, False)


def skip():
    """The shop's steel skip, 1.9 m long along x and 1.24 m to its lids, its back upright at +y and its front leaning out to -y; ribbed, a fork pocket down each end, two plastic lids, on castors."""
    random = np.random.default_rng(47)
    out = Shape()
    half, low, top = 93.0, 13.0, 112.0
    front = lambda z: -46.0 - 13.0 * (z - low) / (top - low)
    back = 52.0
    heights = np.array([low, low + 1.5, 38.0, 64.0, 90.0, top])
    across = np.linspace(-half, half, 9)
    # Thin plate, knocked about: a shallow dent or two in the front.
    dent = 2.6 * np.exp(-((across[None] - 34.0) / 24.0) ** 2 - ((heights[:, None] - 58.0) / 22.0) ** 2) + 1.6 * np.exp(-((across[None] + 48.0) / 18.0) ** 2 - ((heights[:, None] - 34.0) / 16.0) ** 2)
    rise = (heights - low) / (top - low)
    for face, sign, bend in ((front(heights), -1.0, dent), (np.full(len(heights), back), 1.0, dent[:, ::-1] * 0.4)):
        points = np.stack([np.broadcast_to(across, (len(heights), 9)), face[:, None] - sign * bend, np.broadcast_to(heights[:, None], (len(heights), 9))], -1)
        u = (across * sign + half) / (2 * half)
        out.grid(points, SKIP_LONG.spread(np.broadcast_to(u, points.shape[:2]), (1 - rise)[:, None] * np.ones(9)), [0, sign, 0])
    for sign in (-1.0, 1.0):
        lines = np.linspace(0, 1, 4)
        points = np.stack([np.full((len(heights), 4), sign * half), front(heights)[:, None] * (1 - lines) + back * lines, np.broadcast_to(heights[:, None], (len(heights), 4))], -1)
        out.grid(points, SKIP_END.spread((points[..., 1] + 60.0) / 113.0, (1 - rise)[:, None] * np.ones(4)), [sign, 0, 0])
    out.grid(np.array([[[-half, front(low), low], [half, front(low), low]], [[-half, back, low], [half, back, low]]]), SKIP_IRON.spread(np.array([[0, 1.0], [0, 1.0]]), np.array([[0, 0.0], [1.0, 1.0]])), [0, 0, -1])
    # Dark under the lids, where a gap between them would look through the empty shell.
    out.grid(np.array([[[-half, front(top), top], [half, front(top), top]], [[-half, back, top], [half, back, top]]]), SKIP_WHEEL.spread(np.array([[0, 1.0], [0, 1.0]]), np.array([[0, 0.0], [1.0, 1.0]])), [0, 0, 1])
    # A rolled rim round the top, a flat bar round the foot, ribs up the front and back, a rib across each end.
    lean = np.degrees(np.arctan2(13.0, top - low))
    for y in (front(top) - 1.0, back + 1.0):
        box(out, [0, y, top - 2.0], [half + 4.0, 3.2, 3.4], SKIP_IRON, 1.0)
    for sign in (-1.0, 1.0):
        box(out, [sign * (half + 1.6), (front(top) + back) / 2, top - 2.0], [2.6, (back - front(top)) / 2 + 3.5, 3.4], SKIP_IRON, 1.0)
    for x in (-62.0, -21.0, 21.0, 62.0):
        middle = (low + top) / 2 - 1.0
        box(out, [x, front(middle) - 2.2, middle], [3.2, 2.4, (top - low) / 2 - 3.0], SKIP_IRON, 0.8, tilt('x', lean))
        box(out, [x, back + 1.8, middle], [3.2, 2.2, (top - low) / 2 - 3.0], SKIP_IRON, 0.8)
    for sign in (-1.0, 1.0):
        # The fork pocket: a box tube down the end, open at both its mouths.
        x, z = sign * (half + 4.2), 66.0
        for dz in (-8.6, 8.6):
            box(out, [x, 0.0, z + dz], [4.2, 41.0, 0.9], SKIP_IRON)
        box(out, [sign * (half + 8.2), 0.0, z], [0.6, 41.0, 9.5], SKIP_IRON)
        box(out, [sign * (half + 0.4), 0.0, z], [0.3, 40.6, 7.8], SKIP_WHEEL)
        box(out, [sign * (half + 1.4), -2.0, 36.0], [1.8, 44.0, 2.8], SKIP_IRON, 0.7)
    # The lids: ribbed plastic, hinged at the back, bowed a little with the sun, each its own way.
    for sign in (-1.0, 1.0):
        rows, columns = np.linspace(front(top) - 5.0, back + 3.0, 6), np.linspace(1.0, half + 3.0, 8)
        bow = random.uniform(1.2, 2.6)
        rib = np.array([0, 1.4, 0, 1.4, 1.4, 0, 1.4, 0])
        z = top + 3.2 + bow * np.sin(np.pi * (columns - 1.0) / (half + 2.0))[None] * np.linspace(1.0, 0.2, 6)[:, None] + rib[None] * np.array([0, 1, 1, 1, 1, 0])[:, None] + 2.2 * np.linspace(0, 1, 6)[:, None]
        points = np.stack([np.broadcast_to(columns * sign, z.shape), np.broadcast_to(rows[:, None], z.shape), z], -1)
        uv = SKIP_LID.spread(np.broadcast_to((columns / (half + 3.0)), z.shape), np.linspace(1, 0, 6)[:, None] * np.ones(8))
        out.grid(points, uv, [0, 0, 1])
        lip = np.stack([points[0], points[0] - [0, 0.8, 6.0]])
        out.grid(lip, SKIP_LID.spread(np.stack([columns, columns]) / (half + 3.0), np.array([[0.9], [1.0]]) * np.ones(8)), [0, -1, 0])
        side = np.stack([points[:, -1], points[:, -1] - [0, 0, 4.5]], 1)
        out.grid(side, SKIP_LID.spread(np.linspace(1, 0, 6)[:, None] * np.ones(2), np.array([[0.9, 1.0]]) * np.ones((6, 1))), [sign, 0, 0])
        sweep(out, [(sign * 4.0, back + 4.5, top + 3.5), (sign * (half - 2.0), back + 4.5, top + 3.5)], 1.5, 6, SKIP_IRON)
    for x in (-half + 17.0, half - 17.0):
        for y in (-33.0, 38.0):
            box(out, [x, y, 11.6], [6.5, 6.5, 1.2], SKIP_IRON)
            for side in (-1.0, 1.0):
                box(out, [x + 1.5, y + side * 3.6, 8.2], [2.2, 0.4, 3.6], SKIP_IRON)
            lathe(out, [x + 2.0, y - 2.6, 6.0], [0, 1, 0], [(5.2, 0.5), (5.2, 5.2), (4.6, 6.0), (0.6, 6.0), (0, 5.2), (0, 0.5)], 10, SKIP_WHEEL)
    return out


def heap():
    """Road stone tipped off a lorry in two goes, 4.7 by 4 m and 1.25 m high: gravel's own slope, a slumped toe, stones rolled out round it."""
    random = np.random.default_rng(53)
    out = Shape()
    segments, rings = 44, 13
    angle = np.linspace(0, 2 * np.pi, segments + 1)
    waves = [(k, random.uniform(0, 2 * np.pi), 0.09 / k ** 0.8) for k in (2, 3, 4, 5, 7, 9)]
    edge = 1.0 + sum(a * np.sin(k * angle + p) for k, p, a in waves)
    t = np.linspace(0, 1, rings) ** 0.85
    x = np.cos(angle)[None] * edge[None] * t[:, None] * 235.0
    y = np.sin(angle)[None] * edge[None] * t[:, None] * 200.0

    def cone(cx, cy, height, reach):
        far = np.hypot(x - cx, y - cy) / reach
        # Straight flanks at rest, the crest rounded off, the toe running out.
        return height * np.maximum(1.06 - np.sqrt(far ** 2 + 0.006) * 0.98, 0.0) ** 1.08
    z = np.maximum(cone(-34.0, 8.0, 124.0, 205.0), cone(62.0, -14.0, 96.0, 165.0))
    gullies = 5.0 * np.sin(9 * angle[None] + 2.4 * t[:, None] * 3 + 1.0) + 3.4 * np.sin(17 * angle[None] - 4.0 * t[:, None])
    z = z + gullies * (4 * t * (1 - t))[:, None] * 0.9
    z = z * (1 - step(0.86, 1.0, t))[:, None] - 5.0 * step(0.86, 1.0, t)[:, None]
    points = np.stack([x, y, z], -1)
    spread = lambda p: GRAVEL.spread(0.5 + p[..., 0] / 560.0, 0.5 + p[..., 1] / 560.0)
    out.grid(points, spread(points), [0, 0, 1])
    for _ in range(46):
        a, far = random.uniform(0, 2 * np.pi), random.uniform(0.9, 1.22)
        size = random.uniform(2.2, 5.2)
        at = np.array([np.cos(a) * 235.0 * far, np.sin(a) * 200.0 * far, size * 0.25])
        corners = np.array([[1, 0, 0], [0, 1, 0], [-1, 0, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]], float) * random.uniform(0.7, 1.2, (6, 1)) * size * [1.0, 0.8, 0.62]
        corners = corners @ tilt('z', random.uniform(0, 360)).T + at
        faces = np.array([[0, 1, 4], [1, 2, 4], [2, 3, 4], [3, 0, 4]])
        out.add(corners[faces], spread(corners[faces] * [0.9, 0.9, 1.0]))
    return out


def ladder():
    """An old wooden ladder, 3.2 m, leaning: its top at the origin's plane 3.1 m up, its feet 86 cm out to -y; two rails of split pole, eleven rungs let through them, one hanging loose."""
    random = np.random.default_rng(59)
    out = Shape()
    foot, top = np.array([0.0, -86.0, -2.0]), np.array([0.0, -3.2, 309.0])
    along = (top - foot) / np.linalg.norm(top - foot)
    for side in (-1.0, 1.0):
        line = [foot + [side * 23.0, 0, 0], foot + (top - foot) * 0.5 + [side * 20.6 + random.uniform(-0.8, 0.8), random.uniform(-0.8, 0.4), 0], top + [side * 18.5, 0, 0]]
        sweep(out, line, [3.3, 3.0, 2.7], 7, SPLIT)
    for index in range(11):
        at = foot + along * (24.0 + 27.5 * index)
        half = 23.0 - 4.5 * index / 11.0 + 2.2
        drop = np.array([0.0, 0.0, 3.4 if index == 7 else random.uniform(-0.4, 0.4)])
        sweep(out, [at - [half, 0, 0], at + [half, 0, 0] - drop], 1.75, 6, SPLIT)
    return out


def paint_yard(canvas):
    rust_scan = scan('Rust009', 'Color', 512)
    mud = np.array([116.0, 100.0, 78.0]) / 255.0

    def patch(where, color, rough, height=0.0, shade=1.0):
        x, y, width, high = where.box
        canvas.lay(x, y, np.clip(np.broadcast_to(color, (high, width, 3)), 0, 1), rough, shade, height)
    # Sawn ends: rings about an off-centre heart, a darker heartwood, saw marks, checks opened by drying; weathered to
    # grey-buff, some fresher than others.
    grain = np.asarray(Image.open(os.path.join(CC0, 'ambientCG', 'Planks037A', 'Planks037A_2K-JPG_Color.jpg')).convert('L').resize((512, 512), Image.LANCZOS), float) / 255.0
    v, u = np.mgrid[0:256, 0:256] / 255.0 - 0.5
    for index, where in enumerate(CUTS):
        random = np.random.default_rng(90 + index)
        off = random.uniform(-0.05, 0.05, 2)
        a = np.arctan2(v - off[1], u - off[0])
        r = np.hypot(u - off[0], v - off[1]) * (1 + 0.05 * np.sin(2 * a + index) + 0.03 * np.sin(5 * a + 2 * index)) + 0.012 * (clouds(256, 256, 50, 91 + index) - 0.5)
        rim = np.hypot(u, v)
        rings = 0.5 + 0.5 * np.sin(2 * np.pi * (r * 34 + 1.5 * np.sin(r * 21)))
        fresh = [0.0, 0.35, 0.15, 0.6, 0.05, 0.25][index]
        wood = np.array([0.435, 0.395, 0.335]) * (1 - fresh) + np.array([0.60, 0.485, 0.345]) * fresh
        color = wood * (0.90 + 0.11 * rings)[..., None]
        color = mix(color, color * [0.78, 0.68, 0.58], 0.75 * step(0.30, 0.22, r))
        saw = tiled(grain, 256, 256, (index * 60, index * 37))
        color = color * (1.0 + 0.95 * (saw - saw.mean()) + 0.22 * (clouds(256, 256, 7, 111 + index, 2) - 0.5))[..., None]
        crack = np.zeros((256, 256))
        for k in range(random.integers(3, 6)):
            at, long, wide = random.uniform(-np.pi, np.pi), random.uniform(0.18, 0.44), random.uniform(0.004, 0.011)
            bend = np.angle(np.exp(1j * (a - at - 0.18 * np.sin(r * 30 + k))))
            crack = np.maximum(crack, step(1.0, 0.35, np.abs(bend) * r / (wide * (1.1 - r / long).clip(0.05))) * (r < long) * (np.abs(bend) < 1.0))
        stain = step(0.45, 0.8, clouds(256, 256, 90, 97 + index))
        color = mix(color, np.array([0.30, 0.275, 0.24]), 0.5 * stain)
        color = mix(color, np.array([0.10, 0.085, 0.07]), 0.85 * crack)
        ring_bark = step(0.445, 0.462, rim)
        color = mix(color, np.array([0.17, 0.145, 0.12]), ring_bark)
        patch(where, color, 0.92, (0.1 * saw + 0.05 * rings - 0.5 * crack) * 0.8, 1.0 - 0.3 * crack - 0.25 * ring_bark)
    # A split face: long torn grain, pale in the ridges, greyed.
    x, y, width, high = SPLIT.box
    planks = np.asarray(Image.open(os.path.join(CC0, 'ambientCG', 'Planks023A', 'Planks023A_2K-JPG_Color.jpg')).convert('RGB').crop((0, 190, 1024, 320)).resize((width, high), Image.LANCZOS), float) / 255.0
    torn = clouds(high, 64, 10, 121)
    torn = np.asarray(Image.fromarray((torn * 255).astype(np.uint8)).resize((width, high), Image.BICUBIC), float) / 255.0
    fibre = np.asarray(Image.fromarray((np.random.default_rng(123).random((high, 40)) * 255).astype(np.uint8)).resize((width, high), Image.BICUBIC), float) / 255.0
    split = np.array([0.50, 0.42, 0.315]) * (0.62 + 0.42 * torn + 0.9 * (planks.mean(-1) - planks.mean()) + 0.34 * (fibre - 0.5))[..., None]
    split = mix(split, split.mean(-1, keepdims=True) * [1.02, 0.98, 0.92], 0.5 * step(0.35, 0.75, clouds(high, width, 120, 122)))
    patch(SPLIT, split, 0.92, torn * 0.4 + fibre * 0.12)
    for where, folder, tone, seed in ((BARKS[0], 'Bark001', np.array([0.34, 0.315, 0.275]), 131), (BARKS[1], 'Bark014', np.array([0.33, 0.265, 0.21]), 132)):
        x, y, width, high = where.box
        # The bark's furrows run up the trunk: along u here.
        bark = np.rot90(np.asarray(Image.open(os.path.join(CC0, 'ambientCG', folder, folder + '_2K-JPG_Color.jpg')).convert('RGB').resize((512, 512), Image.LANCZOS), float) / 255.0)
        rise = np.rot90(np.asarray(Image.open(os.path.join(CC0, 'ambientCG', folder, folder + '_2K-JPG_Displacement.jpg')).convert('L').resize((512, 512), Image.LANCZOS), float) / 255.0)
        bark, rise = tiled(bark, high, width), tiled(rise, high, width)
        bark = np.clip((bark / bark.reshape(-1, 3).mean(0) - 1.0) * 1.1 + 1.0, 0.15, 2.2) * tone
        bark = mix(bark, np.array([0.30, 0.31, 0.19]), 0.4 * step(0.55, 0.85, clouds(high, width, 110, seed)))
        patch(where, bark * (0.6 + 0.4 * step(0.1, 0.6, rise))[..., None], 0.95, rise * 1.3, 0.55 + 0.45 * step(0.05, 0.6, rise))
    # The skip: dull green over primer, rust where forks, feet and rain have been.
    metal = scan('PaintedMetal004', 'Color', 512).mean(-1)
    green = np.array([0.155, 0.225, 0.165])

    def steel(where, seed, edge, streaks):
        x, y, width, high = where.box
        coarse, fine = clouds(high, width, 170, seed), clouds(high, width, 26, seed + 1)
        sheet = green * (0.82 + 0.34 * coarse + 0.5 * (tiled(metal, high, width, (seed, seed)) - metal.mean()))[..., None]
        sheet = mix(sheet, np.array([0.30, 0.36, 0.29]), 0.35 * step(0.45, 0.9, coarse))
        v, u = np.mgrid[0:high, 0:width].astype(float)
        near = np.minimum(np.minimum(u, width - 1 - u), np.minimum(v, high - 1 - v)) / DENSITY / 1.4
        worn = step(0.62, 0.80, 0.48 * fine + 0.36 * coarse + edge * np.exp(-near / 3.2) + 0.26 * step(0.80, 1.0, v / high))
        run = smeared(worn * (fine > 0.55) * 0.9, 46.0) * (0.4 + 0.6 * clouds(high, width, 9, seed + 2)) if streaks else worn
        # The scan's bright orange gone to old brown.
        rust = tiled(rust_scan, high, width, (seed * 3, seed * 7))
        rust = mix(rust, rust.mean(-1, keepdims=True) * [1.22, 0.93, 0.72], np.full((high, width), 0.7)) * 0.72
        color = mix(mix(sheet, rust * [0.85, 0.72, 0.62], 0.55 * run), rust, worn)
        color = mix(color, mud, 0.55 * step(0.70, 1.05, v / high + 0.25 * (fine - 0.5)) + 0.10 * coarse)
        return color, 0.55 + 0.35 * np.maximum(worn, 0.6 * run), 0.5 * (coarse - 0.5) - 0.10 * worn, worn
    for where, seed, edge, streaks in ((SKIP_LONG, 141, 0.32, True), (SKIP_END, 151, 0.32, True), (SKIP_IRON, 161, 0.26, False)):
        color, rough, height, worn = steel(where, seed, edge, streaks)
        if where is SKIP_LONG or where is SKIP_END:
            # Darker up under the rim and the lids' edge.
            color = color * (0.66 + 0.34 * step(0.0, 0.10, np.linspace(0, 1, where.box[3])))[:, None, None]
        patch(where, color, rough, height)
    x, y, width, high = SKIP_LID.box
    coarse, fine = clouds(high, width, 120, 171), clouds(high, width, 18, 172)
    lid = np.array([0.105, 0.108, 0.11]) * (0.85 + 0.5 * coarse)[..., None]
    lid = mix(lid, np.array([0.36, 0.345, 0.31]), 0.38 * step(0.35, 0.9, 0.6 * coarse + 0.4 * fine))
    patch(SKIP_LID, lid, 0.62 + 0.25 * coarse, 0.05 * fine)
    patch(SKIP_WHEEL, np.array([0.075, 0.073, 0.07]) * (0.8 + 0.5 * clouds(256, 256, 24, 173))[..., None], 0.85)
    # Road stone: the scan's stones, its green cast off, dust in the hollows, damp and dark low down is left to the shade.
    stone = scan('Gravel022', 'Color', 512)
    rise = np.asarray(Image.open(os.path.join(CC0, 'ambientCG', 'Gravel022', 'Gravel022_2K-JPG_Displacement.jpg')).convert('L').resize((512, 512), Image.LANCZOS), float) / 255.0
    stone, rise = tiled(stone, 1024, 1024), tiled(rise, 1024, 1024)
    grey = stone.mean(-1, keepdims=True)
    stone = (stone * 0.35 + grey * [1.02, 0.98, 0.92] * 0.65)
    stone = stone / stone.mean() * 0.42 * (0.80 + 0.4 * clouds(1024, 1024, 330, 181))[..., None]
    stone = mix(stone, np.array([0.47, 0.425, 0.355]), 0.35 * step(0.45, 0.85, clouds(1024, 1024, 210, 182)) + 0.25 * step(0.5, 0.2, rise))
    patch(GRAVEL, stone * (0.55 + 0.45 * step(0.12, 0.55, rise))[..., None], 0.95, rise * 1.5, 0.5 + 0.5 * step(0.1, 0.6, rise))


# ---------------------------------------------------------------------------------------------------------------------
# The wheel: the scanned tyre on the scanned rim.

def read_scan(name):
    """A one-buffer glTF's triangles: corners' points (metres), normals and places on its sheet."""
    folder = os.path.join(CC0, 'PolyHaven', name)
    path = [f for f in os.listdir(folder) if f.endswith('.gltf')][0]
    with open(os.path.join(folder, path), encoding='utf-8') as file:
        tree = json.load(file)
    with open(os.path.join(folder, os.path.basename(tree['buffers'][0]['uri'])), 'rb') as file:
        data = file.read()

    def values(index):
        entry = tree['accessors'][index]
        view = tree['bufferViews'][entry['bufferView']]
        kind = {5126: np.float32, 5125: np.uint32, 5123: np.uint16}[entry['componentType']]
        width = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3}[entry['type']]
        return np.frombuffer(data, kind, entry['count'] * width, view.get('byteOffset', 0) + entry.get('byteOffset', 0)).reshape(-1, width)
    points, uvs = [], []
    for mesh in tree['meshes']:
        for part in mesh['primitives']:
            index = values(part['indices']).ravel().astype(np.int64).reshape(-1, 3)
            points.append(values(part['attributes']['POSITION'])[index])
            uvs.append(values(part['attributes']['TEXCOORD_0'])[index])
    return np.concatenate(points).astype(float), np.concatenate(uvs).astype(float)


def wheel(folder):
    """Its axle along y, outer face to -y (the right-hand side), about the hub: 71 cm over a 39 cm rim. Two nodes, so the wreck can use the rim alone."""
    parts = {}
    for index, (name, across, wide, shift) in enumerate((('old_tyre', 71.0, 20.0, 0.0), ('rusted_wheel_rim_01', 41.5, 17.0, -0.6))):
        points, uvs = read_scan(name)
        points = points[..., [0, 2, 1]] * [1.0, -1.0, 1.0]
        low, high = points.reshape(-1, 3).min(0), points.reshape(-1, 3).max(0)
        points = (points - (low + high) / 2) * (np.array([across, wide, across]) / (high - low)) + [0.0, shift, 0.0]
        shape = Shape()
        shape.add(points, np.clip(uvs, 0, 1) * [0.5, 1.0] + [0.5 * index, 0.0])
        parts['wheel_tyre' if index == 0 else 'wheel_rim'] = shape
    os.makedirs(os.path.join(folder, 'textures'), exist_ok=True)
    for kind in ('diff', 'arm', 'nor_gl'):
        sheet = Image.new('RGB', (2048, 2048))
        for index, (name, size) in enumerate((('old_tyre', '2k'), ('rusted_wheel_rim_01', '1k'))):
            textures = os.path.join(CC0, 'PolyHaven', name, 'textures')
            file = os.path.join(textures, '%s_%s_%s.jpg' % (name, kind, size))
            if kind == 'arm' and not os.path.exists(file):
                rough = Image.open(os.path.join(textures, '%s_rough_%s.jpg' % (name, size))).convert('L')
                image = Image.merge('RGB', (Image.new('L', rough.size, 255), rough, Image.new('L', rough.size, 0)))
            else:
                image = Image.open(file).convert('RGB')
            sheet.paste(image.resize((1024, 2048), Image.LANCZOS), (index * 1024, 0))
        sheet.save(os.path.join(folder, 'textures', 'wheel_%s_2k.jpg' % kind), quality=95, subsampling=0)
    return parts


def bumper(shape, path, low, high, patch=STEEL):
    """A pressed bar along a plan path: (height share, how far it stands out) up its face."""
    path = np.asarray(path, float)
    along = np.gradient(path, axis=0)
    along /= np.linalg.norm(along, axis=1, keepdims=True)
    out = np.column_stack([along[:, 1], -along[:, 0]])
    if (out[0] * path[0]).sum() < 0:
        out = -out
    face = [(0.0, -2.5), (0.0, 0.0), (0.12, 1.4), (0.36, 1.6), (0.44, 0.7), (0.56, 0.7), (0.64, 1.6), (0.88, 1.4), (1.0, 0.0), (1.0, -2.5)]
    points = np.array([[np.r_[p + n * stand, low + (high - low) * share] for share, stand in face] for p, n in zip(path, out)])
    uv = patch.spread(np.linspace(0, 1, len(path))[:, None] * np.ones(len(face)), np.linspace(1, 0, len(face))[None] * np.ones((len(path), 1)))
    shape.grid(points, uv, np.r_[out.mean(0), 0.0])
    back = np.array([[np.r_[p - n * 2.5, low], np.r_[p - n * 2.5, high]] for p, n in zip(path, out)])
    shape.grid(back, UNDER.spread(np.linspace(0, 1, len(path))[:, None] * np.ones(2), np.array([[1.0, 0.0]]) * np.ones((len(path), 1))), -np.r_[out.mean(0), 0.0])


# ---------------------------------------------------------------------------------------------------------------------
# Paint.

def positions(flat):
    """What each pixel of the flat drawing shows: (kind, x, y, z) for the side, the top, the front and the back."""
    rows, columns = int(flat.height), int(flat.width)
    half = int(flat.half)
    x = flat.tail + (np.arange(columns) + 0.5) / DENSITY
    z = flat.top - (np.arange(rows) + 0.5) / DENSITY
    y = (np.arange(half) + 0.5) / DENSITY
    row = flat.row
    return {'side': (0, row, *np.broadcast_arrays(x[None], 92.0, z[:, None])), 'over': (0, row + rows, *np.broadcast_arrays(x[None], y[:, None], 106.0)),
            'front': (columns, row, *np.broadcast_arrays(flat.nose, y[None], z[:, None])), 'back': (columns, row + rows, *np.broadcast_arrays(flat.tail, y[:, None], z[None]))}


def lines_gap(value, places):
    return np.min([np.abs(value - place) for place in places], axis=0)


def paint_pickup(canvas):
    """Faded slate-blue enamel: chalked on top, scratched to primer, rusting along its lower edges, seams and arches, mud up its flanks."""
    rust_scan = scan('Rust009', 'Color', 640)
    chipped = scan('PaintedMetal004', 'Metalness', 900, 'L')
    base = np.array([84.0, 101.0, 109.0]) / 255.0
    chalk = np.array([139.0, 150.0, 152.0]) / 255.0
    primer = np.array([128.0, 108.0, 92.0]) / 255.0
    mud = np.array([124.0, 106.0, 82.0]) / 255.0
    for index, (kind, (left, top, x, y, z)) in enumerate(positions(PICKUP_FLAT).items()):
        rows, columns = x.shape
        small, large, wide = clouds(rows, columns, 26, 11 + index), clouds(rows, columns, 120, 21 + index), clouds(rows, columns, 420, 31 + index)
        if kind == 'over':
            # Bonnet and roof: the bonnet's edges and creases, the cowl's slots, the roof's rim.
            seam = np.minimum(np.where((x > 52) & (x < 228), np.abs(y - 79.0), 99), np.where(y < 79.5, np.abs(x - 58.0), 99))
            seam = np.minimum(seam, np.where(y < 79.5, np.abs(x - 224.5), 99))
            crease = np.where((x > 60) & (x < 224), np.abs(y - 50.0), 99.0)
            roof = (x < 26) & (y < 74)
            edge = np.where(roof, np.minimum(np.minimum(np.abs(y - 72.0), np.abs(x - 22.0)), np.abs(x + 73.0)), seam)
            foot = 0.0 * x
            sun = 0.55 + 0.45 * large
        else:
            if kind == 'side':
                in_door = (z > 50) & (z < 106.5)
                seam = np.where(in_door, lines_gap(x, [54.0, -62.0]), 99.0)
                seam = np.minimum(seam, np.where((x < 54) & (x > -62), np.abs(z - 50.0), 99.0))
                seam = np.minimum(seam, np.where(z < 106, np.abs(x + 84.5), 99.0))
                # The window frame's joint with the door above the belt.
                seam = np.minimum(seam, np.where((z > 106) & (z < 170), np.abs(x + 62.0), 99.0))
            else:
                seam = np.where((kind == 'back') & (z < 106) & (z > 64), np.abs(y - 80.5), 99.0)
                seam = np.minimum(seam, np.where((kind == 'back') & (y < 80.5), np.abs(z - 64.0), 99.0))
            crease = np.where(z < 106, np.minimum(np.abs(z - 87.2), np.abs(z - 94.8)), 99.0)
            low = 44.0 if kind == 'side' else 50.0
            foot = np.clip(1 - (z - low) / 62.0, 0, 1)
            gap = arch_gap(x, z, PICKUP_ARCHES) if kind == 'side' else 99.0
            edge = np.minimum(np.minimum(seam * 1.6, z - low), np.where(gap > -2, gap, 99.0))
            sun = 0.35 * step(95, 175, z) + 0.25 * large
        enamel = np.broadcast_to(base, (rows, columns, 3)) * (0.9 + 0.2 * wide)[..., None]
        enamel = mix(enamel, chalk, np.clip(sun, 0, 1) * 0.42 * (0.4 + 0.6 * small))
        # Chips and scratches down to primer and metal, thicker near edges.
        chips = tiled(chipped, rows, columns, (index * 137, index * 411))
        chips = step(0.35, 0.75, chips) * step(0.3, 0.62, large + 0.25 * np.exp(-edge / 8.0))
        color = mix(enamel, primer, chips * 0.75)
        # Rust starts where water sits (seams, sills, arches, the roof's rim); in the open only as pinholes and small scabs.
        fine = clouds(rows, columns, 9, 61 + index, 4)
        open_ = step(0.62, 0.95, wide) * 0.12
        rust = step(0.58, 0.70, 0.30 * small + 0.28 * fine + 0.12 * large + 0.40 * np.exp(-np.maximum(edge, 0) / 4.0) + 0.10 * foot + open_ + 0.12 * chips)
        stain = smeared(rust * 0.8, 26.0) if kind != 'over' else blurred(rust, 5)
        color = mix(color, np.array([104.0, 74.0, 52.0]) / 255.0, np.clip(stain - rust, 0, 1) * 0.55)
        rusted = tiled(rust_scan, rows, columns, (index * 97, index * 211)) * 0.62
        color = mix(color, rusted, rust)
        # Mud thrown up behind the wheels, dust settled on the flat.
        if kind == 'over':
            dirt = 0.28 * step(0.35, 0.8, large) + 0.12
            splash = 0.0
        else:
            behind = np.max([np.exp(-((x - (center - 62.0)) / 34.0) ** 2) for center, _, _ in PICKUP_ARCHES], axis=0) if kind == 'side' else 0.35
            dirt = np.clip(foot * (0.45 + 0.9 * small) + 0.45 * behind * step(98, 56, z) * (0.4 + small) - 0.12, 0, 0.86) + 0.05
            splash = step(0.72, 0.8, clouds(rows, columns, 6, 51 + index, 3)) * foot * 0.6
        color = mix(color, mud * (0.86 + 0.28 * small)[..., None], np.clip(dirt + splash, 0, 0.88))
        dark = np.exp(-(seam / 0.55) ** 2)
        soft = np.exp(-seam / 2.2)
        color = color * (1 - 0.82 * dark)[..., None]
        shade = 1 - 0.35 * soft - 0.12 * np.exp(-crease / 1.5)
        if kind != 'over':
            shade = shade * (1 - 0.35 * step(56, 42, z))
        rough = 0.5 + 0.1 * small + 0.36 * rust + 0.3 * np.clip(dirt, 0, 1) + 0.12 * chips
        height = -0.5 * np.exp(-(seam / 0.5) ** 2) + 0.05 * rust * (small - 0.3) - 0.02 * chips + 0.012 * (small - 0.5) * dirt + 0.35 * (wide - 0.5) + 0.06 * (large - 0.5)
        canvas.lay(left, top, color, np.clip(rough, 0, 1), np.clip(shade, 0, 1), height)
    paint_patches(canvas, rust_scan, base, mud)


def paint_patches(canvas, rust_scan, base, mud):
    def patch(where, color, rough, height=0.0, shade=1.0):
        x, y, width, height_px = where.box
        canvas.lay(x, y, np.clip(np.broadcast_to(color, (height_px, width, 3)), 0, 1), rough, shade, height)

    def noise(where, size, seed):
        return clouds(where.box[3], where.box[2], size, seed)
    # Bright steel gone dull, pitted with rust.
    n, m = noise(STEEL, 20, 61), noise(STEEL, 90, 62)
    steel = np.array([146.0, 147.0, 146.0]) / 255.0 * (0.72 + 0.4 * m)[..., None]
    pits = 0.8 * step(0.60, 0.92, 0.6 * n + 0.45 * m)
    scale = tiled(rust_scan, 256, 256)
    scale = (scale * 0.55 + scale.mean(-1, keepdims=True) * 0.45) * 0.62
    patch(STEEL, mix(mix(steel * 0.82, scale, pits), mud, 0.25 + 0.25 * n), 0.36 + 0.5 * pits + 0.15 * n)
    n = noise(RUBBER, 24, 63)
    patch(RUBBER, np.array([33.0, 32.0, 31.0]) / 255.0 * (0.8 + 0.5 * n)[..., None], 0.8)
    n = noise(UNDER, 30, 64)
    patch(UNDER, mix(np.array([30.0, 27.0, 24.0]) / 255.0 * (0.7 + 0.6 * n)[..., None], mud * 0.6, 0.35 * step(0.5, 0.9, n)), 0.95)
    n = noise(PLASTIC, 30, 65)
    patch(PLASTIC, mix(np.array([44.0, 43.0, 42.0]) / 255.0 * (0.85 + 0.3 * n)[..., None], mud, 0.18 * n), 0.62 + 0.2 * n)
    # A lamp's glass: a silvered bowl behind fluted, dusty glass.
    v, u = np.mgrid[0:128, 0:128] / 127.0 - 0.5
    radius = np.hypot(u, v) * 2
    flutes = 0.5 + 0.5 * np.cos(u * 128 * 0.9)
    bowl = 0.42 + 0.34 * step(0.9, 0.1, radius) + 0.1 * flutes - 0.22 * step(0.32, 0.05, radius)
    lamp = np.stack([bowl * 0.98, bowl * 0.97, bowl * 0.92], -1)
    patch(LAMP, mix(lamp, mud, 0.15 + 0.35 * step(-0.1, 0.5, v)), 0.25 + 0.2 * step(0, 0.5, v), 0.1 * flutes)
    # Ribbed brown vinyl, split and worn pale along the top.
    v, u = np.mgrid[0:256, 0:256] / 255.0
    ribs = np.abs(((u * 9) % 1) - 0.5) * 2
    n, m = noise(SEAT, 26, 66), noise(SEAT, 110, 67)
    vinyl = np.array([92.0, 72.0, 54.0]) / 255.0 * (0.75 + 0.4 * m)[..., None]
    split = step(0.8, 0.86, n)
    patch(SEAT, mix(vinyl, np.array([168.0, 150.0, 116.0]) / 255.0, split * 0.7) * (0.55 + 0.45 * step(0.0, 0.22, 1 - ribs))[..., None], 0.62, 0.6 * np.sqrt(np.clip(1 - ribs ** 4, 0, 1)))
    # Tail lamps: red over a clear reversing light; ambers; plates with nothing left to read.
    v, u = np.mgrid[0:128, 0:64] / 127.0
    glow = np.where((v < 0.7)[..., None], np.array([112.0, 20.0, 16.0]) / 255.0, np.array([150.0, 146.0, 136.0]) / 255.0) * (0.75 + 0.35 * np.abs(((v * 14) % 1) - 0.5) * 2)[..., None]
    patch(TAIL, mix(glow, mud, 0.12 + 0.2 * v), 0.3)
    n = noise(AMBER, 16, 68)
    patch(AMBER, mix(np.broadcast_to(np.array([166.0, 92.0, 26.0]) / 255.0, (64, 64, 3)), mud, 0.15 + 0.25 * n), 0.3)
    v, u = np.mgrid[0:64, 0:128]
    n = noise(PLATE, 14, 69)
    rim = (np.minimum(np.minimum(v, 63 - v), np.minimum(u, 127 - u)) < 4) * 1.0
    patch(PLATE, mix(mix(np.broadcast_to(np.array([158.0, 152.0, 134.0]) / 255.0, (64, 128, 3)), tiled(rust_scan, 64, 128) * 0.6, step(0.45, 0.7, n)), mud, 0.25 + 0.2 * rim), 0.6)
    n, m = noise(LINING, 24, 70), noise(LINING, 70, 71)
    patch(LINING, np.array([72.0, 68.0, 61.0]) / 255.0 * (0.7 + 0.45 * m)[..., None] * (0.9 + 0.15 * n)[..., None], 0.85)
    # The load bed's boards along U, grey with weather, steel strips between them.
    boards = np.asarray(Image.open(os.path.join(CC0, 'ambientCG', 'Planks037A', 'Planks037A_2K-JPG_Color.jpg')).convert('RGB').resize((640, 512), Image.LANCZOS), float) / 255.0
    n = noise(WOOD, 60, 72)
    grey = boards.mean(-1, keepdims=True)
    boards = (boards * 0.55 + grey * np.array([1.0, 0.95, 0.88]) * 0.45) * (0.72 + 0.3 * n)[..., None]
    patch(WOOD, mix(boards, mud * 0.8, 0.35 * step(0.45, 0.85, n)), 0.85)
    n, m = noise(PAINT, 22, 73), noise(PAINT, 90, 74)
    worn = np.broadcast_to(base * 0.9, (256, 256, 3)) * (0.85 + 0.25 * m)[..., None]
    bare = step(0.5, 0.66, 0.55 * n + 0.5 * m)
    patch(PAINT, mix(mix(worn, tiled(rust_scan, 256, 256, (90, 40)) * 0.6, bare), mud, 0.25 * n), 0.6 + 0.3 * bare)
    # The trailer's boards, along U: weathered grey, their edges dark, earth trodden into them.
    x, y, width, high = BOARDS.box
    wood = Image.open(os.path.join(CC0, 'ambientCG', 'Planks023A', 'Planks023A_2K-JPG_Color.jpg')).convert('RGB')
    wood = np.asarray(wood.crop((0, 171, 2048, 171 + 171 * BOARD_ROWS)).resize((width, high), Image.LANCZOS), float) / 255.0
    n, m = noise(BOARDS, 30, 77), noise(BOARDS, 170, 78)
    wood = np.clip((wood - 0.35) * 1.45 + 0.42, 0, 1) * (0.82 + 0.4 * m)[..., None]
    rows = (np.arange(high) + 0.5) / (high / BOARD_ROWS) % 1.0
    worn = np.exp(-np.minimum(rows, 1 - rows) / 0.05)[:, None] * np.ones(width)
    wood = mix(mix(wood, np.array([44.0, 38.0, 32.0]) / 255.0, 0.6 * worn), mud * 0.9, 0.35 * step(0.5, 0.9, n))
    patch(BOARDS, wood, 0.88, 0.25 * (wood.mean(-1) - 0.4))
    n, m = noise(BURNT, 18, 75), noise(BURNT, 80, 76)
    patch(BURNT, mix(tiled(rust_scan, 256, 384, (300, 200)) * 0.5, np.array([28.0, 25.0, 23.0]) / 255.0, step(0.35, 0.75, 0.5 * n + 0.5 * m) * 0.85), 0.95)


def paint_wreck(canvas):
    """Burnt to bare steel and rusted since: bonnet and roof bleached to grey scale by the heat, soot round every opening, earth washed up its foot."""
    rust_scan = scan('Rust009', 'Color', 640)
    mud = np.array([124.0, 106.0, 82.0]) / 255.0
    ash = np.array([136.0, 122.0, 112.0]) / 255.0
    soot = np.array([33.0, 29.0, 27.0]) / 255.0
    for index, (kind, (left, top, x, y, z)) in enumerate(positions(WRECK_FLAT).items()):
        rows, columns = x.shape
        small, large, wide = clouds(rows, columns, 24, 111 + index), clouds(rows, columns, 110, 121 + index), clouds(rows, columns, 380, 131 + index)
        fine = clouds(rows, columns, 7, 141 + index, 3)
        seam = np.full(x.shape, 99.0)
        if kind == 'over':
            seam = np.minimum(np.where((x > 60) & (x < 206), np.abs(y - 70.5), 99), np.where((x < -128) & (x > -208), np.abs(y - 68.0), 99))
            seam = np.minimum(seam, np.where(y < 71, np.minimum(np.abs(x - 63.0), np.abs(x + 126.0)), 99))
            foot = 0.0 * x
            burnt = np.exp(-((x - 64.0) / 26.0) ** 2) * 0.8 + np.exp(-((x + 118.0) / 22.0) ** 2) * 0.6 + 0.25 * step(0.5, 0.9, large)
            bleached = 0.75 * step(0.32, 0.72, 0.6 * wide + 0.4 * large)
        elif kind == 'side':
            seam = np.where((z > 26) & (z < 84), lines_gap(x, [57.0, -26.0, -106.0]), 99.0)
            seam = np.minimum(seam, np.where((x < 57) & (x > -106), np.abs(z - 26.0), 99.0))
            foot = np.clip(1 - (z - 20.0) / 44.0, 0, 1)
            burnt = np.exp(-(np.abs(z - 96.0) / 17.0) ** 2) * 0.9 + 0.75 * np.exp(-np.maximum(arch_gap(x, z, WRECK_ARCHES), 0) / 9.0)
            bleached = 0.6 * step(0.42, 0.78, 0.5 * wide + 0.5 * large)
        else:
            seam = np.where((kind == 'back') & (z > 48) & (z < 82), np.abs(y - 68.0), 99.0)
            seam = np.minimum(seam, np.where((kind == 'back') & (y < 68), np.abs(z - 48.0), 99.0))
            foot = np.clip(1 - (z - 20.0) / 44.0, 0, 1)
            burnt = np.exp(-(np.abs(z - 60.0) / 13.0) ** 2) * 0.7
            bleached = 0.5 * step(0.45, 0.8, large)
        rust = tiled(rust_scan, rows, columns, (index * 157, index * 301)) * (0.62 + 0.26 * large)[..., None]
        grey = rust.mean(-1, keepdims=True)
        rust = rust * 0.72 + grey * np.array([1.12, 0.98, 0.86]) * 0.28
        color = mix(rust, ash * (0.8 + 0.4 * small)[..., None], np.clip(bleached * (0.35 + 0.8 * small), 0, 0.85))
        color = mix(color, soot, np.clip(burnt * (0.5 + 0.7 * small), 0, 0.86))
        color = mix(color, np.array([88.0, 50.0, 32.0]) / 255.0, 0.55 * step(0.66, 0.8, fine) * (0.4 + 0.6 * large))
        color = mix(color, mud * (0.85 + 0.3 * small)[..., None], np.clip(foot * (0.35 + 0.8 * small) - 0.06, 0, 0.8) if kind != 'over' else 0.10 + 0.25 * step(0.4, 0.8, large) * small)
        dark = np.exp(-(seam / 0.6) ** 2)
        color = color * (1 - 0.8 * dark)[..., None]
        shade = 1 - 0.35 * np.exp(-seam / 2.4)
        height = -0.5 * dark + 0.07 * (small - 0.5) + 0.05 * (fine - 0.5) + 0.6 * (wide - 0.5) + 0.25 * (large - 0.5)
        canvas.lay(left, top, np.clip(color, 0, 1), np.clip(0.82 + 0.16 * small, 0, 1), np.clip(shade, 0, 1), height)


def paint_glass(folder):
    """The panes: how dusty each part is (alpha) over a colour the light gives the dust; the wiper's sweep on the screen."""
    size = 512
    v, u = np.mgrid[0:size // 2, 0:size // 2] / (size / 2 - 1.0)
    out = np.zeros((size, size, 4))
    for index, (left, top) in enumerate(((0, 0), (256, 0), (0, 256), (256, 256))):
        n, m = clouds(256, 256, 40, 81 + index), clouds(256, 256, 8, 91 + index, 3)
        dust = 0.10 + 0.5 * step(0.55, 1.0, v) * (0.5 + 0.6 * n) + 0.32 * step(0.8, 1.0, u) * n + 0.16 * n + 0.08 * m
        if index == 0:
            # Each blade's fan about its foot; the half pane's u runs from the middle out.
            reach = np.hypot((u - 0.2) * 1.5, 1.05 - v)
            wiped = step(0.98, 0.93, reach) * step(0.2, 0.26, reach)
            dust *= 1 - 0.72 * wiped
        dust += 0.3 * step(0.97, 1.0, np.maximum(np.abs(v - 0.5) * 2, u))
        out[top:top + 256, left:left + 256] = np.dstack([np.full_like(n, 0.60) + 0.05 * n, np.full_like(n, 0.55) + 0.05 * n, np.full_like(n, 0.46) + 0.05 * n, np.clip(dust, 0.06, 0.85)])
    os.makedirs(os.path.join(folder, 'textures'), exist_ok=True)
    Image.fromarray((out * 255).astype(np.uint8)).save(os.path.join(folder, 'textures', 'glass.png'))


# ---------------------------------------------------------------------------------------------------------------------
# glTF.

def write_gltf(name, shapes, folder):
    """One model holding a node for each shape, its panes in a node of their own named <node>_glass."""
    chunks, views, accessors, meshes, nodes = [], [], [], [], []

    def add(values, target, kind, component):
        data = values.tobytes()
        views.append({'buffer': 0, 'byteOffset': sum(len(c) for c in chunks), 'byteLength': len(data), 'target': target})
        chunks.append(data)
        entry = {'bufferView': len(views) - 1, 'componentType': component, 'count': len(values), 'type': kind}
        if kind == 'VEC3':
            entry['min'], entry['max'] = values.min(0).tolist(), values.max(0).tolist()
        accessors.append(entry)
        return len(accessors) - 1
    for node, shape in shapes.items():
        points, uvs, glass = shape.merged()
        normals = smooth_normals(points)
        for part, chosen in ((node, ~glass), (node + '_glass', glass)):
            if not chosen.any():
                continue
            # To metres, Y up.
            corners = points[chosen].reshape(-1, 3)[:, [0, 2, 1]] * [0.01, 0.01, -0.01]
            turned = normals[chosen].reshape(-1, 3)[:, [0, 2, 1]] * [1.0, 1.0, -1.0]
            joined = np.concatenate([np.round(corners, 5), np.round(turned, 3), np.round(uvs[chosen].reshape(-1, 2), 5)], 1)
            unique, index = np.unique(joined, axis=0, return_inverse=True)
            unique = unique.astype(np.float32)
            meshes.append({'primitives': [{'attributes': {'POSITION': add(unique[:, :3], 34962, 'VEC3', 5126), 'NORMAL': add(unique[:, 3:6], 34962, 'VEC3', 5126),
                                                         'TEXCOORD_0': add(unique[:, 6:], 34962, 'VEC2', 5126)}, 'indices': add(index.ravel().astype(np.uint32), 34963, 'SCALAR', 5125), 'material': 0}]})
            nodes.append({'name': part, 'mesh': len(meshes) - 1})
            print(part, int(chosen.sum()), 'triangles')
    data = b''.join(chunks)
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, name + '.bin'), 'wb') as file:
        file.write(data)
    with open(os.path.join(folder, name + '.gltf'), 'w', encoding='utf-8') as file:
        json.dump({'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': list(range(len(nodes)))}], 'nodes': nodes, 'meshes': meshes, 'accessors': accessors, 'bufferViews': views,
                   'buffers': [{'uri': name + '.bin', 'byteLength': len(data)}],
                   'materials': [{'name': name, 'pbrMetallicRoughness': {'baseColorTexture': {'index': 0}}}], 'textures': [{'source': 0}],
                   'images': [{'uri': 'textures/%s_diff_2k.jpg' % name}]}, file)


def build(name):
    folder = os.path.join(OUT, name)
    if name == 'wheel':
        write_gltf(name, wheel(folder), folder)
        return
    if name in ('bale', 'yard'):
        write_gltf(name, {'bale': bale()} if name == 'bale' else {'cordwood': cordwood(), 'firewood': firewood(), 'skip': skip(), 'heap': heap(), 'ladder': ladder()}, folder)
        canvas = Canvas()
        (paint_bale if name == 'bale' else paint_yard)(canvas)
        canvas.save(folder, name)
        return
    write_gltf(name, {'pickup': pickup(), 'wreck': wreck(), 'trailer': trailer(), 'pallet': pallets(1), 'stack': pallets(6)}, folder)
    canvas = Canvas()
    paint_pickup(canvas)
    paint_wreck(canvas)
    canvas.save(folder, name)
    paint_glass(folder)


if __name__ == '__main__':
    for wanted in sys.argv[1:] or ['vehicles', 'wheel', 'bale', 'yard']:
        build(wanted)
