"""The drop's models: the transport everybody jumps from, its propeller and the canopy, all on one sheet.

An own design. A stout high-winged freighter: a square body with a blunt glazed nose, two engines under a straight wing,
wheels in blisters at its sides, a loading ramp that stays open, and a wide tail carried high with a fin at each end, so the
way out behind is clear. Matt warm grey with the game's mint in one slanting band, on the fins and on the propeller tips.
The canopy is a wing of nine cells in the same two colours, its lines in the same mesh.

Built with ItemModeller.py and VehicleCraft.py; written out for IronveilItemModels.cpp like the items.
Centimetres; x forward, y to the right, z up. The plane's origin is the middle of its body; a propeller's its hub; the
canopy's the shoulders it hangs from.

    python Tools/BuildDrop.py                 the sheet, the models and the cloud
    python Tools/BuildDrop.py cloud           the cloud alone
    python Tools/BuildDrop.py <folder>        pictures only
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import VehicleCraft as craft  # noqa: E402
from ItemModeller import Stuff, disc, line, mixed, poly, rect, ring, turn_about  # noqa: E402
from VehicleCraft import Vehicle, VehicleSheet, noise, spread, step  # noqa: E402

GREY = (0.415, 0.425, 0.410)
PALE = (0.560, 0.565, 0.545)
SLATE = (0.200, 0.215, 0.220)
MINT = (0.330, 0.735, 0.610)
SOOT = (0.105, 0.100, 0.095)

SKIN = Stuff('airframe', GREY)
BELLY = Stuff('airframe', PALE)
DARK_SKIN = Stuff('airframe', SLATE)
GLASS = Stuff('cockpit', (0.060, 0.085, 0.100))
HOLD = Stuff('airframe', (0.300, 0.315, 0.300), soiled=0.7)
CLOTH = Stuff('sailcloth', SLATE)
#: Seen from below the sun comes through the cloth.
LIT_CLOTH = Stuff('sailcloth', (0.300, 0.325, 0.330))
LIT_MINT = (0.450, 0.900, 0.765)
CORD = Stuff('sailcloth', (0.780, 0.780, 0.740))
WEB = Stuff('sailcloth', (0.135, 0.140, 0.140))

#: Half the wing's reach, where the engines hang, and the height of the wing's middle.
REACH, ENGINE, WING = 1500.0, 500.0, 192.0
#: Half the side of the square the turning blades' blur is drawn on: a little past their tips.
SWEEP = 212.0
#: The open part of the belly, back to front, and the ramp's fall in degrees.
MOUTH = (-800.0, -380.0)
RAMP_FALL = 9.0


# ---------------------------------------------------------------------------------------------------------------------
# Coats.

def coat_airframe(stuff, field, height):
    """Matt paint on riveted sheet: faded in clouds, darker in the seams, bare at its worn edges, streaked back from them."""
    p = field.points
    broad, mid, small = noise(p, 420, 3), noise(p, 90, 4), noise(p, 16, 5)
    seam = np.clip(-height * 1.2, 0, 1)
    streak = noise(p, (260.0, 9.0, 9.0), 6, 2)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.90 + 0.17 * broad + 0.07 * (mid - 0.5) + 0.05 * (streak - 0.5))[..., None]
    # Sheets are not all of one age.
    plate = np.floor(p[..., 0] / 148.0) * 3.1 + np.floor((p[..., 1] + 900) / 131.0) * 1.7
    color = color * (0.975 + 0.05 * (np.sin(plate * 12.9898) * 43758.5453 % 1.0))[..., None]
    dirt = np.clip(seam * (0.30 + 0.45 * mid) + 0.45 * np.clip(field.crevice, 0, 1) + stuff.more.get('soiled', 0.0) * 0.5 * small, 0, 0.8)
    color = mixed(color, color * np.array((0.52, 0.50, 0.47)), dirt)
    worn = step(0.55, 0.95, np.clip(field.rub, 0, 1) * (0.5 + 0.8 * small))
    color = mixed(color, np.array((0.63, 0.63, 0.61)), worn * 0.55)
    rough = 0.60 + 0.12 * (mid - 0.5) + 0.12 * dirt - 0.10 * worn
    return color, rough, np.zeros(field.a.shape), np.zeros(field.a.shape)


def coat_cockpit(stuff, field, height):
    """Cockpit glass seen from outside: dark, a little paler toward its foot where it mirrors the ground's haze."""
    p = field.points
    lift = np.clip((p[..., 2] - 40) / 130, 0, 1)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (1.5 - 0.7 * lift + 0.25 * noise(p, 60, 8))[..., None]
    return color, np.full(field.a.shape, 0.14), np.zeros(field.a.shape), np.zeros(field.a.shape)


