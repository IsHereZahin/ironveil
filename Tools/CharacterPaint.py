"""Paints the figure's parts per pixel and lights them."""
import numpy as np
from CharacterCurves import *
from CharacterFigure import section


def lay(color, other, share):
    return color + (np.asarray(other) - color) * share[..., None]


def lay_number(value, other, share):
    return value + (other - value) * share


class Painter:
    def __init__(self, figure, team='yoke_self'):
        self.f = figure
        self.c = {k: np.array(v['srgb'], float) / 255 for k, v in figure.d['colours'].items()}
        self.team = self.c[team]
        # How far round the sole a direction lies, for lugs of one width.
        t = np.linspace(0, 2 * np.pi, 721)
        x, y = section(t, 5.7, 14.6, 14.6, 2.5, 2.5)
        self.round_the_sole = np.r_[0, np.cumsum(np.hypot(np.diff(x), np.diff(y)))]
        # How far down the instep a ring of the boot meets it, counted on from the shaft's heights: there it runs nearly level.
        z, front = np.array([(r['z'], r['cy'] + r['hd']) for r in figure.d['worn']['boot']['stations'] if r['z'] <= 13]).T
        self.instep = z[::-1], (13 - np.r_[0, np.cumsum(np.hypot(np.diff(z), np.diff(front)))])[::-1]

    def cloth(self, base, p, strength=0.10, size=7.0, seed=0):
        broad, small = noise(p, size, seed), noise(p, 0.5, seed + 1, 2)
        weave = noise(p, 0.14, seed + 2, 1)
        return np.asarray(base) * (1 + strength * (broad - 0.5) + 0.04 * (small - 0.5) + 0.05 * (weave - 0.5))[..., None], (weave - 0.5) * 0.005

    def hide(self, base, p, strength=0.14, size=4.0, seed=0, creased=0.0):
        """Leather: smooth, with a few long creases in place of a weave where it is stiff."""
        broad = noise(p, size, seed)
        crease = np.abs(noise(p * [1.0, 0.6, 1.0], 2.2, seed + 1, 2) - 0.5)
        crease = step(0.035, 0.0, crease)
        return np.asarray(base) * (1 + strength * (broad - 0.5) - creased * crease)[..., None], -0.2 * creased * crease

    def stitch(self, far, along, at, pitch=0.5):
        """A row of stitches at a distance from an edge."""
        return cover(np.abs(far - at) - 0.045, 0.06) * (np.mod(along / pitch, 1) < 0.62)

    def knit(self, along, p, pitch=0.7):
        """Ribs side by side, `pitch` cm wide: colour and height."""
        rib = np.abs(np.sin(along / pitch * np.pi))
        return self.c['graphite'] * (0.80 + 0.42 * rib + 0.10 * (noise(p, 0.3, 9, 1) - 0.5))[:, None], 0.05 * rib

    def steel(self, p, bevel):
        """Brushed one way, its bevelled edges worn bright."""
        brushed = noise(p, (0.10, 5.0, 2.0), 1, 2) - 0.5
        c = self.c['steel'] * (1 + 0.16 * brushed + 0.10 * (noise(p, 1.2, 4, 2) - 0.5))[:, None]
        return lay(c, np.array([0.72, 0.72, 0.71]), bevel * 0.8)

    def webbing(self, along, depth=0.95):
        """The straps that hold the holster: ribs across the band."""
        return self.c['graphite'] * (depth + 0.2 * np.abs(np.sin(along / 0.2 * 1.57)))[:, None]

    def __call__(self, name, p, t, l, side):
        n = len(p)
        fn = getattr(self, 'p_' + name, None)
        if fn is None:
            return np.full((n, 3), 0.5), np.full(n, 0.8), np.zeros(n), np.zeros(n)
        c, r, m, h = fn(p, t, l, side)
        return np.clip(c, 0, 1), np.broadcast_to(r, (n,)).astype(float), np.broadcast_to(m, (n,)).astype(float), np.broadcast_to(h, (n,)).astype(float)

    # -- Jacket.
    def p_jacket(self, p, t, l, side):
        c = self.c
        x, y, z = p.T
        color, h = self.cloth(c['canvas'], p, 0.12)
        rough = np.full(len(p), 0.88)
        cy = -0.6 - 2.0 * step(134, 145, z)
        front = y > cy
        yoke = self.f.yoke_far(x, y, z, cy)
        ax = np.abs(x)
        # Side seam and back pleats.
        seam = np.abs(((t + 180) % 360 - 180))
        side_seam = np.abs(seam - 92) * 0.28
        color = lay(color, color * 0.62, cover(side_seam - 0.07) * (z < 131) * 0.9)
        color = lay(color, color * 1.12, self.stitch(side_seam, z, 0.45) * (z < 131) * 0.6)
        pleat = np.abs(ax - 12.6 - 0.02 * (131 - z))
        color = lay(color, color * 0.55, cover(pleat - 0.09) * (~front) * step(106, 110, z) * (yoke > 0))
        h = h - 0.18 * np.exp(-(pleat / 0.22) ** 2) * (~front) * step(106, 111, z) * (yoke > 0)
        # Hand pockets: a sewn welt of the jacket's own cloth, the opening a thin line behind it.
        middle = 12.5 + (112.8 - z) * 0.21
        welt = octagon(0, 112.8, 0.85, 5.4, 0.35)(seam * 0.24 - middle, z)
        color = lay(color, color * 0.86, cover(welt) * front)
        h = h + 0.12 * cover(welt, 0.25) * front
        color = lay(color, color * 0.62, cover(np.abs(welt) - 0.05, 0.10) * front * 0.8)
        color = lay(color, color * 1.22, self.stitch(-welt, z, 0.24, 0.45) * front * 0.7)
        color = lay(color, color * 0.32, cover(np.abs(seam * 0.24 - middle - 0.85) - 0.07, 0.10) * (np.abs(z - 112.8) < 4.9) * front)
        # Yoke.
        team, _ = self.cloth(self.team, p, 0.10, 6.0, 3)
        color = lay(color, team, cover(yoke))
        rough = np.where(yoke < 0, 0.97, rough)
        pipe = np.abs(yoke) - self.f.d['yoke']['piping'] / 2
        color = lay(color, c['cord'], cover(pipe))
        h = h + 0.10 * cover(pipe, 0.2)
        color = lay(color, team * 0.70, self.stitch(-yoke, x, 0.95) * 0.7)
        # The mark: an outlined octagon, small, on the left breast of the yoke.
        mark = self.f.d['gear']['mark']
        stations = self.f.d['worn']['jacket']['stations']
        at, along, up, _ = self.f.surface(stations, self.f.angle_at(stations, *mark['at']), mark['at'][1])
        mark = np.abs(octagon(0, 0, mark['half'], mark['half'], mark['half'] * 0.59)((p - at) @ along, (p - at) @ up)) - mark['line'] / 2
        color = lay(color, c['cord'], cover(mark, 0.1) * front * (x > 0))
        # Placket and octagon snaps.
        placket = np.where(z < self.f.band_top, 9.0, rect(-1.2, self.f.band_top - 2, 2.6, 150, 0.2)(x, z))
        color = lay(color, color * 0.62, cover(np.abs(placket) - 0.07) * front)
        color = lay(color, color * 1.14, self.stitch(-placket, z, 0.42) * front * 0.7)
        for zz in (138.5, 119.0, 112.5, 107.2):
            snap = octagon(0.7, zz, 0.56, 0.56, 0.32)(x, z)
            color = lay(color, c['steel'] * 0.62, cover(snap) * front)
            h = h + 0.12 * cover(snap, 0.25) * front
        # The collar's foot is sewn on.
        foot = step(0.9, 0.0, np.hypot(x / 8.9, (y + 2.7) / 8.2) * 8.5 - 8.5) * step(139, 141.5, z)
        color = lay(color, color * 0.66, foot)
        # Knitted band.
        band = cover(z - self.f.band_top, 0.3)
        knit, rib = self.knit(np.radians(t) * 14.0, p)
        color = lay(color, knit, band)
        h = h * (1 - band) + band * rib
        # Harness: the webbing is a band of its own near by (p_strap); far away this paint is all there is of it.
        strap = self.f.strap_far(x, y, z)
        color = lay(color, color * 0.62, step(0.7, 0.0, strap) * 0.5)
        color = lay(color, np.broadcast_to(c['graphite'], color.shape), cover(strap))
        rough = np.where(strap < 0, 0.72, rough)
        # Dust at the hem.
        color = lay(color, color * np.array([0.86, 0.80, 0.70]), step(114, 104, z) * noise(p, 4.0, 7) * 0.45 * (1 - band))
        return color, rough, 0.0, h

    def p_strap(self, p, across, along, side):
        """Webbing: a close herringbone, a row of stitches along both edges, the edges rubbed a little lighter."""
        half = np.abs(across).max() - 0.05
        rib = np.abs(np.mod((along + 0.8 * np.abs(np.mod(across / 0.7, 2) - 1) * 0.7) / 0.34, 1) - 0.5) * 2
        web = self.c['graphite'] * (0.92 + 0.30 * rib + 0.16 * (noise(p, 3.0, 11) - 0.5))[:, None]
        web = lay(web, web * 1.45, step(0.34, 0.05, np.abs(half - np.abs(across))) * 0.7)
        far = half - np.abs(across)
        web = lay(web, self.c['leather'] * 0.95, self.stitch(far, along, 0.48, 0.6) * 0.85)
        # Bar tacks where it is doubled over.
        tack = np.abs(np.mod(along, 13.0) - 6.5) - 0.32
        web = lay(web, self.c['leather'] * 0.8, cover(tack) * (np.mod(across / 0.26, 1) < 0.55) * (far > 0.7) * 0.65)
        return web, 0.74, 0.0, 0.025 * rib

    def p_sleeve(self, p, t, s, side):
        c = self.c
        end = self.f.d['yoke']['sleeve_end']
        color, h = self.cloth(c['canvas'], p, 0.12, 7, 1)
        a = np.radians((t - 180 + 180) % 360 - 180) * 5.8
        patch = self.f.elbow_patch(t, s)
        pad, _ = self.cloth(c['graphite'] * 1.45, p, 0.12, 4, 2)
        color = lay(color, pad, cover(patch))
        color = lay(color, color * 0.6, cover(np.abs(patch) - 0.08))
        color = lay(color, color * 1.35, self.stitch(-patch, a + s, 0.4) * 0.8)
        under = np.abs((t - 262 + 180) % 360 - 180) * 0.1
        color = lay(color, color * 0.80, cover(under - 0.05, 0.2) * (s > end) * 0.7)
        team, _ = self.cloth(self.team, p, 0.10, 6.0, 3)
        color = lay(color, team, cover(s - end))
        color = lay(color, team * 0.70, self.stitch(end - s, a, 0.95) * 0.7)
        pipe = np.abs(s - end) - self.f.d['yoke']['piping'] / 2
        color = lay(color, c['cord'], cover(pipe))
        h = h + 0.1 * cover(pipe, 0.2)
        # Worn a little at the elbow and dusty at the wrist.
        color = lay(color, color * np.array([0.80, 0.74, 0.64]), step(40, 50, s) * noise(p, 2.5, 9) * 0.5)
        return color, np.where(s < end, 0.97, 0.88), 0.0, h

    def p_collar(self, p, t, l, side):
        inside = l > 0.645
        color, h = self.cloth(self.team, p, 0.10, 6.0, 3)
        # Inside it is dark, darker the further down: the gap round the neck shows as shade and never as a hole.
        color = np.where(inside[:, None], self.c['graphite'] * np.interp(l, [0.64, 0.80], [0.85, 0.35])[:, None], color)
        edge = np.abs(l - 0.61) * 13
        # Its light edge stays behind and at the sides: in front, small and seen from afar, it broke into beads.
        behind = step(48, 72, np.abs((t + 180) % 360 - 180))
        color = lay(color, self.c['piping'], cover(edge - 0.52, 0.12) * behind)
        color = lay(color, color * 0.7, cover(np.abs(l - 0.44) * 13 - 0.05) * (np.mod(t / 4, 1) < 0.6) * 0.8)
        color = lay(color, color * 0.66, step(0.10, 0.0, l))
        return color, 0.95, 0.0, h

    def p_gaiter(self, p, t, l, side):
        color, rib = self.knit(np.radians(t) * 6.4, p, 0.55)
        fold = np.sin(l * 2.4 + np.sin(np.radians(t) * 2) * 0.7)
        # What turns in to the neck is as dark as the collar's inside: behind the neck the sun drew a striped rag of it.
        lining = step(1.07, 0.99, np.hypot(p[:, 0] / 5.6, (p[:, 1] + 1.1) / 6.0))
        return lay(color, color * 0.3, lining), lay_number(np.full(len(p), 0.92), 1.0, lining), 0.0, rib * (1 - lining) + 0.10 * fold

    # -- Trousers.
    def p_trouser(self, p, t, z, side):
        c = self.c
        x, y = p[:, 0], p[:, 1]
        color, h = self.cloth(c['ink'], p, 0.16, 6.0, 4)
        a = np.radians((t + 180) % 360 - 180) * 8.0
        # The seams of the leg, only the outer one up over the hip.
        for at, end in ((92, 100), (270, 79)):
            seam = np.abs((t - at + 180) % 360 - 180) * 0.14
            # The pocket on the left thigh is sewn over it.
            on = (z < end) & ((at != 92) | (side != 'left') | (np.abs(z - 68.8) > 8.2))
            color = lay(color, color * 0.60, cover(seam - 0.06) * 0.9 * on)
            color = lay(color, color * 1.45, self.stitch(seam, z, 0.4) * 0.6 * on)
        color, h = self.hips(color, h, x, y, z)
        # Knee: a moulded octagon in a sewn frame.
        frame = octagon(0.0, 50.9, 6.6, 9.8, 3.4)(a, z)
        color = lay(color, c['ink'] * 1.18, cover(frame))
        color = lay(color, color * 0.55, cover(np.abs(frame) - 0.07))
        color = lay(color, color * 1.4, self.stitch(-frame, a + z, 0.42) * 0.7)
        knee = self.f.knee_pad(t, z) + 0.2
        pad = cover(knee)
        color = lay(color, c['graphite'] * 1.02, pad)
        ribs = np.abs(np.mod((z - self.f.d['gear']['knee_pad']['z']) / 2.4 + 0.5, 1) - 0.5) * 2.4
        groove = cover(ribs - 0.16) * (knee < -1.5)
        color = lay(color, color * 0.55, groove)
        h = h - 0.15 * groove
        color = lay(color, color * 1.55, cover(np.abs(knee + 0.55) - 0.14) * 0.5)
        rough = np.where(knee < 0, 0.60, 0.88)
        if side == 'left':
            b = np.radians((t - 96 + 180) % 360 - 180) * 9.6
            box = octagon(0, 68.8, 7.2, 8.0, 1.5)(b, z)
            color = lay(color, color * 1.10, cover(box))
            color = lay(color, color * 0.55, cover(np.abs(box) - 0.09))
            flap = octagon(0, 74.4, 7.5, 2.8, 1.1)(b, z)
            color = lay(color, color * 0.55, cover(np.abs(flap) - 0.08))
            color = lay(color, color * 1.4, self.stitch(-flap, b + z, 0.4) * 0.8)
            snap = octagon(0, 72.8, 0.6, 0.6, 0.35)(b, z)
            color = lay(color, c['steel'] * 0.6, cover(snap))
            color = lay(color, color * 0.62, cover(np.abs(b) - 0.08) * (box < -0.3) * (z < 71.4))
        else:
            band, _ = self.f.thigh_strap(t % 360, z)
            down = np.abs(z - 89.5) < 6.8
            color = lay(color, self.webbing(np.where(down, z, a)), cover(band))
            color = lay(color, color * 1.5, self.stitch(-band, np.where(down, z, a), 0.3) * 0.5)
        dusty = step(46, 28, z) * (0.35 + 0.65 * noise(p, 5.0, 12))
        return lay(color, np.array([0.40, 0.37, 0.32]), dusty * 0.22), rough, 0.0, h

    def hips(self, color, h, x, y, z):
        """What is sewn on round the hips: the seam between the legs, the fly, the yoke behind, a pocket on each buttock and the
        lower ends of the belt loops."""
        ax, behind, before = np.abs(x), y < -2, y > 2
        high = z > 76
        color = lay(color, color * 0.55, cover(ax - 0.07) * high)
        color = lay(color, color * 1.4, self.stitch(ax, z + y, 0.45) * high * 0.6)
        fly = np.where(z > 87.5, np.abs(x - 3.2), np.abs(np.hypot(x, z - 87.5) - 3.2)) - 0.05
        color = lay(color, color * 1.4, cover(fly, 0.08) * (x > 0) * (z > 84.3) * before * (np.mod((z + x) / 0.5, 1) < 0.62) * 0.8)
        # Round the hips from the middle behind, cm.
        round_ = np.abs(np.arctan2(x, -(y + 1.0))) * 14.6
        yoke = np.abs(z - 94.4 + 0.06 * round_)
        color = lay(color, color * 0.60, cover(yoke - 0.06) * behind * (round_ < 24))
        color = lay(color, color * 1.4, self.stitch(yoke, round_, 0.4) * behind * (round_ < 24) * 0.7)
        pocket = octagon(9.0, 85.2, 6.5, 7.0, 1.9)(round_, z)
        color = lay(color, color * 1.05, cover(pocket) * behind)
        color = lay(color, color * 0.55, cover(np.abs(pocket) - 0.07) * behind)
        color = lay(color, color * 1.45, self.stitch(-pocket, round_ + z, 0.38) * behind * 0.8)
        color = lay(color, color * 1.45, self.stitch(np.abs(z - 90.4), round_, 0.0) * (pocket < -0.3) * behind * 0.7)
        h = h + 0.10 * cover(pocket, 0.3) * behind
        # Slanting pockets in front.
        slant = line([(10.2, 93.5), (15.4, 85.5)], 0.12)(np.abs(np.arctan2(x, y + 1.0)) * 14.6, z)
        color = lay(color, color * 0.45, cover(slant) * before)
        color = lay(color, color * 1.4, self.stitch(np.abs(slant), z, 0.45) * before * 0.6)
        return color, h

    # -- Boots: one hide from the toe to the top, the strap a darker brown of the same.
    def p_boot(self, p, t, z, side):
        c = self.c
        top = self.f.boot_top
        x, y = np.abs(p[:, 0]) - 11.6, p[:, 1]
        color, h = self.hide(c['boot'], p, 0.20, 5.0, 6)
        rough = 0.56 + 0.12 * noise(p, 2.0, 3)
        f = (t + 180) % 360 - 180
        a = np.radians(f) * np.interp(z, [8, 13, 20, 30], [4.6, 5.2, 6.0, 6.6])
        def seam(far, along, on):
            nonlocal color
            color = lay(color, color * 0.50, cover(np.abs(far) - 0.07) * on)
            color = lay(color, color * 1.55, self.stitch(np.abs(far), along, 0.35) * on * 0.7)
        # Toe cap, heel counter and the panel up the shaft.
        cap = 12.2 - 0.07 * x ** 2 + 0.2 * (6 - z) - y
        color = lay(color, color * 0.93, cover(cap))
        h = h + 0.06 * cover(cap, 0.12)
        for off in (0.12, 0.5):
            seam(cap + off, x + z, 1.0)
        seam(y + 3.4 + 0.35 * (z - 5), z, (z > 4.4) * (z < 12.6))
        seam(z - (17.0 + 2.2 * np.cos(np.radians(f))), a, np.abs(f) > 34)
        seam(np.abs(np.abs(f) - 62) * 0.1, z, (z > 17.0 + 2.2 * np.cos(np.radians(f))) * (z < top - 1.5))
        # Creases where the ankle bends, and two behind the toes.
        for k, deep in ((15.0, 0.8), (17.8, 0.6)):
            line_ = np.exp(-((z - k - 0.12 * np.abs(a)) / 0.16) ** 2) * step(95, 40, np.abs(f)) * deep
            color = lay(color, color * 0.62, line_ * 0.8)
            h = h - 0.12 * line_
        for k, deep in ((8.9, 0.7), (10.5, 1.0)):
            line_ = np.exp(-((y - k + 0.05 * x ** 2 + 0.7 * (noise(p, 2.4, 15) - 0.5)) / 0.26) ** 2) * step(3.2, 4.8, z) * deep
            color = lay(color, color * 0.66, line_ * 0.8)
            h = h - 0.12 * line_
        # Tongue, laces in relief, their hooks up the shaft and their eyelets down the instep.
        v = np.where(z < 13, np.interp(z, *self.instep), z)
        strap = np.abs(z - 12.9 + 0.9 * np.cos(np.radians(f))) - 0.95
        opening = np.interp(v, [6, 9, 14, 30], [0.95, 1.2, 1.7, 2.3])
        tongue = np.maximum(np.abs(a) - opening, 5.9 - v)
        facing = np.maximum(np.abs(a) - opening - 1.25, 4.9 - v)
        color = lay(color, color * 0.62, cover(tongue))
        h = h - 0.10 * cover(tongue, 0.2) + 0.07 * cover(facing, 0.12)
        seam(facing, v + a, (z < top - 1.5) * (y > 0))
        on = (tongue < 0.55) & (v > 6.3) & (z < top - 1.6) & (strap > 0)
        for way in (1, -1):
            lace = np.abs(np.mod(v / 2.2 + way * a / (2 * opening + 0.6) * 0.5, 1) - 0.5) * 2.2 - 0.22
            color = lay(color, c['leather'] * 0.74, cover(lace, 0.10) * on)
            h = np.where(on & (lace < 0.25), np.maximum(h, 0.16 * np.sqrt(np.clip(1 - ((lace + 0.22) / 0.30) ** 2, 0, 1))), h)
        hooks = np.hypot(np.abs(a) - opening - 0.55, (np.mod(v / 2.2 + 0.25, 1) - 0.5) * 2.2) - 0.24
        color = lay(color, c['steel'] * 0.8, cover(hooks, 0.10) * (v > 6.3) * (z < top - 1.6) * (y > 0))
        # The padded top edge.
        pad = z - (top - 1.5)
        color = lay(color, color * 0.80, cover(-pad))
        color = lay(color, color * 0.45, cover(np.abs(pad) - 0.08))
        h = h + 0.10 * cover(np.abs(pad - 0.8) - 0.35, 0.6)
        # Ankle strap with a steel clasp on the outer side.
        color = lay(color, c['boot'] * 0.62, cover(strap))
        color = lay(color, c['boot'] * 1.25, self.stitch(-strap, a, 0.28, 0.55) * 0.8)
        h = h + 0.16 * cover(strap, 0.25)
        spot = octagon(0, 0, 1.15, 0.95, 0.45)(a - 5.2, z - 12.9)
        clasp = cover(np.maximum(spot, -octagon(0, 0, 0.62, 0.42, 0.2)(a - 5.2, z - 12.9)))
        color = lay(color, c['steel'] * 0.9, clasp)
        h = h + 0.10 * clasp
        # Pull tab at the heel, in the team's colour.
        tab = octagon(0, top - 4.6, 1.5, 3.6, 0.8)(np.radians((t + 360) % 360 - 180) * 6.4, z)
        color = lay(color, self.team, cover(tab))
        color = lay(color, color * 0.62, self.stitch(-tab, z + a, 0.28, 0.5))
        h = h + 0.18 * cover(tab, 0.3)
        # The rand over the sole, scuffs where the leather meets the world, and dust.
        color = lay(color, c['boot'] * 0.55, cover(z - 3.2))
        worn = step(0.50, 0.80, noise(p * [1.0, 0.45, 1.6], 0.42, 16, 3)) * np.maximum(step(13.5, 18.5, y), step(3.6, 4.9, np.abs(x)) * step(6.0, 3.6, z))
        color = lay(color, np.array([0.45, 0.35, 0.27]), 0.42 * worn)
        rough = rough + 0.15 * worn
        color = lay(color, np.array([0.42, 0.37, 0.30]), step(8, 2.5, z) * noise(p, 3.0, 5) * 0.20)
        return color, np.where(clasp > 0.5, 0.35, rough), clasp, h

    def p_sole(self, p, t, z, side):
        color, h = self.cloth(self.c['gum'], p, 0.10, 3.0, 8)
        # Straight lugs of one width all round.
        along = np.interp(np.radians(t % 360), np.linspace(0, 2 * np.pi, 721), self.round_the_sole)
        pitch = self.round_the_sole[-1] / 34
        groove = np.abs(np.mod(along / pitch, 1) - 0.5) * pitch - 0.24
        on = cover(z - 1.3, 0.15) * cover(0.05 - z, 0.1)
        color = lay(color, color * 0.50, cover(groove) * on)
        h = h - 0.12 * cover(groove, 0.2) * on
        color = lay(color, color * 0.62, cover(np.abs(z - 1.6) - 0.08))
        # The welt the upper is sewn to, its stitches as light as the sole.
        welt = cover(2.12 - z, 0.06)
        color = lay(color, self.c['boot'] * 0.75, welt)
        color = lay(color, self.c['gum'] * 0.95, cover(np.abs(z - 2.34) - 0.045, 0.05) * (np.mod(along / 0.45, 1) < 0.6))
        # Underneath: bars across the foot and an octagon of the team's colour at the heel.
        bottom = z < 0.12
        x, y = np.abs(p[:, 0]) - 11.6, p[:, 1]
        color = lay(color, color * 0.62, step(-0.9, -0.4, y) * step(6.4, 4.6, y) * step(1.4, 0.9, z))
        bars = np.abs(np.mod((y + 0.5 * np.abs(x)) / 2.4, 1) - 0.5) * 2.4 - 0.30
        heel = octagon(0, 0, 2.3, 2.3, 1.3)(x, y + 4.6)
        color = lay(color, color * 0.50, cover(bars) * bottom * (heel > 0.3))
        color = lay(color, self.team, cover(heel) * bottom)
        color = lay(color, color * np.array([0.72, 0.66, 0.56]), step(2.4, 0.2, z) * noise(p, 2.2, 3) * 0.5)
        return color, 0.8, 0.0, h

    # -- Gloves.
    def p_wristband(self, p, t, s, side):
        """The knitted end of the sleeve; inside it is dark."""
        rel = p - self.f.W
        inside = np.hypot(rel @ self.f.out / 3.03, rel @ self.f.fore_f / 3.87) < 0.90
        color, rib = self.knit(np.radians(t) * 4.1, p, 0.62)
        color = np.where(inside[:, None], self.c['graphite'] * 0.42, color)
        return color, 0.92, 0.0, rib * ~inside

    def glove_hide(self, p):
        """The gloves' leather: a fine grain, rubbed lighter where it stands out."""
        color, h = self.hide(self.c['glove'], p, 0.16, 3.0, 5)
        grain = noise(p, 0.15, 12, 2) - 0.5
        return color * (1 + 0.08 * grain)[:, None], h + 0.009 * grain

    def sewn(self, color, h, far, along, on):
        """A seam: the groove, and a row of stitches beside it."""
        color = lay(color, color * 0.55, cover(np.abs(far) - 0.035, 0.05) * on)
        color = lay(color, color * 1.75, self.stitch(np.abs(far), along, 0.13, 0.34) * on * 0.8)
        return color, h - 0.05 * cover(np.abs(far) - 0.05, 0.08) * on

    def p_cuff(self, p, t, s, side):
        color, h = self.glove_hide(p)
        b = np.radians((t - 90 + 180) % 360 - 180) * 3.9
        # The strap round the wrist lies between two of the loft's own loops; its edges are rubbed.
        strap = np.abs(s - 54.6) - 0.85
        web = self.c['graphite'] * (1.05 + 0.12 * np.abs(np.sin(b / 0.3 * np.pi)))[:, None]
        color = lay(color, web, cover(strap, 0.06))
        color = lay(color, color * 1.4, cover(np.abs(strap + 0.10) - 0.05, 0.06) * 0.7)
        h = h + 0.12 * cover(strap, 0.12)
        # Padded knuckle bar on the back of the hand.
        bar = octagon(0, 62.7, 3.5, 1.0, 0.8)(b, s)
        color = lay(color, self.c['graphite'] * 1.35, cover(bar))
        color = lay(color, color * 1.35, cover(np.abs(bar + 0.12) - 0.05, 0.08) * 0.6)
        h = h + 0.12 * cover(bar, 0.4) - 0.08 * cover(np.abs(np.mod(b / 1.9, 1) - 0.5) * 1.9 - 0.1, 0.2) * (bar < 0)
        back = np.abs(b) < 5
        for off in (-1.4, 1.4):
            color, h = self.sewn(color, h, b - off, s, (s > 56.2) * (s < 61.2) * back)
        # The palm has a second layer, sewn on all round.
        palm = octagon(0, 60.2, 3.6, 3.6, 1.2)(np.radians((t - 270 + 180) % 360 - 180) * 3.9, s)
        color = lay(color, color * 0.84, cover(palm))
        color, h = self.sewn(color, h, palm, b + s, ~back)
        return color, 0.80, 0.0, h

    def p_finger(self, p, t, s, side):
        color, h = self.glove_hide(p)
        f = (t + 180) % 360 - 180
        # Down both sides runs a seam; the pad of the tip is a second layer.
        color, h = self.sewn(color, h, (np.abs(f) - 90) * 0.0168, s, step(-0.35, -0.7, s))
        # Where it bends the hide is creased, over the knuckle and inside: the finger is told by its length.
        bones = min((k['bones'] for k in self.f.d['hand']['fingers']), key=lambda k: abs(sum(k) + s.min()))
        for joint in (-bones[2], -bones[2] - bones[1]):
            for at, deep in ((-0.36, 0.6), (0.0, 1.0), (0.36, 0.6)):
                crease = np.exp(-((s - joint - at - 0.06 * np.cos(np.radians(t) * 2)) / 0.07) ** 2) * deep * step(20, 60, np.abs(np.abs(f) - 90))
                color, h = lay(color, color * 0.55, crease * 0.8), h - 0.02 * crease
        pad = np.maximum(np.abs(f) * 0.0168 - 1.15, np.abs(s + 1.15) - 0.95)
        color = lay(color, color * 0.82, cover(pad))
        color, h = self.sewn(color, h, pad, f * 0.0168 + s, 1.0)
        return color, 0.80, 0.0, h

    # -- Belt and steel.
    def p_belt(self, p, t, z, side):
        web = self.c['graphite'] * (0.98 + 0.22 * np.abs(np.sin(np.radians(t) * 15 / 0.20 * 1.57)))[:, None]
        top, foot = z.max(), z.min()
        edge = np.minimum(np.abs(z - top + 0.55), np.abs(z - foot - 0.55))
        web = lay(web, self.c['leather'] * 0.95, self.stitch(edge, np.radians(t) * 15, 0.0, 0.6) * 0.9)
        # Five loops of the trousers' own cloth.
        loop = np.min([np.abs((t - at + 180) % 360 - 180) for at in (27, 92, 180, 268, 333)], axis=0) * 0.27 - 0.75
        web = lay(web, web * 0.55, step(0.45, 0.0, loop) * 0.8)
        web = lay(web, np.broadcast_to(self.c['ink'] * 1.08, web.shape), cover(loop))
        web = lay(web, self.c['ink'] * 1.6, self.stitch(-loop, z, 0.2) * 0.8)
        return web, 0.78, 0.0, 0.14 * cover(loop, 0.25)

    def p_buckle(self, p, t, l, side):
        color, metal = self.steel(p, step(0.17, 0.24, l) * step(0.62, 0.55, l)), np.ones(len(p))
        k = self.f.d['harness']['adjusters']
        if p[:, 2].min() < 130 or np.abs(p[:, 0]).min() < 2:
            return color, 0.48, 1.0, 0.0
        # A ladder lock: the webbing comes up through the one slot, over the bar and down through the other.
        turn = np.radians(k['turn'])
        x, z = np.abs(p[:, 0]) - k['x'], p[:, 2] - k['z']
        across, along = x * np.cos(turn) + z * np.sin(turn), z * np.cos(turn) - x * np.sin(turn)
        opening = np.maximum(np.abs(across) - 1.85, np.abs(along) - 0.72)
        web = self.webbing(along, 1.3)
        web = lay(web, web * 0.25, step(0.16, 0.0, np.abs(np.abs(along) - 0.60)))
        on = cover(opening, 0.10)
        return lay(color, web, on), lay_number(np.full(len(p), 0.48), 0.8, on), metal * (1 - on), 0.0

    def p_plate(self, p, t, l, side):
        bevel = np.maximum(step(0.10, 0.15, l) * step(0.39, 0.34, l), step(0.58, 0.62, l) * step(0.76, 0.72, l))
        hole = l > 0.84
        c = np.where(hole[:, None], self.c['graphite'] * 0.75, self.steel(p, bevel))
        return c, np.where(hole, 0.9, 0.46), np.where(hole, 0.0, 1.0), 0.0

    def p_clip(self, p, a, b, side):
        """The rifle's clip: its bar moulded, dark; its hooks steel, worn where the weapon slides in."""
        k = self.f.d['gear']['rifle_clip']
        hook = cover(p[:, 1] - k['bar_to_y'] + 0.1, 0.1)
        color = lay(self.c['graphite'] * (1.3 + 0.3 * (noise(p, 1.0, 5) - 0.5))[:, None], self.steel(p, step(0.8, 0.95, np.abs(a) / k['wide'])), hook)
        return color, lay_number(np.full(len(p), 0.62), 0.46, hook), hook, 0.0

    def p_pouch(self, p, a, b, side):
        color, h = self.cloth(self.c['graphite'] * 1.45, p, 0.12, 3.0, 4)
        top, wide = b.max(), a.max()
        flap = top * 0.12 - b
        color = lay(color, color * 1.12, cover(flap))
        color = lay(color, color * 0.45, cover(np.abs(flap) - 0.09))
        color = lay(color, color * 1.5, self.stitch(-flap, a, 0.4) * 0.8)
        tab = octagon(0, top * 0.02, 1.1, 1.5, 0.5)(a, b)
        color = lay(color, self.c['leather'], cover(tab))
        snap = np.hypot(a, b + 0.3) - 0.42
        color = lay(color, self.c['steel'] * 0.8, cover(snap))
        return color, 0.85, 0.0, h + 0.15 * cover(tab, 0.3)

    def p_coil(self, p, t, l, side):
        # Three laid strands, dark in the grooves between them.
        twist = np.abs(np.sin(np.mod(l * 0.62 + t / 120, 1) * np.pi))
        c = self.c['rope'] * (0.62 + 0.46 * twist ** 0.6 + 0.14 * (noise(p, 0.7, 5) - 0.5))[:, None]
        return c, 0.85, 0.0, 0.10 * twist ** 0.6

    def p_tie(self, p, a, b, side):
        """The line's end wound round the coil, and the strap it hangs by."""
        tie = self.f.d['gear']['coil']['tie']
        turn = np.abs(np.sin((b + 0.10 * a) / 1.1 * np.pi)) ** 0.6
        laid_ = np.abs(np.sin((a * 1.3 + b) * np.pi)) ** 0.6
        rope = self.c['rope'] * (0.42 + 0.42 * turn + 0.18 * laid_)[:, None]
        wound = p[:, 2] < tie['z'] + tie['half'][1] + 0.05
        return np.where(wound[:, None], rope, self.webbing(b)), 0.85, 0.0, np.where(wound, 0.16 * turn, 0.0)

    def p_holster(self, p, t, l, side):
        """Moulded sheet: its edges rubbed lighter, riveted along the back, the thigh's straps through slots there."""
        k = self.f.d['gear']['holster']
        x, y, z = p.T
        c = self.c['graphite'] * (1.0 + 0.12 * noise(p, 2.2, 2))[:, None]
        outer = step(k['x'] - 0.6, k['x'] - 1.0, x)
        back = np.interp(z, *np.array(k['back_z_y'][::-1]).T)
        # The step between the slide's channel and the flat part.
        ridge = np.abs(y - np.mean(k['thick']['between_y'])) * (z < 85.5)
        c = lay(c, c * 0.62, step(0.55, 0.0, ridge) * outer)
        c = lay(c, c * 1.15, step(0.35, 0.0, np.abs(y - k['thick']['between_y'][1] - 0.15)) * outer * 0.8)
        for at in k['strap_z']:
            band = np.maximum(np.abs(z - at) - k['strap_width'] / 2, y - back - 2.1)
            c = lay(c, self.webbing(y, 1.15), cover(band) * outer)
            c = lay(c, c * 0.30, cover(np.abs(y - back - 2.2) - 0.14) * (np.abs(z - at) < k['strap_width'] / 2 + 0.2) * outer)
        rivets = np.min([np.hypot(y - back - 0.75, z - at) for at in (83.0, 75.8, 68.6)], axis=0)
        c = lay(c, self.c['steel'] * 0.55, cover(rivets - 0.33, 0.1) * outer)
        # Rubbed where hands and doorposts touch it: the rim of its mouth, the outline, the foot.
        worn = step(0.10, 0.0, np.abs(l - 0.3)) * 0.55 + step(0.55, 0.1, np.minimum(np.abs(y - back), z - 64.4)) * 0.35
        c = lay(c, c * 1.3, np.clip(worn, 0, 1))
        # Nobody sees far into its mouth.
        return lay(c, c * 0.3, step(0.215, 0.18, l)), 0.58, 0.0, 0.0

    def p_hood(self, p, t, l, side):
        """The tab that holds the pistol, with its snap."""
        c = self.webbing(p[:, 1], 1.25)
        snap = np.hypot(p[:, 1] - self.f.d['gear']['holster']['hood']['y'], l - 2.4) - 0.42
        return lay(c, self.c['steel'] * 0.55, cover(snap, 0.1)), 0.7, 0.0, 0.0

    # -- Head.
    def hair_colour(self, p):
        """The same strands on the hair and on the scalp round it, so that nobody sees where the one begins."""
        fine, mid = self.f.strands(p, 0.065, 3, 1, 6.0), self.f.strands(p, 0.32, 2, 2, 7.0)
        high, number = self.f.locks(p)
        # Deep between the locks, light where one stands up, and each a little lighter or darker than its neighbour.
        # Where the head turns over to its sides the strands catch the sky in one broad band.
        # A lock stands out for a finger's length and is lost among the others: drawn from brow to nape they look like planks.
        clear = np.clip(2.2 * noise(p, 2.0, 31, 1) - 0.45, 0.1, 1.2)
        turn = np.exp(-((p[:, 2] - 170.4 - 0.12 * p[:, 1]) / 1.5) ** 2)
        return self.c['hair'] * (0.85 + (0.22 * (high - 0.5) + 0.13 * (number - 0.5)) * clear + 0.36 * fine + 0.06 * mid + 0.30 * turn * (fine - 0.10))[:, None], fine

    def fallen(self, color, h, p):
        """The locks on the brow: each a bundle of strands that part at its end, with its shadow on the skin."""
        x, y, z = p.T
        front = step(4.0, 6.0, y)
        k = self.f.d['hair']['locks']
        def bundle(path, wide, dx=0.0, dz=0.0):
            s = np.linspace(0, 1, 60)
            path = np.array(path, float)
            line_ = np.stack([pchip(np.linspace(0, 1, len(path)), path[:, i], s) for i in (0, 1)], 1)
            ahead = np.gradient(line_, axis=0)
            ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
            off = np.stack([x - dx, z - dz], 1)[:, None] - line_[None]
            i = np.argmin((off ** 2).sum(2), 1)
            off = off[np.arange(len(x)), i]
            across = (off[:, 0] * ahead[i, 1] - off[:, 1] * ahead[i, 0]) / (wide / 2)
            past = np.maximum((off * ahead[i]).sum(1), 0)
            return s[i] + past / 5.0, across
        for n, lock in enumerate(k['each']):
            s, across = bundle(lock['path'], lock['width'], 0.10, -0.22)
            color = lay(color, color * np.array([0.60, 0.50, 0.46]), step(1.25, 0.55, np.abs(across) + 0.9 * step(0.55, 1.02, s)) * step(0.15, 0.4, s) * step(1.12, 1.0, s) * front * 0.75)
            s, across = bundle(lock['path'], lock['width'])
            strand = noise(np.stack([across * 2.1 + 0.8 * s, s * 0.7, 0 * s + n], -1), 0.42, 40 + n, 2)
            # Some strands are shorter than others, and all run together towards their end.
            size = np.clip(1 - (s / (0.84 + 0.26 * strand)) ** 2.2, 0, 1) ** 0.8
            on = step(1.06, 0.92, np.abs(across) / np.maximum(size, 0.02)) * (size > 0.02) * front
            round_ = np.sqrt(np.clip(1 - across ** 2, 0, 1))
            own = self.c['hair'] * (0.85 + 0.30 * round_ + 0.70 * (strand - 0.4))[:, None]
            color = lay(color, own, on * step(0.0, 0.25, s))
            h = h + k['relief'] * (round_ + 0.5 * strand) * on * step(0.05, 0.35, s)
        return color, h

    def p_head(self, p, t, z, side):
        d = self.f.d['head']
        x, y = p[:, 0], p[:, 1]
        ax = np.abs(x)
        front = step(1.5, 4.0, y)
        skin = self.c['skin']
        blotch, pore = noise(p, 2.6, 3) - 0.5, noise(p, 0.22, 4, 2) - 0.5
        color = skin * (1 + 0.06 * blotch + 0.04 * pore)[:, None]
        spot = lambda cx, cz, sx, sz: np.exp(-((ax - cx) / sx) ** 2 - ((z - cz) / sz) ** 2) * front
        # Warm where blood shows: the nose and its wings most of all.
        color = lay(color, np.array([0.76, 0.40, 0.32]), 0.12 * spot(4.6, 159.4, 2.0, 1.7) + 0.24 * spot(0, 159.0, 1.0, 0.9) + 0.14 * spot(1.4, 158.6, 0.5, 0.6))
        # A painter's shade: the sockets, beside the nose, under it and under the lip, under the cheekbone; all of it a warm brown.
        shade_ = np.array([0.52, 0.31, 0.22])
        color = lay(color, shade_, 0.32 * spot(1.8, 162.8, 0.8, 0.8) + 0.24 * spot(3.3, 163.3, 1.7, 0.40) + 0.14 * spot(3.2, 162.3, 2.2, 1.3) + 0.12 * spot(2.8, 160.9, 1.3, 0.3) + 0.20 * spot(1.85, 158.8, 0.30, 0.7) + 0.06 * spot(0, 157.1, 0.3, 0.45) + 0.18 * spot(0, 154.0, 1.2, 0.35))
        color = lay(color, shade_, 0.13 * np.exp(-((z - 157.6 + 0.35 * (y - 5)) / 1.3) ** 2) * step(4.0, 5.6, ax) * step(1.0, 4.0, y))
        # The jaw throws its shade on the neck: without it the edge shows as a pale line from ear to chin.
        away, jaw = np.abs((t + 180) % 360 - 180), d['jaw']
        under = pchip(np.array(jaw['t'], float), np.array(jaw['z'], float), away) - z
        color = lay(color, np.array([0.46, 0.335, 0.275]), 0.34 * step(-0.9, 0.5, under) * step(6.0, 1.2, under) * step(116, 98, away))
        # The fold from the nose's wing to the corner of the mouth.
        fold = line([(1.75, 158.9), (2.25, 157.9), (2.75, 156.7), (2.95, 155.7)], 0.0)(ax, z)
        color = lay(color, shade_, 0.20 * np.exp(-(fold / 0.20) ** 2) * front)
        # And its light: brow, bridge and tip of the nose, cheekbones, chin.
        light = np.array([0.90, 0.68, 0.53])
        color = lay(color, light, 0.24 * spot(2.6, 166.4, 2.6, 1.0) + 0.06 * spot(0, 161.4, 0.5, 1.6) + 0.12 * spot(0, 159.4, 0.5, 0.4) + 0.14 * spot(4.5, 160.8, 1.6, 1.0) + 0.14 * spot(0, 152.7, 1.1, 0.5) + 0.12 * spot(3.2, 163.6, 1.4, 0.25))
        # The jaw's edge catches every light: between beard and shade it drew a pale line.
        color = lay(color, np.array([0.46, 0.335, 0.275]), 0.30 * np.exp(-((under + 0.45) / 0.55) ** 2) * step(118, 100, away) * step(12, 30, away))
        color, stubble = self.beard(color, p, z, under)
        color = self.mouth(color, ax, z, front)
        # Nostrils: drops that lean outward.
        a, b = ax - 0.76, z - 158.2
        a, b = a * 0.82 + b * 0.57, -a * 0.57 + b * 0.82
        nostril = np.hypot(a / 0.27, b / (0.12 * (1 - 0.35 * np.clip(a / 0.27, -1, 1)))) - 1
        color = lay(color, np.array([0.30, 0.16, 0.12]), step(0.7, -0.45, nostril) * front * 0.75)
        color, eyes, self.iris_at = self.eyes(color, x, ax, z, front)
        self.eyes_at = eyes
        # Brows, hair by hair, thin at their edges.
        q = d['brow_hair']
        line_ = np.array(q['line'])
        centre, half = np.interp(ax, line_[:, 0], line_[:, 1]), np.interp(ax, line_[:, 0], q['thick']) / 2
        brow = np.where((ax > line_[0, 0] - 0.25) & (ax < line_[-1, 0] + 0.15), np.abs(z - centre) - half, 1.0)
        brow = np.maximum(brow, line_[0, 0] - 0.1 + 0.2 * (z - centre) - ax)
        hairs = noise(np.stack([ax * 0.8 + z * 0.8, z * 0.3 - ax * 0.25, 0 * x], -1), 0.16, 2, 1)
        scar = line(d['scar']['line'], 0.0)(x, z)
        thick = step(0.24, -0.20, brow + 0.22 * (hairs - 0.5)) * front
        color = lay(color, np.array([0.235, 0.155, 0.115]), thick * (0.70 + 0.22 * hairs) * step(0.02, 0.13, scar))
        # The scar lies in the skin: a little paler, and pressed in.
        old = step(0.11, 0.02, scar) * front
        color = lay(color, np.minimum(skin * 1.04, 1), old * 0.6)
        # The hair's own roots and the short sides.
        long_edge = self.f.hair_edge(away, p)
        hairline = pchip([0, 34, 46, 60, 74, 84, 96, 112, 135, 180], [168.2, 168.9, 167.0, 165.4, 162.6, 160.6, 163.2, 158.2, 156.0, 155.4], away)
        # In front it begins with single hairs, over a centimetre, not with an edge.
        roots, ahead = self.f.strands(p, 0.13, 31, 1) - 0.5, step(46, 30, away)
        hairline = hairline + 0.5 * (noise(p, 1.1, 21, 2) - 0.5)
        # How far a place is into the hair: single strands reach out of it, each running to a point.
        into = (z - hairline) + 2.3 * roots * ahead
        hair, _ = self.hair_colour(p)
        speck = noise(p, 0.13, 6, 1) - 0.5
        short = step(hairline - 0.75 + 0.3 * ahead, hairline + 0.75 - 0.2 * ahead, z) * (0.50 + 0.34 * step(hairline, hairline + 4.0, z)) * (1 + 0.16 * speck)
        full = step(long_edge - 2.4, long_edge - 0.5, z) * step(-0.25 - 0.35 * ahead, 0.4 + 0.75 * ahead, into)
        color = lay(color, self.c['hair'] * 1.3, np.clip(short, 0, 1))
        color = lay(color, hair, full)
        color, h = self.fallen(color, 0.008 * pore - 0.035 * old, p)
        # The nose and the forehead shine, the cheeks do not.
        rough = 0.62 + 0.06 * blotch + 0.05 * stubble - 0.17 * spot(0, 160.0, 1.1, 2.4) - 0.14 * spot(0, 167.0, 4.0, 1.8) - 0.18 * spot(0, 155.5, 2.0, 0.8)
        rough = lay_number(rough, 0.76, np.maximum(full, np.clip(short, 0, 1)))
        # The eye's own light is painted; a broad gloss over it would veil the iris.
        return color, lay_number(rough, 0.95, eyes), 0.0, h

    def beard(self, color, p, z, under):
        """A day's growth, darker and cooler than the skin: over the lip, on the chin and along the jaw up to the short sides,
        thin at its edge on the cheek and gone some centimetres down the neck. Also how thick it stands."""
        ax, y = np.abs(p[:, 0]), p[:, 1]
        edge = np.interp(y, [-1.0, 1.5, 4.0, 7.0, 9.0], [160.6, 159.4, 157.5, 156.3, 155.8])
        on = step(1.0, -0.9, z - edge + 1.1 * (noise(p, 0.8, 14) - 0.5)) * step(3.6, 0.8, under) * step(-2.4, -0.8, y)
        lip = step(0.95, 0.35, np.abs(z - 157.05 + 0.10 * ax)) * step(3.0, 2.2, ax) * (1 - 0.5 * step(0.35, 0.05, ax)) * step(1.5, 4.0, y)
        on = np.maximum(on * (1 - 0.35 * step(0.8, 0.2, np.abs(z - 154.2)) * step(0.5, 1.2, ax) * step(2.6, 1.8, ax)), lip)
        # It stands thickest round the mouth and on the chin.
        thick = 0.24 + 0.17 * np.exp(-(ax / 2.9) ** 4 - ((z - 154.8) / 2.7) ** 4) * step(1.5, 4.0, y)
        return lay(color, np.array([0.27, 0.225, 0.20]), on * (thick + 0.20 * (noise(p, 0.15, 6, 1) - 0.5))), on

    def mouth(self, color, ax, z, front):
        m = self.f.d['head']['mouth']
        wide = np.clip(1 - (ax / m['half_width']) ** 2, 0, 1)
        # Two low peaks with a dip between them.
        bow = 1 - 0.42 * np.exp(-(ax / 0.30) ** 2) + 0.20 * np.exp(-((ax - 0.62) / 0.34) ** 2)
        above, below = m['line_z'] + m['upper'] * wide ** 0.75 * bow, m['line_z'] - m['lower'] * wide ** 0.6
        upper, lower = np.maximum(z - above, m['line_z'] - z), np.maximum(below - z, z - m['line_z'])
        on = lambda far: step(0.16, -0.20, np.maximum(far, ax - m['half_width'])) * front
        color = lay(color, np.array([0.58, 0.345, 0.29]), on(upper) * 0.75)
        color = lay(color, np.array([0.68, 0.42, 0.355]), on(lower) * 0.70)
        color = lay(color, np.array([0.80, 0.54, 0.45]), np.exp(-(ax / 1.1) ** 2 - ((z - m['line_z'] + 0.45) / 0.17) ** 2) * front * 0.30)
        gape = np.abs(z - m['line_z'] - m['corners_up'] * (ax / m['half_width']) ** 2 + 0.06 * np.cos(ax * 1.6)) - 0.03 - 0.015 * wide
        return lay(color, np.array([0.30, 0.15, 0.12]), step(0.09, -0.02, gape) * step(m['half_width'] + 0.1, m['half_width'] - 0.35, ax) * front)

    def eyes(self, color, x, ax, z, front):
        """Both eyes with their lids and lashes; also where they lie, and of that the iris."""
        e = self.f.d['head']['eye']
        u, v, top, low = self.f.eye_opening(ax, z)
        inside = np.where(np.abs(u) < 1, np.maximum(v - top, low - v), 1.0)
        # An eyeball lies in the shade of its socket: painted white it stares out of the face.
        white = np.array([0.555, 0.52, 0.485])
        eye = white * (1 - 0.26 * np.abs(u) ** 2)[:, None]
        eye = lay(eye, np.array([0.74, 0.46, 0.39]), step(-0.74, -1.0, u) * 0.8)
        r = np.hypot(ax - e['at'][0], v - 0.05)
        iris = self.c['eye'] * (0.72 + 0.22 * step(0.22, 0.5, r) + 0.30 * step(0.2, -0.4, v))[:, None]
        eye = lay(eye, iris, cover(r - e['iris'], 0.09))
        eye = lay(eye, self.c['eye'] * 0.36, cover(np.abs(r - e['iris'] + 0.02) - 0.065, 0.10) * 0.9)
        eye = lay(eye, np.array([0.03, 0.025, 0.02]), cover(r - e['pupil'], 0.08))
        # The lid's shade lies over the iris too, so that he looks at you and does not stare.
        eye = lay(eye, eye * np.array([0.45, 0.40, 0.37]), step(0.40, 0.02, top - v) * 0.92)
        glint = np.hypot(x - np.sign(x) * e['at'][0] + 0.18, v - 0.17) - 0.07
        eye = lay(eye, np.array([0.95, 0.95, 0.94]), cover(glint, 0.08))
        there = cover(inside, 0.09) * front
        iris_ = there * cover(r - e['iris'], 0.09) * (1 - cover(glint, 0.08))
        color = lay(color, eye, there)
        dark, mild = np.array([0.10, 0.065, 0.055]), np.array([0.50, 0.31, 0.24])
        across = step(1.03, 0.94, np.abs(u)) * front
        lash = np.abs(v - top - 0.03) - 0.075 - 0.03 * np.clip(u, 0, 1)
        color = lay(color, dark, step(0.05, -0.03, lash) * across)
        color = lay(color, mild, step(0.08, -0.03, np.abs(v - low + 0.03) - 0.02) * across * 0.6)
        crease = np.exp(-((v - top - 0.36) / 0.085) ** 2) * step(1.05, 0.8, np.abs(u)) * front
        color = lay(color, mild, crease * 0.70)
        color = lay(color, np.array([0.86, 0.63, 0.50]), np.exp(-((v - top - 0.17) / 0.07) ** 2) * step(0.95, 0.6, np.abs(u)) * front * 0.30)
        return color, there, iris_

    def p_ear(self, p, t, l, side):
        color = self.c['skin'] * (1 + 0.05 * (noise(p, 1.0, 2) - 0.5))[:, None]
        color = lay(color, np.array([0.76, 0.41, 0.33]), 0.14 + 0.22 * step(0.6, 0.95, l))
        color = lay(color, np.array([0.50, 0.30, 0.22]), step(0.42, 0.12, l) * 0.6)
        return color, 0.58, 0.0, 0.0

    def p_hair(self, p, t, l, side):
        color, fine = self.hair_colour(p)
        color, h = self.fallen(color, 0.04 * fine, p)
        return color, 0.73, 0.0, h

    def p_tuft(self, p, t, s, side):
        """Strand beside strand, from root to tip."""
        strand = noise(np.stack([np.radians(t) * 1.4, s * 0.5, 0 * s], -1), 0.4, 8, 2)
        return self.c['hair'] * (0.90 + 0.46 * strand)[:, None], 0.73, 0.0, 0.05 * strand

    def p_bare(self, p, t, l, side):
        return np.broadcast_to(np.array([0.62, 0.60, 0.58]), p.shape).copy(), 0.8, 0.0, 0.0


