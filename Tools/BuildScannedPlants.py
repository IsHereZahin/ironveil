"""Builds the plants' leaf sheets and barks from photo-scanned leaves, conifer twigs and bark.

    python -E -P Tools/BuildScannedPlants.py [sheet ...]

Reads the CC0 scans under Local/Sources/CC0 (Poly Haven, ambientCG; Local/Sources/fetch_models.py downloads them) and
writes Local/Sources/Plants/<Sheet>.png (sRGB colour, cut-out in its alpha) and <Sheet>_N.png (normals, DirectX
green), and the trunks' barks as Bark_<Name>.png. IronveilMapPlantTextures.cpp imports them; the cells' places here (CELLS_*) must match its ScanCells.

A broadleaf sheet's cell is one leafy branchlet, a metre or more of a branch's end: a twig forking twice, with whole
scanned leaves set on it in three dimensions, each turned its own way (so it is foreshortened, lit and shaded as a leaf
hanging in a tree is), nearer ones over farther ones and throwing a soft shadow on them, sky between them. Cells 0 and 1
are full, 2 is loose, 3 nearly bare. A conifer's cell is a bough built the same way of scanned twigs.
"""
import math
import os
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
SCANS = os.path.join(ROOT, 'Local', 'Sources', 'CC0')
OUT = os.path.join(ROOT, 'Local', 'Sources', 'Plants')
MARGIN = 8

# Pixel boxes (x0, y0, x1, y1) on a 2048 sheet. Every cell's anchor (where it joins its branch) is its bottom middle.
CELLS_QUARTERS = [(0, 0, 1024, 1024), (1024, 0, 2048, 1024), (0, 1024, 1024, 2048), (1024, 1024, 2048, 2048)]
CELLS_FIR = [(0, 0, 683, 1280), (683, 0, 1366, 1280), (1366, 0, 2048, 1280), (0, 1280, 683, 2048), (683, 1280, 1366, 2048), (1366, 1280, 2048, 2048)]


# ---------------------------------------------------------------------------------------------------------------------
# Scans: every leaf or twig as a sprite standing on its stem.

