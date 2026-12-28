"""The airframe of the drop's transport (BuildDrop.py): its skin, wings, engines and tail, the ramp cut out of its belly,
and the paint all its parts share. DropHold.py is its inside, DropWorks.py what moves on it.

Centimetres; x forward, y to the right, z up, the origin the middle of its body. One half (y >= 0) is modelled and reflected.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import GameMark  # noqa: E402
import VehicleCraft as craft  # noqa: E402
from ItemModeller import Part, Stuff, disc, line, mixed, poly, rect, ring  # noqa: E402
from VehicleCraft import Vehicle, noise, run_down, spread, step  # noqa: E402

#: Three coats and no more: graphite above, a pale belly that the sky's light does not leave black from below, and signal
#: amber on what sticks out (the tips of wings and tail and a band round the body), set off by chalk.
GREY = (0.348, 0.362, 0.375)
UNDER = (0.600, 0.612, 0.618)
SIGNAL = (0.745, 0.470, 0.125)
PALE = (0.700, 0.708, 0.690)
#: Its nose cover, its propellers, and what is written on it.
CHARCOAL = (0.232, 0.244, 0.258)
BLACK = (0.115, 0.120, 0.126)
STENCIL = (0.118, 0.127, 0.137)
#: What warns: the propellers' plane and tips, the edges of doors that stand open.
AMBER = (0.690, 0.490, 0.150)
WARNING = (0.560, 0.170, 0.110)
#: The noses of wings, tail and engines, warmed against ice: metal gone dull.
BARE = (0.560, 0.575, 0.585)
SLATE = (0.185, 0.200, 0.207)
MINT = (0.300, 0.700, 0.575)
SEAM = (0.080, 0.084, 0.085)
#: Where sheets, doors and hatches meet outside: lighter than a seam within, or from the ground the aircraft looks drawn with a pen.
JOINT = (0.140, 0.144, 0.142)

SKIN = Stuff('airframe', GREY)
BELLY = Stuff('airframe', UNDER)
TIPS = Stuff('airframe', SIGNAL, soiled=0.2)
CHALK = Stuff('airframe', PALE, soiled=0.12)
PATCH = Stuff('airframe', CHARCOAL)
COVER = Stuff('airframe', CHARCOAL, smooth=1.0)
DARK_SKIN = Stuff('airframe', SLATE)
GLASS = Stuff('cockpit', (0.085, 0.120, 0.150))
VOID = Stuff('void', (0.024, 0.024, 0.025))
STEEL = Stuff('airframe', (0.500, 0.505, 0.500), bright=1.0)
LAMP_GLASS = Stuff('airframe', (0.900, 0.915, 0.880), bright=1.0)

#: Half the wing's reach, and the height of its middle where it leaves the body.
REACH, WING = 1422.0, 112.0
#: The propellers' hubs, the inner and the outer one on the right; half the side of the square their blur is drawn on, a little past the blades' tips.
HUBS, SWEEP = ((422.0, 388.0, 68.0), (404.0, 730.0, 68.0)), 166.0
#: How deep the slab is that the blades sweep.
BLADE_BROAD = 26.0
#: As the game's code has them (IronveilDeparture.h): the hold's floor, the ramp's hinge, length and lie when it is shut, and the ground.
FLOOR, HINGE, RAMP, SHUT, GROUND = -142.0, -380.0, 440.0, -17.0, -236.0
#: The opening the ramp closes: back to front, and half its breadth.
MOUTH, MOUTH_HALF = (-801.0, HINGE), 114.0
#: The ramp's thickness from its hinge to its lip, by the way along it: let down, its skin has to clear the tarmac.
RAMP_DEEP = ((0, 26.0), (100, 29.0), (200, 30.0), (300, 24.0), (380, 12.0), (440, 0.3))
#: The hold's round windows, their middles along the body, and their height.
WINDOWS, WINDOW_HIGH = (516.0, 342.0, 168.0, -6.0, -180.0), 44.0
#: Where the wheels stand: the main ones in pairs behind each other, half the gap between them, off the middle; the nose's.
MAIN_AT, MAIN_OUT, NOSE_AT = 72.0, 192.0, 812.0
#: From here on the nose is the cover over the radar.
CONE = 1049.0
#: The middle of the names at the sides, along the body and up.
NAMES = 456.0, -17.0
#: Where the belly's coat ends at the sides, from the nose to the tail: (along the body, up).
WATERLINE = [(1125, -48), (1049, -52), (940, -56), (800, -58), (-380, -58), (-560, -34), (-800, 24), (-960, 66), (-1060, 90), (-1175, 110)]
#: The band round the body, behind the wing: its middle, half its breadth, and that of the chalk at each side of it.
BAND, BAND_HALF, BAND_EDGE = -280.0, 54.0, 14.0
#: From here out the tips of the wing, the tailplane and the fin are amber; before it a strip of chalk, so broad.
WING_TIP, TAIL_TIP, FIN_TIP = (1122.0, 62.0), (352.0, 34.0), (508.0, 18.0)
#: The panel of the wing that is not the same on both sides, between two of its sections, and the middle of what is painted on it.
WING_PANEL, WING_SIGN, WING_SIGN_HALF = (742.0, 1120.0), 932.0, 112.0


# ---------------------------------------------------------------------------------------------------------------------
# Coats.

def coat_airframe(stuff, field, height):
    """
    Matt paint on riveted sheet: chalked on top, grimy in the seams and run down from them, bare at its worn edges.
    `soiled` is how greasy it is, `bright` how much of it is bare metal, `kept` how little its edges are rubbed.
    """
    # Both sides alike, or the wing's two panels would not match what is round them.
    p, more = np.abs(field.points * [0, 1, 0]) + field.points * [1, 0, 1], stuff.more
    broad, mid, small = noise(p, 380, 3, 2), noise(p, 70, 4), noise(p, 9, 5)
    seam = np.clip(-height * 1.4, 0, 1)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.965 + 0.055 * broad + 0.035 * (mid - 0.5) + 0.02 * (small - 0.5))[..., None]
    # Sheets are not all of one age.
    plate = np.floor(p[..., 0] / 148.0) * 3.1 + np.floor((p[..., 1] + 900) / 131.0) * 1.7 + np.floor((p[..., 2] + 900) / 97.0) * 2.3
    color = color * (0.984 + 0.032 * (np.sin(plate * 12.9898) * 43758.5453 % 1.0))[..., None]
    # The sun chalks what lies open to it.
    grey = color.mean(-1, keepdims=True)
    color = mixed(color, color * 0.86 + grey * 0.10 + 0.034, np.clip(field.sky - 0.55, 0, 1) * (0.5 + 0.7 * broad))
    soiled = more.get('soiled', 0.0)
    streak = run_down(seam * step(0.42, 0.72, noise(p, 24, 6)), field, 34.0) * (0.4 + 0.6 * noise(p, (3.0, 3.0, 60.0), 7, 2))
    grime = np.clip(0.30 * spread(seam, field, 1.6) * (0.35 + 0.8 * mid) + 0.34 * np.clip(streak, 0, 1) + 0.40 * np.clip(field.crevice, 0, 1) * (0.5 + small) + soiled * (0.20 + 0.55 * step(0.35, 0.85, mid)), 0, 0.8)
    color = mixed(color, color * np.array((0.50, 0.47, 0.43)), grime)
    # Paint is rubbed off along the edges, first to a pale primer, then to the metal; the flats of a rounded shape have none.
    rub = np.clip((field.rub - 0.95) / 0.55, 0, 1) * (0.45 + 0.9 * small) * (1 - more.get('kept', 0.0))
    color = mixed(color, np.array((0.66, 0.67, 0.64)), step(0.45, 0.70, rub) * 0.75)
    bare = np.clip(step(0.72, 0.90, rub) + more.get('bright', 0.0) * 0.7, 0, 1)
    rough = 0.52 + 0.12 * (mid - 0.5) + 0.22 * grime - 0.14 * bare - 0.16 * more.get('smooth', 0.0)
    return color, rough, 0.35 * bare, 0.03 * (small - 0.5) * grime


def coat_cockpit(stuff, field, height):
    """Cockpit glass seen from outside: dark, paler toward its foot where it mirrors the ground's haze, a sheen across it."""
    p = field.points
    lift = np.clip((p[..., 2] - 40) / 130, 0, 1)
    sheen = step(0.45, 0.62, noise(p, (90.0, 400.0, 30.0), 8, 1))
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (1.35 - 0.55 * lift + 0.55 * sheen)[..., None]
    return color, np.full(field.a.shape, 0.12), np.zeros(field.a.shape), np.zeros(field.a.shape)


