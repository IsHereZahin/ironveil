"""What moves on the drop's transport (BuildDrop.py): wheels, legs and their doors, flaps, propeller blades and the ramp's
rams, one mesh on bones, so that all of it is one thing to draw.

Every bone stands at the place its part turns about and lies along the aircraft's axes; the parts are modelled as they stand
on the ground: wheels down, flaps in, one blade of each propeller up. The code (IronveilDropWorks) moves the bones.

Levels of detail: `works(0)` for whoever stands beside it, 1 from about 15 m, 2 from about 60 m, and 3 for the flight over the
land, where the wheels are away and only the rams show under the open tail. All wear the first one's charts.
"""
import numpy as np

from DropAirframe import (BELLY, BODY, DARK_SKIN, FLOOR, GREY, GROUND, HINGE, HUBS, LAMP_GLASS, MAIN_AT, MAIN_OUT, MAIN_WELL, NOSE_AT, NOSE_WELL, NOSE_WELL_SHUT, SEAM, SKIN, STEEL, SWEEP, VOID, WARNING,
                          AMBER, aerofoil, all_hubs, dots, wing_at)
from ItemModeller import Stuff, disc, line, rect, ring, turn_about
from VehicleCraft import Vehicle

RUBBER = Stuff('rubber', (0.135, 0.135, 0.138))
RIM = Stuff('airframe', (0.560, 0.575, 0.585), soiled=0.6)
OLEO = Stuff('airframe', (0.520, 0.535, 0.545), soiled=0.5)
BLADE = Stuff('airframe', (0.105, 0.110, 0.116), kept=1.0)
#: The edges of the doors stand out, so that nobody walks into one.
EDGE = Stuff('airframe', WARNING)
#: The blades' reach as they are modelled, before they are cut to the hubs' room.
BLADE_LONG = 204.0

#: Radius and half breadth of the main and the nose wheels: as big as their wells still take them in.
MAIN_WHEEL, NOSE_WHEEL = (64.0, 19.0), (42.0, 11.0)
NOSE_APART, NOSE_PIVOT = 17.0, -108.0
MAIN_AXLE, NOSE_AXLE = GROUND + MAIN_WHEEL[0], GROUND + NOSE_WHEEL[0]
#: How far the nose leg's piston reaches from under its cylinder down to the axle.
NOSE_AXLE_DEEP = -160.0 - NOSE_AXLE
#: How far off the middle the lamps on the nose leg's doors sit, the doors shut.
LAMP_OFF = 9.0
#: Where the ram hangs in the hold and where it holds the ramp (along it from the hinge, over its top).
RAM_AT, RAM_HOLDS, RAM_OUT = (-398.0, -22.0), (188.0, 7.0), 101.0
#: How far down the ramp lies in the models (the code turns it from there).
RAMP_DOWN = 12.3


class Works(Vehicle):
    """Parts on bones: `at` begins a bone, and what is made from there on hangs on it."""

    def __init__(self, name):
        super().__init__(name)
        self.bones, self.current = [('Root', (0.0, 0.0, 0.0))], 'Root'

    def bone(self, name, place):
        if name not in [b[0] for b in self.bones]:
            self.bones.append((name, tuple(float(v) for v in place)))
        return name

    def hang(self, mark, name, until=None):
        for part in self.parts[mark:until]:
            part.bone = name

    def other_side(self, mark, name, until=None):
        """The same on the left, on a bone of its own."""
        start = self.mark()
        until = start if until is None else until
        self.reflect(mark, until)
        self.hang(start, name)

    def tube(self, path, radius, sides, stuff, **more):
        """A bar whose ends are out of sight: without its two caps."""
        made = self.bar(path, radius, sides, stuff, mirror=False, **more)
        del self.parts[-2:], self.charts[-2:]
        return made

    def drop(self, mark):
        """Not drawn at this level. Its charts stay, so every level counts them alike."""
        del self.parts[mark:]