class Sprite:
    """Colour (0..1, sRGB), alpha and normals (x right, y up, z out), pointing up from its foot at (foot_x, bottom)."""

    def __init__(self, rgb, alpha, normal):
        ys, xs = np.nonzero(alpha > 0.4)
        x0, x1, y0, y1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
        self.rgb, self.alpha, self.normal = rgb[y0:y1, x0:x1], alpha[y0:y1, x0:x1], normal[y0:y1, x0:x1]
        height = y1 - y0
        foot = self.alpha[-max(3, height // 50):] > 0.4
        self.foot_x = float(np.nonzero(foot)[1].mean())
        self.width, self.height = x1 - x0, height
        solid = self.alpha > 0.6
        self.mean = self.rgb[solid].mean(0)
        self.scaled = {}

    def at_scale(self, scale):
        """The sprite reduced for drawing at about `scale` (a ladder of sizes, so few are kept)."""
        step = 2.0 ** math.ceil(math.log2(max(scale, 1e-3) * 1.4))
        if step >= 1.0:
            return self, 1.0
        if step not in self.scaled:
            size = (max(2, round(self.width * step)), max(2, round(self.height * step)))
            alpha = shrink(self.alpha, size)
            weight = np.maximum(alpha, 1e-4)[..., None]
            small = object.__new__(Sprite)
            small.rgb = np.stack([shrink(self.rgb[..., c] * self.alpha, size) for c in range(3)], -1) / weight
            small.normal = np.stack([shrink(self.normal[..., c] * self.alpha, size) for c in range(3)], -1) / weight
            small.alpha = alpha
            small.width, small.height = size
            small.foot_x = self.foot_x * step
            small.mean = self.mean
            self.scaled[step] = small
        return self.scaled[step], step


def shrink(plane, size):
    return np.asarray(Image.fromarray(plane.astype(np.float32), 'F').resize(size, Image.BOX))


def load(path, mode):
    return np.asarray(Image.open(path).convert(mode), np.float32) / 255.0


def to_normal(rgb, directx):
    normal = rgb * 2.0 - 1.0
    if directx:
        normal[..., 1] *= -1.0
    return normal


def turned(rgb, alpha, normal, quarters):
    """The scan turned by quarter turns counter-clockwise, its normals with it."""
    for _ in range(quarters % 4):
        rgb, alpha, normal = np.rot90(rgb), np.rot90(alpha), np.rot90(normal)
        normal = np.stack([-normal[..., 1], normal[..., 0], normal[..., 2]], -1)
    return rgb, alpha, normal


def islands(alpha, step=4, threshold=0.35, smallest=60):
    """The separate cut-outs of a sheet, biggest first: (box, mask of the box)."""
    height, width = alpha.shape
    rows, columns = height // step, width // step
    filled = alpha[:rows * step, :columns * step].reshape(rows, step, columns, step).max((1, 3)) > threshold
    label = np.zeros((rows, columns), np.int32)
    found = []
    for start in zip(*np.nonzero(filled)):
        if label[start]:
            continue
        number = len(found) + 1
        label[start] = number
        stack, points = [start], []
        while stack:
            y, x = stack.pop()
            points.append((y, x))
            for yy in range(max(y - 1, 0), min(y + 2, rows)):
                for xx in range(max(x - 1, 0), min(x + 2, columns)):
                    if filled[yy, xx] and not label[yy, xx]:
                        label[yy, xx] = number
                        stack.append((yy, xx))
        found.append((number, np.array(points)))
    result = []
    for number, points in sorted(found, key=lambda item: -len(item[1])):
        if len(points) < smallest:
            break
        y0, x0 = points.min(0)
        y1, x1 = points.max(0) + 1
        own = np.kron(label[y0:y1, x0:x1] == number, np.ones((step, step), bool))
        result.append(((x0 * step, y0 * step, x1 * step, y1 * step), own))
    return result


def cut(rgb, alpha, normal, box, own):
    x0, y0, x1, y1 = box
    return rgb[y0:y1, x0:x1], alpha[y0:y1, x0:x1] * own, normal[y0:y1, x0:x1]


def leaf_set(name, quarters, keep=None):
    """An ambientCG leaf set as sprites, turned so its stalks point down; `keep` picks islands by rank."""
    folder = os.path.join(SCANS, 'ambientCG', name)
    base = os.path.join(folder, name + '_2K-PNG_')
    rgb, alpha = load(base + 'Color.png', 'RGB'), load(base + 'Opacity.png', 'L')
    normal = to_normal(load(base + 'NormalDX.png', 'RGB'), True)
    found = islands(alpha)
    chosen = range(len(found)) if keep is None else keep
    return [Sprite(*turned(*cut(rgb, alpha, normal, *found[index]), quarters)) for index in chosen]


def twigs(name, picks):
    """Twigs off a Poly Haven tree's twig sheet: picks are (a point inside the twig's box centre, quarter turns)."""
    base = os.path.join(SCANS, 'PolyHaven', name, 'textures', name + '_twig_')
    rgb, alpha = load(base + 'diff_2k.png', 'RGB'), load(base + 'alpha_2k.png', 'L')
    normal = to_normal(load(base + 'nor_dx_2k.png', 'RGB'), True)
    found = islands(alpha)
    result = []
    for (x, y), quarters in picks:
        box, own = min(found, key=lambda item: abs((item[0][0] + item[0][2]) / 2 - x) + abs((item[0][1] + item[0][3]) / 2 - y))
        result.append(Sprite(*turned(*cut(rgb, alpha, normal, box, own), quarters)))
    return result


# ---------------------------------------------------------------------------------------------------------------------
# The canvas: one cell, drawn back to front.

class Canvas:
    def __init__(self, box, fit=1.0):
        self.width, self.height = box[2] - box[0], box[3] - box[1]
        # The painting's own size: its cell's height, times what makes the painting just fill the cell (see fitted).
        self.unit = (self.height - 2 * MARGIN) * fit
        self.half = (self.width / 2 - MARGIN) * fit
        self.rgb = np.zeros((self.height, self.width, 3), np.float32)
        self.alpha = np.zeros((self.height, self.width), np.float32)
        self.normal = np.zeros((self.height, self.width, 3), np.float32)
        self.normal[..., 2] = 1.0
        # Painting space: the anchor at the bottom middle, x right and y up in pixels.
        self.ax, self.ay = self.width / 2, self.height - MARGIN

    def blend(self, x0, y0, rgb, alpha, normal):
        h, w = alpha.shape
        cx0, cy0, cx1, cy1 = max(x0, MARGIN), max(y0, MARGIN), min(x0 + w, self.width - MARGIN), min(y0 + h, self.height - MARGIN)
        if cx0 >= cx1 or cy0 >= cy1:
            return
        part = (slice(cy0 - y0, cy1 - y0), slice(cx0 - x0, cx1 - x0))
        here = (slice(cy0, cy1), slice(cx0, cx1))
        a = alpha[part][..., None]
        below = self.alpha[here][..., None] * (1 - a)
        total = np.maximum(a + below, 1e-5)
        self.rgb[here] = (rgb[part] * a + self.rgb[here] * below) / total
        self.normal[here] = (normal[part] * a + self.normal[here] * below) / total
        self.alpha[here] = (a + below)[..., 0]

    def sprite(self, sprite, foot, along, face, length, colour=None, keep_detail=1.0, shade=1.0, fold=0.0):
        """
        A sprite standing at `foot` (px, painting space), growing along the 3D direction `along` with its face toward
        `face` (z out of the card), `length` px long before foreshortening. `colour`: the average its pixels are moved
        to; `fold`: how far its halves tilt either side of its middle.
        """
        along = np.asarray(along, float) / np.linalg.norm(along)
        face = np.asarray(face, float) - along * np.dot(face, along)
        face /= max(np.linalg.norm(face), 1e-6)
        if face[2] < 0:
            face = -face
        # The sheet's right, with up along the sprite and the face toward the viewer.
        across = np.cross(along, face)
        scale = length / sprite.height
        small, step = sprite.at_scale(scale)
        scale /= step
        u, v = across[:2] * scale, along[:2] * scale
        # Never thinner than a sliver: an edge-on leaf would vanish between pixels.
        determinant = u[0] * v[1] - u[1] * v[0]
        if abs(determinant) < 0.12 * scale * scale:
            return False
        corners = np.array([[(cx - small.foot_x) * u + cy * v] for cx in (0, small.width) for cy in (0, small.height)]).reshape(-1, 2) + np.asarray(foot, float)
        px = self.ax + corners[:, 0]
        py = self.ay - corners[:, 1]
        x0, x1 = int(math.floor(px.min())) - 1, int(math.ceil(px.max())) + 2
        y0, y1 = int(math.floor(py.min())) - 1, int(math.ceil(py.max())) + 2
        if x1 - x0 < 3 or y1 - y0 < 3:
            return False
        # Output pixel (i, j) -> sprite pixel: the inverse of foot + (sx - foot_x) u + (height - sy) v.
        inverse = np.array([[v[1], -v[0]], [-u[1], u[0]]]) / determinant
        # P = (x0 + i + .5 - ax - foot.x, ay - (y0 + j + .5) - foot.y)
        ox, oy = x0 - self.ax - foot[0], self.ay - y0 - foot[1]
        a, b = inverse[0][0], -inverse[0][1]
        c = inverse[0][0] * ox + inverse[0][1] * oy + small.foot_x
        d, e = -inverse[1][0], inverse[1][1]
        f = small.height - (inverse[1][0] * ox + inverse[1][1] * oy)
        size = (x1 - x0, y1 - y0)

        def warp(plane):
            return np.asarray(Image.fromarray(plane.astype(np.float32), 'F').transform(size, Image.AFFINE, (a, b, c, d, e, f), Image.BILINEAR))

        alpha = np.clip(warp(small.alpha), 0, 1)
        weight = np.maximum(alpha, 1e-3)[..., None]
        rgb = np.stack([warp(small.rgb[..., k] * small.alpha) for k in range(3)], -1) / weight
        flat = np.stack([warp(small.normal[..., k] * small.alpha) for k in range(3)], -1) / weight
        if fold:
            grid = np.arange(size[0])[None, :] * a + np.arange(size[1])[:, None] * b + c - small.foot_x
            side = np.clip(grid / max(small.width * 0.12, 1.0), -1, 1)
            flat = flat + np.stack([side * fold, 0 * side, 0 * side], -1)
        flat *= np.array([1.0, 1.0, 1.0]) * keep_detail + np.array([0.0, 0.0, 1.0]) * (1 - keep_detail)
        normal = flat[..., :1] * across + flat[..., 1:2] * along + flat[..., 2:] * face
        normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-4)
        if colour is not None:
            # Within reason: a leaf with hardly any blue in it is never pushed until its edges turn violet.
            rgb = rgb * np.clip(np.asarray(colour) / np.maximum(sprite.mean, 0.02), 0.45, 1.9) ** 0.92
        self.blend(x0, y0, np.clip(rgb * shade, 0, 1), alpha, normal)
        return True

    def shadow(self, sprite, foot, along, face, length, dark):
        """The soft shadow a leaf throws on what is painted already: its own shape, a little down and wider."""
        along = np.asarray(along, float) / np.linalg.norm(along)
        across = np.array([along[1], -along[0]])
        half = 0.3 * length * max(0.35, abs(np.dot(np.asarray(face, float) / np.linalg.norm(face), (0, 0, 1))))
        middle = np.asarray(foot, float) + along[:2] * length * 0.55 + np.array([0.05, -0.11]) * length
        reach = length * 0.75
        x0, x1 = max(int(self.ax + middle[0] - reach), 0), min(int(self.ax + middle[0] + reach) + 1, self.width)
        y0, y1 = max(int(self.ay - middle[1] - reach), 0), min(int(self.ay - middle[1] + reach) + 1, self.height)
        if x0 >= x1 or y0 >= y1:
            return
        gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5 - self.ax - middle[0], self.ay - np.arange(y0, y1) - 0.5 - middle[1])
        out = (gx * along[0] + gy * along[1]) / (0.52 * length * max(np.hypot(*along[:2]), 0.3))
        wide = (gx * across[0] + gy * across[1]) / half
        self.rgb[y0:y1, x0:x1] *= (1 - dark * np.clip(1.35 - np.hypot(out, wide), 0, 1))[..., None]

    def stick(self, start, end, r0, r1, colour, seed=0):
        """A twig's piece as a round tapering stick."""
        sx, sy = self.ax + start[0], self.ay - start[1]
        ex, ey = self.ax + end[0], self.ay - end[1]
        r = max(r0, r1) + 1.5
        x0, x1 = int(min(sx, ex) - r), int(max(sx, ex) + r) + 1
        y0, y1 = int(min(sy, ey) - r), int(max(sy, ey) + r) + 1
        if x1 <= x0 or y1 <= y0:
            return
        gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
        dx, dy = ex - sx, ey - sy
        length2 = max(dx * dx + dy * dy, 1e-3)
        t = np.clip(((gx - sx) * dx + (gy - sy) * dy) / length2, 0, 1)
        ox, oy = gx - sx - t * dx, gy - sy - t * dy
        distance = np.hypot(ox, oy)
        radius = r0 + (r1 - r0) * t
        alpha = np.clip(radius - distance + 0.5, 0, 1)
        nx, ny = ox / np.maximum(radius, 0.5), -oy / np.maximum(radius, 0.5)
        nz = np.sqrt(np.clip(1 - nx * nx - ny * ny, 0.05, 1))
        normal = np.stack([nx, ny, nz], -1)
        normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
        length = math.sqrt(length2)
        rings = 0.86 + 0.14 * np.sin(t * length * 0.55 + seed) * np.sin(t * length * 0.21 + seed * 2.1)
        light = (0.72 + 0.28 * (nz * 0.7 + ny * 0.3 + 0.1)) * rings
        self.blend(x0, y0, np.clip(np.asarray(colour)[None, None] * light[..., None], 0, 1), alpha, normal)

    def branch(self, points, r0, r1, colour, seed=0):
        for index in range(len(points) - 1):
            a, b = index / (len(points) - 1), (index + 1) / (len(points) - 1)
            self.stick(points[index], points[index + 1], r0 + (r1 - r0) * a, r0 + (r1 - r0) * b, colour, seed + index)