def coat_rubber(stuff, field, height):
    """A tyre's rubber: charcoal, greyed and scuffed where it runs, dusty in its grooves."""
    p = field.points
    mid, small = noise(p, 11, 21), noise(p, 2.2, 22)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.85 + 0.25 * mid + 0.12 * (small - 0.5))[..., None]
    dust = np.clip(np.clip(-height * 0.7, 0, 1) * 0.8 + 0.30 * step(0.45, 0.85, mid), 0, 1)
    return mixed(color, np.array((0.36, 0.335, 0.30)), dust * 0.36), 0.84 + 0.08 * dust, np.zeros(field.a.shape), 0.02 * (small - 0.5)


craft.COATS.update(airframe=coat_airframe, cockpit=coat_cockpit, rubber=coat_rubber)


# ---------------------------------------------------------------------------------------------------------------------
# Helpers.

def dots(points, every, r):
    """Rivets: discs along a line, `every` centimetres."""
    points = np.asarray(points, float)

    def far(a, b):
        out, start = np.full(a.shape, 1e9), 0.0
        for p, q in zip(points[:-1], points[1:]):
            along = q - p
            length = max(float(np.hypot(*along)), 1e-6)
            run = np.clip(((a - p[0]) * along[0] + (b - p[1]) * along[1]) / length, 0, length)
            run = np.clip(np.round((run + start) / every) * every - start, 0, length)
            out = np.minimum(out, np.hypot(a - p[0] - run / length * along[0], b - p[1] - run / length * along[1]))
            start += length
        return out - r
    return far


def sheets(chart, lines, width=1.7, depth=0.35, rivets=True):
    """Where one sheet of the skin ends and the next begins: a groove, darker than the paint, a row of rivets at each side."""
    for points in lines:
        points = np.asarray(points, float)
        chart.cut(line(points, width), depth, 1.6).ink(line(points, width * 0.6), JOINT, 0.45, 0.0)
        if rivets:
            ahead = points[-1] - points[0]
            side = np.array([-ahead[1], ahead[0]]) / max(np.hypot(*ahead), 1e-6) * 4.2
            for sign in (-1, 1):
                chart.ink(dots(points + side * sign, 9.0, 0.75), SEAM, 0.24, 0.0)


def hatch(chart, shape, width=1.6, depth=0.6):
    """A cover's or a door's edge."""
    chart.cut(lambda a, b: np.abs(shape(a, b)) - width / 2, depth, 1.6).ink(lambda a, b: np.abs(shape(a, b)) - width * 0.4, JOINT, 0.80, 0.0)


def amber_band(chart, middle, along=1.0):
    """The amber band round the body where it crosses a chart: at `middle` on its a."""
    half = BAND_HALF * along
    chart.lay(rect(middle - half, -20, middle + half, 700), CHALK).lay(rect(middle - half + BAND_EDGE, -20, middle + half - BAND_EDGE, 700), TIPS)


def amber_tip(faces, start, strip, far=2000.0):
    """The amber end of a wing or fin from `start` on up its chart, a strip of chalk before it."""
    faces.skin.lay(rect(-900, start - strip, 900, far), CHALK).lay(rect(-900, start, 900, far), TIPS)
    faces.end.stuff = TIPS


def curve(keys, at):
    """A smooth line through keys (x, value) that never overshoots them."""
    x, y = np.asarray(sorted(keys), float).T
    slope = np.diff(y) / np.diff(x)
    lean = np.r_[slope[0], np.where(slope[:-1] * slope[1:] > 0, 2 * slope[:-1] * slope[1:] / np.where(slope[:-1] + slope[1:] == 0, 1, slope[:-1] + slope[1:]), 0), slope[-1]]
    at = np.clip(np.asarray(at, float), x[0], x[-1])
    i = np.clip(np.searchsorted(x, at, 'right') - 1, 0, len(x) - 2)
    h = x[i + 1] - x[i]
    t = (at - x[i]) / h
    return y[i] * (1 + 2 * t) * (1 - t) ** 2 + lean[i] * h * t * (1 - t) ** 2 + y[i + 1] * t * t * (3 - 2 * t) + lean[i + 1] * h * t * t * (t - 1)


def aerofoil(chord, thick, count=6, camber=0.025):
    """A wing's section from its trailing edge over the top to the nose and back below: (back from the nose, up)."""
    x = (1 - np.cos(np.linspace(0, np.pi, count + 1))) / 2
    half = 5 * thick * (0.2969 * np.sqrt(x) - 0.1260 * x - 0.3516 * x ** 2 + 0.2843 * x ** 3 - 0.1036 * x ** 4)
    mean = 4 * camber * x * (1 - x)
    top, low = np.stack([x, mean + half], 1)[::-1], np.stack([x, mean - half * 0.85], 1)[1:-1]
    return np.concatenate([top, low]) * chord


def foil(model, sections, stuff, upright=False, **more):
    """
    A wing, tail or fin through sections of (reach, nose x, chord, thickness as a share, height). On its chart a is 0 at the
    nose, below zero over the top (a fin's outside) and above it underneath; b runs out to the tip.
    """
    rings = []
    for reach, nose, chord, thick, high in sections:
        flat = aerofoil(chord, thick, camber=0.0 if upright else 0.025)
        x, up, out = nose - flat[:, 0], flat[:, 1], np.full(len(flat), float(reach))
        rings.append(np.stack([x, high + up, out], 1) if upright else np.stack([x, out, high + up], 1))
    return model.loft(np.array(rings), stuff, crease=40.0, caps=(False, True), **more)


