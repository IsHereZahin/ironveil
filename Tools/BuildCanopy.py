"""The canopy a player comes down under: a wing of fifteen cells, its lines, risers, brake handles and spreader, in three steps of
detail, and the two sheets it wears.

    python Tools/BuildCanopy.py [picture folder]

writes Local/Sources/Made/Canopy/Canopy.mesh, Canopy_mask.png and Canopy_normal.png for IronveilCanopyModel (the IronveilItems
commandlet), and, with a folder, pictures of it as the game will draw it.

Space: X ahead, Y to the right, Z up, in centimetres; the origin is between the shoulders it hangs from. The wing is drawn at rest,
open and full. Everything that moves (packing, the ripple in the cloth, the brakes, the lines that follow both of their ends) is
done by the material, M_DropCloth; deform() below is the same sum, so that the pictures show what the game will.

What a vertex carries besides its place:
    colour      its own colour (a line's as it looks in daylight: lines are not lit); alpha says what it is dyed with: the print (1),
                the plain livery (0.5), nothing on a line (0.25) or anywhere else (0)
    uv0         where it is on the sheets
    uv1         on the wing: how far out (-1 to 1) and how far back (0 to 1); on a line: the same of its lower end's node
    uv2         what it is (0 wing, 1 line, 1.4 line for up to 57 m, 2 for near by only, 2.3 for up to 42 m, 3 pilot chute); a line's riser: 0 front
                left, 1 front right, 2 rear left, 3 rear right
    uv3         a line: out and back of its upper end's node
    uv4         a line: how far up from the riser to the wing each node is (-1 the shoulder, -2 and -2.2 the hand, -3 the other side's riser,
                -4 the bundle's top, -5 the pilot chute)
    uv5         a line: how far along it, and half its width to one side
"""
import os
import struct
import sys

import numpy as np
from PIL import Image

import ItemModeller as im

OUT = os.path.join(im.ROOT, 'Local', 'Sources', 'Made', 'Canopy')

CELLS = 15
#: Half the arc the wing spans, the lines' length, the depth from nose to tail and the greatest thickness.
ARC, LINES, CHORD, THICK = np.radians(49.5), 420.0, 225.0, 38.0
BACK = np.array([0.0, 0.025, 0.08, 0.18, 0.33, 0.52, 0.74, 1.0])
RISE = np.array([0.52, 0.74, 0.92, 1.0, 0.96, 0.72, 0.38, 0.06]) * THICK
#: Where the lower lip of the mouths is.
LIP = 0.03
#: How far back the line of each seam is sewn on, from the middle out; they go to the front and the rear riser by turns. Every seam
#: has one line and each its own depth: with a front and a rear line at every seam, a few pixels apart from behind, the phone's
#: smoothing left dots between them, and from the side sixteen lines that all ended at one depth stood there as a black plank.
ROWS = (0.07, 0.46, 0.16, 0.56, 0.24, 0.66, 0.33, 0.80)
#: The tapes sewn across all cells.
TAPES = (0.14, 0.62)
#: The risers' upper ends: front left, front right, rear left, rear right.
RISERS = np.array([[10, -17, 60], [10, 17, 60], [-12, -17, 58], [-12, 17, 58]], float)
#: How far up from the riser four lines become one.
KNOT = 0.5

#: The mask sheet: pixels across and down, and the rows of the top, the underside and the small parts.
WIDE, HIGH = 2048, 1024
TOP, UNDER, PARTS = (0, 480), (488, 880), 888

#: Everything the wing is made of is dyed darker than it should look: under the map's sun and its strong sky the picture takes
#: colours up toward white, and pale mint, pink and cream were all that was left of the first dyes (drop review, 2026-12-25).
GRAPHITE = np.array([0.038, 0.043, 0.048])
PALE = np.array([0.62, 0.62, 0.57])
#: What the viewer's own side is dyed, and the others: teal, amber, coral, chalk (linear).
LIVERIES = np.array([[0.010, 0.205, 0.165], [0.60, 0.19, 0.010], [0.50, 0.040, 0.026], [0.46, 0.43, 0.35]])
#: How much light the cloth lets through to the side turned away: of the sun, and of the open sky over it.
GLOW, SKY_GLOW = 0.9, 0.3
#: Cloth hardly mirrors the sky; with a usual surface's share of it (0.35) all of it lay under a white veil seen at a slant.
SHINE = 0.06

#: Lines, webbing, links and the brakes' handles, as they look in daylight.
CORD = np.array([0.050, 0.056, 0.062])
WEB = np.array([0.050, 0.056, 0.062])
LINK = np.array([0.080, 0.086, 0.092])
AMBER = np.array([0.62, 0.24, 0.03])
#: A line is this many pixels wide along every row it passes (along every column, if it lies flatter), whatever its slant: with
#: less the phone's smoothing over time leaves dots and ladders of it as soon as the view turns. Between the second pair of
#: numbers it comes down to LEAST to each side of its middle (pixels): far off many of them stand side by side. While all but the
#: last two of a side go (FAR_THIN) it comes up again to so much more: those stand alone, and before a bright cloud a line a
#: pixel wide was as good as gone.
ACROSS, LEAST = 2.0, 0.55
FINER_FROM, FINER_TO = 1800.0, 4500.0
ALONE = 0.2
#: Looked at along the wing, between these two shares of the look that go along it (30 and 20 degrees from it), the lines of its
#: far side come down to this share of that: they stand beside those of the near side, and both together were black bars.
ASIDE_FROM, ASIDE_FULL, ASIDE = 0.866, 0.94, 0.75
#: It keeps almost all of its dark colour: paled by as much as it is drawn too wide it was light blue over the sky, the woods
#: and the grass alike. Near by and far off, and between which distances (cm, by the usual view's measure).
DARK, DIM, DARK_TO, DIM_FROM = 0.93, 0.75, 2000.0, 9000.0
#: Under others it is seen as far as their wing means anything: from the first of these on it pales, at the second it is gone.
LINES_THIN, LINES_GONE = 11000.0, 16000.0
#: The outer brake lines and the bar are for near by, and go between the first two of these; every second line between the next
#: two; and between the last two the brakes and all but two lines a side. All of them together were a net. Each is over before
#: the model without them takes its turn (IronveilCanopyModel, ScreenSizes): whatever that lacks and still showed went in one picture. Seen along the wing, between these two shares of the look that go along it, the lines
#: of its far side go with the first ones: right behind those of the near side they made two black bars of all of them.
NEAR_THIN, NEAR_GONE, SOME_THIN, SOME_GONE = 1500.0, 2300.0, 2700.0, 4200.0
FAR_THIN, FAR_GONE = 4500.0, 5700.0
BEHIND_THIN, BEHIND_GONE = 0.90, 0.97
#: They go one after another from the middle out, each over this share of the way, whole and as wide as before: it pales down to
#: the second share of its colour and is not drawn any more. All of them growing thin together went to pieces and dots. A line
#: with others tied to its upper end goes after the outermost of those, which is so much farther out.
EACH, PALEST, CARRIES = 0.25, 0.35, 0.27
#: What is taken to lie behind a line: the sky, and under the horizon the woods and fields.
SKY, LAND = np.array([0.27, 0.36, 0.46]), np.array([0.090, 0.090, 0.060])
#: A pixel's width at 1 cm in the usual view on a phone, 1600 to 720: what the distances above are measured by, so that a view
#: through a sight counts as nearer.
USUAL_PIXEL = 1 / 640


# ---------------------------------------------------------------------------------------------------------------------
# The wing.

