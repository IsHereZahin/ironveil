"""Models the six guns, all of our own design: an assault rifle and a pistol, a compact 9 mm submachine gun, a pump shotgun, a
marksman's rifle and a bolt-action sniper rifle, and the cases they throw out, and paints their sheets.

    python -E -P Tools/BuildWeapons.py [preview folder [gun ...]]

Writes Local/Sources/Made/Items (see ItemModeller.py), which the IronveilItems commandlet imports. With a folder it only
draws pictures of the guns there.

Centimetres; the grip's middle is the origin, the barrel runs along +y, up is +z, and -x is the right hand side (the
engine's axes), where the case is thrown out. The long guns' grip, trigger and forend lie where the rifle's do, which the
hands' poses were made for. Lengths against the rifle's 77.8 cm: 0.75, 1.05, 1.15 and 1.3.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ItemModeller import (ALLOY, BARE, BLACKENED, BRASS, EVERYWHERE, GUNMETAL, HOLE, POLYMER, RUBBER, WHITE_PLASTIC, Model, Sheet, Stuff, disc, line, oval, paint, poly, rect, render,  # noqa: E402
                          ring, rounded, save_grain, turn_about, turned)

SIDE = np.array([1.0, 0.0, 0.0])
AHEAD = np.array([0.0, 1.0, 0.0])
UP = np.array([0.0, 0.0, 1.0])

# Dark parts held to the eye under an open sky mirror it and turn blue: the guns' own neutrals are lighter and a little warm.
POLYMER = POLYMER.but(color=(0.215, 0.209, 0.198))
RUBBER = RUBBER.but(color=(0.172, 0.167, 0.158))
BLACKENED = BLACKENED.but(color=(0.214, 0.210, 0.204))
GUNMETAL = GUNMETAL.but(color=(0.284, 0.281, 0.276))
ALLOY = ALLOY.but(color=(0.240, 0.237, 0.232))
#: What the cheek lies on: dark grey, its edges rubbed pale.
REST = Stuff('polymer', (0.262, 0.255, 0.242), 1.9)


# ---------------------------------------------------------------------------------------------------------------------
# What the guns have in common.

def rail(m, start, end, top, stuff=ALLOY, fine=1.7, pitch=1.0):
    """An accessory rail: a bar with a tooth every centimetre, its teeth undercut so a clamp holds on. `top` is their top."""
    m.extrude([(-0.78, top - 1.05), (0.78, top - 1.05), (0.78, top - 0.36), (-0.78, top - 0.36)], start, end, stuff, 0, axis='y', scale=fine * 0.6)
    tooth = [(-0.78, top - 0.62), (0.78, top - 0.62), (1.06, top - 0.34), (0.90, top - 0.06), (0.80, top), (-0.80, top), (-0.90, top - 0.06), (-1.06, top - 0.34)]
    count = int((end - start - 0.5) / pitch)
    first = m.mark()
    y = start + ((end - start) - (count * pitch + 0.52)) / 2
    faces = m.extrude(tooth, y, y + 0.52, stuff, 0, axis='y', scale=fine)
    until = m.mark()
    for k in range(1, count + 1):
        m.repeat(first, shift=(0, k * pitch, 0), until=until)
    return faces


def cap_screw(m, x, y, z, r, side=-1, stuff=BLACKENED):
    """A screw's head standing on the gun's side."""
    faces = m.lathe((x, y, z), (side, 0, 0), [(0.0, r), (0.16, r), (0.22, r * 0.84), (0.22, 0.0)], 10, stuff, mirror=False, scale=1.2)
    hexagon = [(r * 0.5 * np.cos(np.radians(60 * k)), r * 0.5 * np.sin(np.radians(60 * k))) for k in range(6)]
    faces.runs[-1].cut(poly(hexagon), 0.1, 0.03).lay(poly(hexagon), HOLE)


def grip(m, stuff, top=(0.7, 6.3), low=(-3.2, -6.4), reach=(2.35, 2.05), wide=(1.42, 1.62), panel=None, tang=0.0):
    """A pistol grip from under the receiver down and back, swelling into the palm, pebbled on its sides."""
    rings = []
    for t in (0.0, 0.12, 0.28, 0.46, 0.64, 0.82, 0.95, 1.0):
        centre = np.array([0.0, top[0] + (low[0] - top[0]) * t - 0.55 * np.sin(np.pi * t), top[1] + (low[1] - top[1]) * t])
        swell = 0.18 * np.sin(np.pi * min(t * 1.25, 1.0)) - 0.10 * (t > 0.97)
        deep = reach[0] + (reach[1] - reach[0]) * t + 0.20 * (1 - t) ** 3 - 0.18 * np.sin(np.pi * np.clip((t - 0.05) * 2.6, 0, 1)) + 0.16 * (t > 0.8)
        back = tang * (1 - t) ** 4
        centre[1] -= back
        deep += back
        lean = np.radians(9.0 * (1 - t))
        rings.append(oval(centre, AHEAD * np.cos(lean) + UP * np.sin(lean), SIDE, deep, wide[0] + (wide[1] - wide[0]) * t + swell, 2.7, 16))
    faces = m.loft(rings, stuff, crease=60, caps=(False, True), mirror=True, scale=0.95)
    around, high = faces.skin.high
    # Around half the grip from its front strap to its back strap.
    pad = panel or rounded([(around * 0.17, high * 0.24), (around * 0.80, high * 0.20), (around * 0.86, high * 0.86), (around * 0.24, high * 0.88)], 0.7)
    faces.skin.cut(poly(pad), 0.05, 0.12).stipple(poly(pad), 0.17, 0.045)
    front = rect(-0.1, high * 0.26, around * 0.10, high * 0.84, 0.2)
    faces.skin.ribs(front, 0.42, 0.05, 90, 0.55)
    faces.end.cut(rect(-1.3, -0.7, 1.1, 0.7, 0.3), 0.10).screw(-0.1, 0.0, 0.42, 'slot')
    return faces


def trigger(m, y, z, stuff=BLACKENED, drop=2.6):
    outline = rounded([(y - 0.55, z + 0.6), (y + 0.42, z + 0.6), (y + 0.30, z - 0.6), (y + 0.55, z - 1.5), (y + 1.05, z - drop + 0.25), (y + 0.75, z - drop), (y + 0.10, z - 1.75), (y - 0.18, z - 0.7)], [0, 0, 0.8, 0.8, 0.15, 0.15, 0.9, 0.9], 3)
    m.extrude(outline, -0.34, 0.34, stuff, 0.10, scale=1.2)


def bent(points, turns=2):
    """An open line of points with its corners cut round, its ends kept."""
    points = np.asarray(points, float)
    for _ in range(turns):
        near, far = points[:-1] * 0.72 + points[1:] * 0.28, points[:-1] * 0.28 + points[1:] * 0.72
        points = np.concatenate([points[:1], np.stack([near, far], 1).reshape(-1, points.shape[1])[1:-1], points[-1:]])
    return points


def guard(m, points, stuff, width=1.15, thick=0.24):
    """A trigger guard: a flat strip bent through (y, z) points, its face outward."""
    line_ = bent(points, 1)
    ahead = np.gradient(line_, axis=0)
    middle = line_.mean(0)
    out = np.stack([-ahead[:, 1], ahead[:, 0]], 1)
    out *= np.sign(((line_ - middle) * out).sum(1, keepdims=True))
    path = np.stack([np.zeros(len(line_)), line_[:, 0], line_[:, 1]], 1)
    m.strap(path, width, thick, stuff, up=np.stack([np.zeros(len(line_)), out[:, 0], out[:, 1]], 1), crease=50, scale=0.9)


def bore(m, y, z, r, inner, length, stuff, slots=0, body=None, sides=20):
    """A muzzle device: a turned sleeve with a mouth, its ports cut round it. The front of the gun is at y + length."""
    profile = [(0.0, r * 0.82), (0.12, r * 0.97), (0.45, r), (length - 0.35, r), (length - 0.10, r * 0.93), (length, r * 0.80), (length, inner), (length - 1.6, inner * 0.9), (length - 1.6, 0.0)]
    faces = m.lathe((0, y, z), AHEAD, profile, sides, body or stuff, scale=1.25)
    skin = faces.runs[0]
    for k in range(slots):
        at = length * (0.36 + 0.22 * k)
        for around in (0.24, 0.76):
            slot = rect(skin.high[0] * around - r * 0.55, at - 0.17, skin.high[0] * around + r * 0.55, at + 0.17, 0.16)
            skin.cut(slot, 0.35, 0.05).lay(slot, HOLE)
    for run in faces.runs[-2:]:
        run.lay(lambda a, b: np.full(a.shape, -1.0), HOLE)
    return faces


def barrel(m, start, end, z, r, stuff=GUNMETAL, sides=16, tip=None):
    m.lathe((0, start, z), AHEAD, [(0.0, r), (end - start, tip or r)], sides, stuff)


#: What a gun's sights are marked with, by its own maker's habit.
WHITE, GREEN, AMBER = (0.86, 0.87, 0.82), (0.46, 0.84, 0.40), (0.96, 0.62, 0.16)


def rear_sight(m, y, foot, line_, stuff=BLACKENED, wide=1.02, marks='dots', tint=WHITE):
    """
    A notch between two ears on a low clamp: looked through from behind, so its rear face is what is drawn finest. Its
    marks are 'dots' or 'bars' by the notch's sides, a 'post' or a 'dot' under it.
    """
    m.box((-1.18, y - 0.95, foot - 0.62), (1.18, y + 0.95, foot + 0.34), stuff, 0.09, axis='y', corner=0.12, scale=2.0)
    notch = [(-wide, foot + 0.2), (wide, foot + 0.2), (wide, line_ + 0.12), (wide - 0.16, line_ + 0.30), (0.52, line_ + 0.30), (0.40, line_ + 0.24)]
    notch += [(0.17, line_ - 0.02)] + [(0.17 * np.cos(t), line_ - 0.24 + 0.17 * np.sin(t)) for t in np.radians((-20, -60, -120, -160))] + [(-0.17, line_ - 0.02)]
    notch += [(-0.40, line_ + 0.24), (-0.52, line_ + 0.30), (-wide + 0.16, line_ + 0.30), (-wide, line_ + 0.12)]
    faces = m.extrude(notch, y - 0.42, y + 0.10, stuff, 0.05, axis='y', scale=2.6, shared=False)
    # The rear face is ribbed against glare below its marks.
    under = marks in ('post', 'dot')
    faces.low.ribs(rect(-wide + 0.1, foot + 0.2, wide - 0.1, line_ - (0.98 if under else 0.62)), 0.13, 0.02, 90)
    signs = {
        'dots': [disc(x, line_ - 0.10, 0.105) for x in (-0.52, 0.52)],
        'bars': [rect(x - 0.05, line_ - 0.44, x + 0.05, line_ + 0.12, 0.05) for x in (-0.42, 0.42)],
        'post': [rect(-0.06, line_ - 0.92, 0.06, line_ - 0.50, 0.03)],
        'dot': [disc(0.0, line_ - 0.68, 0.13)],
    }[marks]
    for sign in signs:
        faces.low.ink(sign, tint, 1.0, 0.1)
    m.extrude(rounded([(y + 0.02, foot + 0.25), (y + 0.85, foot + 0.25), (y + 0.75, foot + 0.55), (y + 0.02, line_ - 0.15)], 0.08, 1), -wide + 0.05, wide - 0.05, stuff, 0.06, scale=1.5)
    cap_screw(m, -1.16, y + 0.45, foot - 0.14, 0.30)
    m.sockets['Sight'] = (0.0, y - 0.42, line_)


def front_sight(m, y, foot, line_, stuff=BLACKENED, tint=(0.90, 0.91, 0.88)):
    """A post between two curved ears; its tip lies on the line of aim."""
    m.box((-1.16, y - 0.8, foot - 0.62), (1.16, y + 0.8, foot + 0.32), stuff, 0.09, axis='y', corner=0.12, scale=1.4)
    m.lathe((0, y, foot + 0.3), UP, [(0.0, 0.34), (0.25, 0.34), (0.32, 0.24), (0.32, 0.0)], 8, stuff, scale=1.5)
    # Wide enough to be seen in the notch from behind, with a bright dot to find it by.
    post = m.box((-0.28, y - 0.15, foot + 0.4), (0.28, y + 0.15, line_), stuff, 0.03, axis='y', scale=1.8)
    post.low.ink(disc(0.0, line_ - 0.24, 0.15), tint, 1.0, 0.0)
    ear = rounded([(0.98, foot + 0.2), (0.98, line_ - 0.1), (0.78, line_ + 0.42), (0.56, line_ + 0.50), (0.60, line_ + 0.2), (0.66, foot + 0.2)], [0, 0.4, 0.1, 0.05, 0.3, 0], 3)
    first = m.mark()
    m.extrude(ear, y - 0.42, y + 0.42, stuff, 0.06, axis='y', scale=1.5)
    m.mirrored(first)
    cap_screw(m, -1.14, y, foot - 0.14, 0.28)


def bead(m, y, line_, stuff=WHITE_PLASTIC):
    """The bright dot on the shooter's side of a blade, just under its tip."""
    m.lathe((0, y, line_ - 0.27), (0, -1, 0), [(0.0, 0.17), (0.20, 0.15), (0.20, 0.0)], 8, stuff, scale=2.0)


