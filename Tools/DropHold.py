"""The hold of the drop's transport (BuildDrop.py), seen from its ramp and from 1 to 5 m by whoever sits in it.

Its ring frames stand between the seats, so a bay from frame to frame is as long as one seat: what a bay needs is painted
once and finely (DropHoldPaint.py), and every part wears the piece of that small sheet it is made of, again and again.
What light falls where is not painted but worked out for every corner and kept in its colour: red the lamps, green the day
through the open ramp, blue the day through the windows, each at half its strength. The hold's own material (M_DropHold,
IronveilDropAircraft.cpp) adds them up as the ramp opens and shuts; no light of the engine reaches in here. A pane lies
past the sheet's square: the round windows' a little way, the flight deck's farther. Through these the eye sees the sky,
hills, trees and grass that go by outside.

Levels: hold(0) for whoever is in it or stands at its ramp, 1 from about 15 m, 2 for the flight over the land.
"""
import numpy as np

from DropAirframe import BODY, FLOOR, HINGE, MOUTH, MOUTH_HALF, SHUT, WINDOW_HIGH, WINDOWS, curve, shut_place
from DropHoldPaint import BAY, CHARTS, DIGIT, KIT_HIGH, LAMP
from DropWorks import Works
from VehicleCraft import noise

#: As the game's code has them (SeatInAircraft): the first pair's place along the hold, the pitch, the front edge off the middle.
FIRST_SEAT, SEAT_PITCH, SEAT_EDGE, ROWS = 400.0, 58.0, 82.0, 11
SEAT_HIGH = FLOOR + 45.0
#: The bulkhead to the flight deck, its doorway's half breadth, foot and head, and the flight deck's end.
FRONT, DOOR_HALF, DOOR_FOOT, DOOR_HEAD, NOSE_END = 640.0, 38.0, -82.0, 108.0, 872.0
#: The ring frames stand between the seats, from the bulkhead to the ramp's own.
FRAMES = tuple(FIRST_SEAT + SEAT_PITCH * (k + 0.5) for k in range(3, -14, -1))
#: Half the section, from the floor's edge to the lamps' channel: kick plate, seat backs, numbers, windows, cables, ceiling.
SECTION = ((119, FLOOR), (127, -120), (146, -66), (152.5, 1), (152.6, 17), (149, 73), (143, 85), (118, 110), (90.5, 119.3), (32.6, 125), (12, 126))
#: The lining in strips up that section, by level: from row to row, the chart and what part of its height.
STRIPS = (
    ((0, 1, 'low', 0, 23.4), (1, 2, 'low', 23.4, 80.6), (2, 3, 'low', 80.6, 148), (3, 4, 'band', 0, 16), (4, 5, 'quilt', 0, 58), (5, 6, 'high', 0, 13.4), (6, 7, 'high', 13.4, 48.8),
     (7, 8, 'quilt', 0, 29), (8, 9, 'quilt', 0, 58), (9, 10, 'quilt', 43.5, 58)),
    ((0, 1, 'low', 0, 23.4), (1, 3, 'low', 23.4, 148), (3, 4, 'band', 0, 16), (4, 5, 'quilt', 0, 58), (5, 7, 'high', 0, 48.8), (7, 10, 'quilt', 0, 58)),
    ((0, 3, 'low', 0, 148), (3, 5, 'quilt', 0, 58), (5, 7, 'high', 0, 48.8), (7, 10, 'quilt', 0, 58)))
#: How many centimetres of a window its pane's picture spans: the glass fills it, the seal lies outside (DropLook.py, IronveilDropAircraft.cpp).
PANE = 38.8
#: Where the middle of a round window's pane lies beside the sheet's square. The windscreen's lie from 4 to 5: so M_DropHold tells them apart.
WINDOW_PANE = (2.5, 0.5)
#: How many sides a round window has, by level: with twelve it showed its corners from the seat across.
WINDOW_SIDES = (24, 12)
#: The lamps' channel along the ceiling's middle: half its breadth, its underside. Every third bay has a lamp, from the first window on.
CHANNEL, CHANNEL_LOW = 13.0, 113.0
LAMPS = (516.0, 342.0, 168.0, -6.0, -180.0, -352.5)
#: The cable the jumpers' lines hook on to: how far from the middle and how high, 197 cm over the floor, so that a hand can run
#: along it on the way in. Three brackets a side carry it from the ring frames to the bulkhead, the last of them by the ramp.
CABLE, BRACKETS = (49.0, 55.0), (313.0, -35.0, HINGE + 0.5)
#: The small lamps on the walls by the ramp and over the doorway.
RAMP_LAMP, DOOR_LAMP = (-352.5, 151.0, 50.0), (FRONT - 2.0, 0.0, 119.5)


class Shell:
    """Half the hold's lining at any place along it."""
    FULL = np.array(SECTION, float)

    @staticmethod
    def at(x):
        full = Shell.FULL
        if x >= HINGE:
            return np.column_stack([np.full(len(full), float(x)), full])
        # Over the ramp's opening: from the opening's edge up, narrower with the tail and lower towards its end.
        # At the very end the belly's rounded corner is higher than the shut ramp's top: nothing may show under it.
        foot = max(shut_place((HINGE - x) / np.cos(np.radians(-SHUT)), 0.0)[1], BODY.belly(x, MOUTH_HALF) + 1.0)
        roof = float(curve([(HINGE, 126), (-500, 122), (-620, 98), (-720, 48), (MOUTH[0] - 1, foot + 5)], x))
        wide = float(np.interp(x, [MOUTH[0], -600, HINGE], [116, 143, 153])) / 153.0
        y = full[:, 0] * wide
        y[0] = MOUTH_HALF - 0.5
        y[1:8] = np.maximum(y[1:8], y[0])
        y[-1] = 0.0
        return np.column_stack([np.full(len(full), float(x)), y, foot + (full[:, 1] - FLOOR) / (126 - FLOOR) * (roof - foot)])

    @staticmethod
    def wall(z):
        """How far out the wall is at a height, before the ramp."""
        return float(np.interp(z, Shell.FULL[:8, 1], Shell.FULL[:8, 0]))