def shut_place(along, deep):
    """Where a spot of the shut ramp lies, `along` it from the hinge and `deep` under its top: (x, z)."""
    c, s = np.cos(np.radians(-SHUT)), np.sin(np.radians(-SHUT))
    return HINGE - along * c - deep * s, FLOOR + along * s - deep * c


# ---------------------------------------------------------------------------------------------------------------------
# The plane.

class Body:
    """The body's skin: a half section at any x, from the middle of the roof (0) round to the middle of the belly (1)."""
    ROOF = [(1125, -23), (1121, -7), (1108, 16), (1085, 34), (1049, 49), (1005, 62), (972, 76), (925, 116), (880, 147), (820, 166), (740, 174), (600, 176), (-420, 176), (-800, 168), (-1000, 156), (-1130, 140), (-1175, 118)]
    #: Behind the hinge the belly is the shut ramp's skin.
    KEEL = [(1125, -39), (1121, -55), (1108, -78), (1085, -97), (1049, -113), (1005, -127), (940, -147), (860, -160), (800, -164), (600, -168), (-300, -168)] + [shut_place(d, t) for d, t in RAMP_DEEP] + [(-1000, 60), (-1130, 93), (-1175, 104)]
    SIDE = [(1125, 8), (1121, 24), (1108, 47), (1085, 66), (1049, 82), (1005, 106), (940, 136), (870, 153), (800, 161), (640, 168), (-380, 168), (-600, 161), (-800, 140), (-1000, 88), (-1130, 44), (-1175, 10)]
    #: How square its upper half is and its lower: flat underneath where the ramp lies in it.
    SQUARE = [(1049, 2.0), (985, 2.2), (900, 2.5), (800, 2.9), (640, 3.3), (-400, 3.3), (-800, 2.8), (-1175, 2.1)]
    FLAT = [(1049, 2.0), (985, 2.2), (900, 2.5), (800, 2.9), (640, 3.3), (-200, 3.4), (-380, 4.0), (-800, 6.5), (-1000, 4.4), (-1175, 2.4)]
    #: The chart's width: the way round half the body at its widest.
    ROUND = 545.0

    def outline(self, x):
        """Finely round half the body: how far, as a share of the way, and y and z there."""
        roof, keel, side, square, flat = (float(curve(k, x)) for k in (self.ROOF, self.KEEL, self.SIDE, self.SQUARE, self.FLAT))
        turn = np.linspace(np.pi / 2, -np.pi / 2, 801)
        c, s = np.cos(turn), np.sin(turn)
        power = np.where(s > 0, 2 / square, 2 / flat)
        y = side * np.abs(c) ** power
        z = (roof + keel) / 2 + (roof - keel) / 2 * np.sign(s) * np.abs(s) ** power
        run = np.r_[0, np.cumsum(np.hypot(np.diff(y), np.diff(z)))]
        return run / run[-1], y, z

    def edge(self, x):
        """The share of the way round at which the ramp's opening begins."""
        share, y, z = self.outline(x)
        below = share > 0.55
        return float(np.interp(-MOUTH_HALF, -y[below], share[below]))

    def shares(self, x, count=12, open_from=9):
        """The columns' places round a section; along the opening one runs along its edge, and behind it they ease back to even."""
        even = np.linspace(0, 1, count + 1)
        share = float(np.interp(x, [-1130, MOUTH[0], MOUTH[1], -200], [0, 1, 1, 0]))
        if share <= 0:
            return even
        edge = self.edge(max(x, MOUTH[0]))
        beside = np.r_[np.linspace(0, edge, open_from + 1), np.linspace(edge, 1, count - open_from + 1)[1:]]
        return even + (beside - even) * share

    def section(self, x, shares):
        share, y, z = self.outline(x)
        out = np.stack([np.full(len(shares), float(x)), np.interp(shares, share, y), np.interp(shares, share, z)], 1)
        out[np.asarray(shares) <= 0, 1] = out[np.asarray(shares) >= 1, 1] = 0.0
        return out

    def around(self, x, z):
        """Where on the chart a height lies on the body's side at x."""
        share, _, high = self.outline(x)
        return float(np.interp(-z, -high, share)) * self.ROUND

    def under(self, x, y):
        """Where on the chart a spot of the belly lies, y off the middle."""
        share, out, _ = self.outline(x)
        below = share > 0.6
        return float(np.interp(-y, -out[below], share[below])) * self.ROUND

    def spot(self, y, z):
        """Where on the chart a spot of the nose lies that is `y` off the middle at the height z: seen from before, as its panes are drawn."""
        back, front = 740.0, 1120.0
        for _ in range(30):
            x = (back + front) / 2
            _, out, high = self.outline(x)
            inside = high[0] > z and float(np.interp(-z, -high, out)) > y
            back, front = (x, front) if inside else (back, x)
        return back, self.around(back, z) if y > 1.0 else 0.0

    def belly(self, x, y):
        """The belly's height y off the middle."""
        share, out, high = self.outline(x)
        below = share > 0.55
        return float(np.interp(-y, -out[below], high[below]))

    def side(self, x, z):
        """How far out the skin is at a height."""
        _, y, high = self.outline(x)
        return float(np.interp(-z, -high, y))


BODY = Body()
#: The nose leg's opening: back, front, half its breadth; and the main legs': half its length, inner and outer edge, its height.
NOSE_WELL, MAIN_WELL = (768.0, 944.0, 32.0), (138.0, 164.0, 216.0, -178.6)
#: From here on the nose leg's opening is shut again as soon as the leg has swung through it.
NOSE_WELL_SHUT = 858.0


def fuselage(m):
    columns, first_open = 12, 9
    x = np.array([1125, 1121, 1108, 1085, 1049, 1005, 972, 925, 880, 820, 740, 640, -200, HINGE, -484, -580, -674, -747, MOUTH[0], -870, -960, -1060, -1130, -1175.0])
    shares = np.array([BODY.shares(v, columns, first_open) for v in x])
    points = np.array([BODY.section(v, s) for v, s in zip(x, shares)])
    m.frames = x, points
    keep = np.ones((len(x) - 1, columns), bool)
    within = (x[:-1] <= MOUTH[1]) & (x[1:] >= MOUTH[0])
    keep[within, first_open:] = False
    chart = m.chart((x[-1], 0), (x[0], BODY.ROUND), SKIN)
    flat = np.stack([np.broadcast_to(x[:, None], shares.shape), shares * BODY.ROUND], -1)
    out = points - np.stack([x, np.zeros(len(x)), points[..., 2].mean(1)], 1)[:, None]
    out = (out[:-1, :-1] + out[1:, 1:]) / 2
    out[0] += [40, 0, 0]
    group = m._group()
    m.panel(points, flat, chart, out, keep, crease=36.0, group=group)
    for at, sign in ((0, 1.0), (-1, -1.0)):
        rim = points[at]
        fan = np.stack([np.broadcast_to(rim.mean(0) * [1, 0, 1], rim[1:].shape), rim[:-1], rim[1:]], 1)
        m._put(fan, np.broadcast_to([x[at] - sign * 4, 270.0], fan.shape[:2] + (2,)), chart, 60.0 if at == 0 else 36.0, group if at == 0 else 0, (sign, 0, 0))
    # The end of the belly before the ramp.
    rim = points[list(x).index(HINGE)][first_open:]
    m.skin([rim, np.column_stack([rim[:, :2], np.full(len(rim), FLOOR)])], DARK_SKIN, (-1, 0, 0), scale=0.5)

    paint_body(chart)
    return chart


