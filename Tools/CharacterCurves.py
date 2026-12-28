"""Small numpy engine for the design sheet: lofts from stations, posing, an orthographic renderer."""
import os
os.environ.setdefault('OMP_NUM_THREADS', '1')
os.environ.setdefault('OPENBLAS_NUM_THREADS', '1')
import numpy as np


def step(low, high, value):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def pchip(x, y, at):
    """Smooth curve through the stations without overshoot."""
    x, y, at = np.asarray(x, float), np.asarray(y, float), np.asarray(at, float)
    if at.ndim > 1:
        return pchip(x, y, at.ravel()).reshape(at.shape)
    if x[0] > x[-1]:
        x, y = x[::-1], y[::-1]
    h, d = np.diff(x), np.diff(y, axis=0)
    shape = (-1,) + (1,) * (y.ndim - 1)
    s = d / h.reshape(shape)
    m = np.zeros_like(y)
    m[0], m[-1] = s[0], s[-1]
    w1, w2 = (2 * h[1:] + h[:-1]).reshape(shape), (h[1:] + 2 * h[:-1]).reshape(shape)
    with np.errstate(divide='ignore', invalid='ignore'):
        inner = (w1 + w2) / (w1 / s[:-1] + w2 / s[1:])
    m[1:-1] = np.where(s[:-1] * s[1:] > 0, inner, 0)
    at = np.clip(at, x[0], x[-1])
    i = np.clip(np.searchsorted(x, at, 'right') - 1, 0, len(x) - 2)
    t = ((at - x[i]) / h[i]).reshape(shape)
    hh = h[i].reshape(shape)
    return ((1 + 2 * t) * (1 - t) ** 2 * y[i] + t * (1 - t) ** 2 * hh * m[i] + t * t * (3 - 2 * t) * y[i + 1] + t * t * (t - 1) * hh * m[i + 1])


_L = np.random.default_rng(5).random((64, 64, 64)).astype(np.float32)
_A = np.array([[0.36, 0.48, -0.80], [-0.80, 0.60, 0.0], [0.48, 0.64, 0.60]])


def noise(p, size, seed=0, octaves=3):
    total, weight, amount = 0.0, 0.0, 1.0
    p = (p @ _A) if np.ndim(size) == 0 else p
    scale = 1.0 / np.broadcast_to(np.asarray(size, float), (3,))
    for o in range(octaves):
        q = p * scale * 2 ** o + seed * 7.31 + o * 3.7
        c = np.floor(q).astype(np.int64)
        t = q - c
        t = t * t * (3 - 2 * t)
        c &= 63
        n = (c + 1) & 63
        x0, y0, z0, x1, y1, z1 = c[..., 0], c[..., 1], c[..., 2], n[..., 0], n[..., 1], n[..., 2]
        tx, ty, tz = t[..., 0], t[..., 1], t[..., 2]
        a = _L[x0, y0, z0] * (1 - tx) + _L[x1, y0, z0] * tx
        b = _L[x0, y1, z0] * (1 - tx) + _L[x1, y1, z0] * tx
        e = _L[x0, y0, z1] * (1 - tx) + _L[x1, y0, z1] * tx
        f = _L[x0, y1, z1] * (1 - tx) + _L[x1, y1, z1] * tx
        total = total + ((a * (1 - ty) + b * ty) * (1 - tz) + (e * (1 - ty) + f * ty) * tz) * amount
        weight += amount
        amount *= 0.55
    return np.clip((total / weight - 0.5) * 1.7 + 0.5, 0, 1)


# -- Flat shapes: distance in cm, negative inside.
def rect(a0, b0, a1, b1, r=0.0):
    ca, cb, ha, hb = (a0 + a1) / 2, (b0 + b1) / 2, abs(a1 - a0) / 2 - r, abs(b1 - b0) / 2 - r
    def far(a, b):
        da, db = np.abs(a - ca) - ha, np.abs(b - cb) - hb
        return np.hypot(np.maximum(da, 0), np.maximum(db, 0)) + np.minimum(np.maximum(da, db), 0) - r
    return far


def octagon(ca, cb, ha, hb, cut):
    """A rectangle with its corners cut: the game's own shape."""
    def far(a, b):
        da, db = np.abs(a - ca) - ha, np.abs(b - cb) - hb
        return np.maximum(np.maximum(da, db), (da + db + cut) / 1.41421)
    return far