class HoldModel(Works):
    """What is made here wears charts that are there from the start, the same at every level."""

    def __init__(self, detail):
        super().__init__('DropHold')
        self.detail = detail
        for name, (size, stuff, scale, lit, paint) in CHARTS.items():
            chart = self.chart((0, 0), size, stuff, scale)
            chart.lit = lit
            paint(chart)
            setattr(self, name, chart)

    def panel(self, *grid, **more):
        """As Vehicle.panel. Many parts share a chart, so none of them is what it is painted by."""
        mark = self.mark()
        super().panel(*grid, **more)
        for part in self.parts[mark:]:
            part.baked = False

    def quad(self, corner, along, up, chart, out, low=(0, 0), high=None, group=None):
        """A flat piece from a corner along two edges, wearing the chart from low to high."""
        corner, along, up = (np.asarray(v, float) for v in (corner, along, up))
        (a0, b0), (a1, b1) = low, chart.high if high is None else high
        self.panel([[corner, corner + up], [corner + along, corner + along + up]], [[(a0, b0), (a0, b1)], [(a1, b0), (a1, b1)]], chart, out, group=group, crease=30.0)

    def case(self, low, high, chart, side, faces, part=None):
        """A box on a wall: `side` the way its front looks ((axis, sign)), which wears the chart (or `part` of it); `faces` the other sides drawn, in plain paint."""
        low, high = np.asarray(low, float), np.asarray(high, float)
        for axis, sign in (side,) + tuple(faces):
            a, b = [k for k in (0, 1) if k != axis][0] if axis != 2 else 0, 2 if axis != 2 else 1
            corner, along, up = low.copy(), np.zeros(3), np.zeros(3)
            corner[axis] = high[axis] if sign > 0 else low[axis]
            along[a], up[b] = high[a] - low[a], high[b] - low[b]
            out = np.zeros(3)
            out[axis] = sign
            if (axis, sign) == side:
                # Read from left to right by whoever looks at it.
                if (axis, sign) in ((0, 1), (1, -1)):
                    corner[a], along[a] = corner[a] + along[a], -along[a]
                self.quad(corner, along, up, chart, out, *(part or ()))
            else:
                self.quad(corner, along, up, self.plain, out)

    def pipe(self, path, radius, sides, chart, top=(0, 0, 1), arc=360.0, each=False):
        """A tube along a path. Its chart is painted from the lit side (a = 0), turned toward `top`, round to the far one; `each` stretch of the path wears it whole."""
        path, top = np.asarray(path, float), np.asarray(top, float)
        ahead = np.gradient(path, axis=0)
        ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
        first = top - ahead * (ahead @ top)[:, None]
        first /= np.linalg.norm(first, axis=1, keepdims=True)
        other = np.cross(ahead, first)
        turn = np.radians(np.linspace(-arc / 2, arc / 2, sides + 1))
        round_ = first[:, None] * np.cos(turn)[None, :, None] + other[:, None] * np.sin(turn)[None, :, None]
        points = path[:, None] + round_ * np.broadcast_to(radius, len(path))[:, None, None]
        a = np.abs(turn) / np.pi * chart.high[0]
        run = np.r_[0, np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))]
        group = self._group()
        for low, high in [(k, k + 1) for k in range(len(path) - 1)] if each else [(0, len(path) - 1)]:
            rows = slice(low, high + 1)
            b = (run[rows] - run[low]) / (run[high] - run[low]) * chart.high[1]
            out = round_[rows]
            self.panel(points[rows], np.stack(np.broadcast_arrays(a[None], b[:, None]), -1), chart, (out[:-1, :-1] + out[1:, 1:]) / 2, group=group, crease=80.0)

    def own_light(self, mark, light):
        """Lamps, open ramp and windows for the parts since the mark, where it is not worked out."""
        for part in self.parts[mark:]:
            part.own = light

    def reflect(self, mark, until=None):
        until = self.mark() if until is None else until
        super().reflect(mark, until)
        for one, twin in zip(self.parts[mark:until], self.parts[until:]):
            if hasattr(one, 'pane'):
                twin.pane = one.pane[:, [0, 2, 1]]
            if hasattr(one, 'own'):
                twin.own = one.own


# ---------------------------------------------------------------------------------------------------------------------
# The shell.

def bays():
    """From frame to frame: (front, back, whether its charts lie the other way round), so that neighbours meet alike."""
    ends = (FRONT,) + FRAMES + (HINGE,)
    return [(front, back, k % 2 == 1) for k, (front, back) in enumerate(zip(ends[:-1], ends[1:]))]


def along(front, back, flipped, stations=2):
    """Places along a bay and where they lie on its charts."""
    x = np.linspace(front, back, stations)
    run = min(front - back, SEAT_PITCH) * np.linspace(0, 1, stations)
    return x, SEAT_PITCH - run if flipped else run


def shell(m):
    """The right half of the lining, its floor and, behind the hinge, what lies over the ramp."""
    detail, group, ground = m.detail, m._group(), m._group()
    columns = ((0, 20, 48, 82, 100, 119), (0, 48, 82, 119), (0, 119))[detail]
    for front, back, flipped in bays() if detail < 2 else [(FRONT, 168.0, False), (168.0, -93.0, True), (-93.0, HINGE, False)]:
        window = detail < 2 and (front + back) / 2 in WINDOWS
        lining(m, front, back, flipped and not window, m.pane if window else m.quilt, group)
        x, a = along(front, back, flipped, 3 if detail == 0 else 2)
        m.panel([[(v, y, FLOOR) for y in columns] for v in x], [[(u, y) for y in columns] for u in a], m.deck, (0, 0, 1), group=ground)
    tail = (HINGE - 0.01, -450, -520, -590, -660, -730, MOUTH[0] + 2) if detail == 0 else (HINGE - 0.01, -520, -660, MOUTH[0] + 2) if detail == 1 else (HINGE - 0.01, -600, MOUTH[0] + 2)
    over = m._group()
    for k, (front, back) in enumerate(zip(tail[:-1], tail[1:])):
        lining(m, front, back, k % 2 == 1, m.quilt, over)
        # From its edge down to the belly's: how thick the opening's side is.
        edge = [(x, Shell.at(x)[0][1:], (MOUTH_HALF, BODY.belly(x, MOUTH_HALF))) for x in (front, back)]
        m.panel([[(x, *inner), (x, *outer)] for x, inner, outer in edge], [[(a, 23.4), (a, 0)] for a in (0, SEAT_PITCH)], m.low, (0, -1, 0), group=over, crease=30.0)
        if detail < 2 and k:
            frame(m, front, 5.0, low=0)