def paint_body(chart):
    wide = BODY.ROUND
    at = lambda x, z: (x, BODY.around(x, z))  # noqa: E731
    chart.lay(poly([at(x, z) for x, z in WATERLINE] + [(-1200, wide + 5), (1140, wide + 5)]), BELLY)
    # The radar looks out through a cover of its own colour.
    chart.lay(rect(CONE, -5, 1200, wide + 5), COVER)
    amber_band(chart, BAND)
    # Sheets and frames.
    sheets(chart, [[(v, 0), (v, wide)] for v in (CONE, 740, 600, 429, 255, 81, -93, -267, -416, -580, -900, -1040)])
    sheets(chart, [[(-1150, v), (760, v)] for v in (118, 330, 430)])
    sheets(chart, [[(-1150, 232), (-240, 232)]])
    # Dust and grease where everybody walks and the ramp's rams leak.
    chart.shade(poly([(-1000, 390), (-330, 390), (-330, wide + 5), (-1000, wide + 5)]), 0.22, 60.0)
    # Oil from the engines blown along the sides, fumes along the belly, and what the wheels throw up.
    for x, z, long, wide_, much in ((330, 30, 620, 7, 0.16), (250, 12, 500, 10, 0.13), (120, -2, 420, 6, 0.15), (690, -60, 260, 5, 0.12)):
        chart.shade(line([at(x, z), at(x - long * 0.5, z - 6), at(x - long, z - 16)], wide_), much, 16.0)
    chart.shade(rect(-420, 440, 780, wide + 5), 0.14, 50.0).shade(rect(640, 470, 790, wide + 5), 0.18, 30.0)
    # The propellers' plane, broken where a stencil holds together and where the names stand.
    band = rect(HUBS[0][0] - 3.2, 96, HUBS[0][0] + 3.2, 420)
    names = [BODY.around(NAMES[0], NAMES[1] + off) for off in (29, -29)]
    chart.ink(lambda a, b: np.maximum.reduce([band(a, b), 2.0 - np.abs((b % 62.0) - 31.0), np.minimum(b - names[0], names[1] - b)]), WARNING, 0.80, 0.25)
    # The cockpit's band of panes: two before each side of the middle post, three beside them that lean back, a pair in the brow over them.
    front = lambda corners: [BODY.spot(y, z) for y, z in corners]  # noqa: E731
    beside = lambda corners: [at(x, z) for x, z in corners]  # noqa: E731
    panes = [
        front([(2.4, 80), (45, 78), (42, 119), (2.4, 122)]),
        front([(50, 78), (91, 74), (83, 112), (47, 119)]),
        beside([(938, 71), (912, 69), (889, 110), (905, 112)]),
        beside([(906, 68), (881, 67), (858, 108), (883, 110)]),
        beside([(875, 66), (846, 65), (824, 106), (852, 108)]),
        front([(30, 129), (52, 127), (49, 139), (30, 141)]), front([(57, 126), (76, 122), (70, 135), (54, 138)]),
        # Low down: a pair to see the ground by, before and beside.
        beside([(990, 34), (970, 36), (968, 56), (987, 55)]), beside([(966, 36), (946, 38), (945, 57), (964, 56)]),
        beside([(938, -30), (917, -30), (915, 12), (935, 11)]), beside([(913, -30), (890, -30), (889, 13), (911, 12)]),
    ]
    for pane in panes:
        frame = poly(pane)
        chart.ink(lambda a, b, s=frame: s(a, b) - 1.6, STENCIL, 0.75, 0.0).cut(frame, 0.4, 1.4).lay(lambda a, b, s=frame: s(a, b) + 0.6, GLASS)
    # Round windows, a door before the wing, hatches.
    for x in WINDOWS:
        high = BODY.around(x, WINDOW_HIGH)
        chart.lift(ring(x, high, 21, 6), 0.9, 2.0).cut(disc(x, high, 18), 1.2, 2.0).lay(disc(x, high, 18), GLASS)
        chart.ink(dots([(x + 21 * np.cos(t), high + 21 * np.sin(t)) for t in np.linspace(0, 2 * np.pi, 17)], 11.0, 0.9), SEAM, 0.5, 0.0)
    door_low, door_high = BODY.around(660, -112), BODY.around(660, 74)
    door = rect(626, door_high, 706, door_low, 14)
    hatch(chart, door, 2.2, 1.0)
    # Yellow corners: here one is got out.
    middle, tall = (door_low + door_high) / 2, abs(door_low - door_high) / 2
    chart.ink(lambda a, b: np.maximum(np.abs(door(a, b) - 6.0) - 1.3, np.maximum(26.0 - np.abs(a - 666), tall - 16.0 - np.abs(b - middle))), AMBER, 0.75, 0.25)
    chart.lay(disc(666, door_high + 36, 14), GLASS).cut(ring(666, door_high + 36, 14, 3), 0.7, 1.5)
    chart.lay(rect(634, middle - 3, 652, middle + 3, 2), STEEL).shade(disc(643, middle, 14), 0.3, 6.0)
    for a0, b0, a1, b1 in ((330, 60, 400, 104), (760, 232, 796, 262), (-980, 150, -920, 200), (-402, 260, -358, 300), (836, 352, 872, 380)):
        hatch(chart, rect(a0, b0, a1, b1, 5))
    # Small stencils that need no reading: arrows at the hatches, crosses where it is jacked up, "no step" lines.
    for a, b in ((365, 112), (778, 270), (854, 388)):
        chart.ink(poly([(a - 5, b), (a + 5, b), (a, b + 7)]), STENCIL, 0.75, 0.2)
    for a, b in ((720, 440), (-240, 330)):
        chart.ink(line([(a - 7, b), (a + 7, b)], 1.6), WARNING, 0.75, 0.2).ink(line([(a, b - 7), (a, b + 7)], 1.6), WARNING, 0.75, 0.2)
    # Tubes that feel the wind, and their stains.
    for x, z in ((985, -8), (985, -20)):
        a, b = at(x, z)
        chart.lay(disc(a, b, 2.6), STEEL).shade(line([(a - 4, b), (a - 22, b + 2)], 1.6), 0.18, 4.0)
    # The nose leg's doors, as they lie shut.
    back, fore, half = NOSE_WELL
    edge = lambda v, y: (v, BODY.under(v, y))  # noqa: E731
    hatch(chart, poly([edge(back, half), edge(fore, half), (fore, wide + 5), (back, wide + 5)]), 2.0, 0.9)
    for points in ([(back, wide), (fore, wide)], [edge(NOSE_WELL_SHUT, half), (NOSE_WELL_SHUT, wide + 5)]):
        chart.cut(line(points, 3.0), 0.9, 1.6).ink(line(points, 2.4), JOINT, 0.8, 0.0)