def fitted(box, draw):
    """The cell drawn twice: once on a wide canvas to find how far its leaves reach, then at the size that fills its box."""
    width, height = box[2] - box[0], box[3] - box[1]
    trial = Canvas((0, 0, width * 2, round(height * 1.5)))
    trial.unit, trial.half = height - 2 * MARGIN, width / 2 - MARGIN
    draw(trial)
    ys, xs = np.nonzero(trial.alpha > 0.3)
    across = np.abs(xs - trial.ax).max() + 2
    up = (trial.ay - ys).max() + 2
    canvas = Canvas(box, min((width / 2 - MARGIN) / across, (height - 2 * MARGIN) / up, 1.35))
    draw(canvas)
    return canvas


def rgb255(*values):
    return np.array(values, np.float32) / 255.0


def curve(start, angle, length, bend, steps=10):
    """Points along a twig leaving `start` at `angle` (radians from up, to the right), turning by `bend` over its length."""
    points = [np.array(start, float)]
    for index in range(steps):
        heading = angle + bend * (index + 0.5) / steps
        points.append(points[-1] + np.array([math.sin(heading), math.cos(heading)]) * length / steps)
    return points


def at(points, t):
    place = min(max(t, 0.0), 0.9999) * (len(points) - 1)
    index = int(place)
    direction = points[index + 1] - points[index]
    return points[index] + direction * (place - index), math.atan2(direction[0], direction[1])


