"""Bakes the conifers' bough sheets from photo-scanned young firs and pines, and the dead ones' bare wood.

    python -E -P Tools/BuildConiferBoughs.py [Fir] [Pine] [Snag]

Reads the CC0 scans fir_sapling_medium and pine_sapling_medium under Local/Sources/CC0/PolyHaven
(Local/Sources/fetch_models.py downloads them) and writes Local/Sources/Plants/Bough_<Sheet>.png (sRGB colour, cut-out in
its alpha) and Bough_<Sheet>_N.png (normals, DirectX green). IronveilMapConifers.cpp imports them; the cells (FIR_CELLS,
PINE_CELLS) must match its FirViews and PineViews.

The scans are whole young trees with every needle modelled. Each of their boughs is taken off its trunk, its twigs with
it, and unbent until its stem lies straight; an old tree's bough is then a long stem with those set along it as side
branches, hanging as they do. Every bough is drawn three times, from over it, from beside it and from in front of its tip,
so the game's few cards show a real bough from any side.

Bark_Snag.png and Bark_Snag_N.png are a long-dead conifer's stem, 0.8 m round by 1.6 m up, repeating both ways: wood gone
grey-brown with the fibres of the CC0 scan Planks023A (ambientCG), split along them by long checks, with strips of the
fir's old bark (Local/Sources/Plants/Bark_Fir.png) still hanging on.
"""
import json
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
SCANS = os.path.join(ROOT, 'Local', 'Sources', 'CC0', 'PolyHaven')
OUT = os.path.join(ROOT, 'Local', 'Sources', 'Plants')
SUPERSAMPLE = 2
EMPTY = -1e8

BARK, TWIG = 0, 1


# ---------------------------------------------------------------------------------------------------------------------
# Reading a scan.

def read_model(name):
    """The meshes of a glTF scan: {node name: [part]}, a part being its positions, normals, UVs, triangles and material."""
    folder = os.path.join(SCANS, name)
    file = next(entry for entry in os.listdir(folder) if entry.endswith('.gltf'))
    with open(os.path.join(folder, file), encoding='utf-8') as handle:
        scene = json.load(handle)
    data = np.fromfile(os.path.join(folder, os.path.basename(scene['buffers'][0]['uri'])), np.uint8)
    types = {5126: np.float32, 5123: np.uint16, 5125: np.uint32}
    counts = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3}

    def values(index):
        accessor = scene['accessors'][index]
        view = scene['bufferViews'][accessor['bufferView']]
        kind, wide = types[accessor['componentType']], counts[accessor['type']]
        start = view.get('byteOffset', 0) + accessor.get('byteOffset', 0)
        return np.frombuffer(data, kind, accessor['count'] * wide, start).reshape(accessor['count'], wide)

    meshes = {}
    for node in scene['nodes']:
        if 'mesh' not in node:
            continue
        parts = []
        for primitive in scene['meshes'][node['mesh']]['primitives']:
            attributes = primitive['attributes']
            # The scans stand with Y up; here Z is.
            turn = np.array([[1, 0, 0], [0, 0, 1], [0, -1, 0]], np.float32)
            parts.append(dict(P=values(attributes['POSITION']) @ turn, N=values(attributes['NORMAL']) @ turn, UV=values(attributes['TEXCOORD_0']).astype(np.float32),
                              I=values(primitive['indices']).reshape(-1, 3).astype(np.int64), material=primitive['material']))
        meshes[node['name']] = parts
    return meshes


def components(points, triangles):
    """Each triangle's connected piece, and how many pieces there are."""
    _, welded = np.unique(np.round(points * 2e4).astype(np.int64), axis=0, return_inverse=True)
    corners = welded.ravel()[triangles]
    label = np.arange(corners.max() + 1)
    while True:
        least = label[corners].min(1)
        lower = label.copy()
        for corner in range(3):
            np.minimum.at(lower, corners[:, corner], least)
        lower = lower[lower]
        if (lower == label).all():
            break
        label = lower
    names, piece = np.unique(label[corners[:, 0]], return_inverse=True)
    return piece.ravel(), len(names)


class Near:
    """Which of a set of labelled points lies within about a voxel of a query point."""

    def __init__(self, size):
        self.size = size
        self.keys = np.zeros(0, np.int64)
        self.labels = np.zeros(0, np.int64)

    def key(self, cells):
        cells = cells + 100000
        return (cells[:, 0] << 40) | (cells[:, 1] << 20) | cells[:, 2]

    def add(self, points, labels):
        cells = np.floor(points / self.size).astype(np.int64)
        keys, values = [self.keys], [self.labels]
        for x in (-1, 0, 1):
            for y in (-1, 0, 1):
                for z in (-1, 0, 1):
                    keys.append(self.key(cells + np.array([x, y, z])))
                    values.append(labels)
        keys, values = np.concatenate(keys), np.concatenate(values)
        self.keys, first = np.unique(keys, return_index=True)
        self.labels = values[first]

    def find(self, points):
        keys = self.key(np.floor(points / self.size).astype(np.int64))
        place = np.minimum(np.searchsorted(self.keys, keys), len(self.keys) - 1)
        return np.where(self.keys[place] == keys, self.labels[place], -1)


def vote(piece, count, triangles, labels):
    """For every piece, the label most of its corners found, or -1."""
    corners = labels[triangles].ravel()
    owner = np.repeat(piece, 3)
    known = corners >= 0
    result = np.full(count, -1, np.int64)
    if known.any():
        pairs, votes = np.unique(np.stack([owner[known], corners[known]], 1), axis=0, return_counts=True)
        order = np.argsort(votes, kind='stable')
        result[pairs[order, 0]] = pairs[order, 1]
    return result


class Bough:
    """A bough with its stem straight along X from its foot at 0, Z up: points, normals, UVs, triangles, materials."""

    def __init__(self, P, N, UV, I, M, wood, length):
        self.P, self.N, self.UV, self.I, self.M, self.wood, self.length = P, N, UV, I, M, wood, length

    def bare(self):
        """Its wood alone, for a dead bough."""
        keep = self.wood
        return Bough(self.P, self.N, self.UV, self.I[keep], self.M[keep], self.wood[keep], self.length)


def spine_of(points, base, steps=14):
    """The middle line of a branch from its foot out, and how far along it each point of it lies."""
    distance = np.linalg.norm(points - base, axis=1)
    edges = np.linspace(0, distance.max() + 1e-4, steps + 1)
    line = [base]
    for low, high in zip(edges[:-1], edges[1:]):
        inside = (distance >= low) & (distance < high)
        if inside.any():
            line.append(points[inside].mean(0))
    line = np.array(line)
    keep = np.concatenate([[True], np.linalg.norm(np.diff(line, axis=0), axis=1) > 1e-3])
    return line[keep]


