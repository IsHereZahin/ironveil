"""The parachute's pack and harness, worn over the player's body from the plane until the ground: a container of two
chambers on the back, padded straps over the shoulders with rings the risers hang on, a chest strap, a pull handle and a
loop round each thigh. Fitted to the body itself: every strap is laid on it by rays, and moves with the bones under it.

    python Tools/BuildCharacter.py              (when the body has changed)
    python Tools/BuildPack.py                   writes the packs beside the body, for IronveilCharacterCommandlet (-Only=Pack)
    python Tools/BuildPack.py <folder>          and pictures of them on the body, without the engine

Two packs share one sheet: Pack, closed, and PackOpen, its lower chamber empty and its flaps hanging, once the canopy is out.
Each has a plain level of itself for other players' eyes, painted by the same sheet, and what stands off the body thicker in
it: seen on edge ten metres away, true webbing is less than a pixel and comes and goes as black dots. Written under
Local/Sources/Made/Character as BuildCharacter.py writes the body: Pack.body, PackOpen.body and
Rigger_Pack_{colour,normal,mask}.png. The body's own space: x its left, y ahead, z up, centimetres.
"""
import os
import struct
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from BuildItems import clasp  # noqa: E402
from ItemModeller import BARE, Model, Sheet, cloth, line, rect, render, webbing, write_mesh  # noqa: E402

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Local', 'Sources', 'Made', 'Character')

SLATE = cloth((0.225, 0.245, 0.262))
CANVAS = cloth((0.415, 0.405, 0.335))
PADDED = cloth((0.150, 0.157, 0.168), 0.7)
BELT = webbing((0.185, 0.188, 0.190))
PALE_BELT = webbing((0.415, 0.405, 0.335))
AMBER = webbing((0.80, 0.43, 0.10))
STEEL = BARE.but(color=(0.55, 0.56, 0.57))
PRINT = (0.80, 0.80, 0.74)

#: The body's back under the pack: y of a flat board laid on it, by height.
BACK_HEIGHTS = (102.0, 112.0, 121.0, 130.0, 138.0, 147.0)
BACK_AT = (-13.4, -13.4, -15.2, -15.9, -14.9, -12.8)
#: Bones a strap never follows: the arms' own swing would tear it off the shoulder.
NOT_FOLLOWED = ('upperarm', 'lowerarm', 'hand', 'thumb', 'index', 'middle', 'ring', 'pinky', 'calf', 'foot', 'ball')


class Wearer:
    """The body as BuildCharacter.py wrote it: its finest level, to lay straps on and to take their bones from."""

    def __init__(self):
        with open(os.path.join(OUT, 'Rigger.body'), 'rb') as f:
            assert f.read(4) == b'IVBD'
            _, bones, _ = struct.unpack('<3i', f.read(12))
            start = f.tell()
            self.names = []
            for _ in range(bones):
                length, = struct.unpack('<i', f.read(4))
                self.names.append(f.read(length).decode())
                f.read(60)
            end = f.tell()
            f.seek(start)
            self.skeleton = f.read(end - start)
            corners, triangles = struct.unpack('<2i', f.read(8))
            wedge = np.frombuffer(f.read(corners * 48), '<f4').reshape(corners, 12).astype(float)
            self.p, self.n, self.uv = wedge[:, :3], wedge[:, 3:6], wedge[:, 10:12]
            self.bone = np.frombuffer(f.read(corners * 16), '<i4').reshape(corners, 4)
            self.share = np.frombuffer(f.read(corners * 16), '<f4').reshape(corners, 4).astype(float)
            self.t = np.frombuffer(f.read(triangles * 12), '<i4').reshape(triangles, 3)
            self.material = np.frombuffer(f.read(triangles * 4), '<i4')
        self.weight = np.zeros((corners, bones))
        np.add.at(self.weight, (np.arange(corners)[:, None], self.bone), self.share)
        arm = np.array([any(n.startswith(k) for k in NOT_FOLLOWED[:8]) for n in self.names])
        self.on_arm = self.weight[:, arm].sum(1)
        self.corner = self.p[self.t]

    def only(self, wanted):
        """The triangles whose corners all satisfy wanted(points, share of the arms)."""
        return self.corner[wanted(self.p, self.on_arm)[self.t].all(1)]


