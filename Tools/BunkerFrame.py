"""The aircraft bunker's frame: lintel, slanting beams, wing walls and jambs, cast as one body.

Its lines run from the middle of the lintel through the mitre and the landing down to the wing wall's end and are worked out once
(Lines); every face is hung between them, so that two faces that touch have the same corners and no gap or step can open between
them, at any level. Lengths in metres, in the bunker's own space (BunkerMeasures.py).
"""
import numpy as np

import BunkerMeasures as M
from BunkerCraft import UP, WASHED, unit
from BunkerSheets import GRASS, GRASS_V, TUFTS

#: How broad the edge round the opening and round the walls' ends is cut back.
CHAMFER = 0.12
#: The band over its breadth, from the opening's edge outward: a margin, the walls' panel, a margin.
SHARES = (0.0, 0.17, 0.81, 1.0)
#: A joint this broad runs round the panel on all four sides. It is drawn flush: cut in, its nearer sides would be hidden from below. It stops
#: short of the landing and of the wall's end by these shares of the wall's length.
GROOVE, PANEL_ENDS = 0.05, (0.045, 0.955)
#: How light each face is, 1 being the concrete's own: what looks into the opening keeps soot and dust that the rain washes off the rest.
TONE = dict(lintel=0.80, front=0.77, bevel=0.66, wall_bevel=0.72, margin=0.83, panel=0.98, groove=0.50, chamfer=0.92, end=0.80, side=0.62, under=0.80, face=0.72, jamb=0.72)
#: How much of a margin's light is left along the turf, which keeps it damp and lays its dust there.
TURFED = 0.80
#: The inner faces' outer half has kept more of its old lime wash up to here (m): whoever stands before it in the shade is seen. Its tone, and
#: over which share of the wall's length it sets in.
LIMED = dict(tone=1.0, high=(2.0, 3.2), along=(0.03, 0.33))
#: The bevel over lintel and beams counts as so far from where the streaks begin (m): on so narrow an edge they would look like teeth.
CREST = WASHED
#: How far the finish is shifted on the side of -Y (m).
OTHER_SIDE = 2.13
#: The lower beam behind the lintel, in the shade of it.
BEHIND = dict(tone=0.42, warm=0.16)
#: The narrow edge under lintel and beams is worn round: its light lies between its own and that of what looks this way.
ROUNDED = (0.45, 0, 0)
#: How much the lamps on the beams light the inner faces: at the jamb, and half way out.
LAMPLIGHT = (0.38, 0.16)


class Lines:
    """The frame's lines on the side of +Y, as the corners at the mitre, at the landing and along the wing wall."""

    def __init__(self, level):
        w = self.cut = CHAMFER if level == 0 else 0.0
        front, self.inner = M.PORTAL_FRONT, M.INNER_FRONT
        (jamb, kink), (soffit, low) = M.SECTION[1], M.SECTION[2]
        opening = np.array([(M.WING_INNER[0], kink), (soffit, low)])
        ahead = unit(opening[0] - opening[1])
        out = np.array([-ahead[1], ahead[0]])
        # A line w outside the opening's edge, met by the level lines at the landing and w over the lintel's edge.
        met = lambda corner, z: corner + out * w + ahead * ((z - corner[1] - out[1] * w) / ahead[1])  # noqa: E731
        end = M.WING_END - w
        top = float(M.wing_top(end))
        landing, mitre = M.beam_edge()
        self.along = np.array({0: (0.0, PANEL_ENDS[0], 0.33, 0.66, PANEL_ENDS[1], 1.0), 1: (0.0, 0.5, 1.0), 2: (0.0, 1.0)}[level])
        wall = lambda a, b: np.asarray(a, float) + (np.asarray(b, float) - np.asarray(a, float)) * self.along[:, None]  # noqa: E731
        splay = (jamb - M.WING_INNER[0]) / (front - self.inner)
        self.a_mitre, self.b_mitre, self.c_mitre, self.d_mitre = np.array([front - w, soffit, low]), np.array([front, *met(opening[1], low + w)]), np.array([front, *M.MITRE]), mitre
        self.a = wall((front - w, M.WING_INNER[0] + splay * w, kink), (end, M.WING_INNER[1], top - w))
        self.b = wall((front, *met(opening[0], kink)), (end, M.WING_INNER[1] + w, top))
        self.c = wall((front, M.WING_OUTER[0], kink), (end, M.WING_OUTER[1], top))
        self.d = wall(landing, (end, M.WING_OUTER[1] + M.BEVEL_WING, top - M.BEVEL_WING))
        # The outer edge goes on under the turf, and at the wall's end down to the ground.
        self.t_mitre = mitre + (-0.7, 0, -0.35)
        self.t = wall(landing + (-0.25, 0.05, -1.3), (end, M.WING_OUTER[1] + M.BEVEL_WING + 0.03, -0.3))
        self.foot = wall((front - w, M.WING_FOOT[0], 0), (end, M.WING_FOOT[1], 0))
        self.back_mitre, self.back_landing = np.array([self.inner, soffit, low]), np.array([self.inner, jamb, kink])

    def band(self, first, last):
        """Lines at SHARES between two lines (or corners) of the band."""
        return np.stack([first + (last - first) * share for share in SHARES], -2)