# ---------------------------------------------------------------------------------------------------------------------
# Broadleaf branchlets.

def pick(random, palette):
    """A colour of the palette [(rgb, weight)], a little lighter, darker, warmer or cooler."""
    weights = np.array([weight for _, weight in palette], float)
    colour = palette[random.choice(len(palette), p=weights / weights.sum())][0]
    return np.clip(colour * (1 + random.normal(0, 0.10)) * (1 + random.normal(0, 0.035, 3)), 0.02, 0.97)


def tamed(sprites, keep):
    """A scan's leaves with their own colours drawn in toward one hue: `keep` of what sets each pixel apart, its light whole."""
    for sprite in sprites:
        light = sprite.rgb.mean(-1, keepdims=True) / max(float(sprite.mean.mean()), 0.05)
        sprite.rgb = np.clip(sprite.mean * light * (1 - keep) + sprite.rgb * keep, 0, 1)
        sprite.scaled = {}
    return sprites


def branchlet(canvas, seed, leaves, palette, leaf=0.08, side_twigs=12, forks=3, clusters=4, wood=rgb255(74, 58, 44), spread=1.0, hang=0.2, bare=0.0, fan=1.0, lift=0.5, tuft=1.0, apart=0.0):
    """
    The end of a branch, a metre or more of it: a twig with side twigs off it by turns, each forking again, the leaves in
    twos and threes on their outer halves as they grow, hung in depth and painted back to front, every one throwing a
    soft shadow on those behind it, so the spray has a dark inside and a lit outside of its own. `leaf` is a leaf's length
    as a share of the cell, `clusters` the leaf clusters on a fork, `bare` the share of the twigs that have dropped theirs.

    From 30 m off the sheet's small mips are all that is seen, 20 texels to a cell: leaves spread evenly close up there to
    one flat oval in one colour, a scrap of paper. So a full spray has few side twigs, each drawn together to a `tuft` (how
    long its forks are to what they would be) with sky between it and the next, and set `apart` from the next in light:
    gaps and shades some 100 texels across are there at any distance.
    """
    random = np.random.default_rng(seed)
    size = canvas.unit
    main = curve((0, 0), random.uniform(-0.1, 0.1), size * 0.86, random.uniform(-0.3, 0.3), 14)
    drawn = [(main, 0.0052 * size, 0.0016 * size, 0.0)]
    ends = [(main, 0.0, False, 1.0)]
    side = 1 if random.random() < 0.5 else -1
    for index in range(side_twigs):
        t = 0.04 + 0.89 * (index + random.uniform(0.15, 0.85)) / side_twigs
        start, heading = at(main, t)
        # Longest a third of the way out, so the spray is a rounded fan.
        reach = size * fan * (0.21 + 0.25 * math.sin(math.pi * min(1.0, 0.3 + 0.7 * t)) ** 0.8) * random.uniform(0.75, 1.12)
        depth = random.normal(0, 0.42)
        light = 1.0
        points = curve(start, heading + side * random.uniform(0.55, 1.05) * spread, reach, -side * random.uniform(0.05, 0.55), 9)
        if apart:
            # Turned by the golden section, so no twig is lit as its neighbours are; the light ones lie over the dark.
            light += apart * (2 * (index * 0.618 % 1.0) - 1)
            depth = (light - 1) * 1.6 + random.normal(0, 0.12)
        stripped = random.random() < bare
        drawn.append((points, 0.0031 * size, 0.0013 * size, depth))
        ends.append((points, depth, stripped, light))
        turn = 1 if random.random() < 0.5 else -1
        for fork in range(forks):
            u = 0.24 + 0.66 * (fork + random.uniform(0.1, 0.9)) / forks
            spot, direction = at(points, u)
            lean = depth + random.normal(0, 0.25)
            twig = curve(spot, direction + turn * random.uniform(0.45, 1.0), reach * tuft * random.uniform(0.3, 0.55), -turn * random.uniform(0.0, 0.6), 6)
            drawn.append((twig, 0.0019 * size, 0.0011 * size, lean))
            ends.append((twig, lean, stripped or random.random() < bare, light))
            turn = -turn
        side = -side
    placed = []
    for number, (points, depth, stripped, light) in enumerate(ends):
        if stripped and random.random() > 0.12:
            continue
        count = clusters + (clusters if number == 0 else 0)
        for index in range(count):
            t = 1.0 if index == count - 1 else random.uniform(0.18 if number else 0.1, 1.0)
            spot, heading = at(points, t)
            for _ in range(int(random.integers(1, 4))):
                direction = heading + random.normal(0, 0.8)
                own = depth + random.normal(0, 0.22)
                along = np.array([math.sin(direction), math.cos(direction) - hang, random.normal(0.0, lift)])
                face = np.array([random.normal(0, 0.55), random.normal(0.3, 0.45), 1.0])
                placed.append((own, spot + random.normal(0, 0.006 * size, 2), along, face, size * leaf * random.uniform(0.68, 1.16), light))
    placed.sort(key=lambda item: item[0])
    middle = len(placed) * 9 // 20

    def paint(items, first_rank):
        for rank, (_, spot, along, face, reach, light) in enumerate(items):
            share = (first_rank + rank) / max(len(placed) - 1, 1)
            sprite = leaves[random.integers(len(leaves))]
            canvas.shadow(sprite, spot, along, face, reach, 0.26)
            canvas.sprite(sprite, spot, along, face, reach, pick(random, palette), 0.9, (0.7 + 0.34 * share ** 0.8) * light, 0.32)

    paint(placed[:middle], 0)
    for number, (points, r0, r1, depth) in enumerate(sorted(drawn, key=lambda item: item[3])):
        canvas.branch(points, r0, r1, wood * random.uniform(0.85, 1.15), seed + number)
    paint(placed[middle:], middle)