def lining(m, front, back, flipped, upper, group):
    """The wall and half the ceiling of one bay; `upper` the chart of the strip the windows are in."""
    ends, (_, a) = [Shell.at(front), Shell.at(back)], along(front, back, flipped)
    for low, high, name, b0, b1 in STRIPS[m.detail]:
        points = np.array([[end[low], end[high]] for end in ends])
        middle = points.mean((0, 1))
        chart = upper if low in (3, 4) and name == 'quilt' else getattr(m, name)
        m.panel(points, [[(u, b0), (u, b1)] for u in a], chart, [0, -middle[1], -30 - middle[2]], group=group, crease=30.0)


def frame(m, x, deep=7.0, half=2.7, low=2):
    """A ring frame from the wall's row `low` up: its cap and both its webs, the holes in them painted."""
    rows = [low, 3, 5, 6, 7, 8, 10] if m.detail == 0 else [3, 5, 7, 10]
    if low < 2:
        rows = [low, 2] + rows[rows.index(3):]
    path = Shell.at(x)[rows][:, 1:]
    ahead = np.gradient(path, axis=0)
    inward = np.stack([-ahead[:, 1], ahead[:, 0]], 1)
    inward /= np.linalg.norm(inward, axis=1, keepdims=True)
    inward = np.where((([0, -30] - path) * inward).sum(1, keepdims=True) < 0, -inward, inward)
    inner = path + inward * deep
    inner[-1, 0] = path[-1, 0]
    group = m._group()
    for k in range(len(rows) - 1):
        holes = np.clip(round(float(np.hypot(*(path[k + 1] - path[k]))) / 14.5), 1, 4) * 14.5
        edge = [[(x - half, *path[i]), (x - half, *inner[i]), (x + half, *inner[i]), (x + half, *path[i])] for i in (k, k + 1)]
        toward = (inward[k] + inward[k + 1]) / 2
        m.panel(edge, [[(a, b) for b in (0, 8, 13.5, 21.5)] for a in (0, holes)], m.frame, [[(-1, 0, 0), (0, *toward), (1, 0, 0)]], group=group, crease=30.0)


def windows(m):
    """The panes, their mouldings about them."""
    for x in WINDOWS:
        def spot(turn, r, off):
            z = WINDOW_HIGH + r * np.sin(turn)
            return x + r * np.cos(turn), Shell.wall(z) - off, z

        def flat(p):
            return SEAT_PITCH / 2 - (p[0] - x), 28.0 + (p[2] - WINDOW_HIGH)
        sides = WINDOW_SIDES[m.detail]
        turn = np.arange(sides + 1) * 2 * np.pi / sides
        ring_ = np.array([[spot(t, 26.0, 0.3), spot(t, 20.3, 2.8)] for t in turn])
        middle = np.array([x, 100.0, WINDOW_HIGH])
        if m.detail == 0:
            m.panel(ring_, [[flat(p) for p in row] for row in ring_], m.pane, middle - (ring_[:-1, :-1] + ring_[1:, 1:]) / 2, crease=60.0)
        # The pane goes on under its ring: whoever looks past the ring's edge sees the dark seal, not the wall.
        rim = np.array([spot(2 * np.pi * k / sides, 22.5, 1.0) for k in range(sides)])
        fan = np.array([[rim[0], rim[k], rim[k + 1]] for k in range(1, sides - 1)])
        m._put(fan, np.zeros(fan.shape[:2] + (2,)), m.plain, 60.0, m._group(), (0, -1, 0))
        part = m.parts[-1]
        part.baked, part.pane = False, np.stack([WINDOW_PANE[0] + (part.points[..., 0] - x) / PANE, WINDOW_PANE[1] - (part.points[..., 2] - WINDOW_HIGH) / PANE], -1)


def channel(m):
    """The channel along the ceiling's middle that carries the lamps, a bay at a time; whole, not half."""
    if m.detail > 1:
        # From far off: the lamps and what lies between them.
        ends = [FRONT] + [v for x in LAMPS[:-1] for v in (x + BAY / 2, x - BAY / 2)] + [HINGE]
        for k, (x0, x1) in enumerate(zip(ends[:-1], ends[1:])):
            m.quad((x0, -CHANNEL, CHANNEL_LOW), (x1 - x0, 0, 0), (0, 2 * CHANNEL, 0), m.lamp if k % 2 else m.race, (0, 0, -1), (0, 0), (BAY, 26))
            if k % 2:
                m.own_light(m.mark() - 1, (0.95, 0.0, 0.0))
        return
    for front, back, flipped in bays():
        (x0, x1), (a0, a1) = along(front, back, flipped)
        lamp = any(back < x < front for x in LAMPS)
        chart = m.lamp if lamp else m.race
        m.quad((x0, -CHANNEL, CHANNEL_LOW), (x1 - x0, 0, 0), (0, 2 * CHANNEL, 0), chart, (0, 0, -1), (a0, 0), (a1, 26))
        if lamp:
            m.own_light(m.mark() - 1, (0.95, 0.0, 0.0))
        for side in (-1, 1):
            m.quad((x0, side * CHANNEL, CHANNEL_LOW), (x1 - x0, 0, 0), (0, 0, 126 - CHANNEL_LOW), m.race, (0, side, 0), (a0, 26), (a1, 33))
    m.quad((HINGE, -CHANNEL, CHANNEL_LOW), (0, 2 * CHANNEL, 0), (0, 0, 126 - CHANNEL_LOW), m.plain, (-1, 0, 0))