def shade(figure, painter, ahead, up=(0, 0, 1), zoom=8.0, middle=(0, 0, 88), size=(1000, 1500), fine=2, outline=0.55, flat=False, extra=None, occlusion=None, soft=True):
    """An orthographic picture: RGB and coverage, `zoom` pixels to the centimetre."""
    parts = figure.parts + (extra or [])
    points, normals, tris, who = join(parts)
    if occlusion is None:
        occlusion = sky(points, normals, tris, caster=coarse(parts))
    right, over, ahead = basis(ahead, up)
    w, h = size[0] * fine, size[1] * fine
    k = zoom * fine
    local = points - np.asarray(middle, float)
    xy = np.stack([w / 2 + local @ right * k, h / 2 - local @ over * k], 1)
    depth = local @ ahead
    a = tris
    faces = np.cross(points[a[:, 1]] - points[a[:, 0]], points[a[:, 2]] - points[a[:, 0]])
    mean = normals[a].sum(1)
    seen = (mean @ ahead) < 0.25 * np.linalg.norm(mean, axis=1)
    index = np.nonzero(seen)[0]
    near, number = raster(xy[a[index]], depth[a[index]], w, h)
    rows, cols = np.nonzero(number >= 0)
    at = index[number[rows, cols]]
    A, B, C = (xy[a[at, i]] for i in range(3))
    fx, fy = cols + 0.5, rows + 0.5
    D = (B[:, 0] - A[:, 0]) * (C[:, 1] - A[:, 1]) - (B[:, 1] - A[:, 1]) * (C[:, 0] - A[:, 0])
    w1 = ((fx - A[:, 0]) * (C[:, 1] - A[:, 1]) - (fy - A[:, 1]) * (C[:, 0] - A[:, 0])) / D
    w2 = ((B[:, 0] - A[:, 0]) * (fy - A[:, 1]) - (B[:, 1] - A[:, 1]) * (fx - A[:, 0])) / D
    share = np.stack([1 - w1 - w2, w1, w2], 1)[..., None]
    mixin = lambda v: (v[a[at]] * share).sum(1) if v.ndim == 2 else (v[a[at]] * share[..., 0]).sum(1)
    bind = np.concatenate([g.p.reshape(-1, 3) for g in parts])
    vs = np.concatenate([g.v.ravel() for g in parts])
    us = np.concatenate([g.u.ravel() for g in parts])
    n = mixin(normals)
    b, v, ao, d_ = mixin(bind), mixin(vs), mixin(occlusion), mixin(depth)
    # Angles are blended round the circle.
    s_, c_ = np.sin(np.radians(us)), np.cos(np.radians(us))
    ang = np.degrees(np.arctan2(mixin(s_), mixin(c_))) % 360
    linear_u = mixin(us)
    part = who[at]
    color, rough, metal, height = np.zeros((len(at), 3)), np.zeros(len(at)), np.zeros(len(at)), np.zeros(len(at))
    for i, g in enumerate(parts):
        m = part == i
        if m.any():
            q = linear_u[m] if g.name in ('pouch', 'tie') else ang[m]
            if hasattr(g, 'texture'):
                color[m], rough[m], metal[m], height[m] = g.texture(b[m], linear_u[m], v[m])
            else:
                color[m], rough[m], metal[m], height[m] = painter(g.name, b[m], q, v[m], g.side)
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    if soft:
        n = melt(n, part, parts, rows, cols, (h, w), k, near)
    # The painted height bends the normal.
    H = np.full((h, w), np.nan)
    H[rows, cols] = height
    P = np.full((h, w), -1)
    P[rows, cols] = part
    gx, gy = np.zeros((h, w)), np.zeros((h, w))
    same = (P[:, 2:] == P[:, :-2]) & (P[:, 2:] >= 0)
    gx[:, 1:-1] = np.where(same, (H[:, 2:] - H[:, :-2]) * k / 2, 0)
    same = (P[2:] == P[:-2]) & (P[2:] >= 0)
    gy[1:-1] = np.where(same, (H[:-2] - H[2:]) * k / 2, 0)
    gx, gy = np.clip(np.nan_to_num(gx), -1.2, 1.2), np.clip(np.nan_to_num(gy), -1.2, 1.2)
    n = n - right * gx[rows, cols][:, None] - over * gy[rows, cols][:, None]
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    base = np.clip(color, 0, 1) ** 2.2
    if flat:
        light = base
    else:
        view = -ahead
        up3 = np.asarray(up, float)
        lamps = ((view * 0.75 - right * 0.72 + over * 0.95, 2.55, (1.0, 0.965, 0.90)), (-view * 0.75 + right * 0.85 + over * 0.55, 1.05, (0.85, 0.93, 1.0)))
        light = np.zeros_like(base)
        f0 = 0.04 * (1 - metal)[:, None] + base * metal[:, None]
        body = base * (1 - metal)[:, None]
        facing = np.clip(n @ view, 0.03, 1)
        for d, power, tint in lamps:
            d = d / np.linalg.norm(d)
            lit = np.clip(n @ d, 0, 1) * (0.35 + 0.65 * step(0.15, 0.65, ao))
            half = (view + d) / np.linalg.norm(view + d)
            nh = np.clip(n @ half, 0, 1)
            a2 = np.maximum(rough, 0.12) ** 4
            gg = a2 / (np.pi * (nh * nh * (a2 - 1) + 1) ** 2)
            kk = (rough + 1) ** 2 / 8
            vis = 1 / ((facing * (1 - kk) + kk) * (np.clip(n @ d, 0.02, 1) * (1 - kk) + kk) * 4)
            fr = f0 + (1 - f0) * (1 - max(view @ half, 0)) ** 5
            light += (body / np.pi + np.minimum(gg * vis, 6)[:, None] * fr) * (lit * power)[:, None] * np.asarray(tint)
        tz = np.clip(n[:, 2] * 0.5 + 0.5, 0, 1)[:, None]
        amb = np.array((0.42, 0.40, 0.37)) * (1 - tz) + np.array((0.78, 0.83, 0.90)) * tz
        light += (body + f0 * 0.5) * amb * 0.62 * (ao ** 1.25)[:, None]
        edge = (1 - facing) ** 3
        light += (0.05 * edge * ao)[:, None] * np.array((0.8, 0.9, 1.0))
        light *= 0.98
        curve = lambda v: v * (2.51 * v + 0.03) / (v * (2.43 * v + 0.59) + 0.14)
        grey = (light @ np.array([0.2126, 0.7152, 0.0722]))[:, None]
        light = 0.35 * curve(light) + 0.65 * light * curve(grey) / np.maximum(grey, 1e-5)
    image = np.zeros((h, w, 4))
    image[rows, cols, :3] = np.clip(light, 0, 1) ** (1 / 2.2)
    image[rows, cols, 3] = 1
    if outline:
        groups = {}
        gid = np.array([groups.setdefault('trousers' if g.group == 'trousers' else g.group + g.side, len(groups)) for g in parts])
        G = np.full((h, w), -1)
        G[rows, cols] = gid[part]
        Z = np.where(np.isfinite(near), near, 1e3)
        ink = np.zeros((h, w))
        for dy, dx in ((0, 1), (1, 0)):
            s0, s1 = (slice(0, h - dy), slice(0, w - dx)), (slice(dy, h), slice(dx, w))
            jump = np.abs(Z[s0] - Z[s1])
            e = np.where((G[s0] != G[s1]), np.where(jump > 0.8, 1.0, 0.35), np.where(jump > 2.2, 0.8, 0))
            ink[s0] = np.maximum(ink[s0], e)
            ink[s1] = np.maximum(ink[s1], e)
        ink = ink * (image[..., 3] > 0)
        image[..., :3] *= (1 - outline * ink)[..., None]
    out = image.reshape(size[1], fine, size[0], fine, 4)
    alpha = out[..., 3:].mean((1, 3))
    rgb = (out[..., :3] * out[..., 3:]).sum((1, 3)) / np.maximum(out[..., 3:].sum((1, 3)), 1e-6)
    return np.concatenate([rgb, alpha], -1), occlusion