def step(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def full(s):
    """How far a cell stands out between its seams, 0 at them and 1 in the middle: round, and steep at the seam."""
    return np.clip(4 * s * (1 - s), 0, 1) ** 0.65


def trim(a):
    return 1 - 0.32 * np.abs(a) ** 3.2


#: The flap at either end of the wing: how deep it hangs along the wing's depth, and how far it bellies out.
FLAP_AT, FLAP_DEEP, FLAP_BELLY = [0.03, 0.12, 0.35, 0.62, 0.88, 1.0], [6, 24, 37, 33, 15, 5], 11.0


#: How far a cell stands out between its seams (cm): down at the underside, up at the top.
BELLY, PUFF = 9.0, 7.0
#: The tail's edge is held down by its lines at the seams, and the air pushes it up between them, so far at the underside and
#: at the top; and it runs so far back at a seam (cm). Level behind the wing, where the view is at every landing, that edge is
#: the whole of its upper outline: flat from seam to seam it made a ribbon of the wing. Deeper than this it was a saw from the side.
TAIL_UP, TAIL_THICK, TAIL_BACK = 8.5, 1.0, 4.5
#: From here on back (share of the depth) the cells' bulge goes over into the tail's.
TAIL_FROM = 0.45


def bow(s):
    """An even arch from seam to seam, 1 in the middle: what the tail's edge does."""
    return np.clip(4 * s * (1 - s), 0, 1)


def wing(a, q, s, r):
    """A place on the wing at the distance r from the point it hangs from, its tail drawn in between the seams."""
    x = 66 - 0.30 * CHORD * (1 - trim(a)) - q * CHORD * trim(a) + TAIL_BACK * bow(s) * step(0.8, 1.0, q)
    return np.stack([x, r * np.sin(a * ARC), r * np.cos(a * ARC)], -1)


def low(a, q, s=0.0):
    """The underside. Lines are sewn to it at the seams (s = 0), where the shader needs this same sum."""
    tail_ = step(TAIL_FROM, 1.0, q)
    return wing(a, q, s, LINES - BELLY * full(s) * (1 - tail_) + TAIL_UP * bow(s) * tail_)


def high(a, q, s=0.0):
    tail_ = step(TAIL_FROM, 1.0, q)
    puff = PUFF * full(s) * (0.55 + 0.45 * step(0.0, 0.12, q)) * (1 - tail_) + (TAIL_UP + TAIL_THICK) * bow(s) * tail_
    return wing(a, q, s, LINES + np.interp(q, BACK, RISE) * (1 - 0.45 * np.abs(a) ** 4) + puff)


#: Which numbers of a vertex are what.
POINT, NORMAL, COLOUR, ALPHA, UV, AQ, KIND, RISER, UPPER, LOWER_AT, UPPER_AT, ALONG, HALF = slice(0, 3), slice(3, 6), slice(6, 9), 9, slice(10, 12), slice(12, 14), 14, 15, slice(16, 18), 18, 19, 20, 21


class Mesh:
    def __init__(self):
        self.parts, self.tris, self.count = [], [], 0

    def add(self, points, normals, colour, alpha, uv0, tris, aq=0.0, kind=(0, 0), upper=0.0, height=0.0, along=0.0):
        n = len(points)
        wide = lambda v, k: np.broadcast_to(np.asarray(v, float), (n, k)) if np.ndim(v) < 2 else np.asarray(v, float)
        self.parts.append(np.concatenate([points, normals, wide(colour, 3), wide(alpha, 1), wide(uv0, 2), wide(aq, 2), wide(kind, 2), wide(upper, 2), wide(height, 2), wide(along, 2)], 1))
        self.tris.append(np.asarray(tris).reshape(-1, 3) + self.count)
        self.count += n

    def grid(self, points, normals, uv0, aq, colour, alpha, outward):
        """A sheet of rows and columns, its faces turned the way its normals point."""
        r, c = points.shape[:2]
        i = np.arange(r * c).reshape(r, c)
        a, b, d, e = i[:-1, :-1].ravel(), i[1:, :-1].ravel(), i[1:, 1:].ravel(), i[:-1, 1:].ravel()
        tris = np.concatenate([np.stack([a, b, d], 1), np.stack([a, d, e], 1)])
        p, n = points.reshape(-1, 3), normals.reshape(-1, 3)
        face = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]])
        if (face * n[tris[:, 0]]).sum() * outward < 0:
            tris = tris[:, ::-1]
        own = lambda v: v.reshape(-1, v.shape[-1]) if isinstance(v, np.ndarray) and v.ndim == 3 else v
        self.add(p, n, own(colour), own(alpha), uv0.reshape(-1, 2), tris, aq.reshape(-1, 2))

    def done(self):
        return np.concatenate(self.parts).astype(np.float32), np.concatenate(self.tris).astype(np.int32)


def sheet_uv(a, q, rows):
    return np.stack([(a + 1) / 2 * (WIDE - 8) / WIDE + 4 / WIDE, (rows[0] + 3 + q * (rows[1] - rows[0] - 6)) / HIGH], -1)


def skin(mesh, shape, rows, split, region, side):
    """One side of the wing, cell by cell: each has its own edge at the seams, which makes the crease between them."""
    e = 0.012
    for k in range(CELLS):
        s = np.linspace(0, 1, split + 1)
        s_, q_ = np.meshgrid(s, rows)
        out = lambda s_: -1 + 2 * (k + s_) / CELLS
        p = shape(out(s_), q_, s_)
        near, far = np.clip(s_ - e, 0.004, 0.996), np.clip(s_ + e, 0.004, 0.996)
        across = shape(out(far), q_, far) - shape(out(near), q_, near)
        ahead, behind = np.clip(q_ - 0.01, 0, 1), np.clip(q_ + 0.01, 0, 1)
        back = shape(out(s_), behind, s_) - shape(out(s_), ahead, s_)
        n = np.cross(across, back)
        n *= side * np.sign((n * (p * [0, 1, 1])).sum(-1, keepdims=True).mean())
        n /= np.linalg.norm(n, axis=-1, keepdims=True)
        aq = np.stack([out(s_), q_], -1)
        mesh.grid(p, n, sheet_uv(out(s_), q_, region), aq, (1, 1, 1), 1.0, 1)