# ---------------------------------------------------------------------------------------------------------------------
# The seats.

#: Across a seat's pan and from its front edge back: the place, its height over the rim, and how far on the cloth.
PAN_ACROSS = ((-28.4, -3.2, 0.0), (-25.2, 0.5, 4.8), (0.0, 0.0, 30.0), (25.2, 0.5, 55.2), (28.4, -3.2, 60.0))
PAN_BACK = ((SEAT_EDGE - 1.7, -4.2, 0.0), (SEAT_EDGE + 0.4, 0.0, 4.6), (SEAT_EDGE + 8.0, -0.4, 12.2), (105.0, -0.8, 29.2), (125.5, -0.8, 49.7))


def seat(m, x, turned):
    """One place: the pan slung in its tubes, the net behind it, the band for the head, a strap hanging down."""
    across, back = np.array(PAN_ACROSS), np.array(PAN_BACK)
    if m.detail > 0:
        across, back = across[[1, 3]], back[[0, 1, 4]] if m.detail == 1 else back[[1, 4]]
    sag = lambda u, y: 3.6 * np.clip(1 - (u / 25.2) ** 2, 0, 1) * np.clip(1 - ((y - 104) / 21) ** 2, 0, 1)  # noqa: E731
    sign = -1.0 if turned else 1.0
    m.panel([[(x + u, y, SEAT_HIGH + up + deep - sag(u, y)) for y, deep, _ in back] for u, up, _ in across], [[(30 + sign * (a - 30), b) for _, _, b in back] for _, _, a in across], m.pan,
            (0, -0.4, 1), crease=75.0)
    middle = m.detail == 0
    us = (-26.0, 0.0, 26.0) if middle else (-26.0, 26.0)
    rows = ((126.0, -97.5, 0), (128.8, -66.0, 31.5), (131.0, -36.0, 62)) if middle else ((126.0, -97.5, 0), (131.0, -36.0, 62))
    m.panel([[(x + u, y + (2.6 if u == 0 and b else 0.0), z) for y, z, b in rows] for u in us], [[(26 + sign * u, b) for _, _, b in rows] for u in us], m.net, (0, -1, 0.05), crease=75.0)
    # Padded: it swells in its middle, its ends lie flat on the tubes.
    rows = ((132.4, -29.0, 0), (132.8, -20.0, 9.5), (133.2, -11.0, 19)) if middle else ((131.5, -29.0, 0), (132.0, -11.0, 19))
    m.panel([[(x + u, y - (3.4 if u == 0 and b == 9.5 else 1.0 if u == 0 else 0.0), z) for y, z, b in rows] for u in us], [[(26 + sign * u, b) for _, _, b in rows] for u in us], m.head,
            (0, -1, 0.05), crease=75.0)
    if middle:
        off = 13.0 * sign
        m.quad((x + off - 2.0, SEAT_EDGE - 2.3, SEAT_HIGH - 2.0), (4.0, 0, 0), (0, -0.8, -17.0), m.strap, (0, -1, 0))


def bench(m):
    """The seats of the right wall and the tubes that carry them."""
    for row in range(ROWS):
        seat(m, FIRST_SEAT - SEAT_PITCH * row, row % 2 == 1)
    if m.detail > 1:
        return
    start, end = FIRST_SEAT + SEAT_PITCH / 2, FIRST_SEAT - SEAT_PITCH * (ROWS - 0.5)
    places = np.arange(start, end - 1, -SEAT_PITCH)
    run = places[::2] if m.detail == 0 else places[[0, 5, 11]]
    m.pipe([(x, SEAT_EDGE + 1.8, SEAT_HIGH - 4.4) for x in run], 2.1, 4 if m.detail == 0 else 2, m.tube, (0, -1, 0.7), 260.0 if m.detail == 0 else 200.0)
    m.pipe([(x, 134.2, -8.6) for x in run], 1.8, 2, m.tube, (0, -1, 0.6), 200.0)
    if m.detail == 0:
        m.pipe([(x, 132.6, -33.0) for x in run], 1.5, 2, m.tube, (0, -1, 0.6), 200.0)
    for k, x in enumerate(places):
        m.pipe([(x, 126.5, SEAT_HIGH - 1.5), (x, 134.0, -7.5)], 1.7, 3 if m.detail == 0 else 2, m.tube, (0, -1, 0.1), 230.0)
        if k % 2 == 0 or k == len(places) - 1:
            m.pipe([(x, SEAT_EDGE + 1.8, SEAT_HIGH - 4.5), (x, SEAT_EDGE + 1.8, FLOOR)], 1.7, 4 if m.detail == 0 else 2, m.tube, (0, -1, 0), 360.0 if m.detail == 0 else 200.0)
            if m.detail == 0:
                m.pipe([(x, SEAT_EDGE + 3.2, SEAT_HIGH - 7.0), (x, 114.0, FLOOR + 1.0)], 1.3, 4, m.tube, (0, -1, 0.6))


def numbers(m):
    """Over every seat its number, as the game counts them: the even places of the code on the left wall, 1 before all."""
    for row in range(ROWS):
        for side in (-1, 1):
            words = str(2 * row + (1 if side < 0 else 2))
            x, foot = FIRST_SEAT - SEAT_PITCH * row, 2.6
            # The way it is read: toward the nose on the left wall, toward the tail on the right one.
            ahead = -side
            for k, digit in enumerate(words):
                start = x + ahead * DIGIT * (k - len(words) / 2)
                m.quad((start, side * 151.7, foot), (ahead * DIGIT, 0, 0), (0, 0, 12.5), m.digits, (0, -side, 0), (int(digit) * DIGIT, 0), ((int(digit) + 1) * DIGIT, 12.5))


# ---------------------------------------------------------------------------------------------------------------------
# What runs along the roof and what is stowed.