def coat_sailcloth(stuff, field, height):
    """Thin nylon, dull, creased a little from its bag."""
    p = field.points
    crease = noise(p, 26.0, 9, 1) - 0.5
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.95 + 0.10 * noise(p, 70, 10) + 0.10 * crease)[..., None]
    seam = spread(np.clip(-height, 0, 1), field, 3.0)
    return mixed(color, color * 0.62, 0.55 * seam), np.full(field.a.shape, 0.78), np.zeros(field.a.shape), crease * 0.15


craft.COATS.update(airframe=coat_airframe, cockpit=coat_cockpit, sailcloth=coat_sailcloth)


# ---------------------------------------------------------------------------------------------------------------------
# Helpers.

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


# ---------------------------------------------------------------------------------------------------------------------
# The plane.

class Body:
    """The body's skin: a half section at any x, from the middle of the roof (0) round to the middle of the belly (1)."""
    ROOF = [(1118, -28), (1108, -4), (1080, 22), (1020, 52), (950, 74), (925, 84), (800, 160), (740, 172), (600, 176), (-420, 176), (-800, 168), (-1000, 156), (-1130, 140), (-1175, 118)]
    KEEL = [(1118, -52), (1108, -80), (1080, -108), (1020, -136), (940, -152), (800, -164), (600, -168), (-380, -168), (-560, -118), (-800, -14), (-1000, 58), (-1130, 92), (-1175, 104)]
    SIDE = [(1118, 14), (1108, 44), (1080, 76), (1020, 110), (940, 136), (800, 158), (640, 168), (-380, 168), (-600, 156), (-800, 124), (-1000, 78), (-1130, 42), (-1175, 10)]
    SQUARE = [(1118, 2.0), (1000, 2.3), (800, 2.9), (640, 3.3), (-400, 3.3), (-800, 2.8), (-1175, 2.1)]
    #: The chart's width: the way round half the body at its widest.
    ROUND = 545.0

    def section(self, x, count):
        roof, keel, side, square = (float(curve(k, x)) for k in (self.ROOF, self.KEEL, self.SIDE, self.SQUARE))
        turn = np.linspace(np.pi / 2, -np.pi / 2, 400)
        c, s = np.cos(turn), np.sin(turn)
        y = side * np.abs(c) ** (2 / square)
        z = (roof + keel) / 2 + (roof - keel) / 2 * np.sign(s) * np.abs(s) ** (2 / square)
        run = np.r_[0, np.cumsum(np.hypot(np.diff(y), np.diff(z)))]
        want = np.linspace(0, run[-1], count + 1)
        out = np.stack([np.full(count + 1, float(x)), np.interp(want, run, y), np.interp(want, run, z)], 1)
        out[[0, -1], 1] = 0.0
        return out

    def around(self, x, z):
        """Where on the chart a height lies on the body's side at x."""
        points = self.section(x, 200)
        return float(np.argmin(np.abs(points[:, 2] - z) + (points[:, 1] < 60) * 1e3)) / 200 * self.ROUND


BODY = Body()


