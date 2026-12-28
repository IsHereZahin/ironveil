"""Builds the figure from stations.json: grids, clothes laid on them, poses."""
import json
import os
import numpy as np
from CharacterCurves import *

L, F, U = np.eye(3)
SKIN_UP = {}
# The corners in which a sleeve ends on its knitted band, and which of them each step of detail keeps.
WRIST = tuple(range(24)), tuple(k for k in range(24) if k % 3 < 2), tuple(range(0, 24, 3)), tuple(range(0, 24, 4))


def table(rows, keys):
    return np.array([[r[k] for k in keys] for r in rows], float)


def section(t, hw, hf, hb, nf, nb):
    s, c = np.sin(t), np.cos(t)
    n = np.where(c >= 0, nf, nb)
    h = np.where(c >= 0, hf, hb)
    return hw * np.sign(s) * np.abs(s) ** (2 / n), h * np.sign(c) * np.abs(c) ** (2 / n)


def evenly(sides, first=0.0):
    """So many angles evenly round a loft."""
    return tuple(first + np.arange(sides) * 360 / sides)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def between(field, r, c):
    """A field over a closed loft between its points, at rows r and columns c (fractions allowed)."""
    r0 = np.minimum(r.astype(int), len(field) - 2)
    c0 = np.floor(c).astype(int)
    fr, fc, n = (r - r0)[..., None], (c - c0)[..., None], field.shape[1]
    return (field[r0, c0 % n] * (1 - fc) + field[r0, (c0 + 1) % n] * fc) * (1 - fr) + (field[r0 + 1, c0 % n] * (1 - fc) + field[r0 + 1, (c0 + 1) % n] * fc) * fr