def runs(m):
    """The air duct and, over the aisle's edge, the cable the jumpers' lines hook on to, with its hooks."""
    ends = (FRONT,) + FRAMES + (HINGE + 4,)
    if m.detail == 0:
        m.pipe([(x, 119.5, 87.0) for x in ends], 8.5, 6, m.duct, (0, -0.75, -0.65), 260.0, each=True)
    else:
        m.pipe([(x, 119.5, 87.0) for x in ends[:-1:3] + ends[-1:]], 8.5, 2, m.duct, (0, -0.75, -0.65), 210.0, each=True)
    y, z = CABLE
    if m.detail > 0:
        m.pipe([(FRONT, y, z), (BRACKETS[-1], y, z)], 0.75, 2, m.wire, (0, 0, -1), 230.0)
        for x in BRACKETS:
            for foot in (-13.0, 21.0):
                m.quad((x, y + foot - 1.3, 117.0), (0, 2.6, 0), (0, -foot, z - 117.0), m.tube, (-1, 0, 0))
        return
    # A tensioner by the bulkhead, whose plate holds the cable's end.
    m.pipe([(FRONT, y, z), (FRONT - 15, y, z), (FRONT - 17, y, z), (BRACKETS[-1] - 3, y, z)], [1.7, 1.7, 0.75, 0.75], 3, m.wire)
    m.quad((FRONT - 0.8, y - 5, z - 5), (0, 10, 0), (0, 0, 10), m.plain, (-1, 0, 0))
    for x in BRACKETS:
        for foot in (-13.0, 21.0):
            m.pipe([(x, y + foot, 118.0), (x, y, z)], 1.3, 3, m.tube, (-1, 0, 0))
        m.pipe([(x + 3.4, y, z), (x - 3.4, y, z)], 2.2, 4, m.tube, (0, -0.7, -0.7))
    for row in range(ROWS):
        # Each hangs a little otherwise.
        x, turn = FIRST_SEAT - SEAT_PITCH * row + 9.0 * np.sin(row * 2.4), 0.7 + 0.5 * np.sin(row * 1.7)
        way = np.array([np.cos(turn), np.sin(turn), 0.0])
        for sign in (-1, 1):
            m.quad(np.array([x, y, z - 12.6]) - way * 2.4, way * 4.8, (0, 0, 14.0), m.hook, sign * np.array([-way[1], way[0], 0]))


def stores(m):
    """Bags and boxes under a net before the first seats, against the wall."""
    face = np.array(((99.0, FLOOR), (94.0, -100.0), (98.0, -58.0), (111.0, -25.0), (147.0, -17.0)))
    b = np.r_[0, np.cumsum(np.hypot(*np.diff(face, axis=0).T))] * KIT_HIGH / np.hypot(*np.diff(face, axis=0).T).sum()
    rows = range(len(face)) if m.detail == 0 else (0, 3, 4)
    bays_ = [v for v in bays() if 429.0 <= v[1] and v[0] < FRONT]
    group = m._group()
    for front, back, flipped in bays_:
        x, a = along(front, back, not flipped)
        m.panel([[(v, *face[k]) for k in rows] for v in x], [[(u, b[k]) for k in rows] for u in a], m.kit, [[(0, -1, 0.2)]] * 1, group=group, crease=70.0)
    m.panel([[(431.0, face[k][0], face[k][1]), (431.0, Shell.wall(face[k][1]), face[k][1])] for k in rows], [[(2, b[k]), (54, b[k])] for k in rows], m.kit, (-1, 0, 0), crease=30.0)


def by_the_ramp(m):
    """What the one who works the ramp needs: a hinged sill, handles, lamps, a seat of the crew's own and, across from it, the panel."""
    for side in (-1, 1):
        x, y, z = RAMP_LAMP
        lamp, wide = m.mark(), sorted((side * y, side * (y - 4)))
        m.case((x - 10, wide[0], z - 4.5), (x + 10, wide[1], z + 4.5), m.bulb, (1, -side), ())
        m.own_light(lamp, (0.95, 0.0, 0.0))
        m.pipe([(HINGE + 10, side * 122, -46), (HINGE + 10, side * 115.5, -41), (HINGE + 10, side * 115.5, 32), (HINGE + 10, side * 122, 37)], 1.7, 4 if m.detail == 0 else 2, m.grab, (0, -side, 0), 360.0 if m.detail == 0 else 200.0)
        for k in range(2):
            m.quad((HINGE, side * 57 * k, FLOOR + 0.7), (0, side * 57, 0), (18, 0, 0), m.sill, (0, 0, 1))
    m.case((-318, -152, -34), (-274, -141, 16), m.board, (1, 1), ((0, 1), (0, -1), (2, 1), (2, -1)) if m.detail == 0 else ())
    x = -296.0
    m.case((x - 21, 141, -92), (x + 21, 146, -42), m.cushion, (1, -1), ((0, 1), (0, -1), (2, 1)) if m.detail == 0 else ())
    m.quad((x - 21, 103, -95), (42, 0, 0), (0, 40, 0), m.cushion, (0, 0, 1))
    m.quad((x - 21, 103, -101), (42, 0, 0), (0, 0, 6), m.plain, (0, -1, 0))
    if m.detail == 0:
        for sign in (-1, 1):
            m.quad((x + sign * 21, 103, -101), (0, 40, 0), (0, 0, 6), m.plain, (sign, 0, 0))
            m.pipe([(x + sign * 17, 105, -101), (x + sign * 17, 129, FLOOR)], 1.6, 4, m.tube, (0, -1, 0.5))


# ---------------------------------------------------------------------------------------------------------------------
# Ahead: the bulkhead, its doorway and the flight deck behind it.