def sewn_on(k):
    """How far back the line at the k-th seam from the left end is sewn on."""
    return ROWS[(abs(2 * k - CELLS) - 1) // 2]


#: A plain spot on the sheets for whatever has only its own colour.
PLAIN = np.array([(WIDE - 20) / WIDE, (HIGH - 20) / HIGH])


def mouths(mesh, split, deep):
    """The cells' open mouths: a throat running back into the dark, a rib between each two, a pale tape round the lot."""
    s = np.linspace(0, 1, split + 1)
    for k in range(CELLS):
        a = -1 + 2 * (k + s) / CELLS
        rim = np.concatenate([high(a, 0.0, s), low(a, LIP, s)[::-1]])
        rim = np.concatenate([rim, rim[:1]])
        middle = rim[:-1].mean(0)
        aq = np.concatenate([np.stack([a, a * 0], 1), np.stack([a, a * 0 + LIP], 1)[::-1]])
        aq = np.concatenate([aq, aq[:1]])
        if not deep:
            fan = np.stack([np.full(len(rim) - 1, len(rim)), np.arange(len(rim) - 1), np.arange(1, len(rim))], 1)
            p = np.concatenate([rim, middle[None]])
            face = np.cross(p[fan[:, 1]] - p[fan[:, 0]], p[fan[:, 2]] - p[fan[:, 0]])
            fan = fan if face[:, 0].sum() > 0 else fan[:, ::-1]
            mesh.add(p, np.tile([1.0, 0, 0], (len(p), 1)), GRAPHITE * 0.35, 0.0, PLAIN, fan, np.concatenate([aq, aq.mean(0)[None]]))
            continue
        inner = middle + (rim - middle) * [1, 0.86, 0.80] - [27, 0, 0]
        inward = middle - rim
        inward /= np.maximum(np.linalg.norm(inward, axis=1, keepdims=True), 1e-6)
        shade = np.stack([np.tile(GRAPHITE * 1.1, (len(rim), 1)), np.tile(GRAPHITE * 0.12, (len(rim), 1))])
        mesh.grid(np.stack([rim, inner]), np.stack([inward, inward]), np.broadcast_to(PLAIN, (2, len(rim), 2)), np.stack([aq, aq]), shade, 0.0, 1)
        p = np.concatenate([inner[:-1], inner[:-1].mean(0)[None]])
        n = len(p) - 1
        fan = np.stack([np.full(n, n), np.arange(n), (np.arange(n) + 1) % n], 1)
        face = np.cross(p[fan[:, 1]] - p[fan[:, 0]], p[fan[:, 2]] - p[fan[:, 0]])
        fan = fan if face[:, 0].sum() > 0 else fan[:, ::-1]
        mesh.add(p, np.tile([1.0, 0, 0], (n + 1, 1)), GRAPHITE * 0.08, 0.0, PLAIN, fan, np.concatenate([aq[:-1], aq[:-1].mean(0)[None]]))
    if not deep:
        return
    for k in range(CELLS + 1):
        a = -1 + 2 * k / CELLS
        up, down = high(np.array(a), 0.0), low(np.array(a), LIP)
        out = np.array([0, np.cos(a * ARC), -np.sin(a * ARC)]) * 1.3
        p = np.array([up - out, down - out, down + out, up + out]) + [0.6, 0, 0]
        tris = np.array([[0, 1, 2], [0, 2, 3]])
        if np.cross(p[1] - p[0], p[2] - p[0])[0] < 0:
            tris = tris[:, ::-1]
        mesh.add(p, np.tile([1.0, 0, 0], (4, 1)), PALE * 0.8, 0.0, PLAIN, tris, np.array([[a, 0], [a, LIP], [a, LIP], [a, 0]]))


def tail(mesh, split):
    """The rear edge: thin, scalloped between the seams, bound with a tape."""
    s = np.linspace(0, 1, split + 1)
    for k in range(CELLS):
        a = -1 + 2 * (k + s) / CELLS
        p = np.stack([high(a, 1.0, s), low(a, 1.0, s)])
        aq = np.broadcast_to(np.stack([a, a * 0 + 1], 1), (2, len(s), 2))
        mesh.grid(p, np.broadcast_to([-1.0, 0, 0], p.shape), np.broadcast_to(PLAIN, (2, len(s), 2)), aq, GRAPHITE * 1.6, 0.0, 1)


def ends(mesh, rows, drops):
    """The wing's two ends, and the flap that hangs from each: curved, hemmed, seen from both sides."""
    for a in (-1.0, 1.0):
        q = np.asarray(rows)
        out = np.array([0, np.sin(a * ARC), np.cos(a * ARC)])
        aside = np.array([0, np.cos(ARC), -a * np.sin(ARC)]) * a
        top, under = high(np.full_like(q, a), q), low(np.full_like(q, a), q)
        aq = np.stack([np.full_like(q, a), q], 1)
        wall = np.stack([top, under])
        uv = np.broadcast_to(PLAIN, (2, len(q), 2))
        mesh.grid(wall, np.broadcast_to(aside, wall.shape), uv, np.stack([aq, aq]), (1, 1, 1), 0.5, 1)
        deep = np.interp(q, FLAP_AT, FLAP_DEEP)
        t = np.linspace(0, 1, drops + 1)[:, None, None]
        flap = under[None] - out * deep[None, :, None] * t + aside * (FLAP_BELLY * np.sin(np.pi * 0.62 * t) * (deep / 37)[None, :, None])
        turn = np.gradient(flap, axis=0) if drops > 1 else np.repeat(flap[1:] - flap[:1], 2, 0)
        n = np.cross(turn, np.gradient(flap, axis=1))
        n *= np.sign((n * aside).sum(-1).mean()) / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
        where = np.stack([np.broadcast_to((420 + q * 460) / WIDE, flap.shape[:2]), np.broadcast_to((PARTS + 6 + t[..., 0] * 118) / HIGH, flap.shape[:2])], -1)
        both = np.broadcast_to(aq, flap.shape[:2] + (2,))
        mesh.grid(flap, n, where, both, (1, 1, 1), 0.5, 1)
        mesh.grid(flap, -n, where, both, (0.72, 0.72, 0.72), 0.5, 1)


# ---------------------------------------------------------------------------------------------------------------------
# What it hangs on.

def ribbon(mesh, riser, lower, upper, stops, colours, u=None, v=(0.0, 0.0), what=1.0):
    """A strip that always shows its face: lower and upper are (height, out, back) of its ends, stops (along, half its width)."""
    rows = []
    for j, (along, half) in enumerate(stops):
        for side in (-1, 1):
            rows.append((along, half * side))
    n = len(stops)
    tris = []
    for j in range(n - 1):
        a = 2 * j
        tris += [[a, a + 3, a + 2], [a, a + 1, a + 3]]
    one, two = node(riser, *lower), node(riser, *upper)
    # At rest it shows its face to the back or to a side; the material turns it to the eye.
    look = np.array([0, 1.0, 0]) if abs((two - one)[0]) > 0.7 * np.linalg.norm(two - one) else np.array([-1.0, 0, 0])
    side = np.cross(two - one, look)
    side /= np.linalg.norm(side)
    place = np.array([one + (two - one) * r[0] + side * r[1] for r in rows])
    colour = np.repeat(np.asarray(colours, float).reshape(-1, 3), 2, 0) if np.ndim(colours) == 2 else np.asarray(colours, float)
    uv = np.broadcast_to(PLAIN, (2 * n, 2)) if u is None else np.stack([np.repeat(u, 2), np.tile(v, n)], 1)
    mesh.add(place, np.tile([0.0, 0, 1.0], (2 * n, 1)), colour, 0.25, uv, tris, np.tile(lower[1:], (2 * n, 1)), (what, riser), np.tile(upper[1:], (2 * n, 1)), (lower[0], upper[0]), np.array(rows))


HANDS = np.array([[14.0, -28, 57], [14.0, 28, 57]])
#: The handle's loop, along its line from the middle of the fist (metres): where it begins, where its halves turn to each other and
#: where they meet; and how far each stands off the middle before that (cm). A fist hides 4 to 5 cm of it to either side: as one
#: strip of 20 cm it was an orange stick as long as the forearm.
LOOP_FROM, LOOP_OPEN, LOOP_TO, LOOP_HALF = -0.03, 0.045, 0.09, 1.6
#: Hands lower than this pull the brakes.
PULLS = 52.0
SHOULDERS = np.array([[3.0, -15, 4], [3.0, 15, 4]])


#: Where the pilot chute ends up, over the middle of the full wing; its rim, its crown and how far its mouth is drawn in (cm).
PILOT_HOME = np.array([-8.0, 0.0, 458.0])
PILOT = ((20.0, 0.0), (15.0, 9.0), (0.0, 14.0), -3.0)


#: How far down the flap the outermost line is sewn on, a little over its hem there, which moves on its own as the brakes are
#: pulled. The material has this same number. A line that ends under the hem ends in the empty air for everyone to see.
SEWN_UP = 1.5
HEM = round(float(np.interp(ROWS[-1], FLAP_AT, FLAP_DEEP)) - SEWN_UP, 1)


def sewn(a, q):
    """Where a line ends at the wing: at a seam of the underside, or at its two ends just over the hem of the flap there."""
    a, q = np.asarray(a, float), np.asarray(q, float)
    end = np.abs(a) > 0.99
    turn, deep = a * ARC, HEM
    hem = np.stack([0 * a, -deep * np.sin(turn) + 0.276 * deep * np.sign(a) * np.cos(turn), -deep * np.cos(turn) - 0.276 * deep * np.sign(a) * np.sin(turn)], -1)
    return low(a, q) + np.where(end[..., None], hem, 0.0)


def node(riser, height, a, q):
    if height < -3.5:
        return PILOT_HOME + (height + 4) * np.array([0, 0, -1.0])
    if height < -2.5:
        return RISERS[riser ^ 1]
    if height < -1.5:
        return HANDS[riser % 2]
    if height < -0.5:
        return SHOULDERS[riser % 2] + [3 if riser < 2 else -3, 0, 0]
    return RISERS[riser] + (sewn(a, q) - RISERS[riser]) * height


def pilot_chute(mesh):
    """The small chute that pulls the bundle out: a dome closed underneath. The material carries it from the pack to the wing and shrinks it away."""
    sides = 8
    turn = np.linspace(0, 2 * np.pi, sides, endpoint=False)
    rings = [PILOT_HOME + np.stack([wide * np.cos(turn), wide * np.sin(turn), np.full(sides, up)], 1) for wide, up in PILOT[:2]]
    p = np.concatenate([*rings, PILOT_HOME[None] + [0, 0, PILOT[2][1]], PILOT_HOME[None] + [0, 0, PILOT[3]]])
    i, j = np.arange(sides), (np.arange(sides) + 1) % sides
    crown, mouth = 2 * sides, 2 * sides + 1
    tris = np.concatenate([np.stack([i, j, j + sides], 1), np.stack([i, j + sides, i + sides], 1), np.stack([i + sides, j + sides, i * 0 + crown], 1), np.stack([j, i, i * 0 + mouth], 1)])
    n = p - PILOT_HOME
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    # Every second gore pale.
    colour = np.where((np.arange(len(p)) % 2 == 0)[:, None], PALE * 1.0, GRAPHITE * 3)
    mesh.add(p, n, colour, 0.0, PLAIN, tris, (0.0, 0.33), (3, 0))


#: Kinds of line, by how far off they are seen: always, as far as the second model is, near by only, and half way.
LINE, LINE_FAR, LINE_NEAR, LINE_SOME = 1.0, 1.4, 2.0, 2.3


def rigging(mesh, detail):
    seams = -1 + 2 * np.arange(CELLS + 1) / CELLS
    for right in (0, 1):
        mine = seams[seams > 0] if right else seams[seams < 0]
        mine = mine[np.argsort(np.abs(mine))]
        for rear in (0, 1):
            riser = rear * 2 + right
            for outer in (0, 1):
                first = 4 * outer + rear
                pair, rows = mine[[first, first + 2]], ROWS[first:first + 3:2]
                # From 57 m on two lines a side are left: the outer one in front, the inner one behind.
                stays = LINE if outer != rear else LINE_FAR
                if detail == 2 and stays != LINE:
                    continue
                # Two lines come together in one, which goes on to the riser.
                knot = (KNOT, float(pair.mean()), sum(rows) / 2)
                ribbon(mesh, riser, (0.0, 0.0, 0.0), knot, [(0, 0.9), (1, 0.7)], CORD, what=stays)
                for k, (a, q) in enumerate(zip(pair, rows)):
                    # Of each two the one nearer the middle of its four stays for longer.
                    what = stays if k != rear else LINE_SOME
                    if detail == 2 and what != LINE:
                        continue
                    # Sewn on with a patch, but not to the hem of the flap: there it stood out as a black tab.
                    patch = [(0.956, 1.7), (1, 2.2)] if detail == 0 and abs(a) < 0.99 else []
                    ribbon(mesh, riser, knot, (1.0, float(a), q), [(0, 0.45), (0.955 if patch else 1, 0.6), *patch], CORD, what=what)
            # The riser: flat webbing, a link of steel at its upper end. Far off too, plain: they came up out of nothing there.
            stops, colours = ([(0, 2.5), (0.90, 2.5), (0.901, 1.5), (1, 1.5)], [WEB, WEB, LINK, LINK]) if detail < 2 else ([(0, 2.5), (1, 2.5)], [WEB, WEB])
            u = (np.array([along for along, _ in stops]) * 380 + 6) / WIDE
            ribbon(mesh, riser, (-1.0, 0.0, 0.0), (0.0, 0.0, 0.0), stops, colours, u, ((PARTS + 5) / HIGH, (PARTS + 43) / HIGH))
        riser = 2 + right
        if detail < 2:
            # The brake: from the fist straight up to the rear edge, where the front riser's lines are and not the rear one's,
            # which would be right beside them. The hand holds it for everybody to see: without it others flew with an arm
            # stretched out toward nothing. Through a ring on the riser, as it was, it stood level above the head from the side.
            pulls = mine[2:7:2]
            up = (0.62 if detail == 0 else 1.0, float(pulls[1]), 0.985)
            # The handle: a narrow loop of tape through the fist, its other half a strip of its own.
            loop = [(LOOP_FROM, 0.5), (LOOP_OPEN, 0.5), (LOOP_TO, 0.5)]
            ribbon(mesh, riser, (-2.0, 0.0, 0.0), up, [*loop, (LOOP_TO + 0.001, 0.5), (1, 0.45)], [AMBER, AMBER, AMBER, CORD, CORD], what=LINE_FAR)
            ribbon(mesh, riser, (-2.2, 0.0, 0.0), up, loop, AMBER, what=LINE_FAR)
        if detail == 0:
            for k, a in enumerate(pulls):
                ribbon(mesh, riser, up, (1.0, float(a), 0.985), [(0, 0.4), (1, 0.4)], CORD, what=LINE_FAR if k == 1 else LINE_NEAR)
    if detail == 0:
        # One slim bar over the head holds the rear risers apart, a socket at either end.
        ribbon(mesh, 2, (0.0, 0.0, 0.0), (-3.0, 0.0, 0.0), [(-0.02, 1.4), (0.07, 1.4), (0.071, 0.7), (0.929, 0.7), (0.93, 1.4), (1.02, 1.4)], WEB * 0.8, what=LINE_NEAR)
    if detail < 2:
        ribbon(mesh, 0, (-4.0, 0.0, 0.0), (-5.0, 0.0, 0.0), [(0, 0.7), (1, 0.7)], CORD)
        pilot_chute(mesh)


def build():
    found = []
    for detail, (split, rows, under) in enumerate(((6, BACK, (LIP, 0.35, 0.7, 1.0)), (3, (0.0, 0.08, 0.33, 0.7, 1.0), (LIP, 0.6, 1.0)), (2, (0.0, 0.2, 1.0), (LIP, 1.0)))):
        mesh = Mesh()
        skin(mesh, high, np.array(rows), split, TOP, 1)
        skin(mesh, low, np.array(under), split, UNDER, -1)
        mouths(mesh, split, detail == 0)
        tail(mesh, split)
        ends(mesh, np.array(BACK if detail == 0 else (0.03, 0.33, 0.7, 1.0) if detail == 1 else (0.03, 0.5, 1.0)), (4, 2, 1)[detail])
        rigging(mesh, detail)
        found.append(mesh.done())
    return found


# ---------------------------------------------------------------------------------------------------------------------
# The sheets.

def soft(d, width):
    """1 inside a shape (d < 0), 0 outside, over width."""
    return np.clip(0.5 - d / width, 0, 1)


def paint():
    """Mask: R shade, G the slanting band, B the far end's block, A the pale marks. Normal: the folds."""
    mask = np.zeros((HIGH, WIDE, 4))
    mask[..., 0] = 0.70
    height = np.zeros((HIGH, WIDE))
    rng = np.random.default_rng(17)
    span = ARC * (LINES + 25)
    for region, under in ((TOP, False), (UNDER, True)):
        rows = region[1] - region[0]
        x = np.linspace(-span, span, WIDE)[None]
        y = (np.linspace(0, 1, rows) * CHORD)[:, None]
        px, py = 2 * span / WIDE, CHORD / rows
        cell = 2 * span / CELLS
        s = ((x + span) / cell) % 1.0
        seam = np.minimum(s, 1 - s) * cell
        shade = np.ones((rows, WIDE))
        tall = np.zeros((rows, WIDE))
        # Between its seams the cloth stands out into the light; at them it goes down into the crease.
        shade += 0.10 * (full(s) ** 2 - 0.45) - 0.24 * np.exp(-(seam / 3.4) ** 2)
        # The pull of every line runs out into the cells as long unequal folds.
        for k in range(CELLS + 1):
            for row in (0.02, *TAPES, 0.985) if not under else (sewn_on(k), 0.985):
                for way in (-1, 1):
                    if not 0 <= k + (way - 1) // 2 < CELLS:
                        continue
                    count = rng.integers(3, 6)
                    fan = np.sort(rng.uniform(-62, 62, count))
                    for turn in fan:
                        long = cell * rng.uniform(0.28, 0.95) * np.cos(np.radians(turn * 0.6))
                        fold(shade, tall, k * cell - span, row * CHORD, way * np.cos(np.radians(turn)), np.sin(np.radians(turn)), long, rng.uniform(1.6, 3.4), rng.uniform(0.09, 0.20), px, py, rng.uniform(-0.25, 0.25))
        # Slow unevenness, so that no two cells are the same.
        field = im.blur(rng.normal(size=(rows // 8, WIDE // 8)), 3)
        field = np.asarray(Image.fromarray((field / np.abs(field).max()).astype(np.float32)).resize((WIDE, rows), Image.BICUBIC))
        shade += 0.05 * field
        each = rng.uniform(-0.035, 0.035, CELLS)
        shade += each[np.clip(((x + span) / cell).astype(int), 0, CELLS - 1)]
        # Two rows of stitches at each seam, and tapes along the span where the lines are sewn on.
        shade -= 0.10 * soft(np.abs(seam - 2.0) - 0.25, px) * (np.sin(y * 2.6) > -0.3)
        for row in TAPES:
            shade -= (0.13 if under else 0.07) * soft(np.abs(y - row * CHORD) - 1.1, py)
        # The nose is a panel of its own, doubled.
        shade -= 0.08 * soft(y - 0.085 * CHORD, py) + 0.10 * soft(np.abs(y - 0.085 * CHORD) - 0.3, py)
        if under:
            # Up into the seams less light comes from below.
            shade = shade * (1 - 0.36 * np.exp(-(seam / 8.0) ** 2))
            for k in range(CELLS + 1):
                for row in (sewn_on(k), 0.985):
                    d = np.maximum(np.abs(x - (k * cell - span)) - (3.4 - 0.25 * np.abs(y - row * CHORD)), np.abs(y - row * CHORD) - 6)
                    shade = shade * (1 - 0.55 * soft(d, 1.0))
        band, block, pale = drawing(x, y, cell, px, py, under)
        where = slice(*region)
        mask[where, :, 0] = np.clip(shade, 0.25, 1.4) * 0.70
        mask[where, :, 1], mask[where, :, 2], mask[where, :, 3] = band, block, pale
        height[where] = tall
    # Webbing with a stitched edge, for the risers.
    y, x = np.mgrid[0:48, 0:400]
    web = 0.70 * (0.92 + 0.10 * np.sin(x * 0.9 + (y % 6 < 3) * 1.6))
    web *= 1 - 0.35 * soft(np.abs(np.abs(y - 24) - 14) - 0.8, 1.0) * (x % 9 < 5)
    web += 0.5 * soft(np.abs(np.abs(y - 24) - 14) - 0.6, 1.0) * (x % 9 < 5)
    mask[PARTS:PARTS + 48, 0:400, 0] = np.clip(web, 0, 1)
    # The flaps: a pale hem along the lower edge, a tuck or two.
    y, x = np.mgrid[0:130, 0:480]
    mask[PARTS:PARTS + 130, 410:890, 0] = 0.70 * (1 - 0.18 * np.exp(-(y / 9.0) ** 2) - 0.10 * soft(np.abs(y - 104) - 1.0, 1.0) * (x % 8 < 5) + 0.05 * np.sin(x / 31.0 + y / 40.0))
    mask[PARTS:PARTS + 130, 410:890, 3] = soft(107 - y, 1.5) * 0.9
    gy, gx = np.gradient(im.blur(height, 1), CHORD / (TOP[1] - TOP[0]), 2 * span / WIDE)
    normal = np.stack([-gx, -gy, np.ones_like(gx)], -1)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    return mask, normal


def fold(shade, tall, x0, y0, ax, ay, long, wide, much, px, py, bend):
    """One fold from a sewn point outward: a lit side and a dark side, thin at both ends."""
    span = ARC * (LINES + 25)
    reach = long + wide * 3
    c0, c1 = int((x0 + span + min(0, ax) * reach - 6) / px), int((x0 + span + max(0, ax) * reach + 6) / px)
    r0, r1 = int((y0 + min(0, ay) * reach - reach * 0.3 - 6) / py), int((y0 + max(0, ay) * reach + reach * 0.3 + 6) / py)
    c0, c1, r0, r1 = max(c0, 0), min(c1, shade.shape[1]), max(r0, 0), min(r1, shade.shape[0])
    if c0 >= c1 or r0 >= r1:
        return
    x = (np.arange(c0, c1) + 0.5) * px - span - x0
    y = ((np.arange(r0, r1) + 0.5) * py - y0)[:, None]
    along, aside = x * ax + y * ay, -x * ay + y * ax
    t = np.clip(along / long, 0, 1)
    aside = aside - bend * long * t * t
    broad = wide * (0.45 + 0.9 * t)
    strong = np.clip(t * 7, 0, 1) * (1 - t) ** 0.8 * (along > 0)
    ridge = np.exp(-(aside / broad) ** 2)
    lean = aside / broad * np.exp(-(aside / broad) ** 2) * 2.3
    shade[r0:r1, c0:c1] += much * strong * (0.55 * lean - 0.35 * ridge)
    tall[r0:r1, c0:c1] += much * strong * ridge * broad * 1.4


#: Our mark is drawn so much longer from nose to tail than it is wide: under the wing and behind it, where its wearer and the view
#: are, its depth is seen at a slant, and round on the cloth it looked like the back of an envelope.
MARK_LONGER = 1.5


def drawing(x, y, cell, px, py, under):
    """The print: one great slanting band, a block over the far end, thin lines beside them, our mark and the wing's number."""
    soft_ = max(px, py) * 1.2
    span = ARC * (LINES + 25)
    slant = x - (y - CHORD / 2) * 0.62
    band = soft(np.abs(slant + 118) - 82, soft_)
    block = soft(262 - (x + (y - CHORD / 2) * 0.62), soft_)
    block = np.maximum(block, soft(np.abs(x + (y - CHORD / 2) * 0.62 - 226) - 9, soft_))
    pale = np.zeros(np.broadcast(x, y).shape)
    for at, half in ((-24.0, 3.0), (-13.0, 1.2), (-212.0, 1.5)):
        pale = np.maximum(pale, soft(np.abs(slant - at) - half, soft_))
    # The ends' own blocks, with a line to set them off, and the tape along nose and tail.
    pale = np.maximum(pale, soft(np.abs(np.abs(x) - (span - cell)) - 1.6, soft_))
    pale = np.maximum(pale, soft(y - 1.6, soft_) * 0.9)
    pale = np.maximum(pale, soft(CHORD - 4.2 - y, soft_) * 0.8)
    # Our mark: an eight-sided ring round a rising wedge. On the underside everything is turned to be read from below.
    turn = -1.0 if under else 1.0

    def octagon(cx, cy, r):
        dx, dy = np.abs(x - cx), np.abs(y - cy) / MARK_LONGER
        return np.maximum(np.maximum(dx, dy) - r, (dx + dy) * 0.7071 - r * 1.082 * 0.9659)
    cx, cy = 96.0, CHORD * 0.42
    d = octagon(cx, cy, 25)
    pale = np.maximum(pale, soft(np.abs(d + 2.6) - 2.6, soft_))
    up = (y - cy) * turn / MARK_LONGER
    wedge = np.maximum(np.abs(x - cx) * 0.62 + up * 0.8 - 3.0, -(np.abs(x - cx) * 0.62 + up * 0.8 + 6.5))
    wedge = np.maximum(wedge, np.abs(x - cx) - 15)
    pale = np.maximum(pale, soft(wedge, soft_))
    pale = np.maximum(pale, soft(np.maximum(np.abs(x - cx) - 15, np.abs(up - 14) - 2.0), soft_))

    def text(words, cx, cy, size):
        letters, fine = im.letters(words, size, size / 24, 'BarlowSemiCondensed-Bold.ttf')
        h, w = letters.shape
        got = im.sample(letters, (x - cx) / fine + w / 2 + np.zeros_like(y), (y - cy) * turn / fine + h / 2 + np.zeros_like(x))
        return got
    pale = np.maximum(pale, text('IV-4107', 96.0, CHORD * 0.70, 15.0))
    pale = np.maximum(pale, text('BRACKENFORD', -286.0, CHORD * 0.80, 7.0) * 0.9)
    for k in range(5):
        pale = np.maximum(pale, soft(np.maximum(np.abs(x + 320 - k * 9 - (y - CHORD * 0.70) * 0.6) - 2.2, np.abs(y - CHORD * 0.70) - 3.4), soft_) * 0.9)
    return band, block, np.clip(pale, 0, 1)


# ---------------------------------------------------------------------------------------------------------------------
# As the game will move and colour it.

def bundle(q, out):
    """The folded wing's middle line at q (0 its mouth, 1 its top) once it has come so far up on its lines, and how much of its size it has."""
    out = np.maximum(out, 0.0)
    grown = step(0.0, 0.5, out)
    return np.stack([5 * np.sin(3.5 * q + 1), 4 * np.sin(4.2 * q), out * 395 + (110 * q - 50) * grown], -1), grown


def pilot(packed, out):
    """The pilot chute's middle and its size: out before the bundle, then drawn down on to the wing as that fills."""
    gone, ahead = step(0.15, 0.7, 1 - packed), np.clip((out + 0.25) / 0.5, 0, 1)
    # Gone at a third of its size: smaller it was a white pin that stuck through the cloth.
    left = 1 - gone if 1 - gone >= 0.35 else 0.0
    top = bundle(np.array(1.0), out)[0]
    return top + (PILOT_HOME - top) * gone + np.array([0, 0, 95 * ahead * left]), min(2.5 * ahead, 1) * left


#: The place the cloth crumples toward once it is let go: the middle of the wing.
CRUMPLES = np.array([-20.0, 0.0, 370.0])


def deform(p, a, q, packed=0.0, out=1.0, flutter=1.0, time=0.0, hands=HANDS, going=0.0, line=False):
    """Where the cloth at rest at p is now, or a line sewn on there. The same sum is in M_DropCloth (IronveilCanopyModel.cpp)."""
    dive, limp = np.clip(flutter - 1, 0, 1), step(0.0, 0.75, going)
    far = np.abs(a)
    fill = step(far * 0.5, far * 0.5 + 0.5, 1 - packed)
    fall = np.maximum(PULLS - hands[(a > 0).astype(int), 2], 0) / 45
    pull = np.clip(fall, 0, 1) * step(0.05, 0.4, far) * step(0.55, 1.0, q)
    radial = np.stack([np.zeros_like(a), np.sin(a * ARC), np.cos(a * ARC)], -1)
    over = np.maximum(np.hypot(p[..., 1], p[..., 2]) - LINES, 0)
    # Fast, the air lifts the rear edge between its seams, in a ripple.
    s = ((a + 1) * CELLS / 2) % 1.0
    lifted = 4 * s * (1 - s) * step(0.7, 1.0, q) * dive
    open_ = p.copy()
    open_[..., 0] = 66 + (open_[..., 0] - 66) * (1 - 0.08 * dive) * (1 - 0.55 * limp) + 7 * lifted + 14 * limp * np.sin(7 * a + 2 * q)
    open_[..., 1] *= 1 - 0.58 * limp
    lift = 1.3 * (0.25 + 0.75 * q) * (1 + 0.8 * far ** 3) * flutter * np.sin(2 * np.pi * 2.2 * time - 7 * q + 11 * a) - 16 * pull
    # The rear edge is never still, not even in the calmest glide.
    lift += 2.4 * step(0.7, 1.0, q) * (0.7 + 0.3 * np.sin(2 * np.pi * 0.37 * time + 4 * a)) * np.sin(2 * np.pi * 3.1 * time + 15 * a)
    lift += lifted * (6 + 2.2 * np.sin(2 * np.pi * 6 * time + 19 * a))
    # Let go, the cells empty and the cloth hangs in great loose folds; its nose falls and its tips are blown up,
    # so that from behind it shows its underside and never its edge; and all of it crumples small before it dissolves.
    lift += limp * (15 * np.sin(8 * a + 2.5 * q + 1.3) + 9 * np.sin(19 * a - 5 * q) - 0.8 * over)
    open_ += radial * lift[..., None]
    open_[..., 2] += limp * (105 * far * far - (1 - q) * (115 - 45 * far) * (1 + 0.18 * np.sin(6 * a + 0.8)))
    open_ = CRUMPLES + (open_ - CRUMPLES) * (1 - 0.5 * step(0.3, 1.0, going))
    # Packed it is one long folded bundle, closed at both ends. Its lines come out of its mouth all together, and run to where
    # they are sewn on as the cloth there comes loose.
    loose = step(0.0, 0.25, fill) if line else 1.0
    middle, grown = bundle(q * loose, out)
    girth = 17 * np.sin(np.pi * (0.05 + 0.9 * q)) ** 0.6 * (1 + 0.10 * np.cos(7 * np.pi * a + 2 * q)) * np.where(over > 0.5, 1.0, 0.8)
    girth = 1.5 + (girth - 1.5) * loose
    bag = middle + (girth * grown)[..., None] * np.stack([np.cos(np.pi * a), np.sin(np.pi * a), 0 * a], -1)
    return bag + (open_ - bag) * fill[..., None]


def holds(a, q, going):
    """Where the cloth that was let go still is: it goes from its tips and hems inward, its rim ragged by patches a hand wide."""
    def grain(x, y):
        three = np.stack([x, y, x]) * 0.1031 % 1.0
        three = three + (three * (three[[1, 2, 0]] + 33.33)).sum(0)
        return (three[0] + three[1]) * three[2] % 1.0

    def patch(x, y):
        i, j = np.floor(x), np.floor(y)
        u, v = [f * f * (3 - 2 * f) for f in (x - i, y - j)]
        return (grain(i, j) * (1 - u) + grain(i + 1, j) * u) * (1 - v) + (grain(i, j + 1) * (1 - u) + grain(i + 1, j + 1) * u) * v
    x, y = a * 363.0 + 500, q * 225.0 + 500
    rag = 0.6 * patch(x / 26, y / 26) + 0.4 * patch(x / 12, y / 12 + 7)
    inside = np.clip(1 - np.sqrt(0.75 * a * a + 0.45 * (2 * q - 1) ** 2), 0, 1)
    return 0.8 * inside + 0.2 * np.clip((rag - 0.2) / 0.6, 0, 1) >= 0.95 * step(0.75, 1.0, going)


def placed(v, eye, ahead, pixel, **now):
    """Every vertex where the shader puts it, seen from eye, and how much of a line's own colour is left there; pixel is a pixel's width at 1 cm."""
    p, kind = v[:, POINT].astype(float).copy(), v[:, KIND]
    keep = np.ones(len(v))
    wing, line = kind < 0.5, np.nonzero((kind > 0.5) & (kind < 2.5))[0]
    small, slack = kind > 2.5, np.clip(now.get('going', 0.0) * 6, 0, 1)
    packed, out = now.get('packed', 0.0), now.get('out', 1.0)
    p[wing] = deform(p[wing], *v[wing][:, AQ].astype(float).T, **now)
    chute, size = pilot(packed, out)
    p[small] = chute + (p[small] - PILOT_HOME) * size
    v = v[line]
    riser = v[:, RISER].astype(int)
    hands = now.get('hands', HANDS)

    def at(height, aq):
        a, q = aq[:, 0].astype(float), aq[:, 1].astype(float)
        base = RISERS[riser]
        found = base + (deform(sewn(a, q), a, q, line=True, **now) - base) * height[:, None]
        # Let go, the lines sag at their knots.
        found[:, 2] -= 120 * slack * np.clip(height * (1 - height), 0, 1)
        found = np.where((height < -0.5)[:, None], SHOULDERS[riser % 2] + np.where(riser < 2, 3.0, -3.0)[:, None] * [1, 0, 0], found)
        found = np.where((height < -1.5)[:, None], hands[riser % 2], found)
        found = np.where((height < -2.5)[:, None], RISERS[riser ^ 1], found)
        top = bundle(np.array(1.0), out)[0]
        return np.where((height < -3.5)[:, None], np.where((height < -4.5)[:, None], chute, top + (PILOT_HOME - top) * step(0.15, 0.7, 1 - packed)), found)
    one, two = at(v[:, LOWER_AT], v[:, AQ]), at(v[:, UPPER_AT], v[:, UPPER])
    share, held = v[:, ALONG].astype(float), (np.abs(v[:, LOWER_AT] + 2) < 0.5) & (v[:, ALONG] < 0.5)
    share = np.where(held, share * 100 / np.maximum(np.linalg.norm(two - one, axis=1), 1.0), share)
    middle = one + (two - one) * share[:, None]
    middle[:, 1] += np.where(held, np.where(v[:, LOWER_AT] < -2.1, LOOP_HALF, -LOOP_HALF) * np.clip((LOOP_TO - v[:, ALONG]) / (LOOP_TO - LOOP_OPEN), 0, 1), 0)
    look = np.asarray(eye, float) - middle
    side = np.cross(two - one, look)
    side /= np.maximum(np.linalg.norm(side, axis=1, keepdims=True), 1e-6)
    right = np.cross([0, 0, 1.0], ahead)
    right /= np.linalg.norm(right)
    # How far off and from which side is asked of the wing as a whole, so that all of a line goes at once.
    home = np.asarray(eye, float)
    far = np.linalg.norm(home) * pixel / USUAL_PIXEL
    outer = v[:, UPPER][:, 0]
    behind = -home[1] * np.sign(outer) / max(np.linalg.norm(home), 1.0)
    real = np.abs(v[:, HALF])
    whole = np.maximum(np.abs(side @ right), np.abs(side @ np.cross(ahead, right)))
    whole = whole * ACROSS / 2 * (1 - (1 - ASIDE) * step(ASIDE_FROM, ASIDE_FULL, behind))
    ramp = lambda a, b, x: np.clip((x - a) / (b - a), 0, 1)
    least = whole + (LEAST - whole) * step(FINER_FROM, FINER_TO, far) + ALONE * ramp(FAR_THIN, FAR_GONE, far) ** 2
    wide = np.maximum(real, np.maximum(-look @ ahead, 1.0) * pixel * least)
    kind = v[:, KIND]
    gone = np.where(kind > 2.15, ramp(SOME_THIN, SOME_GONE, far), np.where(kind > 1.5, ramp(NEAR_THIN, NEAR_GONE, far), np.where(kind > 1.2, ramp(FAR_THIN, FAR_GONE, far), 0.0)))
    gone = np.maximum(gone, ramp(BEHIND_THIN, BEHIND_GONE, behind) * ramp(NEAR_THIN, NEAR_GONE, far))
    own = np.minimum(np.abs(outer) + np.where(v[:, UPPER_AT] < 0.99, CARRIES, 0.0), 1)
    left = np.clip(1 - (gone - (1 - EACH) * own) / EACH, 0, 1) * (1 - ramp(LINES_THIN, LINES_GONE, far))
    keep[line] = (DARK + (DIM - DARK) * step(DARK_TO, DIM_FROM, far)) * (PALEST + (1 - PALEST) * left)
    wide = np.where(left > 0, wide, 0.0) * (1 - slack)
    p[line] = middle + side * (np.sign(v[:, HALF]) * wide)[:, None]
    return p, keep


#: The map's light as it reaches the film, for the pictures: the low sun and the way to it, the sky from above, the land from below.
SUN, SUN_WAY, SKY_LIGHT, LAND_LIGHT = np.array([2.7, 2.5, 2.2]), (-0.5, -0.74, 0.454), np.array([1.0, 1.1, 1.3]), np.array([0.34, 0.33, 0.24])


def film(light):
    """The engine's film: its curve, in its own wide space, with the map's contrast and saturation. Linear light in, a picture's values out."""
    wide = np.array([[0.6131, 0.3395, 0.0474], [0.0702, 0.9164, 0.0135], [0.0206, 0.1096, 0.8698]])
    luma = np.array([0.2722, 0.6741, 0.0537])
    grey = (light @ [0.2126, 0.7152, 0.0722])[..., None]
    light = 0.18 * (np.maximum(grey + (light - grey) * 0.96, 1e-9) / 0.18) ** 1.13
    light = np.maximum(light @ wide.T, 1e-7)
    light = light * 0.96 + (light @ luma)[..., None] * 0.04
    slope, toe, shoulder, white = 0.88, 0.45, 0.78, 1.04
    from_toe = np.log10(0.18) - 0.5 * np.log(0.18 / toe / (2 - 0.18 / toe)) * toe / slope
    lift = toe / slope - from_toe
    to_shoulder = 0.26 / slope - lift
    tone = np.log10(light)
    line = slope * (tone + lift)
    low_ = np.where(tone < from_toe, 2 * toe / (1 + np.exp(-2 * slope / toe * (tone - from_toe))), line)
    high_ = np.where(tone > to_shoulder, white - 2 * shoulder / (1 + np.exp(2 * slope / shoulder * (tone - to_shoulder))), line)
    t = 1 - np.clip((tone - from_toe) / (to_shoulder - from_toe), 0, 1)
    out = low_ + (high_ - low_) * t * t * (3 - 2 * t)
    out = out * 0.93 + (out @ luma)[..., None] * 0.07
    out = np.clip(out @ np.linalg.inv(wide).T, 0, 1)
    return np.where(out < 0.0031308, out * 12.92, 1.055 * out ** (1 / 2.4) - 0.055)


def mirrored(rough, facing, shine):
    """How much of the sky a surface shows on a phone (the engine's own fit): much more of it at a slant."""
    f0 = 0.08 * shine
    x = 1 - rough
    a = np.minimum(x * x, 2.0 ** (-9.28 * facing)) * x + 0.0425 - 0.0275 * rough
    return f0 * (-1.04 * a + 1.04 - 0.572 * rough) + (1.04 * a + 0.022 * rough - 0.04) * min(50 * f0, 1)


def picture(built, mask, normal, eye, target, livery=0, layout=0, size=(1200, 700), fov=60.0, detail=0, fine=2, sun=SUN_WAY, **now):
    v, tris = built[detail]
    w, h = size[0] * fine, size[1] * fine
    eye, target = np.asarray(eye, float), np.asarray(target, float)
    ahead = (target - eye) / np.linalg.norm(target - eye)
    right = np.cross([0, 0, 1.0], ahead)
    right /= np.linalg.norm(right)
    over = np.cross(ahead, right)
    zoom = w / 2 / np.tan(np.radians(fov / 2))
    p, keep = placed(v, eye, ahead, fine / zoom, **now)
    local = p - eye
    z = local @ ahead
    zz = np.maximum(z, 1.0)
    screen = np.stack([w / 2 + local @ right / zz * zoom, h / 2 - local @ over / zz * zoom], 1)
    shown = (z[tris] > 5).all(1)
    face = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]])
    # Strips that turn to the eye have no back.
    flat = (v[tris[:, 0], KIND] > 0.5) & (v[tris[:, 0], KIND] < 2.5)
    shown &= flat | ((face * (eye - p[tris[:, 0]])).sum(1) > 0)
    t = tris[shown]
    near, number = im.raster(screen[t], -1.0 / z[t], w, h)
    # Behind it the sky and the land under it, as bright as the map's.
    x, y = np.meshgrid((np.arange(w) + 0.5 - w / 2) / zoom, (h / 2 - np.arange(h) - 0.5) / zoom)
    rise = ahead[2] + right[2] * x + over[2] * y
    rise = rise / np.sqrt(1 + x * x + y * y)
    hazy = np.array([0.45, 0.52, 0.58])
    image = np.where(rise[..., None] > 0, hazy + (np.array([0.20, 0.33, 0.55]) - hazy) * step(0.0, 0.5, rise)[..., None], hazy * 0.6 + (LAND - hazy * 0.6) * step(0.0, 0.35, -rise)[..., None])
    rows, columns = np.nonzero(number >= 0)
    at = number[rows, columns]
    share = im.weights(screen[t], at, columns + 0.5, rows + 0.5) / z[t][at]
    share /= share.sum(1, keepdims=True)
    get = lambda k: (v[t[at]][..., k] * share[..., None]).sum(1)
    n, colour, alpha, uv, aq, kind = get(NORMAL), get(COLOUR), get(slice(9, 10))[:, 0], get(UV), get(AQ), v[t[at][:, 0], KIND]

    def tap(sheet, u):
        return np.stack([im.sample(sheet[..., c], u[:, 0] * WIDE - 0.5, u[:, 1] * HIGH - 0.5) for c in range(sheet.shape[-1])], -1)
    own, prints = tap(mask, uv), tap(mask, sheet_uv(aq[:, 0], aq[:, 1], TOP))
    base = shaded(own, prints, colour, alpha, livery, layout)
    # While the cloth is still folded its pleats lie in shade.
    folded = np.where(alpha > 0.4, 1 - step(np.abs(aq[:, 0]) * 0.5, np.abs(aq[:, 0]) * 0.5 + 0.5, 1 - now.get('packed', 0.0)), 0.0)
    base = base * (1 - 0.6 * folded * (0.5 - 0.5 * np.cos(7 * np.pi * aq[:, 0] + 2 * aq[:, 1])))[:, None]
    bump = tap(normal, uv)
    n = n + (np.stack([-bump[:, 1], bump[:, 0], n[:, 2] * 0], 1) * (kind < 0.5)[:, None])
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    sun = np.asarray(sun, float) / np.linalg.norm(sun)
    ray = (p[t[at]] * share[..., None]).sum(1) - eye
    ray /= np.linalg.norm(ray, axis=1, keepdims=True)
    up = 0.5 + 0.5 * n[:, 2:3]
    # What the cloth lets through, as it reaches the film.
    through = (np.clip(-(n @ sun), 0, 1)[:, None] * GLOW + (1 - up) * SKY_GLOW) * 1.37 * (alpha > 0.4)[:, None]
    lit = base * (np.clip(n @ sun, 0, 1)[:, None] * SUN + up * SKY_LIGHT + (1 - up) * LAND_LIGHT + through)
    rough = 0.84 - 0.32 * np.clip(own[:, 0], 0, 1)
    lit += (mirrored(rough, np.clip(-(n * ray).sum(1), 0, 1), SHINE)[:, None]) * (up * SKY_LIGHT + (1 - up) * LAND_LIGHT)
    behind = SKY + (LAND - SKY) * step(0.0, 0.05, -ray[:, 2])[:, None]
    left = (keep[t[at]] * share).sum(1)[:, None]
    line = (kind > 0.5) & (kind < 2.5)
    there = line | holds(aq[:, 0], aq[:, 1], now.get('going', 0.0))
    image[rows[there], columns[there]] = np.where(line[:, None], behind + (base - behind) * left, lit)[there]
    # Smoothed over time as on the phone: each pixel is what lies in it, before the film.
    image = film(image.reshape(size[1], fine, size[0], fine, 3).mean((1, 3)))
    return Image.fromarray((image * 255 + 0.5).astype(np.uint8))


def shaded(own, prints, colour, alpha, livery, layout):
    """The colour of the cloth or the line: the pixel's half of M_DropCloth."""
    shade = own[:, 0:1] / 0.70
    main = LIVERIES[livery]
    band, block = prints[:, 1:2], prints[:, 2:3]
    dark = band if layout == 0 else block if layout == 1 else np.maximum(band, block)
    print_ = main + (GRAPHITE * 1.25 - main) * dark
    print_ = print_ + (PALE - print_) * own[:, 3:4]
    alpha = alpha[:, None]
    livery_ = main + (PALE - main) * own[:, 3:4]
    return np.where(alpha > 0.75, print_, np.where(alpha > 0.4, livery_, 1.0)) * colour * shade


def pictures(built, mask, normal, folder):
    os.makedirs(folder, exist_ok=True)
    braked = np.array([[14.0, -30, -6], [14.0, 30, -6]])
    left = np.array([[14.0, -30, 26], [14.0, 28, 57]])
    views = {
        'game': dict(eye=(-890, 0, 160), target=(0, 0, 140), fov=90),
        'front': dict(eye=(1000, 520, 230), target=(-20, 0, 360), fov=48),
        'top': dict(eye=(-620, 420, 1150), target=(-30, 0, 400), fov=48, layout=2, livery=1),
        'rear': dict(eye=(-560, 140, 300), target=(-120, 40, 400), fov=55),
        'near': dict(eye=(-260, -90, 110), target=(0, 10, 60), fov=55),
        'braked': dict(eye=(-890, 200, 200), target=(0, 0, 220), fov=62, hands=braked, layout=1, livery=2),
        'pull': dict(eye=(-890, -100, 200), target=(0, 0, 220), fov=62, hands=left, livery=3, layout=2),
        'far': dict(eye=(-2400, 600, 500), target=(0, 0, 300), fov=20, detail=1),
        'farther': dict(eye=(-6500, 1600, 900), target=(0, 0, 300), fov=9, detail=2),
    }
    for name, view in views.items():
        picture(built, mask, normal, **view).save(os.path.join(folder, name + '.jpg'), quality=93)
    frames = [picture(built, mask, normal, eye=(-890, 0, 160), target=(0, 0, 220), fov=80, size=(480, 400), out=o, packed=p) for o, p in ((0.25, 1), (0.7, 1), (1, 1), (1, .8), (1, .6), (1, .4), (1, .2), (1, 0))]
    line = Image.new('RGB', (480 * 4, 800))
    for i, f in enumerate(frames):
        line.paste(f, (480 * (i % 4), 400 * (i // 4)))
    line.save(os.path.join(folder, 'opening.jpg'), quality=92)


def write(built, mask, normal):
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'Canopy.mesh'), 'wb') as f:
        f.write(b'IVCN' + struct.pack('<3i', 1, built[0][0].shape[1], len(built)))
        for v, t in built:
            f.write(struct.pack('<2i', len(v), len(t)) + v.astype('<f4').tobytes() + t.astype('<i4').tobytes())
    Image.fromarray((np.clip(mask, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGBA').save(os.path.join(OUT, 'Canopy_mask.png'))
    small = normal.reshape(HIGH // 2, 2, WIDE // 2, 2, 3).mean((1, 3))
    small /= np.linalg.norm(small, axis=-1, keepdims=True)
    Image.fromarray(((small * 0.5 + 0.5) * 255 + 0.5).astype(np.uint8)).save(os.path.join(OUT, 'Canopy_normal.png'))


if __name__ == '__main__':
    made = build()
    print('triangles', ' / '.join(str(len(t)) for _, t in made), '; vertices', ' / '.join(str(len(v)) for v, _ in made), flush=True)
    sheets = paint()
    write(made, *sheets)
    if len(sys.argv) > 1:
        pictures(made, *sheets, sys.argv[1])