class Kit(Model):
    """A model that knows its charts by name, so its light twin can wear the fine one's."""

    def __init__(self, name, light=False):
        super().__init__(name)
        self.light, self.known = light, {}

    def keep(self, name, faces):
        for side, chart in vars(faces).items():
            if chart is not None and hasattr(chart, 'low'):
                self.known[name, side] = chart
        return faces


def outermost(corners, origin, toward, within=1e9):
    """How far from `origin` along the unit vector `toward` the last of the triangles is hit; NaN when none is."""
    a, u, v = corners[:, 0], corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]
    h = np.cross(toward, v)
    det = (u * h).sum(1)
    det = np.where(np.abs(det) < 1e-9, 1e-9, det)
    s = origin - a
    p = (s * h).sum(1) / det
    q_ = np.cross(s, u)
    q = (q_ @ toward) / det
    r = (v * q_).sum(1) / det
    hit = r[(p >= -1e-6) & (q >= -1e-6) & (p + q <= 1 + 1e-6) & (r > 0) & (r < within)]
    return hit.max() if len(hit) else np.nan


def curve(points, count):
    """An even run of `count` points along a smooth curve through `points`."""
    points = np.asarray(points, float)
    padded = np.concatenate([2 * points[:1] - points[1:2], points, 2 * points[-1:] - points[-2:-1]])
    t = np.linspace(0, 1, 24, endpoint=False)[:, None]
    run = []
    for p0, p1, p2, p3 in zip(padded, padded[1:], padded[2:], padded[3:]):
        run.append(0.5 * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t ** 2 + (3 * p1 - p0 - 3 * p2 + p3) * t ** 3))
    run = np.concatenate(run + [points[-1:]])
    far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(run, axis=0), axis=1))]
    at = np.linspace(0, far[-1], count)
    return np.stack([np.interp(at, far, run[:, k]) for k in range(3)], 1)


def lay(corners, guide, cores, width, lift, count, within=1e9, pull=40):
    """
    A strap's way round the body: `guide` its rough course outside, `cores` the points it is pulled towards. Gives back
    the path, lying `lift` off the body and drawn tight over hollows, and the way it faces at every point.
    """
    guide, cores = curve(guide, count), curve(cores, count)
    toward = guide - cores
    toward /= np.linalg.norm(toward, axis=1, keepdims=True)
    ahead = np.gradient(guide, axis=0)
    ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
    across = np.cross(ahead, toward)
    across /= np.linalg.norm(across, axis=1, keepdims=True)
    sides = []
    for side in (-0.42, 0.0, 0.42):
        far = np.array([outermost(corners, c + a * side * width, d, within) for c, a, d in zip(cores, across, toward)])
        known = np.isfinite(far)
        far = np.interp(np.arange(count), np.flatnonzero(known), far[known])
        for _ in range(pull):
            # Tight: never below the line between its neighbours.
            far[1:-1] = np.maximum(far[1:-1], (far[:-2] + far[2:]) / 2)
        sides.append(cores + across * side * width + toward * far[:, None])
    left, middle, right = sides
    up = np.cross(right - left, ahead)
    up /= np.linalg.norm(up, axis=1, keepdims=True)
    up *= np.sign((up * toward).sum(1, keepdims=True))
    # Off the body by whichever of the three stands proudest.
    chord = (left + right) / 2
    proud = np.maximum(((middle - chord) * up).sum(1), 0)
    return chord + up * (proud + lift)[:, None], up


def back_line(z):
    return np.interp(z, BACK_HEIGHTS, BACK_AT)