def ramp_model():
    """
    The ramp, its origin the hinge's middle, level: ribs, tread and a striped lip on top; its underside the very
    piece of the belly it closes.
    """
    m = Vehicle('SM_Drop_Ramp')
    m.fineness = 1.0
    half, columns = MOUTH_HALF - 2.0, (0.0, 40.0, 78.0, 112.0)
    c, s = np.cos(np.radians(-SHUT)), np.sin(np.radians(-SHUT))

    def under(along, y):
        """Down from the ramp's top to the belly's skin, square to the ramp."""
        x, z = HINGE - along * c, FLOOR + along * s
        deep = 0.0
        for _ in range(6):
            deep += ((z - deep * c) - BODY.belly(x - deep * s, min(y, MOUTH_HALF))) * c
        # Let down, its lip lies on the tarmac: nothing of it may reach below that.
        return -np.clip(deep, 0.6, 0.6 + (RAMP - along) * np.tan(np.radians(11.6)))
    top = m.skin([[[-d, 0, 0], [-d, half, 0]] for d in (0, 110, 220, 330, RAMP)], DARK_SKIN.but(soiled=0.45), (0, 0, 1), scale=1.0)
    low = np.array([[[-d, min(y, half), under(d, y)] for y in columns] for d in (22, 100, 200, 300, 380, RAMP)])
    skin = m.skin(low, BELLY.but(soiled=0.3), (0, 0, -1), scale=0.55)
    m.skin([low[0], low[0] * [0.1, 1, 0] - [0, 0, 1.0]], DARK_SKIN, (1, 0, -0.4), scale=0.5)
    m.skin([low[-1], low[-1] * [1, 1, 0]], STEEL, (-1, 0, 0), scale=0.5)
    m.skin([low[:, -1], low[:, -1] * [1, 1, 0]], SKIN, (0, 1, 0), scale=0.5)
    # A kerb along the edge, with the eye the ram pulls at.
    m.box((-RAMP + 16, half - 8, 0), (-8, half - 1, 9), SKIN, 0, axis='x', scale=0.7, caps=(True, False))
    m.box((-198, half - 15, 0), (-178, half - 8, 12), STEEL, 0, axis='y', scale=0.6, caps=(True, False))

    # On its top: the frame, the tread's cleats, two smooth strips the wheels of a cart run on, and the lip.
    wide = half
    top.lay(rect(-2, wide - 17, RAMP + 2, wide + 2), SKIN.but(soiled=0.4))
    for at in np.arange(24, RAMP - 30, 21.0):
        bar = rect(at, 4, at + 5.5, wide - 22, 1.5)
        top.lift(bar, 1.5, 1.4).ink(bar, (0.330, 0.345, 0.345), 0.75, 0.35).shade(rect(at + 5.5, 4, at + 10, wide - 22), 0.35, 3.0)
    for y in (0.0, 58.0):
        strip = rect(12, y - 5, RAMP - 26, y + 5)
        top.lay(strip, STEEL.but(soiled=0.4)).cut(lambda a, b, k=strip: np.abs(k(a, b)) - 0.6, 0.5, 1.0)
    grit = rect(14, 64, RAMP - 26, wide - 22)
    top.stipple(grit, 1.9, 0.25)
    lip = rect(RAMP - 22, -2, RAMP + 2, wide + 2)
    top.lay(lip, SKIN).cut(line([(RAMP - 23, 0), (RAMP - 23, wide)], 1.8), 0.8, 1.4)
    slant = lambda a, b: np.where(((a + b) / 19.0) % 1.0 < 0.5, -1.0, 1.0)  # noqa: E731
    top.ink(lambda a, b: np.maximum(lip(a, b) + 3.0, slant(a, b)), AMBER, 0.90, 0.35).ink(lambda a, b: np.maximum(lip(a, b) + 3.0, -slant(a, b)), SLATE, 0.9, 0.35)
    top.cut(line([(9, 0), (9, wide)], 2.0), 0.9, 1.4)
    for y in (22.0, 80.0):
        top.lay(rect(-1, y - 9, 8, y + 9, 2), STEEL).cut(ring(3.5, y, 2.2, 1.0), 0.5, 1.0)
    # Under it the belly's sheets.
    length = skin.high[0]
    sheets(skin, [[(at, 0), (at, wide + 4)] for at in (4, 98, 200, 300)] + [[(0, 62), (length, 62)]])
    m.reflect(0)
    return m


#: The wing where it stands free of the body: (reach, nose x, chord, thickness as a share, height of its middle over WING).
LEAN = np.tan(np.radians(0.1))
WING_FROM = 215.0
WING_SECTIONS = [(WING_FROM, 262, 384, 0.165), (742, 254, 350, 0.155), (1120, 236, 282, 0.140), (1366, 214, 214, 0.125), (1414, 200, 176, 0.100), (REACH + 8, 188, 140, 0.07)]


def wing_high(y):
    return WING + max(y - WING_FROM, 0) * LEAN


def wing_at(y):
    """The wing's nose, chord, thickness and height at a reach."""
    keys = np.array(WING_SECTIONS, float)
    return tuple(float(np.interp(y, keys[:, 0], keys[:, k])) for k in (1, 2, 3)) + (wing_high(y),)


def wing(m):
    rings = []
    for y, nose, chord, thick in WING_SECTIONS:
        flat = aerofoil(chord, thick)
        rings.append(np.stack([nose - flat[:, 0], np.full(len(flat), float(y)), wing_high(y) + flat[:, 1]], 1))
    # It grows out of the body's side, thicker there, from a little under the skin: nothing of it is in the hold.
    root = rings[0].copy()
    root[:, 0] = 70 + (root[:, 0] - 70) * 1.10
    root[:, 2] = WING + 6 + (root[:, 2] - WING) * 1.35
    root[:, 1] = [BODY.side(x, z) - 3.0 for x, _, z in root]
    made = m.loft(np.array([root] + rings), SKIN, crease=40.0, caps=(False, True))
    # On its chart b is the way out along it, not the reach: a little less.
    start = float(np.linalg.norm(rings[0] - root, axis=1).mean())
    m.wing = made.skin, lambda y: y - WING_FROM + start
    paint_wing(*m.wing)
    made.end.stuff = TIPS
    # The pods the flaps run out on.
    for reach in (560.0, 798.0):
        nose, width, thick, high = wing_at(reach)
        aft, foot = nose - width, high - width * thick * 0.30
        rings = []
        for x, wide, tall, drop in ((aft + 150, 3, 4, 2), (aft + 92, 10, 15, -4), (aft + 22, 9, 14, 0), (aft - 34, 2.5, 4, 12)):
            turn = np.radians(np.arange(4) * 90.0 + 90.0)
            rings.append(np.stack([np.full(4, x), reach + wide * np.cos(turn), foot + drop + tall * np.sin(turn)], 1))
        m.loft(rings, BELLY, crease=60.0, caps=(False, True), mirror=False, scale=0.7)