def fuselage(m):
    columns, first_open = 13, 10
    x = np.array([1118, 1108, 1080, 1020, 950, 925, 862, 800, 740, 640, 420, 100, -200, MOUTH[1], -480, -590, -700, MOUTH[0], -900, -1010, -1130, -1175.0])
    points = np.array([BODY.section(v, columns) for v in x])
    b = np.linspace(0, BODY.ROUND, columns + 1)
    keep = np.ones((len(x) - 1, columns), bool)
    within = (x[:-1] <= MOUTH[1]) & (x[1:] >= MOUTH[0])
    keep[within, first_open:] = False
    chart = m.chart((x[-1], 0), (x[0], BODY.ROUND), SKIN)
    flat = np.stack(np.broadcast_arrays(x[:, None], b[None]), -1)
    out = points - np.stack([x, np.zeros(len(x)), points[..., 2].mean(1)], 1)[:, None]
    out = (out[:-1, :-1] + out[1:, 1:]) / 2
    out[0] += [40, 0, 0]
    m.panel(points, flat, chart, out, keep, crease=36.0)
    for at, sign in ((0, 1.0), (-1, -1.0)):
        rim = points[at]
        fan = np.stack([np.broadcast_to(rim.mean(0) * [1, 0, 1], rim[1:].shape), rim[:-1], rim[1:]], 1)
        m._put(fan, np.broadcast_to([x[at] - sign * 4, 270.0], fan.shape[:2] + (2,)), chart, 36.0, 0, (sign, 0, 0))

    # The paler belly, its edge a clean line that climbs with the tail.
    low = [(1118, BODY.ROUND)] + [(v, BODY.around(v, curve([(1118, -60), (900, -96), (-400, -96), (-800, 20), (-1175, 110)], v))) for v in np.linspace(1090, -1175, 24)] + [(-1175, BODY.ROUND)]
    chart.lay(poly(low), BELLY)
    # One slanting band behind the wing, a thin one after it.
    slant = lambda x0, wide: poly([(x0, -5), (x0 + wide, -5), (x0 + wide - 190, BODY.ROUND + 5), (x0 - 190, BODY.ROUND + 5)])  # noqa: E731
    chart.ink(slant(-330, 120), MINT, 1.0, 0.0).ink(slant(-372, 22), MINT, 1.0, 0.0)
    # Black before the windscreen, against the glare.
    chart.ink(poly([(934, -5), (934, 62), (1070, 44), (1112, 30), (1112, -5)]), SLATE, 1.0, 0.0)
    # Sheets and frames.
    for at in (1064, 740, 620, 472, 324, 176, 28, -120, -268, -416, -900, -1040):
        chart.cut(line([(at, 0), (at, BODY.ROUND)], 2.0), 0.55, 2.0)
    for at in (118, 232, 330, 430):
        chart.cut(line([(-1150, at), (760, at)], 2.0), 0.5, 2.0)
    # Windscreen: two panes each side of a post, a side pane, and a pair low in the nose to see the ground.
    panes = [
        [(812, 5), (918, 5), (918, 62), (812, 78)],
        [(812, 88), (918, 71), (914, 128), (806, 152)],
        [(706, 156), (796, 160), (896, 142), (880, 196), (796, 220), (706, 220)],
    ]
    for pane in panes:
        chart.cut(poly(pane), 0.9, 3.0).lay(poly(pane), GLASS)
    nose = poly([(908, 292), (1000, 268), (1030, 330), (930, 362)])
    chart.cut(nose, 0.9, 3.0).lay(nose, GLASS)
    # Round windows, a door before the wing, hatches.
    for at in (560, 412, 264, 116, -32, -180):
        high = BODY.around(at, 44)
        chart.lift(ring(at, high, 21, 7), 0.9, 2.5).cut(disc(at, high, 18), 1.2, 3.0).lay(disc(at, high, 18), GLASS)
    door_low, door_high = BODY.around(660, -112), BODY.around(660, 74)
    door = rect(626, door_high, 706, door_low, 14)
    chart.cut(lambda a, b_: np.abs(door(a, b_)) - 1.4, 0.8, 2.0).cut(disc(640, (door_low + door_high) / 2, 5), 0.8, 2.0)
    chart.lay(disc(666, door_high + 36, 13), GLASS)
    for a0, b0, a1, b1 in ((520, 452, 600, 500), (330, 60, 400, 104), (980, 200, 1040, 236), (-980, 150, -920, 200)):
        chart.cut(lambda a, b_, s=rect(a0, b0, a1, b1, 5): np.abs(s(a, b_)) - 1.2, 0.6, 2.0)

    # The hold: walls and ceiling from the mouth's edge, a floor, and the bulkhead before it.
    inside = np.r_[MOUTH[0], -700, -590, -480, MOUTH[1], -120, 180]
    walls = []
    for v in inside:
        edge = BODY.section(v, columns)[first_open] if v <= MOUTH[1] else np.array([v, BODY.section(MOUTH[1], columns)[first_open][1], BODY.section(MOUTH[1], columns)[first_open][2]])
        ceiling = curve([(MOUTH[0], edge[2] + 2), (-640, 96), (-480, 132), (200, 134)], v)
        walls.append([edge, [v, edge[1] - 6, (edge[2] * 0.35 + ceiling * 0.65)], [v, edge[1] * 0.72, ceiling], [v, 0.0, ceiling + 6]])
    walls = np.array(walls)
    middle = np.stack([walls[..., 0], np.zeros(walls.shape[:2]), np.zeros(walls.shape[:2])], -1)
    toward = middle - walls
    inner = m.skin(walls, HOLD, (toward[:-1, :-1] + toward[1:, 1:]) / 2 + [0, -30, 0], scale=0.45)
    length = inner.high[0]
    for at in np.arange(40, length, 62):
        inner.lift(line([(at, 0), (at, inner.high[1])], 9), 2.2, 3.0)
    # A strip of light along the ceiling.
    inner.ink(rect(90, inner.high[1] - 14, length - 30, inner.high[1] + 2), (0.93, 0.95, 0.88), 1.0, 0.0)
    floor_y, floor_z = walls[4, 0, 1], walls[4, 0, 2]
    floor = m.skin([[[MOUTH[1], 0, floor_z], [MOUTH[1], floor_y, floor_z]], [[180, 0, floor_z], [180, floor_y, floor_z]]], DARK_SKIN, (0, 0, 1), scale=0.45)
    floor.ribs(rect(0, 0, 560, 200), 28, 1.0, 0.0)
    m.skin([[[180, 0, floor_z], [180, floor_y, floor_z]], [[180, 0, 140], [180, floor_y, 140]]], HOLD, (-1, 0, 0), scale=0.45)
    # A bench along the wall, in the game's mint.
    m.box((-330, floor_y - 46, floor_z + 38), (120, floor_y - 6, floor_z + 48), Stuff('airframe', (0.20, 0.40, 0.345)), 2.0, axis='x', scale=0.45)
    m.box((-330, floor_y - 14, floor_z + 60), (120, floor_y - 6, floor_z + 104), Stuff('airframe', (0.20, 0.40, 0.345)), 2.0, axis='x', scale=0.45)