def frame(shell, level):
    """All of it on both sides; what is made for +Y is mirrored."""
    line = Lines(level)
    lintel(shell, line, level)
    behind(shell, line, level == 0)
    for s in (1, -1):
        side = np.array([1, s, 1])
        beam(shell, line, side, level)
        rake(shell, line, side, level)
        inner_face(shell, line, side, level)
        wall_end(shell, line, side, level)
        if level < 2:
            stripes(shell, s, level == 0)


def flat_uv(points):
    """The sheet's place on what stands upright across the hall: one with the next over every joint."""
    return np.stack([points[..., 1], -points[..., 2]], -1)


def fallen(points):
    """How far down the wing wall's top a place lies from the beam's landing (m)."""
    return np.maximum(points[..., 0] - M.PORTAL_FRONT, 0) * np.hypot(1.0, (M.WING_TOP - M.WING_LOW) / (M.WING_END - M.WING_LEVEL))


def raked_uv(points):
    """On the wing walls' tops: it goes on from the beam's front, down the slope."""
    down = (points[..., 0] - M.PORTAL_FRONT) * np.hypot(1.0, (M.WING_TOP - M.WING_LOW) / (M.WING_END - M.WING_LEVEL))
    return np.stack([points[..., 1], down - M.WING_TOP], -1)


def long_uv(points):
    """On what runs along the hall; shifted on the side of -Y, so that no mark of the one wall comes again on the other."""
    return np.stack([points[..., 0] + np.where(points[..., 1] < 0, OTHER_SIDE, 0.0), -points[..., 2]], -1)


def edge_uv(points):
    """On narrow edges: along them, and across."""
    run = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(points[:, 0], axis=0), axis=1))])
    wide = np.linalg.norm(points - points[:, :1], axis=-1)
    return np.stack([np.broadcast_to(run[:, None], wide.shape), wide], -1)


def crest(points):
    """How far a place on the front lies under the band's upper edge."""
    (side, high), landing = M.MITRE, M.WING_OUTER[0]
    return np.interp(np.abs(points[..., 1]), [side, landing], [M.LINTEL_TOP, M.WING_TOP]) - points[..., 2]


def lintel(shell, line, level):
    near = level == 0
    parts = np.linspace(1, -1, (9, 3, 2)[level])
    across = lambda corner: np.stack([corner * (1, 0, 1) + (0, corner[1] * k, 0) for k in parts])  # noqa: E731
    a, b, c, d, t = (across(corner) for corner in (line.a_mitre, line.b_mitre, line.c_mitre, line.d_mitre, line.t_mitre))
    front = line.band(b, c)
    shell.sheet(front, (1, 0, 0), flat_uv(front), crest(front), tone=TONE['lintel'], paint='cast')
    if near:
        cut = np.stack([a, b], 1)
        shell.sheet(cut, (1, 0, -1), flat_uv(cut), 2.0, tone=TONE['lintel'], round_to=ROUNDED, paint='cast')
    over = np.stack([c, d], 1)
    shell.sheet(over, (1, 0, 1), flat_uv(over), CREST, tone=np.array([TONE['bevel'], TONE['bevel'] * 1.25]), run=0, paint='cast')
    under = np.stack([d, t], 1)
    shell.sheet(under, (0, 0, 1), flat_uv(under), 0.0, tone=0.5, run=0, paint='cast')
    soffit = np.stack([a, across(line.back_mitre)], 1)
    shell.sheet(soffit, (0, 0, -1), np.stack([soffit[..., 1], soffit[..., 0]], -1), None, tone=TONE['under'], run=0, paint='cast')