def melt(n, part, parts, rows, cols, shape, k, near):
    """Where two parts of one garment meet, their normals run into each other, as cloth sewn together does."""
    family = {'jacket': 1, 'sleeve': 1, 'trouser': 2, 'cuff': 3, 'finger': 3, 'bare': 4}
    fam = np.array([family.get(g.name, 0) for g in parts])[part]
    N, G, W = np.zeros(shape + (3,), np.float32), np.zeros(shape, np.int8), np.zeros(shape, np.int32) - 1
    N[rows, cols], G[rows, cols], W[rows, cols] = n, fam, part
    out = n.copy()
    for f, reach in ((1, 1.1), (2, 1.5), (3, 0.35), (4, 1.2)):
        m = G == f
        if not m.any():
            continue
        edge = np.zeros(shape, bool)
        Z = np.where(np.isfinite(near), near, 1e3)
        for dy, dx in ((0, 1), (1, 0)):
            s0, s1 = (slice(0, shape[0] - dy), slice(0, shape[1] - dx)), (slice(dy, shape[0]), slice(dx, shape[1]))
            e = m[s0] & m[s1] & (W[s0] != W[s1]) & (np.abs(Z[s0] - Z[s1]) < 0.9)
            edge[s0] |= e
            edge[s1] |= e
        if not edge.any():
            continue
        r = max(int(reach * k), 1)
        near_edge = box(edge.astype(np.float32), r) > 1e-6
        weight = box(edge.astype(np.float32), r)
        weight = np.clip(weight / max(np.percentile(weight[edge], 30), 1e-6), 0, 1)
        total = box(m.astype(np.float32), r)
        smooth = np.stack([box(N[..., i] * m, r) for i in range(3)], -1) / np.maximum(total, 1e-6)[..., None]
        mine = fam == f
        w = (weight * near_edge)[rows[mine], cols[mine]][:, None]
        out[mine] = out[mine] * (1 - w) + smooth[rows[mine], cols[mine]] * w
    return out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)


def box(v, r):
    for axis in (0, 1):
        for _ in range(2):
            pad = [(0, 0), (0, 0)]
            pad[axis] = (r + 1, r)
            c = np.cumsum(np.pad(v, pad), axis, dtype=np.float64)
            n = v.shape[axis]
            v = ((c.take(np.arange(2 * r + 1, 2 * r + 1 + n), axis) - c.take(np.arange(n), axis)) / (2 * r + 1)).astype(np.float32)
    return v
