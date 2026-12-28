"""Makes the player's body from its design: the figure's dense lofts (CharacterFigure) are thinned to a phone's triangles in four
steps, laid out on two sheets, painted there texel by texel (CharacterPaint) and bound to the skeleton.

    python Tools/BuildCharacter.py [folder]

writes Rigger.body and its sheets into the folder (Local/Sources/Made/Character when none is given). `IronveilCharacter`
(IronveilCharacterCommandlet) makes the game's skeletal mesh, materials and physics of them."""
import hashlib
import json
import os
import pickle
import struct
import sys
import time
from concurrent.futures import ProcessPoolExecutor
from copy import copy

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import numpy as np
from PIL import Image
from CharacterCurves import coarse, join, raster, sky, step, turn
from CharacterFigure import WRIST, Figure
from CharacterMesh import Thin, grid_mesh, round_the_hole, strip, zip_up
from CharacterPaint import Painter

OUT = os.path.join(HERE, '..', 'Local', 'Sources', 'Made', 'Character')
BODY, HEAD = 0, 1
SHEETS = (('Body', 2048), ('Head', 1024))
LODS = 4

# Of every part: its triangles in the steps that are thinned (0 = left out), which sheet, how much sharper than the rest it is
# painted, the angle its seam lies at (degrees round the loft: 0 ahead, 90 to the wearer's left), and whether the right side is
# the left one mirrored, on the same place of the sheet. The steps that are not named here come with the loft: `steps` for all
# four, `far` for the two coarse ones (CharacterFigure).
PARTS = {
    'jacket':  ((1360, 860), BODY, 1.00, 180, False),
    'strap':   ((), BODY, 0.85, 0, True),
    'collar':  ((), BODY, 0.90, 0, False),
    'gaiter':  ((84, 52, 0, 0), BODY, 0.55, 180, False),
    'trouser': ((845, 516), BODY, 1.00, 0, False),
    'boot':    ((400, 230), BODY, 1.05, 270, True),
    'sole':    ((150, 90), BODY, 0.85, 270, True),
    'sleeve':  ((760, 410), BODY, 1.00, 262, True),
    'wristband': ((), BODY, 0.90, 0, True),
    'cuff':    ((), BODY, 1.45, 262, True),
    'finger':  ((), BODY, 1.45, 0, True),
    'belt':    ((), BODY, 0.95, 270, False),
    'buckle':  ((), BODY, 1.00, 0, False),
    'plate':   ((), BODY, 1.10, 0, False),
    'clip':    ((), BODY, 0.80, 0, False),
    'pouch':   ((), BODY, 0.90, 0, False),
    'coil':    ((), BODY, 0.70, 0, False),
    'tie':     ((), BODY, 0.60, 0, False),
    'holster': ((), BODY, 0.80, 135, False),
    'hood':    ((), BODY, 0.80, 0, False),
    'head':    ((1650, 1000, 400, 120), HEAD, 1.00, 180, False),
    'ear':     ((), HEAD, 1.10, 0, True),
    'hair':    ((780, 430, 200, 70), HEAD, 0.80, 180, False),
    'tuft':    ((), HEAD, 0.80, 0, False),
}
FAMILY = {'jacket': 1, 'sleeve': 1, 'trouser': 2, 'cuff': 3, 'finger': 3}
# How far apart two sewn parts may lie and still run into each other, cm.
MELT = {1: 1.6, 2: 2.0, 3: 0.55}
# Where two parts are one skin they have the same vertices. Which of them each step of detail keeps: of the ring at the armhole,
# counted from under the arm, and of the trousers' first ring, counted from the fork up in front, round the waist and down
# behind; of the ring where the trousers end on the boot, from the boot's seam on; of the sleeve's end on its band; of the
# collar's foot, from the front to the wearer's left. The second step's are among the first's; the first, which lies on the parts'
# own seams, always stays, and so does the collar's tenth, on the jacket's seam. The two coarse steps are laid anew and have a few,
# evenly round.
SEWN = {
    'trouser': (tuple(range(19)), (0, 2, 4, 6, 7, 9, 12, 14, 16, 18), (0, 3, 5, 7, 8, 9, 10, 11, 12, 14, 16), (0, 4, 7, 8, 10, 11, 12, 15)),
    'hem': (tuple(range(14)), (0, 1, 3, 4, 6, 7, 8, 10, 11, 13), (0, 1, 3, 4, 6, 7, 8, 10, 11, 13), (0, 2, 4, 6, 8, 10, 12)),
    'wrist': WRIST,
    'collar': (tuple(range(18)), (0, 2, 3, 5, 7, 9, 11, 13, 15, 16), (0, 1, 3, 5, 7, 9, 11, 13, 15, 17), tuple(range(0, 18, 3))),
    'sleeve': (tuple(range(18)), (0, 1, 3, 4, 6, 7, 9, 10, 12, 13, 15, 16), tuple(range(0, 18, 2)), tuple(range(0, 18, 3))),
}


# Under the left arm, cm; the right one's is its mirror picture.
ARMPIT = np.array((17.0, -2.0, 131.0))
# How far ahead of hanging the arm is lifted for the normals there, degrees: a weapon at the ready and one that aims. They
# hold up to the first distance from the armpit (cm) and have run out at the second.
LIFTED = (50.0, 85.0)
LIFT_REACH = (8.0, 14.0)
# The hair lies one whole sheet left of its place, where the sheet comes round again: so the head's material tells its vertices
# from the skin's and gives a player another haircut (IronveilCharacterCommandlet).
HAIR_ASIDE = 1.0
# How deep the team's colour is dyed: at 1 daylight makes a pastel of it.
TEAM_DEPTH = 0.55

# How many parts are thinned or painted at once, each on a core of its own.
HANDS = min(8, os.cpu_count() or 1)
_painters = None


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def take_painters(painters):
    """Every helper gets the painters once, when it starts."""
    global _painters
    _painters = painters


def bake_one(q):
    return bake(q, _painters)


def together(work, items, start=None, given=()):
    """Does the same work on every item, several at once, the largest first; the results come in the items' order."""
    order = sorted(range(len(items)), key=lambda i: -items[i].rows * items[i].columns)
    with ProcessPoolExecutor(HANDS, initializer=start, initargs=given) as helpers:
        found = list(helpers.map(work, [items[i] for i in order]))
    out = [None] * len(items)
    for i, one in zip(order, found):
        out[i] = one
    return out


class Piece:
    """One loft on its way into the game."""

    def __init__(self, g, number):
        self.g, self.name, self.side, self.number = g, g.name, g.side, number
        self.count, self.sheet, self.sharp, seam, self.mirrored = PARTS[g.name]
        self.closed = g.closed
        rows, columns = g.p.shape[:2]
        roll = 0
        if g.closed and seam:
            angle = np.median(g.u, axis=0)
            roll = int(np.argmin(np.abs((angle - seam + 180) % 360 - 180)))
        if g.name == 'trouser':
            # Its seam runs down from the fork.
            roll = g.corners[1]
        turned = lambda v: np.roll(v, -roll, 1)
        self.p = turned(g.p)
        self.base = turned(getattr(g, 'base', g.p))
        self.l = turned(g.v)
        self.linear = g.name in ('pouch', 'tie', 'strap')
        self.t = turned(g.u)
        self.roll = roll
        self.normal = turned(getattr(g, 'look', g.normals(g.p)))
        self.rows, self.columns = rows, columns
        self.twin = None
        self.sewn, self.wear = [], {}

    def cells(self):
        """The grid's columns with the first again at the end of a closed loft."""
        return self.columns if self.closed else self.columns - 1

    def read(self, field, r, c):
        """A dense field between its points, at rows r and columns c (fractions allowed)."""
        r = np.clip(r, 0, self.rows - 1)
        r0 = np.minimum(r.astype(np.int64), self.rows - 2)
        fr = r - r0
        c0 = np.floor(c).astype(np.int64)
        fc = c - c0
        if self.closed:
            c0, c1 = c0 % self.columns, (c0 + 1) % self.columns
        else:
            c0 = np.clip(c0, 0, self.columns - 2)
            fc = np.clip(c - c0, 0, 1)
            c1 = c0 + 1
        if field.ndim == 3:
            fr, fc = fr[..., None], fc[..., None]
        return (field[r0, c0] * (1 - fc) + field[r0, c1] * fc) * (1 - fr) + (field[r0 + 1, c0] * (1 - fc) + field[r0 + 1, c1] * fc) * fr