def lever(m, y, z, x, side, length, degrees, stuff=BLACKENED):
    """A selector: a boss with a short lever on it."""
    m.lathe((x, y, z), (side, 0, 0), [(0.0, 0.52), (0.24, 0.52), (0.30, 0.44), (0.30, 0.0)], 12, stuff, mirror=False, scale=1.2)
    turn = np.radians(degrees)
    ahead, over = np.array([np.cos(turn), np.sin(turn)]), np.array([-np.sin(turn), np.cos(turn)])
    outline = [np.array([y, z]) + ahead * a + over * b for a, b in ((0.0, -0.34), (length, -0.20), (length + 0.12, 0.0), (length, 0.20), (0.0, 0.34))]
    m.extrude(outline, min(x, x + side * 0.42), max(x, x + side * 0.42), stuff, 0.08, scale=1.2)


def selector(m, body, y, z, x):
    """Safe, one, all: a lever on both sides and its letters, clear of it."""
    for at, up, word, tint in ((-1.75, 0.45, 'S', (0.85, 0.86, 0.84)), (0.0, 0.85, '1', (0.82, 0.22, 0.16)), (1.45, 0.45, 'A', (0.82, 0.22, 0.16))):
        body.high.text(word, y + at, z + up, 0.40, tint, 0.02, flip=True, worn=0.2)
        body.low.text(word, y + at, z + up, 0.40, tint, 0.02, worn=0.2)
    for side in (-1, 1):
        lever(m, y, z, side * x, side, 1.25, 200)


def pad(m, outline, half, stuff=RUBBER):
    """A ribbed rubber butt pad of a (y, z) outline."""
    faces = m.extrude(outline, -half, half, stuff, 0.25)
    for wall in faces.walls:
        if wall.high[0] > 6:
            wall.ribs(rect(0.5, 0.25 - half, wall.high[0] - 0.5, half - 0.25), 0.5, 0.07, 0, 0.6)
    return faces


def cheek_top(faces):
    """
    A cheek rest's top: a smooth pad inside a groove, two screws. Its pebbling is the fine grain every sheet wears: one
    painted here is a few pixels a lump, and goes soft a hand's breadth from the eye.
    """
    top = faces.wall(0, 1)
    low, high = top.low + [1.3, 0.35], top.high - [1.3, 0.35]
    top.cut(rect(*(low - 0.14), *(high + 0.14), 0.5), 0.06, 0.05).lift(rect(*low, *high, 0.4), 0.05, 0.05)
    for a in (low[0] - 0.62, high[0] + 0.62):
        top.screw(a, 0.0, 0.20, 'cross')


def shell(m, base, along, r=1.02, length=6.6, sides=10, hull=(0.44, 0.075, 0.065)):
    """A shotgun shell: a brass head and a ribbed plastic hull folded shut."""
    faces = m.lathe(base, along, [(0.0, 0.0), (0.0, r * 1.10), (0.12, r * 1.10), (0.16, r * 1.02), (1.25, r * 1.02), (1.30, r)], sides, BRASS, scale=0.9)
    faces.runs[0].cut(ring(0, 0, r * 0.38, 0.08), 0.05).ink(disc(0, 0, r * 0.30), (0.66, 0.60, 0.48), 0.8)
    m.lathe(base, along, [(1.28, r), (length - 0.25, r), (length, r * 0.86), (length - 0.10, r * 0.55), (length - 0.35, 0.0)], sides, Stuff('plastic', hull), scale=0.9)


def straight_mag(m, top, low, half, wide, stuff, ribs, plate=0.9, bow=0.0, lip=0.12):
    """A box magazine from (y, z) to (y, z): pressed ribs, witness holes and a floor plate standing proud. It comes off for a reload."""
    first = m.mark()
    top, low = np.array([0.0, *top]), np.array([0.0, *low])
    along = (low - top) / np.linalg.norm(low - top)
    rings = []
    count = 2 if bow == 0 else 6
    for t in np.linspace(0, 1, count):
        centre = top + (low - top) * t + AHEAD * bow * np.sin(np.pi * t / 2) ** 2
        tangent = along * np.linalg.norm(low - top) + AHEAD * bow * np.pi / 2 * np.sin(np.pi * t)
        tangent /= np.linalg.norm(tangent)
        across = np.cross(SIDE, tangent)
        across = across if across[1] > 0 else -across
        c = 0.32
        flat = [(half, -wide + c), (half, wide - c), (half - c, wide), (-half + c, wide), (-half, wide - c), (-half, -wide + c), (-half + c, -wide), (half - c, -wide)]
        rings.append([centre + across * a + SIDE * b for a, b in flat])
    faces = m.loft(rings, stuff, crease=30, caps=(False, False), mirror=False, scale=0.95)
    skin = faces.skin
    length = skin.high[1]
    # Round the skin from the front edge: a side's middle lies a quarter of the way round, and at three quarters.
    girth = skin.high[0] - skin.low[0]
    for middle in (-girth * 0.5 + half * 0.0 + (wide - 0.32) + half + (wide - 0.32) * 0.0, None):
        pass
    sides = (skin.low[0] + 2 * (wide - 0.32) + 0.45 + (half - 0.32), skin.high[0] - 0.45 - (half - 0.32))
    for middle in sides:
        for k in range(ribs):
            at = length * (0.30 + 0.60 * k / max(ribs - 1, 1))
            press = rect(middle - half * 0.62, at - 0.20, middle + half * 0.62, at + 0.20, 0.18)
            skin.cut(press, 0.10, 0.12)
        for groove in (-0.80, 0.80):
            skin.cut(line([(middle + groove * half, length * 0.16), (middle + groove * half, length)], 0.14), 0.05, 0.08)
    m_low = low - along * 0.12 + AHEAD * bow
    tangent = along if bow == 0 else np.array(rings[-1]).mean(0) - np.array(rings[-2]).mean(0)
    tangent = tangent / np.linalg.norm(tangent)
    across = np.cross(SIDE, tangent)
    across = across if across[1] > 0 else -across
    foot = []
    for down, grow in ((0.0, lip * 0.4), (0.10, lip), (plate - 0.14, lip), (plate, lip * 0.2)):
        a, b, c = half + grow, wide + grow, 0.34
        flat = [(a, -b + c), (a, b - c), (a - c, b), (-a + c, b), (-a, b - c), (-a, -b + c), (-a + c, -b), (a - c, -b)]
        foot.append([m_low + tangent * down + across * u + SIDE * v for u, v in flat])
    base = m.loft(foot, POLYMER, crease=30, caps=(True, True), scale=0.9)
    base.end.cut(rect(-half * 0.5, -0.35, half * 0.5, 0.35, 0.3), 0.08)
    feed(m, top, along, half, wide)
    m.comes_off('Magazine', first)
    return skin, sides, length


def feed(m, top, along, half, wide):
    """What shows of a magazine out of its weapon: its closed lips and the round between them."""
    first = m.mark()
    across = np.cross(SIDE, along)
    across = across if across[1] > 0 else -across
    lips = [[top - along * up + across * u * half * share + SIDE * v * wide * share for u, v in ((1, -1), (1, 1), (-1, 1), (-1, -1))] for up, share in ((-0.3, 0.96), (0.35, 0.92), (0.55, 0.70))]
    m.loft(lips, BLACKENED, crease=30, caps=(False, True))
    round_ = wide * 0.42
    m.lathe(top - along * 0.62 - across * half * 0.86, across, [(0.0, 0.0), (0.0, round_), (half * 1.05, round_), (half * 1.45, round_ * 0.62), (half * 1.72, 0.0)], 8, BRASS)
    m.only_apart(first)


# ---------------------------------------------------------------------------------------------------------------------
# The submachine gun: a boxy alloy upper on a polymer lower, a twin-bar folding stock, a slotted handguard.