def straighten(points, normals, line):
    """Points round a bent stem moved to where they would be were it straight along X, Z staying up."""
    segments = np.diff(line, axis=0)
    lengths = np.linalg.norm(segments, axis=1)
    along = np.concatenate([[0], np.cumsum(lengths)])
    out, turned = np.empty_like(points), np.empty_like(normals)
    # Each point follows the nearest place on the stem; the frame there turns smoothly between the segments' middles.
    middles = (along[:-1] + along[1:]) / 2
    directions = segments / lengths[:, None]
    for start in range(0, len(points), 60000):
        part = points[start:start + 60000]
        best = np.full(len(part), np.inf)
        where = np.zeros(len(part))
        for index, segment in enumerate(segments):
            t = np.clip(((part - line[index]) @ segment) / lengths[index] ** 2, 0, None if index == len(segments) - 1 else 1)
            distance = np.linalg.norm(part - line[index] - t[:, None] * segment, axis=1)
            closer = distance < best
            best[closer] = distance[closer]
            where[closer] = (along[index] + t * lengths[index])[closer]
        tangent = np.stack([np.interp(where, middles, directions[:, axis]) for axis in range(3)], 1)
        tangent /= np.linalg.norm(tangent, axis=1, keepdims=True)
        foot = np.stack([np.interp(where, along, line[:, axis]) for axis in range(3)], 1) + np.maximum(where - along[-1], 0)[:, None] * directions[-1]
        side = np.cross(np.array([0, 0, 1.0]), tangent)
        side /= np.maximum(np.linalg.norm(side, axis=1, keepdims=True), 1e-5)
        up = np.cross(tangent, side)
        offset = part - foot
        out[start:start + 60000] = np.stack([where + (offset * tangent).sum(1), (offset * side).sum(1), (offset * up).sum(1)], 1)
        normal = normals[start:start + 60000]
        turned[start:start + 60000] = np.stack([(normal * tangent).sum(1), (normal * side).sum(1), (normal * up).sum(1)], 1)
    return out, turned


def boughs_of(parts, least_length):
    """Every bough on a scanned tree's trunk, longest first."""
    wood, twigs = parts[0], parts[1]
    piece, count = components(wood['P'], wood['I'])
    sizes = np.bincount(piece)
    trunk = int(np.argmax(sizes))
    trunk_points = wood['P'][np.unique(wood['I'][piece == trunk])]
    heights = np.linspace(trunk_points[:, 2].min(), trunk_points[:, 2].max(), 24)
    axis = np.array([trunk_points[np.argsort(np.abs(trunk_points[:, 2] - height))[:12]].mean(0) for height in heights])

    def to_axis(points):
        return points[:, :2] - np.stack([np.interp(points[:, 2], heights, axis[:, 0]), np.interp(points[:, 2], heights, axis[:, 1])], 1)

    owner = np.full(count, -1, np.int64)
    spines = {}
    near = Near(0.02)
    waiting = []
    for index in range(count):
        if index == trunk:
            continue
        points = wood['P'][np.unique(wood['I'][piece == index])]
        away = np.linalg.norm(to_axis(points), axis=1)
        if away.min() < 0.05:
            owner[index] = index
            spines[index] = spine_of(points, points[np.argsort(away)[:6]].mean(0))
            near.add(points, np.full(len(points), index))
        else:
            waiting.append(index)
    # Forks of the boughs, then the twigs on them, then the needles on those: each belongs to what its foot touches.
    for _ in range(4):
        left = []
        for index in waiting:
            points = wood['P'][np.unique(wood['I'][piece == index])]
            found = near.find(points)
            found = found[found >= 0]
            if len(found):
                owner[index] = np.bincount(found).argmax()
                near.add(points, np.full(len(points), owner[index]))
            else:
                left.append(index)
        waiting = left
    twig_piece, twig_count = components(twigs['P'], twigs['I'])
    twig_sizes = np.bincount(twig_piece)
    twig_owner = np.full(twig_count, -1, np.int64)
    stems = twig_sizes[twig_piece] >= 35
    for _ in range(6):
        found = near.find(twigs['P'])
        got = vote(twig_piece[stems], twig_count, twigs['I'][stems], found)
        fresh = (twig_owner < 0) & (got >= 0)
        if not fresh.any():
            break
        twig_owner[fresh] = got[fresh]
        moved = np.nonzero(fresh[twig_piece])[0]
        corners = twigs['I'][moved].ravel()
        near.add(twigs['P'][corners], np.repeat(twig_owner[twig_piece[moved]], 3))
    found = near.find(twigs['P'])
    got = vote(twig_piece, twig_count, twigs['I'], found)
    twig_owner = np.where(twig_owner >= 0, twig_owner, got)
    boughs = []
    for index, line in spines.items():
        length = np.linalg.norm(np.diff(line, axis=0), axis=1).sum()
        if length < least_length:
            continue
        pieces = [(wood, np.nonzero(owner[piece] == index)[0], BARK), (twigs, np.nonzero(twig_owner[twig_piece] == index)[0], TWIG)]
        P, N, UV, I, M, W = [], [], [], [], [], []
        offset = 0
        for source, chosen, material in pieces:
            used, corners = np.unique(source['I'][chosen], return_inverse=True)
            P.append(source['P'][used])
            N.append(source['N'][used])
            UV.append(source['UV'][used])
            I.append(corners.reshape(-1, 3) + offset)
            M.append(np.full(len(chosen), material))
            W.append(np.ones(len(chosen), bool) if material == BARK else twig_sizes[twig_piece[chosen]] >= 35)
            offset += len(used)
        P, N = straighten(np.concatenate(P).astype(np.float64), np.concatenate(N).astype(np.float64), line)
        boughs.append(Bough(P.astype(np.float32), N.astype(np.float32), np.concatenate(UV), np.concatenate(I), np.concatenate(M), np.concatenate(W), float(length)))
    return sorted(boughs, key=lambda bough: -bough.length)


# ---------------------------------------------------------------------------------------------------------------------
# Drawing: every triangle covered with random points, the nearest to the eye kept in each pixel.