#: From a cushion's space (x along it, y across, z its thickness) to the wearer's back: x up, y to the right, z behind.
TO_BACK = np.array([[0.0, -1.0, 0.0], [0.0, 0.0, -1.0], [1.0, 0.0, 0.0]])


def container(m, opened):
    """What is carried on the back, made lying down and then stood up against it."""
    first = m.mark()

    def low(x, y):
        # Its corners come forward a little round the ribs.
        return -back_line(x) - 0.045 * np.maximum(np.abs(y) - 6, 0) ** 1.5 * 0.35

    def half(x):
        return np.interp(x, (104, 112, 130, 148), (13.6, 15.4, 16.2, 14.6))
    lower = (lambda x: np.interp(x, (103, 108, 122, 130), (2.6, 3.4, 3.4, 3.0))) if opened else (lambda x: np.interp(x, (103, 109, 120, 130), (9.6, 12.4, 12.8, 11.6)))
    plain = m.light
    rows, columns, steps = (1, 1, 1) if plain else (3, 4, 2)
    main = m.keep('main', m.cushion((103.5, 130.5), half, lower, CANVAS, low=low, rows=rows, columns=columns, edge=1.6 if opened else 2.6, steps=steps, puff=0.5 if opened else 1.1, back=SLATE))
    top = m.keep('top', m.cushion((129.2, 148.5), half, lambda x: np.interp(x, (129, 134, 143, 149), (10.6, 11.4, 10.2, 7.4)), CANVAS, low=low, rows=rows, columns=columns, edge=2.4, steps=steps, puff=0.9, back=SLATE))
    sew = (0.62, 0.60, 0.50)
    for chart in (main.front, top.front):
        a0, b0 = chart.low
        a1, b1 = chart.high
        for b in (b0 * 0.62, b1 * 0.62):
            chart.stitch([(a0 + 1.0, b), (a1 - 1.0, b)], sew)

    def height(x, y, thick, ends, puff):
        w = float(half(x))
        return float(low(np.array(x), np.array(y))) + float(thick(x)) + puff * max(1 - (y / w) ** 2, 0) * max(1 - (2 * (x - ends[0]) / (ends[1] - ends[0]) - 1) ** 2, 0)

    # The upper chamber's flap, tucked under a tongue, with the maker's name on it.
    def over_top(x, y):
        return low(x, y) + np.interp(x, (129, 134, 143, 149), (10.6, 11.4, 10.2, 7.4)) + 0.9 * np.clip(1 - (y / half(x)) ** 2, 0, 1) - 0.5
    lid = m.keep('lid', m.cushion((131.6, 149.2), lambda x: half(x) * 0.70, 1.6 if plain else 1.15, SLATE, low=over_top, rows=rows, columns=1 if plain else 2, edge=0.7, steps=1))
    f = lid.front
    f.stitch([(f.low[0] + 0.9, f.low[1] + 0.9), (f.high[0] - 0.9, f.low[1] + 0.9), (f.high[0] - 0.9, f.high[1] - 0.9), (f.low[0] + 0.9, f.high[1] - 0.9), (f.low[0] + 0.9, f.low[1] + 0.9)], sew)
    f.text('IRONVEIL', 143.6, 0, 2.3, PRINT, turn=-90, flip=True, worn=0.25)
    f.text('AIRLIFT RIG 07', 141.0, 0, 1.15, PRINT, turn=-90, flip=True, worn=0.3)
    f.ink(rect(136.2, -7.6, 137.4, 7.6), (0.80, 0.43, 0.10), 1.0, 0.3)

    if opened:
        # The lower flaps hang open, right and left and below, their pale lining out.
        for side in (-1, 1):
            m.keep('flap%d' % side, m.strap([(x, side * (float(half(x)) - 1.0 + out), -float(back_line(x)) + high) for x, out, high in ((127.5, 0.0, 3.4), (121.0, 2.2, 5.4), (114.5, 2.8, 5.8), (108.5, 1.6, 4.6))],
                                            9.0, 1.2 if plain else 0.5, SLATE, up=(0, side * 0.75, 0.66)))
        m.keep('tail', m.strap([(105.0, 0, 16.4), (102.0, 0, 18.2), (98.0, 0, 18.8), (94.5, 0, 17.6)], 15.0, 1.2 if plain else 0.5, SLATE, up=(-0.35, 0, 0.94)))
        m.keep('bridle', m.strap([(120.0, 0, -back_line(120) + 4.0), (112.0, 0, -back_line(112) + 5.0), (101.0, 0, 19.6), (91.0, 0, 18.8)], 2.4, 1.0 if plain else 0.3, AMBER, up=(-0.1, 0, 1.0)))
    else:
        def over_main(x, y):
            return low(x, y) + np.interp(x, (103, 109, 120, 130), (9.6, 12.4, 12.8, 11.6)) + 1.1 * np.clip(1 - (y / half(x)) ** 2, 0, 1) - 0.5
        cover = m.keep('cover', m.cushion((105.4, 129.6), lambda x: half(x) * 0.78, 1.6 if plain else 1.15, SLATE, low=over_main, rows=rows, columns=1 if plain else 3, edge=0.7, steps=1))
        g = cover.front
        for b in (-4.4, 4.4):
            g.stitch([(g.low[0] + 0.8, b), (g.high[0] - 0.8, b)], sew)
        g.shade(line([(117.5, g.low[1]), (117.5, g.high[1])], 0.7), 0.45, 0.3).stitch([(118.4, g.low[1] + 0.8), (118.4, g.high[1] - 0.8)], sew)
        # The pin that holds it shut, under a small clear window's frame.
        g.lift(rect(119.6, -2.6, 124.0, 2.6, 0.6), 0.18, 0.12).lay(rect(119.6, -2.6, 124.0, 2.6, 0.6), PADDED).ink(line([(121.8, -1.7), (121.8, 1.7)], 0.45), (0.80, 0.43, 0.10), 1.0, 0.1)
        # Two straps keep it square.
        for y in () if plain else (-9.2, 9.2):
            spots = [(x, height(x, y, lower, (103.5, 130.5), 1.1) + 0.72) for x in np.linspace(105.6, 129.2, 6)]
            m.strap([(x, y, z) for x, z in spots], 2.5, 0.3, BELT)
            clasp(m, 112.0, y, height(112.0, y, lower, (103.5, 130.5), 1.1) + 1.0, 4.6, 3.4)
    # A grab loop at the top.
    if not plain:
        half_grip = [(147.6, 4.4, 20.2), (149.4, 4.15, 21.1), (150.7, 3.25, 21.75), (151.4, 1.7, 22.1)]
        m.strap([(x, -y, z) for x, y, z in half_grip] + [(151.6, 0.0, 22.2)] + half_grip[::-1], 2.4, 0.4, AMBER, up=(1, 0, 0.25))
    m.place(first, TO_BACK)