def beam(shell, line, side, level):
    """A slanting beam: its front in one plane with the lintel's, its bevel along the hill, the splay under it."""
    parts = np.linspace(0, 1, 3 if level == 0 else 2)
    down = lambda low, high: np.stack([low + (high - low) * k for k in parts]) * side  # noqa: E731
    a, b, c, d, t = down(line.a[0], line.a_mitre), down(line.b[0], line.b_mitre), down(line.c[0], line.c_mitre), down(line.d[0], line.d_mitre), down(line.t[0], line.t_mitre)
    front = line.band(b, c)
    shell.sheet(front, (1, 0, 0), flat_uv(front), crest(front), tone=TONE['front'], paint='cast')
    over = np.stack([c, d], 1)
    shell.sheet(over, (1, side[1], 1), flat_uv(over), CREST, tone=np.array([TONE['bevel'], TONE['bevel'] * 1.25]), run=0, paint='cast')
    under = np.stack([d, t], 1)
    shell.sheet(under, (0, side[1], 1), flat_uv(under), 0.3, tone=0.5, run=0, paint='cast')
    splay = np.stack([a, down(line.back_landing, line.back_mitre)], 1)
    shell.sheet(splay, (0.4, -side[1], -1), np.stack([splay[..., 1], splay[..., 0]], -1), None, tone=TONE['under'], warm=LAMPLIGHT[0], run=0, paint='cast')
    if level == 0:
        cut = np.stack([a, b], 1)
        shell.sheet(cut, (1, -side[1], -1), flat_uv(cut), 2.0, tone=TONE['front'], round_to=ROUNDED, warm=0.12, paint='cast')


def behind(shell, line, near):
    """The lower beam behind the lintel, which hides the gate's slot."""
    back = M.PORTAL_BACK
    side, low = M.INNER_BEAM
    parts = np.linspace(1, -1, 7 if near else 2)
    foot = np.array([line.inner, side, low])
    more = dict(tone=BEHIND['tone'], warm=BEHIND['warm'], paint='cast', run=0)
    across = lambda corner: np.stack([corner * (1, 0, 1) + (0, corner[1] * k, 0) for k in parts])  # noqa: E731
    face = np.stack([across(line.back_mitre), across(foot)], 1)
    shell.sheet(face, (1, 0, 0), flat_uv(face), None, **more)
    under = np.stack([across(foot), across(foot) * (0, 1, 1) + (back, 0, 0)], 1)
    shell.sheet(under, (0, 0, -1), np.stack([under[..., 1], under[..., 0]], -1), None, **more)
    for s in (1, -1):
        turn = np.array([1, s, 1])
        landing, mitre, low_ = (corner * turn for corner in (line.back_landing, line.back_mitre, foot))
        face = np.array([[landing, landing], [mitre, low_]])
        shell.sheet(face, (1, 0, 0), flat_uv(face), None, **more)
        under = np.array([[landing, landing * (0, 1, 1) + (back, 0, 0)], [low_, low_ * (0, 1, 1) + (back, 0, 0)]])
        shell.sheet(under, (0, -s, -1), np.stack([under[..., 1], under[..., 0]], -1), None, **more)
        if near:
            rear = np.array([[landing, landing], [mitre, low_]]) * (0, 1, 1) + (back, 0, 0)
            shell.sheet(rear, (-1, 0, 0), flat_uv(rear), None)
    if near:
        rear = np.stack([across(line.back_mitre), across(foot)], 1) * (0, 1, 1) + (back, 0, 0)
        shell.sheet(rear, (-1, 0, 0), flat_uv(rear), None)