def bulkhead(m):
    """The right half of the wall the doorway is in, quilted between its uprights."""
    x, edge = FRONT, DOOR_HALF + 7.0
    for y0, y1 in ((edge, 97.0), (97.0, 154.0)):
        for z0, z1 in ((-120, -62), (-62, -4), (-4, 54), (54, 112)) if m.detail < 2 else ((-120, 112),):
            # On to behind the lining, or the day shows between the two; its lowest corner would stand out of the body, which is rounder there.
            wide = y1 if y0 == edge else {-120: 147.0, 54: 151.0}.get(z0, 154.0)
            m.quad((x, y0, z0), (0, wide - y0, 0), (0, 0, z1 - z0), m.quilt, (-1, 0, 0))
    m.quad((x, 0, FLOOR), (0, 125, 0), (0, 0, 22), m.low, (-1, 0, 0), (0, 0), (58, 23.4))
    m.quad((x, 0, -120), (0, edge, 0), (0, 0, DOOR_FOOT + 120), m.plain, (-1, 0, 0))
    m.quad((x, edge, 112), (0, 80, 0), (0, 0, 14), m.plain, (-1, 0, 0))
    # The doorway's surround and how thick the wall is in it.
    m.quad((x - 1.5, DOOR_HALF, DOOR_FOOT), (0, 7, 0), (0, 0, DOOR_HEAD + 7 - DOOR_FOOT), m.trim, (-1, 0, 0))
    m.quad((x - 1.5, 0, DOOR_HEAD), (0, 0, 7), (0, DOOR_HALF, 0), m.trim, (-1, 0, 0), (7, 0), (0, 29))
    if m.detail < 2:
        m.quad((x - 1.5, DOOR_HALF, DOOR_FOOT), (10, 0, 0), (0, 0, DOOR_HEAD - DOOR_FOOT), m.trim, (0, -1, 0))
        m.quad((x - 1.5, 0, DOOR_HEAD), (10, 0, 0), (0, DOOR_HALF, 0), m.trim, (0, 0, -1))
    m.quad((x, 0, DOOR_HEAD + 7), (0, DOOR_HALF + 7, 0), (0, 0, 126 - DOOR_HEAD - 7), m.plain, (-1, 0, 0))
    if m.detail == 0:
        for y in (97.0, 143.5):
            m.panel([[(x, y - 3, z), (x - 4, y - 3, z), (x - 4, y + 3, z), (x, y + 3, z)] for z in (-120, -4, 112)], [[(a, b) for b in (2, 8, 13.5, 19.5)] for a in (0, 58, 0)], m.frame, [[(0, -1, 0), (-1, 0, 0), (0, 1, 0)]], crease=30.0)
    # Up into it: three steps, a rail at each side.
    for k in range(3 if m.detail < 2 else 1):
        front, top = FRONT - 60 + 20 * k, FLOOR + 20 * (k + 1)
        m.quad((front, 0, top - 20), (0, 34, 0), (0, 0, 20), m.steps, (-1, 0, 0), (0, 0), (34, 20))
        m.quad((front, 0, top), (0, 34, 0), (FRONT - front if k == 2 else 20, 0, 0), m.steps, (0, 0, 1), (0, 20), (34, 40))
        if m.detail == 0:
            m.quad((front, 34, FLOOR), (FRONT - front, 0, 0), (0, 0, top - FLOOR), m.plain, (0, 1, 0))
    if m.detail == 0:
        m.pipe([(FRONT - 64, 41, FLOOR), (FRONT - 64, 41, -58), (FRONT - 58, 41, -50), (FRONT - 2, 41, -2)], 1.7, 4, m.grab, (0, -1, 0))


def on_the_bulkhead(m):
    """Not alike on both sides: the light the jumpers wait for and the crew's panel on the right, a bottle against fire on the left."""
    x = FRONT
    ends = ((1, 1), (1, -1), (2, 1), (2, -1)) if m.detail == 0 else ()
    light = m.mark()
    m.case((x - 8, 52, 24), (x, 78, 41), m.signal, (0, -1), ends)
    for part in m.parts[light:light + 1]:
        part.own = (0.80, 0.0, 0.0)
    m.case((x - 6, 52, -34), (x, 88, 16), m.board, (0, -1), ends)
    lamp = m.mark()
    m.case((DOOR_LAMP[0] - 3, -10, DOOR_LAMP[2] - 3.5), (DOOR_LAMP[0], 10, DOOR_LAMP[2] + 3.5), m.bulb, (0, -1), ())
    m.own_light(lamp, (0.95, 0.0, 0.0))
    if m.detail == 0:
        m.pipe([(x - 10, -70, -66), (x - 10, -70, -22), (x - 10, -70, -17), (x - 10, -70, -12)], [8.0, 8.0, 3.0, 3.0], 5, m.bottle, (-1, 0, 0), 260.0)
        m.quad((x - 14, -66, -14), (0, -14, 0), (0, 0, 4), m.plain, (-1, 0, 0))