# ---------------------------------------------------------------------------------------------------------------------
# Conifers.

FIR_NEEDLES = [(rgb255(66, 86, 48), 0.55), (rgb255(76, 96, 54), 0.25), (rgb255(56, 74, 46), 0.2)]


def fir_branchlet(canvas, random, fir, start, heading, length, twig_length, depth, bend=0.0, wood=rgb255(70, 56, 42), items=None):
    """Scanned twigs along a side branch: overlapping pairs off it and one at its tip."""
    points = curve(start, heading, length, bend, 8)
    items.append((depth - 0.05, 'wood', points, max(1.4, length * 0.009), 1.0, wood))
    count = max(1, round(length / (twig_length * 0.5)))
    for index in range(count):
        t = (index + random.uniform(0.1, 0.6)) / count
        spot, direction = at(points, t)
        for side in (-1, 1):
            if random.random() < 0.12:
                continue
            turn = direction + side * random.uniform(0.45, 0.85)
            items.append((depth + random.normal(0, 0.12), 'twig', spot, turn, twig_length * random.uniform(0.7, 1.05) * (1.05 - 0.3 * t), None))
    spot, direction = at(points, 0.9)
    items.append((depth + 0.1, 'twig', spot, direction + random.uniform(-0.15, 0.15), twig_length * random.uniform(0.9, 1.15), None))


def draw_conifer(canvas, random, sprites, items, palette, shade=(0.66, 1.06), tilt=0.35):
    items.sort(key=lambda item: item[0])
    lowest, highest = items[0][0], items[-1][0]
    for depth, kind, place, turn, size, colour in items:
        rank = (depth - lowest) / max(highest - lowest, 1e-3)
        light = shade[0] + (shade[1] - shade[0]) * rank
        if kind == 'wood':
            canvas.branch(place, turn, size, colour * light)
            continue
        along = np.array([math.sin(turn), math.cos(turn), random.normal(0, tilt)])
        face = np.array([random.normal(0, tilt), random.normal(0.1, tilt), 1.0])
        canvas.sprite(sprites[random.integers(len(sprites))], place, along, face, size, pick(random, palette), 1.0, light)


def fir_bough(canvas, seed, fir, needle_scale=0.18):
    """
    A whole bough, widest a third of the way out and narrowing to its tip, side branches in near pairs closing on one
    another with ragged gaps between them, as a spruce's or a fir's lies.
    """
    random = np.random.default_rng(seed)
    height = canvas.unit
    half = canvas.half
    main = curve((0, 0), random.uniform(-0.05, 0.05), height * 0.9, random.uniform(-0.12, 0.12), 14)
    items = [(0.0, 'wood', main, 0.006 * height, 0.002 * height, rgb255(74, 60, 46))]
    pairs = 15
    twig = height * needle_scale
    for index in range(pairs):
        for side in (-1, 1):
            if random.random() < 0.08:
                continue
            t = 0.03 + 0.9 * (index + random.uniform(0.2, 0.8)) / pairs
            start, heading = at(main, t)
            outline = min(1.0, (t + 0.22) / 0.42) * (1.0 - t) ** 0.62
            reach = half * 1.2 * outline * random.uniform(0.72, 1.1)
            angle = heading + side * random.uniform(0.72, 1.0)
            fir_branchlet(canvas, random, fir, start, angle, max(reach * 0.8, twig * 0.35), twig * (0.62 + 0.38 * (1 - t)), random.normal(0, 0.3), -side * random.uniform(0.1, 0.4), items=items)
    for t in (0.72, 0.84, 0.93):
        spot, heading = at(main, t)
        items.append((0.35, 'twig', spot, heading + random.uniform(-0.2, 0.2), twig * 0.75, None))
    draw_conifer(canvas, random, fir, items, FIR_NEEDLES)