def paint_wing(skin, out):
    """One wing on its chart: a the way back from its nose, below 0 on top; `out` tells b from the reach."""
    skin.lay(rect(0, -5, 600, 1600), BELLY)
    skin.lay(rect(-600, out(WING_TIP[0] - WING_TIP[1]), 600, 1600), CHALK).lay(rect(-600, out(WING_TIP[0]), 600, 1600), TIPS)
    # The nose that is warmed against ice: bare metal, dull.
    skin.ink(rect(-13, out(230), 13, out(1406)), BARE, 0.65, 0.25)
    chord = lambda y: wing_at(y)[1]  # noqa: E731
    for side in (-1, 1):
        # Flaps, ailerons, spars and ribs, each a share of the chord back from the nose.
        for share, begin, end in ((0.70, WING_FROM, 940), (0.72, 950, 1356), (0.30, WING_FROM, 1392), (0.52, WING_FROM, 1392)):
            way = [(side * chord(y) * share * 1.03, out(y)) for y in np.linspace(begin, end, 8)]
            if share >= 0.7:
                skin.cut(line(way, 2.6), 0.9, 2.0).ink(line(way, 2.2), JOINT, 0.85, 0.0)
            else:
                sheets(skin, [way])
        for y in (228, 330, 480, 602, 830, 945, 1130, 1358):
            sheets(skin, [[(0, out(y)), (side * chord(y) * 1.05, out(y))]], 2.4 if y in (945, 1358) else 1.7)
        # Caps of its tanks.
        for y in (560, 890):
            hatch(skin, disc(side * chord(y) * 0.42, out(y), 8), 1.4)
    # Where feet may go; soot and oil behind the engines, over it a little, under it much.
    walk = rect(-250, out(222), -96, out(324))
    skin.ink(lambda a, b: np.abs(walk(a, b)) - 1.2, STENCIL, 0.7, 0.1).ink(walk, SLATE, 0.10, 0.0)
    for _, y, _ in HUBS:
        skin.shade(rect(150, out(y - 40), 430, out(y + 40)), 0.14, 26.0)
        skin.shade(rect(-420, out(y - 34), -190, out(y + 22)), 0.16, 34.0)


def sign_wings(m):
    """
    Our mark and the number large on the wings, up being forward: the mark on top of the left and under the right wing, the
    number on the others. So one panel of the left wing gets a chart of its own; all else both sides share.
    """
    skin, out = m.wing
    begin, end = out(WING_PANEL[0]), out(WING_PANEL[1])
    moved = []
    for part in [p for p in m.parts if p.chart is skin and p.points[..., 1].max() <= 0]:
        mine = (part.uv[..., 1] > begin - 2).all(1) & (part.uv[..., 1] < end + 2).all(1)
        moved.append(Part(part.points[mine], part.uv[mine], None, part.crease, part.glass, part.group))
        part.points, part.uv = part.points[~mine], part.uv[~mine]
    flat = np.concatenate([p.uv for p in moved]).reshape(-1, 2)
    left = m.chart(flat.min(0), flat.max(0), SKIN)
    for part in moved:
        part.chart = left
    m.parts += moved
    paint_wing(left, out)
    middle = wing_at(WING_SIGN)[1] * 0.475
    for chart, on_top in ((left, True), (skin, False)):
        # On a dark ground of its own, or the sun on top and the pale coat below would swallow it.
        side = -1 if on_top else 1
        turned_ = lambda shape, s=side: lambda a, b: shape(b - out(WING_SIGN), -s * a + middle)  # noqa: E731
        chart.lay(turned_(GameMark.patch(0, 0, WING_SIGN_HALF)), PATCH).ink(turned_(GameMark.mark(0, 0, WING_SIGN_HALF)), PALE, 0.95, 0.10)
    skin.text('07', -middle, out(WING_SIGN), 150.0, PALE, turn=-90.0, flip=True, worn=0.12)
    left.text('07', middle, out(WING_SIGN), 150.0, GREY, turn=90.0, worn=0.12)


def engines(m):
    """
    An engine slung under the wing: a mouth at its chin, a housing that carries it past the wing's rear edge, between the
    flaps, and the exhaust pipe in the housing's open end. Made once, and once more farther out in the same paint. Before it
    the spinner closes it.
    """
    hub_x, reach, hub_z = HUBS[0]
    mark = m.mark()
    sides = 10
    turn = np.radians(90 - (np.arange(sides) + 0.5) * 360 / sides)
    power = 2 / 2.5
    # From the flaps on its back lies in the wing's underside, so that behind the wing it comes out from under the edge: no
    # farther than its open end needs, or from above four dark stubs stand behind the wing.
    stations = [(-7, 38, 38, 0), (-15, 47, 48, -1), (-64, 53, 60, -6), (-180, 54, 65, -10), (-335, 46, 54, 0), (-430, 42, 46, 0), (-485, 35, 37, 6), (-530, 21, 21, 18)]
    ring_ = lambda x, wide, tall, z: np.stack([np.full(sides, hub_x + x), reach + wide * np.sign(np.cos(turn)) * np.abs(np.cos(turn)) ** power, hub_z + z + tall * np.sign(np.sin(turn)) * np.abs(np.sin(turn)) ** power], 1)  # noqa: E731
    skin = m.loft([ring_(*station) for station in stations], SKIN, crease=40.0, caps=(False, False)).skin
    long = skin.high[1]
    skin.lay(poly([(-84, -5), (84, -5), (84, 330), (34, long + 5), (-34, long + 5), (-84, 330)]), BELLY)
    sheets(skin, [[(-260, at), (260, at)] for at in (46, 150, 290, 420)] + [[(at, 46), (at, 420)] for at in (-120, 0, 120)])
    skin.ink(rect(-300, -4, 300, 15), BARE, 0.55, 0.3)
    for a, b in ((-62, 100), (62, 100), (-62, 240), (62, 240)):
        skin.lay(rect(a - 5, b - 2, a + 5, b + 2, 1), STEEL)
    for at in np.arange(196, 276, 16):
        for side in (-72, 72):
            slot = rect(side - 18, at, side + 18, at + 5, 2)
            skin.cut(slot, 1.2, 2.0).ink(slot, SEAM, 0.85, 0.0)
    # Oil finds its way out at every seam and is blown back.
    skin.shade(rect(96, 60, 400, long), 0.20, 40.0).shade(rect(-400, 60, -96, long), 0.20, 40.0)
    for a, b, far in ((128, 120, 190), (-131, 160, 210), (104, 210, 170), (-96, 80, 130)):
        skin.shade(line([(a, b), (a * 1.03, b + far)], 3.0), 0.40, 9.0)
    skin.shade(rect(-200, long - 30, 200, long + 40), 0.26, 22.0)
    # The spinner stands still: turning, it looks the same.
    m.lathe((hub_x, reach, hub_z), (1, 0, 0), [(-8, 36.5), (16, 35), (45, 25), (70, 0)], sides, Stuff('airframe', BLACK, smooth=0.8), crease=50.0, scale=0.9)
    # The mouth under it.
    scoop = [np.array([(hub_x + x, reach + sy * wide, hub_z + z + sz * tall) for sy, sz in ((-0.6, 1), (-1, 0), (-0.6, -1), (0.6, -1), (1, 0), (0.6, 1))]) for x, wide, tall, z in ((0, 27, 15, -54), (-40, 30, 18, -57), (-250, 15, 8, -61))]
    mouth = m.loft(scoop, SKIN, crease=40.0, caps=(True, False)).start
    mouth.lay(lambda a, b: np.hypot(a / 21.0, b / 21.0) * 10 - 8.6, VOID)
    # The housing's open end: a rim, heat-stained metal in it and dark only deep down, and the pipe, which looks out a little.
    burnt = Stuff('airframe', (0.310, 0.285, 0.265), soiled=0.4)
    end, across, tall, z = stations[-1]
    throat = np.array([np.concatenate([ring, ring[:1]]) for ring in (ring_(end, across, tall, z), ring_(end, across - 4, tall - 4, z), ring_(end + 26, 11, 11, z))])
    back = np.array([hub_x + end - 20, reach, hub_z + z]) - (throat[:-1, :-1] + throat[1:, 1:]) / 2
    m.skin(throat, SKIN, back).lay(rect(3.4, -5, 60, 400), burnt).lay(rect(17.0, -5, 60, 400), VOID)
    pipe = m.lathe((hub_x + end + 24, reach, hub_z + z), (-1, 0, 0), [(0, 11.5), (30, 11.5), (30, 0)], 8, burnt, crease=50.0, scale=0.9)
    pipe.runs[-1].lay(disc(0, 0, 8.5), VOID)
    m.repeat(mark, shift=np.subtract(HUBS[1], HUBS[0]))