def ring(m, at, face, up, radius, wire=0.32, sides=10):
    """A steel ring lying on a strap: `face` the way it looks, `up` along the strap."""
    face, up = np.asarray(face, float), np.asarray(up, float)
    side = np.cross(up, face)
    turn = np.arange(sides) * 2 * np.pi / sides
    m.bar(np.asarray(at) + face * wire + (np.cos(turn)[:, None] * side + np.sin(turn)[:, None] * up) * radius, wire, 4, STEEL, up=face, closed=True, mirror=False)


def harness(m, body):
    """The straps: those of the left side, mirrored, and the chest's."""
    trunk = body.only(lambda p, arm: (arm < 0.35) & (p[:, 2] > 100) & (p[:, 2] < 158) & ~((np.abs(p[:, 0]) < 7.5) & (p[:, 2] > 147)))
    first, plain = m.mark(), m.light
    # Over the shoulder: from the top of the pack, over, and down the chest, padded.
    guide = [(8.6, -26, 142), (8.8, -19, 156), (9.2, -4, 166), (9.8, 14, 158), (10.6, 27, 140), (11.4, 30, 126), (12.6, 30, 114)]
    cores = [(8.6, -2, 134), (8.8, -2, 134), (9.2, -1, 134), (9.8, -1, 134), (10.4, 0, 132), (10.6, 0, 125), (10.8, 0, 114)]
    path, up = lay(trunk, guide, cores, 5.4, 0.15, 17)
    some = slice(None, 13, 2 if plain else 1)
    pad = m.keep('pad', m.strap(path[some], 5.6, 1.3 if plain else 1.0, PADDED, up=up[some]))
    a0, a1 = pad.skin.low[1], pad.skin.high[1]
    for a in (-1.9, 1.9):
        pad.skin.stitch([(a, a0 + 0.6), (a, a1 - 0.6)], (0.52, 0.52, 0.48))
    # Its webbing, on the pad and on down past its end.
    some = slice(12, None, 4) if plain else slice(None)
    m.keep('belt', m.strap((path + up * np.where(np.arange(17) < 13, 1.0, 0.1)[:, None])[some], 3.6, 0.34, BELT, up=up[some]))
    # The rings a riser is let go from, on top of the shoulder in front.
    at = 6
    along = path[at + 1] - path[at - 1]
    along /= np.linalg.norm(along)
    if not plain:
        ring(m, path[at] + up[at] * 1.4, up[at], along, 2.1, 0.36, 12)
        ring(m, path[at] + up[at] * 1.4 + along * 2.9, up[at], along, 1.35, 0.28, 8)
    # Round the ribs, from the strap's end back to the pack.
    guide = [(12.6, 30, 114), (24, 22, 112), (31, 6, 110), (28, -14, 109), (17, -26, 108)]
    cores = [(8.0, 0, 114), (6, 0, 112), (5, 0, 110), (6, -1, 109), (9, 0, 108)]
    side, facing = lay(trunk, guide, cores, 3.6, 0.12, 12)
    some = [0, 3, 5, 8, 11] if plain else slice(None)
    m.keep('ribs', m.strap(side[some], 3.6, 0.34, BELT, up=facing[some]))
    # The slider where they meet.
    buckle(m, path[14] + up[14] * 0.5, path[14] - path[15], up[14], 3.6, 4.6)
    # Down over the hip to the loop round the thigh.
    legs = body.only(lambda p, arm: (arm < 0.05) & (p[:, 0] > -0.5) & (p[:, 2] > 60) & (p[:, 2] < 112))
    turn = np.radians(np.arange(0, 360, 24.0))
    # From behind, round the outside; high outside, low within, where the legs have parted.
    outward = np.stack([np.sin(turn), -np.cos(turn), np.zeros(len(turn))], 1)
    cores = np.stack([np.full(len(turn), 10.4), np.full(len(turn), 0.2), 82.5 + 7.5 * np.sin(turn)], 1)
    # On the trousers, under what hangs from the belt.
    loop, facing = loop_round(legs, cores, outward, 0.95, np.where(np.sin(turn) > 0.6, 9.6, 12.95))
    whole, faces = np.concatenate([loop, loop[:1]]), np.concatenate([facing, facing[:1]])
    m.keep('loop', m.strap(whole, 4.2, 0.5, PADDED, up=faces, caps=(False, False)))
    if not plain:
        m.strap(whole + faces * 0.5, 2.6, 0.24, BELT, up=faces, caps=(False, False))
    buckle(m, loop[6] + facing[6] * 0.75, loop[7] - loop[5], facing[6], 4.4, 3.4)
    guide = [(7.0, -40, 105), (7.6, -40, 98), (8.6, -40, 91), (9.8, -40, 85)]
    cores = [(7.0, 0, 105), (7.6, 0, 98), (8.6, 0, 91), (9.8, 0, 85)]
    down, facing = lay(legs, guide, cores, 3.6, 0.2, 7)
    down[0] = (7.0, back_line(104) + 0.2 - 3.0, 105.5)
    some = slice(None, None, 3 if plain else 1)
    m.keep('hip', m.strap(down[some], 3.4, 1.4 if plain else 0.34, BELT, up=facing[some]))
    m.mirrored(first)
    # Across the chest, and its buckle.
    guide = [(x, 40, 131.5) for x in (11.6, 7, 3, 0, -3, -7, -11.6)]
    cores = [(x * 0.8, 0, 131.5) for x in (11.6, 7, 3, 0, -3, -7, -11.6)]
    chest, facing = lay(trunk, guide, cores, 3.0, 0.5, 9)
    chest[[0, -1]] += facing[[0, -1]] * 0.6
    some = slice(None, None, 4 if plain else 1)
    m.keep('chest', m.strap(chest[some], 3.0, 0.34, BELT, up=facing[some]))
    buckle(m, chest[4] + (0, 0.55, 0), np.array((-1.0, 0, 0)), np.array((0, 1.0, 0)), 6.4, 4.0)
    if plain:
        return
    # The pull handle on the right strap: an amber loop out of a pocket.
    grip = np.array([[-1, 1, 1]]) * path
    face = np.array([[-1, 1, 1]]) * up
    at = 11
    along = grip[at + 1] - grip[at - 1]
    along /= np.linalg.norm(along)
    side = np.cross(face[at], along)
    here = grip[at] + face[at] * 1.5
    half = [(2.4, 1.6, 0.0), (2.85, -0.6, 0.7), (2.7, -1.9, 1.05), (2.0, -2.8, 1.2), (0.8, -3.2, 1.3)]
    round_it = [(-a, b, c) for a, b, c in half] + half[::-1]
    m.bar([here + side * a + along * b + face[at] * c for a, b, c in round_it], 0.62, 8, AMBER, up=face[at])