def fir_spray(canvas, seed, fir):
    """A branchlet seen close: the twigs that hang under and stand along the boughs."""
    random = np.random.default_rng(seed)
    height = canvas.unit
    main = curve((0, 0), random.uniform(-0.1, 0.1), height * 0.72, random.uniform(-0.25, 0.25), 10)
    items = [(0.0, 'wood', main, 0.006 * height, 0.003 * height, rgb255(76, 60, 46))]
    for index in range(6):
        for side in (-1, 1):
            t = 0.03 + 0.84 * (index + random.uniform(0.1, 0.9)) / 6
            start, heading = at(main, t)
            fir_branchlet(canvas, random, fir, start, heading + side * random.uniform(0.6, 0.95), height * 0.3 * (1.05 - t) * random.uniform(0.7, 1.1), height * 0.3, random.normal(0, 0.3), -side * 0.3, items=items)
    spot, heading = at(main, 0.88)
    items.append((0.4, 'twig', spot, heading, height * 0.32, None))
    draw_conifer(canvas, random, fir, items, FIR_NEEDLES)


def dead_twigs(canvas, seed):
    """A dead lower branch: bare forking twigs, no needles left."""
    random = np.random.default_rng(seed)
    height = canvas.unit
    grey = rgb255(104, 94, 82)

    def fork(start, heading, length, radius, level):
        points = curve(start, heading, length, random.uniform(-0.5, 0.5), 8)
        canvas.branch(points, radius, max(radius * 0.45, 0.9), grey * random.uniform(0.8, 1.15), int(random.integers(100)))
        if level == 0:
            return
        side = 1 if random.random() < 0.5 else -1
        for index in range(7 if level == 2 else 4):
            spot, direction = at(points, 0.15 + 0.8 * (index + random.uniform(0.1, 0.9)) / (7 if level == 2 else 4))
            fork(spot, direction + side * random.uniform(0.5, 1.0), length * random.uniform(0.25, 0.48), max(radius * 0.5, 1.0), level - 1)
            side = -side

    fork((0, 0), 0.0, height * 0.88, height * 0.009, 2)


PINE_NEEDLES = [(rgb255(78, 94, 56), 0.5), (rgb255(90, 106, 64), 0.25), (rgb255(70, 86, 56), 0.17), (rgb255(140, 108, 58), 0.08)]


def pine_tuft(canvas, seed, pine):
    """A pine's branch end: a forking shoot, each fork ending in brushes of long needles, bare wood between them."""
    random = np.random.default_rng(seed)
    height = canvas.unit
    wood = rgb255(98, 72, 52)
    main = curve((0, 0), random.uniform(-0.15, 0.15), height * 0.68, random.uniform(-0.4, 0.4), 10)
    items = [(-0.1, 'wood', main, 0.009 * height, 0.005 * height, wood)]
    # Many small brushes rather than a few big ones: from 15 m off, big ones run together into broad leaves.
    brush = height * 0.19
    side = 1 if random.random() < 0.5 else -1
    for index in range(15):
        t = 0.08 + 0.9 * (index + random.uniform(0.1, 0.9)) / 15
        start, heading = at(main, t)
        depth = random.normal(0, 0.3)
        points = curve(start, heading + side * random.uniform(0.5, 1.05), height * (0.4 - 0.24 * t) * random.uniform(0.7, 1.15), -side * random.uniform(0.2, 0.7), 8)
        items.append((depth - 0.1, 'wood', points, 0.0055 * height, 0.0035 * height, wood))
        for place in (0.4, 0.62, 0.8, 0.98):
            spot, direction = at(points, place)
            items.append((depth + random.normal(0, 0.1), 'twig', spot, direction + random.uniform(-0.8, 0.8), brush * random.uniform(0.75, 1.1), None))
        side = -side
    for turn in (-0.6, 0.0, 0.55):
        spot, heading = at(main, 0.97)
        items.append((0.3, 'twig', spot, heading + turn, brush * random.uniform(0.9, 1.1), None))
    draw_conifer(canvas, random, pine, items, PINE_NEEDLES, tilt=0.4)


# ---------------------------------------------------------------------------------------------------------------------
# Sheets.