#: The blister at the side the main wheels fold into: its section at its fullest (y, z; of the first only the height counts, it lies on the body), and how far it stands out of the body along it.
POD = [(158, -26), (189, -31), (215, -51), (230, -96), (231, -147), (222, -170), (210, -178), (150, -178), (112, -166)]
POD_FULL = [(320, 0.0), (309, 0.18), (286, 0.38), (249, 0.63), (202, 0.86), (143, 1.0), (-146, 1.0), (-232, 0.89), (-312, 0.65), (-378, 0.34), (-420, 0.0)]


def on_facets(m, x, points, deep):
    """Points (y, z) near the body's side at x, moved onto the flat facets its mesh really has there, and `deep` below them."""
    at, corners = m.frames
    ring = np.array([[np.interp(-x, -at, corners[:, k, axis]) for axis in (1, 2)] for k in range(corners.shape[1])])
    fine = np.linspace(0, len(ring) - 1, 1201)
    side = np.stack([np.interp(fine, np.arange(len(ring)), ring[:, axis]) for axis in (0, 1)], 1)
    middle = np.array([0.0, (ring[0, 1] + ring[-1, 1]) / 2])
    angle = lambda p: -np.arctan2(*(p - middle).T[::-1])  # noqa: E731
    met = np.stack([np.interp(angle(points), angle(side), side[:, axis]) for axis in (0, 1)], 1) - middle
    return middle + met * (1 - deep / np.linalg.norm(met, axis=1, keepdims=True))


def blister(m):
    full = np.array(POD, float)
    rings = []
    for x, share in POD_FULL:
        # Its edge lies on the body's own facets, just below them: anywhere else the line where the two meet would fray.
        top, foot = BODY.around(x, POD[0][1]) / BODY.ROUND, BODY.under(x, 100.0) / BODY.ROUND
        root = on_facets(m, x, BODY.section(x, np.linspace(top, foot, len(full)))[:, 1:], 0.8)
        ring = root + (full - root) * share
        ring[0] = root[0]
        rings.append(np.column_stack([np.full(len(full), x), ring]))
    rings = np.array(rings)
    out = rings - [0, 120, -100]
    out[..., 0] *= 0.2
    chart = m.skin(rings, SKIN, (out[:-1, :-1] + out[1:, 1:]) / 2, crease=44.0)
    long, wide = chart.high
    step_ = np.r_[0, np.cumsum(np.linalg.norm(np.diff(rings, axis=0), axis=2).mean(1))]
    along = lambda x: float(np.interp(-x, [-v for v, _ in POD_FULL], step_))  # noqa: E731
    round_ = np.r_[0, np.cumsum(np.linalg.norm(np.diff(rings[5], axis=0), axis=1))] / np.linalg.norm(np.diff(rings[5], axis=0), axis=1).sum() * wide
    chart.lay(rect(-5, round_[3] - 2, long + 5, wide + 5), BELLY)
    amber_band(chart, along(BAND), (along(BAND - 40) - along(BAND + 40)) / 80)
    sheets(chart, [[(at, 0), (at, wide)] for at in (along(212), along(20), along(-232))] + [[(20, round_[2] + 8), (long - 20, round_[2] + 8)]])
    # The wheels' doors, as they lie shut; the fuel cap, a step, the towing eye.
    half, inner, outer, _ = MAIN_WELL
    foot = lambda y: float(np.interp(-y, [-222, -210, -150], round_[5:8]))  # noqa: E731
    doors = rect(along(half), foot(outer), along(-half), foot(inner), 3)
    hatch(chart, doors, 2.0, 0.9)
    middle = (foot(outer) + foot(inner)) / 2
    chart.cut(line([(along(half), middle), (along(-half), middle)], 2.4), 0.9, 1.6).ink(line([(along(half), middle), (along(-half), middle)], 2.0), JOINT, 0.8, 0.0)
    hatch(chart, disc(along(-176), round_[2] + 34, 9))
    hatch(chart, rect(along(188), round_[2] + 24, along(150), round_[2] + 48, 4))
    # The lamp in its nose; oil and rubber where the wheels go in.
    glass = disc(along(274), (round_[3] + round_[4]) / 2, 11.5)
    chart.lay(glass, LAMP_GLASS)
    hatch(chart, lambda a, b: glass(a, b) - 2.0, 2.2, 0.9)
    chart.shade(rect(along(150), round_[4], along(-300), wide + 5), 0.22, 40.0)


#: The fin, from where its nose turns up out of the fillet to its tip: (height, nose x, chord, thickness as a share).
FIN = [(236, -742, 404, 0.095), (420, -858, 288, 0.105), (598, -968, 170, 0.105), (616, -990, 138, 0.085), (624, -1020, 88, 0.05)]


def tail(m):
    """The plane at the end of the body."""
    made = foil(m, [(0, -872, 268, 0.12, 132), (520, -930, 162, 0.11, 138), (545, -950, 118, 0.07, 138)], SKIN)
    plane = made.skin.lay(rect(0, -5, 300, 600), BELLY)
    amber_tip(made, *TAIL_TIP)
    plane.ink(rect(-9, 90, 9, 520), BARE, 0.65, 0.25)
    for side in (-1, 1):
        rudder = [(side * 172, 90), (side * 112, 516)]
        plane.cut(line(rudder, 2.6), 0.9, 2.0).ink(line(rudder, 2.2), JOINT, 0.85, 0.0)
        sheets(plane, [[(0, at), (side * 260, at)] for at in (220, 380)] + [[(side * 92, 90), (side * 66, 510)]])