def ramp(m):
    """The ramp, hung at the mouth's front edge: a plate with rails, a rough tread and a bright lip."""
    edge = BODY.section(MOUTH[1], 13)[10]
    mark = m.mark()
    length, half = 330.0, edge[1] - 5
    top = m.skin([[[-length, 0, 0], [-length, half, 0]], [[0, 0, 0], [0, half, 0]]], DARK_SKIN, (0, 0, 1), scale=0.8)
    top.ribs(rect(14, 0, length - 8, half - 18), 22, 1.2, 0.0)
    top.ink(rect(0, 0, 13, half), MINT, 1.0, 0.0).lay(rect(14, half - 16, length, half + 2), SKIN)
    m.skin([[[-length, 0, -11], [-length, half, -11]], [[0, 0, -16], [0, half, -16]]], BELLY, (0, 0, -1), scale=0.6)
    m.skin([[[-length, 0, -11], [-length, half, -11]], [[-length, 0, 0], [-length, half, 0]]], SKIN, (-1, 0, 0), scale=0.6)
    m.skin([[[-length, half, -11], [-length, half, 0]], [[0, half, -16], [0, half, 0]]], SKIN, (0, 1, 0), scale=0.6)
    m.box((-length + 10, half - 9, 0), (-6, half - 3, 11), SKIN, 0, axis='x', scale=0.5)
    fall = np.radians(-RAMP_FALL)
    # Hung from the hinge, its far end down.
    turn = np.array([[np.cos(fall), 0, np.sin(fall)], [0, 1, 0], [-np.sin(fall), 0, np.cos(fall)]])
    m.place(mark, turn, (edge[0] + 4, 0, edge[2] - 1))


def wing(m):
    lean = np.tan(np.radians(3.4))
    high = lambda y: WING + max(y - 590, 0) * lean  # noqa: E731
    sections = [(0, 330, 385, 0.165, high(0)), (420, 330, 385, 0.165, high(0)), (590, 326, 372, 0.160, high(590)), (1050, 290, 300, 0.145, high(1050)), (1440, 258, 236, 0.130, high(1440)), (1492, 244, 200, 0.105, high(1492)), (REACH + 8, 222, 140, 0.05, high(REACH) + 2)]
    skin = foil(m, sections, SKIN).skin
    skin.lay(rect(0, -5, 600, 1600), BELLY)
    # The rubber that breaks ice off the nose of the wing.
    skin.ink(rect(-20, 176, 20, 1478), SLATE, 1.0, 0.0)
    chord = lambda b: np.interp(b, [0, 590, 1050, 1440], [385, 372, 300, 236])  # noqa: E731
    for side in (-1, 1):
        # Flaps, ailerons, spars and ribs, each a share of the chord back from the nose.
        for share, start, end in ((0.70, 180, 1000), (0.72, 1010, 1430), (0.30, 176, 1470), (0.52, 176, 1470)):
            at = np.linspace(start, end, 8)
            skin.cut(line([(side * chord(v) * share * 1.03, v) for v in at], 2.6 if share >= 0.7 else 1.8), 0.9 if share >= 0.7 else 0.45, 2.0)
        for at in (180, 400, 602, 760, 1005, 1180, 1432):
            skin.cut(line([(0, at), (side * chord(at) * 1.05, at)], 2.0), 0.7 if at in (180, 1005, 1432) else 0.45, 2.0)
    # Mint at the tips, slanted like the band.
    skin.ink(poly([(-330, 1330), (0, 1392), (330, 1330), (330, 1392), (0, 1454), (-330, 1392)]), MINT, 1.0, 0.0)
    # Where feet may go, and soot behind the engines.
    skin.ink(lambda a, b: np.abs(rect(-250, 190, -90, 396)(a, b)) - 1.6, SLATE, 0.8, 0.0)
    skin.ink(rect(120, ENGINE - 40, 420, ENGINE - 6), SOOT, 0.30, 0.0)
    # The hump that carries it over the roof.
    hump = []
    for x, half, top in ((470, 40, 172), (420, 92, 192), (330, 128, 214), (180, 138, 224), (0, 134, 218), (-140, 104, 200), (-250, 36, 174)):
        turn = np.linspace(0, np.pi, 9)
        ring_ = np.stack([np.full(9, float(x)), half * np.cos(turn), 150 + (top - 150) * np.sin(turn) ** 0.8], 1)
        hump.append(ring_[ring_[:, 1] >= -1e-6][::-1])
    hump = np.array(hump)
    away = hump - [0, 0, 120]
    cover = m.skin(hump, SKIN, (away[:-1, :-1] + away[1:, 1:]) / 2 * [0, 1, 1])
    for at in (150, 400, 620):
        cover.cut(line([(at, 0), (at, 200)], 2.0), 0.5, 2.0)