def pad(canvas):
    """Clear pixels take the colour and normal of the leaves near them, so the small mips never fringe."""
    solid = canvas.alpha > 0.02
    rgb = canvas.rgb * canvas.alpha[..., None]
    normal = canvas.normal * canvas.alpha[..., None]
    weight = canvas.alpha.copy()
    levels = []
    while min(weight.shape) > 2:
        levels.append((rgb, normal, weight))
        h, w = weight.shape[0] // 2 * 2, weight.shape[1] // 2 * 2
        size = (w // 2, h // 2)
        rgb = np.stack([shrink(rgb[:h, :w, k], size) for k in range(3)], -1)
        normal = np.stack([shrink(normal[:h, :w, k], size) for k in range(3)], -1)
        weight = shrink(weight[:h, :w], size)
    colour = rgb.sum((0, 1)) / max(weight.sum(), 1e-6)
    facing = normal.sum((0, 1)) / max(weight.sum(), 1e-6)
    out_rgb = np.broadcast_to(colour, rgb.shape).copy()
    out_normal = np.broadcast_to(facing, normal.shape).copy()
    for rgb, normal, weight in levels[::-1]:
        size = (weight.shape[1], weight.shape[0])
        up_rgb = np.stack([np.asarray(Image.fromarray(out_rgb[..., k].astype(np.float32), 'F').resize(size, Image.BILINEAR)) for k in range(3)], -1)
        up_normal = np.stack([np.asarray(Image.fromarray(out_normal[..., k].astype(np.float32), 'F').resize(size, Image.BILINEAR)) for k in range(3)], -1)
        a = np.clip(weight * 4, 0, 1)[..., None]
        divide = np.maximum(weight, 1e-5)[..., None]
        out_rgb = up_rgb * (1 - a) + rgb / divide * a
        out_normal = up_normal * (1 - a) + normal / divide * a
    canvas.rgb = np.where(solid[..., None], canvas.rgb, out_rgb)
    canvas.normal = np.where(solid[..., None], canvas.normal, out_normal)
    canvas.normal /= np.maximum(np.linalg.norm(canvas.normal, axis=-1, keepdims=True), 1e-4)


def sheet(name, cells, draw):
    colour = np.zeros((2048, 2048, 4), np.uint8)
    normals = np.zeros((2048, 2048, 3), np.uint8)
    for index, box in enumerate(cells):
        canvas = fitted(box, lambda blank: draw(blank, index))
        solid = canvas.alpha > 0.42
        mean = canvas.rgb[solid].mean(0) * 255
        pad(canvas)
        x0, y0, x1, y1 = box
        colour[y0:y1, x0:x1, :3] = np.round(np.clip(canvas.rgb, 0, 1) * 255)
        colour[y0:y1, x0:x1, 3] = np.round(np.clip(canvas.alpha, 0, 1) * 255)
        # DirectX green: down.
        packed = canvas.normal * np.array([1.0, -1.0, 1.0])
        normals[y0:y1, x0:x1] = np.round(np.clip(packed * 0.5 + 0.5, 0, 1) * 255)
        print(f'{name} cell {index}: {solid.mean() * 100:.0f}% covered, average sRGB {mean[0]:.0f},{mean[1]:.0f},{mean[2]:.0f}')
    os.makedirs(OUT, exist_ok=True)
    Image.fromarray(colour, 'RGBA').save(os.path.join(OUT, name + '.png'))
    Image.fromarray(normals, 'RGB').save(os.path.join(OUT, name + '_N.png'))


def build(names):
    def wanted(name):
        return not names or name in names

    # The broadleaves' sheets: two full sprays, a loose one, and twigs that have dropped most of their leaves. Painted at
    # their lightest and goldest: the trees tint them green in the shade and rust where the sun has been
    # (IronveilMapBroadleaves).
    # `full`: what the two full sprays have of their own.
    def sprays(seed, leaves, palette, full, **how):
        def draw(canvas, cell):
            own = dict(how)
            if cell < 2:
                own.update(full)
            elif cell == 2:
                own.update(side_twigs=how.get('side_twigs', 12) * 3 // 4, forks=2, clusters=3, bare=0.12)
            elif cell == 3:
                own.update(side_twigs=how.get('side_twigs', 12), forks=3, clusters=2, bare=0.8)
            branchlet(canvas, seed + cell, leaves, palette, **own)
        return draw

    if wanted('Autumn'):
        # The old ash: narrow leaflets gone yellow, some brown.
        leaves = tamed(leaf_set('LeafSet007', 3) + leaf_set('LeafSet006', 3) + leaf_set('LeafSet008', 3, [2, 3, 4, 5]), 0.5)
        palette = [(rgb255(204, 168, 74), 0.44), (rgb255(180, 146, 66), 0.26), (rgb255(158, 148, 78), 0.18), (rgb255(140, 98, 56), 0.12)]
        sheet('Autumn', CELLS_QUARTERS, sprays(501, leaves, palette, leaf=0.074, side_twigs=13, forks=4, clusters=6, hang=0.35,
              full=dict(leaf=0.084, side_twigs=7, forks=7, clusters=7, spread=0.95, fan=1.2, tuft=0.42, apart=0.33)))
    if wanted('Shade'):
        # The maple.
        leaves = tamed(leaf_set('LeafSet027', 0) + leaf_set('LeafSet021', 0), 0.35)
        palette = [(rgb255(214, 140, 58), 0.42), (rgb255(196, 116, 50), 0.24), (rgb255(206, 160, 76), 0.22), (rgb255(150, 92, 52), 0.12)]
        sheet('Shade', CELLS_QUARTERS, sprays(521, leaves, palette, leaf=0.09, side_twigs=14, forks=4, clusters=6, hang=0.3,
              full=dict(leaf=0.092, side_twigs=8, forks=6, clusters=5, spread=0.95, fan=1.12, tuft=0.42, apart=0.34)))
    if wanted('Birch'):
        # The birch: small leaves on fine twigs, the spray longer than wide, hung tip down. Its crown is open, each spray seen
        # by itself against the sky, so the full ones are many slim twigs well apart in light: with few broad ones the whole
        # spray was one pointed yellow scrap from 27 m on (2026-12-28).
        leaves = tamed(leaf_set('LeafSet007', 3) + leaf_set('LeafSet006', 3), 0.5)
        palette = [(rgb255(218, 178, 70), 0.5), (rgb255(200, 156, 62), 0.24), (rgb255(164, 152, 74), 0.18), (rgb255(140, 104, 58), 0.08)]
        sheet('Birch', CELLS_QUARTERS, sprays(541, leaves, palette, leaf=0.058, side_twigs=17, forks=4, clusters=7, spread=0.75, hang=-0.35, fan=0.8, wood=rgb255(66, 48, 40),
              full=dict(leaf=0.064, side_twigs=14, forks=5, clusters=9, spread=0.86, fan=1.04, tuft=0.18, apart=0.44)))
    if wanted('Canopy'):
        # The oak: late green gone olive, browning at the edges.
        leaves = tamed(leaf_set('LeafSet016', 0) + leaf_set('LeafSet012', 1), 0.6)
        palette = [(rgb255(134, 138, 68), 0.42), (rgb255(154, 144, 70), 0.26), (rgb255(112, 120, 60), 0.14), (rgb255(172, 122, 62), 0.18)]
        sheet('Canopy', CELLS_QUARTERS, sprays(561, leaves, palette, leaf=0.09, side_twigs=13, forks=4, clusters=6, hang=0.1,
              full=dict(side_twigs=8, forks=6, spread=0.92, fan=1.12, tuft=0.42, apart=0.32)))
    if wanted('Shrub'):
        # The thorn and the shrubs: small leaves, olive with rust among them.
        leaves = tamed(leaf_set('LeafSet006', 3) + leaf_set('LeafSet008', 3), 0.5)
        palette = [(rgb255(132, 134, 72), 0.44), (rgb255(154, 142, 76), 0.24), (rgb255(112, 116, 62), 0.16), (rgb255(172, 112, 62), 0.16)]
        sheet('Shrub', CELLS_QUARTERS, sprays(581, leaves, palette, leaf=0.06, side_twigs=16, forks=5, clusters=7, hang=0.0, full={}))
    if wanted('Fir'):
        fir = twigs('fir_tree_01', [((972, 1204), 0), ((1630, 1312), 0), ((1630, 418), 0), ((632, 366), 0)])

        def draw_fir(canvas, cell):
            if cell < 3:
                fir_bough(canvas, 601 + cell, fir)
            elif cell < 5:
                fir_spray(canvas, 611 + cell, fir)
            else:
                dead_twigs(canvas, 621)
        sheet('Fir', CELLS_FIR, draw_fir)
    if wanted('Pine'):
        pine = twigs('pine_tree_01', [((262, 498), 0), ((1626, 882), 1)])
        sheet('Pine', CELLS_QUARTERS, lambda canvas, cell: pine_tuft(canvas, 641 + cell, pine))


# The barks: (source, colour's strength kept). Each is a tiling square, its roughness in the colour's alpha.
BARKS = {
    'Furrowed': ('ambientCG/Bark001/Bark001_2K-JPG_', 0.8),
    'Oak': ('ambientCG/Bark012/Bark012_2K-JPG_', 0.45),
    'Pine': ('ambientCG/Bark014/Bark014_2K-JPG_', 0.7),
    'Smooth': ('ambientCG/Bark007/Bark007_2K-JPG_', 0.45),
    'Fir': ('ambientCG/Bark006/Bark006_2K-JPG_', 0.35),
}


BARK_CONTRAST = 0.34
BARK_SLOPE = 0.36


def bark(name):
    source, saturation = BARKS[name]
    base = os.path.join(SCANS, *source.split('/'))
    if 'PolyHaven' in source:
        rgb, rough, normal = load(base + 'diff_2k.png', 'RGB'), load(base + 'arm_2k.png', 'RGB')[..., 1], load(base + 'nor_dx_2k.png', 'RGB')
    else:
        rgb, rough, normal = load(base + 'Color.jpg', 'RGB'), load(base + 'Roughness.jpg', 'L'), load(base + 'NormalDX.jpg', 'RGB')
    if rgb.shape[0] == 2 * rgb.shape[1]:
        rgb, rough, normal = (np.concatenate([plane, plane], 1) for plane in (rgb, rough, normal))
    # The light the photograph was taken in evened out: a trunk never shows the same bright patch at every turn.
    grey = rgb.mean(-1)
    wide = np.asarray(Image.fromarray(np.tile(grey, (3, 3)), 'F').resize((24, 24), Image.BOX).resize((grey.shape[1] * 3, grey.shape[0] * 3), Image.BICUBIC))
    wide = wide[grey.shape[0]:2 * grey.shape[0], grey.shape[1]:2 * grey.shape[1]]
    rgb = rgb * (grey.mean() / np.maximum(wide, 0.05))[..., None] ** 0.7
    grey = rgb.mean(-1, keepdims=True)
    rgb = grey + (rgb - grey) * saturation
    # The scans differ in how deep their cracks read: each brought to about the same relief in light and in its normals,
    # so no trunk stands as a smooth pole (2026-12-23).
    light = np.maximum(grey / grey.mean(), 0.02)
    rgb = np.clip(rgb * light ** (np.clip(BARK_CONTRAST / light.std(), 1.0, 2.8) - 1.0), 0, 1)
    slope = normal[..., :2] * 2 - 1
    slope *= np.clip(BARK_SLOPE / np.hypot(slope[..., 0], slope[..., 1]).mean(), 1.0, 5.0)
    turned = np.dstack([slope, np.maximum(normal[..., 2] * 2 - 1, 0.2)])
    normal = turned / np.linalg.norm(turned, axis=-1, keepdims=True) * 0.5 + 0.5
    size = (1024, 1024)
    colour = np.stack([shrink(rgb[..., k], size) for k in range(3)] + [shrink(rough, size)], -1)
    os.makedirs(OUT, exist_ok=True)
    Image.fromarray(np.round(colour * 255).astype(np.uint8), 'RGBA').save(os.path.join(OUT, f'Bark_{name}.png'))
    small = np.stack([shrink(normal[..., k], size) for k in range(3)], -1)
    Image.fromarray(np.round(small * 255).astype(np.uint8), 'RGB').save(os.path.join(OUT, f'Bark_{name}_N.png'))
    mean = colour[..., :3].mean((0, 1)) * 255
    print(f'bark {name}: average sRGB {mean[0]:.0f},{mean[1]:.0f},{mean[2]:.0f}')


def make(name):
    if name in BARKS:
        bark(name)
    else:
        build([name])


SHEETS = ('Autumn', 'Shade', 'Birch', 'Canopy', 'Shrub', 'Fir', 'Pine')

if __name__ == '__main__':
    chosen = sys.argv[1:] or SHEETS + tuple(BARKS)
    # A process a sheet, half the machine's cores at most.
    with ProcessPoolExecutor(max(1, min(len(chosen), (os.cpu_count() or 2) // 2))) as pool:
        list(pool.map(make, chosen))