def expose(figure):
    """How much of the sky every dense point sees, arms and legs spread so that nothing is dark for lying beside a limb."""
    spread = {'arm_left': {'out': 62}, 'arm_right': {'out': 62}, 'leg_left': {'out': 9}, 'leg_right': {'out': 9}}
    figure.pose(spread)
    points, normals, tris, _ = join(figure.parts)
    # The coil swings: its shade cannot be painted on the trousers.
    seen = sky(points, normals, tris, count=72, size=360, caster=coarse([g for g in figure.parts if g.name not in ('coil', 'tie')], 2))
    out, at = [], 0
    for g in figure.parts:
        n = g.p.shape[0] * g.p.shape[1]
        out.append(seen[at:at + n].reshape(g.p.shape[:2]))
        at += n
    figure.pose()
    # The coil hangs free, but the coarse trousers that cast the shade swallow its lower turns.
    return [0.4 + 0.6 * k if g.name in ('coil', 'tie') else k for g, k in zip(figure.parts, out)]


def melt(pieces):
    """Where two parts of one garment meet, their normals run into each other, as sewn cloth does."""
    for family, reach in MELT.items():
        # The two hands are far apart and alike: one is enough.
        run_together([q for q in pieces if FAMILY.get(q.name) == family and not (family == 3 and q.twin)], reach)


def run_together(mine, reach):
    """The normals of these parts, melted into each other where they lie less than reach (cm) apart."""
    points = np.concatenate([q.p.reshape(-1, 3) for q in mine])
    cell = max(reach / 4, 0.16)
    low = points.min(0) - reach * 2
    size = np.ceil((points.max(0) + reach * 2 - low) / cell).astype(int) + 2
    total = np.zeros((*size, 4), np.float32)
    own = []
    for q in mine:
        grid = np.zeros((*size, 4), np.float32)
        weight = np.clip(q.seen * 5 - 0.15, 0, 1).ravel()
        at = np.floor((q.p.reshape(-1, 3) - low) / cell).astype(int)
        flat = np.ravel_multi_index(at.T, size)
        for k in range(3):
            grid[..., k] = np.bincount(flat, q.normal.reshape(-1, 3)[:, k] * weight, size.prod()).reshape(size)
        grid[..., 3] = np.bincount(flat, weight, size.prod()).reshape(size)
        # Densely laid points count no more than thin ones.
        grid /= np.maximum(grid[..., 3:], 1.0)
        r = max(int(round(reach / cell / 2)), 1)
        for axis in range(3):
            for _ in range(2):
                pad = [(0, 0)] * 4
                pad[axis] = (r + 1, r)
                c = np.cumsum(np.pad(grid, pad), axis, dtype=np.float32)
                n = grid.shape[axis]
                grid = (c.take(np.arange(2 * r + 1, 2 * r + 1 + n), axis) - c.take(np.arange(n), axis)) / (2 * r + 1)
        own.append(grid)
        total += grid
    for q, grid in zip(mine, own):
        at = tuple(np.floor((q.p.reshape(-1, 3) - low) / cell).astype(int).T)
        all_, here = total[at], grid[at]
        other = np.maximum(all_[:, 3] - here[:, 3], 0)
        share = np.clip(2.2 * other / np.maximum(all_[:, 3], 1e-5), 0, 1)
        share = (share * share * (3 - 2 * share))[:, None]
        smooth = unit(all_[:, :3])
        q.normal = unit(q.normal.reshape(-1, 3) * (1 - share) + smooth * share).reshape(q.normal.shape)


def with_the_arm(q, side, figure):
    """How much of the jacket's or a sleeve's dense points goes with the upper arm of this side."""
    if q.name == 'jacket':
        return figure.shoulder(q.p, side, True)[0]
    own = figure.own_sleeve(q.l - q.l[:1])
    return figure.shoulder(q.p, side)[0] * own + figure.shoulder(q.p[:1], side, True)[0] * (1 - own)


def lift_the_arm(pieces, figure):
    """Under the arm the normals are those of the cloth with the arm lifted, turned back to where it hangs. By the rest pose the
    sleeve looks at the ribs there and the jacket at the sleeve: with a weapon up, both came into view facing away from it, black
    in the sun and lit from below in the shade."""
    lifted = [q for q in pieces if q.name in ('jacket', 'sleeve')]
    for side, mirror in (('left', np.ones(3)), ('right', np.array([-1.0, 1, 1]))):
        mine = [q for q in lifted if q.side in ('', side)]
        share = [with_the_arm(q, side, figure) for q in mine]
        found = [np.zeros(q.p.shape) for q in mine]
        for ahead in LIFTED:
            r = turn((0, 0, -1), (0, 1, 0), ahead) * np.outer(mirror, mirror)
            copies = []
            for q, k in zip(mine, share):
                one = copy(q)
                one.p = q.p + k[..., None] * ((q.p - figure.S * mirror) @ (r - np.eye(3)).T)
                one.normal = q.g.normals(one.p)
                copies.append(one)
            run_together(copies, MELT[1])
            for sum_, one, k in zip(found, copies, share):
                bent = np.eye(3) + k[..., None, None] * (r - np.eye(3))
                sum_ += unit(np.linalg.solve(bent, one.normal[..., None])[..., 0])
        for q, n in zip(mine, found):
            there = step(LIFT_REACH[1], LIFT_REACH[0], np.linalg.norm(q.p - ARMPIT * mirror, axis=-1))[..., None]
            q.normal = unit(q.normal * (1 - there) + unit(n) * there)


def over_the_armhole(pieces, reach=5.0):
    """The painted shade of jacket and sleeve runs on over their seam: each was made on its own, and the step between them drew
    an edge round the shoulder."""
    jacket = next(q for q in pieces if q.name == 'jacket')
    for sleeve in (q for q in pieces if q.name == 'sleeve'):
        ring = sleeve.p[0]
        near = (np.abs(jacket.p - ring.mean(0)) < np.abs(ring - ring.mean(0)).max(0) + reach).all(-1)
        at = jacket.p[near]
        gap = np.stack([np.linalg.norm(at - k, axis=1) for k in ring], 1)
        # What the jacket has right at the seam, and what both agree on there.
        theirs = jacket.shade[near][gap.argmin(0)]
        both = np.maximum(theirs, sleeve.shade[0])
        weight = 1 / np.maximum(gap, 0.3) ** 3
        lift = (weight * (both - theirs)).sum(1) / weight.sum(1)
        jacket.shade[near] += lift * step(reach, 0, gap.min(1))
        # A loft does not know its surroundings beyond its end: what it says of hollows there fades out.
        jacket.relief[near] *= step(0, reach, gap.min(1))
        far = np.linalg.norm(sleeve.p - sleeve.p[:1], axis=-1)
        sleeve.shade = sleeve.shade + (both - sleeve.shade[0]) * step(reach, 0, far)
        sleeve.relief = sleeve.relief * step(0, reach, far)