def engine(m):
    """An engine under the wing: a round nose behind the propeller, an air scoop at its chin, an exhaust at its side."""
    stations = [(648, 34, 34, 128), (640, 46, 48, 127), (600, 58, 62, 126), (500, 64, 70, 128), (340, 64, 72, 136), (180, 58, 62, 146), (40, 42, 44, 158), (-70, 16, 18, 172)]
    turn = np.radians(90 - np.arange(14) * 360 / 14)
    power = 2 / 2.35
    rings = [np.stack([np.full(14, float(x)), ENGINE + wide * np.sign(np.cos(turn)) * np.abs(np.cos(turn)) ** power, z + tall * np.sign(np.sin(turn)) * np.abs(np.sin(turn)) ** power], 1) for x, wide, tall, z in stations]
    made = m.loft(rings, SKIN, crease=40.0, caps=(True, True))
    made.start.lay(disc(0, 0, 60), DARK_SKIN)
    skin = made.skin
    for at in (52, 150, 310, 470):
        skin.cut(line([(-260, at), (260, at)], 2.2), 0.7, 2.0)
    for at in (-120, 120):
        skin.cut(line([(at, 52), (at, 470)], 2.2), 0.7, 2.0)
    for at in np.arange(178, 292, 16):
        for side in (-62, 62):
            skin.cut(rect(side - 22, at, side + 22, at + 6, 2), 1.4, 2.0)
    skin.ink(rect(-300, 6, 300, 46), MINT, 1.0, 0.0)
    scoop = [np.array([(x, ENGINE + sy * wide, z + sz * tall) for sy, sz in ((-1, 0.7), (-0.8, -0.7), (-0.4, -1), (0.4, -1), (0.8, -0.7), (1, 0.7))]) for x, wide, tall, z in ((610, 27, 19, 58), (560, 31, 23, 57), (430, 30, 21, 62), (270, 16, 10, 78))]
    mouth = m.loft(scoop, SKIN, crease=40.0, caps=(True, False)).start
    mouth.lay(rect(-20, -24, 20, 24, 8), Stuff('void', (0.03, 0.03, 0.03)))
    pipe = m.loft([np.stack([np.full(8, x), ENGINE + y + 13 * np.cos(np.radians(np.arange(8) * 45)), z + 13 * np.sin(np.radians(np.arange(8) * 45))], 1) for x, y, z in ((350, 48, 112), (300, 68, 108), (232, 76, 107))], Stuff('airframe', (0.20, 0.17, 0.145)), caps=(False, True))
    pipe.end.lay(disc(0, 0, 10), Stuff('void', (0.02, 0.02, 0.02)))
    # Soot along the side behind the pipe.
    skin.ink(poly([(70, 420), (150, 420), (170, 640), (40, 640)]), SOOT, 0.40, 0.0)


def wheels(m):
    """The blister at the side the wheels fold into."""
    rings = []
    for x, out, low, top in ((300, 6, -120, -96), (262, 34, -152, -62), (170, 58, -170, -34), (0, 64, -174, -26), (-150, 56, -168, -34), (-262, 30, -146, -66), (-316, 5, -118, -96)):
        turn = np.linspace(np.pi / 2, -np.pi / 2, 8)
        c, s = np.cos(turn), np.sin(turn)
        rings.append(np.stack([np.full(8, float(x)), 146 + (out + 20) * np.abs(c) ** 0.75, (low + top) / 2 + (top - low) / 2 * np.sign(s) * np.abs(s) ** 0.75], 1))
    rings = np.array(rings)
    out = rings - [0, 130, -100]
    out[..., 0] *= 0.2
    chart = m.skin(rings, SKIN, (out[:-1, :-1] + out[1:, 1:]) / 2)
    wide = chart.high[1]
    chart.lay(rect(-5, wide * 0.52, 900, wide + 5), BELLY)
    chart.cut(lambda a, b, s=rect(130, wide * 0.60, 500, wide * 0.93, 10): np.abs(s(a, b)) - 1.5, 0.8, 2.0).cut(line([(315, wide * 0.60), (315, wide * 0.93)], 2.0), 0.8, 2.0)


