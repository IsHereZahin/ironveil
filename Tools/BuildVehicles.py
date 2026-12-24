"""Models the vehicles' wheel, the straw bale and the yard's things (the farm trailer, pallets, cordwood, firewood, the shop's skip, a tipped gravel heap, a ladder), and paints their sheets.

    python -E -P Tools/BuildVehicles.py [wheel|bale|yard ...]

Writes Local/Sources/Made/<name>/<name>.gltf with its .bin and textures/ (diff, arm, nor_gl), which IronveilMapScans.cpp
imports like the downloaded scans. The vehicles themselves are VehicleModels.py's. The wheel is the scanned tyre on the
scanned rim (Poly Haven old_tyre, rusted_wheel_rim_01), the rust, bark, sawn wood and stone come from ambientCG Rust009,
Bark001, Bark014, Planks023A, Planks037A and Gravel022; Local/Sources/fetch_models.py downloads them.

Built in centimetres, x forward, y to the left, z up.
"""
import json
import os
import sys

import numpy as np
from PIL import Image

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


#: The trailer's and the pallets' part of the yard's sheet: weathered boards, black iron gone to rust, the dark under them, a tail lamp.
BOARDS = Patch(1024, 1280, 1024, 256)
BURNT = Patch(1024, 1536, 384, 256)
UNDER = Patch(1408, 1536, 128, 128)
TAIL = Patch(1536, 1536, 64, 128)
BOARD_ROWS = 5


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


def paint_farm(canvas, rust_scan):
    """The boards and irons of the trailer and the pallets."""
    mud = np.array([124.0, 106.0, 82.0]) / 255.0

    def patch(where, color, rough, height=0.0):
        x, y, width, high = where.box
        canvas.lay(x, y, np.clip(np.broadcast_to(color, (high, width, 3)), 0, 1), rough, 1.0, height)

    def noise(where, size, seed):
        return clouds(where.box[3], where.box[2], size, seed)
    n = noise(UNDER, 30, 64)
    patch(UNDER, mix(np.array([30.0, 27.0, 24.0]) / 255.0 * (0.7 + 0.6 * n)[..., None], mud * 0.6, 0.35 * step(0.5, 0.9, n)), 0.95)
    v, _ = np.mgrid[0:128, 0:64] / 127.0
    glow = np.where((v < 0.7)[..., None], np.array([112.0, 20.0, 16.0]) / 255.0, np.array([150.0, 146.0, 136.0]) / 255.0) * (0.75 + 0.35 * np.abs(((v * 14) % 1) - 0.5) * 2)[..., None]
    patch(TAIL, mix(glow, mud, 0.12 + 0.2 * v), 0.3)
    # Boards along U: weathered grey, their edges dark, earth trodden into them.
    _, _, width, high = BOARDS.box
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


def paint_yard(canvas):
    rust_scan = scan('Rust009', 'Color', 512)
    paint_farm(canvas, scan('Rust009', 'Color', 640))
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


# ---------------------------------------------------------------------------------------------------------------------
# glTF.

def write_gltf(name, shapes, folder):
    """
    One model holding a node for each shape, its panes in a node of their own named <node>_glass. A shape is one of ours
    (y to the left) or the modeller's (points, normals, uv, glass) in the engine's axes (y to the right).
    """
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
        if isinstance(shape, tuple):
            (points, normals, uvs, glass), right = shape, 1.0
        else:
            points, uvs, glass = shape.merged()
            normals, right = smooth_normals(points), -1.0
        for part, chosen in ((node, ~glass), (node + '_glass', glass)):
            if not chosen.any():
                continue
            # To metres, Y up.
            corners = points[chosen].reshape(-1, 3)[:, [0, 2, 1]] * [0.01, 0.01, 0.01 * right]
            turned = normals[chosen].reshape(-1, 3)[:, [0, 2, 1]] * [1.0, 1.0, right]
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
    shapes = {'bale': bale()} if name == 'bale' else {'cordwood': cordwood(), 'firewood': firewood(), 'skip': skip(), 'heap': heap(), 'ladder': ladder(), 'trailer': trailer(), 'pallet': pallets(1), 'stack': pallets(6)}
    write_gltf(name, shapes, folder)
    canvas = Canvas()
    (paint_bale if name == 'bale' else paint_yard)(canvas)
    canvas.save(folder, name)


if __name__ == '__main__':
    for wanted in sys.argv[1:] or ['wheel', 'bale', 'yard']:
        build(wanted)