def soften(field, closed, r):
    """A field over a loft, averaged over r points each way."""
    if min(r) < 1:
        r = (max(r[0], 1), max(r[1], 1))
    v = field
    for axis, n in ((0, r[0]), (1, r[1])):
        wrap = closed and axis == 1
        n = min(n, v.shape[axis] // 2 - 1)
        pad = [(0, 0)] * v.ndim
        pad[axis] = (n + 1, n)
        w = np.pad(v, pad, 'wrap' if wrap else 'edge')
        c = np.cumsum(w, axis)
        size = v.shape[axis]
        v = (c.take(np.arange(2 * n + 1, 2 * n + 1 + size), axis) - c.take(np.arange(size), axis)) / (2 * n + 1)
    return v


# -- Fewer triangles.
def worth(q):
    """What a vertex counts for: nothing much where it is covered, most in the face."""
    w = 0.03 + 0.97 * np.clip(soften(q.seen, q.closed, (3, 3)) * 5, 0, 1)
    x, y, z = np.moveaxis(q.p, -1, 0)
    if q.name == 'head':
        face = step(2.0, 6.0, y)
        w = w * (0.35 + 1.4 * face)
        w = w * (1 + 3.0 * face * np.exp(-((z - 162.4) / 1.5) ** 2) * (np.abs(x) < 5.4))
        w = w * (1 + 2.0 * face * np.exp(-((z - 155.5) / 1.3) ** 2) * (np.abs(x) < 3.2))
        w = w * (1 + 2.0 * face * np.exp(-((z - 159.0) / 2.0) ** 2) * (np.abs(x) < 2.4))
        # Under the nose the outline turns twice within a centimetre.
        w = w * (1 + 3.0 * face * np.exp(-((z - 157.3) / 0.8) ** 2) * (np.abs(x) < 1.0))
        # The jaw's edge is the face's outline.
        w = w * (1 + 1.5 * step(-1, 1, y) * np.exp(-((z - 153.2) / 1.6) ** 2))
    if q.name == 'jacket':
        w = w * (1 + 0.8 * step(132, 142, z) + 2.5 * step(141.5, 143.5, z))
    if q.name == 'sleeve':
        # The shoulder's outline is seen all the time, and the elbow bends: with fewer corners there, long triangles stood
        # up in it as ledges, whose shadows looked like cuts in the cloth.
        w = w * (1 + 3.0 * step(11, 5, q.l) + 6.0 * np.exp(-((q.l - 29.5) / 5.5) ** 2))
    if q.name == 'cuff':
        # The wrist bends, and its strap shows how.
        w = w * (1 + 1.5 * np.exp(-((q.l - 54.6) / 2.2) ** 2))
    if q.name == 'collar':
        # Its opening in front is drawn with few and small steps.
        w = w * (1 + 3 * step(45, 20, np.abs((q.t + 180) % 360 - 180)))
    if q.name == 'trouser':
        behind = step(100, 140, np.abs((q.t + 180) % 360 - 180))
        w = w * (1 + (1.4 + 1.8 * behind) * np.exp(-((z - 50) / 6) ** 2))
    return w


def thinned(q):
    """The steps of a part, from the ones kept from the last time where it has not changed, and what paint they wear."""
    thin(q, q.folder)
    return q.steps, q.wear


class Sewn:
    """A ring of vertices a part shares with its neighbour: where they lie on the part, what of the part is cut away for them,
    and which of them each step keeps."""

    def __init__(self, r, c, inside, steps, end=None):
        """end: 0 where the ring is the loft's first row, -1 where it is its last, None where it lies in the middle of it."""
        self.r, self.c, self.inside, self.steps, self.end = np.asarray(r, float), np.asarray(c, float), inside, steps, end

    def partings(self, i, ids):
        """The ones that go from step i - 1 to step i, each with the neighbour it runs into."""
        left, out = list(self.steps[i - 1]), []
        for k in self.steps[i - 1]:
            if k not in self.steps[i]:
                at = left.index(k)
                out.append((ids[k], ids[left[at - 1]]))
                left.pop(at)
        return out


def evenly(steps, q):
    """As many of a part's columns as its first step keeps, evenly round it from its seam on."""
    return np.round(np.arange(len(steps[0])) * q.columns / len(steps[0])).astype(int)


def at_its_end(q, steps):
    """The ring a part ends in, sewn to what comes out of it."""
    last = np.zeros((q.rows, q.columns), bool)
    last[-1] = True
    on = evenly(steps, q)
    return Sewn(np.full(len(on), q.rows - 1), on, last, steps, -1)


def near_whole(c):
    """A column that is meant to be one of the loft's own is it exactly."""
    return np.where(np.abs(c - np.round(c)) < 1e-6, np.round(c), c)


def sew(pieces, figure):
    """The sleeves, the collar and the jacket are one skin, and so are the two legs of the trousers and the boots."""
    jacket = next(q for q in pieces if q.name == 'jacket')
    for q in pieces:
        if q.name == 'boot' and not q.twin:
            hem = next(k for k in pieces if k.name == 'trouser' and k.side == q.side)
            on = (hem.g.corners[1] + evenly(SEWN['hem'], hem)) % hem.columns
            q.sewn = [Sewn(np.zeros(len(on)), near_whole(hem.g.hem[on] - q.roll) % q.columns, None, SEWN['hem'], 0)]
        if q.name not in SEWN or q.twin:
            continue
        steps = SEWN[q.name]
        if q.name == 'trouser':
            back, fork = q.g.corners
            c = np.r_[np.linspace(fork, q.columns, 8)[:-1], np.linspace(0, back, 6)[:-1], np.linspace(back, fork, 8)[:-1]]
            q.sewn = [Sewn(np.zeros(len(c)), (np.round(c).astype(int) - q.roll) % q.columns, None, steps, 0), at_its_end(q, SEWN['hem'])]
            continue
        c = evenly(steps, q)
        q.sewn = [Sewn(np.zeros(len(c)), c, None, steps, 0)]
        if q.name == 'collar':
            r, on = jacket.g.neck
            # What the collar stands on, seen from the jacket: everything above the ring.
            above = np.interp(np.arange(jacket.columns), *(v[np.argsort(on)] for v in (on, r)), period=jacket.columns)
            inside = np.roll(np.arange(jacket.rows)[:, None] < above + 3, -jacket.roll, 1)
            jacket.sewn.append(Sewn(r[c], near_whole(on[c] - jacket.roll) % jacket.columns, inside, steps))
            continue
        q.sewn.append(at_its_end(q, SEWN['wrist']))
        r, on = jacket.g.holes
        loft = (c + q.roll) % q.columns
        for side in (1, -1):
            inside = np.roll(figure.hole_far(jacket.g.base * [side, 1, 1]), -jacket.roll, 1) < 0.5
            jacket.sewn.append(Sewn(r[loft], (side * on[loft] - jacket.roll) % jacket.columns, inside, steps))


def thin(q, folder):
    limit = 9500 if max(q.count) > 600 else 4200
    rows, columns = q.rows, q.columns
    side = np.sqrt(max(2.0 * rows * columns / limit, 1.0))
    sr = max(int(round(side)), 1)
    sc = max(int(round(2.0 * rows * columns / limit / sr)), 1)
    r = np.unique(np.r_[np.arange(0, rows, sr), rows - 1])
    c = np.arange(0, columns, sc)
    if not q.closed:
        c = np.unique(np.r_[c, columns - 1])
    r, c = (v.ravel().astype(float) for v in np.meshgrid(r, c, indexing='ij'))
    wide = len(np.unique(c))
    r, c = np.concatenate([r, *(k.r for k in q.sewn)]), np.concatenate([c, *(k.c for k in q.sewn)])
    take = lambda field: q.read(field, r, c)
    p, w, n = take(q.p), take(worth(q)), take(soften(q.normal, q.closed, (4, 4)))
    key = hashlib.md5(p.astype(np.float32).tobytes() + w.astype(np.float32).tobytes() + repr((q.count, [k.steps[:len(q.count)] for k in q.sewn], 12)).encode()).hexdigest()
    kept = os.path.join(folder, 'thin', key + '.pkl')
    if os.path.exists(kept):
        found = pickle.load(open(kept, 'rb'))
    else:
        own = len(p) - sum(len(k.r) for k in q.sewn)
        tris = grid_mesh(own // wide, wide, q.closed, p[:own])
        faces = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]])
        sign, at, rings = np.sign((faces * n[tris].sum(1)).sum()), own, []
        for k in q.sewn:
            ids = np.arange(at, at + len(k.r))
            at += len(k.r)
            rings.append(ids)
            cut = np.zeros(len(p), bool)
            cut[:own] = r[:own] == 0 if k.inside is None else k.inside[r[:own].astype(int), c[:own].astype(int)]
            tris, rim = round_the_hole(tris, cut)
            tris = np.concatenate([tris, zip_up(rim, ids, p, n, sign)])
        mesh = Thin(p, tris, (c == 0) & q.closed, w, n, fixed=[v for ids in rings for v in ids.tolist()])
        found = []
        for i, (count, least) in enumerate(zip(q.count, (0.35, 0.3, 0.05, -0.3))):
            if count == 0:
                found.append(None)
                continue
            # Far off a finger is three-sided and a head has corners.
            mesh.least = least
            for k, ids in zip(q.sewn, rings):
                if i:
                    mesh.let_go(k.partings(i, ids.tolist()))
            found.append(mesh.level(count))
        os.makedirs(os.path.dirname(kept), exist_ok=True)
        pickle.dump(found, open(kept, 'wb'))
    q.steps = [None if tris is None else over_the_seam(q, r, c, tris) for tris in found]
    q.steps += [laid(q, len(found) + i, *one) for i, one in enumerate(getattr(q.g, 'far', ()))]


def over_the_seam(q, r, c, tris):
    """Rows and columns of a mesh's corners: the seam's column counts as the last one on the triangles that end there."""
    across = c[tris]
    if q.closed:
        over = (across.max(1) - across.min(1) > q.columns / 2) | (across.max(1) > q.columns / 2)
        across = np.where((across == 0) & over[:, None], q.columns, across)
    return r[tris], across


def laid(q, i, rows, sides, wear=None):
    """Step i of a part from a few of its own loops: the rows and columns named, and at its ends the rings it shares with its
    neighbours. So few triangles are not enough to thin blindly: that tore belts and boots and drew every painted line jagged.
    wear: the rows whose paint these wear, where that is not their own."""
    if wear:
        q.wear[i] = rows, wear
    ends = {k.end: k for k in q.sewn}
    turned = lambda k: (k.r[list(k.steps[i])], k.c[list(k.steps[i])])
    c = turned(ends[0])[1] if sides is None else np.unique((np.asarray(sides) - q.roll) % q.columns).astype(float)
    loops = [(np.full(len(c), float(r)), c) for r in rows]
    for end in (0, -1):
        if end in ends:
            loops[end] = turned(ends[end])
    holes = [k for k in q.sewn if k.end is None]
    r, c = (np.concatenate(v) for v in zip(*loops, *map(turned, holes)))
    p = q.read(q.p, r, c)
    starts = np.cumsum([0] + [len(k[0]) for k in loops])
    numbers = [np.arange(a, b) for a, b in zip(starts[:-1], starts[1:])]
    tris = np.concatenate([strip(a, b, p, c, q.columns if q.closed else None) for a, b in zip(numbers[:-1], numbers[1:])])
    # Where a loop is drawn together to a point, half of its triangles are nothing.
    tris = tris[np.linalg.norm(np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]]), axis=1) > 0.02]
    if holes:
        n = q.read(soften(q.normal, q.closed, (4, 4)), r, c)
        faces = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]])
        sign, at = np.sign((faces * n[tris].sum(1)).sum()), starts[-1]
        for k in holes:
            ids = np.arange(at, at + len(k.steps[i]))
            at += len(ids)
            # A loop that all but touches the ring would leave slivers.
            wide = soften(k.inside.astype(float), q.closed, (6, 6)) > 1e-9
            cut = np.zeros(len(p), bool)
            cut[:starts[-1]] = wide[r[:starts[-1]].astype(int), c[:starts[-1]].astype(int) % q.columns]
            tris, rim = round_the_hole(tris, cut)
            tris = np.concatenate([tris, zip_up(rim, ids, p, n, sign)])
    return over_the_seam(q, r, c, tris)