def tail(m):
    # A high wide tailplane, and a fin that stands on its end.
    plane = foil(m, [(0, -900, 262, 0.12, 170), (300, -912, 232, 0.12, 170), (478, -920, 214, 0.11, 170)], SKIN).skin
    plane.ink(rect(-9, 40, 9, 462), SLATE, 1.0, 0.0)
    for side in (-1, 1):
        plane.cut(line([(side * 168, 70), (side * 146, 452)], 2.6), 0.9, 2.0).cut(line([(0, 252), (side * 250, 252)], 2.0), 0.45, 2.0)
    mark = m.mark()
    fin = foil(m, [(56, -932, 176, 0.09, 0), (92, -902, 230, 0.105, 0), (190, -902, 238, 0.11, 0), (430, -962, 176, 0.10, 0), (470, -986, 138, 0.07, 0)], SKIN, upright=True)
    m.warp(mark, lambda p: np.stack([p[..., 0], p[..., 1] + 482, p[..., 2]], -1))
    skin = fin.skin
    skin.ink(poly([(-300, 236), (0, 300), (300, 236), (300, 420), (0, 420), (-300, 420)]), MINT, 1.0, 0.0)
    skin.ink(poly([(-300, 204), (0, 268), (300, 204), (300, 218), (0, 282), (-300, 218)]), MINT, 1.0, 0.0)
    for side in (-1, 1):
        skin.cut(line([(side * 150, 30), (side * 158, 140), (side * 118, 380)], 2.6), 0.9, 2.0)
        skin.cut(line([(0, 128), (side * 260, 128)], 2.0), 0.45, 2.0)


def transport():
    m = Vehicle('SM_Drop_Plane')
    m.fineness = 0.5
    fuselage(m)
    ramp(m)
    wing(m)
    engine(m)
    wheels(m)
    tail(m)
    m.reflect(0)
    # What is not the same on both sides: the tip lights, the aerials on the roof.
    tip = WING + (REACH - 590) * np.tan(np.radians(3.4))
    for side, color in ((-1, (0.75, 0.10, 0.08)), (1, (0.10, 0.70, 0.30))):
        m.box((176, side * (REACH - 4) - 5, tip - 5), (208, side * (REACH - 4) + 5, tip + 5), Stuff('airframe', color), 0, axis='x')
    for x, tall in ((560, 34), (-520, 28)):
        m.extrude([(x - 15, 168), (x + 15, 168), (x + 3, 176 + tall), (x - 10, 176 + tall)], -1.6, 1.6, SLATE_PLAIN, 0, axis='y')
    m.sockets = {'PropLeft': (656.0, -ENGINE, 128.0), 'PropRight': (656.0, ENGINE, 128.0)}
    return m


SLATE_PLAIN = Stuff('airframe', SLATE)


def propeller():
    """Five broad blades round a pointed hub, turning about x."""
    m = Vehicle('SM_Drop_Propeller')
    m.fineness = 0.7
    m.lathe((0, 0, 0), (1, 0, 0), [(-6, 33), (10, 33), (34, 27), (56, 15), (68, 0.4)], 12, Stuff('airframe', MINT), crease=40.0)
    mark = m.mark()
    rings = []
    for reach, chord, thick, twist in ((26, 15, 9, 62), (62, 32, 7, 50), (120, 40, 5, 36), (176, 36, 3.6, 27), (204, 24, 2.4, 24)):
        c, s = np.cos(np.radians(twist)), np.sin(np.radians(twist))
        flat = np.array([(-0.5, 0), (-0.15, 0.55), (0.3, 0.4), (0.5, 0), (0.3, -0.25), (-0.15, -0.3)]) * [chord, thick]
        rings.append(np.stack([14 + flat[:, 0] * s + flat[:, 1] * c, flat[:, 0] * c - flat[:, 1] * s, np.full(6, float(reach))], 1))
    blade = m.loft(rings, SLATE_PLAIN, crease=45.0, caps=(False, True)).skin
    blade.ink(rect(-60, 152, 60, 172), MINT, 1.0, 0.0)
    until = m.mark()
    for k in range(1, 5):
        m.repeat(mark, turn_about('x', 72 * k), until=until)
    # What the eye makes of blades that turn: a faint disc, its middle at 0.5, 0.5 of the blur's own material.
    m.pane([[[16, -SWEEP, -SWEEP], [16, SWEEP, -SWEEP]], [[16, -SWEEP, SWEEP], [16, SWEEP, SWEEP]]], (0, 0), (1, 1), (1, 0, 0))
    return m


# ---------------------------------------------------------------------------------------------------------------------
# The canopy.

#: Cells, the lines' length, half the arc the wing spans (degrees) and its depth from nose to tail.
CELLS, LINES, ARC, CHORD = 9, 420.0, 49.0, 225.0
#: Flat strips a cell is made of, from seam to seam.
SPLIT = 4