def buckle(m, at, along, face, length, width):
    """A side-release buckle on a strap that runs `along` and faces `face`; the light twin does without."""
    if m.light:
        return
    mark = m.mark()
    clasp(m, 0, 0, 0, length, width)
    along = along / np.linalg.norm(along)
    face = face - along * (face @ along)
    face /= np.linalg.norm(face)
    m.place(mark, np.stack([along, np.cross(face, along), face], 1), at)


def loop_round(corners, cores, toward, lift, within):
    """A closed strap round a limb: `cores` on its axis, `toward` the way each looks out."""
    count = len(cores)
    far = np.array([outermost(corners, c, d, w) for c, d, w in zip(cores, toward, within)])
    known = np.isfinite(far)
    far = np.interp(np.arange(count), np.flatnonzero(known), far[known], period=count)
    for _ in range(30):
        far = np.maximum(far, (np.roll(far, 1) + np.roll(far, -1)) / 2 * 0.985)
    path = cores + toward * (far + lift)[:, None]
    ahead = np.roll(path, -1, 0) - np.roll(path, 1, 0)
    ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
    face = toward - ahead * (toward * ahead).sum(1, keepdims=True)
    return path, face / np.linalg.norm(face, axis=1, keepdims=True)


def pack(name, body, opened, light=False):
    m = Kit(name, light)
    container(m, opened)
    m.stiff = m.mark()
    harness(m, body)
    return m