class Figure:
    def __init__(self, path=os.path.join(os.path.dirname(os.path.abspath(__file__)), 'CharacterStations.json'), bare=False):
        self.d = d = json.load(open(path))
        self.J = {k: np.array(v, float) if isinstance(v, list) else v for k, v in d['joints'].items()}
        a = np.radians(self.J['arm_out_deg'])
        self.S = self.J['upperarm_l']
        self.arm = np.array([np.sin(a), 0, -np.cos(a)])
        self.out = np.array([np.cos(a), 0, np.sin(a)])
        b = np.radians(self.J['elbow_bend_deg'])
        self.E = self.S + self.arm * self.J['upperarm_len']
        self.fore = np.cos(b) * self.arm + np.sin(b) * F
        self.fore_f = np.cos(b) * F - np.sin(b) * self.arm
        self.W = self.E + self.fore * self.J['lowerarm_len']
        self.bare = bare
        self.band_top = [r['z'] for r in d['worn']['jacket']['stations'] if r['at'] == 'band, top'][0] + 0.5
        self.boot_top = [r['z'] for r in d['worn']['boot']['stations'] if r['at'] == 'top'][0]
        self.build()

    # -- Lofts.
    def relief(self, part, t, l, radius, side):
        """Bumps and folds of a part, in cm, at angles t (degrees) and lengths l."""
        h = np.zeros(np.shape(t))
        for b in self.d['bumps']:
            if b['part'] != part:
                continue
            for sign in ((1, -1) if b['mirror'] else (1,)):
                dt = (t - sign * b['t'] + 180) % 360 - 180
                h += b['lift'] * np.exp(-(dt / b['st']) ** 2 - ((l - b['l']) / b['sl']) ** 2)
        if self.bare:
            return h
        for f in self.d['folds']:
            if f['part'] != part:
                continue
            signs = (1, -1) if part in ('jacket', 'seat') else (1,)
            for sign in signs:
                here = side if side else ('left' if sign > 0 else 'right')
                if f['side'] != 'both' and f['side'] != here:
                    continue
                # The two sides are cousins, not twins.
                shift = 0.0 if here == 'left' else 1.3 * np.sin(f['t0'] * 1.7 + f['l0'])
                k = np.radians(radius)
                middle = (f['t0'] + f['t1']) / 2
                dt = (sign * t - middle + 180) % 360 - 180
                a, a0, a1 = dt * k, (f['t0'] - middle) * k, (f['t1'] - middle) * k
                l0, l1 = f['l0'] + shift, f['l1'] + shift * 0.4
                along = np.stack([a1 - a0, np.full(np.shape(a0), l1 - l0)]) if np.ndim(a0) else np.array([a1 - a0, l1 - l0])
                length = np.sqrt(along[0] ** 2 + along[1] ** 2)
                ux, uy = along[0] / length, along[1] / length
                s = ((a - a0) * ux + (l - l0) * uy) / length
                c = -(a - a0) * uy + (l - l0) * ux - f['bow'] * 4 * np.clip(s * (1 - s), 0, 1)
                fade = np.where((s > 0) & (s < 1), np.sin(np.pi * np.clip(s, 0, 1)) ** 0.7, 0)
                w = f['w'] * (0.75 + 0.5 * np.clip(s, 0, 1))
                h += f['depth'] * fade * (np.exp(-(c / w) ** 2) - 0.6 * np.exp(-((c + f['valley'] * 1.7 * w) / (1.1 * w)) ** 2))
        return h

    def loft(self, name, rows, count, sides, relief=None, side='', plan=None, group=None, lay=None, calm=None):
        keys = ('z', 'cx', 'cy', 'hw', 'hd', 'sq')
        q = table(rows, keys)
        # Even steps along the path through the stations, so turned-under hems keep their rings.
        path = np.r_[0, np.cumsum(np.maximum(np.hypot(np.diff(q[:, 0]), np.diff(q[:, 3]) * 0.7), 1e-3))]
        at = np.linspace(0, path[-1], count)
        s = np.stack([pchip(path, q[:, i], at) for i in range(6)], 1)
        t = np.arange(sides) * 2 * np.pi / sides
        x, y = section(t[None], s[:, 3:4], s[:, 4:5], s[:, 4:5], s[:, 5:6], s[:, 5:6])
        deg = np.degrees(t)
        z = np.repeat(s[:, :1], sides, 1)
        y = y + s[:, 2:3]
        if plan is not None:
            x = x * np.interp(y, plan['y'], plan['by'])
        p = np.stack([x + s[:, 1:2], y, z], -1)
        g = Grid(name, p, deg[None], s[:, :1], group=group)
        # What is sewn or painted on goes by the cloth before its folds, or every line would waver with them.
        g.base = p
        if relief:
            r = (s[:, 3:4] + s[:, 4:5]) / 2
            h = self.relief(relief, np.broadcast_to(deg[None], x.shape), z, r, side)
            if calm is not None:
                h = h * calm(p)
            g.p = p + g.normals(p) * h[..., None]
        if lay is not None:
            g.p = g.p + g.normals(g.p) * lay(g)[..., None]
        g.posed = g.p
        return g

    def tube(self, q, path, at, t):
        """Points of an arm's loft at places `at` along the path through its stations (rows, or rows x columns) and angles t."""
        s = [pchip(path, q[:, i], at) for i in range(6)]
        o, f = section(t[None], s[3], s[4], s[4], s[5], s[5])
        length = self.J['upperarm_len']
        bend = step(length - 5, length + 5, s[0])[..., None]
        ahead = self.arm * (1 - bend) + self.fore * bend
        ahead = ahead / np.linalg.norm(ahead, axis=-1, keepdims=True)
        front = F - ahead * (ahead @ F)[..., None]
        front = front / np.linalg.norm(front, axis=-1, keepdims=True)
        middle = self.S + self.arm * np.minimum(s[0], length)[..., None] + self.fore * np.maximum(s[0] - length, 0)[..., None]
        return middle + self.out * (o + s[1])[..., None] + front * (f + s[2])[..., None], s

    def limb(self, name, rows, count, sides, group=None):
        q = table(rows, ('s', 'out', 'fore', 'hw', 'hd', 'sq'))
        path = np.r_[0, np.cumsum(np.maximum(np.hypot(np.diff(q[:, 0]), np.diff(q[:, 3]) * 0.7), 1e-3))]
        t = np.arange(sides) * 2 * np.pi / sides
        p, s = self.tube(q, path, np.linspace(0, path[-1], count)[:, None], t)
        g = Grid(name, p, np.degrees(t)[None], s[0], group=group)
        g.base = g.posed = p
        return g

    # -- Sleeve and jacket are one skin: they share the ring the sleeve is sewn in at.
    def hole_far(self, p):
        """How far a place on the jacket lies outside the wearer's left armhole, cm (roughly, as seen from the side)."""
        h = self.d['worn']['armhole']
        (y, z), (hy, hz) = h['at'], h['half']
        far = (np.sqrt(((p[..., 1] - y) / hy) ** 2 + ((p[..., 2] - z) / hz) ** 2) - 1) * min(hy, hz)
        return np.where(p[..., 0] > 9, far, 99.0)

    def calm(self, p):
        """No folds at the armholes, where both sides have to be alike."""
        return step(0.3, 4.5, np.minimum(self.hole_far(p), self.hole_far(p * [-1, 1, 1])))

    def armhole(self, jacket, sides):
        """The armhole on the wearer's left: for each of the sleeve's columns its place on the jacket (row, column)."""
        h = self.d['worn']['armhole']
        t = np.arange(sides) * 2 * np.pi / sides
        y, z = h['at'][0] + h['half'][0] * np.cos(t), h['at'][1] + h['half'][1] * np.sin(t)
        half = jacket.p.shape[1] // 2 + 1
        r = np.interp(-z, -jacket.base[:, 0, 2], np.arange(len(jacket.base)))
        c = np.array([np.interp(-b, -between(jacket.base, np.full(half, a), np.arange(half))[:, 1], np.arange(half)) for a, b in zip(r, y)])
        return r, c

    def elbow_patch(self, t, s):
        """How far a place on a sleeve lies outside the patch on its elbow, cm."""
        k = self.d['gear']['elbow_patch']
        return octagon(0, k['s'], *k['half'], k['cut'])(np.radians((t - k['t'] + 180) % 360 - 180) * 5.8, s)

    def knee_pad(self, t, z):
        """How far a place on a trouser leg lies outside the pad on its knee, cm."""
        k = self.d['gear']['knee_pad']
        return octagon(0.0, k['z'], *k['half'], k['cut'])(np.radians((t + 180) % 360 - 180) * 8.0, z)

    def thigh_strap(self, t, z):
        """How far a place on the right trouser leg lies outside the holster's webbing: two straps round the thigh and one down
        from the belt; and how far they stand off the cloth. At the holster they run out to its back."""
        round_ = np.min([np.abs(z - at - 0.6 * np.sin(np.radians(t))) for at in self.d['gear']['holster']['strap_z']], axis=0) - self.d['gear']['holster']['strap_width'] / 2
        down = np.maximum(np.abs(np.radians(t - 78.0)) * 9.2 - 1.3, 81.0 - z)
        out = step(34, 62, t) * step(166, 134, t) * np.interp(t, [62, 128], [0.55, 1.25])
        return np.minimum(round_, down), self.d['gear']['holster']['strap_proud'] + out * (round_ < down)

    def sleeve(self, jacket, band, side):
        w = self.d['worn']['sleeve']
        q = table(w['stations'], ('s', 'out', 'fore', 'hw', 'hd', 'sq'))
        path = np.r_[0, np.cumsum(np.maximum(np.hypot(np.diff(q[:, 0]), np.diff(q[:, 3]) * 0.7), 1e-3))]
        sides, first, rest = 180, 54, 250
        t = np.arange(sides) * 2 * np.pi / sides
        jacket.holes = hole = self.armhole(jacket, sides)
        ring = between(jacket.p, *hole)
        # Its cap runs from the armhole to the arm's own loft, further down below the arm than over the shoulder.
        turn_ = np.sin(t)
        own = np.interp(np.where(turn_ > 0, turn_ * w['cap_over'] + (1 - turn_) * w['cap_side'], -turn_ * w['cap_under'] + (1 + turn_) * w['cap_side']), q[:, 0], path)
        there, s = self.tube(q, path, own[None], t)
        near, _ = self.tube(q, path, own[None] + 0.2, t)
        down = (near - there)[0]
        down /= np.linalg.norm(down, axis=1, keepdims=True)
        # It leaves the jacket partly in the jacket's own direction, partly in the arm's; in the armpit in the arm's alone, over
        # the shoulder nearly in the jacket's, or a notch parts the two.
        out = between(jacket.normals(jacket.p), *hole)
        along = np.roll(ring, -1, 0) - np.roll(ring, 1, 0)
        into = np.cross(out, along)
        into /= np.linalg.norm(into, axis=1, keepdims=True)
        into *= np.sign((into * (ring.mean(0) - ring)).sum(1, keepdims=True))
        share = np.interp(turn_, [-1, 0, 1], [1, w['cap_follows_the_arm'], w['cap_follows_the_arm_above']])[:, None]
        begin = into * (1 - share) + down * share
        begin /= np.linalg.norm(begin, axis=1, keepdims=True)
        size = np.linalg.norm(there[0] - ring, axis=1)[:, None]
        u = np.linspace(0, 1, first, endpoint=False)[:, None, None]
        cap = (1 + 2 * u) * (1 - u) ** 2 * ring + u * (1 - u) ** 2 * size * begin + u * u * (3 - 2 * u) * there[0] + u * u * (u - 1) * size * down
        arm, s2 = self.tube(q, path, own[None] + (path[-1] - own[None]) * np.linspace(0, 1, rest)[:, None], t)
        long = np.concatenate([s[0] - (1 - u[..., 0]) * size[:, 0], s2[0]])
        p = np.concatenate([cap, arm])
        g = Grid('sleeve', p, np.degrees(t)[None], long, group='sleeve')
        g.base = p
        r = np.concatenate([np.broadcast_to((s[3] + s[4]) / 2, (first, sides)), (s2[3] + s2[4]) / 2])
        fade = step(0.2, 3.0, np.linalg.norm(p - ring, axis=2))
        h = self.relief('sleeve', np.broadcast_to(np.degrees(t)[None], long.shape), long, r, side) * fade
        end = self.d['yoke']['sleeve_end']
        patch = self.elbow_patch(g.u, long)
        h = h + self.d['yoke']['lift'] * step(0.15, -0.15, long - end) * fade + 0.22 * step(0.2, -0.2, patch)
        last = w['stations'][-1]['s']
        g.p = p + g.normals(p) * (h * step(last, last - 1.5, long))[..., None]
        # It ends on the knitted band's outer face, corner on corner with the band's own sides.
        (upper, lower), corners = band.steps[0][0][:2], np.array(band.steps[0][1])
        share = (last - band.v[upper, 0]) / (band.v[lower, 0] - band.v[upper, 0])
        ring = band.p[upper, corners] * (1 - share) + band.p[lower, corners] * share
        away = lambda angles: np.abs((angles - 262 + 180) % 360 - 180)
        first_, n = int(np.argmin(away(band.u[0, corners]))), len(corners)
        at = first_ + np.interp((np.arange(sides) - np.argmin(away(g.u[0]))) % sides, np.round(np.arange(n + 1) * sides / n), np.arange(n + 1))
        i, k = np.floor(at).astype(int), (at % 1)[:, None]
        rim = ring[i % n] * (1 - k) + ring[(i + 1) % n] * k
        g.p = g.p + (rim - g.p[-1]) * step(last - 2.0, last, long)[..., None]
        g.p[-1] = rim
        g.posed = g.p
        return g

    # -- The trousers: two legs that share the rise, the seam from the waist in front under the fork to the waist behind.
    def leg_ring(self, z, a):
        """The trouser leg's outline at height z in the direction a (radians, from the leg's own middle). Going up it widens
        into the hips; where x falls below zero it is beyond the body's middle."""
        w = self.d['worn']
        leg, hip = (table(w[k]['stations'], ('z', 'cx', 'cy', 'hw', 'hd', 'sq')) for k in ('trouser', 'seat'))
        lx, ly, lw, ld, ls = (pchip(leg[:, 0], leg[:, i], z) for i in range(1, 6))
        hx, hy, hw, hd, hs = (pchip(hip[:, 0], hip[:, i], z) for i in range(1, 6))
        dx, dy = np.sin(a), np.cos(a)
        own = 1 / ((np.abs(dx) / lw) ** ls + (np.abs(dy) / ld) ** ls) ** (1 / ls)
        # Where the direction leaves the hips' outline, by halving.
        low, high = np.zeros(np.shape(own)), np.full(np.shape(own), 60.0)
        for _ in range(24):
            mid = (low + high) / 2
            inside = (np.abs(lx + dx * mid - hx) / hw) ** hs + (np.abs(ly + dy * mid - hy) / hd) ** hs < 1
            low, high = np.where(inside, mid, low), np.where(inside, high, mid)
        # Behind they part low and at once, or the cloth would go into the cleft.
        fork, up = w['seat']['out_of_the_legs']
        k = step(fork, up + (w['seat']['behind_by'] - up) * step(0.3, -0.5, dy), z)
        far = own * (1 - k) + low * k
        return lx + dx * far, ly + dy * far

    def rise(self, top, foot):
        """The seam between the legs: at each height the directions in which the outline crosses the body's middle, behind and
        in front, from the waist down to the fork."""
        a = np.radians(np.linspace(180, 360, 721))
        out = []
        for z in np.linspace(top, foot, 300):
            x = self.leg_ring(np.full(a.shape, z), a)[0]
            over = np.nonzero(x < 0)[0]
            if not len(over):
                break
            cross = lambda i, j: a[i] + (a[j] - a[i]) * x[i] / (x[i] - x[j])
            out.append((cross(over[0] - 1, over[0]), cross(over[-1] + 1, over[-1]), z))
        return np.array(out)

    def trouser(self, side, boot, count=330, sides=200):
        w = self.d['worn']['trouser']
        top, foot = self.d['worn']['seat']['stations'][0]['z'], self.d['worn']['seat']['out_of_the_legs'][0]
        rise = self.rise(top, foot)
        # Its first ring: round the waist from the middle in front to the middle behind, down the seam and up again in front.
        waist = np.linspace(rise[0, 1] - 2 * np.pi, rise[0, 0], 200)
        ring = np.concatenate([np.stack([waist, np.full(200, top)], 1), rise[1:, [0, 2]], rise[::-1][:, [1, 2]]])
        seam = np.arange(len(ring)) >= 199
        seam[0] = True
        x, y = self.leg_ring(ring[:, 1], ring[:, 0])
        spots = np.stack([np.where(seam, 0, x), y, ring[:, 1]], 1)
        far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(spots, axis=0), axis=1))]
        at = np.linspace(0, far[-1], sides, endpoint=False)
        # The corner behind and the fork are columns of their own.
        corners = []
        for corner in (far[199], far[199 + len(rise) - 1]):
            corners.append(int(np.argmin(np.abs(at - corner))))
            at[corners[-1]] = corner
        a0, z0 = np.interp(at, far, ring[:, 0]), np.interp(at, far, ring[:, 1])
        on_seam = (at >= far[199] - 1e-6) | (at == 0)
        # Below they stand round the leg, half where they come from and half evenly.
        even = a0[0] + np.radians(w['spread_deg']) + np.arange(sides) * 2 * np.pi / sides
        a1 = a0 + (even - a0) * 0.5
        first, low = int(count * 0.42), w['joined_from']
        f = np.linspace(0, 1, first, endpoint=False)[:, None]
        q = table(w['stations'], ('z', 'hw'))
        q = np.concatenate([[[low, pchip(q[:, 0], q[:, 1], np.array([low]))[0]]], q[q[:, 0] < low]])
        path = np.r_[0, np.cumsum(np.maximum(np.hypot(np.diff(q[:, 0]), np.diff(q[:, 1]) * 0.7), 1e-3))]
        below = pchip(path, q[:, 0], np.linspace(0, path[-1], count - first))[:, None]
        a = np.concatenate([a0 + (a1 - a0) * f, np.broadcast_to(a1, (count - first, sides))])
        z = np.concatenate([z0 + (low - z0) * f, np.broadcast_to(below, (count - first, sides))])
        x, y = self.leg_ring(z, a)
        x[0, on_seam] = 0
        p = np.stack([np.maximum(x, 0), y, z], -1)
        # Its last ring is the boot's rim, begun where the boot's own seam runs up.
        cx, cy = (w['stations'][-1][k] for k in ('cx', 'cy'))
        about = lambda v: np.arctan2(v[:, 0] - cx, v[:, 1] - cy)
        rim, n = boot.p[0], boot.p.shape[1]
        at = np.unwrap(about(rim))
        hem = np.interp(np.unwrap(about(p[-1])), np.concatenate([at + k * 2 * np.pi for k in (-2, -1, 0, 1, 2)]), np.concatenate([np.arange(n) + k * n for k in (-2, -1, 0, 1, 2)]))
        seam_at = int(np.argmin(np.abs((boot.u[0] - 270 + 180) % 360 - 180)))
        hem = hem + (seam_at - hem[corners[1]] + n / 2) % n - n / 2
        rim = between(boot.p, np.zeros(sides), hem)
        p = p + (rim - p[-1]) * step(w['stations'][-1]['z'] + 4.0, w['stations'][-1]['z'], z)[..., None]
        g = Grid('trouser', p, np.degrees(a) % 360, z, group='trousers')
        g.base = p
        g.corners, g.hem = corners, hem
        line_ = p[0, on_seam][::3]
        g.seam_far = np.sqrt(np.min([((p - k) ** 2).sum(-1) for k in line_], axis=0))
        middle = np.stack([pchip(*table(w['stations'], ('z', k)).T, z) for k in ('hw', 'hd')]).mean(0)
        hips = pchip(*table(self.d['worn']['seat']['stations'], ('z', 'cy')).T, z)
        round_ = np.degrees(np.arctan2(p[..., 0], p[..., 1] - hips))
        h = self.relief('trouser', g.u, z, middle, side) + self.relief('seat', round_, z, 14.5, side) * step(76, 84, z)
        g.p = p + g.normals(p) * (h * step(0.2, 4.0, g.seam_far) * step(w['stations'][-1]['z'], w['stations'][-1]['z'] + 1.8, z))[..., None]
        g.p = g.p + g.normals(g.p) * self.trouser_lay(side)(g)[..., None]
        g.p[..., 0] = np.maximum(g.p[..., 0], 0)
        # On the seam both legs are the same, or a slit opens between them.
        g.p[0, on_seam] = p[0, on_seam]
        g.p[-1] = rim
        g.posed = g.p
        g.far = [self.loops(g, (96.2, 89.0, 84.0, 80.5, 76.0, 71.0, 63.0, 56.0, 50.0, 44.5, 38.0, 33.0, 30.0), None), self.loops(g, (96.2, 87.0, 80.5, 71.0, 60.0, 50.0, 41.0, 30.0), None)]
        return g

    # -- Where the harness and the yoke lie on the jacket.
    def lay_webs(self, g):
        """The middle lines of the harness on the bare jacket, for the wearer's left: over the shoulder and round the ribs,
        each from the buckle at the breastbone to the plate between the shoulder blades."""
        h = self.d['harness']
        p, half = g.p, g.p.shape[1] // 2 + 1
        def level(k, name):
            z = np.array(k[name + '_z'], float)
            return np.array(k[name + '_x'], float), z
        over = []
        for k, ahead in ((h['front'], True), (h['back'], False)):
            x, z = level(k, 'over')
            rows = np.nonzero((p[:, 0, 2] > z[0]) & (p[:, 0, 2] < z[-1]))[0]
            branch = [p[np.argmin(np.abs(p[:, 0 if ahead else half - 1, 2] - z[0])), 0 if ahead else half - 1]]
            for r in rows[np.argsort(p[rows, 0, 2])]:
                want, line_ = np.interp(p[r, 0, 2], z, x), p[r, :half]
                widest = int(np.argmax(line_[:, 0]))
                quarter = line_[:widest + 1] if ahead else line_[widest:][::-1]
                if want >= quarter[-1, 0]:
                    break
                i = int(np.searchsorted(quarter[:, 0], want))
                a, b = quarter[max(i - 1, 0)], quarter[i]
                branch.append(a + (b - a) * (want - a[0]) / max(b[0] - a[0], 1e-6))
            over.append(np.array(branch))
        over = np.concatenate([over[0], over[1][::-1]])
        round_ = []
        for c in range(half):
            column = p[:, c]
            k = h['front'] if c < half / 2 else h['back']
            off = column[:, 2] - np.interp(np.abs(column[:, 0]), *level(k, 'round'))
            i = int(np.nonzero(off[:-1] * off[1:] <= 0)[0][-1])
            round_.append(column[i] + (column[i + 1] - column[i]) * off[i] / (off[i] - off[i + 1]))
        out = {}
        for name, line_, width in (('over', over, h['width']), ('round', np.array(round_), h['width'] * h['round_share'])):
            far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line_, axis=0), axis=1))]
            at = np.linspace(0, far[-1], 161)
            line_ = np.stack([np.interp(at, far, line_[:, i]) for i in range(3)], 1)
            # Webbing makes no corners.
            for _ in range(14):
                line_[1:-1] = (line_[:-2] + 2 * line_[1:-1] + line_[2:]) / 4
            out[name] = (line_, width / 2)
        return out

    def strap_far(self, x, y, z):
        """How far a spot of the jacket lies outside the harness webbing (cm)."""
        shape = np.shape(x)
        p = np.stack([np.abs(x), y, z], -1).reshape(-1, 3)
        out = np.full(len(p), 9.0)
        for line_, half in self.webs.values():
            low, high = line_.min(0) - 5, line_.max(0) + 5
            near = np.nonzero(((p > low) & (p < high)).all(1))[0]
            for s in range(0, len(near), 40000):
                i = near[s:s + 40000]
                d2 = (p[i] ** 2).sum(1)[:, None] - 2 * p[i] @ line_.T + (line_ ** 2).sum(1)[None]
                k = np.clip(np.argmin(d2, 1), 1, len(line_) - 2)
                # Across the line, not to its nearest point.
                along = line_[k + 1] - line_[k - 1]
                along /= np.linalg.norm(along, axis=1, keepdims=True)
                v = p[i] - line_[k]
                out[i] = np.minimum(out[i], np.sqrt(np.maximum((v ** 2).sum(1) - (v * along).sum(1) ** 2, 0)) - half)
        return out.reshape(shape)

    def webbing(self, jacket, name, side):
        """A strap of the harness as a band of its own on the finished jacket: it bridges the folds and has clean edges."""
        line_, half = self.webs[name]
        thick = self.d['harness']['thick']
        flat, skin, look = jacket.base.reshape(-1, 3), jacket.p.reshape(-1, 3), jacket.normals(jacket.base).reshape(-1, 3)
        near = np.nonzero((flat[:, 0] > -4) & (flat[:, 2] > 112))[0]
        flat, skin, look = flat[near], skin[near], look[near]
        # The square of the distance less the seeker's own length, the same for every spot it is measured to.
        size = (flat ** 2).sum(1)
        def nearest(q):
            return np.concatenate([np.argmin(size - 2 * q[s:s + 200] @ flat.T, 1) for s in range(0, len(q), 200)])
        along = np.gradient(line_, axis=0)
        along /= np.linalg.norm(along, axis=1, keepdims=True)
        out_ = look[nearest(line_)]
        across = np.cross(out_, along)
        across /= np.linalg.norm(across, axis=1, keepdims=True)
        inner = np.linspace(-(half - 0.16), half - 0.16, 13)
        s = np.r_[-half - 0.05, -half, inner, half, half + 0.05]
        up = np.r_[-0.45, thick * 0.55, np.full(13, thick), thick * 0.55, -0.45]
        q = line_[:, None] + across[:, None] * s[None, :, None]
        i = nearest(q.reshape(-1, 3))
        n = look[i]
        q = q.reshape(-1, 3)
        q = q - n * ((q - flat[i]) * n).sum(1, keepdims=True)
        lift = ((skin[i] - flat[i]) * n).sum(1).reshape(len(line_), -1)
        # It lies on the cloth's high spots.
        wide = lift.max(1)
        pad = np.pad(wide, 4, 'edge')
        wide = np.array([pad[k:k + 9].max() for k in range(len(wide))])
        for _ in range(10):
            wide[1:-1] = (wide[:-2] + 2 * wide[1:-1] + wide[2:]) / 4
        if name == 'over':
            wide = wide + 0.14 * np.interp(np.arange(len(wide)), [0, 26, len(wide) - 27, len(wide) - 1], [1, 0, 0, 1])
        n = n.reshape(len(line_), -1, 3)
        p = q.reshape(n.shape) + n * (wide[:, None] + up[None])[..., None]
        # The two sides meet in a clean mitre on the body's middle.
        p[..., 0] = np.maximum(p[..., 0], 0)
        far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line_, axis=0), axis=1))]
        g = Grid('strap', p, s[None], far[:, None], closed=False)
        g.steps = [(np.unique(np.round(np.linspace(0, 160, k)).astype(int)), (0, 2, 14, 16)) if k else None for k in {'over': (17, 10, 0, 0), 'round': (14, 9, 0, 0)}[name]]
        g.finger, g.half = name, half
        if (g.normals(g.p)[:, 8] * n[:, 8]).sum(-1).mean() < 0:
            g.flip = True
        if side == 'right':
            g.p = g.p * [-1, 1, 1]
            g.flip = not g.flip
        g.posed = g.base = g.p
        return g

    def yoke_far(self, x, y, z, cy):
        """Above the yoke's lower edge is negative."""
        ax = np.abs(x)
        k = self.d['yoke']
        f = np.interp(ax, *np.array(k['front']).T)
        b = np.interp(ax, *np.array(k['back']).T)
        share = step(-2.5, 2.5, y - cy)
        return (b * (1 - share) + f * share) - z

    def jacket_lay(self, g):
        x, y, z = np.moveaxis(g.base, -1, 0)
        cy = -0.6 - 2.0 * step(134, 145, z)
        yoke = self.yoke_far(x, y, z, cy)
        h = self.d['yoke']['lift'] * step(0.15, -0.15, yoke)
        placket = rect(-1.2, self.band_top, 2.6, 150, 0.2)(x, z)
        h += 0.25 * step(0.15, -0.15, placket) * (y > cy)
        h = np.where(z > self.band_top + 0.1, h, 0)
        # The harness carries weight: the cloth gives under the webbing and swells beside it.
        strap = self.strap_far(x, y, z)
        return h - 0.22 * step(0.5, -0.6, strap) + 0.10 * np.exp(-((strap - 1.3) / 0.7) ** 2)

    def trouser_lay(self, side):
        def lay(g):
            t, z = g.u, g.v
            r = 8.0
            a = np.radians((t + 180) % 360 - 180) * r
            h = np.zeros(a.shape)
            knee = self.knee_pad(t, z)
            h += 1.0 * step(0.35, -0.45, knee) - 0.18 * np.exp(-((knee + 2.2) / 0.3) ** 2) * (knee < 0)
            if side == 'left':
                b = np.radians((t - 96 + 180) % 360 - 180) * 9.6
                box = octagon(0, 68.8, 7.4, 8.2, 1.6)(b, z)
                h += 1.25 * step(0.4, -0.7, box) + 0.35 * step(0.15, -0.2, octagon(0, 74.4, 7.7, 3.0, 1.2)(b, z))
            else:
                far, proud = self.thigh_strap(t % 360, z)
                h += proud * step(0.15, -0.15, far)
            return h
        return lay

    def build(self):
        d, w = self.d, self.d['worn']
        self.parts = []
        add = lambda g, rig, side='': (setattr(g, 'rig', rig), setattr(g, 'side', side), self.parts.append(g))[-1]
        if self.bare:
            self.build_bare(add)
            self.build_head(add)
            return
        self.webs = self.lay_webs(self.loft('jacket', w['jacket']['stations'], 420, 380))
        add(self.loft('jacket', w['jacket']['stations'], 420, 380, 'jacket', lay=self.jacket_lay, calm=self.calm), 'torso')
        jacket = self.parts[-1]
        # Its columns stand over the belt's, so that neither looks out between the other's corners.
        # Far off the yoke's colour, which says whose side he is on, comes further down than it does near by.
        jacket.far = [self.loops(jacket, rows, evenly(n)) + self.loops(jacket, worn, evenly(n))[:1] for rows, worn, n in (
            ((147.4, 145.4, 143.2, 138.5, 134.0, 129.0, 122.0, 114.0, 106.5, 102.6, 101.5, 96.4), (147.4, 145.4, 143.2, 139.5, 136.7, 134.0, 124.0, 114.0, 106.5, 102.6, 101.5, 96.4), 16),
            ((147.4, 144.3, 136.0, 127.0, 116.0, 104.0, 101.5, 96.4), (147.4, 144.3, 141.0, 138.0, 134.0, 104.0, 101.5, 96.4), 8))]
        for side in ('left', 'right'):
            for name in self.webs:
                add(self.webbing(jacket, name, side), 'torso', side)
        self.build_collar(add, jacket)
        g = self.loft('gaiter', w['gaiter']['stations'], 60, 120)
        g.p = g.p - [0, 0, 1.0] * (w['gaiter']['tilt'] * np.cos(np.radians(g.u)) * step(142, 149, g.v))[..., None]
        add(g, 'neck')
        for side in ('left', 'right'):
            left = side == 'left'
            def put(g, rig):
                if not left:
                    g.p, g.base = g.p * [-1, 1, 1], g.base * [-1, 1, 1]
                    g.flip = not g.flip
                    g.posed = g.p
                add(g, rig, side)
            foot = []
            for name, count in (('boot', 170), ('sole', 40)):
                g = self.loft(name, w[name]['stations'], count, 200, name if name == 'boot' else None, side, plan=w['boot']['plan'], group=name)
                g.p, g.base = self.foot_shape(g.p, name), self.foot_shape(g.base, name)
                g.posed = g.p
                foot.append(g)
            boot, sole = foot
            # The toe is blunt at every distance, and boot and sole have their corners at the same places.
            ten, six = (270, 312, 340, 20, 48, 90, 128, 162, 198, 232), (270, 335, 25, 90, 150, 210)
            boot.far = [self.loops(boot, (30, 22, 14.2, 9.8, 5.9, 3.2), ten), self.loops(boot, (30, 14, 7.6, 3.2), six)]
            sole.far = [self.loops(sole, (0, 0.12, 0.5, 1), ten, True), self.loops(sole, (0, 0.5, 1), six, True)]
            put(self.trouser(side, boot), 'leg')
            for g in foot:
                put(g, 'foot')
            band = self.limb('wristband', w['wristband']['stations'], 70, 96, group='sleeve')
            # The sleeve ends corner on corner with it, from the corner over the sleeve's seam on.
            corner = lambda step_: tuple(sorted((17 + k) % 24 * 4 for k in WRIST[step_]))
            band.steps = [(self.loops(band, rows, 1)[0], corner(i)) for i, rows in enumerate(((48.2, 50.4, 52.55, -52.75, -49.5), (48.2, 52.7, -52.7, -50.6), (49.1, 52.85)))] + [None]
            sleeve = self.sleeve(jacket, band, 'left')
            # And on the sleeve past the elbow, at last to the wrist.
            end = d['yoke']['sleeve_end']
            sleeve.far = [self.loops(sleeve, rows, None) + self.loops(sleeve, worn, None)[:1] for rows, worn in (
                ((2.2, 6.0, 11.0, 17.5, 23.5, 29.5, 36.0, 36.8, 47.8, 49.3), (2.2, 5.0, 8.2, 12.0, 15.4, 18.6, end - 0.7, end + 0.8, 47.8, 49.3)),
                ((2.2, 6.0, 12.0, 20.0, 29.5, 36.0, 47.8, 49.3), (2.2, 5.0, 8.0, 12.0, 16.0, 18.0, end - 0.7, 49.3)))]
            put(sleeve, 'arm')
            put(band, 'arm')
            glove = self.palm(self.limb('cuff', w['glove_cuff']['stations'], 130, 120, group='glove'))
            # Two of its loops are the edges of the strap round the wrist.
            glove.steps = [self.loops(glove, *one) for one in (((47.5, 51.5, 53.75, 55.45, 57.2, 59.2, 61.2, 63.0, 64.4, 65.5), evenly(14, 262)), ((47.5, 53.75, 55.45, 58.0, 61.0, 63.6, 65.5), evenly(10, 262)),
                                                               ((48.0, 54.6, 58.5, 62.0, 65.5), evenly(8, 262)), ((48.0, 56.0, 65.5), evenly(6, 262)))]
            put(glove, 'arm')
        self.build_belt(add)
        self.build_head(add)

    def palm(self, g):
        """The glove's tube becomes a hand: it ends in the fingers' arc, shortest at the little one, with a low knuckle over
        the root of each, and the balls of the thumb and of the little finger stand out of the palm."""
        h = self.d['hand']
        rel = g.p - self.W
        fore, out, s = rel @ self.fore_f, rel @ self.out, g.v - self.J['upperarm_len'] - self.J['lowerarm_len']
        roots = sorted(((f['root'][1], f['root'][0]) for f in h['fingers'] if f['name'] != 'thumb'))
        across, along = [r[0] for r in roots], [r[1] for r in roots]
        end = np.interp(fore, [across[0] - 1.0, *across, across[-1] + 0.95], [along[0] - 0.35, *along, along[-1] - 0.45]) - max(along)
        shift = end * step(3.0, 9.0, s)
        at = s + shift
        lift = np.zeros(s.shape)
        for a, l in roots:
            lift += h['knuckle_lift'] * np.exp(-((fore - a) / 0.8) ** 2 - ((at - l + 0.3) / 1.0) ** 2)
        lift = lift * step(0.0, 0.8, out)
        for ball in (h['ball_of_the_thumb'], h['ball_of_the_little_finger']):
            (l, a), (sl, sa) = ball['at'], ball['size']
            lift -= ball['lift'] * np.exp(-((at - l) / sl) ** 2 - ((fore - a) / sa) ** 2) * step(0.0, 0.8, -out)
        g.p = g.p + self.fore * shift[..., None] + self.out * lift[..., None]
        g.posed = g.base = g.p
        return g

    def foot_shape(self, p, name):
        p = p.copy()
        x, y, z = p[..., 0] - 11.6, p[..., 1], p[..., 2]
        spring = self.d['worn']['sole']['toe_spring'] * np.clip((y - 10.5) / 10.5, 0, 1.2) ** 2 * np.clip(1 - z / 14, 0, 1)
        drop = -0.5 * step(2, 9, y) * np.clip(1 - np.abs(z - 4) / 8, 0, 1) if name == 'boot' else 0
        arch = 0.0
        if name == 'sole':
            # A heel of its own: the sole is cut away under the waist of the foot.
            arch = 1.15 * step(-0.7, 0.0, y) * step(7.0, 3.6, y) * step(2.2, 0.3, z)
        # The sole's line bends in at the waist and the big toe looks ahead.
        x = x - 0.55 * np.sin(np.clip((y + 6) / 26, 0, 1) * np.pi) * np.clip(1 - z / 16, 0, 1)
        a = np.radians(self.J['toe_out_deg'])
        yy = y + 1.8
        p[..., 0] = 11.6 + x * np.cos(a) + yy * np.sin(a)
        p[..., 1] = -1.8 - x * np.sin(a) + yy * np.cos(a)
        p[..., 2] = z + spring + arch + drop
        return p

    def neck_ring(self, jacket, x, y):
        """Where on the jacket's top a ring round the neck lies, seen from above: (row, column) for each of its points."""
        cy = self.d['worn']['collar']['rings'][0]['cy']
        far, turn_ = np.hypot(x, y - cy), np.arctan2(x, y - cy)
        rows = np.nonzero(jacket.p[:, 0, 2] > 138)[0]
        q, n = jacket.p[rows], jacket.p.shape[1]
        at = np.unwrap(np.arctan2(q[..., 0], q[..., 1] - cy), axis=1)
        out = np.hypot(q[..., 0], q[..., 1] - cy)
        wide = lambda v, whole: np.concatenate([v - whole, v, v + whole])
        r, c = np.zeros(len(x)), np.zeros(len(x))
        for i in range(len(x)):
            column = np.array([np.interp(turn_[i], wide(a, 2 * np.pi), wide(np.arange(n), n)) for a in at])
            size = np.array([np.interp(k, np.arange(-1, n + 1), np.r_[o[-1], o, o[0]]) for k, o in zip(column % n, out)])
            r[i] = np.interp(far[i], np.maximum.accumulate(size), np.arange(len(rows)))
            c[i] = np.interp(r[i], np.arange(len(rows)), column) % n
        near = np.abs(c - np.round(c)) < 1e-3
        return r + rows[0], np.where(near, np.round(c) % n, c)

    def build_collar(self, add, jacket):
        """The stand-up collar and the jacket are one skin: it rises from a ring on the jacket, turns over its lip and goes down
        inside. In front it falls away to nothing, which is its opening."""
        w = self.d['worn']['collar']
        sides, count = 200, 90
        t = np.arange(sides) * 2 * np.pi / sides
        back = (1 - np.cos(t)) / 2
        def ring(r):
            x, y = section(t, r['hw'], r['hd'], r['hd'], 2.05, 2.05)
            return np.stack([x, y + r['cy'], r['z_front'] * (1 - back) + r['z_back'] * back], -1)
        foot, middle, lip, lip_in, foot_in = (ring(r) for r in w['rings'])
        jacket.neck = self.neck_ring(jacket, foot[:, 0], foot[:, 1])
        foot = between(jacket.p, *jacket.neck)
        high = (0.06 + 0.94 * step(*w['opens_over_deg'], np.abs(np.degrees((t + np.pi) % (2 * np.pi) - np.pi))))[:, None]
        inward = lip_in - lip
        middle, lip = foot + (middle - foot) * high, foot + (lip - foot) * high
        top = lip + inward / 2 + [0, 0, 0.28]
        # Two soft dents, where it buckles when the head turns.
        dent = 0.35 * np.exp(-((np.degrees(t) - 118) / 14) ** 2) + 0.3 * np.exp(-((np.degrees(t) - 236) / 16) ** 2)
        middle[:, :2] *= 1 - dent[:, None] / 8.5
        at = np.array([0, 0.30, 0.56, 0.60, 0.64, 1.0])
        l = np.linspace(0, 1, count)
        p = np.stack([pchip(at, np.stack([v[:, k] for v in (foot, middle, lip, top, lip + inward, foot_in)]), l) for k in range(3)], -1)
        p[0] = foot
        g = Grid('collar', p, np.degrees(t)[None], l[:, None])
        if (g.normals(p)[20, :, :2] * (p[20, :, :2] - [0, -2.0])).sum(-1).mean() < 0:
            g.flip = True
        # The piping on its lip lies between two loops of its own.
        g.steps = [self.loops(g, rows, None, True) for rows in ((0, 0.28, 0.56, 0.61, 0.66, 1.0), (0, 0.30, 0.56, 0.64, 1.0), (0, 0.56, 0.64, 1.0), (0, 0.55, 0.75))]
        add(g, 'collar')

    def plate(self, name, centre, right, up, half, cut, thick, eye=None, sides=8, bulge=0.0):
        """An octagon of metal, bevelled, standing on the plane through centre."""
        right, up = np.asarray(right, float), np.asarray(up, float)
        out = np.cross(right, up)
        hx, hy = half
        def ring(inset, z):
            a, b, c = hx - inset, hy - inset, cut - inset * 0.5
            pts = [(a - c, -b), (a, -b + c), (a, b - c), (a - c, b), (-a + c, b), (-a, b - c), (-a, -b + c), (-a + c, -b)]
            fine = []
            for p, q in zip(pts, pts[1:] + pts[:1]):
                for k in range(6):
                    fine.append(np.array(p) * (1 - k / 6) + np.array(q) * k / 6)
            fine = np.array(fine)
            return centre + right * fine[:, :1] + up * fine[:, 1:] + out * z
        rings = [ring(0, -0.6), ring(0, thick * 0.6), ring(0.06, thick * 0.75), ring(0.35, thick), ring(0.6, thick)]
        if eye:
            hx0, hy0, cut0 = hx, hy, cut
            inner = eye[0]
            for inset, z in ((hx0 - inner - 0.3, thick), (hx0 - inner, thick * 0.7), (hx0 - inner, 0.05)):
                rings.append(ring(inset, z))
        # The middle is one point for every side: the last triangles all meet in it, and nothing gapes between them.
        rings.append(np.repeat((centre + out * (0.05 if eye else thick))[None], 48, axis=0))
        dense = []
        for a, b in zip(rings[:-1], rings[1:]):
            for k in range(3):
                dense.append(a * (1 - k / 3) + b * k / 3)
        dense.append(rings[-1])
        g = Grid(name, np.array(dense), np.linspace(0, 360, 48, endpoint=False)[None], np.linspace(0, 1, len(dense))[:, None])
        n = g.normals(g.p)
        if (n[4] @ out).mean() < 0 and (n[12] @ out).mean() < 0:
            g.flip = True
        # Its face is flat and shines as one.
        g.look = g.normals(g.p)
        g.look[9:16 if eye else None] = out
        # Steel keeps its corners at every distance: which rings and sides each step of detail has.
        eight, last = tuple(range(0, 48, 6)), len(dense) - 1
        if eye:
            g.steps = [((0, 3, 9, 15, 21, last), eight), ((0, 9, 15, 21, last), eight), ((0, 9, last), eight), None]
        else:
            g.steps = [((0, 3, 9, last), eight), ((0, 9, last), eight), None, None]
        g.fan = True
        return g

    def block(self, name, centre, right, up, half, thick, sq=4.0, puff=0.5):
        """A soft box on a plane, a pouch: rings from its bottom to its top, closed at both ends, so that everything level on it
        is level at every distance. Its back sinks into what it hangs on."""
        right, up = np.asarray(right, float), np.asarray(up, float)
        out, sunk, sides = np.cross(right, up), 0.8, 120
        # It begins at a corner behind, where its seam runs.
        t = np.radians(225) + np.arange(sides) * 2 * np.pi / sides
        prof = np.array([(0.01, -1.0), (0.84, -1.0), (0.95, -0.975), (1.0, -0.90), (1.0, 0.0), (1.0, 0.90), (0.95, 0.975), (0.84, 1.0), (0.01, 1.0)])
        s = np.stack([pchip(np.arange(9), prof[:, i], np.linspace(0, 8, 49)) for i in (0, 1)], 1)
        x, y = section(t[None], half[0] * s[:, :1], (thick + sunk) / 2 * s[:, :1], (thick + sunk) / 2 * s[:, :1], sq, sq)
        proud = (thick - sunk) / 2 + y + puff * np.clip(1 - (x / half[0]) ** 2, 0, 1) * (1 - s[:, 1:] ** 2) * (y > 0)
        p = np.asarray(centre, float) + right * x[..., None] + up * half[1] * s[:, 1:, None] + out * proud[..., None]
        g = Grid(name, p, x, half[1] * s[:, 1:])
        if (g.normals(g.p)[24] @ out)[60] < 0:
            g.flip = True
        corners, round_ = (0, 30, 60, 90), (0, 22, 30, 37, 53, 60, 67, 90)
        # Its rows and columns are the cloth's own: what is painted on it need not be sought.
        g.fan = True
        g.steps = [((0, 12, 18, 30, 36, 48), round_), ((0, 15, 33, 48), round_), ((0, 15, 33, 48), corners), ((0, 15, 33, 48), corners)]
        return g

    def surface(self, rows, t, z, lift=0.0):
        """A place on a loft by z: its point and the frame (across, up, out)."""
        q = table(rows, ('z', 'cx', 'cy', 'hw', 'hd', 'sq'))[::1]
        def at(tt, zz):
            s = [float(pchip(q[:, 0], q[:, i], np.array([zz]))[0]) for i in range(1, 6)]
            a = np.radians(tt)
            x, y = section(np.array([a]), s[2], s[3], s[3], s[4], s[4])
            return np.array([x[0] + s[0], y[0] + s[1], zz])
        p = at(t, z)
        across, up = at(t + 1, z) - at(t - 1, z), at(t, z + 0.5) - at(t, z - 0.5)
        across, up = across / np.linalg.norm(across), up / np.linalg.norm(up)
        out = np.cross(across, up)
        if out @ (p - [0, p[1] * 0, z]) < 0:
            across = -across
            out = -out
        return p + out * lift, across, up, out

    def angle_at(self, rows, x, z, back=False):
        q = table(rows, ('z', 'cx', 'cy', 'hw', 'hd', 'sq'))
        s = [float(pchip(q[:, 0], q[:, i], np.array([z]))[0]) for i in range(1, 6)]
        t = np.radians(np.linspace(-90, 90, 721))
        far = section(t, s[2], s[3], s[3], s[4], s[4])[0] + s[0]
        a = np.degrees(t[np.argmin(np.abs(far - x))])
        return 180 - a if back else a

    def build_belt(self, add):
        w = self.d['worn']['belt']
        rows = w['stations']
        hi, lo = rows
        belt = [dict(hi, hw=hi['hw'] - 1.2, hd=hi['hd'] - 1.2), dict(hi), dict(hi, z=hi['z'] - 0.2, hw=hi['hw'] + 0.35, hd=hi['hd'] + 0.35),
                dict(lo, z=lo['z'] + 0.2, hw=lo['hw'] + 0.35, hd=lo['hd'] + 0.35), dict(lo), dict(lo, hw=lo['hw'] - 1.4, hd=lo['hd'] - 1.4)]
        drop = lo['z'] - 91.8
        def round_the_hips(g, centre, right, out):
            """A pouch's back lies along the belt from side to side."""
            g.p = g.p - out * (((g.p - centre) @ right) ** 2 / (2 * 13.5))[..., None]
            g.posed = g.p
            return g
        g = self.loft('belt', belt, 60, 260)
        add(g, 'pelvis')
        g.steps = [self.loops(g, rows, evenly(n, 270), True) for rows, n in (((0.03, 0.16, 0.84, 0.97), 24), ((0.03, 0.16, 0.84, 0.97), 16), ((0.03, 0.16, 0.86), 16), ((0.06, 0.16, 0.86), 12))]
        p, a, u, o = self.surface(rows, 0, (rows[0]['z'] + rows[1]['z']) / 2, 0.35)
        add(self.plate('buckle', p, a, u, (2.7, 2.0), 1.1, 0.6, None), 'pelvis')
        p, a, u, o = self.surface(rows, 142, 90.6 + drop, 0.3)
        add(round_the_hips(self.block('pouch', p, a, [0, 0, 1.0], (6.2, 5.2), 3.2), p, a, o), 'pelvis')
        p, a, u, o = self.surface(rows, -56, 91.0 + drop, 0.3)
        add(round_the_hips(self.block('pouch', p, a, [0, 0, 1.0], (4.0, 5.4), 2.7), p, a, o), 'pelvis')
        # Harness steel.
        h = self.d['harness']
        jk = self.d['worn']['jacket']['stations']
        p, a, u, o = self.surface(jk, 180, h['plate']['at'][1], 0.55)
        add(self.plate('plate', p, a, u, (h['plate']['half'],) * 2, h['plate']['cut'], h['plate']['thick'], (h['plate']['eye_half'], h['plate']['eye_cut'])), 'torso')
        p, a, u, o = self.surface(jk, 0, h['buckle']['at'][1], 0.85)
        add(self.plate('buckle', p, a, u, h['buckle']['half'], h['buckle']['cut'], h['buckle']['thick']), 'torso')
        for sign in (1, -1):
            p, a, u, o = self.surface(jk, self.angle_at(jk, sign * h['adjusters']['x'], h['adjusters']['z']), h['adjusters']['z'], 0.75)
            c_, s_ = np.cos(np.radians(-sign * h['adjusters']['turn'])), np.sin(np.radians(-sign * h['adjusters']['turn']))
            add(self.plate('buckle', p, a * c_ + u * s_, u * c_ - a * s_, (2.55, 1.2), 0.5, 0.45, None), 'torso')
        # The coil of line on the left hip.
        rope = self.d['gear']['coil']
        p, a, u, o = self.surface(self.d['worn']['seat']['stations'], rope['t'], rope['z'], 0.6)
        turns = np.linspace(0, 2 * np.pi, 90, endpoint=False)
        for k, (off, rx, rz) in enumerate(rope['rings']):
            # The winding draws the turns together; below it they lie side by side.
            near = np.clip(np.cos(turns), 0, 1) ** 6
            up = np.cos(turns) * rz
            drawn = 1 - rope['tie']['draws_in'] * np.exp(-((up - rope['tie']['z'] + rope['z']) / 2.4) ** 2)
            c = p + np.outer(np.sin(turns) * rx * drawn, a) + np.outer(up, [0, 0, 1]) + np.outer(off * (1 - 0.35 * near) + 0.18 * np.sin(turns * 2 + k), o)
            g = self.cord(np.concatenate([c, c[:1]]), o, rope['cord_radius'], True)
            g.steps = [(np.round(np.linspace(0, 90, n)).astype(int), sides) if n else None for n, sides in ((13, (0, 5, 11)), (9, (0, 5, 11)), (9 if k == 2 else 0, (0, 5, 11)), (0, ()))]
            add(g, 'pelvis')
        for aside, off, low in rope['ends']:
            # Out of the winding, over the turns and down past them; the last bit is whipped, a little thicker, and cut off.
            s = np.linspace(0, 1, 91)
            c = p + np.outer(aside * (1 + 0.8 * s) + 0.25 * np.sin(s * 5), a) + np.outer(rope['tie']['z'] - 1.0 - rope['z'] + s * (low - rope['tie']['z'] + 1.0), [0, 0, 1]) + np.outer(off - 1.0 * step(0.5, 1, s), o)
            thick = rope['cord_radius'] * (0.85 + 0.3 * step(0.86, 0.88, s)) * np.maximum(step(1.0, 0.98, s), 0.02)
            g = self.cord(c, o, thick[:, None, None], False)
            g.steps = [((0, 38, 78, 88, 90), (0, 5, 11)), ((0, 45, 88, 90), (0, 5, 11)), None, None]
            add(g, 'pelvis')
        for band in (rope['tie'], rope['tie']['strap']):
            g = self.block('tie', p + np.array([0, 0, band['z'] - rope['z']]) - o * 0.7, a, [0, 0, 1.0], band['half'], band['thick'], puff=0.1)
            # Without its tie the coil is open at the top, a horseshoe.
            g.steps = [g.steps[2], g.steps[2], g.steps[2] if band is rope['tie'] else None, None]
            add(g, 'pelvis')
        self.build_holster(add)
        self.build_rifle_clip(add)

    def cord(self, c, out, radius, closed):
        """A length of line along the points c; out: a way that is nowhere along it."""
        ahead = np.gradient(c, axis=0)
        if closed:
            ahead[0] = ahead[-1] = c[1] - c[-2]
        ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
        n2 = np.cross(ahead, out)
        n2 /= np.linalg.norm(n2, axis=1, keepdims=True)
        n1 = np.cross(n2, ahead)
        q = np.arange(16) * 2 * np.pi / 16
        ring = c[:, None] + radius * (n1[:, None] * np.cos(q)[None, :, None] + n2[:, None] * np.sin(q)[None, :, None])
        g = Grid('coil', ring, np.degrees(q)[None], np.linspace(0, 40, len(c))[:, None], flip=True)
        if (g.normals(g.p) * (g.p - c[:, None])).sum(-1).mean() < 0:
            g.flip = not g.flip
        return g

    def build_rifle_clip(self, add):
        """What the rifle on the back hangs in, on the harness: a bar behind it with a hook at each end."""
        k = self.d['gear']['rifle_clip']
        turned = np.radians(k['muzzle_up_deg'])
        along, up = np.array([np.cos(turned), 0, np.sin(turned)]), np.array([-np.sin(turned), 0, np.cos(turned)])
        low, high = k['edges']
        for at, half, to in (((low + high) / 2, (high - low) / 2 + 2 * k['hook'], k['bar_to_y']), (low - k['hook'], k['hook'], k['hooks_to_y']), (high + k['hook'], k['hook'], k['hooks_to_y'])):
            middle = np.array([k['grip'][0], k['back_y'], k['grip'][1]]) + along * k['along'] + up * at
            g = self.block('clip', middle, along, up, (k['wide'], half), k['back_y'] - to, puff=0.0)
            g.steps = [g.steps[2], g.steps[2], None, None]
            add(g, 'torso')

    def build_holster(self, add):
        """The holster on the right thigh, moulded on the pistol in it, and its hood."""
        k = self.d['gear']['holster']
        # Round it from the back's outer corner, evenly.
        fine = np.linspace(0, 2 * np.pi, 4001)
        x, y = section(fine, 1.9, 5.6, 5.6, 4.5, 4.5)
        far = np.r_[0, np.cumsum(np.hypot(np.diff(x), np.diff(y)))]
        t = np.interp((np.arange(120) / 120 + 0.375) % 1 * far[-1], far, fine)
        side, along = section(t, 1, 1, 1, 4.5, 4.5)

        def ring(z, inset=0.0):
            """At a height, or at its mouth, which rises to the front."""
            m = k['mouth']
            at = m['slide'] if z is None else z
            front, back = (np.interp(at, *np.array(k[e][::-1]).T) for e in ('front_z_y', 'back_z_y'))
            y = (front + back) / 2 + along * ((front - back) / 2 - inset)
            slide = step(*k['thick']['between_y'], y)
            out = np.where(side < 0, k['thick']['behind'] + (k['thick']['slide'] - k['thick']['behind']) * slide, k['thick']['to_the_leg'])
            high = m['behind'] + (m['slide'] - m['behind']) * step(*m['between_y'], y) if z is None else np.full(120, float(z))
            return np.stack([k['x'] + side * (out - inset), y, high], -1)

        rim, inner, foot = ring(None), ring(None, 0.4), ring(64.4)
        floor = inner - [0, 0, 3.0]
        shut = lambda r: r.mean(0) + (r - r.mean(0)) * 0.02
        rows = [shut(floor), floor, inner - [0, 0, 0.12], rim, *(ring(z) for z in (80.0, 74.0, 69.5, 66.6, 65.0)), foot, shut(foot)]
        at = np.linspace(0, len(rows) - 1, 6 * (len(rows) - 1) + 1)
        i = np.minimum(at.astype(int), len(rows) - 2)
        p = np.stack(rows)[i] * (1 - (at - i))[:, None, None] + np.stack(rows)[i + 1] * (at - i)[:, None, None]
        g = Grid('holster', p, np.degrees(t)[None], np.linspace(0, 1, len(p))[:, None])
        if (g.normals(g.p)[30] * (g.p[30] - g.p[30].mean(0))).sum(-1).mean() < 0:
            g.flip = True
        outer, level = side < -0.9, rim[:, 1]
        nearest = lambda y: int(np.argmin(np.where(outer, np.abs(level - y), 99)))
        corner = lambda s, a: int(np.argmin(np.hypot(side - s, along - a)))
        four = [corner(1, -1), corner(1, 1), corner(-0.94, 0.97), corner(-0.94, -0.97)]
        eight = tuple(sorted(four + [nearest(k['thick']['between_y'][0]), nearest(k['thick']['between_y'][1])]))
        four = tuple(sorted(four))
        g.steps = [((6, 12, 18, 24, 36, 42, 48, 54), eight), ((6, 18, 24, 42, 54), eight), ((12, 18, 42, 54), four), ((12, 18, 42, 54), four)]
        add(g, 'leg', 'right')
        h = k['hood']
        path = np.array(h['path_x_z'], float)
        path = np.stack([np.interp(np.arange(6 * len(path) - 5) / 6, np.arange(len(path)), path[:, i]) for i in (0, 1)], 1)
        way = np.r_[0, np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))]
        ahead = np.gradient(path, way, axis=0)
        ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
        out, a = np.stack([-ahead[:, 1], ahead[:, 0]], 1), np.arange(24) * 2 * np.pi / 24
        x, y = section(a, h['thick'] / 2, h['width'] / 2, h['width'] / 2, 8, 8)
        ring_ = lambda i: np.stack([path[i, 0] + out[i, 0] * x, h['y'] + y, path[i, 1] + out[i, 1] * x], -1)
        g = Grid('hood', np.stack([ring_(i) for i in range(len(path))]), np.degrees(a)[None], way[:, None])
        if (g.normals(g.p) * (g.p - g.p.mean(1, keepdims=True))).sum(-1).mean() < 0:
            g.flip = True
        g.steps = [(tuple(range(0, len(path), 6)), (3, 9, 15, 21)), ((0, 12, 24, 36), (3, 9, 15, 21)), None, None]
        add(g, 'leg', 'right')

    def loops(self, g, rows, sides, share=False):
        """A step of detail: which of a loft's rows, by their lengths (below zero: on the way back, inside) or by their share of
        the whole, and which of its columns, by their angles or evenly so many from its first on."""
        l = np.linspace(0, 1, len(g.p)) if share else np.median(g.v, axis=1)
        turned = int(np.argmax(l)) if min(rows) < 0 else len(l) - 1
        at = tuple(turned + int(np.argmin(np.abs(l[turned:] + k))) if k < 0 else int(np.argmin(np.abs(l[:turned + 1] - k))) for k in rows)
        if sides is None:
            return at, None
        n = g.p.shape[1]
        if isinstance(sides, int):
            return at, tuple(np.arange(sides) * n // sides)
        angle = np.degrees(np.arctan2(np.median(np.sin(np.radians(g.u)), 0), np.median(np.cos(np.radians(g.u)), 0)))
        return at, tuple(int(np.argmin(np.abs((angle - k + 180) % 360 - 180))) for k in sides)

    # -- The hand: a palm (in the glove's loft) and five fingers, bent as asked.
    def fingers(self, curl, side):
        """Grids of one hand's fingers in the bind pose."""
        out = []
        h = self.d['hand']
        ahead, front, palm = self.fore, self.fore_f, -self.out
        for f in h['fingers']:
            bend = f['relaxed'] if curl == 'relaxed' else (f.get('trigger') if curl == 'trigger' and 'trigger' in f else f['grip'])
            root = self.W + ahead * f['root'][0] + front * f['root'][1] + palm * f['root'][2]
            if f['name'] == 'thumb':
                a, b = np.radians(f['out']), np.radians(f['to_palm'])
                along = ahead * np.cos(a) * np.cos(b) + front * np.sin(a) * np.cos(b) + palm * np.sin(b)
                toward = palm * 0.55 - front * 0.75 + ahead * 0.1
            else:
                a = np.radians(f['spread'])
                along = ahead * np.cos(a) + front * np.sin(a)
                toward = palm
            toward = toward - along * (along @ toward)
            toward /= np.linalg.norm(toward)
            across = np.cross(along, toward)
            joints = np.r_[0, np.cumsum(f['bones'])]
            total, blunt = joints[-1], 0.8
            # The tip is nearly full to its end, then round within less than a centimetre.
            s = np.r_[np.linspace(-1.1, total - blunt, 150), total - blunt + blunt * np.sin(np.linspace(0, 1, 12)[1:] * np.pi / 2)]
            angle = np.zeros(len(s))
            for j, deg in enumerate(bend):
                angle += np.radians(deg) * step(joints[j] - 0.75, joints[j] + 0.75, s)
            way = along * np.cos(angle)[:, None] + toward * np.sin(angle)[:, None]
            c = root + np.concatenate([[along * s[0]], along * s[0] + np.cumsum((way[1:] + way[:-1]) / 2 * np.diff(s)[:, None], 0)])
            r = np.interp(s, joints, f['radius'])
            e = np.clip((s - (total - blunt)) / blunt, 0, 1)
            r = r * np.sqrt(np.clip(1 - e ** 2.6, 0.0004, 1))
            up = toward * np.cos(angle)[:, None] - along * np.sin(angle)[:, None]
            t = np.arange(48) * 2 * np.pi / 48
            # Leather creases where a finger bends, three lines over the knuckle and one inside, and the tip is flat over its pad.
            dent = np.zeros((len(s), 48))
            for j in joints[1:3]:
                for at, deep, over in ((-0.36, 0.06, -1), (0.0, 0.085, -1), (0.36, 0.06, -1), (0.0, 0.10, 1)):
                    dent += deep * np.exp(-((s[:, None] - j - at) / 0.10) ** 2) * step(-0.1, 0.6, over * np.cos(t))[None]
            thick = 0.96 - 0.15 * step(total - 2.0, total - 0.7, s)[:, None]
            ring = c[:, None] + (r[:, None] - dent)[..., None] * (up[:, None] * (np.cos(t)[None] * thick)[..., None] + across * np.sin(t)[None, :, None])
            g = Grid('finger', ring, np.degrees(t)[None], s[:, None] - total, group='glove')
            if (g.normals(g.p) * (g.p - c[:, None])).sum(-1).mean() < 0:
                g.flip = True
            # The very tip is a point: it faces where the finger points.
            g.look = g.normals(g.p)
            g.look[-2:] = way[-1]
            row = lambda *at: tuple(int(np.argmin(np.abs(s - k))) for k in at) + (len(s) - 1,)
            _, j1, j2, _ = joints
            g.steps = [(row(-1.1, j1 - 0.5, j1 + 0.5, j2 - 0.45, j2 + 0.45, total - 0.66, total - 0.20), tuple(range(0, 48, 6))),
                       (row(-1.1, j1 - 0.45, j1 + 0.45, j2, total - 0.25), tuple(range(0, 48, 8))),
                       (row(-1.1, j1, total - 0.25), (0, 12, 24, 36)), (row(-1.1, total - 0.3), (0, 16, 32))]
            g.fan = True
            if side == 'right':
                g.p, g.look = g.p * [-1, 1, 1], g.look * [-1, 1, 1]
                g.flip = not g.flip
            g.posed = g.p
            g.rig, g.side, g.finger = 'hand', side, f['name']
            g.joints = np.stack([[np.interp(j, s, c[:, i]) for i in range(3)] for j in joints])
            out.append(g)
        return out

    # -- The head.
    def head_grid(self, rows=360, sides=420, relief=True):
        """The skull with the face over the jaw's lower edge, the neck under it, one loft from the crown into the collar."""
        d = self.d['head']
        keys = ('z', 'y_back', 'y_front', 'y_widest', 'hw', 'sq_front', 'sq_back')
        face, neck = table(d['stations'], keys), table(d['neck'], keys)
        crown, foot = face[0, 0], neck[-1, 0]
        # Rings lie closer in the face, and closest under the chin, where the skin runs level.
        zs = np.linspace(0, 1, 2000)
        z = crown - (crown - foot) * zs
        dense = 0.8 + 0.5 * step(168, 163, z) * step(148, 152, z) + 1.6 * np.exp(-((z - 152.0) / 0.9) ** 2)
        along = np.r_[0, np.cumsum((dense[1:] + dense[:-1]) / 2)]
        z = np.interp(np.linspace(0, along[-1], rows), along, z)
        z = crown - (crown - z) * np.clip((crown - z) / 0.9, 0.02, 1) ** 0.6
        t = np.linspace(0, 2 * np.pi, sides, endpoint=False)
        t = t - 0.45 * np.sin(t)
        def rings(q):
            s = np.stack([pchip(q[:, 0], q[:, i], z) for i in range(7)], 1)
            x, y = section(t[None], s[:, 4:5], s[:, 2:3] - s[:, 3:4], s[:, 3:4] - s[:, 1:2], s[:, 5:6], s[:, 6:7])
            return x, y + s[:, 3:4]
        (x0, y0), (x1, y1) = rings(neck), rings(face)
        jaw, away = d['jaw'], np.abs((np.degrees(t) + 180) % 360 - 180)
        edge, soft, under = (pchip(np.array(jaw['t'], float), np.array(jaw[k], float), away) for k in ('z', 'soft', 'under'))
        # Most of the way back to the throat lies close under the jaw's edge, the rest runs out down the neck.
        w = step(0, 1, np.clip((z[:, None] - edge + under) / (under + soft), 0, 1) ** 1.5)
        p = np.stack([x0 + (x1 - x0) * w, y0 + (y1 - y0) * w, np.repeat(z[:, None], sides, 1)], -1)
        g = Grid('head', p, np.degrees(t)[None] % 360, z[:, None])
        if relief:
            self.sculpt(g)
        return g

    def eye_opening(self, ax, z):
        """Where a place lies in the opening of the eye: across it (-1 at the nose to 1), up from its middle line, and how
        high the upper lid's edge stands and the lower one's there."""
        e = self.d['head']['eye']
        u = (ax - e['at'][0]) / e['half_width']
        v = z - e['at'][1] - e['corner_lift'] * u
        lid = np.clip(1 - np.abs(u) ** 2.2, 0, 1)
        return u, v, e['open_above'] * lid ** 0.62 * (1 - 0.10 * u), -e['open_below'] * lid ** 0.75 * (1 + 0.12 * u)

    def sculpt(self, g):
        h = self.d['head']
        x, y, z = np.moveaxis(g.p, -1, 0)
        facing = step(-0.1, 0.45, np.cos(np.radians(g.u)))
        push = np.zeros(x.shape)
        for k in h['strokes']:
            c, s = np.cos(np.radians(k['lean'])), np.sin(np.radians(k['lean']))
            for sign in ((1, -1) if k['x'] else (1,)):
                a, b = sign * x - k['x'], z - k['z']
                a, b = a * c + b * s, -a * s + b * c
                push += k['push'] * np.exp(-(a / k['sx']) ** 2 - (b / k['sz']) ** 2)
        n = h['nose']
        along = pchip(np.array(n['z'][::-1]), np.array(n['push'][::-1]), z) * (z < n['z'][0]) * (z > n['z'][-1])
        width = pchip(np.array(n['z'][::-1]), np.array(n['half_width'][::-1]), z)
        push += along * np.exp(-(np.abs(x) / width) ** 2.1)
        # The lids lie over the ball and have an edge: the upper one shades the eye, the lower one catches light.
        u, v, top, low = self.eye_opening(np.abs(x), z)
        within = np.minimum(top - v, v - low)
        push += np.where(np.abs(u) < 1.15, 0.13 * step(0.10, -0.02, within) * np.exp(-(np.maximum(-within, 0) / 0.42) ** 2), 0) * step(1.15, 0.8, np.abs(u))
        side = np.zeros(x.shape)
        for k in h['side_strokes']:
            c, s = np.cos(np.radians(k['lean'])), np.sin(np.radians(k['lean']))
            a, b = y - k['y'], z - k['z']
            a, b = a * c + b * s, -a * s + b * c
            side += k['push'] * np.exp(-(a / k['sy']) ** 2 - (b / k['sz']) ** 2)
        flank = np.abs(np.sin(np.radians(g.u))) ** 1.0
        g.p = np.stack([x + np.sign(x) * side * flank, y + push * facing, z], -1)
        g.posed = g.p

    def build_head(self, add):
        g = self.head_grid()
        add(g, 'head')
        # Ears.
        e = self.d['head']['ear']
        for sign in (1, -1):
            r = np.linspace(0, 1, 26)[:, None]
            t = np.linspace(0, 2 * np.pi, 72, endpoint=False)[None]
            way = np.r_[np.array(e['outline']['t'], float), 360.0]
            outline = pchip(way, np.r_[e['outline']['r'], e['outline']['r'][0]], np.degrees(t[0]))[None]
            a, b = np.cos(t) * r * outline * e['width'] / 2, np.sin(t) * r * outline * e['height'] / 2
            # The rolled rim runs from the front over the top down to the lobe, which grows on to the cheek.
            turned = step(1.0, 0.1, np.abs((np.degrees(t) - 120 + 180) % 360 - 180) / 110 - 0.35)
            rim = 0.55 * np.exp(-((r - 0.86) / 0.12) ** 2) * turned - 0.25 * (r > 0.97) * turned - 0.5 * step(0.75, 1.0, r) * (1 - turned) * (np.cos(t) > 0)
            ridge = lambda pts, w, d: d * np.exp(-(line(pts)(a, b) / w) ** 2)
            inner = ridge([(0.35, 1.8), (-0.55, 0.85), (-0.72, -0.4), (-0.25, -1.3), (0.45, -1.3)], 0.30, 0.42) + ridge([(-0.55, 0.85), (0.75, 0.95)], 0.26, 0.26) + ridge([(1.05, 0.15), (0.95, -0.7)], 0.34, 0.45)
            h_ = 0.25 + rim + inner - 0.35 * np.exp(-(((a - 0.45) / 0.6) ** 2 + ((b + 0.4) / 0.8) ** 2)) + 0.20 * np.exp(-((b + 2.35) / 0.6) ** 2 - ((a + 0.1) / 0.8) ** 2)
            lean, tilt = np.radians(e['lean_back_deg']), np.radians(e['stands_out_deg'])
            # The ear's plane: forward edge on the head, back edge standing out.
            fwd = np.array([-np.sin(tilt) * 1.0, np.cos(tilt), 0]) * [1, 1, 1]
            up = np.array([0.10, -np.sin(lean), np.cos(lean)])
            up = up - fwd * (up @ fwd)
            up /= np.linalg.norm(up)
            outw = np.cross(up, fwd)
            outw *= np.sign(outw[0])
            c = np.array(e['centre']) + [0.15, 0, 0]
            top = c + fwd * a[..., None] + up * b[..., None] + outw * h_[..., None]
            q = np.linspace(1, 0.55, 8)[1:, None, None]
            # The lobe grows on to the cheek.
            lobe = step(-1.5, -2.9, b)[..., None]
            top = top + (fwd * 0.35 - outw * 0.75) * lobe
            back = c + (fwd * a[-1][..., None] + up * b[-1][..., None]) * q + outw * (0.0 - 1.2 * (1 - q)) + (fwd * 0.35 - outw * 0.75) * lobe[-1]
            pts = np.concatenate([top, back])
            g = Grid('ear', pts, np.degrees(t), np.r_[r[:, 0], 1 + np.linspace(0, 1, 7)][:, None], group='ear')
            round_, eight = tuple(range(0, 72, 4)), tuple(range(0, 72, 9))
            g.steps = [((0, 12, 20, 24, 32), round_), ((0, 14, 21, 25, 32), eight), ((0, 22, 32), eight[::2]), None]
            if (g.normals(g.p)[12] @ outw).mean() < 0:
                g.flip = True
            if sign < 0:
                g.p = g.p * [-1, 1, 1]
                g.flip = not g.flip
            g.posed = g.p
            add(g, 'head')
        self.build_hair(add)

    def comb(self, p):
        """Across the strands and along them, in cm: they run front to back over the skull, drifting to the right, and down
        side by side behind."""
        x, y, z = np.moveaxis(p, -1, 0)
        round_ = np.arctan2(x, np.maximum(z - 160.0, 0.6))
        # Behind, a strand comes down where it came over the top or round the side; it does not run to one point at the nape.
        down = np.sign(x) * pchip(*np.array(self.d['hair']['comes_down']).T, np.minimum(np.abs(x), 7.6)).reshape(np.shape(x))
        behind = step(-2.0, -7.5, y)
        # On top they drift to the right; down the sides both ways fall a little towards the back.
        # The change is slow, or the strands of the right side would run in rings like the grain of wood.
        drift = np.interp(x, [-7.5, 1.0, 7.0], [-0.16, 0.24, 0.16])
        back = np.where(y > -2, y, -2 - 3.5 * (1 - np.exp(np.minimum(y + 2, 0) / 3.5)))
        return (round_ * (1 - behind) + down * behind) * 8.2 + drift * back, y - 0.5 * z

    def strands(self, p, width, seed, octaves=2, long_=8.0):
        """Hair by hair, 0 to 1: streaks in the comb's direction, `width` cm across and about `long_` long."""
        across, along = self.comb(p)
        return noise(np.stack([across, along * 0.9 / long_, 0 * along], -1), (width, 0.9, 0.8), seed, octaves)

    def locks(self, p):
        """The locks of the long hair: how high a place stands on its lock (0 between them to 1) and a number of its lock's own."""
        x, y, z = np.moveaxis(p, -1, 0)
        k = self.d['hair']['locks_over']
        across = self.comb(p)[0] + 0.55 * (noise(p, 4.5, 23, 1) - 0.5)
        # The way back over the skull, in cm.
        along = 9.6 * np.arctan2(-(y + 0.5), z - 163.0 + 0.35 * np.abs(x))
        own = lambda i, seed: np.modf(np.abs(np.sin(i * 12.9898 + seed * 78.233)) * 43758.5453)[0]
        high, number = np.zeros(x.shape), np.zeros(x.shape)
        for seed, (wide, long_) in enumerate(zip(k['wide'], k['long'])):
            a = across / wide + 0.37 * seed
            i = np.floor(a)
            s = along / long_ + own(i, seed)
            j = np.floor(s)
            f = s - j
            # Broad at its root and pointed at its tip, where it lies highest.
            half = 0.52 * (1 - 0.86 * f ** 2.4)
            lock = np.sqrt(np.clip(1 - ((a - i - 0.5) / half) ** 2, 0, 1)) * (0.42 + 0.58 * step(0, 0.6, f)) - 0.12 * seed
            number = np.where(lock > high, own(i * 7 + j, seed + 3), number)
            high = np.maximum(high, lock)
        # Down the sides the hair is short and lies flat: high locks there looked like the grain of wood.
        flat = 0.72 * step(2.8, 6.2, np.abs(x)) + 0.35 * step(-3.0, -7.5, y) * step(6.2, 2.8, np.abs(x))
        return high + (0.62 - high) * flat, 0.5 + (number - 0.5) * (1 - flat)

    def hair_edge(self, away, p=None):
        """How high the long hair begins, by the angle from the front; with the places p given, broken into locks behind."""
        k = self.d['hair']['edge']
        edge = pchip(np.array(k['t'], float), np.array(k['z'], float), away)
        return edge if p is None else edge + 1.7 * (self.strands(p, 1.15, 17, 2) - 0.5) * step(95, 135, away)

    def build_hair(self, add):
        k = self.d['hair']
        base = self.head_grid(300, 420, relief=False)
        keep = base.p[:, 0, 2] > k['edge']['z'][-1] - 1.2
        p, n = base.p[keep], base.normals(base.p)[keep]
        t = np.broadcast_to(base.u, base.p.shape[:2])[keep]
        x, y, z = np.moveaxis(p, -1, 0)
        big = (self.strands(p, 3.0, 5) - 0.5) * (1 - 0.7 * step(2.8, 6.2, np.abs(x)))
        strand = self.strands(p, 0.45, 2) - 0.5
        high, _ = self.locks(p)
        a = np.abs((t + 180) % 360 - 180)
        full = pchip(np.array(k['thick']['y'][::-1], float), np.array(k['thick']['by'][::-1], float), y)
        full = full * (1 - k['thinner_at_the_sides'] * step(2.5, 7.0, np.abs(x)))
        # It grows out of the skin: nothing at its edge, all of its thickness some centimetres further in.
        rise = np.clip((z - self.hair_edge(a, p)) / k['grows_over'], -1, 1)
        rise = np.where(np.logical_and.accumulate(rise > 0, axis=0), rise, -1)
        up = np.clip(rise, 0, 1)
        thick = full * (up * (2 - up) * 0.25 + up * up * (3 - 2 * up) * 0.75)
        part = k['parting_x']
        parting = np.exp(-((x - part - 0.10 * (y - 4)) / 0.32) ** 2) * step(-1.0, 2.5, y)
        lift = thick * (1 + 0.45 * big + 0.06 * strand - 0.42 * parting) * (1 - 0.30 * step(part - 0.4, part + 0.8, x))
        lift = lift + k['locks_over']['stand'] * (high - 0.55) * step(0.10, 0.55, rise)
        lift = np.where(rise > 0, np.maximum(lift, 0.02), -1.0 * step(0, -0.15, rise))
        points = p + n * lift[..., None]
        # The crown is one point, not a small hole.
        points[0] = points[0].mean(0)
        g = Grid('hair', points, t, z)
        g.ground = p + n * np.maximum(lift, 0)[..., None]
        # At its edge it is lit as the skin it grows out of, and all of it half as the head under it: strands scatter light,
        # locks lit as solid things look like clay.
        own = 0.55 * step(0.0, 0.3, rise)[..., None]
        g.look = n * (1 - own) + g.normals(g.p) * own
        g.look /= np.linalg.norm(g.look, axis=-1, keepdims=True)
        add(g, 'head')
        for one in k['tufts']['each']:
            add(self.tuft(g, one), 'head')

    def tuft(self, hair, k):
        """A lock that stands off the hair: it grows out of it, follows the comb and runs to a point."""
        off = np.abs((hair.u - k['t'] + 180) % 360 - 180) * 0.13 + np.abs(hair.p[..., 2] - k['z'])
        i = np.unravel_index(np.argmin(off), off.shape)
        spots, looks = hair.ground[::3, ::3].reshape(-1, 3), hair.look[::3, ::3].reshape(-1, 3)

        def way(at):
            out = looks[((spots - at) ** 2).sum(-1).argmin()]
            # Along a strand the comb's first number stays what it is.
            ahead = np.cross(out, [self.comb(at + e * 0.05)[0] - self.comb(at - e * 0.05)[0] for e in np.eye(3)])
            return out, ahead / (np.linalg.norm(ahead) * np.sign(ahead @ [0, -1.0, -0.6]))

        # It bends with the head under it: a straight lock leaves the round head as a thorn.
        s, t = np.linspace(0, 1, 31)[:, None], np.arange(24) * 2 * np.pi / 24
        first, on = 14, np.empty((31, 3))
        on[first] = hair.ground[i]
        for rows, by in ((range(first + 1, 31), 1), (range(first - 1, -1, -1), -1)):
            for row in rows:
                at = on[row - by] + by * way(on[row - by])[1] * k['long'] / 30
                near = ((spots - at) ** 2).sum(-1).argmin()
                on[row] = at + looks[near] * ((spots[near] - at) @ looks[near])
        smooth = np.vander(s[:, 0], 4) @ np.linalg.pinv(np.vander(s[:, 0], 4))
        out, ahead = (unit(smooth @ np.array(v)) for v in zip(*(way(p) for p in on)))
        side = np.cross(out, ahead)[:, None]
        middle = smooth @ on + out * (k['off'] * step(0.2, 0.75, s) * (1 - 0.3 * step(0.7, 1, s)) - 0.6 * (1 - s) ** 1.5)
        half = np.maximum(1 - np.clip((s - 0.3) / 0.7, 0, 1) ** 1.5, 0.01) * k['wide'] / 2
        ring = middle[:, None] + (side * np.sin(t)[:, None]) * half[..., None] + (out[:, None] * np.cos(t)[:, None]) * half[..., None] * 0.30
        g = Grid('tuft', ring, np.degrees(t)[None], s)
        if (g.normals(g.p) * (g.p - middle[:, None])).sum(-1).mean() < 0:
            g.flip = True
        # It is lit as the hair under it: only its outline and its shadow show that it stands off.
        g.look = looks[((g.p[..., None, :] - spots) ** 2).sum(-1).argmin(-1)]
        g.steps = [((0, 12, 21, 30), (0, 6, 18)), ((0, 20, 30), (0, 6, 18)), None, None]
        return g

    def build_bare(self, add):
        b = self.d['bare']
        add(self.loft('bare', b['torso'], 200, 200, 'jacket', group='bare'), 'torso')
        for side in ('left', 'right'):
            foot = self.loft('bare', b['foot'], 60, 120, None, side, plan=self.d['worn']['boot']['plan'], group='bare')
            foot.p = foot.posed = self.foot_shape(foot.p, 'bare')
            for g, rig in ((self.loft('bare', b['leg'], 200, 120, 'trouser', side, group='bare'), 'leg'), (self.limb('bare', b['arm'], 200, 120, group='bare'), 'arm'), (foot, 'foot')):
                if side == 'right':
                    g.p = g.p * [-1, 1, 1]
                    g.flip = not g.flip
                    g.posed = g.p
                add(g, rig, side)

    # -- Posing.
    def bones(self, pose=None):
        pose = pose or {}
        J, S = self.J, np.diag([-1.0, 1, 1])
        M = {}

        def joint(name, parent, at, local):
            R0, t0 = M[parent] if parent else (np.eye(3), np.zeros(3))
            R = R0 @ local
            there = R0 @ at + t0
            M[name] = (R, there - R @ at)

        def trunk(p):
            return turn(F, L, p.get('turn', 0)) @ turn(U, F, p.get('lean', 0)) @ turn(U, L, p.get('side', 0))
        p = pose.get('pelvis', {})
        joint('pelvis', None, J['pelvis'], trunk(p))
        R, t = M['pelvis']
        M['pelvis'] = (R, t + np.array(p.get('shift', (0, 0, 0)), float))
        for name, parent in (('spine_01', 'pelvis'), ('spine_02', 'spine_01'), ('spine_03', 'spine_02'), ('neck', 'spine_03'), ('head', 'neck')):
            joint(name, parent, J[name], trunk(pose.get(name, {})))
        self.M = M
        for side in ('left', 'right'):
            m = np.eye(3) if side == 'left' else S
            fix = lambda R: m @ R @ m
            c = pose.get('clavicle_' + side, {})
            joint('clavicle_' + side, 'spine_03', m @ J['clavicle_l'], fix(turn(L, U, c.get('up', 0)) @ turn(L, F, c.get('fore', 0))))
            a = pose.get('arm_' + side, {})
            swing = turn(-U, F, a.get('fore', 0)) @ turn(-U, L, a.get('out', J['arm_out_deg']) - J['arm_out_deg'])
            for k in range(5):
                joint(f'upper{k}_{side}', 'clavicle_' + side, m @ self.S, fix(swing @ turn(F, -self.out, a.get('twist', 0) * k / 4)))
            for k in range(5):
                joint(f'lower{k}_{side}', f'upper4_{side}', m @ self.E, fix(turn(self.arm, F, a.get('elbow', 0)) @ turn(self.fore_f, -self.out, a.get('forearm', 0) * k / 4)))
            joint('hand_' + side, f'lower4_{side}', m @ self.W, fix(turn(self.fore, -self.out, a.get('wrist', 0)) @ turn(self.fore, self.fore_f, a.get('wrist_side', 0))))
            g = pose.get('leg_' + side, {})
            joint('thigh_' + side, 'pelvis', m @ J['thigh_l'], fix(turn(-U, F, g.get('fore', 0)) @ turn(-U, L, g.get('out', 0)) @ turn(F, L, g.get('turn', 0))))
            joint('calf_' + side, 'thigh_' + side, m @ J['calf_l'], fix(turn(-U, -F, g.get('knee', 0))))
            joint('foot_' + side, 'calf_' + side, m @ J['foot_l'], fix(turn(F, U, g.get('ankle', 0)) @ turn(L, U, g.get('roll', 0)) @ turn(F, L, g.get('foot_turn', 0))))
            joint('ball_' + side, 'foot_' + side, m @ J['ball_l'], fix(turn(F, U, g.get('toe', 0))))
        return M

    def pose(self, pose=None, curls=('relaxed', 'relaxed')):
        self.bones(pose)
        self.parts = [g for g in self.parts if g.name != 'finger']
        for curl, side in zip(curls, ('left', 'right')):
            self.parts += self.fingers(curl, side)
        for g in self.parts:
            g.posed = self.skinned(g)
        return self

    def shoulder(self, p, side, chest=False):
        """How much of a place on the jacket or a sleeve goes with the upper arm and how much with the collarbone; the rest is
        the trunk's."""
        x, z = p[..., 0] * (1 if side == 'left' else -1), p[..., 2]
        k = self.d['skin']['shoulder']
        arm = step(*k['arm_by_x'], x)
        if chest:
            arm = arm * step(*k['arm_by_z'], z)
        return arm, (1 - arm) * k['collarbone'] * step(*k['collarbone_by_x'], x) * step(*k['collarbone_by_z'], z)

    def own_sleeve(self, far):
        """How much of a sleeve's place, this far from the armhole, goes its own way: on the seam it goes exactly with the jacket,
        or the armpit tears open as soon as the arm is lifted. The rest of it goes with the place on the seam it hangs from:
        by its own height the cloth just below the seam went with the arm less than the seam, and folded back over it."""
        return step(0, self.d['skin']['shoulder']['sleeve_own_by'], far)

    def hip(self, p, side):
        """How much of a place on the trousers goes with each thigh; the rest is the pelvis's. On the seam both have the same;
        below the fork a leg is its own, or the other thigh would pull the cloth off its bent knee."""
        x, y, z = np.moveaxis(p, -1, 0)
        k = self.d['skin']['hip']
        low = k['behind_lower_by'] * step(0, -9, y)
        thigh = step(k['by_z'][0], k['by_z'][1], z + low)
        left = 0.5 + 0.5 * step(0, k['by_x'], x) - 0.5 * step(0, k['by_x'], -x)
        left = left + ((side == 'left') - left) * step(*k['own_by_z'], z)
        return {'left': thigh * left, 'right': thigh * (1 - left)}

    def mix(self, p, knots, value):
        """Blend along a chain of bones: knots of (value, bone)."""
        out = np.zeros(p.shape)
        at = np.array([k for k, _ in knots], float)
        for i, (k, bone) in enumerate(knots):
            w = np.zeros(value.shape)
            if i > 0:
                w = np.where((value > at[i - 1]) & (value <= k), step(at[i - 1], k, value), w)
            if i < len(knots) - 1:
                w = np.where((value > k) & (value <= at[i + 1]), 1 - step(k, at[i + 1], value), w)
            if i == 0:
                w = np.where(value <= k, 1.0, w)
            if i == len(knots) - 1:
                w = np.where(value > k, 1.0, w)
            if w.any():
                R, t = self.M[bone]
                out += (p @ R.T + t) * w[..., None]
        return out

    def skinned(self, g):
        p, side = g.p, g.side
        go = lambda bone: p @ self.M[bone][0].T + self.M[bone][1]
        z = p[..., 2]
        trunk = [(97, 'pelvis'), (106, 'spine_01'), (117, 'spine_02'), (129, 'spine_03'), (146, 'spine_03'), (152, 'neck')]
        if g.rig in ('torso', 'collar'):
            out = self.mix(p, trunk, z)
            for s in ('left', 'right'):
                arm, bone = (w[..., None] for w in self.shoulder(p, s, True))
                out = out * (1 - arm - bone) + go('clavicle_' + s) * bone + go('upper0_' + s) * arm
            if g.rig == 'collar':
                own = step(*self.d['skin']['collar_by_l'], g.v)[..., None]
                out = out * (1 - own) + self.mix(p, [(145, 'spine_03'), (156, 'neck')], z) * own
            return out
        if g.rig == 'neck':
            return self.mix(p, [(143, 'spine_03'), (148, 'neck'), (153, 'head')], z)
        if g.rig == 'head':
            return self.mix(p, [(143, 'spine_03'), (148, 'neck'), (152, 'head')], z)
        if g.rig == 'pelvis':
            return go('pelvis')
        if g.rig == 'leg':
            both = self.hip(p, side)
            out = go('pelvis') * (1 - sum(both.values()))[..., None]
            for s, w in both.items():
                down = go('thigh_' + s) if s != side else self.mix(p, [(44.5, 'calf_' + side), (54.5, 'thigh_' + side)], z)
                out = out + down * w[..., None]
            return out
        if g.rig == 'foot':
            out = self.mix(p, [(9, 'foot_' + side), (17, 'calf_' + side)], z)
            w = (step(9.5, 14.5, p[..., 1]) * step(9, 6, z))[..., None]
            return out * (1 - w) + go('ball_' + side) * w
        if g.rig == 'hand':
            return go('hand_' + side)
        s = g.v
        n = self.J['upperarm_len']
        out = self.mix(p, [(2, 'upper0_' + side), (7, 'upper1_' + side), (14, 'upper2_' + side), (20, 'upper3_' + side), (n - 4.5, 'upper4_' + side), (n + 4.5, 'lower0_' + side), (n + 10, 'lower1_' + side),
                           (n + 15, 'lower2_' + side), (n + 20, 'lower3_' + side), (n + 24.0, 'lower4_' + side), (n + 28.5, 'hand_' + side)], s)
        if g.name == 'sleeve':
            arm, bone = (w[..., None] for w in self.shoulder(p, side))
            out = out * arm + go('clavicle_' + side) * bone + self.mix(p, trunk, z) * (1 - arm - bone)
            seam = np.broadcast_to(p[:1], p.shape)
            arm, bone = (w[..., None] for w in self.shoulder(seam, side, True))
            sewn = go('upper0_' + side) * arm + go('clavicle_' + side) * bone + self.mix(p, trunk, seam[..., 2]) * (1 - arm - bone)
            own = self.own_sleeve(g.v - g.v[:1])[..., None]
            out = out * own + sewn * (1 - own)
        return out

    def hand_frame(self, side):
        """The posed wrist: its place, the way along the hand, toward the thumb, and toward the palm."""
        m = np.eye(3) if side == 'left' else np.diag([-1.0, 1, 1])
        R, t = self.M['hand_' + side]
        return R @ (m @ self.W) + t, R @ (m @ self.fore), R @ (m @ self.fore_f), R @ (m @ -self.out)


class Thing(Grid):
    """A finished model of the game's (a gun), read from its .mesh and its painted sheet."""
    def __init__(self, path, sheet, name='gun', side=''):
        import struct
        from PIL import Image
        raw = open(path, 'rb').read()
        _, corners, count, _, _ = struct.unpack('<5i', raw[4:24])
        a = np.frombuffer(raw, '<f4', corners * 12, 24).reshape(corners, 12).astype(float)
        self.tri = np.frombuffer(raw, '<i4', count * 3, 24 + corners * 48).reshape(-1, 3).astype(np.int64)
        self.own, self.own_n = a[:, :3], a[:, 3:6]
        self.name, self.group, self.side, self.closed, self.rig = name, name, side, False, None
        self.u, self.v = a[:, 6:7], a[:, 7:8]
        self.p = self.posed = a[:, None, :3]
        self.n = a[:, 3:6]
        self.pixels = np.asarray(Image.open(sheet).convert('RGBA')).astype(np.float32) / 255
        self.metal = np.asarray(Image.open(sheet.replace('_color', '_mask')).convert('RGB')).astype(np.float32) / 255

    def put(self, at, frame):
        """frame: rows are where the model's x, y and z go."""
        self.posed = (self.own @ frame + at)[:, None]
        self.n = self.own_n @ frame
        return self

    def normals(self, p=None):
        return self.n[:, None]

    def quads(self):
        return self.tri

    def texture(self, p, u, v):
        size = self.pixels.shape[0]
        x, y = np.clip((u * size).astype(int), 0, size - 1), np.clip((v * size).astype(int), 0, size - 1)
        c = self.pixels[y, x]
        k = self.metal.shape[0] / size
        return c[:, :3], c[:, 3], self.metal[(y * k).astype(int), (x * k).astype(int), 1], np.zeros(len(u))