def canopy():
    m = Vehicle('SM_Drop_Canopy')
    m.fineness = 1.0
    turns = np.radians(np.linspace(-ARC, ARC, CELLS * SPLIT + 1))
    # Round at the nose, thickest at a third of the way back, thin at the tail.
    depth = np.array([0.0, 0.045, 0.15, 0.34, 0.58, 0.80, 1.0])
    upper = np.array([0.56, 0.84, 1.0, 1.0, 0.74, 0.40, 0.05]) * 38.0
    #: The rows the underside keeps: it is flat from front to back.
    keep = np.array([0, 2, 4, 6])
    # Every cell bellies out between its seams.
    belly = np.sin(np.pi * (np.arange(len(turns)) % SPLIT) / SPLIT)
    end = np.abs(turns) / turns[-1]

    def sheet(shares, rise, puff):
        rows = []
        for share, up in zip(shares, rise):
            # The outer cells are shorter and flatter, so the wing is round in plan and its ends are no blades.
            trim = 1 - 0.32 * end ** 3.2
            reach = LINES + up * (1 - 0.45 * end ** 4) + puff * belly * (1 - share * 0.5)
            x = 66 - 0.30 * CHORD * (1 - trim) - share * CHORD * trim
            rows.append(np.stack([x, reach * np.sin(turns), reach * np.cos(turns)], 1))
        return np.array(rows)
    top, low = sheet(depth, upper, 15.0), sheet(depth[keep], np.zeros(4), -9.0)
    away = top * [0, 1, 1]
    over = m.skin(top, CLOTH, (away[:-1, :-1] + away[1:, 1:]) / 2, crease=62.0)
    away = low * [0, 1, 1]
    under = m.skin(low, LIT_CLOTH, -(away[:-1, :-1] + away[1:, 1:]) / 2, crease=62.0, scale=1.0)
    nose = m.skin(np.stack([low[0], top[0]]), Stuff('void', (0.075, 0.085, 0.088)), (1, 0, 0), scale=0.4)
    m.skin(np.stack([low[-1], top[-1]]), CLOTH, (-1, 0, 0), scale=0.5)
    for column, side in ((0, -1.0), (-1, 1.0)):
        m.skin(np.stack([low[:, column], top[keep, column]]), Stuff('sailcloth', MINT), (0, side, -0.4), scale=0.5)
        # The flap that hangs from each end and keeps it straight, its lower edge a curve.
        drop = low[:, column] + np.array([[-6, side * 3, -10], [-4, side * 5, -36], [4, side * 5, -34], [10, side * 3, -8]])
        for out in (side, -side):
            m.skin(np.stack([low[:, column], drop]), Stuff('sailcloth', LIT_MINT), (0, out, 0), scale=0.5)
    tucks = np.random.default_rng(41)
    for chart in (over, under):
        long, wide = chart.high
        cell = wide / CELLS
        for k in range(CELLS):
            if k % 2 == 0:
                chart.ink(rect(-9, k * cell, long + 9, (k + 1) * cell), LIT_MINT if chart is under else MINT, 1.0, 0.0)
        # A pale chevron over the middle, to be known by from far off.
        middle = wide / 2
        chart.ink(poly([(40, middle), (110, middle - cell * 1.5), (110 + 42, middle - cell * 1.5), (82, middle), (110 + 42, middle + cell * 1.5), (110, middle + cell * 1.5)]), (0.86, 0.87, 0.83), 1.0, 0.0)
        for k in range(1, CELLS):
            chart.cut(line([(0, k * cell), (long, k * cell)], 3.0), 1.2, 3.0)
            # The cloth pulls into tucks at its seams, fanning out over the cells either side: longest behind the nose.
            for way in (-1, 1):
                for share in np.arange(0.05, 0.97, 0.085):
                    at = (share + tucks.uniform(-0.02, 0.02)) * long
                    run = cell * tucks.uniform(0.22, 0.5) * (1.1 - 0.5 * share)
                    bend = tucks.uniform(-0.1, 0.45) * run
                    chart.cut(line([(at, k * cell), (at + bend * 0.35, k * cell + way * run * 0.5), (at + bend, k * cell + way * run)], 2.6), 0.75 * tucks.uniform(0.5, 1.0), 4.5)
        for share in (0.15, 0.34, 0.58, 0.80):
            chart.cut(line([(share * long, 0), (share * long, wide)], 1.4), 0.35, 2.0)
    for k in range(1, CELLS):
        nose.ink(rect(-9, k * nose.high[1] / CELLS - 5, 99, k * nose.high[1] / CELLS + 5), PALE, 1.0, 0.0)

    # Lines from every seam to four risers, gathered half way; three sides are enough for a cord.
    cord = m.chart((-2, 0), (6, 30), CORD, 0.3)
    web = m.chart((-4, 0), (16, 30), WEB, 0.3)

    def tie(p, q, radius, chart):
        p, q = np.asarray(p, float), np.asarray(q, float)
        ahead = (q - p) / np.linalg.norm(q - p)
        side = np.cross(ahead, [1.0, 0, 0])
        side /= np.linalg.norm(side)
        up = np.cross(side, ahead)
        corner = [side * np.cos(t) + up * np.sin(t) for t in np.radians((90, 210, 330))]
        group = m._group()
        for k in range(3):
            a, b = corner[k] * radius, corner[(k + 1) % 3] * radius
            quad = np.array([p + a, q + a, q + b, p + b])
            m._put(quad[[[0, 1, 2], [0, 2, 3]]], np.array([[0, 0], [0, 30], [2, 30], [2, 0.0]])[[[0, 1, 2], [0, 2, 3]]], chart, 90.0, group, a + b)
    for side in (-1, 1):
        for front, share in ((True, 0.10), (False, 0.68)):
            riser = np.array([10.0 if front else -14.0, side * 21.0, 62.0])
            seams = [k for k in range(CELLS + 1) if (k * 2 - CELLS) * side > 0]
            row = 1 if front else 2
            ends = [low[row, SPLIT * k] for k in seams]
            knots = []
            for pair in (ends[:2], ends[2:]):
                knot = riser + (np.mean(pair, 0) - riser) * 0.52
                knots.append(knot)
                for end in pair:
                    tie(knot, end, 1.2, cord)
            for knot in knots:
                tie(riser, knot, 1.5, cord)
            tie((riser[0] * 0.4, side * 17.0, 4.0), riser, 2.6, web)
    return m