def bones_of(body, points, stiff):
    """Each corner's four bones: the container's all the spine's under it, a strap's those of the skin next to it."""
    follow = np.array([not any(n.startswith(k) for k in NOT_FOLLOWED) for n in body.names])
    under = (np.abs(body.p[:, 0]) < 12) & (body.p[:, 1] < -9) & (body.p[:, 2] > 116) & (body.p[:, 2] < 140)
    board = (body.weight[under] * follow).mean(0)
    board /= board.sum()
    skin = (body.p[:, 2] > 60) & (body.p[:, 2] < 160) & ((body.weight * follow).sum(1) > 0.5)
    known, theirs = body.p[skin], (body.weight * follow)[skin]
    out = np.zeros((len(points), len(body.names)))
    for i, p in enumerate(points):
        if stiff[i]:
            out[i] = board
            continue
        away = ((known - p) ** 2).sum(1)
        near = np.argpartition(away, 12)[:12]
        w = 1 / (away[near] + 1.0) ** 1.5
        own = (theirs[near] * w[:, None]).sum(0)
        own /= own.sum()
        # Sewn to the pack: the nearer its board, the more it goes with it.
        reach = max(p[1] - (back_line(p[2]) + 1.0), 0) + max(104 - p[2], 0) * 0.6
        share = np.clip(1 - reach / 7.0, 0, 1) if 100 < p[2] < 150 and p[1] < -4 else 0.0
        out[i] = own * (1 - share) + board * share
    order = np.argsort(-out, 1)[:, :4]
    share = np.take_along_axis(out, order, 1)
    share = np.where(share < 0.02, 0, share)
    return order.astype(np.int32), share / share.sum(1, keepdims=True)