def flight_deck(m):
    """
    As far as it shows through the doorway: two seats' backs, the console, the lit instruments, what lies ahead of the windscreen.
    Its shell is shut all round: through a gap in it the day shows, white to an eye in the hold.
    """
    mark, foot, half, head = m.mark(), DOOR_FOOT, 92.0, DOOR_HEAD + 8
    shade, sky = (0.05, 0.0, 0.10), (0.10, 0.0, 0.22)
    m.quad((FRONT, -half, foot), (NOSE_END - FRONT, 0, 0), (0, 2 * half, 0), m.dark, (0, 0, 1))
    for side in (-1, 1):
        m.quad((FRONT + 8, side * half, foot), (NOSE_END - FRONT - 8, 0, 0), (0, 0, head - foot), m.dark, (0, -side, 0))
        m.quad((FRONT + 8, side * DOOR_HALF, foot), (0, side * (half - DOOR_HALF), 0), (0, 0, head - foot), m.dark, (1, 0, 0))
    m.quad((FRONT + 8, -half, head), (NOSE_END - FRONT - 48, 0, 98 - head), (0, 2 * half, 0), m.dark, (0, 0, -1))
    m.quad((NOSE_END - 1, -half, foot), (0, 2 * half, 0), (0, 0, 15 - foot), m.dark, (-1, 0, 0))
    m.own_light(mark, shade)
    # The glass ahead leans back; its posts are the wall's, seen dark against it.
    glass = m.mark()
    foot_x, head_x, low, high = NOSE_END, NOSE_END - 40, 15.0, 98.0
    for y0, y1 in ((-half, -47), (-43, -2), (2, 43), (47, half)):
        m.panel([[(foot_x, y, low), (head_x, y, high)] for y in (y0, y1)], np.zeros((2, 2, 2)), m.plain, (-1, 0, 0))
    for side in (-1, 1):
        m.panel([[(x, side * (half - 1), z) for z in (24, 92)] for x in (740, 850)], np.zeros((2, 2, 2)), m.plain, (0, -side, 0))
    for part in m.parts[glass:]:
        # A picture of its own in M_DropHold, one across the whole windscreen: 4 to 5 from left to right, 0 to 1 from its foot up.
        part.pane = np.stack([4.5 + part.points[..., 1] / (2 * half), (part.points[..., 2] - low) / (high - low)], -1)
    posts = m.mark()
    for y in (-45, 0, 45):
        m.quad((foot_x - 1, y - 2.4, low), (0, 4.8, 0), (head_x - foot_x, 0, high - low), m.dark, (-1, 0, 0))
    m.own_light(posts, shade)
    # What stands in it.
    dash = m.mark()
    m.quad((NOSE_END - 14, -46, -29), (0, 92, 0), (8, 0, 44), m.dash, (-1, 0, 0.1))
    m.own_light(dash, (0.42, 0.0, 0.16))
    inside = m.mark()
    m.quad((NOSE_END - 26, -half, 15), (0, 2 * half, 0), (26, 0, 1.5), m.dark, (0, 0, 1))
    m.quad((NOSE_END - 26, -half, 12), (0, 2 * half, 0), (0, 0, 3), m.dark, (-1, 0, 0))
    m.quad((NOSE_END - 14, -90, foot), (0, 180, 0), (0, 0, 53), m.dark, (-1, 0, 0))
    m.own_light(inside, sky)
    console = m.mark()
    m.quad((758, -14, foot), (0, 28, 0), (0, 0, 50), m.console, (-1, 0, 0), (0, 0), (28, 30))
    m.quad((758, -14, foot + 50), (0, 28, 0), (NOSE_END - 772, 0, 12), m.console, (0, 0, 1), (0, 30), (28, 84))
    m.quad((742, -30, 94), (0, 60, 0), (70, 0, -5), m.roof, (0, 0, -1))
    m.own_light(console, (0.30, 0.0, 0.16))
    chairs = m.mark()
    for y in (-46, 46):
        m.case((768, y - 24, -62), (780, y + 24, 14), m.chair, (0, -1), ((1, 1), (1, -1), (2, 1)), ((0, 0), (50, 76)))
        m.case((770, y - 13, 16), (778, y + 13, 36), m.chair, (0, -1), ((1, 1), (1, -1), (2, 1)), ((0, 76), (50, 98)))
        m.quad((774, y - 5, 10), (0, 10, 0), (0, 0, 8), m.dark, (-1, 0, 0))
        m.quad((776, y - 16, foot), (0, 32, 0), (0, 0, 22), m.dark, (-1, 0, 0))
    m.own_light(chairs, (0.16, 0.0, 0.10))


def hold(detail=0):
    m = HoldModel(detail)
    shell(m)
    if detail < 2:
        for x in FRAMES:
            frame(m, x, low=2 if x < FIRST_SEAT + SEAT_PITCH else 1)
        frame(m, HINGE + 0.5, deep=10.0, half=4.5, low=0)
        windows(m)
    bench(m)
    if detail < 2:
        runs(m)
        stores(m)
    bulkhead(m)
    m.reflect(0)
    # From here on what is not alike on both sides, or lies across the middle.
    channel(m)
    if detail < 2:
        numbers(m)
        by_the_ramp(m)
        on_the_bulkhead(m)
        flight_deck(m)
    else:
        # From afar the doorway is only dark: left open, one looked right through the aircraft into the sky.
        shut = m.mark()
        m.quad((FRONT, -DOOR_HALF, DOOR_FOOT), (0, 2 * DOOR_HALF, 0), (0, 0, DOOR_HEAD - DOOR_FOOT), m.dark, (-1, 0, 0))
        m.own_light(shut, (0.05, 0.0, 0.10))
    m.hang(0, 'Root')
    return m


# ---------------------------------------------------------------------------------------------------------------------
# Its light.

#: How bright a lamp's cover, the ground and sky behind the ramp, a window and a small lamp are, so that 1 is a wall in good light.
LAMP_BRIGHT, DAY_BRIGHT, WINDOW_BRIGHT, BULB_BRIGHT = 40.0, 2.0, 4.0, 24.0
#: What bounces about, from the lamps and from the day by the ramp.
LAMPS_ALL_ROUND, DAY_ALL_ROUND = 0.19, 0.16
#: The lamps' covers gather their light downward (the power their cosine is raised to), which keeps the pools under them apart.
POOL = 22.0
#: What the lining and the seats keep of all this, and what is left of that at the floor, from a metre up on less and less: as
#: bright as its floor and alike from top to bottom, the hold was a white tube that faces and shirts drowned in (gate of 2026-12-28).
LINING_KEEPS, FOOT_KEEPS, FOOT_HIGH = 0.65, 0.55, 100.0
RAMP_SPAN = 440.0


def opening(rows=6, columns=5):
    """Spots over the ramp's opening, the way into the hold there, and the area each stands for."""
    out = []
    for i in range(rows):
        x, z = shut_place(RAMP_SPAN * (i + 0.5) / rows, 0.0)
        out += [(x, (2 * (j + 0.5) / columns - 1) * MOUTH_HALF, z) for j in range(columns)]
    slope = np.radians(-SHUT)
    return np.array(out), np.array([np.sin(slope), 0.0, np.cos(slope)]), RAMP_SPAN * 2 * MOUTH_HALF / (rows * columns)