def line(points, width=0.0):
    points = np.asarray(points, float)
    def far(a, b):
        out = None
        for p, q in zip(points[:-1], points[1:]):
            v = q - p
            t = np.clip(((a - p[0]) * v[0] + (b - p[1]) * v[1]) / max(v @ v, 1e-9), 0, 1)
            d = np.hypot(a - p[0] - t * v[0], b - p[1] - t * v[1])
            out = d if out is None else np.minimum(out, d)
        return out - width / 2
    return far


def poly(points):
    points = np.asarray(points, float)
    def far(a, b):
        d = np.full(a.shape, 1e9)
        inside = np.zeros(a.shape, bool)
        for p, q in zip(points, np.roll(points, -1, 0)):
            v = q - p
            t = np.clip(((a - p[0]) * v[0] + (b - p[1]) * v[1]) / max(v @ v, 1e-9), 0, 1)
            d = np.minimum(d, np.hypot(a - p[0] - t * v[0], b - p[1] - t * v[1]))
            c = (p[1] > b) != (q[1] > b)
            with np.errstate(divide='ignore', invalid='ignore'):
                inside ^= c & (a < v[0] * (b - p[1]) / (v[1] if v[1] else 1e-9) + p[0])
        return np.where(inside, -d, d)
    return far


def cover(d, soft=0.12):
    return np.clip(0.5 - d / soft, 0, 1)


# -- Rotations: turn(a, b, degrees) carries direction a toward direction b.
def turn(a, b, degrees):
    a = np.asarray(a, float) / np.linalg.norm(a)
    b = np.asarray(b, float)
    b = b - a * (a @ b)
    b /= np.linalg.norm(b)
    c, s = np.cos(np.radians(degrees)), np.sin(np.radians(degrees))
    return np.eye(3) + (c - 1) * (np.outer(a, a) + np.outer(b, b)) + s * (np.outer(b, a) - np.outer(a, b))


class Grid:
    """One lofted part: points (rows, columns, 3) in the bind pose with their own two coordinates."""
    def __init__(self, name, points, u, v, closed=True, group=None, flip=False):
        self.name, self.p, self.closed = name, np.asarray(points, float), closed
        self.u, self.v = np.broadcast_to(u, self.p.shape[:2]).astype(float), np.broadcast_to(v, self.p.shape[:2]).astype(float)
        self.group = group or name
        self.flip = flip
        self.posed = self.p

    def normals(self, p=None):
        p = self.posed if p is None else p
        if self.closed:
            du = np.roll(p, -1, 1) - np.roll(p, 1, 1)
        else:
            du = np.gradient(p, axis=1)
        dv = np.gradient(p, axis=0)
        n = np.cross(du, dv)
        length = np.linalg.norm(n, axis=2, keepdims=True)
        n = n / np.maximum(length, 1e-12)
        # Poles: borrow from the next ring.
        for r, q in ((0, 1), (-1, -2)):
            bad = length[r, :, 0] < 1e-7
            if bad.any():
                m = n[q].mean(0)
                n[r, bad] = m / max(np.linalg.norm(m), 1e-9)
        return -n if self.flip else n

    def quads(self):
        r, c = self.p.shape[:2]
        i = np.arange(r * c).reshape(r, c)
        if self.closed:
            i = np.concatenate([i, i[:, :1]], 1)
        a, b, d, e = i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]
        return np.concatenate([np.stack([a, b, d], -1).reshape(-1, 3), np.stack([a, d, e], -1).reshape(-1, 3)])