def smg():
    m = Model('SM_Gun_SMG')
    axis_z = 9.6
    # The upper receiver, one extrusion from the hinge to the handguard.
    upper = [(-1.55, 7.2), (1.55, 7.2), (2.05, 7.7), (2.05, 10.6), (1.25, 12.0), (-1.25, 12.0), (-2.05, 10.6), (-2.05, 7.7)]
    faces = m.extrude(upper, -7.6, 17.0, GUNMETAL, 0.14, axis='y', scale=1.25)
    left, right = faces.wall(1, 0), faces.wall(-1, 0)
    # On the right hand side the port, its deflector and the bolt behind it; a runs down there, up on the left.
    top, low = right.along(-2.05, 10.45), right.along(-2.05, 8.55)
    port = rect(top, 6.2, low, 11.2, 0.22)
    right.cut(rect(top - 0.22, 6.0, low + 0.22, 11.4, 0.3), 0.07, 0.08).cut(port, 0.35, 0.07).lay(port, BARE.but(color=(0.50, 0.50, 0.50)))
    right.cut(line([(top + 1.0, 6.2), (top + 1.0, 11.2)], 0.10), 0.10).shade(rect(top, 9.9, low, 11.2), 0.5, 0.8)
    m.extrude([(-2.0, 8.4), (-2.0, 10.5), (-2.62, 10.2), (-2.62, 8.7)], 5.0, 5.9, GUNMETAL, 0.1, axis='y')
    left.text('IV-9  CAL. 9 mm', left.along(2.05, 9.7), 3.6, 0.46, (0.72, 0.73, 0.72), 0.02, turn=-90, worn=0.5)
    left.text('No. 04 1779', left.along(2.05, 8.9), 3.6, 0.32, (0.62, 0.63, 0.62), 0.02, turn=-90, worn=0.5)
    for wall, x in ((left, 2.05), (right, -2.05)):
        wall.cut(line([(wall.along(x, 7.95), -7.4), (wall.along(x, 7.95), 16.8)], 0.10), 0.05)
        wall.pin(wall.along(x, 9.2), -5.6, 0.30).pin(wall.along(x, 9.2), 14.9, 0.30)
    faces.low.cut(rect(-1.15, 7.9, 1.15, 10.9, 0.4), 0.06).screw(0, 9.6, 0.62)
    rail(m, -7.0, 28.6, 13.15)
    # The charging handle in its slot on the left.
    slot = rect(left.along(2.05, 9.6), 9.4, left.along(2.05, 10.15), 16.4, 0.26)
    left.cut(slot, 0.30, 0.06).lay(slot, HOLE)
    m.box((2.0, 15.0, 9.45), (3.3, 16.0, 10.25), BLACKENED, 0.14, axis='y', corner=0.2)

    # The lower: side plates of one outline, the magazine's well in front, a tail to the hinge.
    lower = rounded([(-7.2, 7.4), (-7.2, 6.4), (-5.0, 5.5), (1.6, 5.4), (8.7, 5.4), (9.3, 3.5), (15.2, 3.2), (15.9, 4.4), (16.4, 7.4)], [0, 0.4, 0.8, 0, 0.5, 0.35, 0.35, 0.6, 0], 3)
    body = m.extrude(lower, -1.78, 1.78, POLYMER, 0.18, shared=False)
    for side in (body.high, body.low):
        side.cut(line([(-7.0, 6.9), (16.0, 6.9)], 0.09), 0.04)
        side.ribs(rect(9.9, 3.9, 15.2, 5.4, 0.3), 0.62, 0.07, 90, 0.55)
        side.pin(-3.8, 6.25, 0.28).pin(6.2, 6.25, 0.28)
        side.cut(rect(-6.6, 5.9, -5.0, 6.4, 0.2), 0.05)
    body.low.lift(disc(8.0, 6.2, 0.55), 0.10, 0.15).ribs(disc(8.0, 6.2, 0.45), 0.22, 0.04, 0)
    selector(m, body, 1.0, 6.05, 1.74)
    grip(m, POLYMER, top=(0.4, 6.0), low=(-3.0, -6.3))
    guard(m, [(9.1, 4.6), (8.7, 3.1), (7.9, 2.35), (4.0, 2.25), (2.7, 2.6), (1.6, 3.6)], POLYMER)
    trigger(m, 4.5, 5.2)

    skin, sides, length = straight_mag(m, (12.2, 5.2), (14.0, -11.2), 1.85, 1.22, BLACKENED, 5)
    for middle in sides:
        for k in range(3):
            skin.cut(disc(middle, length * (0.375 + 0.15 * k), 0.13), 0.12, 0.05).lay(disc(middle, length * (0.375 + 0.15 * k), 0.12), HOLE)

    # The handguard: eight sides, cooling slots, a hand stop.
    hand = [(-1.45, 6.55), (1.45, 6.55), (2.20, 7.45), (2.20, 10.5), (1.35, 11.95), (-1.35, 11.95), (-2.20, 10.5), (-2.20, 7.45)]
    faces = m.extrude(hand, 17.15, 29.0, POLYMER, 0.16, axis='y')
    for x in (-1, 1):
        wall = faces.wall(x, 0)
        a = sorted((wall.along(x * 2.2, 9.9), wall.along(x * 2.2, 8.7)))
        for k in range(3):
            slot = rect(a[0], 18.3 + 3.55 * k, a[1], 21.0 + 3.55 * k, 0.42)
            wall.cut(rect(a[0] - 0.2, 18.1 + 3.55 * k, a[1] + 0.2, 21.2 + 3.55 * k, 0.55), 0.06, 0.1).cut(slot, 0.4, 0.07).lay(slot, HOLE)
    for x, z in ((0, -1), (-1, -1), (1, -1)):
        wall = faces.wall(x, z)
        wall.ribs(rect(0.12, 18.0, wall.high[0] - 0.12, 27.6, 0.2), 0.55, 0.08, 90, 0.55)
    m.extrude(rounded([(27.2, 6.75), (29.2, 6.75), (29.2, 5.0), (28.5, 4.85), (27.7, 5.9)], [0, 0, 0.3, 0.3, 0.8], 3), -1.15, 1.15, POLYMER, 0.14)

    # The barrel and its muzzle, 34.1 from the grip.
    barrel(m, 28.5, 31.2, axis_z, 0.80)
    m.lathe((0, 28.9, axis_z), AHEAD, [(0.0, 1.55), (0.35, 1.55), (0.55, 1.3), (0.55, 0.7)], 16, BLACKENED)
    bore(m, 30.5, axis_z, 1.18, 0.52, 3.55, BLACKENED, slots=2)

    rear_sight(m, -4.6, 13.15, 14.60, tint=GREEN)
    front_sight(m, 26.9, 13.15, 14.60, tint=GREEN)

    # The folding stock: a hinge, two steel bars and a butt with a rubber pad. The butt's top stays under what an aiming
    # eye sees of it (25 cm behind the sights, a phone's screen reaches 0.37 cm down for each cm ahead).
    m.box((-1.45, -9.2, 6.6), (1.45, -7.5, 10.9), BLACKENED, 0.16, axis='x', corner=0.35)
    m.lathe((1.15, -8.6, 6.35), UP, [(0.0, 0.62), (0.12, 0.70), (4.65, 0.70), (4.77, 0.62), (4.77, 0.0)], 12, BLACKENED)
    m.bar([(0, -9.0, 10.1), (0, -21.9, 9.9)], 0.48, 10, GUNMETAL)
    m.bar([(0, -9.0, 7.6), (0, -12.0, 7.4), (0, -21.9, 5.5)], 0.48, 10, GUNMETAL)
    butt = rounded([(-21.5, 10.9), (-23.4, 11.7), (-23.5, 1.9), (-22.3, 1.7), (-21.7, 4.4), (-21.2, 6.6), (-21.2, 9.4)], [0.5, 0.3, 0, 0.4, 0, 0.6, 0.6], 3)
    plate = m.extrude(butt, -1.45, 1.45, POLYMER, 0.22)
    plate.high.cut(line([(-22.4, 3.0), (-22.35, 10.1)], 0.34), 0.10, 0.1)
    pad(m, rounded([(-23.35, 11.6), (-24.28, 11.3), (-24.28, 2.3), (-23.35, 1.95)], [0.1, 0.5, 0.5, 0.1], 3), 1.52)
    m.bar([(1.35, -22.3, 8.9), (2.05, -22.3, 8.8), (2.05, -22.3, 7.4), (1.35, -22.3, 7.3)], 0.15, 6, BLACKENED)

    m.sockets.update({'Muzzle': (0.0, 34.05, axis_z), 'SightMount': (0.0, 7.0, 13.15), 'Grip': (0.0, 23.0, 6.55)})
    return m


# ---------------------------------------------------------------------------------------------------------------------
# The shotgun: a steel pump action in walnut, four spare shells on its left side.

WALNUT = Stuff('wood', (0.360, 0.222, 0.122))


def shotgun():
    m = Model('SM_Gun_Shotgun')
    barrel_z, tube_z = 11.0, 8.35
    receiver = [(-1.62, 6.1), (1.62, 6.1), (1.95, 6.5), (1.95, 11.1), (1.55, 12.0), (0.85, 12.4), (-0.85, 12.4), (-1.55, 12.0), (-1.95, 11.1), (-1.95, 6.5)]
    faces = m.extrude(receiver, -5.6, 14.6, GUNMETAL, 0.16, axis='y', scale=1.2)
    left, right, floor = faces.wall(1, 0), faces.wall(-1, 0), faces.wall(0, -1)
    top, low = right.along(-1.95, 11.05), right.along(-1.95, 8.6)
    port = rect(top, 3.4, low, 10.6, 0.35)
    right.cut(rect(top - 0.2, 3.2, low + 0.2, 10.8, 0.45), 0.06, 0.08).cut(port, 0.35, 0.07).lay(port, BARE.but(color=(0.52, 0.52, 0.52)))
    right.cut(line([(top + 0.9, 3.4), (top + 0.9, 10.6)], 0.10), 0.08).shade(rect(top, 8.8, low, 10.6), 0.55, 0.9)
    m.extrude(rounded([(-1.9, 9.1), (-1.9, 10.3), (-2.75, 10.1), (-2.75, 9.3)], [0, 0, 0.2, 0.2], 2), 3.7, 5.1, BLACKENED, 0.12, axis='y')
    for wall, x in ((left, 1.95), (right, -1.95)):
        wall.pin(wall.along(x, 7.0), 1.6, 0.32).pin(wall.along(x, 7.0), 9.8, 0.32).pin(wall.along(x, 10.6), -3.9, 0.26)
        wall.cut(line([(wall.along(x, 6.75), -5.4), (wall.along(x, 6.75), 14.4)], 0.09), 0.04)
    right.text('IV-12  12 GA', right.along(-1.95, 7.8), 6.9, 0.52, (0.70, 0.70, 0.68), 0.03, turn=90, worn=0.5)
    floor.cut(rect(0.6, 4.6, floor.high[0] - 0.6, 13.4, 0.5), 0.35, 0.08).lay(rect(0.6, 4.6, floor.high[0] - 0.6, 13.4, 0.5), HOLE)
    floor.lay(rect(0.75, 5.0, floor.high[0] - 0.75, 12.4, 0.3), BLACKENED)
    faces.low.cut(rect(-1.2, 7.1, 1.2, 11.7, 0.4), 0.05).screw(0, 10.9, 0.45, 'slot')

    # The barrel over its magazine tube, clamped near the front.
    barrel(m, 14.4, 51.6, barrel_z, 1.22, sides=18, tip=1.08)
    m.lathe((0, 51.62, barrel_z), AHEAD, [(-0.35, 1.10), (-0.05, 1.10), (0.0, 1.02), (0.0, 0.86), (-1.6, 0.86), (-1.6, 0.0)], 18, GUNMETAL, scale=1.2, faces=HOLE).runs[1].lay(ring(0, 0, 0.98, 0.2), GUNMETAL)
    faces = m.lathe((0, 14.4, tube_z), AHEAD, [(0.0, 1.25), (29.8, 1.25), (29.8, 1.38), (30.1, 1.45), (31.5, 1.45), (31.8, 1.30), (31.8, 0.0)], 16, GUNMETAL)
    faces.runs[2].knurl(rect(0, 0.2, 9, 1.7), 0.24, 0.05)
    faces.runs[-1].cut(disc(0, 0, 0.45), 0.2).cut(ring(0, 0, 0.9, 0.12), 0.05)
    clamp = [(1.42 * np.cos(t), barrel_z + 1.42 * np.sin(t)) for t in np.radians(np.arange(-28, 209, 26))]
    clamp += [(1.62 * np.cos(t), tube_z + 1.62 * np.sin(t)) for t in np.radians(np.arange(152, 389, 26))]
    m.extrude(clamp, 42.0, 43.6, BLACKENED, 0.12, axis='y')
    cap_screw(m, -1.18, 42.8, 9.75, 0.36)
    m.bar([(0, 41.9, 6.8), (0, 42.0, 5.75), (0, 43.5, 5.75), (0, 43.6, 6.8)], 0.17, 6, BLACKENED)

    # The pump: walnut, seven deep grooves, held by two steel bars.
    rings = []

    def pump(y, k):
        return oval((0, y, 7.95), SIDE, UP, 2.32 * k, 2.12 * k, 2.6, 16)
    rings += [pump(18.6, 0.78), pump(18.75, 0.92), pump(19.3, 0.99)]
    for k in range(7):
        at = 21.6 + 1.75 * k
        rings += [pump(at - 0.42, 1.0), pump(at - 0.24, 0.90), pump(at + 0.24, 0.90), pump(at + 0.42, 1.0)]
    rings += [pump(35.0, 0.99), pump(35.6, 0.92), pump(35.75, 0.78)]
    m.loft(rings, WALNUT, crease=38, mirror=True)
    first = m.mark()
    m.box((1.42, 13.8, 8.0), (1.72, 19.4, 8.9), BLACKENED, 0.05, axis='y')
    m.mirrored(first)

    # The stock, one piece of walnut from the receiver through the wrist to a rubber pad, and its grip.
    # The comb dips behind the wrist and stays under what an aiming eye sees. The wrist, right before that eye, has a skin
    # of its own three times as fine, so its grain is sharp; both are one group, shaded as one surface.
    spine = [(-5.4, 9.10, 2.95, 1.78), (-6.2, 9.05, 2.80, 1.74), (-8.2, 8.75, 2.35, 1.52), (-10.4, 8.40, 2.05, 1.44), (-13.0, 7.95, 2.20, 1.52), (-17.0, 7.00, 2.95, 1.76), (-22.0, 6.85, 4.35, 2.00), (-27.0, 6.40, 5.25, 2.12), (-28.4, 6.25, 5.40, 2.12)]
    rings = [oval((0, y, z), SIDE, UP, w, h, 2.5, 18) for y, z, h, w in spine]
    first = len(m.parts)
    m.loft(rings[:6], WALNUT, crease=60, mirror=True, caps=(True, False), scale=2.6)
    faces = m.loft(rings[5:], WALNUT, crease=60, mirror=True, caps=(False, True), scale=0.8)
    for part in m.parts[first:]:
        part.group = m.groups
    faces.skin.lay(rect(-1, faces.skin.high[1] - 0.42, 60, faces.skin.high[1] + 1), POLYMER).cut(line([(0, faces.skin.high[1] - 0.42), (60, faces.skin.high[1] - 0.42)], 0.07), 0.04)
    # The receiver's tang let into the top of the wrist, with the safety's slide on it: what the eye looks along when aiming.
    m.strap([(0, -5.3, 11.98), (0, -6.6, 11.66), (0, -8.2, 11.02), (0, -9.6, 10.60), (0, -10.6, 10.34)], 1.35, 0.20, GUNMETAL, scale=2.0).skin.screw(0.0, 4.75, 0.24, 'slot')
    slide = m.box((-0.36, -7.75, 11.20), (0.36, -6.65, 11.98), BLACKENED.but(wear=1.6), 0.08, axis='x', corner=0.1, scale=2.0)
    slide.wall(0, 1).ribs(rect(-9, -0.3, 9, 0.3), 0.22, 0.05, 0)
    pad(m, rounded([(-28.35, 11.6), (-29.7, 11.35), (-30.1, 10.0), (-30.05, 2.2), (-29.6, 1.0), (-28.35, 0.92)], [0.1, 0.5, 1.2, 1.0, 0.4, 0.1], 3), 1.98)
    m.lathe((0, -23.6, 2.95), (0, 0, -1), [(0.0, 0.5), (0.35, 0.5), (0.45, 0.35), (0.45, 0.0)], 10, BLACKENED)
    # As thick and as steep as the rifle's: the same hand holds them all.
    faces = grip(m, WALNUT, top=(0.3, 6.5), low=(-3.1, -5.9), reach=(2.35, 2.1))
    guard(m, [(9.4, 6.0), (9.2, 4.6), (8.3, 3.1), (6.9, 2.55), (4.2, 2.5), (2.9, 2.8), (1.4, 3.8)], BLACKENED)
    trigger(m, 4.8, 6.0)
    m.lathe((-1.7, 7.9, 5.95), (1, 0, 0), [(0.0, 0.0), (0.0, 0.34), (0.1, 0.40), (3.3, 0.40), (3.4, 0.34), (3.4, 0.0)], 10, BLACKENED)

    # Four shells in a carrier on the left.
    m.box((1.9, 3.6, 7.0), (2.25, 13.4, 9.6), POLYMER, 0.08, axis='x', corner=0.3)
    first = m.mark()
    shell(m, (3.15, 4.9, 6.2), UP, r=1.0, length=6.2)
    until = m.mark()
    for k in range(1, 4):
        m.repeat(first, shift=(0, 2.4 * k, 0), until=until)
    m.box((2.15, 3.7, 7.7), (3.5, 13.3, 8.9), RUBBER, 0.25, axis='y', corner=0.5)

    rail(m, -4.8, 12.6, 13.15)
    line_ = 14.35
    rear_sight(m, -3.2, 13.15, line_, GUNMETAL, 1.10, 'post')
    # A blade on a ramp at the muzzle, its tip on the line of aim.
    m.extrude(rounded([(46.6, 11.9), (50.9, 11.9), (50.7, 12.9), (49.6, 13.1), (47.8, 12.6)], 0.1, 1), -0.42, 0.42, BLACKENED, 0.08)
    m.extrude(rounded([(48.5, 12.7), (50.4, 12.8), (50.2, line_), (49.7, line_)], [0, 0, 0.1, 0.1], 2), -0.28, 0.28, BLACKENED, 0.03, scale=1.5)
    bead(m, 49.62, line_, Stuff('plastic', (0.95, 0.76, 0.36), 0.3))
    m.sockets.update({'Muzzle': (0.0, 51.6, barrel_z), 'SightMount': (0.0, 4.5, 13.15), 'Grip': (0.0, 27.2, 5.9)})
    return m


