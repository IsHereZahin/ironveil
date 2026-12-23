"""Packs the rooms' furniture, scanned and our own, on to two shared sheets: `home` (houses) and `work` (shop, barn, sheds).

    python -E -P Tools/BuildFurniture.py [home|work ...] [--preview <folder>]

Writes Local/Sources/Made/furniture/<sheet>.bin (every piece's triangles, in centimetres, standing on its origin with
its front to -Y) with <sheet>_color.png (colour, roughness in the alpha) and <sheet>_normal.png, which
IronveilMapFurniture.cpp imports. The scans are Poly Haven's (CC0, Local/Sources/fetch_models.py); makers' names on them are
painted out. The bedding, rugs, books, sacks, pictures, shelving and stoves are modelled and painted here; the pictures
are painted from the game's own views (Local/Sources/Slice/pictures) where there are any, else from nothing.
One sheet each, so that a whole room can be drawn as one mesh in one material.
"""
import json
import math
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
HAVEN = os.path.join(ROOT, 'Local', 'Sources', 'CC0', 'PolyHaven')
ACG = os.path.join(ROOT, 'Local', 'Sources', 'CC0', 'ambientCG')
VIEWS = os.path.join(ROOT, 'Local', 'Sources', 'Slice', 'pictures')
OUT = os.path.join(ROOT, 'Local', 'Sources', 'Made', 'furniture')
SHEET = 2048
PAD = 4
RNG = np.random.default_rng(71)


# ---------------------------------------------------------------------------------------------------------------------
# The sheet.