def rake(shell, line, side, level):
    """The top of a wing wall: two margins round a panel, and the bevel along the turf."""
    band = line.band(line.b, line.c) * side
    out = (0.5, 0, 1)
    turfed = np.array([1.0, TURFED])
    # Under the landing the wet gathers and leaves its dirt.
    wash = np.where(line.along < 1e-6, 0.72, 1.0)[:, None]
    more = dict(run=0, paint='cast')
    if level == 2:
        shell.sheet(band[:, ::3], out, raked_uv(band[:, ::3]), fallen(band[:, ::3]), tone=(TONE['margin'] + TONE['panel']) / 2, **more)
    elif level == 1:
        for first, name in enumerate(('margin', 'panel', 'margin')):
            part = band[:, first:first + 2]
            shell.sheet(part, out, raked_uv(part), fallen(part), tone=TONE[name] * (turfed if first == 2 else 1.0), **more)
    else:
        for part, dust in ((band[:, 0:2], 1.0), (band[:, 2:4], turfed)):
            shell.sheet(part, out, raked_uv(part), fallen(part), tone=TONE['margin'] * wash * dust, **more)
        for part, dirt in ((band[0:2, 1:3], wash[0:2]), (band[-2:, 1:3], wash[-2:])):
            shell.sheet(part, out, raked_uv(part), fallen(part), tone=TONE['margin'] * dirt, **more)
        panel(shell, band[1:-1, 1:3], out, more)
    bevel = np.stack([line.c, line.d], 1) * side
    shell.sheet(bevel, (0.2, side[1], 1), raked_uv(bevel), fallen(bevel), tone=np.array([TONE['wall_bevel'], TONE['wall_bevel'] * 0.85]) * wash, **more)
    flank = np.stack([line.d, line.t], 1) * side
    shell.sheet(flank, (0, side[1], 0), long_uv(flank), flank[:, :1, 2] - flank[..., 2], tone=TONE['side'], paint='cast')


def panel(shell, rim, out, more):
    """The panel within its rim (places down the wall, by its two sides), and the joint round it."""
    down, across = unit(rim[-1, 0] - rim[0, 0]) * GROOVE, unit(rim[0, 1] - rim[0, 0]) * GROOVE
    field = rim + np.stack([across, -across])
    field[0] += down
    field[-1] -= down
    lay = lambda points, tone: shell.sheet(points, out, raked_uv(points), fallen(points), tone=tone, **more)  # noqa: E731
    lay(field, TONE['panel'])
    for k in (0, 1):
        lay(np.stack([rim[:, k], field[:, k]], 1), TONE['groove'])
    for k in (0, -1):
        lay(np.stack([rim[k], field[k]]), TONE['groove'])


def inner_face(shell, line, side, level):
    """What looks into the opening: the jamb, then the wing wall's inner face out to its end, and the edge above it."""
    rises = np.array({0: (0.0, 0.10, 0.45, 1.0), 1: (0.0, 1.0), 2: (0.0, 1.0)}[level])
    up = lambda foot, top: (foot[:, None] + (top - foot)[:, None] * rises[:, None]) * side  # noqa: E731
    lamp = np.interp(line.along, [0, 0.5, 1], [*LAMPLIGHT, 0.0])[:, None]
    face = up(line.foot, line.a)
    limed = (1 - M.smooth(*LIMED['high'], face[..., 2])) * M.smooth(*LIMED['along'], line.along)[:, None]
    tone = TONE['face'] + (LIMED['tone'] - TONE['face']) * limed
    shell.sheet(face, (0, -side[1], 0), long_uv(face), (line.a[:, 2] + line.cut)[:, None] - face[..., 2], tone=tone, warm=lamp * (0.45 + 0.55 * rises), paint='cast', smooth=True)
    back = np.array([line.inner, M.SECTION[0, 0], 0.0])
    jamb = up(np.stack([back, line.foot[0]]), np.stack([line.back_landing, line.a[0]]))
    shell.sheet(jamb, (0.3, -side[1], 0), long_uv(jamb), M.WING_TOP - jamb[..., 2], tone=TONE['jamb'], warm=LAMPLIGHT[0] * (0.45 + 0.55 * rises), paint='cast')
    deep = up(np.stack([back * (0, 1, 1) + (M.PORTAL_BACK, 0, 0), back]), np.stack([line.back_landing * (0, 1, 1) + (M.PORTAL_BACK, 0, 0), line.back_landing]))
    shell.sheet(deep, (0, -side[1], 0), long_uv(deep), M.WING_TOP - deep[..., 2], tone=TONE['jamb'] * 0.9, warm=LAMPLIGHT[0] * (0.45 + 0.55 * rises), paint='cast')
    if level == 0:
        cut = np.stack([line.a, line.b], 1) * side
        shell.sheet(cut, (0.2, -side[1], 1), edge_uv(cut), 0.0, tone=TONE['chamfer'], edge=True, warm=lamp * 0.5, run=0, paint='cast')