# ---------------------------------------------------------------------------------------------------------------------
# The marksman's rifle: tan alloy and polymer over black steel, a long slotted handguard, a skeleton stock.

SAND = paint((0.500, 0.440, 0.350), under=(0.27, 0.26, 0.25))
SAND_POLYMER = Stuff('polymer', (0.475, 0.415, 0.330))
DARK_EARTH = paint((0.300, 0.262, 0.208), under=(0.20, 0.19, 0.18))


def dmr():
    m = Model('SM_Gun_DMR')
    axis_z = 10.1
    upper = [(-1.45, 7.7), (1.45, 7.7), (1.95, 8.3), (1.95, 11.0), (1.2, 12.25), (-1.2, 12.25), (-1.95, 11.0), (-1.95, 8.3)]
    faces = m.extrude(upper, -7.2, 17.4, SAND, 0.15, axis='y', scale=1.2)
    left, right = faces.wall(1, 0), faces.wall(-1, 0)
    top, low = right.along(-1.95, 10.8), right.along(-1.95, 8.75)
    port = rect(top, 5.2, low, 11.8, 0.25)
    right.cut(rect(top - 0.2, 5.0, low + 0.2, 12.0, 0.3), 0.06, 0.08).cut(port, 0.35, 0.07).lay(port, BARE.but(color=(0.36, 0.36, 0.37)))
    right.cut(line([(top + 0.75, 5.2), (top + 0.75, 11.8)], 0.12), 0.10).shade(rect(top, 10.0, low, 11.8), 0.6, 1.0)
    # The port's door hanging open below it.
    m.box((-2.45, 5.3, 7.9), (-1.95, 11.7, 8.7), BLACKENED, 0.08, axis='y', corner=0.15)
    m.extrude([(-1.9, 8.8), (-1.9, 10.9), (-2.65, 10.4), (-2.65, 9.1)], 3.6, 4.8, SAND, 0.12, axis='y')
    m.lathe((-1.6, 1.4, 10.2), (-0.86, -0.5, 0), [(0.0, 0.62), (1.35, 0.62), (1.45, 0.72), (1.75, 0.72), (1.85, 0.62), (1.85, 0.0)], 12, BLACKENED)
    for wall, x in ((left, 1.95), (right, -1.95)):
        wall.pin(wall.along(x, 8.6), -5.9, 0.30).pin(wall.along(x, 8.6), 15.6, 0.30)
        wall.cut(line([(wall.along(x, 10.9), 13.4), (wall.along(x, 10.9), 17.2)], 0.3), 0.08)
    left.text('IV-762 DM', left.along(1.95, 10.0), 6.4, 0.62, (0.20, 0.18, 0.15), 0.03, turn=-90)
    left.text('CAL. 7.62 mm   No. 11 2046', left.along(1.95, 9.1), 6.4, 0.34, (0.24, 0.21, 0.17), 0.02, turn=-90)
    # The cocking handle behind, a tee over the stock's tube.
    m.box((-0.6, -9.0, 11.1), (0.6, -7.0, 11.8), BLACKENED, 0.1, axis='y', corner=0.2)
    m.extrude(rounded([(-2.2, -9.4), (2.2, -9.4), (2.0, -8.0), (0.7, -7.5), (-0.7, -7.5), (-2.0, -8.0)], [0.25, 0.25, 0.3, 0.2, 0.2, 0.3], 2), 11.0, 11.75, BLACKENED, 0.14, axis='z', scale=1.4)

    lower = rounded([(-7.0, 7.9), (-7.2, 6.2), (-3.2, 5.6), (1.6, 5.5), (8.4, 5.5), (8.8, 3.9), (15.8, 3.9), (16.4, 5.0), (16.6, 7.9)], [0, 0.8, 0.8, 0, 0.5, 0.35, 0.4, 0.5, 0], 3)
    body = m.extrude(lower, -1.70, 1.70, SAND, 0.18, shared=False)
    for side in (body.high, body.low):
        side.cut(line([(-7.0, 7.35), (16.4, 7.35)], 0.09), 0.04)
        side.lift(rect(9.6, 4.3, 15.4, 6.9, 0.5), 0.08, 0.25).ribs(rect(10.1, 4.6, 14.9, 5.8, 0.3), 0.6, 0.07, 0, 0.55)
        side.pin(-4.6, 6.7, 0.30).pin(5.9, 6.4, 0.28).pin(3.0, 6.4, 0.24)
        side.lift(disc(7.6, 6.5, 0.55), 0.08, 0.12).lay(disc(7.6, 6.5, 0.45), BLACKENED).ribs(disc(7.6, 6.5, 0.42), 0.2, 0.04, 90)
    selector(m, body, 0.7, 6.35, 1.66)
    grip(m, POLYMER, top=(0.3, 6.1), low=(-3.6, -6.2), reach=(2.3, 2.1))
    guard(m, [(8.7, 5.0), (8.4, 3.2), (7.6, 2.4), (4.0, 2.3), (2.7, 2.6), (1.6, 3.6)], BLACKENED)
    trigger(m, 4.5, 5.3)
    skin, sides, length = straight_mag(m, (12.3, 5.2), (12.9, -6.3), 3.0, 1.28, POLYMER, 4, plate=1.0)

    hand = [(-1.35, 7.0), (1.35, 7.0), (2.05, 7.95), (2.05, 11.0), (1.25, 12.2), (-1.25, 12.2), (-2.05, 11.0), (-2.05, 7.95)]
    faces = m.extrude(hand, 17.55, 41.6, SAND, 0.15, axis='y')
    for x in (-1, 1):
        wall = faces.wall(x, 0)
        a = sorted((wall.along(x * 2.05, 10.15), wall.along(x * 2.05, 9.05)))
        for k in range(4):
            slot = rect(a[0], 19.0 + 5.5 * k, a[1], 23.1 + 5.5 * k, 0.5)
            wall.cut(rect(a[0] - 0.18, 18.82 + 5.5 * k, a[1] + 0.18, 23.28 + 5.5 * k, 0.6), 0.05, 0.1).cut(slot, 0.4, 0.07).lay(slot, HOLE)
        wall.screw(wall.along(x * 2.05, 8.4), 18.6, 0.26).screw(wall.along(x * 2.05, 8.4), 40.6, 0.26)
        low = faces.wall(x, -1)
        for k in range(6):
            slot = rect(low.high[0] * 0.28, 19.4 + 3.7 * k, low.high[0] * 0.72, 21.7 + 3.7 * k, 0.22)
            low.cut(slot, 0.35, 0.06).lay(slot, HOLE)
    floor = faces.wall(0, -1)
    floor.ribs(rect(0.2, 19.0, floor.high[0] - 0.2, 40.0, 0.2), 0.6, 0.07, 90, 0.55)
    rail(m, -6.6, 41.2, 13.3, BLACKENED)

    barrel(m, 41.4, 57.0, axis_z, 0.98, sides=14, tip=0.92)
    m.lathe((0, 41.55, axis_z), AHEAD, [(0.0, 1.75), (0.3, 1.75), (0.45, 1.55), (0.45, 0.9)], 16, BLACKENED)
    m.box((-1.35, 43.6, 8.6), (1.35, 46.4, 12.1), BLACKENED, 0.15, axis='y', corner=0.45)
    m.lathe((0, 43.8, 11.75), (0, -1, 0), [(0.0, 0.42), (2.4, 0.42)], 8, BARE)
    cap_screw(m, -1.33, 45.0, 9.3, 0.34)
    # The brake: three slanted ports a side.
    faces = m.lathe((0, 56.2, axis_z), AHEAD, [(0.0, 1.0), (0.15, 1.35), (0.9, 1.35), (1.1, 1.52), (5.4, 1.52), (5.72, 1.36), (5.72, 0.55), (4.2, 0.5), (4.2, 0.0)], 18, BLACKENED, scale=1.2)
    skin = faces.runs[1] if faces.runs[1].high[1] > 3 else faces.runs[0]
    for k in range(3):
        for around in (0.5,):
            at = skin.high[1] - 1.35 - 1.25 * k
            slot = turned(rect(skin.high[0] * around - 1.05, at - 0.27, skin.high[0] * around + 1.05, at + 0.27, 0.24), skin.high[0] * around, at, 0)
            skin.cut(slot, 0.4, 0.05).lay(slot, HOLE)
    for run in faces.runs[-2:]:
        run.lay(lambda a, b: np.full(a.shape, -1.0), HOLE)

    # The stock on its tube: an open frame, a raised cheek piece, a rubber pad.
    m.lathe((0, -7.0, 9.5), (0, -1, 0), [(0.0, 1.9), (0.5, 1.9), (0.7, 1.45), (3.0, 1.45), (3.0, 1.10), (5.0, 1.10)], 16, BLACKENED)
    # Its top dips behind the tube, under what an aiming eye sees, and the cheek piece rises again along that same line.
    frame = rounded([(-9.9, 10.9), (-9.9, 7.6), (-14.6, 7.0), (-18.4, 3.6), (-21.0, -0.2), (-26.3, -0.6), (-26.3, 11.6), (-21.0, 11.3), (-17.4, 9.8), (-13.4, 10.5)], [0.5, 0.6, 1.6, 1.2, 1.0, 0, 0, 1.0, 1.6, 0], 3)
    hole = rounded([(-24.0, 6.9), (-17.0, 6.9), (-20.6, 2.6), (-23.6, 1.8)], [0.5, 0.7, 0.7, 0.5], 3)
    faces = m.extrude(frame, -1.62, 1.62, SAND_POLYMER, 0, holes=[hole], edge=[(0.0, 0.42), (0.14, 0.12), (0.45, 0.0)])
    faces.high.cut(line([(-25.4, 0.6), (-25.4, 11.0)], 0.22), 0.07, 0.1).cut(line([(-11.3, 8.1), (-23.6, 8.1)], 0.30), 0.08, 0.1).screw(-11.6, 9.4, 0.36)
    top = faces.wall(0, 1)
    ends = sorted((top.along(-16.4, 10.0), top.along(-11.4, 10.7)))
    top.cut(rect(ends[0], -0.95, ends[1], 0.95, 0.35), 0.06, 0.06).ribs(rect(ends[0] + 0.3, -0.7, ends[1] - 0.3, 0.7, 0.2), 0.62, 0.07, 0, 0.6)
    cheek = rounded([(-18.2, 9.8), (-18.5, 10.65), (-21.6, 11.85), (-24.8, 12.15), (-25.5, 11.2), (-21.0, 10.9)], [0, 0.3, 0.8, 0.5, 0, 0], 2)
    cheek_top(m.extrude(cheek, -1.62, 1.62, REST, 0, edge=[(0.0, 0.65), (0.16, 0.22), (0.6, 0.0)]))
    m.lathe((-1.62, -19.6, 9.4), (-1, 0, 0), [(0.0, 0.75), (0.35, 0.75), (0.45, 0.62), (0.45, 0.0)], 14, BLACKENED, mirror=False).runs[0].ribs(rect(-9, 0.02, 9, 0.36), 0.24, 0.05, 0)
    pad(m, rounded([(-26.2, 11.7), (-27.1, 11.5), (-27.38, 10.7), (-27.38, -0.1), (-27.0, -0.75), (-26.2, -0.7)], [0.1, 0.4, 0.8, 0.7, 0.3, 0.1], 3), 1.62)
    rear_sight(m, -4.4, 13.3, 15.15, DARK_EARTH, 0.94, 'bars')
    front_sight(m, 39.6, 13.3, 15.15, DARK_EARTH)
    m.sockets.update({'Muzzle': (0.0, 61.9, axis_z), 'SightMount': (0.0, 6.0, 13.3), 'Grip': (0.0, 27.5, 7.0)})
    return m