def fin(m):
    """The one tall fin, whole: it stands on the middle, so each of its sides has a chart to read from. A fillet runs forward from it over the roof."""
    rings = []
    for high, nose, chord, thick in FIN:
        flat = aerofoil(chord, thick, camber=0.0)
        rings.append(np.stack([nose - flat[:, 0], flat[:, 1], np.full(len(flat), float(high))], 1))
    flat = aerofoil(628.0, 0.055, camber=0.0)
    root = np.stack([-520 - flat[:, 0], flat[:, 1], np.zeros(len(flat))], 1)
    root[:, 2] = [curve(BODY.ROOF, x) - 5.0 for x in root[:, 0]]
    made = m.loft(np.array([root] + rings), SKIN, crease=40.0, caps=(False, True))
    skin = made.skin
    # On its chart a is the way back from its nose, below 0 on the right side; b the way up along it, as the means of its rings lie.
    ways = [np.linalg.norm(b - a, axis=1).mean() for a, b in zip([root] + rings, rings)]
    keys = [v[0] for v in FIN]
    up = lambda z: float(np.interp(z, keys, np.cumsum(ways)))  # noqa: E731
    chord = lambda z: float(np.interp(z, keys, [v[2] for v in FIN]))  # noqa: E731
    amber_tip(made, up(FIN_TIP[0]), FIN_TIP[1])
    skin.ink(rect(-7, up(250), 7, up(600)), BARE, 0.65, 0.25)
    for side in (-1, 1):
        rudder = [(side * chord(z) * 0.70, up(z)) for z in (236, 330, 420, 510, 600)]
        skin.cut(line(rudder, 2.6), 0.9, 2.0).ink(line(rudder, 2.2), JOINT, 0.85, 0.0)
        sheets(skin, [[(0, up(z)), (side * chord(z) * 1.04, up(z))] for z in (250, 360, 490)] + [[(side * chord(z) * 0.33, up(z)) for z in (250, 420, 590)]])
        # The mark and the number.
        middle, high = side * chord(440) * 0.38, up(438)
        skin.lay(GameMark.patch(middle, high, 40.0), PATCH).ink(GameMark.mark(middle, high, 40.0), PALE, 0.95, 0.12)
        skin.text('07', side * chord(330) * 0.42, up(326), 66.0, PALE, worn=0.15)
        skin.text('IV-07', side * chord(262) * 0.42, up(262), 13.0, STENCIL, worn=0.15)


def marks(m):
    """
    What must read from left to right on both sides: the names, on thin plates. The sheet gives them the paint of the skin
    behind them (BuildDrop.one_with_skin), so that nothing shows of them but the letters. Their charts.
    """
    charts = []
    for side in (-1, 1):
        x, z = NAMES[0] + np.array([-138, 138]), NAMES[1] + np.linspace(-29, 29, 4)
        points = np.array([[[v, side * (BODY.side(v, h) + 0.9), h] for h in z] for v in x])
        chart = m.chart((-138, -29), (138, 29), SKIN, 1.5)
        m.panel(points, np.stack(np.broadcast_arrays((x[:, None] - NAMES[0]) * side, z[None] - NAMES[1]), -1), chart, (0, side, 0))
        charts.append((chart, side))
        chart.text('IRONVEIL AIRLIFT', 0.0, 9.0, 21.0, STENCIL, worn=0.2)
        chart.text('BRACKENFORD', -118.0, -14.0, 8.5, STENCIL, anchor='lm', worn=0.15).text('IV-07', 118.0, -14.0, 8.5, STENCIL, anchor='rm', worn=0.15)
    return charts


def transport():
    m = Vehicle('SM_Drop_Plane')
    m.fineness = 0.62
    m.body = fuselage(m)
    wing(m)
    engines(m)
    blister(m)
    tail(m)
    m.reflect(0)
    sign_wings(m)
    fin(m)
    m.plates = marks(m)
    # What is not the same on both sides: the tip lights, the aerials on the roof and under the chin.
    tip = wing_high(REACH)
    for side, color in ((-1, (0.75, 0.10, 0.08)), (1, (0.10, 0.70, 0.30))):
        m.box((136, side * (REACH - 4) - 5, tip - 5), (168, side * (REACH - 4) + 5, tip + 5), Stuff('airframe', color), 0, axis='x')
    for x, foot, tall in ((708, 173, 13), (560, 175, 17), (596, -160, -20)):
        sign = np.sign(tall)
        m.extrude([(x - 15, foot), (x + 15, foot), (x + 3, foot + 8 * sign + tall), (x - 10, foot + 8 * sign + tall)], -1.6, 1.6, SKIN, 0, axis='y')
    # A round light on its back, for the beacon's glow.
    m.lathe((-330, 0, 173), (0, 0, 1), [(0, 11), (8, 8.5), (12, 0)], 7, Stuff('airframe', (0.62, 0.20, 0.10)), scale=1.0)
    return m


# ---------------------------------------------------------------------------------------------------------------------
# What is clear: whole meshes of M_DropBlur, its squares in the first corner of their panes.

def trails():
    """
    The air the wing tips leave spinning: two crossed strips behind each, 25 m long and 1 m broad. They are only the room
    for it: M_DropBlur works out in them how long and broad the trail is, and knows both sizes.
    """
    m = Vehicle('SM_Drop_Trails')
    tip = wing_high(REACH)
    for wide_y, wide_z in ((1.0, 0.0), (0.0, 1.0)):
        rows = [[[x, REACH - 12 + way * 50.0 * wide_y, tip + way * 50.0 * wide_z] for way in (-1, 1)] for x in (50.0, -2450.0)]
        m.pane(rows, (2, 0), (1, 1), (0, wide_z, wide_y))
    m.reflect(0)
    return m


def all_hubs():
    """The propellers from left to right."""
    return [(x, side * y, z) for side, (x, y, z) in ((-1, HUBS[1]), (-1, HUBS[0]), (1, HUBS[0]), (1, HUBS[1]))]


def propellers():
    """
    What the eye makes of four times five blades that turn: a square at each hub, from left to right, the k-th from k to
    k + 1 up the picture of M_DropBlur, which turns them. From beside a square is nothing at all, and the blades still sweep
    a slab as deep as they are broad: two narrow strips along the shaft, one upright and one level, seen only from there.
    """
    m = Vehicle('SM_Drop_Propeller')
    for k, (x, y, z) in enumerate(all_hubs()):
        m.pane([[[x + 16, y - SWEEP, z - SWEEP], [x + 16, y + SWEEP, z - SWEEP]], [[x + 16, y - SWEEP, z + SWEEP], [x + 16, y + SWEEP, z + SWEEP]]], (0, k), (1, 1), (1, 0, 0))
        for along, facing in (((0, 0, SWEEP), (0, 1, 0)), ((0, SWEEP, 0), (0, 0, 1))):
            m.pane([[np.add((x + 16 + deep, y, z), np.multiply(along, way)).tolist() for way in (-1, 1)] for deep in (-BLADE_BROAD / 2, BLADE_BROAD / 2)], (4, k), (1, 1), facing)
    return m