def wall_end(shell, line, side, level):
    """The wing wall's end, as broad as the wall, down to the ground; near by its edges are cut back as the others are."""
    w, x = line.cut, M.WING_END
    head = np.concatenate([line.band(line.b[-1], line.c[-1]), [line.d[-1]]])
    face = head.copy()
    face[:, 0], face[:, 2] = x, head[:, 2] - (w + float(M.wing_top(x - w)) - M.WING_LOW if w else 0.0)
    if level == 2:
        head, face = head[[0, 3, 4]], face[[0, 3, 4]]
    foot = face * (1, 1, 0)
    rises = np.array((0.0, 0.18, 1.0) if level == 0 else (0.0, 1.0))
    end = (foot[:, None] + (face - foot)[:, None] * rises[:, None]) * side
    # The sheet goes on over the edge from the wall's top.
    lay = lambda points: np.stack([points[..., 1], float(raked_uv(np.array([M.WING_END, 0, 0]))[1]) + M.WING_LOW - points[..., 2]], -1)  # noqa: E731
    more = dict(tone=TONE['end'], paint='cast')
    shell.sheet(end, (1, 0, 0), lay(end), M.WING_LOW - end[..., 2], **more)
    if level:
        return
    top = np.stack([head, face], 1) * side
    shell.sheet(top, (1, 0, 1), lay(top), 0.0, tone=TONE['chamfer'], edge=True, run=0, paint='cast')
    inner, outer = line.a[-1], line.d[-1]
    upright = np.array([[inner * (1, 1, 0), foot[0]], [inner, face[0]]]) * side
    shell.sheet(upright, (1, -side[1], 0), flat_uv(upright), M.WING_LOW - upright[..., 2], tone=TONE['chamfer'], edge=True, paint='cast')
    corner = np.array([[head[0], head[0]], [inner, face[0]]]) * side
    shell.sheet(corner, (1, -side[1], 1), flat_uv(corner), 0.1, tone=TONE['chamfer'], edge=True, paint='cast')
    last = np.array([[line.t[-1], foot[-1] - (0, 0, 0.3)], [outer, face[-1]]]) * side
    shell.sheet(last, (1, side[1], 0), flat_uv(last), M.WING_LOW - last[..., 2], tone=TONE['side'], paint='cast')


#: The stripes on both inner faces: from X to X, how many bars, how far each leans, and the lines they are painted between (z at both ends),
#: over the players' heads: a dark figure is lost before a black bar.
STRIPES = dict(x=(1.6, 7.5), bars=7, lean=1.1, high=(3.7, 3.3), low=(2.1, 2.1))


def stripes(shell, s, near):
    """Old paint: each corner says how far across its bar and how far up it is, so that the look can wear it off from the edges."""
    start, stop = STRIPES['x']
    lamp = lambda x, z: np.interp((x - M.WING_LEVEL) / (M.WING_END - M.WING_LEVEL), [0, 0.5, 1], [*LAMPLIGHT, 0.0]) * (0.45 + 0.55 * z / M.wing_top(x))  # noqa: E731
    wide = (stop - start - STRIPES['lean']) / STRIPES['bars']
    lift = 0.012 if near else 0.05
    for bar in range(STRIPES['bars']):
        low = start + STRIPES['lean'] + wide * np.array([bar, bar + 1.0])
        points = np.empty((2, 2, 3))
        for up, (x, line) in enumerate(((low, STRIPES['low']), (low - STRIPES['lean'], STRIPES['high']))):
            z = np.interp(x, STRIPES['x'], line)
            points[:, up] = np.column_stack([x, s * (M.wing_inner(x, z) - lift), z])
        shell.sheet(points, (0, -s, 0), long_uv(points), M.wing_top(points[..., 0]) - points[..., 2], tone=TONE['face'], paint='old yellow' if bar % 2 == 0 else 'old black', warm=lamp(points[..., 0], points[..., 2]),
                    run=np.array([[0.0, 0.0], [1.0, 1.0]]), away=np.array([[0.0, 1.0], [0.0, 1.0]]), blocks=False)