def wheel(m, middle, radius, half, sides, bolts):
    """A tyre with a flat tread about its rim, its hub seen from outside (y up); inside it is only closed."""
    rim = radius * 0.52
    mark = m.mark()
    tyre = m.lathe((0, 0, 0), (0, 1, 0), [(-half * 0.80, rim), (-half, rim + (radius - rim) * 0.52), (-half * 0.74, radius - 1.0), (half * 0.74, radius - 1.0), (half, rim + (radius - rim) * 0.52), (half * 0.80, rim)],
                   sides, RUBBER, crease=62.0, scale=1.0)
    tread = tyre.runs[0]
    for low, share in ((0.36, 1.6), (0.455, 1.8), (0.545, 1.8), (0.64, 1.6)):
        at = tread.high[1] * low
        tread.cut(line([(0, at), (tread.high[0], at)], share), 1.0, 0.9)
    for at in (0.20, 0.80):
        tread.lift(line([(0, tread.high[1] * at), (tread.high[0], tread.high[1] * at)], 1.0), 0.4, 0.8)
    # Its hub: a dish with holes round a cap.
    dish = m.lathe((0, 0, 0), (0, 1, 0), [(half * 0.80, rim), (half * 0.30, rim * 0.88), (half * 0.42, 0.0)], sides, RIM, crease=30.0, scale=1.6)
    face = dish.runs[-1]
    face.lay(ring(0, 0, rim * 0.90, rim * 0.10), STEEL)
    for turn in np.arange(bolts) * 2 * np.pi / bolts:
        hole = disc(rim * 0.60 * np.sin(turn), rim * 0.60 * np.cos(turn), rim * 0.115)
        face.cut(hole, 1.4, 1.0).lay(hole, VOID)
        bolt = disc(rim * 0.33 * np.sin(turn + 0.3), rim * 0.33 * np.cos(turn + 0.3), rim * 0.045)
        face.lift(bolt, 0.6, 0.5).lay(bolt, STEEL)
    face.lift(disc(0, 0, rim * 0.21), 1.6, 1.6).lay(disc(0, 0, rim * 0.21), STEEL).ink(ring(0, 0, rim * 0.74, rim * 0.035), GREY, 0.7, 0.3)
    back = m.lathe((0, 0, 0), (0, 1, 0), [(-half * 0.70, 0.0), (-half * 0.80, rim)], max(sides // 2, 6), RIM.but(soiled=0.8), scale=0.6)
    back.runs[0].lay(ring(0, 0, rim * 0.5, rim * 0.6), DARK_SKIN)
    m.place(mark, shift=middle)
    return mark


def main_gear(m, detail):
    sides = (22, 16, 8, 8)[detail]
    mark = wheel(m, (MAIN_AT, MAIN_OUT, MAIN_AXLE), *MAIN_WHEEL, sides, 8)
    end = m.mark()
    m.hang(mark, m.bone('WheelRF', (MAIN_AT, MAIN_OUT, MAIN_AXLE)))
    m.bone('WheelRR', (-MAIN_AT, MAIN_OUT, MAIN_AXLE))
    start = m.repeat(mark, shift=(-2 * MAIN_AT, 0, 0), until=end)
    m.hang(start, 'WheelRR')
    rear = m.mark()
    m.other_side(mark, m.bone('WheelLF', (MAIN_AT, -MAIN_OUT, MAIN_AXLE)), end)
    m.other_side(start, m.bone('WheelLR', (-MAIN_AT, -MAIN_OUT, MAIN_AXLE)), rear)

    # The leg between its wheels: an oleo down to a beam at their inner side, an axle at each end of it, a pair of links.
    leg = m.mark()
    high, inner = -112.0, MAIN_OUT - MAIN_WHEEL[1] - 4.0
    m.lathe((0, MAIN_OUT - 3, high), (0, 0, -1), [(0, 9), (36, 9), (36, 6), (62, 6)], 8 if detail < 2 else 5, OLEO, scale=0.7)
    m.box((-MAIN_AT - 5, inner - 3.5, MAIN_AXLE - 6), (MAIN_AT + 5, inner + 3.5, MAIN_AXLE + 7), OLEO, 0, axis='x', scale=0.7)
    m.box((-8, inner + 2, MAIN_AXLE - 6), (8, MAIN_OUT + 4, MAIN_AXLE + 6), OLEO, 0, axis='y', scale=0.7, caps=(False, True))
    fine = m.mark()
    for x in (-MAIN_AT, MAIN_AT):
        m.bar([(x, inner, MAIN_AXLE), (x, MAIN_OUT - MAIN_WHEEL[1] * 0.6, MAIN_AXLE)], 6.0, 6, STEEL, scale=0.6)
    m.bar([(15, MAIN_OUT + 2, high - 30), (24, MAIN_OUT + 2, high - 50), (9, MAIN_OUT + 2, MAIN_AXLE + 2)], 2.6, 4, STEEL, scale=0.7)
    if detail > 1:
        m.drop(fine)
    m.hang(leg, m.bone('MainRight', (0, MAIN_OUT, MAIN_AXLE)))
    m.other_side(leg, m.bone('MainLeft', (0, -MAIN_OUT, MAIN_AXLE)))

    # What shows of the well, and its doors, hinged along its edges and closed in the models.
    half, near, far, foot = MAIN_WELL
    well = m.mark()
    dark = m.skin([[[half, near, foot], [half, far, foot]], [[-half, near, foot], [-half, far, foot]]], VOID, (0, 0, -1), scale=0.25)
    for at in np.linspace(20, 2 * half - 20, 6):
        dark.ink(line([(at, 0), (at, far - near)], 4.0), (0.11, 0.115, 0.115), 0.9, 0.0)
    m.reflect(well)
    m.hang(well, m.bone('Wells', (0, 0, 0)))
    middle = (near + far) / 2
    for name, edge, sign in (('In', near, 1), ('Out', far, -1)):
        door = m.mark()
        panel(m, [(half, edge), (half, middle - sign * 0.8), (-half, middle - sign * 0.8), (-half, edge)], lambda x, y: foot - 0.8)
        m.hang(door, m.bone('DoorR' + name, (0, edge, foot - 0.8)))
        m.other_side(door, m.bone('DoorL' + name, (0, -edge, foot - 0.8)))


def panel(m, outline, high, thick=2.2):
    """A door's plate: its outside as the skin round it, its inside ribbed."""
    (x0, y0), (_, y1), (x1, _), _ = outline
    place = lambda x, y, up: (x, y, high(x, y) + up)  # noqa: E731
    outer = m.skin([[place(x, y0, 0), place(x, y1, 0)] for x in (x0, x1)], BELLY, (0, 0, -1), scale=0.8)
    outer.ink(dots([(4, 3.2), (outer.high[0] - 4, 3.2)], 9.0, 0.75), SEAM, 0.3, 0.0)
    inner = m.skin([[place(x, y0, thick), place(x, y1, thick)] for x in (x0, x1)], OLEO, (0, 0, 1), scale=0.6)
    for at in np.arange(12, inner.high[0] - 6, 26.0):
        hollow = rect(at, 3, at + 19, inner.high[1] - 3, 3)
        inner.cut(hollow, 1.2, 1.6).shade(hollow, 0.35, 3.0)
    m.skin([[place(x, y1, 0), place(x, y1, thick)] for x in (x0, x1)], EDGE, (0, np.sign(y1 - y0), 0), scale=0.6)
    for x, sign in ((x0, 1), (x1, -1)):
        m.skin([[place(x, y0, 0), place(x, y1, 0)], [place(x, y0, thick), place(x, y1, thick)]], OLEO, (sign, 0, 0), scale=0.4)


def nose_gear(m, detail):
    sides = (18, 14, 8, 8)[detail]
    mark = wheel(m, (NOSE_AT, NOSE_APART, NOSE_AXLE), *NOSE_WHEEL, sides, 6)
    m.hang(mark, m.bone('NoseWheels', (NOSE_AT, 0, NOSE_AXLE)))
    m.other_side(mark, 'NoseWheels')
    # The part that is steered: the bright piston, the axle, the links behind it.
    fork = m.mark()
    m.lathe((NOSE_AT, 0, -160), (0, 0, -1), [(0, 5.0), (NOSE_AXLE_DEEP, 5.0)], 8 if detail < 2 else 5, STEEL, scale=0.9)
    m.bar([(NOSE_AT, -NOSE_APART + 4, NOSE_AXLE), (NOSE_AT, NOSE_APART - 4, NOSE_AXLE)], 5.0, 6, OLEO, scale=0.7)
    fine = m.mark()
    m.bar([(NOSE_AT - 7, 0, -154), (NOSE_AT - 21, 0, -174), (NOSE_AT - 6, 0, -190)], 2.6, 4, OLEO, scale=0.8)
    if detail > 1:
        m.drop(fine)
    m.hang(fork, m.bone('NoseFork', (NOSE_AT, 0, NOSE_AXLE)))
    # The leg it slides in, and the stay that holds it.
    leg = m.mark()
    m.lathe((NOSE_AT, 0, NOSE_PIVOT + 6), (0, 0, -1), [(0, 8.5), (58, 8.5), (58, 5.2)], 8 if detail < 2 else 5, OLEO, scale=0.9)
    fine = m.mark()
    for y in (-7, 7):
        m.bar([(NOSE_AT - 4, y * 0.8, -150), (NOSE_AT - 34, y * 1.6, -112)], 3.0, 4, OLEO, scale=0.6)
    if detail > 1:
        m.drop(fine)
    m.hang(leg, m.bone('NoseLeg', (NOSE_AT, 0, NOSE_PIVOT)))

    back, front, half = NOSE_WELL
    under = lambda x, y: BODY.belly(x, abs(y))  # noqa: E731
    well = m.mark()
    m.skin([[[x, y, under(x, y) - 0.6] for y in (0, half)] for x in (front, (front + back) / 2, back)], VOID, (0, 0, -1), scale=0.25)
    m.reflect(well)
    m.hang(well, 'Wells')
    # Two pairs of doors: those beside the leg stay open, the front ones shut again behind the leg and lie in the belly's skin.
    for name, fore, aft in (('DoorN%s', NOSE_WELL_SHUT - 0.8, back), ('DoorN%sFront', front, NOSE_WELL_SHUT + 0.8)):
        door = m.mark()
        panel(m, [(fore, half), (fore, 0.8), (aft, 0.8), (aft, half)], lambda x, y: under(x, y) - 1.8)
        pivot = ((fore + aft) / 2, half, under((fore + aft) / 2, half) - 1.8)
        if aft == back:
            # A lamp at the free edge of each: with the doors laid back it looks ahead from beside the wheels.
            lit = m.mark()
            lamp = m.lathe((fore - 4, LAMP_OFF, pivot[2] + 11.0), (1, 0, 0), [(-9, 4.5), (4, 9), (3.2, 0)], 8, OLEO, scale=1.0)
            lamp.runs[-1].lay(disc(0, 0, 7.8), LAMP_GLASS)
            if detail > 1:
                m.drop(lit)
        m.hang(door, m.bone(name % 'R', pivot))
        m.other_side(door, m.bone(name % 'L', (pivot[0], -half, pivot[2])))


#: Where the flaps lie in the wing, as shares of its chord: their nose, and their own chord.
FLAP_NOSE, FLAP_CHORD = 0.665, 0.262


def flaps(m, detail):
    for name, start, end in (('FlapIn', 206.0, 342.0), ('FlapMiddle', 436.0, 682.0), ('FlapOut', 778.0, 938.0)):
        mark, rings = m.mark(), []
        for reach in (start, end):
            nose, chord, thick, high = wing_at(reach)
            flat = aerofoil(chord * FLAP_CHORD, 0.13, count=4 if detail < 2 else 2, camber=0.03)
            rings.append(np.stack([nose - chord * FLAP_NOSE - flat[:, 0], np.full(len(flat), reach), high + chord * 0.018 + flat[:, 1]], 1))
        made = m.loft(rings, SKIN, crease=50.0, caps=(True, True), scale=0.55)
        skin, length = made.skin, end - start
        skin.lay(rect(0, -2, 200, length + 2), BELLY)
        skin.ink(rect(-12, -2, 12, length + 2), DARK_SKIN.color, 0.8, 0.0)
        for at in np.linspace(0, length, 4)[1:-1]:
            skin.cut(line([(-150, at), (150, at)], 1.8), 0.6, 1.5).ink(line([(-150, at), (150, at)], 1.4), SEAM, 0.6, 0.0)
        # It turns about its nose; the code slides it out before.
        nose, chord, _, high = wing_at((start + end) / 2)
        m.hang(mark, m.bone(name, (nose - chord * (FLAP_NOSE + 0.05), 0, high + chord * 0.018)))
        other = m.mark()
        m.reflect(mark)
        m.hang(other, name)


def blades(m, detail):
    """Five broad blades at each hub, bent back at the tips, twisted from the root out."""
    mark = m.mark()
    rings = []
    share = SWEEP / 212.0
    for out, wide, thick, turn, back in ((22, 19, 6.5, 58, 0), (78, 32, 3.4, 42, -1), (146, 34, 2.0, 30, 1), (188, 25, 1.4, 24, 7), (BLADE_LONG, 11, 0.8, 22, 13)):
        c, s = np.cos(np.radians(turn)), np.sin(np.radians(turn))
        ring_ = []
        for along, over in ((0.42, 0.0), (0.06, 0.62), (-0.58, 0.0), (0.0, -0.38)):
            a, b = along * wide - back, over * thick
            # Along the way it turns (y) and forward (x), pitched by its twist.
            ring_.append(((a * s + b * c) * 0.95 + 4.0, (a * c - b * s) * 0.95, out * share))
        rings.append(ring_)
    rings = np.array([rings[k] for k in ((0, 1, 3, 4) if detail < 2 else (0, 1, 4))])
    rings = np.concatenate([rings, rings[:, :1]], 1)
    # Each of its four faces a strip that knows its own outside: so thin and twisted, the way from its middle does not tell.
    wide = np.linalg.norm(np.diff(rings, axis=1), axis=2)
    round_ = np.concatenate([np.zeros((len(rings), 1)), np.cumsum(wide, 1)], 1) - wide.sum(1, keepdims=True) / 2
    top = rings[-1, 0, 2] - rings[0, 0, 2]
    skin, group = m.chart((round_.min(), 0), (round_.max(), top), BLADE, 0.9), m._group()
    for face in range(4):
        side = rings[:, face + 1] - rings[:, face]
        out = np.cross((0, 0, 1.0), side)
        m.panel(rings[:, face:face + 2], np.stack([round_[:, face:face + 2], np.broadcast_to(rings[:, :1, 2] - rings[0, 0, 2], (len(rings), 2))], -1), skin, ((out[1:] + out[:-1]) / 2)[:, None], group=group, crease=70.0)
    skin.ink(rect(-100, top - 11, 100, top + 1), AMBER, 0.95, 0.15)
    one = m.mark()
    for k in range(1, 5):
        m.repeat(mark, turn_about('x', 72.0 * k), until=one)
    end = m.mark()
    for k, hub in enumerate(all_hubs()):
        start = m.repeat(mark, shift=hub, until=end)
        m.hang(start, m.bone('Propeller%d' % (k + 1), hub))
    del m.parts[mark:end]


def rams(m, detail):
    """The two rams that let the ramp down: a body hung in the hold, a bright rod out of it to the ramp's eye."""
    fall = np.radians(RAMP_DOWN)
    top = np.array([RAM_AT[0], RAM_AT[1]])
    foot = np.array([HINGE - RAM_HOLDS[0] * np.cos(fall) - RAM_HOLDS[1] * np.sin(fall), FLOOR - RAM_HOLDS[0] * np.sin(fall) + RAM_HOLDS[1] * np.cos(fall)])
    way = (foot - top) / np.linalg.norm(foot - top)
    at = lambda p, d: (p[0] + way[0] * d, RAM_OUT, p[1] + way[1] * d)  # noqa: E731
    sides = (8, 5, 5, 4)[detail]
    mark = m.mark()
    m.lathe(at(top, 0), (way[0], 0, way[1]), [(-4, 0), (-4, 5), (4, 5), (4, 6.5), (128, 6.5), (128, 3)], sides, OLEO, scale=0.7)
    slender(m, mark, detail)
    m.reflect(mark)
    m.hang(mark, m.bone('RamBody', (top[0], 0, top[1])))
    mark = m.mark()
    m.lathe(at(foot, -138), (way[0], 0, way[1]), [(0, 3.2), (134, 3.2), (134, 5), (142, 5), (142, 0)], sides, STEEL, scale=0.7)
    slender(m, mark, detail)
    m.reflect(mark)
    m.hang(mark, m.bone('RamRod', (foot[0], 0, foot[1])))


def slender(m, mark, detail):
    """From behind the aircraft in the air only the longest piece of a turned part is left."""
    if detail > 2:
        long = max(m.parts[mark:], key=lambda part: np.ptp(part.points[..., 0]))
        m.parts[mark:] = [part for part in m.parts[mark:] if part.chart is long.chart]


def works(detail=0):
    m = Works('DropWorks')
    m.fineness = 1.0
    main_gear(m, detail)
    nose_gear(m, detail)
    flaps(m, detail)
    blades(m, detail)
    if detail > 2:
        m.drop(0)
    rams(m, detail)
    return m


# ---------------------------------------------------------------------------------------------------------------------
# How the bones stand, for pictures: the same sums as IronveilDropWorks.cpp.

#: The main legs rise straight into their wells; the flaps slide back and down before they turn.
MAIN_RISES, FLAP_BACK, FLAP_DOWN, FLAP_TURN = 62.0, 62.0, 14.0, 38.0
#: The doors: the way each opens (rolled to the right 1), how far (degrees), and whether it shuts again once the leg is through.
#: All that stand before a wheel lie back against the skin beside their well: hanging straight down they hid the tyres.
DOORS = (('DoorRIn', 1, 86.0, False), ('DoorLIn', -1, 86.0, False), ('DoorROut', -1, 200.0, False), ('DoorLOut', 1, 200.0, False),
         ('DoorNR', -1, 176.0, False), ('DoorNL', 1, 176.0, False), ('DoorNRFront', -1, 100.0, True), ('DoorNLFront', 1, 100.0, True))
#: The gear's way at which the front doors begin to shut again.
SHUTS_FROM = 0.88
#: Degrees from one propeller to the next: alike, the four would look like one stamp.
PROPELLERS_APART = 26.0


def eased(value):
    value = np.clip(value, 0.0, 1.0)
    return float(value * value * (3 - 2 * value))


def pose(gear=1.0, flap=0.0, ramp=RAMP_DOWN, rolled=0.0, spin=0.0):
    """Every bone's turn (3 x 3), place and size with the wheels, flaps and ramp so far out."""
    rest = dict(works(3).bones) if not _REST else _REST
    _REST.update(rest)
    doors, legs, shown = eased(gear / 0.35), eased((gear - 0.25) / 0.75), 1.0 if gear > 0 else 0.0
    out = {name: (np.eye(3), np.array(place), 1.0) for name, place in rest.items()}
    up = np.array([0.0, 0.0, (1 - legs) * MAIN_RISES])
    for name in ('WheelRF', 'WheelRR', 'WheelLF', 'WheelLR', 'MainRight', 'MainLeft'):
        turn = turn_about('y', np.degrees(rolled / MAIN_WHEEL[0])) if name.startswith('Wheel') else np.eye(3)
        out[name] = (turn, np.array(rest[name]) + up, shown)
    out['Wells'] = (np.eye(3), np.zeros(3), shown)
    for name, sign, turn, again in DOORS:
        open_ = doors * (1 - eased((gear - SHUTS_FROM) / (1 - SHUTS_FROM)) if again else 1)
        out[name] = (turn_about('x', -sign * turn * open_), np.array(rest[name]), shown)
    leg, hip = turn_about('y', -90.0 * (1 - legs)), np.array(rest['NoseLeg'])
    out['NoseLeg'] = (leg, hip, shown)
    axle = leg @ (np.array(rest['NoseFork']) - hip) + hip
    out['NoseFork'] = (leg, axle, shown)
    out['NoseWheels'] = (leg @ turn_about('y', np.degrees(rolled / NOSE_WHEEL[0])), axle, shown)
    for name in ('FlapIn', 'FlapMiddle', 'FlapOut'):
        out[name] = (turn_about('y', -FLAP_TURN * flap), np.array(rest[name]) - np.array([FLAP_BACK, 0, FLAP_DOWN]) * eased(flap / 0.6), 1.0)
    for k in range(4):
        name = 'Propeller%d' % (k + 1)
        out[name] = (turn_about('x', -(spin + PROPELLERS_APART * k)), np.array(rest[name]), 1.0)
    # The rams' eyes go with the ramp; each half looks at the other.
    c, s = np.cos(np.radians(ramp)), np.sin(np.radians(ramp))
    top, foot = np.array(rest['RamBody']), np.array([HINGE - RAM_HOLDS[0] * c - RAM_HOLDS[1] * s, 0.0, FLOOR - RAM_HOLDS[0] * s + RAM_HOLDS[1] * c])
    lean = lambda way: np.degrees(np.arctan2(way[2], -way[0]))  # noqa: E731
    turn = turn_about('y', lean(foot - top) - lean(np.array(rest['RamRod']) - top))
    out['RamBody'], out['RamRod'] = (turn, top, 1.0), (turn, foot, 1.0)
    return out


_REST = {}


def opened(model):
    """The model with the gear's doors open, as they stand whenever they are seen: shut, they would wear the shade of the wheels that go through them."""
    rest, now = dict(model.bones), pose()
    for part in model.parts:
        if part.bone.startswith('Door'):
            part.points = (part.points - rest[part.bone]) @ now[part.bone][0].T + rest[part.bone]
    return model