def as_worn(sheet, model, fine):
    """A light twin's triangles on the sheet: each of its charts stretched over the fine one's of the same name."""
    points, normals, flat, part = model.corners()
    names = {id(chart): name for name, chart in model.known.items()}
    uv = np.zeros(flat.shape)
    for i, p in enumerate(model.parts):
        own, theirs = p.chart, fine.known[names[id(p.chart)]]
        share = (flat[part == i] - own.low) / (own.high - own.low)
        uv[part == i] = sheet.uv(theirs, theirs.low + share * (theirs.high - theirs.low))
    return points, normals, uv / sheet.size, np.zeros(len(points), bool)


def level(path, body, mesh, model):
    """A level's corners, their bones and its triangles, as BuildCharacter.write has them, all of one material."""
    points, normals, uv, glass = mesh
    write_mesh(path, points, normals, uv, glass, {})
    with open(path, 'rb') as f:
        assert f.read(4) == b'IVIM'
        _, corners, triangles, _, _ = struct.unpack('<5i', f.read(20))
        rows = np.frombuffer(f.read(corners * 48), '<f4').reshape(corners, 12)
        order = np.frombuffer(f.read(triangles * 12), '<i4').reshape(triangles, 3)
    os.remove(path)
    # The container's corners go all together.
    board = {tuple(k) for part in model.parts[:model.stiff] for k in np.round(part.points.reshape(-1, 3) * 100).astype(int)}
    stiff = np.array([tuple(k) in board for k in np.round(rows[:, :3] * 100).astype(int)])
    bone, share = bones_of(body, rows[:, :3].astype(float), stiff)
    wedge = np.concatenate([rows[:, :6], rows[:, 8:11], rows[:, 11:12], rows[:, 6:8]], 1)
    # The body's triangles wind the other way round than the items'.
    return struct.pack('<2i', corners, triangles) + b''.join([wedge.astype('<f4').tobytes(), bone.astype('<i4').tobytes(), share.astype('<f4').tobytes(),
                                                             order[:, ::-1].astype('<i4').tobytes(), np.zeros(triangles, '<i4').tobytes()])


def write(path, body, levels):
    with open(path, 'wb') as f:
        f.write(b'IVBD' + struct.pack('<3i', 1, len(body.names), len(levels)) + body.skeleton)
        for mesh, model in levels:
            f.write(level(path + '.mesh', body, mesh, model))
    print('%s: %s triangles' % (os.path.basename(path), ', '.join(str(len(mesh[0])) for mesh, _ in levels)))