# ---------------------------------------------------------------------------------------------------------------------
# The sniper rifle: a bolt action bedded in an olive thumbhole stock, a heavy fluted barrel, a bipod folded forward.

OLIVE = Stuff('polymer', (0.262, 0.272, 0.200))


def sniper():
    m = Model('SM_Gun_Sniper')
    axis_z = 10.5
    receiver = [(-1.5, 8.3), (1.5, 8.3), (1.95, 9.2), (1.95, 11.0), (1.2, 12.2), (-1.2, 12.2), (-1.95, 11.0), (-1.95, 9.2)]
    faces = m.extrude(receiver, -4.0, 19.0, GUNMETAL, 0.15, axis='y', scale=1.3)
    left, right = faces.wall(1, 0), faces.wall(-1, 0)
    top, low = right.along(-1.95, 11.6), right.along(-1.95, 9.5)
    port = rect(top, 3.2, low, 12.6, 0.4)
    right.cut(port, 0.35, 0.08).lay(port, BARE.but(color=(0.58, 0.58, 0.58))).shade(rect(top, 11.0, low, 12.6), 0.6, 1.0)
    # The bolt's flutes seen through the port.
    for k in range(3):
        right.cut(line([(top + 0.5 + 0.55 * k, 3.4), (top + 0.5 + 0.55 * k, 12.4)], 0.18), 0.10, 0.1)
    left.text('IV-338 LR', left.along(1.95, 10.4), 9.6, 0.66, (0.70, 0.70, 0.68), 0.03, turn=-90, worn=0.5)
    left.text('No. 07 0613', left.along(1.95, 9.5), 9.6, 0.34, (0.62, 0.62, 0.60), 0.02, turn=-90, worn=0.5)
    left.pin(left.along(1.95, 10.1), 17.6, 0.3).pin(left.along(1.95, 10.1), 0.6, 0.3)
    rail(m, -2.6, 18.4, 13.25, BLACKENED)

    # The bolt: its shroud behind, and a handle swept down and back to a round knob.
    m.lathe((0, -3.8, 10.35), (0, -1, 0), [(0.0, 1.62), (1.1, 1.62), (2.2, 1.40), (3.4, 1.10), (3.55, 0.95), (3.55, 0.45), (3.9, 0.40), (3.9, 0.0)], 16, BLACKENED, scale=1.6)
    m.box((-1.9, -3.4, 9.2), (-0.6, -1.2, 11.3), BARE.but(color=(0.55, 0.55, 0.55)), 0.15, axis='x', corner=0.4)
    m.bar([(-1.6, -2.3, 10.2), (-2.9, -2.35, 9.9), (-4.2, -2.7, 8.8), (-5.2, -3.2, 7.4)], [0.62, 0.58, 0.46, 0.44], 10, BARE.but(color=(0.55, 0.55, 0.55)))
    knob = np.array((-5.2, -3.2, 7.4))
    m.lathe(knob, (-1.0, -0.5, -1.4), [(-0.2, 0.44), (0.05, 0.80), (0.5, 1.05), (1.1, 1.12), (1.7, 1.0), (2.1, 0.65), (2.25, 0.0)], 14, POLYMER, crease=60).runs[0].knurl(rect(0, 0.9, 9, 2.1), 0.26, 0.05)

    # The barrel: heavy, fluted, a three-port brake.
    faces = m.lathe((0, 18.8, axis_z), AHEAD, [(0.0, 1.62), (3.6, 1.62), (5.6, 1.36), (46.6, 1.14)], 18, GUNMETAL)
    for k in range(3):
        around = faces.runs[-1].high[0] * (0.18 + 0.32 * k)
        for run in faces.runs:
            run.cut(line([(around, run.high[1] * 0.30), (around, run.high[1] * 0.80)], 0.55), 0.16, 0.35)
    faces = m.lathe((0, 65.2, axis_z), AHEAD, [(0.0, 1.15), (0.2, 1.5), (0.8, 1.5), (1.0, 1.80), (5.8, 1.80), (6.3, 1.58), (6.3, 0.62), (4.6, 0.55), (4.6, 0.0)], 18, BLACKENED, scale=1.2)
    skin = max(faces.runs, key=lambda c: c.high[1] - c.low[1])
    for k in range(3):
        at = skin.high[1] - 1.55 - 1.35 * k
        slot = rect(skin.high[0] * 0.5 - 1.2, at - 0.32, skin.high[0] * 0.5 + 1.2, at + 0.32, 0.28)
        skin.cut(slot, 0.4, 0.05).lay(slot, HOLE)
    for run in faces.runs[-2:]:
        run.lay(lambda a, b: np.full(a.shape, -1.0), HOLE)

    # The stock: one outline from the butt, cut through before it, over the hand to the forend.
    stock = rounded([(-28.0, 10.9), (-28.0, 0.2), (-22.4, 0.5), (-13.6, 5.0), (-9.6, 6.5), (-1.4, 6.5), (0.2, 5.6), (1.8, 5.6), (8.6, 5.6), (9.2, 4.6), (17.6, 4.6), (18.4, 5.6), (35.2, 6.3), (37.4, 7.4), (37.4, 9.6), (-5.2, 9.6), (-8.4, 9.1), (-14.0, 9.4), (-18.6, 10.9)],
                    [0, 0, 2.0, 2.4, 2.4, 0, 0, 0, 0.5, 0.4, 0.4, 0.5, 1.5, 0.8, 0.4, 0.8, 0, 1.6, 1.2], 3)
    hole = rounded([(-24.4, 8.2), (-14.0, 7.7), (-15.4, 6.4), (-21.6, 3.2), (-24.4, 2.9)], [1.0, 0.6, 1.2, 1.4, 1.0], 3)
    faces = m.extrude(stock, -2.12, 2.12, OLIVE, 0, holes=[hole], edge=[(0.0, 0.70), (0.20, 0.22), (0.70, 0.0)], shared=False)
    for side in (faces.high, faces.low):
        for k in range(3):
            slot = rect(20.6 + 4.6 * k, 7.35, 23.8 + 4.6 * k, 8.25, 0.42)
            side.cut(slot, 0.3, 0.08).lay(slot, HOLE)
        side.stipple(poly(rounded([(19.6, 6.05), (34.8, 6.65), (34.8, 7.0), (19.6, 7.0)], 0.1, 1)), 0.17, 0.04)
        side.screw(1.0, 7.6, 0.42).screw(16.4, 7.6, 0.42).cut(line([(-26.9, 1.3), (-26.9, 10.0)], 0.2), 0.06, 0.08)
        side.lift(rect(8.9, 5.0, 17.9, 8.7, 0.6), 0.06, 0.2)
        side.lift(disc(-11.6, 7.9, 1.0), 0.06, 0.1).lay(disc(-11.6, 7.9, 0.75), BLACKENED).cut(disc(-11.6, 7.9, 0.45), 0.2, 0.08)
    faces.low.text('.338', 13.4, 7.6, 0.8, (0.72, 0.72, 0.62), 0.0, worn=0.6)
    grip(m, OLIVE, top=(0.3, 6.6), low=(-3.1, -5.9), reach=(2.35, 2.1))
    # The cheek piece rises toward the butt along the edge of what an aiming eye sees.
    cheek_top(m.extrude(rounded([(-24.9, 10.6), (-24.3, 12.0), (-19.8, 12.0), (-16.3, 10.75), (-15.7, 9.7)], [0, 0.6, 0.8, 0.4, 0], 2), -1.9, 1.9, REST, 0, edge=[(0.0, 0.85), (0.18, 0.28), (0.8, 0.0)]))
    m.lathe((-2.1, -18.8, 9.4), (-1, 0, 0), [(0.0, 0.70), (0.35, 0.70), (0.45, 0.58), (0.45, 0.0)], 14, BLACKENED, mirror=False)
    m.box((-1.95, -28.35, 0.1), (1.95, -27.95, 11.0), BLACKENED, 0.05, axis='x', corner=0.2)
    m.box((-1.95, -28.75, 0.1), (1.95, -28.40, 11.0), BLACKENED, 0.05, axis='x', corner=0.2)
    pad(m, rounded([(-28.75, 11.1), (-29.4, 10.9), (-29.62, 10.1), (-29.62, 0.9), (-29.3, 0.1), (-28.75, 0.0)], [0.1, 0.3, 0.7, 0.7, 0.3, 0.1], 3), 2.05)
    guard(m, [(8.9, 5.2), (8.5, 3.4), (7.6, 2.6), (4.1, 2.5), (2.9, 2.8), (1.4, 3.8)], BLACKENED)
    trigger(m, 4.6, 5.5)
    straight_mag(m, (13.4, 5.2), (13.7, -0.9), 3.5, 1.45, BLACKENED, 2, plate=0.9)

    # The bipod, folded forward under the barrel.
    m.box((-1.5, 34.4, 5.0), (1.5, 37.0, 6.9), BLACKENED, 0.14, axis='y', corner=0.3)
    m.lathe((-2.0, 36.0, 5.8), (1, 0, 0), [(0.0, 0.0), (0.0, 0.55), (0.12, 0.65), (3.88, 0.65), (4.0, 0.55), (4.0, 0.0)], 12, BLACKENED)
    first = m.mark()
    m.bar([(1.55, 36.0, 5.8), (1.65, 48.0, 6.6)], 0.62, 8, BLACKENED)
    m.bar([(1.65, 47.0, 6.55), (1.72, 56.5, 7.2)], 0.44, 8, BARE.but(color=(0.45, 0.45, 0.46)))
    m.lathe((1.65, 47.6, 6.58), (0.0, 1.0, 0.067), [(0.0, 0.66), (0.1, 0.78), (0.9, 0.78), (1.0, 0.6)], 10, POLYMER)
    m.lathe((1.72, 56.2, 7.18), (0.0, 1.0, 0.067), [(0.0, 0.5), (0.2, 0.72), (1.5, 0.80), (1.9, 0.62), (1.95, 0.0)], 10, RUBBER)
    m.mirrored(first)

    line_ = 14.85
    rear_sight(m, -0.9, 13.25, line_, BLACKENED, 0.98, 'dot', AMBER)
    m.lathe((0, 59.4, axis_z), AHEAD, [(0.0, 1.2), (0.1, 1.45), (2.2, 1.45), (2.3, 1.2)], 16, BLACKENED)
    m.extrude(rounded([(59.5, 11.7), (61.6, 11.7), (61.3, 13.0), (60.9, line_), (60.5, line_), (59.9, 13.0)], [0, 0, 0.3, 0.06, 0.06, 0.3], 2), -0.30, 0.30, BLACKENED, 0.03, scale=1.5)
    bead(m, 60.46, line_, Stuff('plastic', AMBER, 0.3))
    ear = [(1.3 * np.cos(t), 13.35 + 1.75 * np.sin(t)) for t in np.radians(np.arange(-70, 71, 20))] + [(1.08 * np.cos(t), 13.35 + 1.5 * np.sin(t)) for t in np.radians(np.arange(70, -71, -20))]
    first = m.mark()
    m.extrude(ear, 60.0, 61.2, BLACKENED, 0.05, axis='y')
    m.mirrored(first)
    m.sockets.update({'Muzzle': (0.0, 71.5, axis_z), 'SightMount': (0.0, 7.5, 13.25), 'Grip': (0.0, 26.0, 6.0)})
    return m