def noise(size, period, octaves=4, gain=0.5, stretch=(1, 1)):
    """Tiling value noise, 0 to 1."""
    out, total, amp = np.zeros((size, size)), 0.0, 1.0
    for octave in range(octaves):
        n = period * 2 ** octave
        ny, nx = max(1, int(n * stretch[1])), max(1, int(n * stretch[0]))
        grid = RNG.random((ny, nx))
        y, x = np.linspace(0, ny, size, False), np.linspace(0, nx, size, False)
        y0, x0 = y.astype(int), x.astype(int)
        fy, fx = y - y0, x - x0
        fy, fx = (fy * fy * (3 - 2 * fy))[:, None], (fx * fx * (3 - 2 * fx))[None]
        a, b = grid[y0 % ny][:, x0 % nx], grid[y0 % ny][:, (x0 + 1) % nx]
        c, d = grid[(y0 + 1) % ny][:, x0 % nx], grid[(y0 + 1) % ny][:, (x0 + 1) % nx]
        out += amp * ((a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy)
        total += amp
        amp *= gain
    return out / total


def relief(height, strength):
    """A normal map (0 to 1, green down the sheet) from a height field."""
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * strength
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * strength
    n = np.stack([-dx, -dy, np.ones_like(height)], -1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return n * 0.5 + 0.5


def picture(path, size, mode='RGB'):
    return np.asarray(Image.open(path).convert(mode).resize((size, size), Image.LANCZOS), float) / 255.0


class Sheet:
    def __init__(self):
        self.color = np.zeros((SHEET, SHEET, 3))
        self.rough = np.ones((SHEET, SHEET)) * 0.8
        self.normal = np.zeros((SHEET, SHEET, 3)) + [0.5, 0.5, 1.0]
        self.free = [(0, 0, SHEET)]
        self.tiles = {}

    def place(self, name, size, color, rough, normal):
        """A square of the sheet for `name`; its picture inset so that neighbours never bleed in."""
        self.free.sort(key=lambda f: (f[2], f[1], f[0]))
        spot = next((f for f in self.free if f[2] >= size), None)
        if spot is None:
            raise ValueError('no room on the sheet for ' + name)
        self.free.remove(spot)
        x, y, s = spot
        while s > size:
            s //= 2
            self.free += [(x + s, y, s), (x, y + s, s), (x + s, y + s, s)]
        inner = size - 2 * PAD
        wide = ((PAD, PAD), (PAD, PAD), (0, 0))
        self.color[y:y + size, x:x + size] = np.pad(resized(color, inner), wide, 'edge')
        self.normal[y:y + size, x:x + size] = np.pad(resized(normal, inner), wide, 'edge')
        self.rough[y:y + size, x:x + size] = np.pad(resized(np.broadcast_to(rough, color.shape[:2])[..., None], inner), wide, 'edge')[..., 0]
        self.tiles[name] = (x, y, size)

    def uv(self, name, uv):
        x, y, size = self.tiles[name]
        return (np.array([x + PAD, y + PAD]) + np.clip(uv, 0, 1) * (size - 2 * PAD)) / SHEET

    def save(self, name):
        rgb = np.clip(self.color, 0, 1)
        rgba = np.dstack([rgb, np.clip(self.rough, 0.05, 1)])
        Image.fromarray((rgba * 255 + 0.5).astype(np.uint8), 'RGBA').save(os.path.join(OUT, name + '_color.png'))
        Image.fromarray((np.clip(self.normal, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGB').save(os.path.join(OUT, name + '_normal.png'))


def resized(values, size):
    if values.shape[0] == size and values.shape[1] == size:
        return values
    bands = [np.asarray(Image.fromarray(values[..., k].astype(np.float32), 'F').resize((size, size), Image.LANCZOS)) for k in range(values.shape[2])]
    return np.stack(bands, -1).astype(float)


def grade(color, tint=(1, 1, 1), gray=0.0, gain=1.0):
    """Turned toward the rooms' muted palette: part of its colour taken out, then tinted (as seen, sRGB)."""
    light = (color * [0.3, 0.59, 0.11]).sum(-1, keepdims=True)
    return np.clip((color * (1 - gray) + light * gray) * np.asarray(tint) * gain, 0, 1)


# ---------------------------------------------------------------------------------------------------------------------
# Triangles.

class Piece:
    """Triangle corners with their normals and places on the sheet."""

    def __init__(self, sheet):
        self.sheet, self.p, self.n, self.t = sheet, [], [], []

    def add(self, points, normals, uvs):
        self.p.append(np.asarray(points, float).reshape(-1, 3, 3))
        self.n.append(np.asarray(normals, float).reshape(-1, 3, 3))
        self.t.append(np.asarray(uvs, float).reshape(-1, 3, 2))
        return self

    def join(self, other, at=(0, 0, 0), yaw=0.0, scale=1.0, tip=0.0):
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        turn = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
        if tip:
            a, b = math.cos(math.radians(tip)), math.sin(math.radians(tip))
            turn = turn @ np.array([[1, 0, 0], [0, a, -b], [0, b, a]])
        for p, n, t in zip(other.p, other.n, other.t):
            self.add(p * scale @ turn.T + np.asarray(at, float), n @ turn.T, t)
        return self

    def arrays(self):
        return np.concatenate(self.p), np.concatenate(self.n), np.concatenate(self.t)

    # -- solids of our own; `tile` names the surface, `cm` how much of the thing its picture covers.

    def quad(self, a, b, c, d, tile, uv=((0, 0), (1, 0), (1, 1), (0, 1)), out=None):
        a, b, c, d = (np.asarray(v, float) for v in (a, b, c, d))
        n = np.cross(b - a, c - a)
        n = n / max(np.linalg.norm(n), 1e-9)
        if out is not None:
            n = n if n @ np.asarray(out, float) > 0 else -n
        uv = np.asarray(uv, float)
        if out is not None and out[1] < 0:
            # Seen from the front the engine's X runs from right to left, so print set out along it would read mirrored.
            uv = uv[[1, 0, 3, 2]]
        t = self.sheet.uv(tile, uv)
        return self.add([[a, b, c], [a, c, d]], np.broadcast_to(n, (2, 3, 3)), [[t[0], t[1], t[2]], [t[0], t[2], t[3]]])

    def box(self, center, size, tile, cm=100.0, bevel=0.6, along=None, yaw=0.0, tip=0.0, pitch=0.0):
        """A box with its edges cut back; the picture's U runs along its longest side unless told otherwise."""
        half = np.asarray(size, float) / 2
        b = min(bevel, half.min() * 0.45)
        along = int(np.argmax(half)) if along is None else along
        start = RNG.random(2)
        part = Piece(self.sheet)
        signs = np.array([[x, y, z] for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)], float)

        def mapped(points, axis):
            u = along if along != axis else (axis + 1) % 3
            v = 3 - axis - u
            span = np.array([2 * half[u], 2 * half[v]]) / cm
            offset = start * np.maximum(0, 1 - span)
            uv = np.stack([points[..., u] + half[u], half[v] - points[..., v]], -1) / cm
            return self.sheet.uv(tile, offset + uv / np.maximum(span, 1))

        inset = {}
        for axis in range(3):
            for sign in (-1, 1):
                others = [k for k in range(3) if k != axis]
                corners = []
                for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                    p = np.zeros(3)
                    p[axis] = sign * half[axis]
                    p[others[0]] = x * (half[others[0]] - b)
                    p[others[1]] = y * (half[others[1]] - b)
                    corners.append(p)
                    key = np.zeros(3)
                    key[axis], key[others[0]], key[others[1]] = sign, x, y
                    inset[(axis,) + tuple(key.astype(int))] = p
                n = np.zeros(3)
                n[axis] = sign
                q = np.array(corners)
                t = mapped(q, axis)
                part.add([q[[0, 1, 2]], q[[0, 2, 3]]], np.broadcast_to(n, (2, 3, 3)), [t[[0, 1, 2]], t[[0, 2, 3]]])
        if b > 0.05:
            for axis in range(3):
                i, j = [k for k in range(3) if k != axis]
                for a in (-1, 1):
                    for c in (-1, 1):
                        ends = []
                        for e in (-1, 1):
                            key = [0, 0, 0]
                            key[axis], key[i], key[j] = e, a, c
                            ends.append((inset[(i,) + tuple(key)], inset[(j,) + tuple(key)]))
                        q = np.array([ends[0][0], ends[1][0], ends[1][1], ends[0][1]])
                        ni, nj = np.zeros(3), np.zeros(3)
                        ni[i], nj[j] = a, c
                        n = np.array([ni, ni, nj, nj])
                        t = mapped(q, i)
                        part.add([q[[0, 1, 2]], q[[0, 2, 3]]], [n[[0, 1, 2]], n[[0, 2, 3]]], [t[[0, 1, 2]], t[[0, 2, 3]]])
            for s in signs.astype(int):
                q = np.array([inset[(k,) + tuple(s)] for k in range(3)])
                part.add([q], [np.diag(s)], [mapped(q, 0)])
        if pitch:
            c, s = math.cos(math.radians(pitch)), math.sin(math.radians(pitch))
            m = np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
            part.p = [p @ m.T for p in part.p]
            part.n = [n @ m.T for n in part.n]
        return self.join(part, center, yaw, 1.0, tip)

    def turned(self, foot, profile, tile, sides=12, cm=60.0, axis=(0, 0, 1), cap=True):
        """A turned solid: profile of (radius, height) from its foot up `axis`; steps sharper than 40 degrees stay hard."""
        axis = np.asarray(axis, float) / np.linalg.norm(axis)
        side = np.cross(axis, [0, 1, 0] if abs(axis[1]) < 0.9 else [1, 0, 0])
        side /= np.linalg.norm(side)
        up = np.cross(axis, side)
        foot = np.asarray(foot, float)
        angle = np.linspace(0, 2 * math.pi, sides + 1)
        ring = np.cos(angle)[:, None] * side + np.sin(angle)[:, None] * up
        start = RNG.random(2) * 0.3
        run = 0.0
        for (r0, z0), (r1, z1) in zip(profile[:-1], profile[1:]):
            slope = np.array([z1 - z0, r0 - r1])
            length = max(np.linalg.norm(slope), 1e-6)
            n = ring * slope[0] / length + axis * slope[1] / length
            a, b = foot + ring * r0 + axis * z0, foot + ring * r1 + axis * z1
            u = np.minimum(start[0] + angle / (2 * math.pi) * min(1 - start[0], 2 * math.pi * max(r0, r1) / cm), 1)
            v0, v1 = (start[1] + run / cm) % 1.0, 0.0
            v1 = min(v0 + length / cm, 1.0)
            run += length
            ta = self.sheet.uv(tile, np.stack([u, np.full_like(u, v0)], -1))
            tb = self.sheet.uv(tile, np.stack([u, np.full_like(u, v1)], -1))
            for k in range(sides):
                self.add([[a[k], b[k], b[k + 1]], [a[k], b[k + 1], a[k + 1]]], [[n[k], n[k], n[k + 1]], [n[k], n[k + 1], n[k + 1]]],
                         [[ta[k], tb[k], tb[k + 1]], [ta[k], tb[k + 1], ta[k + 1]]])
        if cap:
            for (r, z), way in ((profile[0], -1), (profile[-1], 1)):
                if r > 0.3:
                    c = foot + axis * z
                    q = c + ring * r
                    t = self.sheet.uv(tile, start + 0.5 * np.stack([np.cos(angle), np.sin(angle)], -1) * min(1.0, r * 2 / cm) * 0.6 + 0.3)
                    tc = self.sheet.uv(tile, start + 0.3)
                    for k in range(sides):
                        self.add([[c, q[k], q[k + 1]]], np.broadcast_to(axis * way, (1, 3, 3)), [[tc, t[k], t[k + 1]]])
        return self

    def rod(self, a, b, radius, tile, sides=6):
        a, b = np.asarray(a, float), np.asarray(b, float)
        return self.turned(a, [(radius, 0), (radius, np.linalg.norm(b - a))], tile, sides, axis=b - a)

    def cloth(self, grid, tile, uv=None):
        """A smooth sheet through grid[row, column] of points, its normals the grid's own."""
        grid = np.asarray(grid, float)
        rows, cols = grid.shape[:2]
        du, dv = np.gradient(grid, axis=1), np.gradient(grid, axis=0)
        n = np.cross(du, dv)
        n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)
        if n[..., 2].sum() < 0:
            n = -n
        if uv is None:
            uv = np.stack(np.meshgrid(np.linspace(0, 1, cols), np.linspace(0, 1, rows)), -1)
        t = self.sheet.uv(tile, uv)
        a, b, c, d = (slice(None, -1), slice(None, -1)), (slice(None, -1), slice(1, None)), (slice(1, None), slice(1, None)), (slice(1, None), slice(None, -1))
        for tri in ((a, b, c), (a, c, d)):
            self.add(np.stack([grid[k] for k in tri], 2), np.stack([n[k] for k in tri], 2), np.stack([t[k] for k in tri], 2))
        return self


# ---------------------------------------------------------------------------------------------------------------------
# The scans.

def read_model(folder, skip=(), keep=None):
    """A glTF's opaque triangles as (points, normals, uvs) in centimetres, x to the right hand's side as its front (-Y) is faced."""
    base = os.path.join(HAVEN, folder)
    name = next(f for f in os.listdir(base) if f.endswith('.gltf'))
    with open(os.path.join(base, name), encoding='utf-8') as f:
        doc = json.load(f)
    with open(os.path.join(base, os.path.basename(doc['buffers'][0]['uri'])), 'rb') as f:
        data = f.read()

    def values(index):
        a = doc['accessors'][index]
        view = doc['bufferViews'][a['bufferView']]
        width = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]
        kind = {5126: '<f4', 5125: '<u4', 5123: '<u2', 5121: 'u1'}[a['componentType']]
        return np.frombuffer(data, kind, a['count'] * width, view.get('byteOffset', 0) + a.get('byteOffset', 0)).reshape(-1, width)

    def local(node):
        if 'matrix' in node:
            return np.array(node['matrix'], float).reshape(4, 4).T
        x, y, z, w = node.get('rotation', [0, 0, 0, 1])
        m = np.eye(4)
        m[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                              [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) @ np.diag(node.get('scale', [1, 1, 1]))
        m[:3, 3] = node.get('translation', [0, 0, 0])
        return m

    points, normals, uvs = [], [], []
    axes = np.array([[-1, 0, 0], [0, 0, -1], [0, 1, 0]], float)

    def visit(index, above):
        node = doc['nodes'][index]
        m = above @ local(node)
        if 'mesh' in node and not any(s in node.get('name', '') for s in skip):
            for part in doc['meshes'][node['mesh']]['primitives']:
                material = doc['materials'][part['material']]
                if material.get('alphaMode', 'OPAQUE') == 'BLEND' and ('glass' in material['name'] or 'flame' in material['name'] or 'bristles' in material['name']):
                    continue
                if any(s in material['name'] for s in skip):
                    continue
                order = values(part['indices']).ravel().astype(int)
                p = (values(part['attributes']['POSITION']).astype(float) @ m[:3, :3].T + m[:3, 3])[order].reshape(-1, 3, 3)
                n = (values(part['attributes']['NORMAL']).astype(float) @ np.linalg.inv(m[:3, :3]))[order].reshape(-1, 3, 3)
                t = values(part['attributes']['TEXCOORD_0']).astype(float)[order].reshape(-1, 3, 2)
                t = t - np.floor(t.mean(1, keepdims=True) - 1e-6) * ((t.max(1, keepdims=True) > 1.02) | (t.min(1, keepdims=True) < -0.02))
                points.append(p @ axes.T * 100)
                normals.append(n @ axes.T)
                uvs.append(t)
        for child in node.get('children', []):
            visit(child, m)

    for root in doc['scenes'][doc.get('scene', 0)]['nodes']:
        visit(root, np.eye(4))
    p, n, t = np.concatenate(points), np.concatenate(normals), np.concatenate(uvs)
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)
    if keep:
        chosen = keep(p)
        p, n, t = p[chosen], n[chosen], t[chosen]
    return p, n, t


def pieces_over(length):
    """Keeps only the connected parts longer than `length` cm (a bed's frame without its springs)."""
    def keep(p):
        flat = np.round(p.reshape(-1, 3), 2)
        _, ids = np.unique(flat, axis=0, return_inverse=True)
        ids = ids.ravel()
        parent = np.arange(ids.max() + 1)

        def find(a):
            while parent[a] != a:
                parent[a] = parent[parent[a]]
                a = parent[a]
            return a
        tri = ids.reshape(-1, 3)
        for a, b, c in tri:
            parent[find(b)] = find(a)
            parent[find(c)] = find(a)
        roots = np.array([find(a) for a in range(len(parent))])[tri[:, 0]]
        good = np.zeros(len(p), bool)
        for r in np.unique(roots):
            some = p[roots == r].reshape(-1, 3)
            good[roots == r] = (some.max(0) - some.min(0)).max() >= length
        return good
    return keep


def scan_maps(folder, size, tint=(1, 1, 1), gray=0.0, gain=1.0, erase=()):
    base = os.path.join(HAVEN, folder, 'textures')
    files = os.listdir(base)

    def find(*tags):
        return next((os.path.join(base, f) for f in sorted(files) if any('_' + t + '_1k' in f for t in tags) and 'canvas' not in f and 'artwork' not in f and 'bristles' not in f), None)
    full = 1024
    color = picture(find('diff'), full)
    for x0, y0, x1, y1, dx, dy in erase:
        a, b, c, d = (int(v * full) for v in (x0, y0, x1, y1))
        ox, oy = int(dx * full), int(dy * full)
        color[b:d, a:c] = color[b + oy:d + oy, a + ox:c + ox].copy()
    arm = find('arm')
    if arm:
        packed = picture(arm, full)
        shade, rough = packed[..., 0], packed[..., 1]
    else:
        shade, rough = np.ones((full, full)), picture(find('rough', 'roughness'), full)[..., 0]
    normal = picture(find('nor_gl'), full)
    normal[..., 1] = 1 - normal[..., 1]
    color = grade(color, tint, gray, gain) * (0.35 + 0.65 * shade[..., None]) ** 0.6
    return resized(color, size - 2 * PAD), resized(rough[..., None], size - 2 * PAD)[..., 0], resized(normal, size - 2 * PAD)


def scan(sheet, name, folder, size, target, yaw=0.0, skip=(), keep=None, center=True, scale=1.0, **look):
    if name not in sheet.tiles:
        sheet.place(name, size, *scan_maps(folder, size, **look))
    p, n, t = read_model(folder, skip, keep)
    piece = Piece(sheet).join(Piece(sheet).add(p, n, sheet.uv(name, t)), yaw=yaw)
    piece.p[0] *= scale
    if center:
        low, high = piece.p[0].reshape(-1, 3).min(0), piece.p[0].reshape(-1, 3).max(0)
        piece.p[0] -= [(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, low[2]]
    return piece, target


# ---------------------------------------------------------------------------------------------------------------------
# Our own surfaces.

def acg(name, kind, size):
    return picture(os.path.join(ACG, name, '%s_2K-JPG_%s.jpg' % (name, kind)), size)


def planks(size, tint, gray=0.55, part=(0, 0, 1, 1), name='Planks037A'):
    def cut(kind):
        im = Image.open(os.path.join(ACG, name, '%s_2K-JPG_%s.jpg' % (name, kind))).convert('RGB')
        w, h = im.size
        return np.asarray(im.crop((int(part[0] * w), int(part[1] * h), int(part[2] * w), int(part[3] * h))).resize((size, size), Image.LANCZOS), float) / 255
    color = cut('Color')
    color = color / color.mean() * 0.5
    return grade(color, tint, gray), cut('Roughness')[..., 0], cut('NormalDX')


def painted(size, paint, wood=(0.42, 0.33, 0.24), worn=0.1):
    """Old gloss on timber: brush marks, and the wood where hands and boots have worn it through."""
    grain = noise(size, 5, 5, 0.6, (1, 14))
    wear = noise(size, 5, 6, 0.6)
    cut = np.quantile(wear, 1 - worn)
    loss = np.clip((wear - cut) / 0.02, 0, 1)[..., None]
    ring = np.clip((wear - cut + 0.05) / 0.05, 0, 1)[..., None] * (1 - loss)
    tone = (0.93 + 0.1 * grain + 0.06 * (noise(size, 3, 3) - 0.5))[..., None]
    color = np.asarray(paint) * tone * (1 - 0.16 * ring)
    color = color * (1 - loss) + np.asarray(wood) * (0.7 + 0.6 * grain[..., None]) * loss
    return color, 0.55 + 0.3 * loss[..., 0], relief(grain * 0.15 - loss[..., 0] * 0.6, 1.2)


def metal(size, tone, rust=0.05, rough=0.5):
    spots = noise(size, 7, 6, 0.65)
    cut = np.quantile(spots, 1 - rust) if rust else 2.0
    loss = np.clip((spots - cut) / 0.03, 0, 1)[..., None]
    color = np.asarray(tone) * (0.86 + 0.28 * noise(size, 4, 5, 0.6))[..., None]
    color = color * (1 - loss) + np.array([0.3, 0.17, 0.1]) * (0.6 + 0.8 * noise(size, 18, 3))[..., None] * loss
    return color, rough + 0.35 * loss[..., 0] + 0.12 * (noise(size, 9, 3) - 0.5), relief(noise(size, 24, 3) * 0.25 + loss[..., 0] * 0.3, 1.0)


def weave(size, threads=64, depth=0.5):
    y, x = np.mgrid[0:size, 0:size] / size * threads * math.pi
    over = np.sin(x) ** 2 * (np.sin(y / 1.0 + (np.floor(x / math.pi) % 2) * math.pi / 2) ** 2)
    return over * depth + noise(size, 40, 2) * 0.3


def fabric(size, base, stripes=(), checks=(), fuzz=0.12, threads=64):
    """Woven cloth: stripes (from, to, colour) along V; checks the same both ways, mixed as threads mix."""
    color = np.ones((size, size, 3)) * np.asarray(base, float)
    at = np.linspace(0, 1, size, False)
    for a, b, c in stripes:
        color[:, (at >= a) & (at < b)] = c
    for a, b, c in checks:
        band = ((at >= a) & (at < b)).astype(float)
        for mask in (band[None, :, None], band[:, None, None]):
            color = color * (1 - 0.5 * mask) + np.asarray(c, float) * 0.5 * mask
    body = weave(size, threads)
    color = color * (0.82 + 0.22 * body[..., None]) * (1 - fuzz + 2 * fuzz * noise(size, 6, 5, 0.6)[..., None])
    return color, 0.93, relief(body, 1.1)


def rug(size, ground, border, accent):
    """A flat-woven rug: borders, a field of lozenges, faded and trodden down the middle."""
    y, x = np.mgrid[0:size, 0:size] / size
    color = np.ones((size, size, 3)) * np.asarray(ground, float)
    edge = np.minimum(np.minimum(x, 1 - x) * 1.55, np.minimum(y, 1 - y))
    for a, b, c in ((0.0, 0.02, border), (0.035, 0.075, border), (0.05, 0.06, accent), (0.09, 0.098, accent)):
        color[(edge >= a) & (edge < b)] = c
    u, v = (x * 6) % 1 - 0.5, (y * 4) % 1 - 0.5
    lozenge = np.floor((np.abs(u) + np.abs(v)) * 24) / 24
    inside = edge > 0.12
    color[inside & (lozenge > 0.36) & (lozenge < 0.44)] = border
    color[inside & (lozenge < 0.12)] = accent
    color[inside & (lozenge > 0.2) & (lozenge < 0.23)] = np.asarray(border) * 0.6 + np.asarray(accent) * 0.4
    worn = np.clip(1.2 - 2.2 * np.abs(y - 0.5) + 0.8 * (noise(size, 4, 4) - 0.5), 0, 1)[..., None] * 0.35
    color = color * (1 - worn) + np.array([0.46, 0.41, 0.34]) * worn
    body = weave(size, 90)
    return color * (0.8 + 0.24 * body[..., None]) * (0.85 + 0.3 * noise(size, 7, 5)[..., None]), 0.96, relief(body, 1.2)


def straw(size, tone=(0.62, 0.5, 0.29)):
    image = Image.new('RGB', (size * 2, size * 2), tuple(int(255 * c * 0.45) for c in tone))
    height = Image.new('L', image.size, 40)
    a, b = ImageDraw.Draw(image), ImageDraw.Draw(height)
    for k in range(9000):
        x, y = RNG.random(2) * size * 2
        length, angle = RNG.uniform(20, 90) * size / 256, RNG.normal(0, 0.45) + (math.pi / 2 if RNG.random() < 0.12 else 0)
        light = RNG.uniform(0.6, 1.25) * (0.55 + 0.45 * k / 9000)
        end = (x + math.cos(angle) * length, y + math.sin(angle) * length)
        a.line([(x, y), end], fill=tuple(int(min(255, 255 * c * light)) for c in tone), width=max(2, int(size / 90)))
        b.line([(x, y), end], fill=int(80 + 170 * k / 9000), width=max(2, int(size / 90)))
    color = np.asarray(image.resize((size, size), Image.LANCZOS), float) / 255
    return color, 0.95, relief(np.asarray(height.resize((size, size), Image.LANCZOS), float) / 255, 1.6)


def font(size):
    path = os.path.join(ROOT, 'Content', 'UI', 'Fonts', 'BarlowSemiCondensed-Bold.ttf')
    return ImageFont.truetype(path, size)


def books(size):
    """Spines side by side, two shelves of them; each a plain cloth colour with a line or a label, no titles to read."""
    image = Image.new('RGB', (size, size), (30, 24, 20))
    d = ImageDraw.Draw(image)
    cloth = [(96, 44, 38), (52, 66, 60), (66, 58, 84), (128, 104, 66), (58, 70, 92), (92, 78, 60), (140, 128, 104), (44, 46, 50), (110, 62, 44), (80, 88, 62)]
    for row in range(2):
        x, y0 = 0, row * size // 2
        while x < size:
            w = int(RNG.uniform(0.028, 0.065) * size)
            c = np.array(cloth[RNG.integers(len(cloth))]) * RNG.uniform(0.75, 1.15)
            for k in range(w):
                shade = 0.62 + 0.38 * math.sin(math.pi * (k + 0.5) / w)
                d.line([(x + k, y0), (x + k, y0 + size // 2)], fill=tuple(int(min(255, v * shade)) for v in c))
            gold = tuple(int(v) for v in np.array([170, 142, 84]) * RNG.uniform(0.7, 1))
            for at in sorted(RNG.uniform(0.08, 0.9, RNG.integers(1, 4))):
                d.line([(x + 2, y0 + at * size / 2), (x + w - 3, y0 + at * size / 2)], fill=gold, width=max(1, size // 200))
            if RNG.random() < 0.45:
                top = y0 + RNG.uniform(0.18, 0.4) * size / 2
                d.rectangle([x + 3, top, x + w - 4, top + size * 0.05], fill=(188, 176, 150))
            x += w
    color = np.asarray(image, float) / 255 * (0.85 + 0.3 * noise(size, 20, 3)[..., None])
    return color, 0.8, relief(color.mean(-1), 0.8)


def painting(size, index):
    """A small oil of the country round about: the game's own view, broken into strokes; a plain dusk where there is none."""
    files = sorted(os.listdir(VIEWS)) if os.path.isdir(VIEWS) else []
    if index < len(files):
        image = Image.open(os.path.join(VIEWS, files[index])).convert('RGB').resize((size, size), Image.LANCZOS)
        source = np.asarray(image.filter(ImageFilter.ModeFilter(5)), float) / 255
        out = Image.fromarray((source * 255).astype(np.uint8))
        d = ImageDraw.Draw(out)
        for k in range(5200):
            x, y = RNG.integers(2, size - 2, 2)
            c = np.clip(source[y, x] * RNG.uniform(0.82, 1.18) + RNG.normal(0, 0.012, 3), 0, 1)
            length, angle = RNG.uniform(3, 11) * size / 256, RNG.normal(0.15, 0.5)
            d.line([(x, y), (x + math.cos(angle) * length, y + math.sin(angle) * length)], fill=tuple(int(v * 255) for v in c), width=max(1, int(size / 110)))
        color = np.asarray(out, float) / 255
    else:
        y = np.linspace(0, 1, size)[:, None, None]
        color = np.array([0.75, 0.62, 0.45]) * (1 - y) + np.array([0.24, 0.22, 0.16]) * y + 0.1 * (noise(size, 6, 5)[..., None] - 0.5)
        color = np.broadcast_to(color, (size, size, 3)).copy()
    # Old varnish: warm, a little dark, darker toward the frame.
    y, x = np.mgrid[0:size, 0:size] / size - 0.5
    color = grade(color, (1.0, 0.92, 0.76), 0.25, 0.9) * (1 - 0.7 * np.maximum(np.abs(x), np.abs(y))[..., None] ** 3)
    return color, 0.5, relief(color.mean(-1), 0.9)


def sack_print(size):
    """A paper feed sack in the scanned bag's own layout: kraft, a green band, an ear of barley and its weight."""
    base = os.path.join(HAVEN, 'cement_bag', 'textures')
    packed = picture(os.path.join(base, 'cement_bag_arm_1k.jpg'), 1024)
    normal = picture(os.path.join(base, 'cement_bag_nor_gl_1k.jpg'), 1024)
    normal[..., 1] = 1 - normal[..., 1]
    image = Image.new('RGB', (1024, 1024), (176, 150, 112))
    d = ImageDraw.Draw(image)

    def panel(x0, y0, x1, y1, turn):
        w, h = (y1 - y0, x1 - x0)
        face = Image.new('RGBA', (w, h), (0, 0, 0, 0))
        f = ImageDraw.Draw(face)
        green = (62, 88, 60, 235)
        f.rectangle([0, int(h * 0.1), w, int(h * 0.2)], fill=green)
        f.rectangle([0, int(h * 0.86), w, int(h * 0.92)], fill=green)
        f.text((w / 2, h * 0.36), 'BARLEY', font=font(int(h * 0.2)), fill=green, anchor='mm')
        f.text((w / 2, h * 0.76), '25 KG  ·  ROLLED', font=font(int(h * 0.09)), fill=(70, 60, 48, 230), anchor='mm')
        cx, cy = w / 2, h * 0.6
        f.line([(cx - w * 0.16, cy), (cx + w * 0.16, cy)], fill=green, width=5)
        for k in range(8):
            x = cx - w * 0.02 + k * w * 0.022
            for s in (-1, 1):
                f.ellipse([x - 9, cy + s * 14 - 7, x + 13, cy + s * 14 + 7], fill=green)
        face = face.rotate(turn, expand=True)
        image.paste(face, (x0, y0), face)
    panel(60, 140, 600, 500, 90)
    panel(60, 560, 600, 960, 270)
    color = np.asarray(image.filter(ImageFilter.GaussianBlur(0.8)), float) / 255
    color = color * (0.35 + 0.65 * packed[..., :1]) ** 0.6 * (0.86 + 0.28 * noise(1024, 5, 6, 0.6)[..., None])
    return resized(color, size), resized(packed[..., 1:2], size)[..., 0], resized(normal, size)


def notices(size):
    """Shop cards and papers, four by four: prices, opening hours, an egg notice, a calendar, plain sheets."""
    image = Image.new('RGB', (1024, 1024), (228, 220, 198))
    d = ImageDraw.Draw(image)
    cell = 256
    words = [('OPEN', (52, 92, 66)), ('1.20', (150, 48, 40)), ('85', (150, 48, 40)), ('FRESH\nEGGS', (120, 84, 40)), ('2 FOR\n3.00', (42, 74, 112)), ('LOGS\nBY THE\nLOAD', (92, 62, 40)),
             ('0.65', (150, 48, 40)), ('BREAD\nDAILY', (120, 84, 40)), ('MIND\nTHE STEP', (40, 40, 40)), ('4.50', (42, 74, 112)), ('STAFF\nONLY', (150, 48, 40)), ('HAY\nFOR SALE', (92, 82, 40))]
    for k in range(16):
        x, y = k % 4 * cell, k // 4 * cell
        paper = [(232, 226, 206), (238, 222, 150), (226, 206, 176), (214, 222, 214)][k % 4]
        d.rectangle([x, y, x + cell - 1, y + cell - 1], fill=paper)
        if k < len(words):
            text, ink = words[k]
            d.rectangle([x + 10, y + 10, x + cell - 11, y + cell - 11], outline=ink, width=5)
            lines = text.count('\n') + 1
            type_size = 92 if lines == 1 else 74 if lines == 2 else 58
            while d.multiline_textbbox((0, 0), text, font=font(type_size))[2] > cell - 48:
                type_size -= 2
            d.multiline_text((x + cell / 2, y + cell / 2), text, font=font(type_size), fill=ink, anchor='mm', align='center', spacing=2)
        elif k == 12:
            d.rectangle([x, y, x + cell, y + 92], fill=(96, 116, 96))
            for r in range(5):
                for c in range(7):
                    d.text((x + 28 + c * 33, y + 116 + r * 28), str((r * 7 + c) % 31 + 1), font=font(20), fill=(60, 56, 50), anchor='mm')
        else:
            for r in range(14):
                d.line([(x + 22, y + 26 + r * 15), (x + 22 + RNG.integers(110, 212), y + 26 + r * 15)], fill=(110, 104, 96), width=4)
    color = np.asarray(image, float) / 255 * (0.88 + 0.2 * noise(1024, 6, 5)[..., None])
    return resized(color, size), 0.85, relief(noise(size, 8, 3) * 0.2, 1.0)


def pegboard(size):
    color, rough, normal = planks(size, (0.92, 0.84, 0.68), 0.5, (0.02, 0.02, 0.12, 0.12))
    y, x = np.mgrid[0:size, 0:size] / size * 32
    hole = np.clip((0.15 - np.hypot(x % 1 - 0.5, y % 1 - 0.5)) / 0.08, 0, 1)
    color = np.asarray([0.47, 0.385, 0.28]) * (0.9 + 0.2 * noise(size, 6, 4)[..., None]) * (1 - 0.8 * hole[..., None])
    return color, 0.8, relief(-hole, 0.8)


# ---------------------------------------------------------------------------------------------------------------------
# Our own furniture.

def cabinet(sheet, width, depth, height, tile, top, doors, drawers=False, plinth=8.0):
    """Base units: a carcass on a dark plinth, framed doors with a turned knob, a thick worktop proud of them."""
    k = Piece(sheet)
    k.box((0, 3, plinth / 2), (width - 4, depth - 8, plinth), 'dark', 60, 0)
    k.box((0, 1, plinth + (height - plinth - 4) / 2), (width, depth - 4, height - plinth - 4), tile, 110, 0.4)
    each = width / doors
    for i in range(doors):
        x = -width / 2 + each * (i + 0.5)
        z0, z1 = plinth + 2, height - 6
        if drawers:
            k.box((x, -depth / 2 + 1.6, z1 - 8), (each - 1.4, 2.4, 14), tile, 110, 0.5)
            k.turned((x, -depth / 2 + 0.4, z1 - 8), [(0.8, 0), (0.8, 1.4), (1.7, 1.8), (1.7, 2.8), (0.9, 3.4)], 'steel', 8, axis=(0, -1, 0))
            z1 -= 16.5
        w, h = each - 1.4, z1 - z0
        k.box((x, -depth / 2 + 2.2, (z0 + z1) / 2), (w, 1.6, h), tile, 110, 0.3)
        for side in (-1, 1):
            k.box((x + side * (w / 2 - 3.2), -depth / 2 + 1.2, (z0 + z1) / 2), (6.4, 1.6, h), tile, 110, 0.4)
            k.box((x, -depth / 2 + 1.2, (z0 + z1) / 2 + side * (h / 2 - 3.2)), (w - 12.8, 1.6, 6.4), tile, 110, 0.4)
        k.turned((x + (1 if i % 2 == 0 else -1) * (w / 2 - 3.2), -depth / 2 + 0.4, z1 - 12), [(0.8, 0), (0.8, 1.4), (1.7, 1.8), (1.7, 2.8), (0.9, 3.4)], 'steel', 8, axis=(0, -1, 0))
    if top:
        k.box((0, -0.5, height - 2), (width + 3, depth + 1, 4), top, 150, 0.7)
    return k


def sink(sheet):
    """A white pot sink let into an oak worktop on painted doors, a bridge tap over it, a tea towel on the front."""
    k = Piece(sheet)
    body = cabinet(sheet, 180, 60, 88, 'sage', None, 3)
    k.join(body)
    k.box((-62, -0.5, 86), (60, 61, 4), 'oak', 150, 0.7)
    k.box((62, -0.5, 86), (60, 61, 4), 'oak', 150, 0.7)
    k.box((0, 26, 86), (64, 8, 4), 'oak', 150, 0.5)
    # The bowl: four walls and a floor.
    for x in (-29.5, 29.5):
        k.box((x, -5, 77), (4, 54, 24), 'enamel', 60, 1.2)
    for y in (-30, 20):
        k.box((0, y, 77), (56, 4, 24), 'enamel', 60, 1.2)
    k.box((0, -5, 68), (56, 48, 3), 'enamel', 60, 0)
    k.turned((0, -5, 69.6), [(3, 0), (3, 0.6)], 'dark', 10)
    for x in (-9, 9):
        k.turned((x, 25, 88), [(2.2, 0), (2.2, 2), (1.2, 2.6), (1.2, 12), (2.4, 12.4), (2.4, 15)], 'steel', 8)
        k.rod((x - 4, 25, 15 + 89), (x + 4, 25, 15 + 89), 0.8, 'steel')
    k.rod((-9, 25, 98), (9, 25, 98), 1.1, 'steel')
    k.rod((0, 25, 98), (0, 25, 116), 1.1, 'steel')
    k.rod((0, 25, 116), (0, 8, 119), 1.1, 'steel')
    k.rod((0, 8, 119), (0, 7, 111), 1.1, 'steel')
    k.box((52, -30.8, 62), (26, 0.8, 34), 'check', 60, 0)
    # A splashback of white tiles, a bowl drying and a crock of spoons.
    k.box((0, 30.4, 110), (180, 1.6, 44), 'tiles', 90, 0.3)
    k.turned((-60, 2, 88), [(6, 0), (13, 7), (12.4, 7), (5, 1.4)], 'enamel', 12)
    k.turned((66, 16, 88), [(5, 0), (6, 4), (5.6, 14), (5, 14), (5, 6)], 'crock', 10)
    for a in (-1.5, 0.5, 2):
        k.rod((66 + a, 16, 92), (66 + a * 2.4, 15 + a, 116), 0.6, 'oak', 5)
    return k


def worktop(sheet):
    """More of the same kitchen without the sink: drawers over doors, a bread board and a loaf tin on it."""
    k = cabinet(sheet, 120, 60, 88, 'sage', 'oak', 2, True)
    k.box((-22, 4, 89.2), (34, 24, 2.4), 'oak', 60, 0.6, yaw=8)
    k.box((30, 12, 95), (30, 16, 14), 'cream', 60, 2.0, yaw=-6)
    k.box((30, 12, 103), (31, 17, 2), 'dark', 60, 0.8, yaw=-6)
    k.box((0, 30.4, 110), (120, 1.6, 44), 'tiles', 90, 0.3)
    return k


def wall_shelf(sheet, width, laden=True):
    """A shelf on two brackets, its back on the wall at +Y, with crocks, jars and plates."""
    k = Piece(sheet)
    k.box((0, 0, 0), (width, 20, 2.4), 'oak', 150, 0.5)
    for x in (-width * 0.36, width * 0.36):
        k.box((x, 8.6, -9), (2.4, 2.4, 18), 'dark', 60, 0.3)
        k.box((x, 1, -1.8), (2.4, 17, 1.4), 'dark', 60, 0.2)
        k.rod((x, 8, -15), (x, -6, -2.4), 0.7, 'dark', 5)
    if laden:
        x = -width / 2 + 9
        while x < width / 2 - 9:
            what = RNG.integers(4)
            if what == 0:
                k.turned((x, 0, 1.2), [(4.6, 0), (5.2, 3), (5.2, 11), (3.6, 13), (3.6, 15), (4.2, 15), (4.2, 17)], 'crock', 10)
            elif what == 1:
                k.turned((x, 0, 1.2), [(4.4, 0), (4.4, 12), (4.8, 12.2), (4.8, 14.4)], 'cream', 10)
            elif what == 2:
                k.turned((x, 7, 13), [(11, 0), (9, 1), (6, 1.8)], 'enamel', 14, axis=(0, -1, 0.22))
                x += 5
            else:
                k.turned((x, 0, 1.2), [(3.4, 0), (4, 1), (4, 8.4), (3.6, 8.6), (3.4, 1.5)], 'enamel', 10)
            x += RNG.uniform(11, 16)
    return k


def stove(sheet, flue=230.0):
    """A cast-iron log burner on a stone hearth, its door's glass sooted, logs' glow behind it; the flue up to the ceiling."""
    k = Piece(sheet)
    k.box((0, -8, 2), (110, 84, 4), 'hearth', 110, 0.8)
    for x in (-22, 22):
        for y in (-13, 15):
            k.turned((x, y, 4), [(2, 0), (3, 2), (2, 12)], 'iron', 6)
    k.box((0, 1, 42), (56, 38, 54), 'iron', 80, 1.6)
    k.box((0, 1, 70.5), (62, 44, 3), 'iron', 80, 1.0)
    k.box((0, 1, 15), (60, 42, 3), 'iron', 80, 1.0)
    k.box((0, -18.8, 44), (42, 2.6, 38), 'iron', 80, 1.0)
    k.quad((-15, -20.3, 58), (15, -20.3, 58), (15, -20.3, 31), (-15, -20.3, 31), 'ember', out=(0, -1, 0))
    for x in (-16, 16):
        k.box((x, -20.6, 44.5), (2.6, 1.6, 30), 'iron', 80, 0.4)
    for z in (30, 59):
        k.box((0, -20.6, z), (34.6, 1.6, 2.6), 'iron', 80, 0.4)
    k.rod((18.5, -20, 46), (18.5, -25, 46), 0.7, 'steel', 6)
    k.rod((18.5, -25, 48), (18.5, -25, 39), 0.9, 'steel', 6)
    k.turned((0, 6, 72), [(8.6, 0), (8.6, 3), (7, 3.4), (7, flue - 72)], 'iron', 12, 80, cap=False)
    k.turned((0, 6, 150), [(8, 0), (8, 3)], 'iron', 12, 80)
    # A kettle's place on the plate, the poker and its shovel leant by.
    k.rod((40, 12, 4), (36, 22, 74), 0.7, 'steel', 5)
    k.rod((45, 12, 4), (42, 22, 70), 0.7, 'steel', 5)
    return k


def bedding(sheet, width=88.0, length=192.0, height=46.0):
    """What lies on the iron bed: a ticking mattress, a pillow, a sheet turned down over a wool blanket that hangs over the sides."""
    k = Piece(sheet)
    k.box((0, 0, height + 9), (width, length, 18), 'ticking', 190, 5.0, along=1)
    top = height + 18.6

    def pillow(x, y, w, d, h, turn, lean):
        u, v = np.meshgrid(np.linspace(-1, 1, 11), np.linspace(-1, 1, 8))
        puff = (1 - np.abs(u) ** 3.2) ** 0.6 * (1 - np.abs(v) ** 3.0) ** 0.6
        crease = 0.12 * np.sin(u * 5 + 1.3) * np.cos(v * 4)
        c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
        px, py = u * w / 2 * (1 - 0.06 * v * v), v * d / 2 * (1 - 0.08 * u * u)
        for way in (1, -1):
            z = way * h * puff * (1 + crease * (way > 0)) * (1.0 if way > 0 else 0.35)
            grid = np.stack([x + px * c - py * s, y + px * s + py * c, top + 2.5 + z + (py + d / 2) * lean], -1)
            k.cloth(grid if way > 0 else grid[::-1], 'linen')
    pillow(0, length / 2 - 24, 66, 40, 9.5, 2, 0.18)
    # The blanket: across the bed and down both sides, its hem uneven.
    across = np.linspace(-1, 1, 19)
    down = np.linspace(0, 1, 13)
    a, b = np.meshgrid(across, down)
    half, hang = width / 2 + 1.5, 27.0
    reach = half + hang
    s = a * reach
    over = np.clip(np.abs(s) - half, 0, None)
    fold = 1.2 * np.sin(b * 23 + a * 2) + 0.9 * np.sin(b * 41 + 1)
    x = np.sign(s) * (np.minimum(np.abs(s), half) + np.minimum(over, 5) * 0.5 + (over > 2) * (1.5 + fold * over / hang))
    z = top + 1.4 - np.maximum(over - 2, 0) * (1 + 0.05 * np.sin(b * 9)) - (over > 0) * 1.0 + (over <= 0) * 0.7 * (np.sin(a * 9 + b * 5) + np.sin(b * 17))
    y = -length / 2 - 1 + b * (length * 0.7)
    k.cloth(np.stack([x, y, z], -1), 'blanket')
    foot = np.stack([x[0:1].repeat(3, 0), np.stack([y[0], y[0] - 1.5, y[0] - 1.5]), np.stack([z[0], z[0] - 3, np.minimum(z[0], top) - 20])], -1)
    k.cloth(foot[::-1], 'blanket', np.stack(np.meshgrid(np.linspace(0, 1, 19), np.linspace(0.12, 0, 3)), -1))
    # The sheet turned down at its head.
    a, b = np.meshgrid(across, np.linspace(0, 1, 5))
    s = a * (half + 21)
    over = np.clip(np.abs(s) - half, 0, None)
    x = np.sign(s) * (np.minimum(np.abs(s), half) + np.minimum(over, 5) * 0.6 + (over > 2) * 2.4)
    z = top + 2.6 - np.maximum(over - 2, 0) + (over <= 0) * 0.5 * np.sin(a * 7 + b * 3) + 0.8 * np.sin(b * math.pi)
    k.cloth(np.stack([x, -length / 2 - 1 + length * (0.68 + 0.09 * b), z], -1), 'linen')
    return k


def framed(sheet, tile, width, height, mould='gilt'):
    """A picture in a moulded frame, its back at Y = 0 and its middle at the origin."""
    k = Piece(sheet)
    k.quad((-width / 2, -1.6, height / 2), (width / 2, -1.6, height / 2), (width / 2, -1.6, -height / 2), (-width / 2, -1.6, -height / 2), tile, out=(0, -1, 0))
    for side in (-1, 1):
        k.box((0, -1.8, side * (height / 2 + 1.6)), (width + 8, 3.6, 4.6), mould, 80, 1.2)
        k.box((side * (width / 2 + 1.6), -1.8, 0), (4.6, 3.6, height + 8), mould, 80, 1.2)
    return k


def table_lamp(sheet):
    k = Piece(sheet)
    k.turned((0, 0, 0), [(7, 0), (7, 1.6), (3, 3), (5.4, 9), (5.8, 14), (3, 20), (1.2, 22), (1.2, 27)], 'crock', 12)
    k.turned((0, 0, 25), [(15, 0), (9.5, 19)], 'linen', 16, 70, cap=False)
    k.turned((0, 0, 25.2), [(9, 18.6), (14.4, 0)], 'linen', 16, 70, cap=False)
    return k


def floor_lamp(sheet):
    k = Piece(sheet)
    k.turned((0, 0, 0), [(14, 0), (14, 2), (3, 3.4), (1.5, 6), (1.5, 132)], 'dark', 12)
    k.turned((0, 0, 126), [(23, 0), (14, 27)], 'linen', 18, 90, cap=False)
    k.turned((0, 0, 126.2), [(13.4, 26.6), (22.4, 0)], 'linen', 18, 90, cap=False)
    return k


def book_row(sheet, width, deep=17.0):
    """Books standing in a row, their spines to the front: each a block with its own slice of the painted spines."""
    k = Piece(sheet)
    x = -width / 2
    while x < width / 2 - 3:
        w, h = RNG.uniform(2.4, 5.4), RNG.uniform(18, 25)
        if x + w > width / 2:
            break
        lean = RNG.uniform(6, 14) if RNG.random() < 0.08 else 0.0
        u, row = RNG.uniform(0, 0.93), RNG.integers(2) * 0.5
        t = [(u, row + 0.01), (u + w / 80, row + 0.01), (u + w / 80, row + 0.49), (u, row + 0.49)]
        one = Piece(sheet)
        one.quad((0, -deep / 2, h), (w, -deep / 2, h), (w, -deep / 2, 0), (0, -deep / 2, 0), 'books', t, (0, -1, 0))
        one.quad((0, -deep / 2, h), (0, deep / 2, h), (0, deep / 2, 0), (0, -deep / 2, 0), 'books', [t[0], t[0], t[3], t[3]], (-1, 0, 0))
        one.quad((w, -deep / 2, h), (w, deep / 2, h), (w, deep / 2, 0), (w, -deep / 2, 0), 'books', [t[1], t[1], t[2], t[2]], (1, 0, 0))
        one.quad((0, -deep / 2 + 0.6, h - 0.4), (w, -deep / 2 + 0.6, h - 0.4), (w, deep / 2, h - 0.4), (0, deep / 2, h - 0.4), 'cream', ((0, 0), (0.1, 0), (0.1, 0.3), (0, 0.3)), (0, 0, 1))
        if lean:
            c, s = math.cos(math.radians(lean)), math.sin(math.radians(lean))
            m = np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
            one.p, one.n = [p @ m.T for p in one.p], [n @ m.T for n in one.n]
        k.join(one, (x, RNG.uniform(-1, 1), 0))
        x += w + (h * 0.2 if lean else 0.15)
    return k


def rug_piece(sheet, tile, length, width):
    u, v = np.meshgrid(np.linspace(0, 1, 13), np.linspace(0, 1, 9))
    lift = 0.9 + 0.7 * np.maximum(0, np.sin(u * 9 + v * 3)) * (np.minimum(np.minimum(u, 1 - u), np.minimum(v, 1 - v)) < 0.13)
    k = Piece(sheet)
    k.cloth(np.stack([(u - 0.5) * length, (v - 0.5) * width, lift], -1), tile, np.stack([u, v], -1))
    for side in (-1, 1):
        for i in range(22):
            y = (i + 0.5) / 22 * width - width / 2
            k.quad((side * length / 2, y - 1, 0.9), (side * length / 2, y + 1, 0.9), (side * (length / 2 + 6), y + RNG.uniform(-1, 2), 0.35), (side * (length / 2 + 6), y - 1 + RNG.uniform(-1, 1), 0.35), 'linen',
                   ((0, 0), (0.03, 0), (0.03, 0.08), (0, 0.08)), (0, 0, 1))
    return k


def coat_rail(sheet):
    """Hooks on a board with an old coat and a scarf hung from them; its back at Y = 0."""
    k = Piece(sheet)
    k.box((0, -1, 0), (90, 2, 10), 'oak', 150, 0.5)
    for x in (-34, -11, 12, 35):
        k.rod((x, -2, 1), (x, -8, 2), 0.6, 'dark', 5)
        k.rod((x, -8, 2), (x, -9, 5), 0.6, 'dark', 5)

    def hung(x, w, drop, tile, deep):
        u, v = np.meshgrid(np.linspace(-1, 1, 11), np.linspace(0, 1, 9))
        spread = 0.24 + 0.76 * np.minimum(1, v * 5.0) ** 0.6
        fold = np.cos(u * 7.5) * 1.6 * (0.3 + v)
        px = x + u * w / 2 * spread * (1 + 0.1 * v)
        py = -3 - deep * (1 - u * u) ** 0.7 * (0.55 + 0.45 * v) - fold
        k.cloth(np.stack([px, py, 3 - v * drop - 6 * np.abs(u) * (v < 0.3)], -1), tile)
    hung(-11, 44, 96, 'wool', 11)
    hung(24, 16, 78, 'check', 4)
    return k


def slat_crate(sheet, width=52.0, depth=36.0, height=30.0, load=None):
    """A pale slatted box, its boards nailed to corner posts, no two quite level."""
    k = Piece(sheet)
    for x in (-1, 1):
        for y in (-1, 1):
            k.box((x * (width / 2 - 2.2), y * (depth / 2 - 2.2), height / 2), (2.8, 2.8, height), 'pine', 90, 0.2)
    rows = 3
    for r in range(rows):
        z = (r + 0.5) * height / rows
        for y in (-1, 1):
            k.box((0, y * (depth / 2 - 0.4), z + RNG.uniform(-0.4, 0.4)), (width, 0.9, height / rows - 2.0), 'pine', 90, 0.15, pitch=RNG.uniform(-0.5, 0.5))
        for x in (-1, 1):
            k.box((x * (width / 2 - 0.4), 0, z + RNG.uniform(-0.4, 0.4)), (0.9, depth - 2, height / rows - 2.0), 'pine', 90, 0.15)
    for i in range(4):
        k.box((-width / 2 + (i + 0.5) * width / 4, 0, 1), (width / 4 - 1.2, depth - 2, 1), 'pine', 90, 0.1)
    if load == 'apples':
        for i in range(6):
            for j in range(4):
                x, y = -width / 2 + 7 + i * (width - 14) / 5 + RNG.uniform(-1, 1), -depth / 2 + 6 + j * (depth - 12) / 3 + RNG.uniform(-1, 1)
                k.turned((x, y, height - 9 + RNG.uniform(-1, 1.6)), [(0.4, 0), (3.2, 1.6), (4.1, 4), (3.2, 6.6), (0.6, 7.2)], 'apple' if RNG.random() < 0.7 else 'pear', 6, 12, cap=False)
    elif load == 'papers':
        k.box((-6, 0, height * 0.42), (34, 27, height * 0.7), 'notices', 90, 0.4)
    return k


def workbench(sheet, length=210.0, deep=70.0, height=88.0):
    """A joiner's bench: a thick scarred top on square legs, a rail and a shelf of offcuts below, a drawer under one end."""
    k = Piece(sheet)
    for i in range(3):
        k.box((0, -deep / 2 + (i + 0.5) * deep / 3, height - 3.5), (length + RNG.uniform(-1, 1), deep / 3 - 0.4, 7), 'pine', 210, 0.7)
    for x in (-length / 2 + 14, length / 2 - 14):
        for y in (-deep / 2 + 8, deep / 2 - 8):
            k.box((x, y, (height - 7) / 2), (9, 9, height - 7), 'pine', 120, 0.6)
        k.box((x, 0, height - 13), (7, deep - 24, 12), 'pine', 120, 0.5)
    for y in (-deep / 2 + 8, deep / 2 - 8):
        k.box((0, y, height - 12), (length - 36, 4, 10), 'pine', 210, 0.5)
        k.box((0, y, 22), (length - 36, 4, 8), 'pine', 210, 0.5)
    for i in range(3):
        k.box((0, -deep / 2 + 14 + i * 21, 27), (length - 30, 19, 2.2), 'pine', 210, 0.3)
    k.box((length / 2 - 48, -deep / 2 + 6, height - 13), (44, 3, 11), 'oak', 120, 0.6)
    k.box((length / 2 - 48, -deep / 2 + 3.6, height - 13), (12, 2.4, 2), 'steel', 60, 0.4)
    for i in range(6):
        k.box((-60 + i * 9 + RNG.uniform(-2, 2), RNG.uniform(-3, 6), 31 + (i % 2) * 4.2), (RNG.uniform(5, 9), RNG.uniform(34, 52), 4), 'pine' if i % 3 else 'oak', 120, 0.3, yaw=RNG.uniform(-6, 6))
    k.box((60, 2, 36), (40, 30, 16), 'dark', 60, 0.5, yaw=4)
    return k


def straw_bale(sheet, length=92.0, deep=46.0, height=36.0):
    """A pressed bale, its sides bulging between two bands of twine, stalks standing out of its corners."""
    k = Piece(sheet)
    half = np.array([length, deep, height]) / 2
    for axis in range(3):
        i, j = [q for q in range(3) if q != axis]
        for sign in (-1, 1):
            u, v = np.meshgrid(np.linspace(-1, 1, 8 if i == 0 else 4), np.linspace(-1, 1, 4))
            p = np.zeros(u.shape + (3,))
            p[..., i], p[..., j], p[..., axis] = u * half[i], v * half[j], sign * half[axis]
            band = np.minimum(np.abs(p[..., 0] / half[0] - 0.42), np.abs(p[..., 0] / half[0] + 0.42))
            swell = 1 + 0.05 * np.clip(band * 5, 0, 1) - 0.05 * (np.abs(p / half) > 0.98).all(-1) - 0.03 * ((np.abs(p / half) > 0.98).sum(-1) == 2)
            p = p * np.where(np.arange(3) == 0, 1.0, swell[..., None])
            uv = np.stack([(u + 1) / 2 * half[i] / half[0] * (0.98 if axis != 0 else 1.6), (v + 1) / 2 * 0.45 + 0.5 * (axis == 2)], -1)
            grid = p + [0, 0, half[2]]
            before = len(k.p)
            k.cloth(grid, 'straw', uv)
            out = np.zeros(3)
            out[axis] = sign
            for q in range(before, len(k.p)):
                if (k.n[q] @ out).mean() < 0:
                    k.n[q] = -k.n[q]
    for x in (-0.42, 0.42):
        for a, b in (((-1, 1), (1, 1)), ((-1, -1), (-1, 1)), ((1, -1), (1, 1))):
            k.rod((x * half[0], a[0] * half[1] * 1.01, (a[1] + 1) * half[2] * 1.01), (x * half[0], b[0] * half[1] * 1.01, (b[1] + 1) * half[2] * 1.01), 0.5, 'twine', 5)
    return k


def pendant(sheet, outer):
    """An enamelled shade on a cord, hung from the ceiling at Z = 0, its rim half a metre down."""
    k = Piece(sheet)
    k.turned((0, 0, -2.4), [(3.4, 0), (5.2, 0.8), (5.2, 2.4)], 'enamel', 12)
    k.rod((0, 0, -30), (0, 0, -2), 0.45, 'dark', 5)
    k.turned((0, 0, -36), [(3.6, 0), (3.6, 5), (1.4, 7.5)], 'dark', 12)
    k.turned((0, 0, -53), [(20, 0), (19.4, 1.4), (17, 7), (12, 12.4), (6.4, 16), (3.4, 18)], outer, 20, 70, cap=False)
    k.turned((0, 0, -53), [(3.2, 17.6), (6.2, 15.6), (11.7, 12), (16.6, 6.6), (19.4, 0)], 'enamel', 20, 70, cap=False)
    k.turned((0, 0, -48), [(0.5, 0), (2.4, 1.2), (3.2, 3.6), (2.6, 6.4), (1.5, 10)], 'enamel', 10, cap=False)
    return k


def door_mat(sheet):
    """A coir mat, its edge bound, trodden flat."""
    k = Piece(sheet)
    k.box((0, 0, 0.7), (104, 62, 1.4), 'coir', 120, 0.4)
    for y in (-30, 30):
        k.box((0, y, 0.9), (105, 2.6, 1.8), 'dark', 60, 0.3)
    return k


def tool_board(sheet, width=150.0, height=86.0):
    """The board over the bench, its frame, and pegs; the tools are hung on it as pieces of their own. Its back at Y = 0."""
    k = Piece(sheet)
    k.box((0, -1.2, 0), (width, 1.4, height), 'pegs', 100, 0)
    k.quad((-width / 2, -2, height / 2), (width / 2, -2, height / 2), (width / 2, -2, -height / 2), (-width / 2, -2, -height / 2), 'pegs', out=(0, -1, 0))
    for side in (-1, 1):
        k.box((0, -1.6, side * height / 2), (width + 5, 3.2, 5), 'pine', 210, 0.4)
        k.box((side * width / 2, -1.6, 0), (5, 3.2, height), 'pine', 120, 0.4)
    return k


def gondola(sheet, length=120.0, sided=False, height=147.0):
    """Shop shelving: a foot, pressed backs and four shelves with price rails; goods go on it as pieces of their own."""
    k = Piece(sheet)
    deep = 42.0
    k.box((0, deep / 2 - 1.5, height / 2), (length, 3, height), 'shopback', 100, 0.3)
    for x in (-length / 2, length / 2):
        k.box((x, deep / 2 - 1.5, height / 2), (4, 5, height + 2), 'shopframe', 90, 0.5)
    k.box((0, 0, 7), (length, deep, 12), 'shopframe', 90, 0.8)
    for z in (13.4, 50, 85, 118):
        d = deep if z < 14 else deep - 8
        k.box((0, deep / 2 - d / 2 - 1, z), (length - 2, d, 2), 'shopframe', 120, 0.4)
        if z > 14:
            k.box((0, deep / 2 - d - 1, z), (length - 2, 1.4, 4.4), 'shopback', 120, 0.3)
        for i in range(int(length // 24)):
            x = -length / 2 + 14 + i * 24 + RNG.uniform(-3, 3)
            tile = (1, 2, 6, 9)[RNG.integers(4)]
            u, v = tile % 4 / 4, tile // 4 / 4
            y = deep / 2 - d - 1.9 if z > 14 else -deep / 2 - 0.2
            k.quad((x - 3.4, y, z + 2), (x + 3.4, y, z + 2), (x + 3.4, y, z - 2.2), (x - 3.4, y, z - 2.2), 'notices', ((u + 0.01, v + 0.05), (u + 0.24, v + 0.05), (u + 0.24, v + 0.2), (u + 0.01, v + 0.2)), (0, -1, 0))
    return k


def cooler(sheet):
    """A tall drinks cooler, grey steel, lit inside, its glass door's frame shut; bottles go in it as a piece of their own."""
    k = Piece(sheet)
    w, d, h = 78.0, 64.0, 196.0
    for x in (-w / 2 + 2, w / 2 - 2):
        k.box((x, 0, h / 2), (4, d, h), 'greysteel', 210, 0.8)
    k.box((0, d / 2 - 2, h / 2), (w - 6, 4, h - 4), 'enamel', 90, 0)
    k.box((0, 0, 10), (w, d, 20), 'greysteel', 120, 0.8)
    k.box((0, 0, h - 12), (w, d, 24), 'greysteel', 120, 0.8)
    for z in (5, 9, 13):
        k.box((0, -d / 2 - 0.3, z), (w - 14, 1, 1.6), 'dark', 60, 0)
    for z in (21, 66, 111):
        k.box((0, 0, z), (w - 8, d - 10, 1.6), 'steel', 90, 0)
    for x in (-w / 2 + 6, w / 2 - 6):
        k.box((x, -d / 2 - 1.6, h / 2 - 2), (5, 3, h - 48), 'dark', 60, 0.5)
    for z in (22.6, h - 26.6):
        k.box((0, -d / 2 - 1.6, z), (w - 7, 3, 5), 'dark', 60, 0.5)
    k.box((-w / 2 + 9, -d / 2 - 5, 102), (2, 2.4, 34), 'steel', 60, 0.6)
    k.quad((-w / 2 + 4, -d / 2 - 0.4, h - 3), (w / 2 - 4, -d / 2 - 0.4, h - 3), (w / 2 - 4, -d / 2 - 0.4, h - 21), (-w / 2 + 4, -d / 2 - 0.4, h - 21), 'coolsign', out=(0, -1, 0))
    return k


def shop_counter(sheet, length=200.0):
    """The shop's counter: a boarded front between posts, a worn oak top, shelves behind for the keeper."""
    k = Piece(sheet)
    d, h = 62.0, 96.0
    k.box((0, 1, 5), (length - 6, d - 8, 10), 'dark', 60, 0)
    boards = int(length // 12.5)
    for i in range(boards):
        x = -length / 2 + (i + 0.5) * length / boards
        k.box((x, -d / 2 + 2.4, 10 + (h - 16) / 2), (length / boards - 0.3, 2, h - 16), 'shopblue', 100, 0.5)
    for x in (-length / 2 + 2, length / 2 - 2):
        k.box((x, 0, h / 2 - 2), (4, d, h - 4), 'shopblue', 100, 0.6)
    k.box((0, 0, h - 2.5), (length + 6, d + 6, 5), 'oak', 210, 1.0)
    k.box((0, -d / 2 + 0.8, h - 8), (length, 2, 6), 'shopblue', 100, 0.5)
    k.box((0, -d / 2 + 0.6, 14), (length, 2.4, 8), 'shopblue', 100, 0.5)
    k.box((0, 4, 48), (length - 9, d - 14, 2), 'oak', 210, 0.3)
    return k


def pallet(sheet):
    k = Piece(sheet)
    for i in range(7):
        k.box((-50 + i * 16.7, 0, 13), (12, 100, 2.2), 'pine', 120, 0.3, yaw=RNG.uniform(-0.6, 0.6))
    for y in (-44, 0, 44):
        k.box((0, y, 7), (112, 9, 9), 'pine', 120, 0.4)
        k.box((0, y, 1.4), (112, 10, 2), 'pine', 120, 0.2)
    return k


# ---------------------------------------------------------------------------------------------------------------------

def make_home(sheet):
    place = sheet.place
    out = {}
    muted = dict(gray=0.35, gain=0.92)
    out['Sofa'] = scan(sheet, 'Sofa', 'Sofa_01', 512, 1300, tint=(0.72, 0.7, 0.58), gray=0.1)
    out['ArmChair'] = scan(sheet, 'ArmChair', 'ArmChair_01', 512, 1200, tint=(0.78, 0.62, 0.5))
    out['Dresser'] = scan(sheet, 'Dresser', 'painted_wooden_cabinet', 512, 1100, gain=0.9)
    out['Hutch'] = scan(sheet, 'Hutch', 'painted_wooden_cabinet_02', 512, 900, **muted)
    out['DayBed'] = scan(sheet, 'DayBed', 'vintage_day_bed', 512, 1300, **muted)
    out['Sideboard'] = scan(sheet, 'Sideboard', 'WoodenTable_03', 512, 1000, gain=0.95)
    out['Table'] = scan(sheet, 'Table', 'painted_wooden_table', 256, 600, tint=(1.05, 0.95, 0.8), gray=0.5)
    out['Cooker'] = scan(sheet, 'Cooker', 'electric_stove', 512, 1500, gain=0.86, erase=((0.70, 0.15, 0.745, 0.2, 0.0, 0.0),))
    out['ChairBlue'] = scan(sheet, 'ChairBlue', 'painted_wooden_chair_02', 256, 800, gray=0.3)
    out['ChairWhite'] = scan(sheet, 'ChairWhite', 'painted_wooden_chair_01', 256, 600, tint=(0.8, 0.74, 0.62))
    out['Bench'] = scan(sheet, 'Bench', 'painted_wooden_bench', 256, 600, gray=0.2)
    out['Nightstand'] = scan(sheet, 'Nightstand', 'painted_wooden_nightstand', 256, 470, gray=0.3)
    out['Shelves'] = scan(sheet, 'Shelves', 'painted_wooden_shelves', 256, 520, gray=0.2)
    out['Stool'] = scan(sheet, 'Stool', 'painted_wooden_stool', 256, 500)
    # The maker's name on the set's front and side, and the plates behind, covered from the panel beside them.
    out['Television'] = scan(sheet, 'Television', 'Television_01', 256, 700,
                             erase=((0.37, 0.69, 0.465, 0.715, 0.0, 0.14), (0.505, 0.75, 0.535, 0.83, 0.06, 0.0), (0.83, 0.045, 0.865, 0.12, -0.06, 0.0)))
    out['CoffeeTable'] = scan(sheet, 'CoffeeTable', 'WoodenTable_01', 256, 600, gray=0.25)
    out['Rocker'] = scan(sheet, 'Rocker', 'Rockingchair_01', 256, 1500)
    out['BookCase'] = scan(sheet, 'BookCase', 'Shelf_01', 256, 182, tint=(0.82, 0.76, 0.66))
    out['RoundTable'] = scan(sheet, 'RoundTable', 'round_wooden_table_02', 256, 700)
    out['Clock'] = scan(sheet, 'Clock', 'vintage_grandfather_clock_01', 256, 1200)
    out['Basket'] = scan(sheet, 'Basket', 'wicker_basket_01', 128, 480)
    out['Pot'] = scan(sheet, 'Pot', 'brass_pot_01', 128, 400, tint=(0.58, 0.5, 0.4), gray=0.3)
    out['Kettle'] = scan(sheet, 'Kettle', 'vintage_electric_kettle', 128, 560)
    out['OilLamp'] = scan(sheet, 'OilLamp', 'vintage_oil_lamp', 128, 500)
    bed, target = scan(sheet, 'BedFrame', 'old_bed_frame', 256, 1500, keep=pieces_over(55.0), center=False)

    place('linen', 128, *fabric(256, (0.74, 0.7, 0.61), threads=48))
    place('ticking', 128, *fabric(256, (0.72, 0.68, 0.6), [(k / 8, k / 8 + 0.03, (0.3, 0.34, 0.42)) for k in range(8)], threads=40))
    place('blanket', 256, *fabric(256, (0.3, 0.33, 0.27), checks=[(0.1, 0.24, (0.46, 0.3, 0.2)), (0.34, 0.37, (0.66, 0.6, 0.45)), (0.55, 0.69, (0.2, 0.22, 0.2)), (0.8, 0.83, (0.66, 0.6, 0.45))]))
    place('check', 128, *fabric(256, (0.72, 0.68, 0.58), checks=[(k / 6, k / 6 + 0.083, (0.42, 0.2, 0.18)) for k in range(6)], threads=40))
    place('wool', 128, *fabric(256, (0.26, 0.25, 0.2), threads=50))
    place('rug', 512, *rug(512, (0.42, 0.24, 0.18), (0.17, 0.2, 0.22), (0.62, 0.52, 0.36)))
    place('rugB', 256, *rug(256, (0.36, 0.38, 0.32), (0.56, 0.5, 0.38), (0.4, 0.22, 0.17)))
    place('oak', 256, *planks(256, (0.62, 0.52, 0.4), 0.6, (0.0, 0.0, 0.34, 0.34)))
    place('sage', 256, *painted(256, (0.5, 0.54, 0.46), worn=0.035))
    place('cream', 128, *painted(128, (0.72, 0.67, 0.56), worn=0.08))
    place('gilt', 128, *metal(128, (0.42, 0.32, 0.17), 0.03, 0.5))
    place('dark', 128, *metal(128, (0.13, 0.125, 0.12), 0.05, 0.6))
    place('iron', 128, *metal(256, (0.12, 0.118, 0.116), 0.06, 0.55))
    place('steel', 128, *metal(128, (0.56, 0.55, 0.52), 0.03, 0.35))
    place('enamel', 128, *metal(128, (0.78, 0.77, 0.73), 0.015, 0.25))
    place('shade', 128, *metal(128, (0.52, 0.54, 0.46), 0.02, 0.3))
    place('crock', 128, *metal(128, (0.44, 0.34, 0.24), 0.0, 0.35))
    place('hearth', 128, *planks(128, (0.5, 0.5, 0.5), 1.0, (0.4, 0.4, 0.6, 0.6), 'Planks023A'))
    grout = np.mgrid[0:256, 0:256] / 256 * 6 % 1
    line = np.clip((0.04 - np.minimum(np.minimum(grout[0], 1 - grout[0]), np.minimum(grout[1], 1 - grout[1]))) / 0.02, 0, 1)
    place('tiles', 128, np.array([0.76, 0.75, 0.7]) * (0.94 + 0.1 * noise(256, 6, 3)[..., None]) * (1 - 0.4 * line[..., None]), 0.2 + 0.6 * line, relief(-line, 0.7))
    glow = np.mgrid[0:128, 0:128] / 128
    heat = np.clip(1.25 - 2.6 * np.hypot(glow[1] - 0.5, (glow[0] - 0.85) * 1.1), 0, 1)[..., None] * (0.5 + noise(128, 6, 4)[..., None])
    place('ember', 128, np.array([0.03, 0.026, 0.024]) + heat ** 1.5 * np.array([0.75, 0.22, 0.05]), 0.25, np.zeros((128, 128, 3)) + [0.5, 0.5, 1])
    place('books', 256, *books(512))
    for k in range(4):
        place('picture%d' % k, 128, *painting(256, k))

    out['Bed'] = (bed.join(bedding(sheet)), 2900)
    out['Sink'] = (sink(sheet), 1800)
    out['Worktop'] = (worktop(sheet), 1200)
    out['Stove'] = (stove(sheet), 1100)
    out['WallShelf'] = (wall_shelf(sheet, 110), 1000)
    out['WallShelfB'] = (wall_shelf(sheet, 80), 800)
    out['TableLamp'] = (table_lamp(sheet), 500)
    out['HomeLamp'] = (pendant(sheet, 'shade'), 340)
    out['FloorLamp'] = (floor_lamp(sheet), 500)
    for k in range(3):
        out['Books%d' % k] = (book_row(sheet, (88, 60, 34)[k]), 400)
    out['Rug'] = (rug_piece(sheet, 'rug', 270, 175), 400)
    out['RugB'] = (rug_piece(sheet, 'rugB', 160, 100), 400)
    for k, (w, h) in enumerate(((62, 44), (40, 50), (52, 38), (30, 38))):
        out['Picture%d' % k] = (framed(sheet, 'picture%d' % k, w, h, 'gilt' if k % 2 == 0 else 'dark'), 200)
    out['CoatRail'] = (coat_rail(sheet), 700)
    logs = Piece(sheet).join(out['Basket'][0], scale=1.35)
    for k in range(5):
        logs.rod((-17 + k * 8, -15 + (k % 2) * 3, 11 + (k % 2) * 7), (-15 + k * 8, 14, 13 + (k % 2) * 7), 4.2, 'oak', 8)
    out['LogBasket'] = (logs, 800)
    return out


def make_work(sheet):
    place = sheet.place
    out = {}
    out['Carton'] = scan(sheet, 'Carton', 'cardboard_box_01', 512, 320, gain=0.84, gray=0.2)
    out['SteelShelves'] = scan(sheet, 'SteelShelves', 'steel_frame_shelves_01', 256, 1100, scale=0.1, tint=(0.82, 0.76, 0.7), gray=0.25)
    out['ToolCart'] = scan(sheet, 'ToolCart', 'tool_cart', 512, 1800, gray=0.3, gain=0.9)
    out['CashRegister'] = scan(sheet, 'CashRegister', 'CashRegister_01', 512, 1500, scale=0.85, gray=0.25, gain=0.85,
                               erase=((0.76, 0.42, 0.785, 0.52, -0.06, -0.02), (0.18, 0.32, 0.24, 0.38, -0.11, -0.08), (0.2, 0.475, 0.28, 0.525, -0.17, 0.09)))
    out['ToolChest'] = scan(sheet, 'ToolChest', 'metal_tool_chest', 512, 1500, gray=0.4, gain=0.82, erase=((0.27, 0.3, 0.31, 0.43, 0.1, 0.0),))
    out['OfficeDesk'] = scan(sheet, 'OfficeDesk', 'metal_office_desk', 256, 1100)
    out['BarrelStove'] = scan(sheet, 'BarrelStove', 'barrel_stove', 256, 900, gray=0.25)
    out['Vice'] = scan(sheet, 'Vice', 'bench_vice_01', 256, 900)
    out['Spade'] = scan(sheet, 'Spade', 'rusted_spade_01', 128, 500)
    out['ToolBox'] = scan(sheet, 'ToolBox', 'metal_toolbox', 256, 1100)
    out['HandTruck'] = scan(sheet, 'HandTruck', 'hand_truck', 256, 1500, gray=0.3, gain=0.85)
    out['PlasticCrate'] = scan(sheet, 'PlasticCrate', 'plastic_crate_02', 256, 700, tint=(0.44, 0.56, 0.62), gray=0.4)
    out['OilTin'] = scan(sheet, 'OilTin', 'oil_tin', 128, 180)
    out['WetSign'] = scan(sheet, 'WetSign', 'WetFloorSign_01', 128, 228, gray=0.2, gain=0.9)
    out['BarStool'] = scan(sheet, 'BarStool', 'metal_stool_01', 256, 900)
    out['ShopStool'] = scan(sheet, 'ShopStool', 'metal_stool_02', 256, 800)
    out['Broom'] = scan(sheet, 'Broom', 'plastic_broom', 128, 700, gray=0.3)
    out['WateringCan'] = scan(sheet, 'WateringCan', 'watering_can_metal_01', 128, 600)
    out['Axe'] = scan(sheet, 'Axe', 'wooden_axe', 128, 400)
    out['Sledge'] = scan(sheet, 'Sledge', 'sledgehammer_01', 128, 400, gray=0.4, gain=0.85)
    out['Saw'] = scan(sheet, 'Saw', 'handsaw_wood', 128, 350)
    out['Hammer'] = scan(sheet, 'Hammer', 'cross_pein_hammer', 128, 300)
    out['Wrench'] = scan(sheet, 'Wrench', 'combination_wrench', 128, 160)
    place('Sack', 512, *sack_print(504))
    p, n, t = read_model('cement_bag')
    sack = Piece(sheet).add(p, n, sheet.uv('Sack', t))
    low, high = sack.p[0].reshape(-1, 3).min(0), sack.p[0].reshape(-1, 3).max(0)
    sack.p[0] -= [(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, low[2]]
    out['Sack'] = (Piece(sheet).join(sack, yaw=90), 420)

    place('pine', 512, *planks(512, (0.76, 0.68, 0.56), 0.6, (0.0, 0.0, 0.5, 0.5)))
    place('oak', 256, *planks(256, (0.58, 0.48, 0.37), 0.6, (0.5, 0.5, 0.84, 0.84)))
    place('straw', 512, *straw(504))
    place('pegs', 256, *pegboard(256))
    place('dark', 128, *metal(128, (0.13, 0.125, 0.12), 0.05, 0.6))
    place('steel', 128, *metal(128, (0.52, 0.52, 0.5), 0.05, 0.4))
    place('greysteel', 128, *metal(128, (0.46, 0.47, 0.45), 0.0, 0.45))
    place('enamel', 128, *metal(128, (0.74, 0.74, 0.71), 0.01, 0.35))
    place('shopblue', 256, *painted(256, (0.2, 0.28, 0.35), worn=0.09))
    place('shopframe', 128, *painted(128, (0.66, 0.63, 0.55), (0.3, 0.28, 0.26), 0.05))
    back, rough, normal = painted(256, (0.6, 0.585, 0.51), (0.3, 0.28, 0.26), 0.03)
    y, x = np.mgrid[0:256, 0:256] / 256 * 20
    hole = np.clip((0.17 - np.hypot(x % 1 - 0.5, y % 1 - 0.5)) / 0.12, 0, 1)
    place('shopback', 256, back * (1 - 0.5 * hole[..., None]), rough, normal)
    place('lampgreen', 128, *metal(128, (0.16, 0.24, 0.2), 0.03, 0.3))
    place('coir', 128, *fabric(128, (0.3, 0.23, 0.15), fuzz=0.3, threads=26))
    place('notices', 512, *notices(1024))
    place('twine', 128, *fabric(128, (0.46, 0.34, 0.2), threads=30))
    place('apple', 128, *metal(128, (0.46, 0.13, 0.08), 0.0, 0.4))
    place('pear', 128, *metal(128, (0.46, 0.44, 0.17), 0.0, 0.45))
    sign = Image.new('RGB', (512, 512), (34, 58, 74))
    d = ImageDraw.Draw(sign)
    face = Image.new('RGB', (1024, 256), (34, 58, 74))
    f = ImageDraw.Draw(face)
    f.text((512, 128), 'COLD DRINKS', font=font(150), fill=(214, 220, 214), anchor='mm')
    sign = face.resize((512, 512), Image.LANCZOS)
    place('coolsign', 256, np.asarray(sign, float) / 255, 0.4, np.zeros((512, 512, 3)) + [0.5, 0.5, 1])

    out['SlatCrate'] = (slat_crate(sheet), 520)
    out['AppleCrate'] = (slat_crate(sheet, load='apples'), 1300)
    out['PaperCrate'] = (slat_crate(sheet, load='papers'), 700)
    out['WorkBench'] = (workbench(sheet), 1700)
    out['StrawBale'] = (straw_bale(sheet), 320)
    out['ToolBoard'] = (tool_board(sheet), 200)
    out['Gondola'] = (gondola(sheet), 800)
    out['Cooler'] = (cooler(sheet), 800)
    out['ShopCounter'] = (shop_counter(sheet), 1300)
    out['Pallet'] = (pallet(sheet), 700)
    out['ShopLamp'] = (pendant(sheet, 'lampgreen'), 340)
    out['DoorMat'] = (door_mat(sheet), 60)
    for k, cell in enumerate((0, 3, 5, 12, 8, 13)):
        card = Piece(sheet)
        u, v = cell % 4 / 4, cell // 4 / 4
        w, h = ((26, 20), (24, 26), (22, 28), (30, 38), (24, 18), (20, 28))[k]
        card.quad((-w / 2, -0.5, h / 2), (w / 2, -0.5, h / 2), (w / 2, -0.5, -h / 2), (-w / 2, -0.5, -h / 2), 'notices', ((u, v), (u + 0.25, v), (u + 0.25, v + 0.25), (u, v + 0.25)), (0, -1, 0))
        out['Notice%d' % k] = (card, 2)
    return out


def write(sheet_name, pieces):
    with open(os.path.join(OUT, sheet_name + '.bin'), 'wb') as f:
        f.write(b'FURN' + struct.pack('<ii', 1, len(pieces)))
        for name, (piece, target) in pieces.items():
            p, n, t = piece.arrays()
            cross = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1)
            keep = cross > 1e-4
            corners = np.concatenate([p[keep], n[keep], t[keep]], -1).reshape(-1, 8).astype(np.float32)
            key = np.round(corners * [200, 200, 200, 60, 60, 60, 8192, 8192]).astype(np.int64)
            _, first, order = np.unique(key, axis=0, return_index=True, return_inverse=True)
            corners = corners[first]
            index = order.ravel().astype(np.int32)
            text = name.encode()
            f.write(struct.pack('<i', len(text)) + text + struct.pack('<iii', target, len(corners), len(index) // 3))
            f.write(corners.tobytes() + index.tobytes())
            size = p.reshape(-1, 3).max(0) - p.reshape(-1, 3).min(0)
            print('%-14s %6d tris to %5d  %4.0f x %4.0f x %4.0f cm  z %.0f' % (name, keep.sum(), min(target, keep.sum()), *size, p[..., 2].min()))


def preview(sheet, pieces, path):
    """Each piece from in front and above, painted back to front: enough to see that it faces the right way."""
    cell, columns = 300, 9
    names = list(pieces)
    page = Image.new('RGB', (cell * columns, cell * ((len(names) + columns - 1) // columns)), (150, 150, 150))
    d = ImageDraw.Draw(page)
    light = np.array([-0.4, -0.7, 0.6]) / np.linalg.norm([0.4, 0.7, 0.6])
    a, b = math.radians(28), math.radians(20)
    # Seen from -Y: the picture's right is -X.
    right = np.array([-math.cos(a), -math.sin(a), 0])
    ahead = np.array([-math.sin(a) * math.cos(b), math.cos(a) * math.cos(b), -math.sin(b)])
    up = np.cross(right, ahead)
    up = up if up[2] > 0 else -up
    for k, name in enumerate(names):
        p, n, t = pieces[name][0].arrays()
        face = n.mean(1)
        seen = (face @ ahead) < 0.05
        p, face, t = p[seen], face[seen], t[seen]
        x, y, z = p @ right, p @ up, p @ ahead
        scale = (cell - 40) / max(np.ptp(x), np.ptp(y), 1)
        px = (x - (x.max() + x.min()) / 2) * scale + k % columns * cell + cell / 2
        py = -(y - (y.max() + y.min()) / 2) * scale + k // columns * cell + cell / 2
        uv = np.clip((t.mean(1) * SHEET).astype(int), 0, SHEET - 1)
        color = sheet.color[uv[:, 1], uv[:, 0]] * (0.45 + 0.75 * np.clip(face @ light, 0, 1))[:, None]
        for q in np.argsort(-z.mean(1)):
            d.polygon([(px[q, c], py[q, c]) for c in range(3)], fill=tuple(int(v) for v in np.clip(color[q] * 255, 0, 255)))
        d.text((k % columns * cell + 6, k // columns * cell + 4), name, fill=(255, 255, 0))
    page.save(path, quality=90)


if __name__ == '__main__':
    arguments = sys.argv[1:]
    folder = None
    if '--preview' in arguments:
        at = arguments.index('--preview')
        folder = arguments[at + 1]
        del arguments[at:at + 2]
    os.makedirs(OUT, exist_ok=True)
    for which in arguments or ['home', 'work']:
        sheet = Sheet()
        pieces = {'home': make_home, 'work': make_work}[which](sheet)
        sheet.save(which)
        write(which, pieces)
        print(which, 'free', sum(s * s for _, _, s in sheet.free) / SHEET ** 2)
        if folder:
            preview(sheet, pieces, os.path.join(folder, 'furn_%s.jpg' % which))
            Image.fromarray((np.clip(sheet.color, 0, 1) * 255).astype(np.uint8)).resize((1400, 1400)).save(os.path.join(folder, 'sheet_%s.jpg' % which), quality=88)