class Texture:
    def __init__(self, colour, alpha=None):
        self.rgb = np.asarray(Image.open(colour).convert('RGB'), np.float32) / 255.0
        self.alpha = None
        if alpha:
            image = np.asarray(Image.open(alpha), np.float32)
            image = image[..., 0] if image.ndim == 3 else image
            self.alpha = image / image.max()

    def texel(self, image, uv):
        height, width = image.shape[:2]
        return image[np.minimum((np.mod(uv[:, 1], 1) * height).astype(np.int64), height - 1), np.minimum((np.mod(uv[:, 0], 1) * width).astype(np.int64), width - 1)]

    def at(self, uv):
        return self.texel(self.rgb, uv), (np.ones(len(uv), np.float32) if self.alpha is None else self.texel(self.alpha, uv))


class View:
    """A drawing seen along one axis: `right` and `up` on the page, `toward` the eye; the origin at (left, down) px."""

    def __init__(self, width, height, scale, left, down, right, up, toward, seed=1):
        self.width, self.height, self.scale = width * SUPERSAMPLE, height * SUPERSAMPLE, scale * SUPERSAMPLE
        self.left, self.down = left * SUPERSAMPLE, down * SUPERSAMPLE
        self.axes = np.stack([right, up, toward], 1).astype(np.float32)
        self.depth = np.full(self.width * self.height, EMPTY * 10, np.float32)
        self.rgb = np.zeros((self.width * self.height, 3), np.float32)
        self.normal = np.zeros((self.width * self.height, 3), np.float32)
        self.random = np.random.default_rng(seed)

    def draw(self, P, N, UV, I, texture, tint):
        """`tint` multiplies the colour: one RGB, or one a triangle."""
        q, n = P.astype(np.float32) @ self.axes, N.astype(np.float32) @ self.axes
        x, y, z = q[:, 0] * self.scale + self.left, self.down - q[:, 1] * self.scale, q[:, 2]
        a, b, c = I[:, 0], I[:, 1], I[:, 2]
        area = 0.5 * np.abs((x[b] - x[a]) * (y[c] - y[a]) - (x[c] - x[a]) * (y[b] - y[a]))
        edge = np.maximum(np.maximum(np.hypot(x[b] - x[a], y[b] - y[a]), np.hypot(x[c] - x[b], y[c] - y[b])), np.hypot(x[c] - x[a], y[c] - y[a]))
        count = np.minimum(np.ceil(area * 2.2 + edge * 0.7 + 1), 300000).astype(np.int64)
        ends = np.cumsum(count)
        start = 0
        while start < len(I):
            stop = max(start + 1, int(np.searchsorted(ends, (ends[start - 1] if start else 0) + 5000000)))
            which = np.repeat(np.arange(start, stop), count[start:stop])
            corner = I[which]
            u, v = self.random.random(len(which), np.float32), self.random.random(len(which), np.float32)
            over = u + v > 1
            u[over], v[over] = 1 - u[over], 1 - v[over]
            w = 1 - u - v
            px = (w * x[corner[:, 0]] + u * x[corner[:, 1]] + v * x[corner[:, 2]]).astype(np.int64)
            py = (w * y[corner[:, 0]] + u * y[corner[:, 1]] + v * y[corner[:, 2]]).astype(np.int64)
            uv = w[:, None] * UV[corner[:, 0]] + u[:, None] * UV[corner[:, 1]] + v[:, None] * UV[corner[:, 2]]
            colour, alpha = texture.at(uv)
            seen = (px >= 0) & (px < self.width) & (py >= 0) & (py < self.height) & (alpha > 0.4)
            place = py[seen] * self.width + px[seen]
            corner, u, v, w, which, colour = corner[seen], u[seen], v[seen], w[seen], which[seen], colour[seen]
            deep = w * z[corner[:, 0]] + u * z[corner[:, 1]] + v * z[corner[:, 2]]
            np.maximum.at(self.depth, place, deep)
            won = self.depth[place] == deep
            place, corner = place[won], corner[won]
            self.rgb[place] = colour[won] * (tint if np.ndim(tint) == 1 else tint[which[won]])
            facing = w[won][:, None] * n[corner[:, 0]] + u[won][:, None] * n[corner[:, 1]] + v[won][:, None] * n[corner[:, 2]]
            facing[facing[:, 2] < 0] *= -1
            self.normal[place] = facing
            start = stop

    def finish(self, cavity=0.14, darkest=0.42):
        """
        (colour, alpha, normal) at the page's own size. What lies under other needles is darkened: by how far it is
        below the highest drawn round it, `cavity` metres for most of the way to `darkest`.
        """
        H, W = self.height, self.width
        depth = self.depth.reshape(H, W)
        hit = depth > EMPTY
        step = SUPERSAMPLE * 4
        # The highest in each block of pixels, then the highest round it, smoothed: the bough's upper surface.
        padded = np.full((-(-H // step) * step, -(-W // step) * step), EMPTY * 10, np.float32)
        padded[:H, :W] = depth
        top = padded.reshape(padded.shape[0] // step, step, padded.shape[1] // step, step).max((1, 3))
        spread = np.stack([np.roll(np.roll(top, dy, 0), dx, 1) for dy in (-1, 0, 1) for dx in (-1, 0, 1)])
        known = spread > EMPTY
        mean = np.where(known, spread, 0).sum(0) / np.maximum(known.sum(0), 1)
        surface = np.asarray(Image.fromarray(mean.astype(np.float32), 'F').resize((padded.shape[1], padded.shape[0]), Image.BILINEAR))[:H, :W]
        below = np.clip(surface - depth, 0, None)
        shade = np.where(hit, darkest + (1 - darkest) * np.exp(-below / cavity), 0).astype(np.float32)

        def small(plane):
            return plane.reshape(H // SUPERSAMPLE, SUPERSAMPLE, W // SUPERSAMPLE, SUPERSAMPLE, -1).mean((1, 3))

        solid = hit[..., None].astype(np.float32)
        alpha = small(solid)[..., 0]
        weight = np.maximum(alpha, 1e-4)[..., None]
        rgb = small(self.rgb.reshape(H, W, 3) * shade[..., None]) / weight
        normal = small(self.normal.reshape(H, W, 3) * solid) / weight
        normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-4)
        return rgb, alpha, normal


# ---------------------------------------------------------------------------------------------------------------------
# An old tree's boughs, laid together from the young ones.

def cropped(bough, start):
    """A bough from where its needles begin, its bare foot left off; as long as its farthest twigs reach."""
    middles = bough.P[bough.I].mean(1)
    # A bough bent hard was torn where it was straightened: nothing far off its stem is kept.
    keep = (middles[:, 0] > start) & (np.abs(middles[:, 1:]).max(1) < 0.75)
    length = float(np.percentile(middles[keep][:, 0], 98)) - start
    return Bough(bough.P - np.array([start, 0, 0], np.float32), bough.N, bough.UV, bough.I[keep], bough.M[keep], bough.wood[keep], length)


def foliage(boughs, picks):
    """The boughs named by (tree, rank, where their needles begin)."""
    return [cropped(boughs[tree][rank], start) for tree, rank, start in picks]


def turn(yaw, pitch, roll):
    """Along X turned `yaw` round Z (to the left), then its tip lifted by `pitch`, rolled about itself first."""
    cy, sy, cp, sp, cr, sr = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    about_x = np.array([[1, 0, 0], [0, cr, -sr], [0, sr, cr]])
    about_y = np.array([[cp, 0, -sp], [0, 1, 0], [sp, 0, cp]])
    about_z = np.array([[cy, -sy, 0], [sy, cy, 0], [0, 0, 1]])
    return (about_z @ about_y @ about_x).astype(np.float32)


class Piece:
    """
    A bough placed on a bigger one; `droop` bends its tip down, in metres for each metre along squared. `pale`: (RGB, m), how
    much lighter its bark is at the foot, and how far along it that fades out.
    """

    def __init__(self, bough, foot, yaw, pitch, roll, scale, light, droop=0.0, mirror=False, dead=False, pale=None):
        points = bough.P * scale
        points = points * np.array([1, -1 if mirror else 1, 1], np.float32)
        points = points - np.stack([np.zeros(len(points)), np.zeros(len(points)), droop * np.maximum(points[:, 0], 0) ** 2], 1).astype(np.float32)
        matrix = turn(yaw, pitch, roll)
        self.P = points @ matrix.T + np.asarray(foot, np.float32)
        self.N = (bough.N * np.array([1, -1 if mirror else 1, 1], np.float32)) @ matrix.T
        self.bough, self.light, self.dead, self.pale = bough, light, dead, pale


def stem(length, r0, r1, sides=9, rings=16):
    """A straight tapering stem along X as a bough of its own."""
    t = np.repeat(np.linspace(0, 1, rings + 1), sides + 1)
    a = np.tile(np.linspace(0, 2 * math.pi, sides + 1), rings + 1)
    r = r0 + (r1 - r0) * t ** 0.8
    normal = np.stack([np.zeros_like(a), np.cos(a), np.sin(a)], 1).astype(np.float32)
    points = (np.stack([t * length, r * np.cos(a), r * np.sin(a)], 1)).astype(np.float32)
    uv = np.stack([a / (2 * math.pi) * 0.2, t * length * 0.7], 1).astype(np.float32)
    faces = []
    for ring in range(rings):
        for side in range(sides):
            p = ring * (sides + 1) + side
            faces += [(p, p + 1, p + sides + 2), (p, p + sides + 2, p + sides + 1)]
    faces = np.array(faces, np.int64)
    return Bough(points, normal, uv, faces, np.zeros(len(faces), np.int64), np.ones(len(faces), bool), length)


def fir_bough(seed, fronds, length, wide, thin=0.0, hang=1.0, dead=0.0, spacing=0.135):
    """
    An old fir's bough: fronds in near pairs all along it, longest a third of the way out, falling away to either side,
    shorter ones over the stem and combs of twigs hanging under it. `thin`: the share of them lost; `dead`: gone bare.
    """
    random = np.random.default_rng(seed)
    pieces = [Piece(stem(length, 0.021, 0.004), (0, 0, 0), 0, 0, 0, 1.0, 0.9)]

    def add(x, side, reach, yaw, pitch, roll, light, droop):
        if random.random() < thin:
            return
        frond = fronds[random.integers(len(fronds))]
        gone = random.random() < dead
        pieces.append(Piece(frond.bare() if gone else frond, (x, 0, 0), side * yaw, pitch, roll, reach / frond.length, light * random.uniform(0.86, 1.1), droop, random.random() < 0.5, gone))

    x = 0.1 * length
    while x < 0.97 * length:
        t = x / length
        outline = min(1.0, 0.35 + (t - 0.1) / 0.28 * 0.65) * (1 - max(t - 0.3, 0) / 0.7) ** 0.7
        reach = wide * (0.22 + 0.78 * outline)
        for side in (-1, 1):
            add(x + random.uniform(-0.04, 0.04), side, reach * random.uniform(0.75, 1.15), random.uniform(0.85, 1.15) - 0.25 * t, -hang * random.uniform(0.22, 0.5), side * random.uniform(-0.1, 0.6),
                0.82 + 0.2 * t, 0.12)
        if random.random() < 0.8:
            add(x, random.choice([-1, 1]), reach * random.uniform(0.45, 0.7), random.uniform(0.2, 0.6), random.uniform(0.0, 0.22), random.uniform(-0.5, 0.5), 1.0, 0.1)
        if t < 0.9:
            add(x, random.choice([-1, 1]), reach * random.uniform(0.4, 0.75), random.uniform(0.2, 1.3), -hang * random.uniform(0.85, 1.35), random.uniform(-1.5, 1.5), 0.72, 0.0)
        x += spacing * random.uniform(0.8, 1.2)
    add(0.9 * length, 1, 0.62 * wide, random.uniform(-0.1, 0.1), 0.05, 0.0, 1.05, 0.0)
    return pieces


def pine_pad(seed, fronds, length, count, spread, lift, shoot):
    """
    An old pine's limb end: a stem with boughs fanning off its outer two thirds and turning up, longest in the middle,
    their brushes closing into a rounded pad with a flat underside. `shoot`: how long the longest is.
    """
    random = np.random.default_rng(seed)
    # Its foot stands bare beside the orange limb it grows from, and the game draws a pad's foot in deep shade: with the
    # scan's own brown it was a black bar across the limb.
    pieces = [Piece(stem(length * 0.86, 0.024, 0.006), (0, 0, 0), 0, 0, 0, 1.0, 0.95, pale=((3.4, 2.85, 2.6), 0.5 * length))]
    for index in range(count):
        t = 0.16 + 0.68 * (index + random.uniform(0.0, 1.0)) / count
        side = 1 if index % 2 else -1
        frond = fronds[random.integers(len(fronds))]
        reach = shoot * (0.62 + 0.38 * math.sin(math.pi * min(t + 0.12, 1.0))) * random.uniform(0.75, 1.1)
        over = index % 3 == 2
        pieces.append(Piece(frond, (t * length, 0, 0), side * (random.uniform(0.1, 0.5) if over else random.uniform(0.6, 1.15)) * spread, lift * (random.uniform(1.0, 1.9) if over else random.uniform(0.0, 0.7)),
                            random.uniform(-0.8, 0.8), reach / frond.length, random.uniform(0.86, 1.1), -0.12, random.random() < 0.5))
    for index in range(3):
        frond = fronds[random.integers(len(fronds))]
        pieces.append(Piece(frond, ((0.7 + 0.07 * index) * length, 0, 0), (index - 1) * 0.35, lift * random.uniform(0.3, 1.0), 0.0, 0.3 * length / frond.length, 1.03, -0.12))
    return pieces


X, Y, Z = np.eye(3)
PLAN, SIDE, END = (X, Y, Z), (X, Z, -Y), (Y, Z, X)


def draw_pieces(pieces, textures, box, scale, left, down, view, dead_tint, from_x=None):
    """Pieces drawn into a cell. `left` and `down`: where the foot lies, px from the cell's left and top."""
    page = View(box[2] - box[0], box[3] - box[1], scale, left, down, *view)
    for piece in pieces:
        triangles, material = piece.bough.I, piece.bough.M
        if from_x is not None:
            keep = piece.P[triangles].mean(1)[:, 0] > from_x
            triangles, material = triangles[keep], material[keep]
        for kind in (BARK, TWIG):
            chosen = material == kind
            if chosen.any():
                tint = np.full(3, piece.light, np.float32) * (np.asarray(dead_tint, np.float32) if piece.dead else 1)
                if piece.pale and kind == BARK:
                    lighter, reach = piece.pale
                    foot = np.clip(1 - piece.P[triangles[chosen]].mean(1)[:, :1] / reach, 0, 1)
                    tint = tint * (1 + (np.asarray(lighter, np.float32) - 1) * foot)
                page.draw(piece.P, piece.N, piece.bough.UV, triangles[chosen], textures[kind], tint)
    return page.finish()


# ---------------------------------------------------------------------------------------------------------------------
# Sheets. A cell: its box on the 2048 px sheet, where the bough's foot lies in it (px from its left and top), px a metre.

SHEET = 2048
MARGIN = 6
FIR_CELLS = {
    'PlanA': ((0, 0, 1024, 440), 8, 220, 325), 'PlanB': ((1024, 0, 2048, 440), 8, 212, 312),
    'SideA': ((0, 440, 1024, 700), 8, 48, 325), 'SideB': ((1024, 440, 2048, 700), 8, 44, 312),
    'PlanC': ((0, 700, 1024, 1140), 8, 220, 325), 'PlanD': ((1024, 700, 2048, 1140), 8, 220, 430),
    'SideC': ((0, 1140, 1024, 1400), 8, 48, 325), 'SideD': ((1024, 1140, 2048, 1400), 8, 50, 430),
    'EndA': ((0, 1400, 512, 1724), 256, 60, 330), 'EndB': ((512, 1400, 1024, 1724), 256, 60, 330),
    'FrondE': ((1024, 1400, 1536, 1724), 8, 162, 350), 'FrondF': ((1536, 1400, 2048, 1724), 8, 162, 350),
    'DeadA': ((0, 1724, 1024, 2048), 8, 162, 440), 'DeadB': ((1024, 1724, 1536, 2048), 8, 162, 440), 'DeadC': ((1536, 1724, 2048, 2048), 8, 162, 440)}
PINE_CELLS = {
    'PlanA': ((0, 0, 1024, 820), 8, 400, 385), 'PlanB': ((1024, 0, 2048, 820), 8, 390, 385),
    'SideA': ((0, 820, 1024, 1260), 8, 260, 385), 'SideB': ((1024, 820, 2048, 1260), 8, 280, 385),
    'EndA': ((0, 1260, 800, 1700), 410, 260, 372), 'EndB': ((800, 1260, 1600, 1700), 380, 280, 372),
    'FrondE': ((1600, 1260, 2048, 1700), 8, 220, 400),
    'PlanC': ((0, 1700, 700, 2048), 8, 180, 400), 'SideC': ((700, 1700, 1400, 2048), 8, 174, 400),
    'Young': ((1400, 1700, 2048, 2048), 8, 174, 400)}


def shrink(plane, size):
    return np.asarray(Image.fromarray(plane.astype(np.float32), 'F').resize(size, Image.BOX))


def padded(rgb, alpha, normal):
    """Clear pixels take the colour and normal of the needles nearest them, so the small mips never fringe."""
    planes = np.dstack([rgb, normal]) * alpha[..., None]
    weight, levels = alpha.copy(), []
    while min(weight.shape) > 3:
        levels.append((planes, weight))
        height, width = weight.shape[0] // 2 * 2, weight.shape[1] // 2 * 2
        size = (width // 2, height // 2)
        planes = np.dstack([shrink(planes[:height, :width, k], size) for k in range(6)])
        weight = shrink(weight[:height, :width], size)
    out = np.broadcast_to(planes.sum((0, 1)) / max(weight.sum(), 1e-6), planes.shape).copy()
    for planes, weight in levels[::-1]:
        size = (weight.shape[1], weight.shape[0])
        larger = np.dstack([np.asarray(Image.fromarray(out[..., k].astype(np.float32), 'F').resize(size, Image.BILINEAR)) for k in range(6)])
        known = np.clip(weight * 4, 0, 1)[..., None]
        out = larger * (1 - known) + planes / np.maximum(weight, 1e-5)[..., None] * known
    solid = (alpha > 0.02)[..., None]
    normal = np.where(solid, normal, out[..., 3:])
    return np.where(solid, rgb, out[..., :3]), normal / np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-4)


def crisped(rgb, alpha, amount=0.75, reach=2):
    """
    Each needle set off from the gaps beside it, the sheet as light as before. Needles are hardly wider than a pixel here, so
    the averaging leaves them nearly as dark as what lies between them, and from a few metres the sprays read as the lobes of
    a fern. Wood stays as it is.
    """
    def around(plane):
        for axis in (0, 1):
            plane = sum(np.roll(plane, step, axis) for step in range(-reach, reach + 1)) / (2 * reach + 1)
        return plane

    drawn = (alpha > 0.02).astype(np.float32)
    light = rgb @ np.array([0.3, 0.6, 0.1], np.float32)
    over = light / np.maximum(around(light * drawn) / np.maximum(around(drawn), 1e-3), 1e-4) - 1
    needles = (rgb[..., 1] >= rgb[..., 0]) & (drawn > 0)
    out = rgb * np.where(needles, np.clip(1 + amount * over, 0.45, 1.9), 1)[..., None]
    shown = needles & (alpha > 0.42)
    if not shown.any():
        return rgb
    return np.where(needles[..., None], out * (rgb[shown].mean() / out[shown].mean()), rgb)


def textures_of(name, bark_tint, twig_tint):
    """A scan's bark and twig textures, tinted: [BARK], [TWIG]."""
    folder = os.path.join(SCANS, name, 'textures')

    def find(*words):
        return os.path.join(folder, next(entry for entry in sorted(os.listdir(folder), reverse=True) if all(word in entry for word in words)))

    fir = name.startswith('fir')
    result = [Texture(find('branches_diff' if fir else 'bark_diff')), Texture(find('twigs_diff' if fir else 'twig_diff'), find('twigs_alpha' if fir else 'twig_alpha'))]
    for texture, tint in zip(result, (bark_tint, twig_tint)):
        texture.rgb = np.clip(texture.rgb * np.asarray(tint, np.float32), 0, 1)
    return result


def write_sheet(name, cells, drawings, textures, dead_tint):
    colour = np.zeros((SHEET, SHEET, 4), np.float32)
    normals = np.zeros((SHEET, SHEET, 3), np.float32)
    for cell, (pieces, view, from_x) in drawings.items():
        box, left, down, scale = cells[cell]
        rgb, alpha, normal = draw_pieces(pieces, textures, box, scale, left, down, view, dead_tint, from_x)
        # Needles thinner than a pixel keep a pixel's worth of cover; nothing touches the cell's edge.
        alpha = np.clip(alpha * 1.3, 0, 1)
        edge = np.zeros_like(alpha)
        edge[MARGIN:-MARGIN, MARGIN:-MARGIN] = 1
        cut = (alpha * (1 - edge) > 0.4).sum()
        alpha *= edge
        rgb = crisped(rgb, alpha)
        solid = alpha > 0.42
        mean = rgb[solid].mean(0) * 255
        rgb, normal = padded(rgb, alpha, normal)
        x0, y0, x1, y1 = box
        colour[y0:y1, x0:x1] = np.dstack([rgb, alpha])
        normals[y0:y1, x0:x1] = normal
        print(f'{name} {cell}: {solid.mean() * 100:.0f}% covered, {cut} px cut off, average sRGB {mean[0]:.0f},{mean[1]:.0f},{mean[2]:.0f}', flush=True)
    os.makedirs(OUT, exist_ok=True)
    Image.fromarray(np.round(np.clip(colour, 0, 1) * 255).astype(np.uint8), 'RGBA').save(os.path.join(OUT, f'Bough_{name}.png'))
    # DirectX green: down the page.
    packed = np.clip(normals * np.array([1, -1, 1]) * 0.5 + 0.5, 0, 1)
    half = (SHEET // 2, SHEET // 2)
    packed = np.dstack([shrink(packed[..., k], half) for k in range(3)])
    Image.fromarray(np.round(packed * 255).astype(np.uint8), 'RGB').save(os.path.join(OUT, f'Bough_{name}_N.png'))


def fir_sheet():
    trees = [boughs_of(parts, 0.3) for parts in read_model('fir_sapling_medium').values()]
    fronds = foliage(trees, [(0, 14, .45), (0, 22, .45), (0, 24, .42), (0, 16, .42), (0, 6, .45), (0, 34, .75), (0, 40, .35), (0, 48, .25), (0, 62, .2), (0, 72, .02)])
    a = fir_bough(1, fronds, 2.92, 0.95)
    b = fir_bough(2, fronds, 2.92, 0.86, thin=0.06, hang=1.15)
    c = fir_bough(5, fronds, 2.92, 0.84, thin=0.3, dead=0.35)
    d = fir_bough(9, fronds, 1.9, 0.5, hang=0.5, spacing=0.11)
    bare = [frond.bare() for frond in (trees[0][14], trees[0][24], trees[0][12], trees[1][4])]
    lone = [[Piece(bough, (0, 0, 0), 0, 0, 0, scale, 0.8, 0, False, True)] for bough, scale in ((bare[0], 1.0), (bare[1], 0.52), (bare[3], 0.6))]
    drawings = {
        'PlanA': (a, PLAN, None), 'SideA': (a, SIDE, None), 'EndA': (a, END, 1.1), 'PlanB': (b, PLAN, None), 'SideB': (b, SIDE, None), 'EndB': (b, END, 1.1),
        'PlanC': (c, PLAN, None), 'SideC': (c, SIDE, None), 'PlanD': (d, PLAN, None), 'SideD': (d, SIDE, None),
        'FrondE': (fir_bough(21, fronds, 1.28, 0.42, hang=0.6, spacing=0.12), PLAN, None), 'FrondF': (fir_bough(22, fronds, 1.28, 0.44, hang=0.6, spacing=0.14), PLAN, None),
        'DeadA': (lone[0], PLAN, None), 'DeadB': (lone[1], PLAN, None), 'DeadC': (lone[2], PLAN, None)}
    write_sheet('Fir', FIR_CELLS, drawings, textures_of('fir_sapling_medium', (1.0, 1.0, 1.0), (0.97, 1.035, 1.05)), (1.05, 0.95, 0.9))


def pine_sheet():
    trees = [boughs_of(parts, 0.3) for parts in read_model('pine_sapling_medium').values()]
    fronds = foliage(trees, [(0, 16, .38), (0, 10, .3), (0, 16, .7), (0, 34, .4), (1, 20, .35), (1, 28, .35), (0, 32, .55), (1, 18, .55), (0, 40, .35)])
    a = pine_pad(1, fronds, 2.1, 21, 1.0, 0.42, 0.85)
    b = pine_pad(4, fronds, 2.1, 17, 1.0, 0.5, 0.82)
    c = pine_pad(6, fronds, 1.45, 9, 0.8, 0.35, 0.45)
    drawings = {
        'PlanA': (a, PLAN, None), 'SideA': (a, SIDE, None), 'EndA': (a, END, 0.5), 'PlanB': (b, PLAN, None), 'SideB': (b, SIDE, None), 'EndB': (b, END, 0.5),
        'PlanC': (c, PLAN, None), 'SideC': (c, SIDE, None), 'FrondE': ([Piece(fronds[0], (0, 0, 0), 0, 0, 0, 1.0 / fronds[0].length, 1.0)], PLAN, None)}
    write_sheet('Pine', PINE_CELLS, drawings, textures_of('pine_sapling_medium', (1.0, 0.92, 0.85), (1.0, 1.12, 1.16)), (1.0, 0.95, 0.9))
    young_pine()


def young_pine():
    """
    A head-high pine's own branch, drawn into the Pine sheet's Young cell: shoots brushed with needles as long as a finger
    all the way round. The scan's are worn down to a leaf's outline by the time they fill a picture this small.
    """
    (x0, y0, x1, y1), left, down, scale = PINE_CELLS['Young']
    fine = 4
    random = np.random.default_rng(47)
    size = ((x1 - x0) * fine, (y1 - y0) * fine)
    pages = [Image.new('RGB', size), Image.new('RGB', size, (128, 128, 255)), Image.new('L', size)]
    pens = [ImageDraw.Draw(page) for page in pages]

    def stroke(points, width, colour, tilt):
        shades = [tuple(int(min(max(value, 0), 255)) for value in colour), (int(128 + 100 * tilt[0]), int(128 + 100 * tilt[1]), 215), 255]
        for pen, shade in zip(pens, shades):
            pen.line([(point[0] * fine, point[1] * fine) for point in points], fill=shade, width=max(int(round(width * fine)), 1), joint='curve')

    # A shoot: where it starts, its heading, its length and its thickness at the foot (px).
    shoots = []

    def shoot(at, heading, length, thick, bend):
        steps = 24
        line = [np.array(at, float)]
        for step in range(steps):
            turn = heading + bend * (step / steps) + 0.05 * math.sin(step * 0.8 + heading * 9)
            line.append(line[-1] + np.array([math.cos(turn), math.sin(turn)]) * (length / steps))
        shoots.append((np.array(line), length, thick))
        return shoots[-1]

    main = shoot((left - 4, down), 0.0, 575, 11, -0.05)
    for place, sides in ((0.34, ((-1, 0.62, 205), (1, 0.7, 180))), (0.62, ((-1, 0.58, 165), (1, 0.52, 178), (1, 1.0, 92)))):
        for side, angle, length in sides:
            node = main[0][int(place * 24)]
            shoot(node, side * angle, length * random.uniform(0.92, 1.08), 6.5, -side * 0.3)

    def needles(line, length, layer):
        steps = np.linalg.norm(np.diff(line, axis=0), axis=1)
        reach = np.concatenate([[0], np.cumsum(steps)])
        bare = 0.17 * length if length > 400 else 0.06 * length
        for along in np.arange(bare, length, (2.6, 1.9, 4.2)[layer]):
            at = np.array([np.interp(along, reach, line[:, k]) for k in (0, 1)])
            ahead = np.array([np.interp(min(along + 6, length), reach, line[:, k]) for k in (0, 1)]) - np.array([np.interp(max(along - 6, 0), reach, line[:, k]) for k in (0, 1)])
            heading = math.atan2(ahead[1], ahead[0])
            tip = along / length
            side = random.choice([-1, 1])
            # Standing out from the shoot, closing over its bud; those towards the eye look short.
            lean = random.uniform(0.55, 1.05) * (1 - 0.55 * max(tip - 0.8, 0) / 0.2)
            size = random.uniform(27, 38) * (0.8 + 0.2 * min(tip * 4, 1)) * (random.uniform(0.35, 0.75) if layer == 2 else 1)
            heading += side * lean * (random.uniform(0.2, 1.0) if layer == 2 else 1)
            middle = at + np.array([math.cos(heading), math.sin(heading)]) * size * 0.55
            heading -= side * 0.16
            end = middle + np.array([math.cos(heading), math.sin(heading)]) * size * 0.45
            light = (random.uniform(0.5, 0.72), random.uniform(0.78, 1.08), random.uniform(0.95, 1.22))[layer]
            hue = random.uniform(-1, 1)
            colour = np.array([97 + 8 * hue, 107, 66 - 7 * hue]) * light
            stroke((at, middle, end), 2.0, colour, (random.uniform(-0.5, 0.5), random.uniform(-0.5, 0.5)))

    for line, length, thick in shoots:
        needles(line, length, 0)
    for line, length, thick in shoots[::-1]:
        for step in range(len(line) - 1):
            width = thick * (1 - 0.72 * step / len(line))
            normal = np.array([-(line[step + 1] - line[step])[1], (line[step + 1] - line[step])[0]])
            normal /= max(np.linalg.norm(normal), 1e-6)
            grain = random.uniform(0.9, 1.1)
            for offset, light in ((-0.3, 1.12), (0.3, 0.74), (0.0, 1.0)):
                shift = normal * offset * width
                stroke((line[step] + shift, line[step + 1] + shift), width * (0.42 if offset else 0.5), np.array([112, 82, 64]) * light * grain, normal * offset * 1.8)
    for layer in (1, 2):
        for line, length, thick in shoots[::-1]:
            needles(line, length, layer)

    small = (x1 - x0, y1 - y0)
    planes = [np.asarray(page, np.float32) / 255 for page in pages]
    alpha = shrink(planes[2], small)
    weight = np.maximum(alpha, 1e-4)[..., None]
    rgb = np.dstack([shrink(planes[0][..., k] * planes[2], small) for k in range(3)]) / weight
    normal = np.dstack([shrink((planes[1][..., k] * 2 - 1) * planes[2], small) for k in range(3)]) / weight
    alpha = np.clip(alpha * 1.25, 0, 1)
    alpha[:MARGIN], alpha[-MARGIN:], alpha[:, :MARGIN], alpha[:, -MARGIN:] = 0, 0, 0, 0
    rgb, normal = padded(rgb, alpha, normal)
    path = os.path.join(OUT, 'Bough_Pine.png')
    sheet = Image.open(path).convert('RGBA')
    sheet.paste(Image.fromarray(np.round(np.clip(np.dstack([rgb, alpha]), 0, 1) * 255).astype(np.uint8), 'RGBA'), (x0, y0))
    sheet.save(path)
    path = os.path.join(OUT, 'Bough_Pine_N.png')
    sheet = Image.open(path).convert('RGB')
    half = (small[0] // 2, small[1] // 2)
    # The page's down is the picture's own: DirectX green already.
    sheet.paste(Image.fromarray(np.round(np.dstack([shrink(np.clip(normal[..., k] * 0.5 + 0.5, 0, 1), half) for k in range(3)]) * 255).astype(np.uint8), 'RGB'), (x0 // 2, y0 // 2))
    sheet.save(path)
    print(f'Pine Young: {(alpha > 0.42).mean() * 100:.0f}% covered, average sRGB {np.round(rgb[alpha > 0.42].mean(0) * 255)}', flush=True)


# ---------------------------------------------------------------------------------------------------------------------
# A dead stem's wood.

WOOD = 1024


def tiled_noise(random, across, down, octaves=1):
    """Smooth noise of 0 to 1 that repeats at the wood's edges, `across` by `down` lumps of it in the first octave."""
    total, weight = np.zeros((WOOD, WOOD), np.float32), 0.0
    for octave in range(octaves):
        nx, ny = across << octave, down << octave
        lattice = random.random((ny, nx)).astype(np.float32)
        x, y = np.arange(WOOD) * nx / WOOD, np.arange(WOOD) * ny / WOOD
        x0, y0 = x.astype(int), y.astype(int)
        fx, fy = x - x0, y - y0
        fx, fy = fx * fx * (3 - 2 * fx), (fy * fy * (3 - 2 * fy))[:, None]
        rows = lattice[:, x0 % nx] * (1 - fx) + lattice[:, (x0 + 1) % nx] * fx
        total += 0.5 ** octave * (rows[y0 % ny] * (1 - fy) + rows[(y0 + 1) % ny] * fy)
        weight += 0.5 ** octave
    return total / weight


def smooth(low, high, value):
    value = np.clip((value - low) / (high - low), 0, 1)
    return value * value * (3 - 2 * value)


def blurred(plane, down, across):
    """The plane softened by a bell this many pixels wide each way, over the edges."""
    fy, fx = np.fft.fftfreq(WOOD)[:, None], np.fft.rfftfreq(WOOD)[None]
    bell = np.exp(-2 * np.pi ** 2 * ((fy * down) ** 2 + (fx * across) ** 2))
    return np.fft.irfft2(np.fft.rfft2(plane) * bell, s=plane.shape).astype(np.float32)


def snag_wood():
    random = np.random.default_rng(71)
    y, x = np.mgrid[0:WOOD, 0:WOOD].astype(np.float32)
    # The fibres waver as they climb, and everything that follows them with them.
    waver = 26 * (tiled_noise(random, 3, 2, 2) - 0.5) + 7 * (tiled_noise(random, 9, 5) - 0.5)

    scan = Image.open(os.path.join(SCANS, '..', 'ambientCG', 'Planks023A', 'Planks023A_2K-JPG_Color.jpg')).convert('L')
    fibres = np.rot90(np.asarray(scan.resize((WOOD, WOOD), Image.LANCZOS), np.float32) / 255)
    fibres = fibres[y.astype(int), (x + waver).astype(int) % WOOD]
    # The fibres alone: a board's own tone would show as a block.
    fibres = fibres - blurred(fibres, 24, 5)
    fibres = np.clip(fibres / (3 * fibres.std()), -1, 1)

    # Checks: lens-shaped splits along the fibres, a few long and open, many short and fine.
    checks = np.zeros((WOOD, WOOD), np.float32)
    for index in range(150):
        long = index < 24
        middle, top = random.random() * WOOD, random.random() * WOOD
        length = random.uniform(230, 620) if long else random.uniform(40, 190)
        width = random.uniform(3.2, 6.5) if long else random.uniform(1.2, 2.4)
        along = ((y - top) % WOOD) / length
        off = np.abs((x + waver + length / 110 * np.sin(along * 7 + index) - middle + WOOD / 2) % WOOD - WOOD / 2)
        open_to = width * np.sqrt(np.clip(4 * along * (1 - along), 0, 1)) * (along < 1)
        checks = np.maximum(checks, (1 if long else 0.7) * np.clip(open_to - off + 0.5, 0, 1))

    # Strips of bark, longer than they are wide, their edges broken off ragged.
    ragged = 0.8 * tiled_noise(random, 5, 2, 2) + 0.14 * tiled_noise(random, 22, 12, 2) + 0.06 * tiled_noise(random, 80, 50)
    bark = smooth(0.0, 0.018, ragged - np.quantile(ragged, 0.77))
    lifted = smooth(-0.05, 0.0, ragged - np.quantile(ragged, 0.77)) * (1 - bark)

    streaks = blurred(tiled_noise(random, 40, 4, 2), 1, 1)
    weather = tiled_noise(random, 6, 3, 3)
    grey, brown, silver = (np.array(tone, np.float32) / 255 for tone in ((139, 124, 107), (103, 85, 68), (176, 164, 148)))
    wood = grey + (brown - grey) * smooth(0.5, 0.74, streaks)[..., None] + (silver - grey) * (0.75 * smooth(0.52, 0.8, weather))[..., None]
    wood = wood * (1 + 0.24 * fibres)[..., None]
    # Fresher wood along a strip's edge, where the bark came off last, and the dusk under it.
    wood = wood + (np.array((158, 122, 84), np.float32) / 255 - wood) * (0.45 * lifted)[..., None]
    wood = wood * (1 - 0.5 * smooth(0.6, 1.0, lifted))[..., None]
    wood = wood + (np.array((46, 37, 30), np.float32) / 255 - wood) * checks[..., None]

    plates = np.asarray(Image.open(os.path.join(OUT, 'Bark_Fir.png')).convert('L'), np.float32) / 255
    # The bark's picture is 0.8 m square: twice up the stem's 1.6 m.
    plates = np.vstack([plates[::2], plates[::2]])
    plates = plates / plates.mean()
    crust = np.array((96, 78, 63), np.float32) / 255 * np.clip(plates, 0.35, 1.6)[..., None]
    colour = wood * (1 - bark[..., None]) + crust * bark[..., None]

    height = 0.22 * fibres + 1.6 * (weather - 0.5) - 5.5 * checks + bark * (7 + 3.2 * (plates - 1))
    across = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 0.5
    # Twice as many centimetres to a pixel up the stem as round it.
    down = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * 0.25
    normal = np.dstack([-across, -down, np.ones_like(height)])
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    Image.fromarray(np.round(np.clip(colour, 0, 1) * 255).astype(np.uint8), 'RGB').save(os.path.join(OUT, 'Bark_Snag.png'))
    Image.fromarray(np.round((normal * 0.5 + 0.5) * 255).astype(np.uint8), 'RGB').save(os.path.join(OUT, 'Bark_Snag_N.png'))
    print(f'Snag: {bark.mean() * 100:.0f}% bark, {checks.mean() * 100:.1f}% checks, average sRGB {np.round(colour.mean((0, 1)) * 255)}', flush=True)


if __name__ == '__main__':
    # Young draws its one cell again in the Pine sheet that is there.
    chosen = sys.argv[1:] or ['Fir', 'Pine', 'Snag']
    for name, make in (('Fir', fir_sheet), ('Pine', pine_sheet), ('Young', young_pine), ('Snag', snag_wood)):
        if name in chosen:
            make()