# ---------------------------------------------------------------------------------------------------------------------
# The assault rifle: a grey receiver in black furniture, a tall sight rail, a hinged skeleton stock.

TUNGSTEN = paint((0.345, 0.352, 0.350), under=(0.21, 0.21, 0.21))


def ghost_ring(m, y, foot, line_, stuff=BLACKENED):
    """A rear sight to look through: a thin ring on a stem between two ears, on a low clamp."""
    m.box((-1.22, y - 0.95, foot - 0.62), (1.22, y + 0.95, foot + 0.36), stuff, 0.09, axis='y', corner=0.12, scale=2.0)
    turn = np.radians(np.linspace(-58, 238, 15))
    outline = [(0.80 * np.cos(t), line_ + 0.80 * np.sin(t)) for t in turn] + [(-0.36, foot + 0.2), (0.36, foot + 0.2)]
    hole = [(0.60 * np.cos(t), line_ + 0.60 * np.sin(t)) for t in np.radians(np.arange(0, 360, 24))]
    m.extrude(outline, y - 0.42, y - 0.14, stuff, 0.05, holes=[hole], axis='y', scale=2.4, shared=False)
    ear = rounded([(1.20, foot + 0.2), (1.20, line_ + 0.15), (1.06, line_ + 0.52), (0.94, line_ + 0.52), (0.90, foot + 0.2)], [0, 0.5, 0.08, 0.08, 0], 3)
    first = m.mark()
    m.extrude(ear, y - 0.70, y + 0.55, stuff, 0.06, axis='y', scale=1.8)
    m.mirrored(first)
    # The windage drum on the right, knurled round its rim.
    drum = m.lathe((-1.18, y + 0.05, foot + 0.55), (-1, 0, 0), [(0.0, 0.46), (0.46, 0.46), (0.54, 0.38), (0.54, 0.0)], 12, stuff, mirror=False, scale=1.6)
    drum.runs[0].ribs(rect(-9, 0.04, 9, 0.46), 0.2, 0.05, 0)
    drum.runs[-1].cut(rect(-0.3, -0.05, 0.3, 0.05), 0.08, 0.02)
    m.sockets['Sight'] = (0.0, y - 0.42, line_)


def cocking_handle(m, y, z, stuff=BLACKENED):
    """A tee behind the receiver, its wings ribbed for the fingers and a sprung latch on the left one."""
    m.box((-0.62, y, z - 0.62), (0.62, y + 3.6, z - 0.06), stuff, 0.08, axis='y', corner=0.12, scale=1.6)
    wings = rounded([(-2.45, y - 0.25), (2.45, y - 0.25), (2.55, y + 0.35), (2.30, y + 1.05), (0.85, y + 1.45), (-0.85, y + 1.45), (-2.30, y + 1.05), (-2.55, y + 0.35)], [0.2, 0.2, 0.2, 0.25, 0.3, 0.3, 0.25, 0.2], 2)
    faces = m.extrude(wings, z - 0.72, z, stuff, 0.12, axis='z', scale=2.2, shared=False)
    for side in (-1, 1):
        faces.high.ribs(rect(min(side * 1.15, side * 2.35), y - 0.05, max(side * 1.15, side * 2.35), y + 0.85, 0.15), 0.30, 0.06, 0, 0.55)
    faces.high.cut(line([(-0.85, y + 0.1), (0.85, y + 0.1)], 0.10), 0.04).cut(rect(-0.45, y + 0.35, 0.45, y + 1.15, 0.2), 0.05).pin(1.05, y + 0.98, 0.15)
    m.box((1.30, y - 0.46, z - 0.60), (2.62, y - 0.18, z - 0.10), BLACKENED.but(wear=1.6), 0.07, axis='x', corner=0.08, scale=1.8)