def hide(q, reach=2.6):
    """Leaves out the triangles that lie inside another part, but for a rim that a bent limb may bare."""
    if q.name == 'cuff' or FAMILY.get(q.name) is None and q.name not in ('head', 'gaiter', 'boot', 'belt'):
        return
    seen = q.seen > 0.012
    size = np.linalg.norm(np.diff(q.p, axis=0), axis=2).mean(), np.linalg.norm(np.diff(q.p, axis=1), axis=2).mean()
    near = soften(seen.astype(float), q.closed, (int(reach / size[0]), int(reach / size[1]))) > 1e-9
    for i, one in enumerate(q.steps):
        if one is None:
            continue
        r, c = one
        look = near[np.minimum(r, q.rows - 1).astype(int), c.astype(int) % q.columns].any(1)
        middle = near[np.clip(r.mean(1).astype(int), 0, q.rows - 1), c.mean(1).astype(int) % q.columns]
        keep = look | middle
        q.steps[i] = (r[keep], c[keep])


# -- The sheets.
def rule(q):
    """Where rows and columns lie on the part's own rectangle, in cm of cloth: covered stretches are drawn together."""
    shown = q.seen > 0.012
    p = np.concatenate([q.p, q.p[:, :1]], 1) if q.closed else q.p
    down = np.linalg.norm(np.diff(p, axis=0), axis=2)
    over = np.linalg.norm(np.diff(p, axis=1), axis=2)
    keep_r = soften(np.repeat(shown.mean(1)[:, None], 4, 1), False, (3, 1))[:, 0]
    keep_c = shown.mean(0)
    low = 0.18 if q.name not in ('buckle', 'plate', 'pouch', 'coil', 'finger', 'strap') else 0.5
    rows = np.percentile(down, 70, axis=1) * np.clip(low + (keep_r[1:] + keep_r[:-1]) * 4, low, 1)
    c = keep_c if not q.closed else np.r_[keep_c, keep_c[0]]
    columns = np.percentile(over, 80, axis=0) * np.clip(low + (c[1:] + c[:-1]) * 4, low, 1)
    if q.name in ('head', 'hair'):
        # The face has the finest paint; the crown under the hair has hardly any.
        z, y = q.p[:, :, 2].mean(1), q.p[q.rows // 2, :, 1]
        if q.name == 'head':
            rows = rows * (0.55 + 0.75 * np.interp((z[1:] + z[:-1]) / 2, [149, 152, 165, 169], [0, 1, 1, 0]))
            y = np.r_[y, y[0]]
            columns = columns * (0.6 + 1.0 * step(-1, 6, (y[1:] + y[:-1]) / 2))
    q.down, q.over = np.r_[0, np.cumsum(rows)] * q.sharp, np.r_[0, np.cumsum(columns)] * q.sharp


def pack(pieces, size, gutter=6):
    """Fits the rectangles on a sheet as large as they go: skyline, tall ones first, each lying or standing."""
    def fit(scale):
        need = []
        for q in pieces:
            w, h = q.over[-1] * scale, q.down[-1] * scale
            need.append((int(np.ceil(w)) + 2 * gutter, int(np.ceil(h)) + 2 * gutter))
        order = sorted(range(len(pieces)), key=lambda i: -max(need[i]) * 10000 - min(need[i]))
        line = [(0, 0, size)]
        places = {}
        for i in order:
            best = None
            for turned in (False, True):
                w, h = need[i][::-1] if turned else need[i]
                for k, (x, _, _) in enumerate(line):
                    if x + w > size:
                        continue
                    y, m, left = 0, k, w
                    while left > 0:
                        y = max(y, line[m][1])
                        left -= line[m][2]
                        m += 1
                    if y + h > size:
                        continue
                    waste = sum(max(y - b, 0) * min(l, x + w - a) for a, b, l in line[k:m])
                    score = (y + h + waste / 200, x)
                    if best is None or score < best[0]:
                        best = (score, x, y, w, h, turned)
            if best is None:
                return None
            _, x, y, w, h, turned = best
            places[i] = (x + gutter, y + gutter, turned)
            fresh = []
            for a, b, l in line:
                if a + l <= x or a >= x + w:
                    fresh.append((a, b, l))
                    continue
                if a < x:
                    fresh.append((a, b, x - a))
                if a + l > x + w:
                    fresh.append((x + w, b, a + l - x - w))
            fresh.append((x, y + h, w))
            line = sorted(fresh)
        return places
    low, high = 1.0, 80.0
    for _ in range(24):
        middle = (low + high) / 2
        if fit(middle) is None:
            high = middle
        else:
            low = middle
    places = fit(low)
    for i, q in enumerate(pieces):
        q.place, q.scale, q.size = places[i], low, size
    return low


def on_sheet(q, r, c):
    """Rows and columns to the sheet's 0 to 1."""
    across = np.interp(c, np.arange(len(q.over)), q.over) * q.scale
    down = np.interp(r, np.arange(len(q.down)), q.down) * q.scale
    x, y, turned = q.place
    if turned:
        across, down = down, across
    return np.stack([(x + across) / q.size, (y + down) / q.size], -1)


def frame(q, r, c):
    """The way u and v run on the surface at rows r and columns c, unit vectors, and how many cm a texel is."""
    a = q.read(q.p, r, c + 0.6) - q.read(q.p, r, c - 0.6)
    b = q.read(q.p, np.clip(r + 0.6, 0, q.rows - 1), c) - q.read(q.p, np.clip(r - 0.6, 0, q.rows - 1), c)
    return (b, a) if q.place[2] else (a, b)


def straight(n, u, v):
    """Tangent and its handedness, as the engine puts them together: across = cross(normal, tangent) * sign."""
    t = u - n * (n * u).sum(-1, keepdims=True)
    bad = np.linalg.norm(t, axis=-1) < 1e-5
    if bad.any():
        w = np.cross(v[bad], n[bad])
        t[bad] = np.where(np.linalg.norm(w, axis=-1, keepdims=True) > 1e-6, w, np.cross(np.roll(n[bad], 1, -1), n[bad]))
    t = unit(t)
    sign = np.where((np.cross(n, t) * v).sum(-1) < 0, -1.0, 1.0)
    return t, sign


def corners(q, i):
    """Step i of a part: position, normal, tangent, sign and sheet place of every corner (triangles x 3)."""
    r, c = q.steps[i]
    r, c = r.astype(float), c.astype(float)
    p = q.read(q.p, r, c)
    n = unit(q.read(q.soft, r, c))
    # Poles have no way round them: the way of the ring beside them serves.
    rr = np.clip(r, 1.0, q.rows - 2.0)
    u, v = frame(q, rr, c)
    t, sign = straight(n, u, v)
    return p, n, t, sign, on_sheet(q, np.interp(r, *q.wear[i]) if i in q.wear else r, c)


def nearest(q, r, c, there):
    """Where on the dense loft (its cloth before the folds) a place in space lies, sought from rows r and columns c on."""
    r0, c0 = r, c
    most = max(q.rows / 12, 6.0), max(q.columns / 10, 6.0)
    for _ in range(5):
        a = q.read(q.base, np.clip(r + 0.5, 0, q.rows - 1), c) - q.read(q.base, np.clip(r - 0.5, 0, q.rows - 1), c)
        b = q.read(q.base, r, c + 0.5) - q.read(q.base, r, c - 0.5)
        d = there - q.read(q.base, r, c)
        aa, bb, ab = (a * a).sum(1), (b * b).sum(1), (a * b).sum(1)
        ease = 1e-3 * (aa + bb) + 1e-9
        aa, bb = aa + ease, bb + ease
        det = np.maximum(aa * bb - ab * ab, 1e-12)
        ad, bd = (a * d).sum(1), (b * d).sum(1)
        r = np.clip(r + np.clip((bb * ad - ab * bd) / det, -3, 3), np.maximum(r0 - most[0], 0), np.minimum(r0 + most[0], q.rows - 1))
        c = np.clip(c + np.clip((aa * bd - ab * ad) / det, -3, 3), c0 - most[1], c0 + most[1])
    off = lambda r, c: np.linalg.norm(there - q.read(q.base, r, c), axis=1)
    better = off(r, c) < off(r0, c0)
    return np.where(better, r, r0), np.where(better, c, c0)


def bake(q, painters):
    """Paints one part's rectangle, gutter and all: where it lies, what is in it, and which of it is the part's own ground."""
    x0, y0, turned = q.place
    w, h = q.over[-1] * q.scale, q.down[-1] * q.scale
    g = 6
    if turned:
        w, h = h, w
    xs, ys = np.arange(x0 - g, int(np.ceil(x0 + w)) + g), np.arange(y0 - g, int(np.ceil(y0 + h)) + g)
    xs, ys = xs[(xs >= 0) & (xs < q.size)], ys[(ys >= 0) & (ys < q.size)]
    X, Y = np.meshgrid(xs, ys)
    across, down = X + 0.5 - x0, Y + 0.5 - y0
    if turned:
        across, down = down, across
    columns, rows = np.arange(len(q.over)), np.arange(len(q.down))
    total = q.over[-1] * q.scale
    if q.closed:
        across = np.where(across < 0, across + total, np.where(across > total, across - total, across))
    c = np.interp(across / q.scale, q.over, columns)
    r = np.interp(down / q.scale, q.down, rows)
    shape = X.shape
    r, c = r.ravel(), c.ravel()
    # The normals the thinned mesh has there by itself.
    _, base, tangent, sign, uv = corners(q, 0)
    flat = uv * q.size - np.array([xs[0], ys[0]])
    zero = np.zeros(flat.shape[:2])
    _, number = raster(flat, zero, shape[1], shape[0])
    fy, fx = np.mgrid[0:shape[0], 0:shape[1]] + 0.5
    who = number.ravel()
    missing = who < 0
    if missing.any():
        # Beyond the rim the nearest triangle goes on.
        who = spread_out(number).ravel()
    A, B, C = flat[who, 0], flat[who, 1], flat[who, 2]
    D = (B[:, 0] - A[:, 0]) * (C[:, 1] - A[:, 1]) - (B[:, 1] - A[:, 1]) * (C[:, 0] - A[:, 0])
    D = np.where(np.abs(D) < 1e-9, 1e-9, D)
    fx, fy = fx.ravel(), fy.ravel()
    w1 = ((fx - A[:, 0]) * (C[:, 1] - A[:, 1]) - (fy - A[:, 1]) * (C[:, 0] - A[:, 0])) / D
    w2 = ((B[:, 0] - A[:, 0]) * (fy - A[:, 1]) - (B[:, 1] - A[:, 1]) * (fx - A[:, 0])) / D
    share3 = np.stack([1 - w1 - w2, w1, w2], 1)
    if missing.any():
        share3 = np.clip(share3, 0, 1)
        share3 /= share3.sum(1, keepdims=True)
    share3 = share3[..., None]
    # A big triangle shows its texels elsewhere than the dense loft had them. Paint what lies where they are shown, or every
    # straight edge wavers from triangle to triangle.
    rows_, columns_ = q.steps[0]
    there = (q.read(q.base, rows_.astype(float), columns_.astype(float))[who] * share3).sum(1)
    if not getattr(q.g, 'fan', False):
        r, c = nearest(q, r, c, there)
        if q.name in ('trouser', 'jacket', 'hair'):
            # Where the loft's rows run together (at the trousers' fly, on the crown) the search can lose its way.
            lost = np.nonzero(np.linalg.norm(there - q.read(q.base, r, c), axis=1) > 0.3)[0]
            if len(lost):
                a, b = (v.ravel() for v in np.mgrid[0:q.rows:2, 0:q.columns:2])
                spots = q.base[a, b].astype(np.float32)
                size = (spots ** 2).sum(1)
                near = np.concatenate([np.argmin(size - 2 * there[i].astype(np.float32) @ spots.T, 1) for i in np.array_split(lost, len(lost) // 500 + 1)])
                r[lost], c[lost] = nearest(q, a[near].astype(float), b[near].astype(float), there[lost])
    p, l = q.read(q.p, r, c), q.read(q.l, r, c)
    if q.linear:
        t = q.read(q.t, r, c)
    else:
        a = np.radians(q.t)
        t = np.degrees(np.arctan2(q.read(np.sin(a), r, c), q.read(np.cos(a), r, c))) % 360
    side = q.side
    # Flat underneath, a sole's loft has too few rows to tell its places by; on the crown the hair's run into one point, and in
    # the middle of a steel plate.
    cloth = there if q.name in ('sole', 'hair', 'plate', 'buckle') else q.read(q.base, r, c)
    colour, rough, metal, height = painters[0](q.name, cloth, t, l, side)
    other, _, _, _ = painters[1](q.name, cloth, t, l, side)
    neutral, share = without_team(colour, other, painters[0].team, painters[1].team)
    # What a player has of their own: on the head's sheet the hair, dyed like the team's cloth on the body's, and the skin; on the
    # body's the trousers. Each is what a paint without that colour lacks.
    part_of = lambda painter: np.clip(1 - painter(q.name, cloth, t, l, side)[0].sum(1) / np.maximum(colour.sum(1), 1e-3), 0, 1)
    own = np.zeros(len(colour))
    if SHEETS[q.sheet][0] == 'Head':
        share = part_of(painters[2])
        if q.name in ('head', 'ear'):
            own = (1 - share) * (1 - (painters[0].eyes_at if q.name == 'head' else 0))
        if q.name == 'head':
            # Nothing here is steel: that channel says where the iris is, for eyes of another colour.
            metal = painters[0].iris_at
    elif q.name == 'trouser':
        own = np.clip(part_of(painters[3]) * 1.15, 0, 1)
    n = unit(q.read(q.normal, r, c))
    u, v = frame(q, np.clip(r, 0.7, q.rows - 1.7), c)
    # The painted height bends the normal: its slope over the sheet, in cm.
    H = height.reshape(shape)
    pp = p.reshape(*shape, 3)
    slope = np.zeros_like(n)
    for axis, way in ((1, u), (0, v)):
        dh = np.gradient(H, axis=axis).ravel()
        size = np.linalg.norm(np.gradient(pp, axis=axis), axis=2).ravel()
        k = np.clip(dh / np.maximum(size, 0.02), -1.1, 1.1)
        slope += unit(way) * k[:, None]
    n = unit(n - slope)
    ao = np.clip(q.read(q.shade, r, c), 0, 1)
    N = (base[who] * share3).sum(1)
    T = (tangent[who] * share3).sum(1)
    S = sign[who, 0]
    # The engine normalises neither before it puts them together per pixel, but the result.
    N, T = unit(N), unit(T)
    across_ = np.cross(N, T) * S[:, None]
    local = np.stack([(n * T).sum(1), (n * across_).sum(1), (n * N).sum(1)], 1)
    local[:, 2] = np.maximum(local[:, 2], 0.12)
    local = unit(local)
    # Hollows of the folds and of the face are a little darker, ridges a little lighter: what a painter would add. In skin the
    # hollows go brown, not grey.
    hollow = 1 + np.clip(q.read(q.relief, r, c), -0.20, 0.10) - 0.10 * (1 - ao) ** 1.5
    neutral = neutral * hollow[:, None] ** (np.array([0.75, 1.05, 1.25]) if q.name in ('head', 'ear') else 1.0)
    inside = (X >= x0 - 1) & (X <= x0 + w + 1) & (Y >= y0 - 1) & (Y <= y0 + h + 1)
    paint = {'colour': np.concatenate([neutral, ao[:, None]], 1), 'normal': local * 0.5 + 0.5, 'mask': np.stack([rough, metal, np.clip(share, 0, 1), 1 - own], 1)}
    return (ys, xs), {k: v.reshape(*shape, -1).astype(np.float32) for k, v in paint.items()}, inside


def lay_down(sheet, where, paint, inside):
    """One part's rectangle on its sheet: neighbours' gutters never overwrite a part's own ground."""
    where = np.ix_(*where)
    free = ~sheet['taken'][where]
    for kind, value in paint.items():
        sheet[kind][where] = np.where(free[..., None], value, sheet[kind][where])
    sheet['taken'][where] |= inside


def without_team(colour, other, team, gone):
    """Of a paint laid once with the team's colour and once with another: the sheet's own colour, the team's cloth in it as a grey
    whose lightness goes round TEAM_DEPTH / 1.25 (the game multiplies the team's colour back in), and how much of it is that
    cloth. Paint that darkens the cloth goes into the grey, never into the share."""
    way = team - gone
    dyed = np.maximum(((colour - other) @ way) / (way @ way), 0)
    rest = np.clip(colour - dyed[:, None] * team, 0, 1)
    # What lies beside the cloth is about half as light as white.
    share = dyed / np.maximum(dyed + rest.mean(1) / 0.5, 1e-6)
    share = np.where(dyed > 0.02, np.clip(share, 0, 1), 0)
    k = share[:, None]
    level = np.clip(dyed / np.maximum(share, 1e-3), 0.2, 1.25)[:, None] ** 2.2 * TEAM_DEPTH / 1.25
    own = np.clip(rest / np.maximum(1 - k, 0.05), 0, 1) ** 2.2
    return np.clip(own * (1 - k) + level * k, 0, 1) ** (1 / 2.2), share


def spread_out(number):
    """Every empty texel takes the number of the nearest filled one."""
    out = number.copy()
    for _ in range(64):
        empty = out < 0
        if not empty.any():
            break
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            moved = np.full_like(out, -1)
            sy, sx = slice(max(dy, 0), out.shape[0] + min(dy, 0)), slice(max(dx, 0), out.shape[1] + min(dx, 0))
            ty, tx = slice(max(-dy, 0), out.shape[0] + min(-dy, 0)), slice(max(-dx, 0), out.shape[1] + min(-dx, 0))
            moved[sy, sx] = out[ty, tx]
            take = (out < 0) & (moved >= 0)
            out[take] = moved[take]
    return np.maximum(out, 0)


# -- The skeleton: the game's own names and tree, our joints.
BONES = json.load(open(os.path.join(HERE, 'CharacterBones.json')))


def qmul(a, b):
    x1, y1, z1, w1 = a
    x2, y2, z2, w2 = b
    return np.array([w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2, w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2, w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2, w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2])


def qinv(q):
    return np.array([-q[0], -q[1], -q[2], q[3]])


def qrot(q, v):
    u, v = np.asarray(q[:3], float), np.asarray(v, float)
    t = 2 * np.cross(u, v)
    return v + q[3] * t + np.cross(u, t)


def between(a, b):
    a, b = unit(np.asarray(a, float)), unit(np.asarray(b, float))
    q = np.array([*np.cross(a, b), 1 + a @ b])
    return q / np.linalg.norm(q)


def from_matrix(m):
    w = np.sqrt(max(0, 1 + m[0, 0] + m[1, 1] + m[2, 2])) / 2
    x = np.sqrt(max(0, 1 + m[0, 0] - m[1, 1] - m[2, 2])) / 2
    y = np.sqrt(max(0, 1 - m[0, 0] + m[1, 1] - m[2, 2])) / 2
    z = np.sqrt(max(0, 1 - m[0, 0] - m[1, 1] + m[2, 2])) / 2
    q = np.array([np.copysign(x, m[2, 1] - m[1, 2]), np.copysign(y, m[0, 2] - m[2, 0]), np.copysign(z, m[1, 0] - m[0, 1]), w])
    return q / np.linalg.norm(q)


def rolled(r):
    """A turn given as an axis times its angle."""
    size = np.linalg.norm(r)
    return np.array([*(np.asarray(r) * (np.sin(size / 2) / size if size > 1e-9 else 0.5)), np.cos(size / 2)])


class Skeleton:
    """The clips' skeleton stood into our body: every limb bone turned the shortest way from where the clips' body has it to
    where ours does, so that a clip points our limbs exactly where it points its own; every joint in our own place."""

    def __init__(self, figure):
        self.names = [b['name'] for b in BONES]
        self.index = {n: i for i, n in enumerate(self.names)}
        self.parent = [self.index[b['parent']] if b['parent'] else -1 for b in BONES]
        self.p0, self.q0 = [], []
        for b, k in zip(BONES, self.parent):
            p, q = np.array(b['at']), np.array(b['turn'])
            self.p0.append(p if k < 0 else self.p0[k] + qrot(self.q0[k], p))
            self.q0.append(q if k < 0 else qmul(self.q0[k], q))
        self.place(figure)

    def place(self, f):
        J, S = f.J, np.array([-1.0, 1, 1])
        at = {'root': np.zeros(3), 'pelvis': J['pelvis']}
        at.update({'spine_01': (0, -0.3, 100.5), 'spine_02': (0, 0.1, 106.5), 'spine_03': (0, 0.2, 114.0), 'spine_04': (0, -0.6, 123.0), 'spine_05': (0, -2.2, 136.5),
                   'neck_01': (0, -2.6, 145.0), 'neck_02': (0, -1.8, 150.2), 'head': (0, -0.9, 156.0)})
        turns = {}
        for side, m, fingers in (('l', np.ones(3), 'left'), ('r', S, 'right')):
            up = f.E - f.S
            seat = f.d['hand']['seat'].get(side, {'at': (0, 0, 0), 'turn': {}})
            along, front, palm = seat['at']
            at.update({f'clavicle_{side}': m * J['clavicle_l'], f'upperarm_{side}': m * f.S, f'lowerarm_{side}': m * f.E, f'hand_{side}': m * (f.W + f.fore * along + f.fore_f * front - f.out * palm),
                       f'upperarm_twist_01_{side}': m * (f.S + up / 3), f'upperarm_twist_02_{side}': m * (f.S + up * 2 / 3),
                       f'lowerarm_twist_02_{side}': m * (f.E + (f.W - f.E) / 3), f'lowerarm_twist_01_{side}': m * (f.E + (f.W - f.E) * 2 / 3),
                       f'thigh_{side}': m * J['thigh_l'], f'calf_{side}': m * J['calf_l'], f'foot_{side}': m * J['foot_l'], f'ball_{side}': m * J['ball_l']})
            for g in f.parts:
                if g.name != 'finger' or g.side != fingers:
                    continue
                joints = g.joints * m
                name = {'little': 'pinky'}.get(g.finger, g.finger)
                for k in range(3):
                    at[f'{name}_0{k + 1}_{side}'] = joints[k]
                at[f'{name}_tip_{side}'] = joints[3]
                if name != 'thumb':
                    at[f'{name}_metacarpal_{side}'] = m * f.W + (joints[0] - m * f.W) * 0.28
        self.at = {k: np.asarray(v, float) for k, v in at.items()}
        way = {}
        for side in 'lr':
            way.update({f'clavicle_{side}': f'upperarm_{side}', f'upperarm_{side}': f'lowerarm_{side}', f'lowerarm_{side}': f'hand_{side}', f'thigh_{side}': f'calf_{side}', f'calf_{side}': f'foot_{side}'})
            for name in ('index', 'middle', 'ring', 'pinky', 'thumb'):
                way.update({f'{name}_01_{side}': f'{name}_02_{side}', f'{name}_02_{side}': f'{name}_03_{side}', f'{name}_03_{side}': f'{name}_tip_{side}'})
        self.p, self.q, turned = [None] * len(self.names), [None] * len(self.names), [None] * len(self.names)
        for i, name in enumerate(self.names):
            k = self.parent[i]
            carried = turned[k] if k >= 0 else np.array([0, 0, 0, 1.0])
            side = name[-1]
            if name.startswith('hand_'):
                turned[i] = self.hand_turn(side, f)
            elif name.startswith('foot_'):
                # Flat on the ground in the clip is flat on the ground on us: turned about the upright alone.
                a, b = self.p0[self.index['ball_' + side]] - self.p0[i], self.at['ball_' + side] - self.at[name]
                turned[i] = between([a[0], a[1], 0], [b[0], b[1], 0])
            elif name in way:
                end = way[name]
                if end in self.index:
                    was = self.p0[self.index[end]] - self.p0[i]
                else:
                    # The last bone of a finger runs on along the one before it.
                    was = qrot(self.q0[i], qrot(qinv(self.q0[k]), self.p0[i] - self.p0[k]))
                turned[i] = qmul(between(qrot(carried, was), self.at[end] - self.at[name]), carried)
            else:
                turned[i] = carried
            turned[i] = self.seated(name, turned[i], f)
            self.q[i] = qmul(turned[i], self.q0[i])
            self.q[i] = self.q[i] / np.linalg.norm(self.q[i])
            if name in self.at:
                self.p[i] = self.at[name]
            elif k >= 0:
                self.p[i] = self.p[k] + qrot(self.q[k], qrot(qinv(self.q0[k]), self.p0[i] - self.p0[k]))
            else:
                self.p[i] = self.p0[i]

    def hand_turn(self, side, f):
        """From the clips' hand to ours: along the middle finger and across the knuckles."""
        def basis(along, across):
            x = unit(along)
            z = unit(np.cross(x, across))
            return np.stack([x, np.cross(z, x), z], 1)
        was = lambda name: self.p0[self.index[f'{name}_{side}']]
        m = np.array([1.0 if side == 'l' else -1.0, 1, 1])
        return from_matrix(basis(m * f.fore, m * f.fore_f) @ basis(was('middle_01') - was('hand'), was('index_01') - was('pinky_01')).T)

    def seated(self, name, turned, f):
        """The hands' bones lie in our hands so that the clips' hold closes our own fingers round the game's grips."""
        seat = f.d['hand']['seat'].get(name[-1], {'turn': {}})['turn'].get(name[:-2])
        return turned if seat is None else qmul(rolled(np.radians(seat)), turned)

    def local(self, i):
        k = self.parent[i]
        if k < 0:
            return self.p[i], self.q[i]
        back = qinv(self.q[k])
        return qrot(back, self.p[i] - self.p[k]), qmul(back, self.q[i])


def blend(knots, value):
    """Shares along a chain of bones: knots of (value, bone); smooth between two, whole at each."""
    out = {}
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
        out[bone] = out.get(bone, 0) + w
    return out


def bind(q, p, l, start, figure):
    """Which bones hold a part's points, and how much each: {bone: shares}. `l` runs along the part, and `start` is where the
    same column starts: its place in the first row and `l` there."""
    side = {'left': 'l', 'right': 'r'}.get(q.side, '')
    x, y, z = p.T
    one = np.ones(len(p))
    rig = q.g.rig
    if q.name in ('holster', 'hood'):
        return {'thigh_r': one}
    if q.name == 'clip':
        # With the weapon in it, which hangs on that bone.
        return {'spine_04': one}
    if rig in ('torso', 'collar'):
        w = trunk_shares(z)
        for s in 'lr':
            arm, bone = figure.shoulder(p, {'l': 'left', 'r': 'right'}[s], True)
            w = {b: v * (1 - arm - bone) for b, v in w.items()}
            w['clavicle_' + s], w['upperarm_twist_01_' + s] = bone, arm
        if q.name in ('plate', 'buckle'):
            # Steel does not bend: the whole piece goes with the cloth under its middle.
            w = {b: one * v.mean() for b, v in w.items()}
        if rig == 'collar':
            # Its foot goes with the jacket it is sewn to, its lip with the neck.
            own = step(*figure.d['skin']['collar_by_l'], l)
            w = {b: v * (1 - own) for b, v in w.items()}
            for b, v in blend([(144.5, 'spine_05'), (155.5, 'neck_01')], z).items():
                w[b] = w.get(b, 0) + v * own
        return w
    if rig in ('neck', 'head'):
        # The neck and the gaiter round it go alike; the chin is the skull's.
        up = 4 * step(3, 7, y) * step(150.3, 151.8, z) if rig == 'head' else 0
        return blend([(142, 'spine_05'), (147, 'neck_01'), (150.5, 'neck_02'), (154, 'head')], z + up)
    if rig == 'pelvis':
        return {'pelvis': one}
    if rig == 'leg':
        w = {}
        for name, k in figure.hip(p, q.side).items():
            w['thigh_' + name[0]] = k
        w['pelvis'] = 1 - sum(w.values())
        # In front the pad stretches over a longer way, so that at a right angle it still sits on the kneecap.
        below = blend([(44.5, 'calf_' + side), (54.5, 'thigh_' + side)], 49.5 + (z - 49.5) * (1 - 0.25 * step(-1, 5, y)))
        w['calf_' + side] = w['thigh_' + side] * below['calf_' + side]
        w['thigh_' + side] = w['thigh_' + side] * below['thigh_' + side]
        return w
    if rig == 'foot':
        w = blend([(9, 'foot_' + side), (17, 'calf_' + side)], z)
        k = step(9.5, 14.5, y) * step(9, 6, z)
        w = {b: v * (1 - k) for b, v in w.items()}
        w['ball_' + side] = k
        return w
    if rig == 'hand':
        name = {'little': 'pinky'}.get(q.g.finger, q.g.finger)
        bones = next(b for b in figure.d['hand']['fingers'] if b['name'] == q.g.finger)['bones']
        ends = np.r_[0, np.cumsum(bones)]
        s = l + ends[-1]
        return blend([(-0.6, f'hand_{side}'), (0.7, f'{name}_01_{side}'), (ends[1] - 0.55, f'{name}_01_{side}'), (ends[1] + 0.55, f'{name}_02_{side}'), (ends[2] - 0.5, f'{name}_02_{side}'), (ends[2] + 0.5, f'{name}_03_{side}')], s)
    n, along = figure.J['upperarm_len'], l
    if q.name == 'sleeve':
        # The patch on the elbow sits on the forearm's bone: behind, the forearm takes over sooner.
        behind = -((p * [1 if side == 'l' else -1, 1, 1] - figure.E) @ figure.fore_f)
        l = l + figure.d['skin']['shoulder']['elbow_patch_with_the_forearm'] * step(-2.5, 5.2, behind) * np.exp(-((l - n) / 9) ** 2)
    w = blend([(3, 'upperarm_twist_01_' + side), (13.5, 'upperarm_twist_02_' + side), (n - 5.5, 'upperarm_' + side), (n + 5.5, 'lowerarm_' + side),
               (n + 11, 'lowerarm_twist_02_' + side), (n + 19, 'lowerarm_twist_01_' + side), (n + 27.5, 'hand_' + side)], l)
    if q.name == 'sleeve':
        arm, bone = figure.shoulder(p, {'l': 'left', 'r': 'right'}[side])
        w = {b: v * arm for b, v in w.items()}
        w['clavicle_' + side] = bone
        for b, v in trunk_shares(z).items():
            w[b] = v * (1 - arm - bone)
        seam, own = start[:, :3], figure.own_sleeve(along - start[:, 3])
        arm, bone = figure.shoulder(seam, {'l': 'left', 'r': 'right'}[side], True)
        sewn = {b: v * (1 - arm - bone) for b, v in trunk_shares(seam[:, 2]).items()}
        sewn['clavicle_' + side], sewn['upperarm_twist_01_' + side] = bone, arm
        w = {b: w.get(b, 0) * own + sewn.get(b, 0) * (1 - own) for b in {**w, **sewn}}
    return w


def trunk_shares(z):
    return blend([(97.5, 'pelvis'), (103.5, 'spine_01'), (110.5, 'spine_02'), (118.5, 'spine_03'), (129, 'spine_04'), (139, 'spine_05'), (147, 'spine_05'), (153, 'neck_01')], z)


def held(shares, skeleton, most=4):
    """The strongest few bones of every point, their shares adding up to one."""
    bones = list(shares)
    w = np.stack([np.broadcast_to(shares[b], shares[bones[0]].shape) for b in bones], 1)
    order = np.argsort(-w, 1)[:, :most]
    k = np.take_along_axis(w, order, 1)
    k = np.where(k < 0.01, 0, k)
    k /= k.sum(1, keepdims=True)
    number = np.array([skeleton.index[b] for b in bones])[order]
    if k.shape[1] < most:
        pad = most - k.shape[1]
        number, k = np.pad(number, ((0, 0), (0, pad))), np.pad(k, ((0, 0), (0, pad)))
    return np.where(k > 0, number, 0), k


# -- All of it.
def build(folder=OUT, log=print):
    started = time.time()
    tell = lambda *a: log(f'{time.time() - started:6.1f}', *a)
    os.makedirs(folder, exist_ok=True)
    figure = Figure()
    figure.pose()
    tell('the figure is lofted')
    seen = expose(figure)
    tell('shade is cast')
    pieces, last = [], {}
    for number, (g, light) in enumerate(zip(figure.parts, seen)):
        q = Piece(g, number)
        q.seen = np.roll(light, -q.roll, 1)
        # The coin of a mirrored pair: the right one is the left one seen in a mirror.
        if q.mirrored and (g.side == 'right' or (g.name == 'ear' and g.p[..., 0].mean() < 0)):
            key = (g.name, getattr(g, 'finger', ''))
            q.twin = last[key]
        elif q.mirrored:
            last[(g.name, getattr(g, 'finger', ''))] = q
        pieces.append(q)
    sew(pieces, figure)
    melt(pieces)
    lift_the_arm(pieces, figure)
    for q in pieces:
        if q.twin:
            q.seen = np.maximum(q.seen, q.twin.seen) if q.seen.shape == q.twin.seen.shape else q.twin.seen
        size = np.linalg.norm(np.diff(q.p, axis=0), axis=2).mean(), np.linalg.norm(np.diff(q.p, axis=1), axis=2).mean()
        reach = {'finger': 0.25, 'strap': 0.12, 'coil': 0.2, 'ear': 0.2, 'buckle': 0.12, 'plate': 0.12, 'head': 0.45, 'cuff': 0.5}.get(q.name, 0.9)
        q.soft = unit(soften(q.normal, q.closed, (int(reach / size[0]), int(reach / size[1]))))
        q.shade = soften(q.seen, q.closed, (1, 1))
        if q.name in ('head', 'hair'):
            # Where the hair grows out of the skin the two run into each other: neither is dark for lying under the other.
            edge = figure.hair_edge(np.abs((q.t + 180) % 360 - 180), q.p)
            q.shade = q.shade + (np.maximum(q.shade, 0.80) - q.shade) * step(edge - 3.0, edge - 1.0, q.p[..., 2])
        if q.name == 'tuft':
            # What of a lock lies in the hair does not darken what stands out of it.
            q.shade = np.maximum(q.shade, 0.85)
        if q.name in ('finger', 'cuff'):
            # The hand was painted hanging, its fingers side by side: open and in the light they stayed black between.
            q.shade = q.shade + (1 - q.shade) * (0.5 if q.name == 'finger' else 0.3)
        if q.name in ('jacket', 'sleeve'):
            # An arm that aims lifts out of the shade it was painted with: at full depth that stayed on it as a black hole.
            away = np.linalg.norm(np.abs(q.p * (1, 0, 0)) + q.p * (0, 1, 1) - ARMPIT, axis=-1)
            q.shade = q.shade + (1 - q.shade) * 0.7 * step(14.0, 6.0, away)
        # How far the surface stands out of its own surroundings, times how strongly that is painted.
        far, much = {'head': (0.9, 0.75), 'jacket': (2.6, 0.55), 'sleeve': (2.2, 0.55), 'trouser': (2.4, 0.55), 'boot': (1.8, 0.5), 'cuff': (0.9, 0.7), 'finger': (0.5, 0.7), 'ear': (0.5, 0.6)}.get(q.name, (0, 0))
        q.relief = np.zeros(q.seen.shape)
        if much:
            broad = soften(soften(q.p, q.closed, (int(far / size[0]), int(far / size[1]))), q.closed, (int(far / size[0] / 2), int(far / size[1] / 2)))
            bent = ((q.p - broad) * q.soft).sum(-1)
            q.relief = much * (bent - soften(bent, q.closed, (int(far * 3 / size[0]), int(far * 3 / size[1]))))
    over_the_armhole(pieces)
    tell('seams have run together')
    singles = [q for q in pieces if not q.twin]
    # The coil's turns are one rope, and one lock of hair is like the other: one of each is painted.
    for name in ('coil', 'tuft'):
        alike = [q for q in singles if q.name == name]
        for q in alike[1:]:
            q.twin, q.rope = alike[0], True
    singles = [q for q in singles if not q.twin]
    loose = []
    for q in pieces:
        if hasattr(q.g, 'steps'):
            q.steps = [None if one is None else laid(q, i, *one) for i, one in enumerate(q.g.steps)]
        elif not q.twin:
            q.folder = folder
            loose.append(q)
    for q, (steps, wear) in zip(loose, together(thinned, loose)):
        q.steps, q.wear = steps, wear
    for q in singles:
        hide(q)
    tell('thinned')
    for q in singles:
        rule(q)
    for number, (_, size) in enumerate(SHEETS):
        mine = [q for q in singles if q.sheet == number]
        scale = pack(mine, size)
        tell(SHEETS[number][0], 'sheet: %.1f texels a cm, %.0f%% of it used' % (scale, 100 * sum(q.over[-1] * q.down[-1] for q in mine) * scale ** 2 / size ** 2))
    painters = tuple(Painter(figure, 'yoke_self') for _ in range(4))
    painters[1].team = np.array([0.5, 0.5, 0.5])
    painters[2].c['hair'] = painters[3].c['ink'] = np.zeros(3)
    sheets = []
    for name, size in SHEETS:
        s = {'colour': np.zeros((size, size, 4), np.float32), 'normal': np.zeros((size, size, 3), np.float32), 'mask': np.zeros((size, size, 4), np.float32), 'taken': np.zeros((size, size), bool)}
        s['colour'][:] = (0.3, 0.3, 0.3, 1)
        s['normal'][:] = (0.5, 0.5, 1)
        s['mask'][:] = (0.8, 0, 0, 1)
        sheets.append(s)
    # The painters go by the design's numbers and lines alone: the lofts stay here.
    parts, figure.parts = figure.parts, []
    for q, one in zip(singles, together(bake_one, singles, take_painters, (painters,))):
        lay_down(sheets[q.sheet], *one)
    figure.parts = parts
    tell('painted')
    for (name, _), s in zip(SHEETS, sheets):
        for kind in ('colour', 'normal', 'mask'):
            Image.fromarray((np.clip(s[kind], 0, 1) * 255 + 0.5).astype(np.uint8)).save(os.path.join(folder, f'Rigger_{name}_{kind}.png'))
    skeleton = Skeleton(figure)
    steps = [assemble(pieces, i, figure, skeleton) for i in range(LODS)]
    write(os.path.join(folder, 'Rigger.body'), skeleton, steps)
    tell('triangles:', ' / '.join(str(len(s['tris'])) for s in steps), '; vertices:', ' / '.join(str(len(s['wedge'])) for s in steps))
    return figure, pieces, skeleton, steps, sheets


def assemble(pieces, i, figure, skeleton):
    """One step of detail: corners that agree in everything are one."""
    out = {k: [] for k in ('p', 'n', 't', 's', 'uv', 'bone', 'share', 'material', 'part')}
    for q in pieces:
        source = q.twin if q.twin and not getattr(q, 'rope', False) else q
        if source.steps[i] is None:
            continue
        if getattr(q, 'rope', False):
            q.over, q.down, q.place, q.scale, q.size = (getattr(q.twin, k) for k in ('over', 'down', 'place', 'scale', 'size'))
        p, n, t, s, uv = corners(source, i)
        r, c = source.steps[i]
        if q.name in ('hair', 'tuft'):
            uv = uv - (HAIR_ASIDE, 0)
        l = source.read(source.l, r.astype(float), c.astype(float))
        start = source.read(np.concatenate([source.p, source.l[..., None]], -1), np.zeros(r.shape), c.astype(float))
        if source is not q:
            p, n, t, s = p * [-1, 1, 1], n * [-1, 1, 1], t * [-1, 1, 1], -s
            start = start * [-1, 1, 1, 1]
        flat = lambda v: v.reshape(-1, v.shape[-1]) if v.ndim == 3 else v.ravel()
        # A loft's triangles all go round the same way, and as a whole they face where its normals point: one by one they would
        # turn over at a sharp fold. The engine takes the other turn round than numpy's cross.
        face = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
        order = np.broadcast_to([0, 2, 1] if (face * n.sum(1)).sum() > 0 else [0, 1, 2], (len(p), 3))
        take = lambda v: np.take_along_axis(v, order if v.ndim == 2 else order[..., None], 1)
        p, n, t, s, uv, l, start = (take(v) for v in (p, n, t, s, uv, l, start))
        bone, share = held(bind(q, flat(p), flat(l), flat(start), figure), skeleton)
        for k, v in (('p', flat(p)), ('n', flat(n)), ('t', flat(t)), ('s', flat(s)), ('uv', flat(uv)), ('bone', bone), ('share', share)):
            out[k].append(v)
        out['material'].append(np.full(len(r), q.sheet))
        out['part'].append(np.full(len(r), q.number))
    joined = {k: np.concatenate(v) for k, v in out.items()}
    owner = np.repeat(joined['part'], 3)
    key = np.concatenate([np.round(joined['p'], 4), np.round(joined['uv'], 6), np.round(joined['n'], 3), joined['s'][:, None], owner[:, None]], 1)
    _, first, number = np.unique(key, axis=0, return_index=True, return_inverse=True)
    number = number.ravel()
    wedge = {k: joined[k][first] for k in ('p', 'n', 't', 's', 'uv', 'bone', 'share')}
    tris = number.reshape(-1, 3)
    good = (tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])
    order = np.argsort(joined['material'][good], kind='stable')
    return {'wedge': np.concatenate([wedge['p'], wedge['n'], wedge['t'], wedge['s'][:, None], wedge['uv']], 1), 'bone': wedge['bone'], 'share': wedge['share'], 'tris': tris[good][order],
            'material': joined['material'][good][order], 'part': joined['part'][good][order]}


def write(path, skeleton, steps):
    """The file the editor reads: bones, then every step's corners, their bones and the triangles. Little endian."""
    with open(path, 'wb') as f:
        f.write(b'IVBD' + struct.pack('<3i', 1, len(skeleton.names), len(steps)))
        for i, name in enumerate(skeleton.names):
            raw = name.encode()
            p, q = skeleton.local(i)
            f.write(struct.pack('<i', len(raw)) + raw + struct.pack('<i7d', skeleton.parent[i], *p, *q))
        for s in steps:
            f.write(struct.pack('<2i', len(s['wedge']), len(s['tris'])))
            f.write(s['wedge'].astype('<f4').tobytes() + s['bone'].astype('<i4').tobytes() + s['share'].astype('<f4').tobytes())
            f.write(s['tris'].astype('<i4').tobytes() + s['material'].astype('<i4').tobytes())


if __name__ == '__main__':
    build(*(sys.argv[1:2] or [OUT]))