# ---------------------------------------------------------------------------------------------------------------------

def make(size=2048):
    models = [transport(), propeller(), canopy()]
    sheet = VehicleSheet('Drop', models, size, 3.0)
    print('%.2f pixels a cm; %s' % (sheet.density, ', '.join('%s %d' % (m.name, m.triangles()) for m in models)), flush=True)
    return sheet


def halved(sheet):
    """The sheet at half its size: painted large and shown small, which keeps its lines smooth. For phones."""
    def small(values):
        rows = values.reshape(sheet.size // 2, 2, sheet.size // 2, 2, -1).mean((1, 3))
        return rows if values.ndim == 3 else rows[..., 0]
    for name in ('color', 'rough', 'metal', 'shade', 'normal'):
        setattr(sheet, name, small(getattr(sheet, name)))
    sheet.normal /= np.linalg.norm(sheet.normal, axis=-1, keepdims=True)
    sheet.size, sheet.density = sheet.size // 2, sheet.density / 2
    return sheet


def cloud(folder=None, size=256):
    """Soft puffs without an edge, for the cloud that streams over the screen: the near layer in red, the far one in green."""
    from PIL import Image
    from ItemModeller import OUT
    steps = np.fft.fftfreq(size) * size
    far = np.hypot(*np.meshgrid(steps, steps))
    layers = []
    for seed, widest, fall in ((3, 1.6, 2.9), (8, 2.2, 2.6)):
        waves = np.fft.fft2(np.random.default_rng(seed).normal(size=(size, size)))
        grown = np.real(np.fft.ifft2(waves / np.maximum(far, widest) ** fall * (far > 0)))
        grown = (grown - grown.mean()) / grown.std()
        heap = np.clip((grown + 0.9) / 2.9, 0, 1)
        layers.append(heap * heap * (3 - 2 * heap))
    picture = np.stack(layers + [np.zeros((size, size))], -1)
    os.makedirs(folder or OUT, exist_ok=True)
    Image.fromarray((picture * 255 + 0.5).astype(np.uint8)).save(os.path.join(folder or OUT, 'DropCloud.png'))


VIEWS = {
    # As the players see it: behind and above, then the way out, from the front and from below.
    'plane_game': ('SM_Drop_Plane', (-2900, 0, 1250), (0, 0, 60), 55),
    'plane_side': ('SM_Drop_Plane', (900, 3600, 500), (-40, 0, 60), 40),
    'plane_front': ('SM_Drop_Plane', (2700, -1700, 350), (100, 0, 40), 45),
    'plane_out': ('SM_Drop_Plane', (-2300, 500, -420), (-300, 0, 20), 45),
    'plane_ramp': ('SM_Drop_Plane', (-1350, 260, -150), (-300, 0, -40), 60),
    'propeller': ('SM_Drop_Propeller', (520, 260, 120), (0, 0, 0), 50),
    'canopy_game': ('SM_Drop_Canopy', (-790, 0, 570), (0, 0, 150), 90),
    'canopy_front': ('SM_Drop_Canopy', (1250, 700, 250), (0, 0, 380), 45),
    'canopy_top': ('SM_Drop_Canopy', (-700, 600, 1500), (0, 0, 400), 45),
}


def pictures(sheet, folder, names=None):
    from ItemModeller import render
    os.makedirs(folder, exist_ok=True)
    for name in names or VIEWS:
        model, eye, target, fov = VIEWS[name]
        render(sheet, model, eye, target, 1200, 680, fov, background=(0.60, 0.68, 0.76)).save(os.path.join(folder, name + '.jpg'), quality=92)


if __name__ == '__main__':
    if sys.argv[1:] == ['cloud']:
        cloud()
        sys.exit()
    made = make()
    if len(sys.argv) > 1:
        pictures(halved(made.bake(16)), sys.argv[1], sys.argv[2:])
    else:
        halved(made.bake(48)).save()
        cloud()