def gets_through(points, spot):
    """The share of light from a spot (one, or one for every point) that the seats let through to every point."""
    left = np.ones(len(points))
    first, last = FIRST_SEAT + SEAT_PITCH / 2, FIRST_SEAT - SEAT_PITCH * (ROWS - 0.5)
    for side in (-1, 1):
        a, b = points * [1, side, 1], spot * np.array([1, side, 1])
        rise = b[..., 2] - a[:, 2]
        # The pans, seen from below or above, at the height of their deepest sag, or they would lie in their own shadow; the
        # nets behind them let a little through.
        flat = np.where(np.abs(rise) > 1e-6, (SEAT_HIGH - 5.5 - a[:, 2]) / np.where(rise == 0, 1, rise), -1)
        cross = a + (b - a) * flat[:, None]
        hit = (flat > 0.004) & (flat < 1) & (cross[:, 1] > SEAT_EDGE) & (cross[:, 1] < 126) & (cross[:, 0] < first) & (cross[:, 0] > last)
        left *= 1 - 0.94 * hit
        behind = lambda p: p[..., 1] - (129.5 + (p[..., 2] + 98) * 0.082)  # noqa: E731
        near, far = behind(a), behind(b)
        share = np.where(near - far == 0, -1, near / np.where(near - far == 0, 1, near - far))
        cross = a + (b - a) * share[:, None]
        hit = (share > 0.004) & (share < 1) & (cross[:, 2] > SEAT_HIGH) & (cross[:, 2] < -10) & (cross[:, 0] < first) & (cross[:, 0] > last)
        left *= 1 - 0.80 * hit
    return left


def all_round(points, normals, count=26):
    """How open every point is to the room, past the seats and from the floor's corners."""
    k = np.arange(count) + 0.5
    high, turn = 1 - 2 * k / count, np.pi * (1 + 5 ** 0.5) * k
    ways = np.stack([np.sqrt(1 - high ** 2) * np.cos(turn), np.sqrt(1 - high ** 2) * np.sin(turn), high], 1)
    seen, whole = np.zeros(len(points)), np.zeros(len(points))
    for way in ways:
        facing = np.clip(normals @ way, 0, 1)
        whole += facing
        seen += facing * gets_through(points + normals * 0.5, points + way * 320)
    return seen / np.maximum(whole, 1e-6)


def light(points, normals):
    """Lamps, day by the ramp, day by the windows, for corners (n, 3) with their normals."""
    def thrown(at, facing, area, cone=1.0):
        """What a small bright patch throws on every corner."""
        way = at - points
        far = np.maximum((way ** 2).sum(1), 250.0)
        way = way / np.sqrt(far)[:, None]
        return area / np.pi * np.clip((normals * way).sum(1), 0, 1) * np.clip(-(way @ facing), 0, 1) ** cone / far * gets_through(points, at)

    lamp, day, window = np.zeros(len(points)), np.zeros(len(points)), np.zeros(len(points))
    down, area = np.array([0, 0, -1.0]), 4 * LAMP[0] * LAMP[1]
    # Brighter beside a lamp than between two, more than the bare sums give: the eye looks for it.
    rhythm = 0.92 + 0.30 * np.cos((points[:, 0] - LAMPS[0]) * 2 * np.pi / (LAMPS[0] - LAMPS[1]))
    for x in LAMPS:
        for shift in (-17.0, 17.0):
            at = np.array([x + shift, 0.0, CHANNEL_LOW - 1])
            # Straight down for the pools, out to the walls and the seats, and a little up again to the ceiling.
            lamp += (thrown(at, down, area / 2, POOL) * 3.6 + thrown(at, down, area / 2, 0.6) * rhythm) * LAMP_BRIGHT
            lamp += np.minimum(thrown(at - [0, 0, 34], -down, area / 2, 0.5) * 0.05 * LAMP_BRIGHT, 0.30)
    for side in (-1, 1):
        x, y, z = RAMP_LAMP
        lamp += thrown(np.array([x, side * (y - 6), z]), np.array([0, -side * 0.8, -0.6]), 180.0, 0.7) * BULB_BRIGHT
        for x in WINDOWS:
            window += thrown(np.array([x, side * 147.0, WINDOW_HIGH]), np.array([0, -side, 0.0]), np.pi * 18.5 ** 2, 0.8) * WINDOW_BRIGHT
    lamp += thrown(np.array([DOOR_LAMP[0] - 5, 0, DOOR_LAMP[2] - 2]), np.array([-0.6, 0, -0.8]), 140.0, 0.6) * BULB_BRIGHT
    spots, into, share = opening()
    for spot in spots:
        day += thrown(spot, into, share, 0.6) * DAY_BRIGHT
    x, y, z = points[:, 0], np.abs(points[:, 1]), points[:, 2]
    free = all_round(points, normals)
    corner = 1 - 0.45 * np.clip((y - 92) / 30, 0, 1) * np.clip((FLOOR + 18 - z) / 18, 0, 1)
    lamp += LAMPS_ALL_ROUND * (0.80 + 0.20 * normals[:, 2]) * free * corner
    day += DAY_ALL_ROUND * np.exp(-np.maximum(x - HINGE, 0) / 260.0) * free * corner
    window += 0.035 * free
    lies = np.clip(normals[:, 2], 0, 1)
    foot = FOOT_KEEPS + (1 - FOOT_KEEPS) * np.clip((z - FLOOR) / FOOT_HIGH, 0, 1)
    keeps = lies + (1 - lies) * LINING_KEEPS * foot
    # No two bays are lit quite alike.
    uneven = 0.90 + 0.20 * noise(points, 120, 71, 2)
    return np.stack([lamp, day, window], 1) * (uneven * corner ** 0.5 * keeps)[:, None]


def lit(model, points, normals, part):
    """Every corner's colour, 0 to 1 at half the strength; some parts have a light of their own."""
    shape = points.shape[:2]
    out = light(points.reshape(-1, 3), normals.reshape(-1, 3)).reshape(shape + (3,)) / 2
    for index, one in enumerate(model.parts):
        if hasattr(one, 'own'):
            out[part == index] = one.own
    return np.clip(out, 0, 1)