#: Tufts over the lintel's edge, about a third of its length and nowhere evenly: the middle (Y), which tuft of the sheet (TUFTS), how much
#: higher than there, and how far its blades lean out over the edge (m, 0: hardly).
LAPPING = ((14.75, 2, 1.1, 0.12), (14.2, 1, 0.8, 0), (11.35, 0, 0.75, 0.06), (9.2, 2, 1.0, 0.15), (6.95, 1, 1.15, 0), (6.5, 0, 0.8, 0.09), (3.25, 2, 0.8, 0.07), (2.65, 1, 1.0, 0.13),
           (0.7, 0, 0.9, 0), (-2.35, 2, 1.05, 0.10), (-2.9, 0, 0.7, 0), (-5.75, 1, 0.8, 0.14), (-8.1, 2, 1.15, 0), (-8.7, 1, 0.85, 0.08), (-10.4, 0, 1.0, 0.11), (-12.95, 1, 1.05, 0), (-14.5, 2, 0.9, 0.13))
#: And what has taken root in the joint at the inner faces' feet (X) and before the walls' ends (Y), by the same tufts and heights.
ROOTED = ((3.85, 2, 0.65), (4.4, 0, 0.5), (8.3, 0, 0.6), (10.55, 2, 0.8), (11.15, 1, 0.6))
BEFORE_ENDS = ((20.45, 1, 0.7), (22.0, 2, 0.9), (22.55, 0, 0.75), (23.3, 1, 0.8))


def fringe(wire):
    """Grass on clear cards at the frame's edges: over the lintel, at the feet of the inner faces and before the walls' ends."""
    _, corner = M.beam_edge()
    for k, (y, cell, high, lean) in enumerate(LAPPING):
        # It grows behind the edge and leans out over it: rooted before it, on the bevel, it hung on the concrete as a dark clump.
        root = np.array([corner[0] - 0.02 - 0.03 * (k % 3), y, M.LINTEL_TOP - 0.04])
        tuft(wire, root, (0, 1, 0), cell, UP * GRASS[1] * high + (0.06 + lean, 0, 0), (0.5, 0, 0.9), k % 2)
    for s in (1, -1):
        for k, (x, cell, high) in enumerate(ROOTED):
            x += 0.9 * (s < 0) * (1 if k < 3 else -0.5)
            tuft(wire, np.array([x, s * (float(M.wing_inner(x, 0.0)) - 0.02), -0.02]), (1, 0, 0), cell, UP * GRASS[1] * high - (0, 0.05 * s, 0), (0, -0.4 * s, 0.9), k % 2)
        for k, (y, cell, high) in enumerate(BEFORE_ENDS):
            tuft(wire, np.array([M.WING_END + 0.02, s * y + 0.25 * (s < 0), -0.02]), (0, 1, 0), cell, UP * GRASS[1] * high + (0.08, 0, 0), (0.5, 0, 0.9), k % 2)


def tuft(wire, root, way, cell, tip, out, turned):
    """One tuft of the sheet on a card of its own: the middle of its foot, the way it is broad, and where its blades' tips lie from there."""
    (u0, u1), (tips, foot) = TUFTS[cell], (GRASS_V[0], GRASS_V[1] - 0.002)
    half = unit(way) * (u1 - u0) * GRASS[0] / 2
    if turned:
        u0, u1 = u1, u0
    points = np.array([root - half, root + half, root + half + tip, root - half + tip])
    wire.add(points, unit(out), unit(way), [(u0, foot), (u1, foot), (u1, tips), (u0, tips)], np.full((4, 2), 4.0), (1, 1, 1, 1), 0, [(0, 1, 2), (0, 2, 3)])