def rifle():
    m = Model('SM_Gun_Rifle')
    axis_z, top = 9.93, 14.81
    upper = [(-1.5, 7.3), (1.5, 7.3), (2.0, 7.9), (2.0, 11.3), (1.1, 12.7), (-1.1, 12.7), (-2.0, 11.3), (-2.0, 7.9)]
    faces = m.extrude(upper, -4.9, 17.5, TUNGSTEN, 0.16, axis='y', scale=1.3, shared=False)
    left, right = faces.wall(1, 0), faces.wall(-1, 0)
    high, low = right.along(-2.0, 11.1), right.along(-2.0, 9.0)
    port = rect(high, 7.6, low, 13.8, 0.25)
    right.cut(rect(high - 0.2, 7.4, low + 0.2, 14.0, 0.32), 0.06, 0.08).cut(port, 0.35, 0.07).lay(port, BARE.but(color=(0.42, 0.42, 0.43)))
    right.cut(line([(high + 0.8, 7.6), (high + 0.8, 13.8)], 0.12), 0.10).shade(rect(high, 12.2, low, 13.8), 0.6, 1.0)
    m.extrude([(-1.95, 8.9), (-1.95, 11.1), (-2.65, 10.6), (-2.65, 9.3)], 6.0, 7.2, TUNGSTEN, 0.12, axis='y')
    m.box((-2.42, 7.7, 8.1), (-1.95, 13.7, 8.9), BLACKENED, 0.08, axis='y', corner=0.15)
    left.text('IV-556', left.along(2.0, 10.3), 9.4, 0.72, (0.12, 0.12, 0.12), 0.03, turn=-90, worn=0.3)
    left.text('CAL. 5.56 mm   No. 02 1186', left.along(2.0, 9.3), 9.4, 0.36, (0.14, 0.14, 0.14), 0.02, turn=-90, worn=0.3)
    for wall, x in ((left, 2.0), (right, -2.0)):
        wall.pin(wall.along(x, 8.7), -3.9, 0.32).pin(wall.along(x, 8.7), 16.2, 0.32)
        wall.cut(line([(wall.along(x, 10.9), -4.6), (wall.along(x, 10.9), 5.2)], 0.22), 0.08, 0.08)
    # The two slopes under the rail and the back plate face whoever aims.
    for x in (-1, 1):
        slope = faces.wall(x, 0.9)
        middle = (slope.low[0] + slope.high[0]) / 2
        slope.cut(rect(middle - 0.32, -4.0, middle + 0.32, -0.6, 0.3), 0.07, 0.1).screw(middle, 0.4, 0.22).screw(middle, 16.4, 0.22)
    faces.low.cut(rect(-1.55, 8.1, 1.55, 11.4, 0.4), 0.07, 0.06).screw(-1.1, 11.9, 0.2, 'cross').screw(1.1, 11.9, 0.2, 'cross')

    # The rail stands on a web pierced to save weight.
    web = m.box((-0.72, -4.4, 12.55), (0.72, 37.7, top - 0.95), TUNGSTEN, 0.05, axis='y', corner=0.0, wall_scale=0.9)
    for x in (-1, 1):
        wall = web.wall(x, 0)
        middle = (wall.low[0] + wall.high[0]) / 2
        for k in range(10):
            hole = rect(middle - 0.26, -2.6 + 4.0 * k, middle + 0.26, -0.2 + 4.0 * k, 0.24)
            wall.cut(hole, 0.3, 0.05).lay(hole, HOLE)
    rail(m, -4.4, 37.7, top, BLACKENED)

    lower = rounded([(-4.9, 7.5), (-4.9, 6.5), (-3.0, 5.9), (1.4, 5.7), (8.5, 5.6), (9.2, 3.6), (9.5, 1.7), (18.2, 1.7), (18.7, 3.2), (18.7, 7.5)], [0, 0.5, 0.8, 0, 0.5, 0.5, 0.35, 0.4, 0.6, 0], 3)
    body = m.extrude(lower, -1.72, 1.72, POLYMER, 0.18, shared=False)
    for side in (body.high, body.low):
        side.cut(line([(-4.8, 7.1), (18.6, 7.1)], 0.09), 0.04)
        side.lift(rect(10.3, 2.4, 17.8, 6.5, 0.6), 0.09, 0.25)
        for k in range(4):
            side.cut(line([(11.2 + 1.6 * k, 2.9), (12.0 + 1.6 * k, 5.9)], 0.42), 0.09, 0.12)
        side.pin(-3.7, 6.5, 0.30).pin(6.0, 6.45, 0.27).pin(3.1, 6.45, 0.24)
    body.low.lift(disc(8.6, 6.3, 0.55), 0.10, 0.12).lay(disc(8.6, 6.3, 0.45), BLACKENED).ribs(disc(8.6, 6.3, 0.42), 0.2, 0.04, 90)
    m.extrude(rounded([(8.9, 7.0), (10.1, 7.0), (10.2, 5.4), (9.5, 4.6), (8.8, 5.4)], 0.25, 2), 1.68, 2.05, BLACKENED, 0.1).high.ribs(rect(9.0, 4.9, 10.0, 6.0), 0.24, 0.05, 90)
    selector(m, body, 0.9, 6.45, 1.68)
    grip(m, POLYMER, top=(0.3, 6.2), low=(-3.1, -5.9), reach=(2.35, 2.1))
    guard(m, [(9.0, 4.9), (8.7, 3.3), (7.8, 2.45), (4.1, 2.35), (2.8, 2.65), (1.6, 3.7)], POLYMER)
    trigger(m, 4.5, 5.4)
    straight_mag(m, (14.0, 2.7), (14.5, -10.1), 3.35, 1.24, BLACKENED, 4, bow=1.0)

    hand = [(-1.4, 5.0), (1.4, 5.0), (2.25, 6.0), (2.25, 11.2), (1.3, 12.6), (-1.3, 12.6), (-2.25, 11.2), (-2.25, 6.0)]
    faces = m.extrude(hand, 17.65, 38.1, POLYMER, 0.16, axis='y')
    for x in (-1, 1):
        wall = faces.wall(x, 0)
        a = sorted((wall.along(x * 2.25, 10.4), wall.along(x * 2.25, 9.2)))
        for k in range(4):
            slot = rect(a[0], 19.2 + 4.7 * k, a[1], 22.6 + 4.7 * k, 0.5)
            wall.cut(rect(a[0] - 0.18, 19.02 + 4.7 * k, a[1] + 0.18, 22.78 + 4.7 * k, 0.6), 0.05, 0.1).cut(slot, 0.4, 0.07).lay(slot, HOLE)
        wall.ribs(rect(*sorted((wall.along(x * 2.25, 8.4), wall.along(x * 2.25, 6.4)))[:1], 20.0, sorted((wall.along(x * 2.25, 8.4), wall.along(x * 2.25, 6.4)))[1], 36.8, 0.3), 0.6, 0.07, 90, 0.55)
        wall.screw(wall.along(x * 2.25, 7.4), 18.6, 0.24)
    first = m.mark()
    rail(m, 21.6, 37.4, -3.95, BLACKENED)
    m.place(first, turn_about('y', 180))

    barrel(m, 37.9, 44.0, axis_z, 0.86, sides=14)
    m.lathe((0, 38.05, axis_z), AHEAD, [(0.0, 1.7), (0.3, 1.7), (0.45, 1.5), (0.45, 0.8)], 16, BLACKENED)
    m.box((-1.2, 39.6, 8.7), (1.2, 41.9, 12.0), BLACKENED, 0.14, axis='y', corner=0.4)
    m.lathe((0, 39.8, 11.5), (0, -1, 0), [(0.0, 0.40), (1.7, 0.40)], 8, BARE)
    m.lathe((0, 41.8, 11.5), AHEAD, [(0.0, 0.5), (0.4, 0.5), (0.5, 0.4), (0.5, 0.0)], 8, BLACKENED)
    m.bar([(0.4, 40.0, 8.8), (0.4, 40.1, 7.5), (0.4, 41.4, 7.5), (0.4, 41.5, 8.8)], 0.17, 6, BLACKENED)
    bore(m, 43.2, axis_z, 1.32, 0.52, 7.63, BLACKENED, slots=3)

    # The hinge: a steel block, three knuckles on a pin at the left, the release button at the right.
    block = m.box((-1.62, -6.9, 7.7), (1.62, -4.8, 12.35), BLACKENED, 0.14, axis='y', corner=0.35, scale=1.6)
    block.wall(0, 1).cut(line([(0.3, -5.85), (2.6, -5.85)], 0.12), 0.08)
    knuckle = m.lathe((1.78, -6.55, 7.5), UP, [(0.0, 0.52), (0.1, 0.62), (1.62, 0.62), (1.66, 0.52), (1.78, 0.52), (1.82, 0.62), (3.22, 0.62), (3.26, 0.52), (3.38, 0.52), (3.42, 0.62), (4.9, 0.62), (5.0, 0.52), (5.0, 0.0)], 12, BLACKENED, scale=1.6)
    knuckle.runs[-1].lay(disc(0, 0, 0.32), BARE).cut(ring(0, 0, 0.34, 0.07), 0.05).cut(turned(rect(-0.3, -0.05, 0.3, 0.05), 0, 0, 25), 0.08, 0.02)
    button = m.lathe((-1.6, -5.9, 10.4), (-1, 0, 0), [(0.0, 0.62), (0.18, 0.62), (0.2, 0.48), (0.62, 0.48), (0.70, 0.40), (0.70, 0.0)], 12, BLACKENED, mirror=False, scale=1.4)
    button.runs[-1].ribs(disc(0, 0, 0.36), 0.18, 0.04, 90)

    # The stock: an open frame of polymer. What faces the eye is its upper bar: two windows through it, a rubber cheek rest.
    frame = rounded([(-6.85, 11.9), (-6.85, 8.5), (-10.4, 8.2), (-20.4, 1.4), (-26.1, 0.8), (-26.1, 12.0), (-8.0, 12.0)], [0.2, 0.7, 1.4, 1.6, 0.3, 0.3, 0.6], 3)
    hole = rounded([(-23.8, 9.7), (-12.6, 9.7), (-20.3, 4.3), (-23.8, 3.8)], [0.5, 0.8, 0.8, 0.5], 3)
    faces = m.extrude(frame, -1.42, 1.42, POLYMER, 0, holes=[hole], edge=[(0.0, 0.40), (0.14, 0.12), (0.42, 0.0)])
    faces.high.cut(line([(-25.2, 1.9), (-25.2, 11.2)], 0.22), 0.07, 0.1).cut(line([(-11.6, 10.8), (-23.4, 10.8)], 0.34), 0.08, 0.1).pin(-8.2, 10.2, 0.34).screw(-24.6, 8.6, 0.3)
    bar_ = faces.wall(0, 1)
    for y0, y1 in ((-14.0, -11.7), (-11.0, -8.7)):
        a = sorted((bar_.along(y0, 12.0), bar_.along(y1, 12.0)))
        window = rect(a[0], -0.55, a[1], 0.55, 0.42)
        bar_.lift(rect(a[0] - 0.24, -0.79, a[1] + 0.24, 0.79, 0.6), 0.05, 0.05).cut(window, 0.45, 0.06).lay(window, HOLE)
    rest = m.extrude(rounded([(-25.0, 11.9), (-24.5, 12.55), (-15.2, 12.55), (-14.5, 11.9)], [0.1, 0.5, 0.5, 0.1], 2), -1.5, 1.5, REST, 0, edge=[(0.0, 0.6), (0.15, 0.2), (0.55, 0.0)])
    cheek_top(rest)
    pad(m, rounded([(-26.0, 12.1), (-26.75, 11.9), (-26.96, 11.2), (-26.96, 1.4), (-26.7, 0.75), (-26.0, 0.7)], [0.1, 0.35, 0.6, 0.6, 0.3, 0.1], 3), 1.5)
    m.lathe((-1.42, -22.4, 2.6), (-1, 0, 0), [(0.0, 0.62), (0.2, 0.62), (0.28, 0.5), (0.28, 0.0)], 12, BLACKENED, mirror=False).runs[-1].cut(disc(0, 0, 0.32), 0.15).lay(disc(0, 0, 0.3), HOLE)

    cocking_handle(m, -7.5, 13.42)
    ghost_ring(m, 1.42, top, 16.69)
    front_sight(m, 35.9, top, 16.69)
    m.sockets.update({'Muzzle': (0.0, 50.83, axis_z), 'SightMount': (0.0, 8.0, top), 'Grip': (0.0, 30.0, 3.95)})
    return m


# ---------------------------------------------------------------------------------------------------------------------
# The pistol: a brushed steel slide on a polymer frame, an outside hammer, a lamp under the barrel.