def save_sheet(sheet):
    """The body's own way: the sky each spot sees in the colour's alpha; roughness, metal and the team's share (none) in the mask."""
    def put(values, name):
        Image.fromarray((np.clip(values, 0, 1) * 255 + 0.5).astype(np.uint8)).save(os.path.join(OUT, 'Rigger_Pack_%s.png' % name))
    put(np.concatenate([sheet.color, sheet.shade[..., None]], -1), 'colour')
    put(sheet.normal * 0.5 + 0.5, 'normal')
    mask = np.stack([sheet.rough, sheet.metal, np.zeros_like(sheet.metal)], -1)
    put(mask, 'mask')


def pictures(sheet, body, light, folder):
    """The packs on the body, which is drawn plain."""
    os.makedirs(folder, exist_ok=True)
    corner, normal = body.p[body.t[:, ::-1]], body.n[body.t[:, ::-1]]
    spot = np.full(corner.shape[:2] + (2,), 0.0)
    # A spare grey spot of the sheet for the body.
    sheet.color[:6, :6], sheet.rough[:6, :6], sheet.metal[:6, :6], sheet.shade[:6, :6], sheet.normal[:6, :6] = (0.42, 0.60, 0.55), 0.8, 0, 1, (0, 0, 1)
    spot[:] = 3.0 / sheet.size
    names = {}
    for model, (p, n, t, g) in (('Pack', sheet.meshes['Pack']), ('PackOpen', sheet.meshes['PackOpen']), ('PackLight', light[0]), ('OpenLight', light[1])):
        print(model, len(p), 'triangles')
        sheet.meshes[model + '_worn'] = (np.concatenate([p, corner]), np.concatenate([n, normal]), np.concatenate([t, spot]), np.concatenate([g, np.zeros(len(corner), bool)]))
        names[model] = model + '_worn'
    views = {'behind': (names['Pack'], (0, -330, 170), (0, 0, 118), 24), 'behind_left': (names['Pack'], (210, -230, 165), (0, 0, 118), 24), 'front': (names['Pack'], (0, 330, 150), (0, 0, 118), 24),
             'front_right': (names['Pack'], (-200, 240, 150), (0, 0, 118), 24), 'side': (names['Pack'], (330, 0, 135), (0, 0, 118), 24), 'shoulder': (names['Pack'], (60, 90, 200), (6, 0, 138), 26),
             'open_behind': (names['PackOpen'], (0, -330, 170), (0, 0, 118), 24), 'open_left': (names['PackOpen'], (210, -230, 165), (0, 0, 118), 24), 'near': (names['Pack'], (-40, -120, 165), (0, -20, 126), 30),
             'light_behind': (names['PackLight'], (120, -300, 170), (0, 0, 118), 24), 'light_front': (names['PackLight'], (-150, 290, 150), (0, 0, 118), 24), 'light_open': (names['OpenLight'], (120, -300, 170), (0, 0, 118), 24),
             'thighs': (names['Pack'], (40, 150, 100), (0, 0, 88), 26)}
    for name, (mesh, eye, target, fov) in views.items():
        render(sheet, mesh, eye, target, 640, 640, fov).save(os.path.join(folder, name + '.jpg'), quality=90)


if __name__ == '__main__':
    wearer = Wearer()
    models = [pack('Pack', wearer, False), pack('PackOpen', wearer, True)]
    made = Sheet('Pack', models, 1024, 30.0)
    drawn = len(sys.argv) > 1
    made.bake(16 if drawn else 48)
    print('%.1f pixels a centimetre' % made.density)
    twins = [pack(each.name, wearer, each.name == 'PackOpen', light=True) for each in models]
    light = [as_worn(made, twin, each) for twin, each in zip(twins, models)]
    if drawn:
        pictures(made, wearer, light, sys.argv[1])
    else:
        save_sheet(made)
        for each, twin, mesh in zip(models, twins, light):
            write(os.path.join(OUT, each.name + '.body'), wearer, [(made.meshes[each.name], each), (mesh, twin)])