def raster(flat, depth, w, h):
    near, number = np.full(w * h, np.inf), np.full(w * h, -1, np.int64)
    low = np.maximum(np.ceil(flat.min(1) - 0.5), 0).astype(np.int64)
    high = np.minimum(np.floor(flat.max(1) - 0.5), [w - 1, h - 1]).astype(np.int64)
    a, b, c = flat[:, 0], flat[:, 1], flat[:, 2]
    double = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
    size = (high - low + 1)
    good = (size > 0).all(1) & (np.abs(double) > 1e-9)
    size = size.max(1)
    last = 0
    for k in (1, 2, 3, 4, 6, 8, 12, 18, 28, 48, 100, 220, 600, 2000):
        index = np.nonzero(good & (size > last) & (size <= k))[0]
        last = k
        room = max(1, 3_000_000 // (k * k))
        for s in range(0, len(index), room):
            i = index[s:s + room]
            g = np.arange(k)
            x = (low[i, 0][:, None, None] + g[None, None, :])
            y = (low[i, 1][:, None, None] + g[None, :, None])
            fx, fy = x + 0.5, y + 0.5
            A, B, C, D = a[i][:, None, None], b[i][:, None, None], c[i][:, None, None], double[i][:, None, None]
            w1 = ((fx - A[..., 0]) * (C[..., 1] - A[..., 1]) - (fy - A[..., 1]) * (C[..., 0] - A[..., 0])) / D
            w2 = ((B[..., 0] - A[..., 0]) * (fy - A[..., 1]) - (B[..., 1] - A[..., 1]) * (fx - A[..., 0])) / D
            ok = (w1 >= -1e-6) & (w2 >= -1e-6) & (w1 + w2 <= 1 + 1e-6) & (x < w) & (y < h)
            z = depth[i][:, None, None, :]
            z = z[..., 0] * (1 - w1 - w2) + z[..., 1] * w1 + z[..., 2] * w2
            pix = np.broadcast_to(y * w + x, ok.shape)[ok]
            z, who = z[ok], np.broadcast_to(i[:, None, None], ok.shape)[ok]
            np.minimum.at(near, pix, z)
            win = z <= near[pix]
            number[pix[win]] = who[win]
    return near.reshape(h, w), number.reshape(h, w)


def spread(count):
    i = np.arange(count) + 0.5
    z = 1 - 2 * i / count
    t = np.pi * (1 + 5 ** 0.5) * i
    r = np.sqrt(1 - z * z)
    return np.stack([r * np.cos(t), r * np.sin(t), z], 1)


def basis(ahead, up=(0, 0, 1)):
    """Screen right and up for a look along `ahead`, in the engine's left-handed space (x to the wearer's left, y ahead, z up)."""
    ahead = np.asarray(ahead, float) / np.linalg.norm(ahead)
    right = np.cross(ahead, np.asarray(up, float))
    # x is mirrored against a right-handed world, so the cross product is turned round.
    right = -right / np.linalg.norm(right)
    over = np.cross(right, ahead)
    over = over * np.sign(over @ np.asarray(up, float))
    return right, over, ahead


def join(parts):
    points = np.concatenate([g.posed.reshape(-1, 3) for g in parts])
    normals = np.concatenate([g.normals().reshape(-1, 3) for g in parts])
    offset, tris, who = 0, [], []
    for k, g in enumerate(parts):
        q = g.quads()
        tris.append(q + offset)
        who.append(np.full(len(q), k))
        offset += g.p.shape[0] * g.p.shape[1]
    return points, normals, np.concatenate(tris), np.concatenate(who)


def coarse(parts, stride=3):
    """The same surfaces with fewer triangles, to cast shade."""
    points, tris, offset = [], [], 0
    for g in parts:
        if hasattr(g, 'tri'):
            points.append(g.posed.reshape(-1, 3))
            tris.append(g.quads() + offset)
            offset += len(points[-1])
            continue
        r = np.unique(np.r_[np.arange(0, g.p.shape[0], stride), g.p.shape[0] - 1])
        c = np.arange(0, g.p.shape[1], stride if g.p.shape[1] > 60 else 1)
        if not g.closed:
            c = np.unique(np.r_[c, g.p.shape[1] - 1])
        small = Grid(g.name, g.posed[np.ix_(r, c)], 0.0, 0.0, g.closed)
        points.append(small.p.reshape(-1, 3))
        tris.append(small.quads() + offset)
        offset += len(points[-1])
    return np.concatenate(points), np.concatenate(tris)


def sky(points, normals, tris, count=40, size=230, ground=True, caster=None):
    caster, tris = (points, tris) if caster is None else caster
    lit, total = np.zeros(len(points)), np.zeros(len(points))
    for d in spread(count):
        f = normals @ d
        # The engine's sky light is already darker from below: told a second time here, every upright surface was a third too
        # dark in the shade.
        weight = 1.0 if d[2] > 0 else 0.75
        use = np.nonzero(f > 0.03)[0]
        total[use] += f[use]
        if ground and d[2] < -0.15:
            weight = 0.6
        side, up, _ = basis(d, (0, 0, 1) if abs(d[2]) < 0.9 else (1, 0, 0))
        flat = np.stack([caster @ side, caster @ up], 1)
        low = flat.min(0)
        zoom = (size - 2) / (flat.max(0) - low).max()
        near, _ = raster(((flat - low) * zoom + 1)[tris], -(caster @ d)[tris], size, size)
        q = points[use] + normals[use] * 0.35
        at = np.clip(((np.stack([q @ side, q @ up], 1) - low) * zoom + 1).astype(int), 0, size - 1)
        free = -(q @ d) <= near[at[:, 1], at[:, 0]] + 0.8 / zoom + 0.05
        lit[use] += f[use] * free * weight
    return np.where(total > 0, lit / np.maximum(total, 1e-6), 1.0)