def pistol():
    m = Model('SM_Gun_Pistol')
    axis_z = 8.9
    slide = [(-1.52, 6.7), (1.52, 6.7), (1.60, 6.8), (1.60, 10.2), (1.02, 11.3), (-1.02, 11.3), (-1.60, 10.2), (-1.60, 6.8)]
    faces = m.extrude(slide, -4.85, 18.9, GUNMETAL.but(color=(0.330, 0.336, 0.345)), 0.12, axis='y', scale=1.7, shared=False)
    left, right, top = faces.wall(1, 0), faces.wall(-1, 0), faces.wall(0, 1)
    for wall, x in ((left, 1.6), (right, -1.6)):
        a = sorted((wall.along(x, 7.1), wall.along(x, 10.1)))
        for start, end in ((-4.3, -0.9), (13.9, 17.2)):
            wall.ribs(rect(a[0], start, a[1], end, 0.1), 0.42, 0.09, 78 if x > 0 else 102, 0.5)
        wall.cut(line([(wall.along(x, 7.0), -0.6), (wall.along(x, 7.0), 13.6)], 0.10), 0.05)
    high, low = right.low[0], right.high[0]
    if right.along(-1.6, 10.2) > right.along(-1.6, 6.8):
        high, low = low, high
    inner = right.along(-1.6, 8.6)
    port = rect(min(high, inner) - 0.2, 4.9, max(high, inner) + (0.2 if high > inner else 0.0), 10.7, 0.12)
    chamber = BARE.but(color=(0.60, 0.60, 0.60))
    right.cut(port, 0.25, 0.05).lay(port, chamber).text('9 mm', right.along(-1.6, 9.5), 8.6, 0.42, (0.2, 0.2, 0.2), 0.02, turn=90, worn=0.1)
    slope = faces.wall(-1, 0.55)
    slope.cut(rect(slope.low[0] - 0.1, 4.9, slope.high[0] + 0.1, 10.7), 0.25, 0.05).lay(rect(slope.low[0] - 0.1, 4.9, slope.high[0] + 0.1, 10.7), chamber)
    right.lift(rect(*sorted((right.along(-1.6, 8.0), right.along(-1.6, 8.5)))[:1], 0.6, sorted((right.along(-1.6, 8.0), right.along(-1.6, 8.5)))[1], 4.7, 0.1), 0.05, 0.04)
    left.text('IV-9 C', left.along(1.6, 8.9), 6.6, 0.74, (0.12, 0.12, 0.12), 0.03, turn=-90, worn=0.3)
    left.text('CAL. 9 mm   No. 09 0427', left.along(1.6, 7.8), 6.6, 0.30, (0.14, 0.14, 0.14), 0.02, turn=-90, worn=0.3)
    # Lines down the top against glare, broken by the plate a small sight is screwed to.
    for k in range(5):
        a = (top.low[0] + top.high[0]) / 2 - 0.52 + 0.26 * k
        top.cut(line([(a, -1.4), (a, 5.3)], 0.09), 0.05, 0.03).cut(line([(a, 13.8), (a, 16.8)], 0.09), 0.05, 0.03)
    plate = m.box((-0.98, 5.7, 11.2), (0.98, 13.3, 11.68), BLACKENED, 0.08, axis='y', corner=0.14, scale=1.7)
    face = plate.wall(0, 1)
    middle = (face.low[0] + face.high[0]) / 2
    face.ribs(rect(middle - 0.8, 7.6, middle + 0.8, 11.4), 0.8, 0.12, 90, 0.5)
    for y in (6.5, 12.5):
        face.screw(middle - 0.45, y, 0.20).screw(middle + 0.45, y, 0.20)
    # The slide's back, square to the eye when aiming: a plate in its groove, the pin's end, the hammer's slot.
    back = faces.low
    back.cut(rect(-1.18, 8.55, 1.18, 10.35, 0.18), 0.06, 0.04).ribs(rect(-1.05, 9.75, 1.05, 10.25, 0.1), 0.17, 0.03, 90)
    back.lay(disc(0.0, 9.25, 0.30), BARE).cut(ring(0.0, 9.25, 0.34, 0.09), 0.08, 0.03)
    back.cut(rect(-0.48, 6.7, 0.48, 8.4, 0.12), 0.3, 0.05).lay(rect(-0.48, 6.7, 0.48, 8.4, 0.12), HOLE)
    hammer = m.extrude(rounded([(-4.7, 6.4), (-4.7, 8.2), (-5.15, 9.0), (-5.75, 9.35), (-5.95, 9.0), (-5.55, 8.3), (-5.45, 6.6)], [0, 0.3, 0.5, 0.15, 0.15, 0.6, 0.1], 3), -0.36, 0.36, BLACKENED, 0.08, scale=2.4)
    for wall in hammer.walls:
        if wall.outward[0] < -0.3 and wall.high[0] > 0.5:
            wall.ribs(rect(-9, -0.3, 9, 0.3), 0.15, 0.04, 0)

    # The muzzle: the barrel's crown a little proud, the spring's guide under it.
    faces.high.lay(disc(0.0, axis_z, 0.98), HOLE).cut(disc(0.0, axis_z, 0.98), 0.2)
    m.lathe((0, 17.6, axis_z), AHEAD, [(0.0, 0.84), (1.48, 0.84), (1.60, 0.74), (1.60, 0.47), (0.4, 0.45), (0.4, 0.0)], 16, BARE.but(color=(0.50, 0.50, 0.50)), scale=1.4).runs[-1].lay(EVERYWHERE, HOLE)
    m.lathe((0, 18.6, 7.35), AHEAD, [(0.0, 0.40), (0.5, 0.40), (0.55, 0.34), (0.55, 0.0)], 10, BLACKENED)

    # The frame, and the lamp clamped under it.
    frame = rounded([(-5.7, 6.75), (-5.6, 6.2), (-4.2, 5.5), (-2.0, 4.9), (2.4, 4.5), (8.0, 5.0), (8.4, 5.3), (17.4, 5.3), (18.3, 6.0), (18.3, 6.75)], [0.1, 0.25, 0.8, 0.8, 0, 0.3, 0.3, 0.6, 0.3, 0], 3)
    body = m.extrude(frame, -1.46, 1.46, POLYMER, 0.12, shared=False, scale=1.2)
    for side in (body.high, body.low):
        side.pin(-1.2, 5.9, 0.22).pin(4.3, 5.7, 0.22).pin(6.8, 5.9, 0.2)
        side.ribs(rect(9.2, 5.5, 13.4, 6.3, 0.1), 0.4, 0.05, 90, 0.5)
    for side in (-1, 1):
        lever(m, -3.1, 6.25, side * 1.44, side, 1.5, 172)
        low, high = sorted((side * 1.44, side * 1.72))
        m.extrude(rounded([(0.4, 6.0), (4.0, 6.1), (4.1, 6.55), (0.4, 6.6), (-0.3, 6.3)], 0.12, 1), low, high, BLACKENED, 0.06, scale=1.2)
    m.box((-1.05, 8.9, 4.85), (1.05, 16.2, 5.35), BLACKENED, 0.05, axis='y', corner=0.1)
    lamp = m.extrude(rounded([(8.6, 4.95), (8.6, 3.2), (9.5, 2.3), (15.9, 2.3), (15.9, 4.95)], [0.2, 0.7, 0.7, 0.4, 0.2], 3), -1.42, 1.42, POLYMER, 0, edge=[(0.0, 0.42), (0.14, 0.12), (0.42, 0.0)], shared=False, scale=1.2)
    for side in (lamp.high, lamp.low):
        side.cut(line([(12.2, 2.4), (12.2, 4.9)], 0.10), 0.05).screw(14.1, 4.2, 0.24, 'slot')
    lamp.low.text('LAMP 600', 10.6, 3.6, 0.36, (0.60, 0.60, 0.58), 0.0, worn=0.4)
    lamp.high.text('LAMP 600', 10.6, 3.6, 0.36, (0.60, 0.60, 0.58), 0.0, flip=True, worn=0.4)
    bezel = m.lathe((0, 15.8, 3.62), AHEAD, [(0.0, 1.20), (0.25, 1.32), (1.55, 1.32), (1.70, 1.22), (1.70, 1.02), (1.45, 0.98), (1.45, 0.0)], 16, BLACKENED, scale=1.2)
    bezel.runs[0].ribs(rect(-9, 0.5, 9, 1.4), 0.5, 0.08, 0, 0.55)
    bezel.runs[-1].lay(EVERYWHERE, Stuff('plastic', (0.72, 0.74, 0.76), 0.0)).ink(ring(0, 0, 0.55, 0.12), (0.42, 0.44, 0.46), 0.8, 0.0).ink(disc(0, 0, 0.22), (0.92, 0.90, 0.70), 1.0, 0.0)
    for side in (-1, 1):
        m.box((min(side * 0.2, side * 1.3), 8.15, 3.35), (max(side * 0.2, side * 1.3), 8.75, 4.25), BLACKENED, 0.08, axis='x', corner=0.2)

    guard(m, [(8.5, 5.0), (8.35, 3.2), (7.5, 2.3), (4.4, 2.2), (3.2, 2.5), (2.2, 3.4)], POLYMER, width=1.2, thick=0.32)
    trigger(m, 4.9, 4.9, drop=2.3)
    faces = grip(m, POLYMER, top=(0.75, 6.2), low=(-2.35, -5.0), reach=(2.75, 2.45), wide=(1.44, 1.56), tang=1.6)
    # The magazine's foot, square to the grip.
    first = m.mark()
    m.box((-1.5, -2.55, -0.75), (1.5, 2.75, 0.0), BLACKENED, 0.12, axis='z', corner=0.5, scale=1.1)
    inside = m.mark()
    m.box((-0.95, -1.75, 0.0), (0.95, 1.85, 10.2), BLACKENED, 0.12, axis='z', corner=0.4, scale=0.8)
    feed(m, np.array([0.0, 0.05, 10.2]), -UP, 1.8, 0.95)
    m.only_apart(inside)
    m.place(first, turn_about('x', -18), (0, -2.45, -5.02))
    m.comes_off('Magazine', first)
    m.lathe((-1.40, 3.0, 3.7), (-1, 0, 0), [(0.0, 0.42), (0.2, 0.42), (0.26, 0.34), (0.26, 0.0)], 10, BLACKENED, mirror=False).runs[-1].ribs(disc(0, 0, 0.3), 0.15, 0.03, 90)

    # The sights: a notch with two dots, a post with one.
    foot, line_ = 11.2, 12.41
    notch = [(-1.08, foot), (1.08, foot), (1.08, foot + 0.5), (0.94, line_ + 0.02), (0.36, line_ + 0.02), (0.31, line_ - 0.52), (-0.31, line_ - 0.52), (-0.36, line_ + 0.02), (-0.94, line_ + 0.02), (-1.08, foot + 0.5)]
    rear = m.extrude(notch, -2.97, -1.7, BLACKENED, 0.05, axis='y', scale=3.0, shared=False)
    rear.low.ribs(rect(-1.0, foot, 1.0, line_ - 0.70), 0.11, 0.02, 90)
    for x in (-0.65, 0.65):
        rear.low.cut(disc(x, line_ - 0.28, 0.14), 0.03, 0.02).ink(disc(x, line_ - 0.28, 0.12), (0.86, 0.87, 0.82), 1.0, 0.1)
    m.extrude(rounded([(16.9, foot), (18.4, foot), (18.3, line_ - 0.1), (17.3, line_)], [0, 0, 0.1, 0.05], 2), -0.22, 0.22, BLACKENED, 0.03, scale=1.8)
    m.box((-0.13, 17.02, line_ - 0.40), (0.13, 17.24, line_ - 0.12), Stuff('plastic', (0.88, 0.89, 0.84), 0.0), 0.02, axis='y', scale=1.8)
    m.sockets.update({'Muzzle': (0.0, 19.2, axis_z), 'SightMount': (0.0, 9.5, 11.68), 'Grip': (0.0, 11.0, 2.3), 'Sight': (0.0, -2.55, line_)})
    return m


# ---------------------------------------------------------------------------------------------------------------------
# What the guns throw out, standing on its base's side of the origin along z, its middle at the origin.

def spent(name, length, base, body, neck, shoulder):
    """A spent brass case: rim, extractor's groove, body, and for a rifle's a shoulder down to a sooty neck."""
    m = Model(name)
    k = base / 0.48
    profile = [(0.0, 0.0), (0.0, base), (0.11 * k, base), (0.15 * k, base * 0.86), (0.25 * k, base * 0.86), (0.31 * k, base * 0.985)]
    profile += [(shoulder, body), (shoulder + 0.42, neck)] if shoulder else []
    profile += [(length, neck), (length, neck * 0.86), (length - 0.5, neck * 0.82), (length - 0.5, 0.0)]
    faces = m.lathe((0, 0, -length / 2), UP, profile, 10, BRASS, scale=1.6)
    faces.runs[0].cut(ring(0, 0, base * 0.42, 0.05), 0.04).cut(disc(0.02, 0.01, base * 0.13), 0.06).ink(disc(0, 0, base * 0.36), (0.70, 0.62, 0.48), 0.7)
    skin = max(faces.runs, key=lambda c: c.high[1])
    skin.shade(rect(-9, skin.high[1] - length * 0.22, 9, 99), 0.45, 0.4)
    faces.runs[-1].lay(EVERYWHERE, HOLE)
    return m


def case_rifle():
    return spent('SM_Case_Rifle', 4.5, 0.48, 0.45, 0.32, 3.0)


def case_pistol():
    return spent('SM_Case_Pistol', 1.95, 0.49, 0.48, 0.475, 0.0)


def case_shotgun():
    m = Model('SM_Case_Shotgun')
    shell(m, (0, 0, -3.1), UP, r=0.95, length=6.2)
    return m


CASES = (case_rifle, case_pistol, case_shotgun)
GUNS = {'rifle': rifle, 'pistol': pistol, 'smg': smg, 'shotgun': shotgun, 'dmr': dmr, 'sniper': sniper}
VIEWS = {
    'right': ((-150, 0, 14), 0.0),
    'quarter': ((-95, 95, 45), 0.0),
    'behind': ((-60, -120, 55), 0.0),
}


def pictures(folder, names):
    os.makedirs(folder, exist_ok=True)
    for name in names:
        m = GUNS[name]()
        low, high = m.bounds()
        print(name, m.triangles(), 'triangles', np.round(low, 1), np.round(high, 1), len(m.charts), 'charts', flush=True)
        sheet = Sheet(name, [m], 2048).bake(24)
        print('  %.1f pixels a cm' % sheet.density, flush=True)
        middle = (low + high) / 2
        reach = (high - low)[1] * 0.56
        for view, (eye, _) in VIEWS.items():
            eye = np.asarray(eye, float) * reach / 40 + middle
            distance = np.linalg.norm(eye - middle)
            render(sheet, m.name, eye, middle, 1400, 760, fov=2 * np.degrees(np.arctan(reach / distance)) * 1.02).save(os.path.join(folder, '%s_%s.png' % (name, view)))
        sight = np.array(m.sockets['Sight'])
        render(sheet, m.name, sight + [0, -25, 0], sight + [0, 60, 0], 1400, 760, fov=60).save(os.path.join(folder, '%s_aim.png' % name))


if __name__ == '__main__':
    if len(sys.argv) > 1:
        pictures(sys.argv[1], sys.argv[2:] or list(GUNS))
    else:
        save_grain()
        for title, names in (('Guns1', ('smg', 'shotgun')), ('Guns2', ('dmr', 'sniper')), ('Guns3', ('rifle', 'pistol'))):
            models = [GUNS[name]() for name in names] + ([case() for case in CASES] if title == 'Guns3' else [])
            for model in models:
                # Aiming, the player looks along the top from 25 cm behind the sights; nobody sees the underside.
                model.favours = ((UP, 1.5), (-AHEAD, 1.4), (-UP, 0.55), (AHEAD, 0.7))
            done = Sheet(title, models, 2048).bake(48)
            done.save()
            print('%s: %.1f pixels a cm; %s' % (title, done.density, ', '.join('%s %d' % (m.name, m.triangles()) for m in models)), flush=True)
