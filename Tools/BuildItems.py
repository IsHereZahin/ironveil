"""Models everything that lies on the ground to be picked up, of our own design: ammunition, healing, throwables, armour,
backpacks, the weapons' attachments and the supply box a fallen player leaves, and paints their sheets.

    python -E -P Tools/BuildItems.py [preview folder [item ...]]

Writes Local/Sources/Made/Items (see ItemModeller.py), which the IronveilItems commandlet imports. With a folder it only
draws pictures of the items there.

Centimetres. A thing's origin is the floor's middle under it, its length along x; vests and backpacks lie on their backs,
their tops toward +x. Attachments run along the barrel (+x forward): a sight stands on its foot at z = 0 with a socket
"Sight" in the middle of its window or eyepiece, the suppressor's origin is where the barrel enters it, a grip hangs from
its clamp. Levels of armour and backpacks differ in shape first, then in colour.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ItemModeller import (ALLOY, BARE, BLACK_CLOTH, BLACKENED, BRASS, CARD, COPPER, EVERYWHERE, HOLE, LENS, PAPER, POLYMER, RUBBER, WHITE_PLASTIC, Model, Sheet,  # noqa: E402
                          Stuff, both, cloth, disc, line, oval, paint, poly, rect, render, ring, rounded, turn_about, webbing)
from BuildWeapons import bent, shell, straight_mag  # noqa: E402

X, Y, Z = np.eye(3)
#: The calibres' colours, as the interface has them, a little dulled as paint and ink are.
CALIBRE = {'556': (0.37, 0.51, 0.29), '9': (0.80, 0.66, 0.25), '762': (0.77, 0.48, 0.24), '12': (0.68, 0.18, 0.15), '338': (0.34, 0.50, 0.76)}
STENCIL = (0.80, 0.78, 0.66)
INK = (0.13, 0.12, 0.11)
PALE = (0.92, 0.92, 0.90)
#: How lettering lies so that it reads from +y with the top away, and on what is worn, from in front of it.
ON_TOP = dict(turn=180, flip=True)
ON_CHEST = dict(turn=-90, flip=True)
CROSS = (0.10, 0.48, 0.30)


def cross(a, b, size):
    arm = size * 0.30
    return both(rect(a - size, b - arm, a + size, b + arm), rect(a - arm, b - size, a + arm, b + size))


def reads(side, faces):
    """Lettering on an end that is seen from the outline's back is turned over."""
    return dict(flip=True) if side is faces.low else {}


def cartridge(m, base, along, length, radius, sides=10, neck=0.72, tip=COPPER):
    """One round: rim, groove, case, shoulder and a jacketed bullet."""
    r, n = radius, radius * neck
    faces = m.lathe(base, along, [(0.0, 0.0), (0.0, r), (length * 0.015, r), (length * 0.03, r * 0.86), (length * 0.05, r * 0.99), (length * 0.56, r * 0.93), (length * 0.63, n), (length * 0.70, n)], sides, BRASS, crease=34)
    faces.runs[0].cut(ring(0, 0, r * 0.45, r * 0.12), 0.03, 0.03).ink(disc(0, 0, r * 0.38), (0.66, 0.58, 0.44), 0.8, 0.1)
    m.lathe(base, along, [(length * 0.70, n * 0.94), (length * 0.80, n * 0.90), (length * 0.91, n * 0.58), (length * 0.985, n * 0.20), (length, 0.0)], sides, tip, crease=60)


def bolt(m, x, y, z, along, r=0.38, stuff=BLACKENED):
    """A screw's head with its six-sided socket."""
    faces = m.lathe((x, y, z), along, [(0.0, r), (0.18, r), (0.25, r * 0.84), (0.25, 0.0)], 10, stuff, mirror=False, scale=1.2)
    hexagon = [(r * 0.5 * np.cos(np.radians(60 * k)), r * 0.5 * np.sin(np.radians(60 * k))) for k in range(6)]
    faces.runs[-1].cut(poly(hexagon), 0.1, 0.03).lay(poly(hexagon), HOLE)


# ---------------------------------------------------------------------------------------------------------------------
# Ammunition.

CAN = paint((0.268, 0.282, 0.200), under=(0.36, 0.27, 0.20))


def ammo_can(name, size, color, title, count, body):
    """A pressed steel can: a lid with a turned rim, a toggle latch, a folding handle, ribs in its sides."""
    m = Model(name)
    x, y, z = size[0] / 2, size[1] / 2, size[2]
    lid = z - 2.3
    m.box((-x + 0.35, -y + 0.35, 0.0), (x - 0.35, y - 0.35, lid + 0.1), body, 0.18, axis='z', corner=0.9)
    walls = m.extrude(rounded([(-x + 0.3, 0.5), (x - 0.3, 0.5), (x - 0.3, lid), (-x + 0.3, lid)], 0.6, 2), -y + 0.12, y - 0.12, body, 0.18, axis='y', shared=False)
    for side in (walls.high, walls.low):
        side.cut(rect(-x + 1.4, 1.5, x - 1.4, lid - 0.9, 0.7), 0.16, 0.18)
        side.ink(rect(-x + 2.0, lid - 2.9, x - 2.0, lid - 1.5, 0.05), color, 1.0, 0.5)
        side.text(title, 0.0, lid - 3.95, 1.3, STENCIL, worn=0.5, **reads(side, walls))
        side.text(count, 0.0, 2.25, 0.62, STENCIL, worn=0.5, **reads(side, walls))
    ends = m.extrude(rounded([(-y + 0.5, 0.6), (y - 0.5, 0.6), (y - 0.5, lid), (-y + 0.5, lid)], 0.5, 2), -x + 0.1, x - 0.1, body, 0.16, axis='x', shared=False)
    for end in (ends.high, ends.low):
        end.cut(rect(-y + 1.6, 1.6, y - 1.6, lid - 1.0, 0.6), 0.12, 0.2)
    # The lid, its rim turned down over the can.
    top = m.box((-x, -y, lid - 0.25), (x, y, z), body, 0.22, axis='z', corner=0.95, scale=1.1)
    top.high.lift(rect(-x + 1.6, -y + 1.5, x - 1.6, y - 1.5, 0.9), 0.14, 0.3).ink(rect(-x + 1.9, -y + 1.8, -x + 4.2, y - 1.8, 0.05), color, 1.0, 0.5)
    top.high.text(title, 1.2, 3.0, 1.2, STENCIL, worn=0.5, **ON_TOP)
    m.box((-x + 0.05, -y - 0.12, lid - 0.75), (x - 0.05, y + 0.12, lid - 0.2), body.but(color=body.color * 0.92), 0.1, axis='z', corner=0.95)
    # The handle, folded flat on the lid between its two brackets.
    for side in (-1, 1):
        m.box((side * 4.6 - 0.45, -1.75, z - 0.05), (side * 4.6 + 0.45, -0.25, z + 0.55), body, 0.1, axis='x')
    wire = BARE.but(color=(0.45, 0.45, 0.44))
    m.bar(bent([(-4.6, -1.0, z + 0.32), (-4.2, 0.2, z + 0.42), (-3.4, 1.2, z + 0.42), (3.4, 1.2, z + 0.42), (4.2, 0.2, z + 0.42), (4.6, -1.0, z + 0.32)], 1), 0.22, 6, wire)
    m.bar([(-2.6, 1.2, z + 0.42), (2.6, 1.2, z + 0.42)], 0.42, 8, body)
    # The latch at +x and the hinge at -x.
    latch = m.extrude(rounded([(-1.9, lid - 4.4), (1.9, lid - 4.4), (1.9, z - 0.9), (1.2, z - 0.4), (-1.2, z - 0.4), (-1.9, z - 0.9)], 0.3, 2), x + 0.02, x + 0.42, body, 0.1, axis='x', scale=1.3)
    latch.high.cut(rect(-1.3, lid - 3.8, 1.3, lid - 0.9, 0.3), 0.12, 0.1).lay(line([(-1.5, lid - 0.35), (1.5, lid - 0.35)], 0.35), BARE)
    m.lathe((x + 0.42, -1.75, lid - 0.35), Y, [(0.0, 0.0), (0.0, 0.26), (3.5, 0.26), (3.5, 0.0)], 8, BARE)
    m.lathe((-x - 0.12, -y + 1.4, lid - 0.5), Y, [(0.0, 0.0), (0.0, 0.34), (2 * y - 2.8, 0.34), (2 * y - 2.8, 0.0)], 8, BARE)
    return m


def ammo556():
    return ammo_can('SM_Item_Ammo556', (24.0, 13.0, 10.0), CALIBRE['556'], '5.56 mm', 'BALL   60 RDS', CAN)


def ammo762():
    m = ammo_can('SM_Item_Ammo762', (26.0, 14.0, 11.0), CALIBRE['762'], '7.62 mm', 'BALL   40 RDS', paint((0.345, 0.315, 0.245), under=(0.36, 0.27, 0.20)))
    # Told from the 5.56 mm can by shape: two steel straps round it and rounds lying before it.
    for side in (-1, 1):
        m.box((side * 9.6 - 0.55, -7.18, 0.3), (side * 9.6 + 0.55, 7.18, 11.14), BLACKENED, 0.08, axis='x', corner=0.9)
    first = m.mark()
    cartridge(m, (-6.0, 8.6, 0.62), (1.0, 0.16, 0.0), 7.1, 0.60, 10, 0.70)
    until = m.mark()
    m.repeat(first, turn_about('z', -13), (6.2, 1.3, 0), about=(-6.0, 8.6, 0.62), until=until)
    return m


def ammo9():
    """A printed card box, its lid thrown back, rows of rounds in a tray and three more on the ground."""
    m = Model('SM_Item_Ammo9mm')
    color = np.asarray(CALIBRE['9'])
    card = CARD.but(color=color * 0.98)
    faces = m.extrude([(-8, 0), (8, 0), (8, 5.0), (-8, 5.0)], -5.0, 5.0, card, 0.06, axis='y', shared=False)
    for side in (faces.high, faces.low):
        flip = reads(side, faces)
        side.ink(rect(-8.2, 0.0, 8.2, 1.5), INK, 1.0, 0.3).ink(rect(-8.2, 1.62, 8.2, 1.78), INK, 1.0, 0.3)
        side.text('9 mm', -4.0, 3.35, 1.75, INK, worn=0.2, **flip)
        side.text('PISTOL CARTRIDGES', 3.4, 3.8, 0.62, INK, worn=0.2, **flip).text('124 GR  FMJ', 3.4, 2.75, 0.62, INK, worn=0.2, **flip)
        side.text('50', 0.0, 0.78, 0.95, color, worn=0.2, **flip)
    ends = m.extrude([(-4.95, 0.05), (4.95, 0.05), (4.95, 4.95), (-4.95, 4.95)], -8.05, 8.05, card, 0.05, axis='x')
    ends.high.ink(rect(-6, 0, 6, 1.5), INK, 1.0, 0.3).ink(disc(0, 3.2, 1.05), INK, 1.0, 0.3).ink(disc(0, 3.2, 0.8), color, 1.0, 0.2)
    tray = m.box((-7.7, -4.7, 4.6), (7.7, 4.7, 5.6), Stuff('plastic', (0.17, 0.17, 0.18)), 0.06, axis='z', caps=(False, True))
    for i in range(10):
        for j in range(5):
            at = (-6.75 + 1.5 * i, -3.5 + 1.75 * j)
            tray.high.cut(disc(*at, 0.66), 0.10, 0.08).shade(disc(*at, 0.78), 0.45, 0.12)
    first = m.mark()
    head = m.lathe((-6.75, -3.5, 5.3), Z, [(0.0, 0.53), (0.62, 0.53), (0.70, 0.47), (0.70, 0.0)], 7, BRASS, scale=1.5)
    head.runs[-1].cut(ring(0, 0, 0.25, 0.07), 0.03, 0.03).ink(disc(0, 0, 0.21), (0.70, 0.64, 0.52), 0.8, 0.1)
    until = m.mark()
    gone = {(7, 4), (8, 4), (9, 4), (9, 3), (8, 3)}
    for i in range(10):
        for j in range(5):
            if (i, j) != (0, 0) and (i, j) not in gone:
                m.repeat(first, shift=(1.5 * i, 1.75 * j, 0), until=until)
    mark = m.mark()
    lid = m.extrude(rounded([(-8, 0), (8, 0), (8, 7.4), (-8, 7.4)], [0, 0, 0.5, 0.5], 2), -0.09, 0.09, card, 0.02, axis='y', shared=False)
    lid.high.lay(EVERYWHERE, CARD.but(color=(0.66, 0.60, 0.50)))
    lid.low.text('9 mm', 0, 3.8, 2.6, INK, flip=True, worn=0.2)
    m.place(mark, turn_about('x', 24), (0, -5.05, 4.95))
    first = m.mark()
    cartridge(m, (3.4, 6.6, 0.55), (0.92, 0.38, 0.0), 2.95, 0.53, 10, 0.92)
    until = m.mark()
    m.repeat(first, turn_about('z', 58), (-5.6, 1.0, 0), about=(3.4, 6.6, 0.55), until=until)
    m.repeat(first, turn_about('z', 205), (1.8, 2.2, 0), about=(3.4, 6.6, 0.55), until=until)
    return m


def ammo12():
    """An open red carton of shells, brass up, and two on the ground."""
    m = Model('SM_Item_Ammo12G')
    color = np.asarray(CALIBRE['12'])
    card = CARD.but(color=color * 0.92)
    pale = (0.86, 0.82, 0.72)
    faces = m.extrude([(-9, 0), (9, 0), (9, 6.2), (-9, 6.2)], -5.5, 5.5, card, 0.06, axis='y', shared=False)
    for side in (faces.high, faces.low):
        flip = reads(side, faces)
        side.ink(rect(-9.2, 0.55, 9.2, 0.95), pale, 1.0, 0.3).ink(rect(-9.2, 5.35, 9.2, 5.55), pale, 1.0, 0.3)
        side.text('12 GAUGE', -0.4, 3.75, 1.9, pale, worn=0.25, **flip).text('00 BUCK   9 PELLET   25 SHELLS', -0.4, 1.9, 0.68, pale, worn=0.25, **flip)
    ends = m.extrude([(-5.45, 0.05), (5.45, 0.05), (5.45, 6.15), (-5.45, 6.15)], -9.05, 9.05, card, 0.05, axis='x', shared=False)
    for end in (ends.high, ends.low):
        end.text('12', 0, 3.4, 2.6, pale, worn=0.25, flip=end is ends.high).ink(rect(-6, 0.55, 6, 0.95), pale, 1.0, 0.3)
    m.box((-8.8, -5.3, 5.6), (8.8, 5.3, 6.24), CARD.but(color=(0.17, 0.12, 0.09)), 0.02, axis='z', caps=(False, True))
    first = m.mark()
    head = m.lathe((-7.3, -4.0, 5.9), Z, [(0.0, 1.03), (1.25, 1.03), (1.29, 1.12), (1.45, 1.12), (1.45, 0.0)], 10, BRASS, scale=1.2)
    head.runs[-1].cut(ring(0, 0, 0.42, 0.08), 0.05, 0.04).ink(disc(0, 0, 0.36), (0.68, 0.62, 0.50), 0.8, 0.1)
    until = m.mark()
    for i in range(7):
        for j in range(4):
            if (i, j) != (0, 0) and (i, j) not in {(5, 3), (6, 3), (6, 2)}:
                m.repeat(first, shift=(2.43 * i, 2.66 * j, 0), until=until)
    flap = m.mark()
    m.extrude(rounded([(-9, 0), (9, 0), (9, 6.4), (-9, 6.4)], [0, 0, 0.5, 0.5], 2), -0.09, 0.09, card, 0.02, axis='y', shared=False).high.lay(EVERYWHERE, CARD.but(color=(0.62, 0.55, 0.45)))
    m.place(flap, turn_about('x', 42), (0, -5.5, 6.15))
    first = m.mark()
    shell(m, (-6.0, 7.6, 1.12), (0.96, 0.28, 0.0), r=1.02, length=6.6)
    until = m.mark()
    m.repeat(first, turn_about('z', 38), (7.2, 0.6, 0), about=(-6.0, 7.6, 1.12), until=until)
    return m


def ammo338():
    """A black hinged plastic case with a printed label, three long rounds before it."""
    m = Model('SM_Item_Ammo338')
    color = CALIBRE['338']
    case = Stuff('plastic', (0.175, 0.178, 0.188))
    low = m.extrude(rounded([(-7, 0), (7, 0), (7, 5.6), (-7, 5.6)], 0.5, 2), -4.5, 4.5, case, 0.25, axis='y', shared=False)
    for side in (low.high, low.low):
        flip = reads(side, low)
        side.cut(rect(-6.2, 0.7, 6.2, 4.6, 0.4), 0.10, 0.12).ink(rect(-5.9, 1.0, 5.9, 4.3, 0.2), color, 1.0, 0.3)
        side.text('.338', -1.9, 3.0, 1.75, PALE, worn=0.2, **flip).text('MAGNUM', 3.4, 3.35, 0.66, PALE, worn=0.2, **flip)
        side.text('250 GR   20 RDS', 0.0, 1.5, 0.52, PALE, worn=0.2, **flip)
    lid = m.box((-7.12, -4.62, 5.65), (7.12, 4.62, 7.5), case, 0.28, axis='z', corner=0.6, scale=1.1)
    lid.high.cut(rect(-6.0, -3.6, 6.0, 3.6, 0.4), 0.09, 0.12).ribs(rect(-5.8, -3.4, -2.6, 3.4, 0.2), 0.62, 0.09, 0, 0.55)
    lid.high.ink(rect(-2.0, -2.9, 5.6, 2.9, 0.2), color, 1.0, 0.3).text('.338 MAG', 1.8, 0.0, 1.45, PALE, worn=0.2, **ON_TOP)
    m.box((-1.6, 4.45, 4.4), (1.6, 5.0, 6.7), case, 0.15, axis='x', corner=0.25)
    m.lathe((-5.6, -4.75, 5.6), X, [(0.0, 0.0), (0.0, 0.36), (11.2, 0.36), (11.2, 0.0)], 8, case)
    first = m.mark()
    cartridge(m, (-6.4, 6.6, 0.76), (1.0, 0.10, 0.0), 9.4, 0.75, 12, 0.62)
    until = m.mark()
    m.repeat(first, turn_about('z', -4), (0.9, 1.75, 0), about=(-6.4, 6.6, 0.76), until=until)
    m.repeat(first, turn_about('z', 9), (-0.4, 3.6, 0), about=(-6.4, 6.6, 0.76), until=until)
    return m


# ---------------------------------------------------------------------------------------------------------------------
# Healing.

GAUZE = Stuff('cloth', (0.80, 0.78, 0.71), 0.2, weave=0.17)


def bandage():
    """A rolled field dressing, its end unrolled, in a paper band with the green cross."""
    m = Model('SM_Item_Bandage')
    roll = m.lathe((0, -4.5, 3.6), Y, [(0.12, 0.0), (0.12, 3.2), (0.0, 3.4), (0.15, 3.58), (8.85, 3.58), (9.0, 3.4), (8.88, 3.2), (8.88, 0.0)], 22, GAUZE, mirror=False)
    for run in roll.runs:
        if run.low[0] < 0:
            # The turns of the roll, seen from its ends.
            for k in range(8):
                run.cut(ring(0.12 * (k % 2), 0, 0.5 + 0.38 * k, 0.13), 0.09, 0.08)
        else:
            for b in (0.4, run.high[1] - 0.4):
                run.stitch([(0, b), (run.high[0], b)], (0.70, 0.68, 0.60), 0.5, 0.06)
    path = np.array([(1.0, 0, 0.25), (3.4, 0, 0.10), (5.6, 0, 0.16), (7.6, 0, 0.55), (9.2, 0, 0.40), (10.6, 0, 0.06)])
    tail = m.strap(path, 8.8, 0.22, GAUZE, up=(0, 0, 1))
    for a in (-4.0, 4.0):
        tail.skin.stitch([(tail.skin.low[0] + 4.4 + a * 0 + 4.4 + a, 0), (tail.skin.low[0] + 8.8 + a, 9.5)], (0.70, 0.68, 0.60), 0.5, 0.06)
    band = m.lathe((0, -2.1, 3.6), Y, [(0.0, 3.60), (0.0, 3.70), (4.2, 3.70), (4.2, 3.60)], 22, PAPER, mirror=False)
    skin = max(band.runs, key=lambda c: c.high[1])
    long = skin.high[0]
    skin.ink(rect(-1, 0.25, long + 1, 0.50), CROSS).ink(rect(-1, 3.70, long + 1, 3.95), CROSS)
    for share in (0.03, 0.28, 0.53, 0.78):
        skin.ink(cross(long * share, 2.1, 1.05), CROSS, 1.0, 0.15)
    m.box((8.2, -2.2, 0.66), (9.1, -0.4, 0.86), BARE, 0.05, axis='z', corner=0.15)
    return m


def first_aid():
    """A hard white case: two latches, a carrying handle, ribs, the green cross on its lid."""
    m = Model('SM_Item_FirstAid')
    white = WHITE_PLASTIC
    low = m.extrude(rounded([(-12, 0), (12, 0), (12, 4.55), (-12, 4.55)], [0.9, 0.9, 0, 0], 3), -8, 8, white, 0, axis='y', edge=[(0.0, 0.7), (0.2, 0.2), (0.7, 0.0)], shared=False)
    up = m.extrude(rounded([(-12, 4.75), (12, 4.75), (12, 9.0), (-12, 9.0)], [0, 0, 1.2, 1.2], 4), -8, 8, white, 0, axis='y', edge=[(0.0, 1.0), (0.3, 0.3), (1.0, 0.0)], shared=False)
    m.box((-11.7, -7.7, 4.3), (11.7, 7.7, 5.0), Stuff('rubber', (0.16, 0.16, 0.16), 0.3), 0.04, axis='z', corner=0.8, caps=(False, False))
    for side in (low.high, low.low):
        side.cut(line([(-11.4, 4.2), (11.4, 4.2)], 0.12), 0.05)
        for x in (-10.4, 10.4):
            side.ribs(rect(x - 0.9, 0.8, x + 0.9, 3.8, 0.2), 0.6, 0.12, 90, 0.5)
    top = up.wall(0, 1)
    mid = top.along(0, 9.0)
    top.cut(rect(mid - 9.4, -5.8, mid + 9.4, 5.8, 0.8), 0.12, 0.2).ink(disc(mid, 0, 4.3), CROSS, 1.0, 0.08).ink(cross(mid, 0, 2.9), (0.92, 0.93, 0.90), 1.0, 0.1)
    for a in (mid - 7.4, mid + 7.4):
        top.ribs(rect(a - 1.4, -5.0, a + 1.4, 5.0, 0.3), 0.8, 0.10, 0, 0.5)
    for side in (up.low, up.high):
        side.text('FIRST AID', 0, 6.7, 1.4, CROSS, worn=0.2, **reads(side, up))
    grey = Stuff('plastic', (0.30, 0.32, 0.33))
    for x in (-7.2, 7.2):
        latch = m.extrude(rounded([(x - 1.3, 2.7), (x + 1.3, 2.7), (x + 1.3, 6.2), (x - 1.3, 6.2)], 0.35, 2), 7.9, 8.6, grey, 0.14, axis='y', caps=(False, True), scale=1.2)
        latch.high.cut(rect(x - 0.9, 3.1, x + 0.9, 4.1, 0.25), 0.12, 0.08)
        m.box((x - 2.0, -8.5, 4.1), (x + 2.0, -7.9, 5.2), grey, 0.12, axis='x', corner=0.25)
    m.bar(bent([(-3.6, 8.0, 3.9), (-3.6, 9.2, 3.8), (-2.8, 9.7, 3.7), (2.8, 9.7, 3.7), (3.6, 9.2, 3.8), (3.6, 8.0, 3.9)], 1), 0.48, 8, grey)
    return m


def pouch(m, x0, x1, y0, y1, z, thick, stuff, flap=0.42, trim=None, tabs=(0.0,), edge=0.9, puff=0.4, low=None, rows=2, steps=1, columns=2):
    """A pocket with a flap over its top (+x) third, sewn round, and buckled webbing tabs down it, `tabs` from its middle."""
    half, middle = (y1 - y0) / 2, (y0 + y1) / 2
    ground = (lambda x, y: np.full(np.shape(x), float(z))) if low is None else (lambda x, y: low(x, y) + z)
    body = m.cushion((x0, x1), half, thick, stuff, low=ground, rows=rows, columns=columns, edge=edge, steps=steps, puff=puff, middle=middle)
    sew = np.clip(np.asarray(stuff.color) * 1.6 + 0.05, 0, 1)
    a0, a1, b0, b1 = body.front.low[0], body.front.high[0], body.front.low[1], body.front.high[1]
    for b in (b0 + thick + 0.1, b1 - thick - 0.1):
        body.front.stitch([(a0 + thick + 0.2, b), (a1 - 0.5, b)], sew)
    if flap:
        start = x1 - (x1 - x0) * flap
        lid = m.cushion((start, x1 + 0.35), half + 0.28, thick + 0.55, trim or stuff, low=ground, rows=1, columns=columns, edge=edge * 0.9, steps=steps, puff=puff, middle=middle)
        f = lid.front
        f.stitch([(f.low[0] + thick + 1.0, f.low[1] + 0.4), (f.low[0] + thick + 1.0, f.high[1] - 0.4)], sew)
        f.shade(rect(f.low[0] - 1, f.low[1], f.low[0] + thick * 0.8, f.high[1]), 0.35, 0.8)
        def top(x, y, ends, high):
            # The swelling cloth's height there, as Model.cushion has it.
            along, across = 1 - (2 * (x - ends[0]) / (ends[1] - ends[0]) - 1) ** 2, 1 - (y / half) ** 2
            return float(ground(np.array(x), np.array(middle + y))) + high + puff * max(along, 0) * across
        for y in tabs:
            spots = [(x, top(x, y, (x0, x1), thick)) for x in np.linspace(start - (x1 - x0) * 0.22, start - 0.1, 3)]
            spots += [(x, top(x, y, (start, x1 + 0.35), thick + 0.55)) for x in np.linspace(start + 0.3, x1 - edge, 4)]
            m.strap([(x, middle + y, high + 0.06) for x, high in spots], 1.7, 0.2, webbing((0.17, 0.17, 0.17)))
            clasp(m, start + 0.3, middle + y, spots[3][1] + 0.1, 2.4, 2.3)
    return body


def clasp(m, x, y, z, length, width):
    """A side-release buckle lying on a strap that runs along x."""
    faces = m.box((x - length / 2, y - width / 2, z - 0.35), (x + length / 2, y + width / 2, z + 0.42), POLYMER, 0.17, axis='z', corner=0.42, turns=1, caps=(False, True), scale=1.5)
    split = x + length * 0.10
    faces.high.cut(line([(split, y - width), (split, y + width)], 0.15), 0.14, 0.05).cut(rect(x - length * 0.40, y - width * 0.28, x - length * 0.20, y + width * 0.28, 0.1), 0.14, 0.05)
    faces.high.cut(rect(split + 0.15, y - width * 0.5, split + 0.55, y - width * 0.30), 0.10, 0.05).cut(rect(split + 0.15, y + width * 0.30, split + 0.55, y + width * 0.5), 0.10, 0.05)


def clasp_across(m, x, y, z, length, width):
    """The same on a strap that runs along y."""
    first = m.mark()
    clasp(m, 0, 0, 0, length, width)
    m.place(first, turn_about('z', 90), (x, y, z))


RED = cloth((0.52, 0.115, 0.10))


def medkit():
    """A trauma bag: a zipped red body, a front pocket with the green cross, pale straps and two handles."""
    m = Model('SM_Item_Medkit')
    body = m.cushion((-17, 17), 10, 14.6, RED, rows=4, columns=4, edge=2.6, steps=3, puff=0.9, back=BLACK_CLOTH)
    f = body.front
    black, pale = webbing((0.13, 0.13, 0.135)), webbing((0.62, 0.60, 0.54))
    sew = (0.75, 0.35, 0.30)
    side = f.high[1]
    for b in (side - 10.4, -side + 10.4):
        zipper(f, [(f.low[0], b), (f.high[0], b)])
        f.stitch([(f.low[0], b - 0.9), (f.high[0], b - 0.9)], sew).stitch([(f.low[0], b + 0.9), (f.high[0], b + 0.9)], sew)
    for a in (f.low[0] + 5.0, f.high[0] - 5.0):
        f.stitch([(a, -side), (a, side)], sew)
    for x in (-11.0, 11.0):
        path = bent([(x, 10.25, 0.4), (x, 10.35, 13.6), (x, 8.6, 15.15), (x, 0, 15.9), (x, -8.6, 15.15), (x, -10.35, 13.6), (x, -10.25, 0.4)], 1)
        m.strap(path, 2.6, 0.24, pale, up=(path - [x, 0, 7.0]) * [0, 1, 1])
        clasp_across(m, x, -1.6, 16.1, 3.4, 3.4)
    first = m.mark()
    front = m.cushion((-7.6, 7.6), 4.4, 2.2, RED, rows=2, columns=2, edge=1.1, steps=2, puff=0.5)
    zipper(front.front, [(-20, 2.4), (20, 2.4)])
    front.front.ink(rect(-3.0, -3.8, 3.0, 1.0, 0.3), (0.86, 0.87, 0.83), 1.0, 0.1).ink(cross(0.0, -1.4, 1.75), CROSS, 1.0, 0.1)
    m.place(first, np.array([[1, 0, 0], [0, 0, 1], [0, 1, 0]], float), (0, 9.7, 6.2))
    badge = m.box((-4.4, -4.2, 15.4), (4.4, 4.2, 15.95), BLACK_CLOTH, 0.12, axis='z', corner=0.7, caps=(False, True), scale=1.2)
    badge.high.ink(rect(-3.8, -3.6, 3.8, 3.6, 0.4), (0.86, 0.87, 0.83), 1.0, 0.1).ink(cross(0, 0, 2.8), CROSS, 1.0, 0.1)
    badge.high.stitch([(-4.1, -3.9), (4.1, -3.9), (4.1, 3.9), (-4.1, 3.9), (-4.1, -3.9)], (0.6, 0.6, 0.58))
    for y in (-6.4, 6.4):
        m.strap(bent([(-8.4, y, 15.0), (-6.0, y, 16.1), (-4.4, y * 0.90, 17.6), (4.4, y * 0.90, 17.6), (6.0, y, 16.1), (8.4, y, 15.0)], 1), 1.9, 0.28, black)
    return m


def energy_drink():
    """A slim can, cold: a rolled rim, a ring pull, a bolt across its band."""
    m = Model('SM_Item_EnergyDrink')
    teal, orange, white = (0.045, 0.36, 0.35), (0.90, 0.44, 0.10), (0.95, 0.94, 0.88)
    tin = BARE.but(color=(0.74, 0.75, 0.76))
    faces = m.lathe((0, 0, 0), Z, [(0.35, 0.0), (0.35, 2.2), (0.0, 2.45), (0.0, 2.62), (0.75, 3.28), (0.95, 3.30), (10.6, 3.30), (10.85, 3.26), (11.75, 2.72), (11.90, 2.70), (12.05, 2.82), (12.2, 2.76), (12.15, 2.60), (11.75, 2.52), (11.75, 0.0)], 28, tin, crease=40, mirror=False)
    skin = max(faces.runs, key=lambda c: c.high[1])
    skin.stuff = Stuff('plastic', teal, 0.25)
    long, tall = skin.high[0], skin.high[1]
    base = tall - 1.4 - 9.9
    for half in (0.0, 0.5):
        a = long * (half + 0.28)
        skin.ink(poly([(a - 5.2, base + 1.2), (a + 5.2, base + 4.2), (a + 5.2, base + 6.4), (a - 5.2, base + 3.4)]), orange, 1.0, 0.05)
        flash_ = [(a + 0.5, base + 9.4), (a - 1.9, base + 5.2), (a - 0.3, base + 5.2), (a - 0.9, base + 1.6), (a + 1.9, base + 6.2), (a + 0.3, base + 6.2), (a + 1.5, base + 9.4)]
        skin.ink(poly(flash_), white, 1.0, 0.05)
        skin.text('ENERGY', a + 3.6, base + 4.9, 1.15, white, turn=90, worn=0.05).text('330 ml', a - 3.5, base + 4.9, 0.6, white, turn=90, worn=0.05)
    skin.lay(rect(-1, -1, long + 1, base - 0.1), tin).lay(rect(-1, base + 10.0, long + 1, tall + 1), tin)
    # Drops of cold on it.
    random = np.random.default_rng(4)
    for a, b, r in zip(random.random(70) * long, base + random.random(70) * 9.6, 0.06 + 0.13 * random.random(70) ** 2):
        skin.lift(disc(a, b, r), 0.06, r)
    faces.runs[-1].cut(ring(0, 0, 2.0, 0.16), 0.08, 0.08).cut(ring(0.75, 0, 1.05, 0.10), 0.05, 0.05)
    tab = m.extrude(rounded([(-1.7, -0.75), (0.5, -0.65), (0.5, 0.65), (-1.7, 0.75)], 0.35, 3), 11.86, 12.02, tin, 0.05, axis='z', holes=[rounded([(-1.35, -0.42), (-0.65, -0.42), (-0.65, 0.42), (-1.35, 0.42)], 0.2, 2)])
    tab.high.lift(disc(0.05, 0, 0.3), 0.06, 0.1)
    return m


# ---------------------------------------------------------------------------------------------------------------------
# Throwables, standing on the floor.

def fuze(m, z, reach, drop, body=BLACKENED, collar=1.15):
    """A fuze from z up: its head, the spoon curved down along the body `reach` from the middle, a split pin and its ring."""
    m.lathe((0, 0, z), Z, [(-0.2, collar), (0.5, collar), (0.6, collar * 0.86), (1.5, collar * 0.86), (1.62, collar * 0.70), (1.62, 0.0)], 12, body, scale=1.3)
    m.box((-1.05, -0.62, z + 0.9), (0.95, 0.62, z + 2.15), body, 0.14, axis='y', corner=0.3, scale=1.3)
    path = bent([(-0.9, 0, z + 2.2), (0.9, 0, z + 2.45), (reach * 0.72, 0, z + 1.9), (reach + 0.28, 0, z - 0.4), (reach + 0.30, 0, z - drop * 0.6), (reach + 0.05, 0, z - drop)], 2)
    ahead = np.gradient(path, axis=0)
    out = np.stack([-ahead[:, 2], np.zeros(len(path)), ahead[:, 0]], 1)
    out *= np.where(out @ [0.5, 0, 0.8] < 0, -1, 1)[:, None]
    spoon = m.strap(path, 1.25, 0.16, BARE.but(color=(0.50, 0.51, 0.50)), up=out, scale=1.2)
    long = spoon.skin.high[1]
    for a in (-1.0, 1.0):
        spoon.skin.cut(line([(a, long * 0.25), (a, long * 0.9)], 0.16), 0.05, 0.08)
    # The pin through the head, its ring hanging at +y.
    m.bar([(0.1, -1.0, z + 1.55), (0.1, 1.25, z + 1.55)], 0.11, 6, BARE)
    t = np.linspace(0, 2 * np.pi, 17)[:-1]
    m.bar(np.stack([0.1 + 1.12 * np.sin(t), 1.30 + 0.25 * np.cos(t), z + 0.50 + 1.12 * np.cos(t)], 1), 0.12, 6, BARE, closed=True)


def frag():
    """A cast body in deep-cut squares, its lever and pin upright."""
    m = Model('SM_Item_Frag')
    m.fineness = 1.3
    cast = paint((0.232, 0.248, 0.170), 0.55, under=(0.22, 0.22, 0.21))
    rows = 6
    points = [(0.0, 0.0), (0.0, 1.55), (0.3, 1.8)]
    for k in range(rows):
        for share, sink in ((0.10, 0.0), (0.82, 0.0), (0.88, 0.28), (1.04, 0.28)):
            z = 0.45 + 6.3 * (k + share) / rows
            points.append((z, 3.28 * max(1 - abs((z - 3.35) / 3.75) ** 2.4, 0.05) ** 0.5 - sink))
    points += [(6.95, 1.35), (7.2, 1.3)]
    faces = m.lathe((0, 0, 0), Z, points, 24, cast, crease=35, mirror=False)
    # The upright cuts between the squares, all on one long skin or on a skin for each row.
    for run in faces.runs:
        if run.low[0] < 0 or run.high[1] < 0.4:
            # Down in the level cuts it is dark, or they read as hoops round it.
            run.lay(lambda a, b: np.full(a.shape, -1.0), paint((0.085, 0.090, 0.070), 0.0))
        else:
            for k in range(12):
                a = run.high[0] * (k + 0.5) / 12
                run.cut(line([(a, -1), (a, run.high[1] + 1)], 0.36), 0.22, 0.16).shade(line([(a, -1), (a, run.high[1] + 1)], 0.3), 0.45, 0.2)
    m.lathe((0, 0, 0), Z, [(6.72, 1.48), (7.12, 1.48)], 16, paint((0.80, 0.66, 0.24)))
    fuze(m, 7.2, 3.15, 5.4)
    return m


def canister(name, radius, height, body, bands, title, ports=()):
    """A can with rolled rims and a stencilled name under the same fuze."""
    m = Model(name)
    m.fineness = 1.2
    r = radius
    faces = m.lathe((0, 0, 0), Z, [(0.25, 0.0), (0.25, r * 0.80), (0.0, r * 0.88), (0.0, r * 0.95), (0.18, r * 1.02), (0.55, r * 1.02), (0.70, r), (height - 0.75, r), (height - 0.60, r * 1.02), (height - 0.25, r * 1.02), (height - 0.05, r * 0.95), (height - 0.05, r * 0.86), (height + 0.15, r * 0.55), (height + 0.35, 1.25), (height + 0.5, 1.15), (height + 0.5, 0.0)], 24, body, crease=40, mirror=False)
    skin = max(faces.runs, key=lambda c: c.high[1])
    base = (skin.high[1] - (height - 1.4)) / 2
    for low, high, color in bands:
        skin.ink(rect(-1, base + low, skin.high[0] + 1, base + high), color, 1.0, 0.45)
    for half in (0.0, 0.5):
        a = skin.high[0] * (half + 0.33)
        skin.text(title, a, base + height * 0.47, 1.35, STENCIL, turn=90, worn=0.4).text('IV  M4', a + 2.1, base + height * 0.47, 0.55, STENCIL, turn=90, worn=0.4)
    for b, count, size in ports:
        for k in range(count):
            a = skin.high[0] * (k + 0.5) / count
            skin.cut(disc(a, base + b, size), 0.4, 0.06).lay(disc(a, base + b, size * 0.94), HOLE)
    fuze(m, height + 0.45, r + 0.05, height * 0.62)
    return m


def smoke():
    return canister('SM_Item_Smoke', 3.1, 11.6, paint((0.300, 0.325, 0.300), under=(0.42, 0.42, 0.40)), ((0.6, 2.0, (0.80, 0.80, 0.76)), (2.3, 2.6, (0.80, 0.80, 0.76))), 'SMOKE')


def flash():
    """A steel cage round a bright charge, six-sided collars to keep it from rolling."""
    m = canister('SM_Item_Flash', 2.75, 11.2, Stuff('steel', (0.235, 0.24, 0.25)), ((4.9, 5.25, (0.36, 0.52, 0.78)),), 'FLASH', ports=((1.7, 9, 0.52), (3.4, 9, 0.52), (6.7, 9, 0.52), (8.4, 9, 0.52)))
    first = m.mark()
    hexagon = [(3.2 * np.cos(np.radians(60 * k)), 3.2 * np.sin(np.radians(60 * k))) for k in range(6)]
    m.extrude(rounded(hexagon, 0.4, 2), 0.05, 1.0, BLACKENED, 0.14, axis='z')
    m.repeat(first, shift=(0, 0, 10.0))
    return m


def incendiary():
    return canister('SM_Item_Incendiary', 3.2, 12.4, paint((0.475, 0.135, 0.105), under=(0.30, 0.28, 0.27)), ((0.6, 1.9, (0.14, 0.13, 0.13)), (9.0, 9.4, (0.86, 0.62, 0.18)), (9.7, 10.1, (0.86, 0.62, 0.18))), 'INCENDIARY')


# ---------------------------------------------------------------------------------------------------------------------
# Helmets, front toward +x, standing on their rims.

def strap_on(m, place, spots, width, thick, stuff, out=0.05, **more):
    """Webbing laid over a shell through (angle in degrees, share of the way down) spots."""
    spots = np.asarray(spots, float)
    t = np.linspace(0, len(spots) - 1, max(len(spots) * 2 - 1, 6))
    angle = np.interp(t, np.arange(len(spots)), spots[:, 0])
    down = np.interp(t, np.arange(len(spots)), spots[:, 1])
    path = place(np.radians(angle), down, out)
    return m.strap(path, width, thick, stuff, up=place(np.radians(angle), down, out + 1.0) - path, **more)


def plate_on(m, place, angles, downs, out, thick, stuff, across=5, rows=2, bevel=0.15, scale=1.0, taper=None):
    """
    A plate that follows the shell between two angles (degrees) and two shares of the way down, its rim cut back. Its
    chart: a along it from its middle toward greater angles, b up.
    """
    middle = np.radians(np.mean(angles))
    a = (np.radians(np.linspace(angles[0], angles[1], across + 1)) - middle)[None] * np.linspace(*(taper or (1.0, 1.0)), rows + 1)[:, None] + middle
    down = np.broadcast_to(np.linspace(downs[0], downs[1], rows + 1)[:, None], a.shape)
    foot, top = place(a, down, out - 0.1), place(a, down, out + thick)
    inner = top.copy()
    rim = np.zeros(a.shape, bool)
    rim[[0, -1]] = rim[:, [0, -1]] = True
    away = top.mean((0, 1)) - top
    inner[rim] += (away / np.maximum(np.linalg.norm(away, axis=-1, keepdims=True), 1e-9) * bevel)[rim]
    top[rim] -= ((place(a, down, out + thick) - foot) * min(bevel / max(thick, 1e-6), 0.5) * 0.7)[rim]
    u = np.concatenate([np.zeros((rows + 1, 1)), np.cumsum(np.linalg.norm(np.diff(inner, axis=1), axis=2), 1)], 1)
    u = u - u[:, -1:] / 2
    v = np.concatenate([np.zeros((1, across + 1)), np.cumsum(np.linalg.norm(np.diff(inner, axis=0), axis=2), 0)])
    v = v[-1:] / 2 - v
    uv = np.stack([u, v], -1)
    room = thick + bevel + 0.05
    chart = m.chart(uv.min((0, 1)) - room, uv.max((0, 1)) + room, stuff, scale)
    group = m._group()

    def skin(p, t, towards):
        quad = np.stack([p[:-1, :-1], p[1:, :-1], p[1:, 1:], p[:-1, 1:]], 2)
        quad_uv = np.stack([t[:-1, :-1], t[1:, :-1], t[1:, 1:], t[:-1, 1:]], 2)
        for order in ([0, 1, 2], [0, 2, 3]):
            m._put(quad[:, :, order].reshape(-1, 3, 3), quad_uv[:, :, order].reshape(-1, 3, 2), chart, 50, group, towards)
    skin(inner, uv, (inner - foot).mean((0, 1)))
    centre = (foot.mean((0, 1)) + top.mean((0, 1))) / 2
    for index, reach in (((0, slice(None)), (0, 1)), ((-1, slice(None)), (0, -1)), ((slice(None), 0), (-1, 0)), ((slice(None), -1), (1, 0))):
        reach = np.array(reach, float)
        p = np.stack([foot[index], top[index], inner[index]])
        t = np.stack([uv[index] + reach * (thick + bevel), uv[index] + reach * bevel, uv[index]])
        skin(p, t, p[:2].mean((0, 1)) - centre)
    return chart


def helmet1():
    """Level 1: a plain pressed steel shell with a brim, a cloth band and a leather chin strap over it."""
    m = Model('SM_Item_Helmet1')
    steel = paint((0.270, 0.285, 0.195), 1.2, under=(0.30, 0.25, 0.20))

    def rim(angle):
        a = np.radians(angle)
        return 1.9 + 1.7 * np.cos(a) + 0.5 * np.cos(2 * a)
    faces = m.dome((12.6, 10.6, 12.2), rim, steel, centre=(0, 0, 4.4), rows=8, sides=28, flare=0.085, square=2.1, thick=0.5)
    skin, place = faces.skin, faces.place
    skin.cut(ring(0, 0, 20.5, 0.18), 0.03, 0.1)
    for degrees in (62, 118, 242, 298):
        a = np.radians(degrees)
        skin.pin(16.0 * np.cos(a), 16.0 * np.sin(a), 0.32)
    strap_on(m, place, [(k, 0.78) for k in range(0, 361, 30)], 2.0, 0.22, webbing((0.23, 0.235, 0.17)), 0.05)
    for degrees in (165, 195):
        plate_on(m, place, (degrees - 5, degrees + 5), (0.73, 0.83), 0.25, 0.12, Stuff('plastic', (0.72, 0.76, 0.60)), across=2, rows=2, bevel=0.06)
    leather = Stuff('rubber', (0.255, 0.165, 0.105), 1.0)
    strap_on(m, place, [(88, 1.0), (70, 0.95), (40, 0.90), (0, 0.885), (-40, 0.90), (-70, 0.95), (-88, 1.0)], 1.5, 0.24, leather, 0.32)
    frame = m.mark()
    m.extrude(rounded([(-1.0, -1.0), (1.0, -1.0), (1.0, 1.0), (-1.0, 1.0)], 0.25, 2), -0.1, 0.12, BARE, 0.05, axis='x', holes=[rounded([(-0.65, -0.65), (0.65, -0.65), (0.65, 0.65), (-0.65, 0.65)], 0.12, 1)])
    m.place(frame, turn_about('z', 28), place(np.radians(28), 0.895, 0.6))
    return m


def helmet2():
    """Level 2: a high-cut combat shell in a sand cover, rails at the ears, a mount on the brow, goggles pushed up."""
    m = Model('SM_Item_Helmet2')
    cover = cloth((0.475, 0.415, 0.310), 0.7, weave=0.13)

    def rim(angle):
        away = np.abs((angle + 180) % 360 - 180)
        return 1.0 + 2.4 * max(np.cos(np.radians(angle)), 0) + 4.2 * np.exp(-((away - 92) / 34.0) ** 2)
    faces = m.dome((13.0, 11.0, 12.6), rim, cover, centre=(0, 0, 3.6), rows=7, sides=28, square=2.3, thick=0.9)
    skin, place = faces.skin, faces.place
    sew = (0.62, 0.55, 0.42)
    # The cover's panels: a middle strip between two seams, loop fastener on top and behind.
    for b in (-5.0, 5.0):
        skin.stitch([(-20, b), (18, b)], sew).cut(line([(-20, b * 1.05), (18, b * 1.05)], 0.2), 0.05, 0.1)
    fuzzy = cloth((0.42, 0.365, 0.27), 0.2, weave=0.22)
    for patch in (rect(-5.0, -3.4, 5.0, 3.4, 0.6), rect(-17.0, -3.0, -10.5, 3.0, 0.6)):
        skin.lay(patch, fuzzy).lift(patch, 0.08, 0.1)
    skin.stitch([(-5.0, -3.4), (5.0, -3.4), (5.0, 3.4), (-5.0, 3.4), (-5.0, -3.4)], sew)
    shroud = plate_on(m, place, (-14, 14), (0.66, 0.92), 0.0, 0.55, POLYMER, across=3, rows=2, bevel=0.2, scale=1.5, taper=(0.72, 1.0))
    shroud.cut(rect(-1.4, -1.5, 1.4, 1.0, 0.2), 0.25, 0.08).lay(rect(-1.1, -1.2, 1.1, 0.7, 0.15), BLACKENED).screw(0, 1.75, 0.34, 'cross')
    for side in (-1, 1):
        rail_ = plate_on(m, place, (side * 52, side * 128), (0.78, 0.95), 0.0, 0.55, POLYMER, across=6, rows=1, bevel=0.18, scale=1.4)
        rail_.cut(rect(-5.6, -0.25, 5.6, 0.30, 0.2), 0.22, 0.08).lay(rect(-5.5, -0.18, 5.5, 0.22, 0.15), HOLE).screw(-6.6, 0, 0.32, 'cross').screw(6.6, 0, 0.32, 'cross')
        # Webbing hanging to the chin from the rail's ends.
        low = np.array([1.2, side * 8.6, 0.6])
        for degrees in (62, 118):
            start = place(np.radians(side * degrees), 0.97, -0.6)
            m.strap([start, start * 0.55 + low * 0.45 + [0, side * 0.4, 0], low], 1.5, 0.18, webbing((0.20, 0.20, 0.19)), up=(0, side, 0.1))
        m.box((-0.1, side * 8.1 - 0.3, 0.05), (2.4, side * 8.1 + 0.6, 1.5), POLYMER, 0.12, axis='y', corner=0.3)
    # Goggles: a strap right round and a wide lens above the brow.
    strap_on(m, place, [(k, 0.52) for k in range(38, 323, 28)], 2.6, 0.26, webbing((0.17, 0.17, 0.165)), 0.05)
    turn = np.radians(np.linspace(-44, 44, 9))
    base = place(turn, 0.47, 0.0)
    out = (place(turn, 0.47, 1.0) - base) * [1, 1, 0.5]
    out /= np.linalg.norm(out, axis=1, keepdims=True)
    size = np.array([0.55, 0.88, 1.0, 1.0, 0.84, 1.0, 1.0, 0.88, 0.55])
    along = np.gradient(base, axis=0)
    along /= np.linalg.norm(along, axis=1, keepdims=True)
    up = np.cross(out, along)
    up *= np.sign(up[:, 2:3])
    flat = [(-0.4, -2.4), (1.6, -2.4), (2.3, -1.9), (2.3, 1.9), (1.6, 2.4), (-0.4, 2.4)]
    glasses = m.loft(np.stack([base + out * a + up * (b * size[:, None]) for a, b in flat], 1), RUBBER, crease=40, scale=1.3).skin
    # Round it from the first corner: a side, a bevel, the pane.
    start = glasses.low[0] + 2.0 + 0.86
    pane = rect(start + 0.3, 2.2, start + 3.5, glasses.high[1] - 2.2, 1.4)
    glasses.lay(pane, LENS.but(color=(0.10, 0.08, 0.06))).cut(pane, 0.16, 0.1)
    return m


def helmet3():
    """Level 3: a deep black assault helmet: a full face shield in a steel frame, ear and neck guards, a crest."""
    m = Model('SM_Item_Helmet3')
    black = paint((0.235, 0.242, 0.258), 1.3, under=(0.42, 0.42, 0.42))

    def rim(angle):
        a = np.radians(angle)
        return 1.4 + 6.6 * np.clip(np.cos(a), 0, 1) ** 0.7 - 0.6 * np.clip(-np.cos(a), 0, 1)
    faces = m.dome((13.2, 11.3, 12.4), rim, black, centre=(0, 0, 4.6), rows=7, sides=28, square=2.45, thick=1.0)
    skin, place = faces.skin, faces.place
    for b, w in ((0.0, 2.2), (-5.4, 1.1), (5.4, 1.1)):
        skin.lift(rect(-15.5, b - w / 2, 9.5, b + w / 2, 0.5), 0.30, 0.25)
    skin.text('IV-3', -12.0, 0.0, 1.3, (0.70, 0.70, 0.68), turn=90, worn=0.5)
    for side in (-1, 1):
        ear = plate_on(m, place, (side * 60, side * 122), (0.62, 1.03), 0.15, 1.1, black, across=4, rows=2, bevel=0.4, taper=(0.82, 1.0))
        ear.cut(disc(0, -0.6, 2.5), 0.12, 0.15).ribs(disc(0, -0.6, 2.3), 0.8, 0.16, 90, 0.5).screw(-5.0, 2.0, 0.42).screw(5.0, 2.0, 0.42)
        hub = place(np.radians(side * 62), 0.66, 1.0)
        m.lathe(hub, (0.25, side, 0.1), [(-0.5, 1.75), (0.5, 1.75), (0.75, 1.5), (0.75, 0.0)], 16, BLACKENED, mirror=False).runs[-1].screw(0, 0, 0.75, 'slot')
    nape = plate_on(m, place, (140, 220), (0.78, 1.04), 0.1, 0.8, black, across=5, rows=2, bevel=0.3)
    nape.ribs(rect(-6, -1.6, 6, 1.6, 0.3), 1.1, 0.12, 90, 0.5)

    # The face shield: a curved pane as wide as the face between two steel bars.
    turn = np.radians(np.linspace(-66, 66, 13))

    def shield(z, push):
        return np.stack([(12.6 + push) * np.cos(turn) + 1.4, (11.6 + push) * np.sin(turn), np.full(len(turn), z)], 1)
    outline = [(0.3, 1.3), (0.8, 1.9), (9.6, 1.3), (10.6, 0.7), (10.6, 0.1), (9.6, 0.5), (0.8, 1.1), (0.3, 0.7)]
    s = m.loft(np.stack([shield(z, p) for z, p in outline], 1), BLACKENED, crease=45, scale=1.2).skin
    face = s.low[0] + 0.78
    window = rect(face + 2.9, 3.0, face + 7.6, s.high[1] - 3.0, 1.0)
    s.lay(window, LENS.but(color=(0.05, 0.06, 0.08))).cut(window, 0.22, 0.12)
    for b in np.linspace(1.6, s.high[1] - 1.6, 7):
        s.screw(face + 1.3, b, 0.36).screw(face + 8.4, b, 0.30)
    for z, p in ((0.7, 1.7), (10.4, 0.8)):
        m.bar(shield(z, p), 0.42, 6, BLACKENED)
    for side in (-1, 1):
        hub = place(np.radians(side * 62), 0.66, 1.7)
        end = shield(6.2, 1.3)[0 if side < 0 else -1]
        m.bar([hub, hub * 0.4 + end * 0.6 + [0, side * 0.5, 0], end], [0.75, 0.62, 0.62], 6, BLACKENED, flat=0.6, up=(0, side, 0.0))
    return m


# ---------------------------------------------------------------------------------------------------------------------
# Vests, lying on their backs, shoulders toward +x.

def zipper(chart, points):
    """A zip along a line: dark tape and its teeth."""
    points = np.asarray(points, float)
    chart.lay(line(points, 1.3), BLACK_CLOTH).cut(line(points, 1.3), 0.04, 0.2)
    for p, q in zip(points[:-1], points[1:]):
        chart.ribs(line([p, q], 0.5), 0.36, 0.09, np.degrees(np.arctan2(q[1] - p[1], q[0] - p[0])), 0.55)


def webbing_rows(chart, spots, b0, b1, stuff, sew, tall=2.5):
    """Bands of webbing across the wearer (along b) at each a in `spots`, sewn down every 3.75 cm to hang pouches from."""
    for a in spots:
        band = rect(a, b0, a + tall, b1, 0.1)
        chart.shade(rect(a - 0.3, b0 - 0.1, a + tall, b1 + 0.1), 0.5, 0.25).lay(band, stuff.but(along='b')).lift(band, 0.12, 0.08)
        for b in np.arange(b0 + 0.4, b1, 3.75):
            chart.stitch([(a + 0.2, b), (a + tall - 0.2, b)], sew, 0.25, 0.09).cut(line([(a, b), (a + tall, b)], 0.25), 0.06, 0.25)


def vest_body(m, stuff, half, ends, thick, bulge, under=1.9, trim=None, shoulders=(6.6, 2.6), top=22.0, sides=True):
    """Front and back panels joined over the shoulders and, by a band, at the waist. Gives back the front's chart and its floor."""
    lift = under + 0.9

    def low(x, y):
        return bulge * np.clip(1 - (np.abs(y) / (half * 1.02)) ** 2.2, 0, 1) + lift

    def width(x):
        # Full to the armpit, then in to the shoulders.
        return np.interp(x, [ends[0], ends[0] + 3, 0.0, 6.0, 12.0, ends[1]], [half * 0.94, half, half, half * 0.80, half * 0.68, half * 0.66])
    m.cushion((ends[0] - 0.5, ends[1] + 1.0), width, under, stuff, rows=4, columns=3, edge=0.8, steps=1, back=BLACK_CLOTH, scale=0.6)
    front = m.cushion(ends, width, thick, stuff, low=low, rows=6, columns=5, edge=min(1.1, thick * 0.45), steps=2, puff=0.5, back=BLACK_CLOTH)
    middle, broad = shoulders
    trim = trim or stuff
    first = m.mark()
    z = float(low(np.array(ends[1]), np.array(middle))) + thick * 0.55
    path = bent([(ends[1] - 3.5, middle, z + 0.6), (ends[1] + 1.0, middle, z + 0.7), (top - 1.0, middle * 0.98, z - 0.4), (top + 0.6, middle * 0.97, z * 0.5 + 0.8), (top - 0.8, middle * 0.98, 1.3), (ends[1] - 1.0, middle, 1.2)], 1)
    pad = m.strap(path, broad * 2, 1.1, trim, up=(path - [ends[1] - 4.0, middle, z * 0.45]) * [1, 0, 1], scale=0.9)
    sew = np.clip(np.asarray(trim.color) * 1.5 + 0.05, 0, 1)
    # The face of a strap lies a quarter of the way round from its first corner.
    face = pad.skin.low[0] + broad * 2 + 0.8
    for a in (0.5, broad * 2 - 0.6):
        pad.skin.stitch([(face + a, 0.5), (face + a, pad.skin.high[1] - 0.5)], sew)
    m.mirrored(first, axis=1)
    if sides:
        first = m.mark()
        x = ends[0] + 9.5
        path = bent([(x, half - 2.6, lift + thick * 0.8), (x, half + 0.4, lift + thick * 0.55), (x, half + 1.0, lift * 0.7), (x, half + 0.2, 0.6), (x, half - 3.0, 0.5)], 1)
        m.strap(path, 9.0, 0.7, trim, up=(path - [x, half - 3.5, lift * 0.8]) * [0, 1, 1])
        m.mirrored(first, axis=1)
    return front.front, low


def vest1():
    """Level 1: a slim soft vest: a zip down the front, webbing across the chest, buckled side straps, no plates."""
    m = Model('SM_Item_Vest1')
    navy, darker = cloth((0.200, 0.235, 0.315), 0.7), cloth((0.165, 0.190, 0.255), 0.7)
    dark = webbing((0.140, 0.155, 0.200))
    f, low = vest_body(m, navy, 16.2, (-22.0, 13.5), 2.0, 2.2, under=1.4, trim=darker, shoulders=(8.0, 2.5), top=22.6, sides=False)
    sew = (0.40, 0.46, 0.58)
    zipper(f, [(-30, 0), (20, 0)])
    f.stitch([(-30, -1.15), (20, -1.15)], sew).stitch([(-30, 1.15), (20, 1.15)], sew)
    webbing_rows(f, (-15.5, -10.5, -5.5), -13.8, -2.0, dark, sew)
    webbing_rows(f, (-15.5, -10.5, -5.5), 2.0, 13.8, dark, sew)
    for side in (-1, 1):
        f.stitch([(-20.5, side * 14.6), (0.5, side * 14.6), (9.0, side * 11.0)], sew)
    tape = rect(4.6, 1.8, 7.6, 10.4, 0.15)
    f.lay(tape, BLACK_CLOTH).lift(tape, 0.08, 0.1).text('SECURITY', 6.1, 6.1, 1.35, (0.84, 0.86, 0.88), **ON_CHEST)
    pouch(m, -1.6, 7.6, -11.2, -5.6, 1.9, 2.0, darker, flap=0.36, edge=0.7, puff=0.2, low=low)
    first = m.mark()
    for x in (-16.5, -6.5):
        path = bent([(x, 12.6, float(low(np.array(x), np.array(12.6))) + 2.0), (x, 16.6, 4.4), (x, 17.4, 2.6), (x, 16.4, 0.9), (x, 13.0, 0.5)], 2)
        m.strap(path, 3.0, 0.24, dark, up=(path - [x, 13.0, 2.4]) * [0, 1, 1])
        clasp_across(m, x, 14.2, 4.95, 3.0, 3.8)
    m.mirrored(first, axis=1)
    return m


def vest2():
    """Level 2: a plate carrier: a squared plate bag, three magazine pouches, a padded waistband and shoulder pads."""
    m = Model('SM_Item_Vest2')
    green, darker = cloth((0.262, 0.285, 0.205), 0.8), cloth((0.235, 0.255, 0.180), 0.8)
    web = webbing((0.215, 0.235, 0.165))
    f, low = vest_body(m, green, 14.4, (-19.0, 14.0), 3.6, 1.6, under=2.4, trim=darker, shoulders=(7.4, 2.9), top=22.0)
    sew = (0.46, 0.49, 0.36)
    webbing_rows(f, (-13.6, -9.7, -5.8, -1.9), -12.6, 12.6, web, sew)
    patch = rect(3.4, -6.0, 8.4, 6.0, 0.4)
    f.lay(patch, cloth((0.225, 0.245, 0.170), 0.2, weave=0.22)).lift(patch, 0.10, 0.1).stitch([(3.4, -6), (8.4, -6), (8.4, 6), (3.4, 6), (3.4, -6)], sew)
    f.text('IV-2', 5.9, 0.0, 1.9, (0.62, 0.65, 0.50), **ON_CHEST)
    for side in (-1, 1):
        f.stitch([(-17.2, side * 12.9), (-1.0, side * 12.9), (9.6, side * 9.0)], sew)
    pocket = cloth((0.300, 0.320, 0.225), 0.8)
    for y in (-8.4, 0.0, 8.4):
        pouch(m, -16.4, -2.2, y - 3.9, y + 3.9, 3.5, 3.3, pocket, flap=0.40, edge=0.9, puff=0.3, low=low)
    # A drag handle behind the neck.
    m.strap(bent([(12.5, -3.4, 1.6), (16.4, -3.0, 2.2), (18.0, 0, 2.4), (16.4, 3.0, 2.2), (12.5, 3.4, 1.6)], 2), 2.4, 0.3, web)
    return m


def vest3():
    """Level 3: heavy assault armour: hard plates over cloth, a collar, shoulder guards, side plates and a groin flap."""
    m = Model('SM_Item_Vest3')
    black, darker = cloth((0.238, 0.244, 0.258), 0.8), cloth((0.205, 0.210, 0.222), 0.8)
    hard = paint((0.290, 0.298, 0.315), 1.3, under=(0.40, 0.40, 0.40))
    _, low = vest_body(m, black, 15.6, (-20.0, 14.5), 4.2, 1.8, under=3.0, trim=darker, shoulders=(7.6, 3.2), top=22.6)
    amber = (0.80, 0.56, 0.16)
    mark = m.mark()
    plate = m.extrude(rounded([(-1.5, -11.6), (9.0, -11.6), (14.2, -7.4), (14.2, 7.4), (9.0, 11.6), (-1.5, 11.6)], 1.0, 2), 0.0, 1.5, hard, 0, axis='z', edge=[(0.0, 0.7), (0.25, 0.2), (0.75, 0.0)], caps=(False, True))
    plate.high.cut(rect(1.0, -9.6, 8.6, 9.6, 0.8), 0.10, 0.2).screw(0.2, -10.0, 0.5).screw(0.2, 10.0, 0.5).screw(12.2, -6.6, 0.5).screw(12.2, 6.6, 0.5)
    plate.high.text('IV-3', 5.0, 0.0, 2.6, (0.72, 0.73, 0.72), worn=0.55, **ON_CHEST).ink(rect(1.8, -7.6, 8.0, -7.0), amber, 1.0, 0.5).ink(rect(1.8, 7.0, 8.0, 7.6), amber, 1.0, 0.5)
    m.warp(mark, lambda p: np.stack([p[:, 0], p[:, 1], low(p[:, 0], p[:, 1]) + p[:, 2] + 4.1], 1))
    pocket = cloth((0.272, 0.278, 0.292), 0.8)
    for y in (-11.1, -3.7, 3.7, 11.1):
        pouch(m, -17.4, -3.4, y - 3.4, y + 3.4, 4.0, 3.6, pocket, flap=0.40, edge=0.9, puff=0.3, low=low)
    # Shoulder guards and side plates.
    first = m.mark()
    guard_ = m.extrude(rounded([(8.5, 9.2), (19.0, 8.2), (23.0, 11.5), (22.0, 18.0), (15.0, 20.0), (9.5, 17.0)], 1.8, 3), 0.0, 1.4, hard, 0, axis='z', edge=[(0.0, 0.7), (0.25, 0.2), (0.7, 0.0)])
    guard_.high.cut(rect(12.0, 11.4, 19.4, 16.6, 1.0), 0.10, 0.2).screw(10.6, 12.4, 0.45).screw(20.8, 12.0, 0.45)
    m.warp(first, lambda p: np.stack([p[:, 0], p[:, 1], p[:, 2] + 8.6 - 0.055 * (p[:, 1] - 9.0) ** 2], 1))
    m.box((-14.6, 15.4, 1.0), (-2.6, 17.6, 7.6), hard, 0.4, axis='y', corner=1.0).high.cut(rect(-13.0, 2.4, -4.2, 6.2, 0.6), 0.10, 0.2)
    m.mirrored(first, axis=1)
    # A collar standing round the neck, open in front.
    turn = np.radians(np.linspace(-128, 128, 13))
    base = np.stack([17.5 - 5.4 * np.cos(turn), 7.4 * np.sin(turn), 6.2 + 2.0 * np.cos(turn)], 1)
    out = (base - [17.5, 0, 0]) * [1, 1, 0]
    out /= np.linalg.norm(out, axis=1, keepdims=True)
    lean = np.array([0.80, 0.0, 0.35]) / np.hypot(0.80, 0.35)
    collar = m.loft(np.stack([base + out * a + lean * b for a, b in ((0.0, 0.0), (0.0, 4.4), (0.35, 5.0), (1.05, 5.0), (1.4, 4.4), (1.4, 0.0))], 1), black, crease=50).skin
    collar.stitch([(collar.low[0] + 3.4, 0.6), (collar.low[0] + 3.4, collar.high[1] - 0.6)], (0.40, 0.41, 0.44))
    flap = m.extrude(rounded([(-20.6, -8.6), (-20.6, 8.6), (-27.0, 5.4), (-29.0, 2.6), (-29.0, -2.6), (-27.0, -5.4)], 1.4, 3), 2.6, 4.6, black, 0, axis='z', edge=[(0.0, 0.8), (0.25, 0.25), (0.8, 0.0)])
    flap.high.stitch([(-21.4, -7.0), (-26.2, -4.6), (-27.9, -2.2), (-27.9, 2.2), (-26.2, 4.6), (-21.4, 7.0)], (0.40, 0.41, 0.44)).cut(line([(-22.8, -6.0), (-22.8, 6.0)], 0.3), 0.08, 0.2)
    return m


# ---------------------------------------------------------------------------------------------------------------------
# Backpacks, lying on their straps, tops toward +x.

def carry_straps(m, reach, width, stuff, top, low):
    """The shoulder straps, showing past the sides."""
    first = m.mark()
    path = bent([(top, width * 0.35, 0.3), (top * 0.72, width * 0.80, 0.2), (top * 0.1, width + reach, 0.2), (low * 0.55, width + reach * 0.8, 0.2), (low * 0.9, width * 0.7, 0.3)], 2)
    skin = m.strap(path, 4.4, 1.0, stuff, up=(0, 0, 1)).skin
    sew = np.clip(np.asarray(stuff.color) * 1.6 + 0.06, 0, 1)
    for a in (0.6, 3.6):
        skin.stitch([(skin.low[0] + 5.1 + a, 0.6), (skin.low[0] + 5.1 + a, skin.high[1] - 0.6)], sew)
    m.mirrored(first, axis=1)


def carry_loop(m, x, z, half, stuff, reach=3.6, width=2.2):
    m.strap(bent([(x, -half, z - 0.6), (x + reach * 0.8, -half * 0.95, z), (x + reach, 0, z + 0.1), (x + reach * 0.8, half * 0.95, z), (x, half, z - 0.6)], 2), width, 0.3, stuff, up=(-0.2, 0, 1))


def level(z):
    return lambda x, y: np.full(np.shape(x), float(z))


def backpack1():
    """Level 1: a small day pack: one zipped body, a flat pocket, a loop on top."""
    m = Model('SM_Item_Backpack1')
    green, dark = cloth((0.330, 0.345, 0.245), 0.7), cloth((0.225, 0.238, 0.165), 0.7)
    sew = (0.52, 0.54, 0.42)
    f = m.cushion((-16, 16), lambda x: np.interp(x, [-16, -8, 8, 16], [11.4, 12.0, 11.6, 8.8]), 12.6, green, rows=5, columns=4, edge=3.0, steps=3, puff=1.4, back=BLACK_CLOTH).front
    for side in (-1, 1):
        b = side * f.high[1]
        zipper(f, [(-22.0, b - side * 9.6), (14.0, b - side * 9.0), (19.0, b - side * 12.0)])
        f.stitch([(-22, b - side * 11.4), (13, b - side * 10.8)], sew)
    p = m.cushion((-12.6, 4.4), 8.4, 3.6, dark, low=level(12.4), rows=3, columns=3, edge=1.6, steps=2, puff=0.9).front
    zipper(p, [(p.high[0] - 4.6, p.low[1] + 1.2), (p.high[0] - 4.6, p.high[1] - 1.2)])
    patch = rect(-8.0, -3.2, -4.0, 3.2, 0.3)
    p.lay(patch, webbing((0.40, 0.42, 0.32))).lift(patch, 0.08, 0.1)
    web = webbing((0.185, 0.195, 0.140))
    carry_loop(m, 14.6, 9.4, 2.8, web, 4.2, 2.0)
    carry_straps(m, 1.4, 11.4, dark, 14.0, -15.0)
    return m


def backpack2():
    """Level 2: a square assault pack: a lid, two straps over it, webbing rows, a pocket each side."""
    m = Model('SM_Item_Backpack2')
    tan, dark = cloth((0.470, 0.405, 0.295), 0.8), cloth((0.385, 0.330, 0.235), 0.8)
    web = webbing((0.330, 0.285, 0.205))
    sew = (0.66, 0.59, 0.45)
    f = m.cushion((-21, 21), 14.6, 16.0, tan, rows=5, columns=4, edge=2.6, steps=2, puff=1.2, back=BLACK_CLOTH).front
    for side in (-1, 1):
        zipper(f, [(-34, side * (f.high[1] - 9.6)), (34, side * (f.high[1] - 9.6))])
        f.stitch([(-34, side * (f.high[1] - 4.4)), (34, side * (f.high[1] - 4.4))], sew)
    p = m.cushion((-18.0, 7.0), 11.4, 4.6, dark, low=level(16.0), rows=4, columns=4, edge=1.6, steps=2, puff=0.8).front
    webbing_rows(p, (-14.6, -10.2, -5.8, -1.4), -10.6, 10.6, web, sew)
    zipper(p, [(p.high[0] - 5.0, p.low[1] + 1.0), (p.high[0] - 5.0, p.high[1] - 1.0)])
    lid = m.cushion((8.4, 22.2), 15.2, 5.0, tan, low=level(13.4), rows=2, columns=4, edge=2.0, steps=2, puff=0.8).front
    patch = rect(12.5, -5.4, 18.4, 5.4, 0.4)
    lid.lay(patch, cloth((0.36, 0.31, 0.22), 0.2, weave=0.22)).stitch([(12.5, -5.4), (18.4, -5.4), (18.4, 5.4), (12.5, 5.4), (12.5, -5.4)], sew).stitch([(9.6, -16), (9.6, 16)], sew)
    for y in (-8.4, 8.4):
        path = bent([(-16.6, y, 20.4), (-14.0, y, 21.1), (4.0, y, 21.2), (10.0, y, 19.4), (18.4, y, 19.2), (21.9, y, 17.4), (22.6, y, 13.0)], 1)
        m.strap(path, 2.4, 0.26, web, up=(path - [0, y, 8.0]) * [1, 0, 1])
        clasp(m, 4.3, y, 21.5, 3.4, 3.2)
    first = m.mark()
    pouch(m, -12.0, 8.0, -5.6, 5.6, 0.0, 3.6, dark, flap=0.38, edge=1.2, puff=0.6)
    m.place(first, np.array([[1, 0, 0], [0, 0, 1], [0, 1, 0]], float), (0, 14.3, 7.2))
    m.mirrored(first, axis=1)
    carry_loop(m, 19.2, 12.0, 3.2, web, 4.6, 2.4)
    carry_straps(m, 1.6, 14.2, dark, 18.0, -19.0)
    return m


def backpack3():
    """Level 3: a full rucksack: a deep sack, a domed lid, a roll strapped over its top, four pockets."""
    m = Model('SM_Item_Backpack3')
    grey, dark = cloth((0.305, 0.313, 0.303), 0.8), cloth((0.232, 0.238, 0.234), 0.8)
    web = webbing((0.130, 0.134, 0.132))
    sew = (0.42, 0.43, 0.42)
    f = m.cushion((-27, 24), lambda x: np.interp(x, [-27, -18, 18, 24], [15.6, 17.0, 17.0, 15.4]), 20.0, grey, rows=6, columns=4, edge=3.0, steps=2, puff=1.6, back=BLACK_CLOTH).front
    for b in (-9.0, 9.0):
        f.stitch([(-46, b), (46, b)], sew)
    for x0, x1 in ((-23.5, -9.5), (-8.0, 7.0)):
        pouch(m, x0, x1, -11.0, 11.0, 20.4, 4.6, dark, flap=0.44, edge=1.4, puff=0.8, tabs=(-5.6, 5.6), columns=3)
    first = m.mark()
    pouch(m, -20.0, 6.0, -7.0, 7.0, 0.0, 4.2, dark, flap=0.34, edge=1.4, puff=0.8)
    m.place(first, np.array([[1, 0, 0], [0, 0, 1], [0, 1, 0]], float), (0, 16.6, 9.0))
    m.mirrored(first, axis=1)
    lid = m.cushion((9.0, 25.6), 16.8, 6.0, dark, low=level(18.0), rows=2, columns=4, edge=2.6, steps=2, puff=1.2).front
    zipper(lid, [(lid.low[0] + 8.0, -18), (lid.low[0] + 8.0, 18)])
    patch = rect(15.0, -4.6, 21.0, 4.6, 0.4)
    lid.lay(patch, cloth((0.20, 0.205, 0.20), 0.2, weave=0.22)).text('IV', 18.0, 0.0, 2.6, (0.60, 0.61, 0.58), **ON_CHEST)
    # The roll beyond the lid, held by two straps.
    mat = cloth((0.300, 0.315, 0.220), 0.6, weave=0.16)
    roll = m.lathe((31.0, -18.5, 9.4), Y, [(0.25, 0.0), (0.25, 4.6), (0.0, 5.3), (0.3, 5.75), (1.6, 5.95), (18.5, 6.05), (35.4, 5.95), (36.7, 5.75), (37.0, 5.3), (36.75, 4.6), (36.75, 0.0)], 16, mat, mirror=False)
    for run in roll.runs:
        if run.low[0] < 0:
            for k in range(6):
                run.cut(ring(0.15 * (k % 2), 0, 0.6 + 0.75 * k, 0.22), 0.14, 0.14)
        elif run.high[1] > 20:
            run.cut(line([(9, 0), (9, run.high[1])], 0.3), 0.12, 0.2)
    for y in (-9.5, 9.5):
        t = np.radians(np.linspace(-200, 90, 14))
        path = np.stack([31.0 + 6.1 * np.cos(t), np.full(len(t), y), 9.4 + 6.1 * np.sin(t)], 1)
        m.strap(path, 2.4, 0.26, web, up=(path - [31.0, y, 9.4]))
        clasp(m, 30.6, y, 15.9, 3.2, 3.2)
        m.strap([(31.0, y, 15.5), (26.6, y, 17.5), (23.0, y, 22.4), (19.0, y, 24.9)], 2.4, 0.24, web, up=(0.5, 0, 1))
    carry_loop(m, 23.0, 17.6, 3.4, web, 3.8, 2.6)
    carry_straps(m, 1.8, 16.4, dark, 20.0, -24.0)
    return m


# ---------------------------------------------------------------------------------------------------------------------
# Attachments.

def clamp(m, length, x=0.0, half=1.45, height=1.0, screws=2, stuff=BLACKENED):
    """The foot that grips the rail, its screws at +y, which is the gun's right hand side once it is fitted."""
    outline = [(-half, 0.0), (half, 0.0), (half, height - 0.25), (half - 0.25, height), (-half + 0.25, height), (-half, height - 0.25)]
    m.extrude(outline, x - length / 2, x + length / 2, stuff, 0.10, axis='x')
    for k in range(screws):
        at = x + (k - (screws - 1) / 2) * length * 0.52
        faces = m.lathe((at, half - 0.05, height * 0.48), Y, [(0.0, 0.42), (0.32, 0.42), (0.40, 0.34), (0.40, 0.0)], 10, stuff, mirror=False, scale=1.2)
        faces.runs[-1].cut(rect(-0.4, -0.07, 0.4, 0.07), 0.10, 0.03)


def red_dot():
    """A small open sight: a thin frame under a hood, seen through from end to end."""
    m = Model('SM_Item_RedDot')
    m.fineness = 2.6
    clamp(m, 4.4, half=1.5, height=1.05)
    m.extrude(rounded([(-2.75, 1.0), (2.75, 1.0), (2.75, 1.55), (0.3, 1.72), (-2.3, 1.72), (-2.75, 1.5)], 0.15, 2), -1.42, 1.42, ALLOY, 0.12, axis='y')
    top = m.box((-2.5, -1.15, 1.6), (-0.2, 1.15, 1.84), ALLOY, 0.08, axis='z', corner=0.25, caps=(False, True))
    top.high.ribs(rect(-2.4, -1.0, -1.5, 1.0, 0.1), 0.2, 0.05, 0).screw(-0.75, 0, 0.26, 'slot')
    outer = rounded([(-1.62, 1.50), (1.62, 1.50), (1.62, 4.05), (1.10, 4.55), (-1.10, 4.55), (-1.62, 4.05)], [0.1, 0.1, 0.35, 0.35, 0.35, 0.35], 3)
    inner = rounded([(-1.38, 1.86), (1.38, 1.86), (1.38, 3.96), (0.98, 4.33), (-0.98, 4.33), (-1.38, 3.96)], [0.2, 0.2, 0.3, 0.3, 0.3, 0.3], 3)
    frame = m.extrude(outer, 0.0, 2.55, ALLOY, 0.05, axis='x', holes=[inner], shared=False)
    for end in (frame.high, frame.low):
        for y in (-1.24, 1.24):
            end.screw(y, 1.70, 0.10, 'slot')
    roof = frame.wall(0, 1)
    roof.ribs(rect(0.2, 0.35, roof.high[0] - 0.2, 2.2, 0.1), 0.26, 0.04, 90)
    # The brightness knob on one side, its battery's cap on the other.
    knob = m.lathe((-1.35, 1.35, 1.72), Y, [(0.0, 0.62), (0.42, 0.62), (0.52, 0.52), (0.52, 0.0)], 14, BLACKENED, mirror=False)
    knob.runs[0].ribs(EVERYWHERE, 0.16, 0.05, 0)
    knob.runs[-1].cut(rect(-0.38, -0.06, 0.38, 0.06), 0.08, 0.03).ink(disc(0, 0.33, 0.06), (0.85, 0.85, 0.80))
    cap = m.lathe((-1.35, -1.35, 1.72), -Y, [(0.0, 0.58), (0.28, 0.58), (0.36, 0.50), (0.36, 0.0)], 14, BLACKENED, mirror=False)
    cap.runs[-1].cut(rect(-0.36, -0.07, 0.36, 0.07), 0.08, 0.03)
    for y in (-1, 1):
        wall = frame.wall(y, 0)
        wall.text('IV-R1', wall.along(y * 1.62, 3.0), 1.3, 0.34, (0.70, 0.71, 0.70), turn=90 if y < 0 else -90, flip=True, worn=0.3)
    m.sockets['Sight'] = (1.27, 0.0, 3.09)
    return m


def holo():
    """A wide-window sight: a box for the works behind, a strong arched hood over an open frame."""
    m = Model('SM_Item_Holo')
    m.fineness = 2.2
    clamp(m, 7.0, half=1.6, height=1.1)
    body = m.extrude(rounded([(-4.0, 1.05), (4.0, 1.05), (4.0, 2.05), (0.2, 2.10), (-0.4, 2.35), (-3.7, 2.35), (-4.0, 2.1)], 0.15, 2), -1.95, 1.95, ALLOY, 0.16, axis='y')
    body.high.cut(line([(-3.8, 1.55), (3.8, 1.55)], 0.08), 0.04).screw(3.3, 1.45, 0.24).screw(1.0, 1.85, 0.16)
    back = m.box((-4.12, -1.6, 1.25), (-3.92, 1.6, 2.2), POLYMER, 0.06, axis='x', corner=0.15, caps=(True, False), shared=False)
    for y, word in ((-0.85, '-'), (0.85, '+')):
        back.low.lift(rect(y - 0.55, 1.45, y + 0.55, 2.0, 0.18), 0.08, 0.06).text(word, y, 1.73, 0.34, (0.82, 0.83, 0.80), worn=0.1)
    lid = m.box((-3.5, -1.5, 2.3), (-0.8, 1.5, 2.5), ALLOY, 0.08, axis='z', corner=0.25, caps=(False, True))
    lid.high.cut(rect(-3.3, -1.3, -1.0, 1.3, 0.2), 0.03, 0.05).text('IV-H3', -2.1, 0, 0.46, (0.70, 0.71, 0.70), worn=0.3, **ON_CHEST)
    outer = rounded([(-2.12, 1.9), (2.12, 1.9), (2.12, 5.2), (1.35, 6.05), (-1.35, 6.05), (-2.12, 5.2)], [0.1, 0.1, 0.5, 0.45, 0.45, 0.5], 3)
    inner = rounded([(-1.78, 2.35), (1.78, 2.35), (1.78, 5.08), (1.20, 5.70), (-1.20, 5.70), (-1.78, 5.08)], [0.25, 0.25, 0.4, 0.4, 0.4, 0.4], 3)
    frame = m.extrude(outer, 0.1, 3.6, ALLOY, 0.08, axis='x', holes=[inner], shared=False)
    for y in (-1, 1):
        wall = frame.wall(y, 0)
        a = sorted((wall.along(y * 2.12, 2.7), wall.along(y * 2.12, 4.7)))
        wall.cut(rect(a[0], 0.9, a[1], 2.9, 0.25), 0.12, 0.08)
    frame.wall(0, 1).ribs(rect(0.3, 0.6, frame.wall(0, 1).high[0] - 0.3, 3.2, 0.15), 0.42, 0.06, 90)
    # The windage screw and the quick lever at its side.
    dial = m.lathe((2.6, 2.05, 2.75), Y, [(0.0, 0.30), (0.12, 0.30), (0.12, 0.0)], 10, BLACKENED, mirror=False)
    dial.runs[-1].cut(rect(-0.2, -0.05, 0.2, 0.05), 0.06, 0.03)
    m.extrude(rounded([(-1.6, 0.25), (2.4, 0.35), (2.6, 0.75), (-1.6, 0.95)], 0.2, 2), 1.55, 1.95, BLACKENED, 0.10, axis='y')
    m.sockets['Sight'] = (1.85, 0.0, 4.02)
    return m


def scope(name, length, tube, bell, eyepiece, turrets, title, rings=2, objective=0.24, throw=False):
    """A scope: eyepiece, tube and objective turned as one hollow shell, its lenses a section of their own, turrets, rings."""
    m = Model(name)
    m.fineness = 1.5
    axis, sides, e = 2.4 + bell, 24, eyepiece
    back, front = -length * 0.5 - 3.0, length * 0.72
    grow = length * objective
    outside = [(back + 0.12, e * 0.84), (back, e * 0.92), (back + 0.08, e * 0.97), (back + 0.30, e), (back + 1.3, e), (back + 1.4, e * 0.95), (back + 1.6, e * 0.95), (back + 1.7, e), (back + 3.1, e * 0.98), (back + 4.0, tube)]
    outside += [(front - grow - 2.2, tube), (front - 2.2, bell * 0.97), (front - 2.0, bell), (front - 0.25, bell), (front, bell * 0.95), (front, bell * 0.86)]
    faces = m.lathe((0, 0, axis), X, outside, sides, ALLOY, crease=34)
    skin = max(faces.runs, key=lambda c: c.high[1])
    skin.ribs(rect(-1, 1.85, 40, 3.0), 0.34, 0.06, 0, 0.55)
    skin.text(title, skin.high[0] * 0.5, skin.high[1] - 2.6 - grow * 0.4, 0.46, (0.72, 0.73, 0.72), turn=90, worn=0.3)
    # Within: a dark tube from glass to glass.
    m.lathe((0, 0, axis), X, [(front, bell * 0.86), (front - 1.2, bell * 0.82), (front - 1.2, e * 0.66), (back + 0.9, e * 0.80), (back + 0.12, e * 0.84)], sides, HOLE, crease=30, scale=0.4)
    for at, r, sign in ((front - 0.75, bell * 0.835, 1), (back + 0.45, e * 0.82, -1)):
        m.lathe((at, 0, axis), (sign, 0, 0), [(0.0, r), (0.10 * r, r * 0.6), (0.14 * r, 0.0)], sides, LENS, crease=60, glass=True)
    if turrets:
        middle = (back + 4.0 + front - grow - 2.2) / 2
        m.lathe((middle - 1.5, 0, axis), X, [(0.0, tube), (0.15, tube * 1.16), (2.85, tube * 1.16), (3.0, tube)], sides, ALLOY)
        foot = tube * 1.05
        for direction in ((0, 0, 1), (0, 1, 0)):
            t = m.lathe((middle, 0, axis), direction, [(foot, 0.86), (foot + 0.35, 0.86), (foot + 0.40, 1.12), (foot + 1.45, 1.12), (foot + 1.58, 1.0), (foot + 1.58, 0.0)], 18, BLACKENED, mirror=False)
            grip_ = max((run for run in t.runs if run.low[0] >= 0), key=lambda c: c.high[1])
            grip_.ribs(rect(-1, grip_.high[1] * 0.45, 30, grip_.high[1]), 0.24, 0.07, 0, 0.55)
            for k in range(20):
                a = grip_.high[0] * k / 20
                grip_.ink(rect(a - 0.03, grip_.high[1] * 0.26, a + 0.03, grip_.high[1] * (0.36 if k % 5 else 0.42)), (0.85, 0.85, 0.80), 1.0, 0.1)
            t.runs[-1].ink(ring(0, 0, 0.62, 0.06), (0.85, 0.85, 0.80), 1.0, 0.1).cut(rect(-0.6, -0.08, 0.6, 0.08), 0.10, 0.04)
        side = m.lathe((middle, 0, axis), (0, -1, 0), [(foot, 0.95), (foot + 0.7, 0.95), (foot + 0.8, 0.85), (foot + 0.8, 0.0)], 16, BLACKENED, mirror=False)
        side.runs[-1].cut(rect(-0.6, -0.08, 0.6, 0.08), 0.10, 0.04)
    if throw:
        m.extrude(rounded([(-0.4, axis + e * 0.9), (0.4, axis + e * 0.9), (0.28, axis + e + 0.9), (-0.28, axis + e + 0.9)], 0.12, 2), back + 2.0, back + 2.8, BLACKENED, 0.08, axis='x')
    # The rings that hold it, split at the sides and bolted.
    width = 1.8 if rings > 1 else 3.4
    first = None
    for x in (np.linspace(-length * 0.27, length * 0.25, rings) if rings > 1 else [0.0]):
        if first is not None:
            m.repeat(first, shift=(x - known, 0, 0), until=until)
            continue
        first, known = m.mark(), x
        clamp(m, width, x, half=1.5, height=axis - tube - 0.35, screws=1)
        turn = np.radians(np.arange(-40, 221, 20))
        outer = [(1.0, axis - tube - 0.5)] + [((tube + 0.36) * np.cos(t), axis + (tube + 0.36) * np.sin(t)) for t in turn] + [(-1.0, axis - tube - 0.5)]
        m.extrude(outer, x - width / 2, x + width / 2, BLACKENED, 0.08, axis='x')
        for y in (-1, 1):
            m.box((x - width * 0.42, y * (tube + 0.62) - 0.34, axis - 0.42), (x + width * 0.42, y * (tube + 0.62) + 0.34, axis + 0.42), BLACKENED, 0.08, axis='y', corner=0.1).high.screw(x, axis, 0.2)
        until = m.mark()
    m.sockets['Sight'] = (back, 0.0, axis)
    return m


def scope2():
    return scope('SM_Item_Scope2x', 9.0, 1.72, 2.1, 2.05, False, 'IV-2  2x20', rings=1, objective=0.10)


def scope4():
    return scope('SM_Item_Scope4x', 16.0, 1.6, 2.6, 2.1, True, 'IV-4  4x32')


def scope8():
    return scope('SM_Item_Scope8x', 24.0, 1.7, 3.3, 2.35, True, 'IV-8  8x50', throw=True)


def suppressor():
    """A long can: a knurled collar, a fluted body between two bands, a notched end cap with a real bore."""
    m = Model('SM_Item_Suppressor')
    m.fineness = 1.6
    r = 1.9
    collar = m.lathe((0, 0, 0), X, [(0.0, 0.0), (0.0, 1.12), (0.12, 1.24), (1.5, 1.24), (1.6, 1.10), (1.9, 1.10)], 20, BLACKENED, crease=34)
    max(collar.runs, key=lambda c: c.high[1]).knurl(EVERYWHERE, 0.26, 0.06)
    collar.runs[0].lay(disc(0, 0, 0.62), HOLE)
    ring_ = m.lathe((0, 0, 0), X, [(1.85, 1.0), (2.0, r * 0.90), (2.2, r * 0.98), (4.5, r * 0.98), (4.65, r * 0.90), (4.95, r * 0.90)], 24, ALLOY, crease=34)
    max((run for run in ring_.runs if run.low[0] >= 0), key=lambda c: c.high[1]).ribs(rect(-1, 0.35, 40, 2.35), 0.36, 0.09, 0, 0.55)
    body = m.lathe((0, 0, 0), X, [(4.95, r * 0.90), (5.1, r), (15.2, r), (15.3, r * 0.92), (15.6, r * 0.92), (15.7, r), (18.35, r), (18.8, r * 0.86), (19.0, r * 0.78), (19.0, 0.62)], 24, BLACKENED, crease=34)
    skin = max(body.runs, key=lambda c: c.high[1])
    for k in range(4):
        a = skin.high[0] * (k + 0.5) / 4
        skin.cut(line([(a, 1.4), (a, 9.0)], 0.62), 0.16, 0.3)
    skin.text('IV-S1', skin.high[0] * 0.5, 5.2, 0.55, (0.66, 0.67, 0.66), turn=90, worn=0.4)
    m.lathe((0, 0, 0), X, [(19.0, 0.62), (16.8, 0.55), (16.8, 0.0)], 16, HOLE, scale=0.6)
    # Notches round the end cap, and flats for a wrench.
    first = m.mark()
    m.box((18.3, -0.24, r * 0.72), (19.05, 0.24, r * 0.93), HOLE, 0.02, axis='x')
    until = m.mark()
    for k in range(1, 6):
        m.repeat(first, turn_about('x', 60 * k), until=until)
    return m


def extended_mag():
    """A long curved magazine lying on its side: pressed ribs, a window of rounds, two rounds at its lips."""
    m = Model('SM_Item_ExtendedMag')
    skin, sides, length = straight_mag(m, (0.0, 0.0), (3.4, -18.6), 3.15, 1.35, POLYMER, 5, plate=1.1, bow=2.6, lip=0.25)
    for middle in sides:
        for k in range(4):
            at = length * (0.375 + 0.15 * k)
            window = rect(middle + 0.5, at - 0.55, middle + 1.9, at + 0.55, 0.2)
            skin.cut(window, 0.10, 0.08).lay(window, Stuff('plastic', (0.30, 0.24, 0.15)))
        skin.text('45', middle, length * 0.10, 0.9, (0.72, 0.72, 0.68), turn=180, worn=0.4)
    m.box((-1.0, -2.95, -0.6), (1.0, 2.95, 0.55), BLACKENED, 0.12, axis='y', corner=0.35)
    for side in (-1, 1):
        cartridge(m, (side * 0.32, -2.7, 0.55 + 0.18 * side), Y, 5.5, 0.47, 8, 0.66)
    # On its side, its lips toward +x, on the floor.
    m.place(0, np.array([[0, 0, 1], [0, 1, 0], [1, 0, 0]], float), (9.9, -1.6, 1.62))
    return m


def foot_plate(m, half):
    """The clamp a foregrip hangs from: its jaws round the rail below the handguard, two bolts at the side."""
    m.extrude(rounded([(-1.35, 0.0), (1.35, 0.0), (1.35, -0.95), (0.9, -1.3), (-0.9, -1.3), (-1.35, -0.95)], 0.12, 1), -half, half, POLYMER, 0.14, axis='x')
    for x in (-half * 0.62, half * 0.62):
        bolt(m, x, 1.32, -0.55, Y)


def vertical_grip():
    m = Model('SM_Item_VerticalGrip')
    m.fineness = 1.4
    foot_plate(m, 2.0)
    shapes = [(-1.2, 1.75, 1.30), (-1.7, 1.62, 1.28), (-2.6, 1.48, 1.26), (-4.4, 1.55, 1.36), (-6.4, 1.62, 1.42), (-8.2, 1.52, 1.34), (-9.0, 1.60, 1.42), (-9.7, 1.60, 1.42), (-10.0, 1.44, 1.26)]
    faces = m.loft([oval((0.04 * z, 0, z), X, Y, a, b, 2.5, 20) for z, a, b in shapes], POLYMER, crease=45, mirror=True, caps=(False, True))
    skin = faces.skin
    skin.ribs(rect(-1, 1.7, 30, 6.9, 0.3), 0.55, 0.12, 90, 0.55).cut(line([(0, skin.high[1] - 1.15), (30, skin.high[1] - 1.15)], 0.14), 0.06)
    faces.end.cut(rect(-0.8, -0.14, 0.8, 0.14, 0.1), 0.12, 0.06)
    return m


def angled_grip():
    """A wedge swept back from the front of its clamp to a stop for the hand."""
    m = Model('SM_Item_AngledGrip')
    m.fineness = 1.4
    foot_plate(m, 4.0)
    outline = rounded([(3.9, -0.9), (3.7, -2.3), (-1.5, -5.9), (-3.9, -5.9), (-3.6, -3.4), (-3.9, -0.9)], [0, 1.0, 1.4, 0.9, 1.6, 0], 4)
    hole = rounded([(-2.7, -1.9), (0.2, -1.9), (-2.4, -3.7)], 0.45, 3)
    faces = m.extrude(outline, -1.28, 1.28, POLYMER, 0, axis='y', holes=[hole], edge=[(0.0, 0.62), (0.16, 0.18), (0.60, 0.0)])
    faces.high.stipple(poly(rounded([(2.4, -2.0), (-1.4, -4.8), (-2.6, -5.0), (-2.2, -4.3), (1.2, -1.9)], 0.3, 2)), 0.17, 0.045)
    under = faces.wall(0.55, -0.83)
    under.ribs(rect(0.6, -0.9, under.high[0] - 0.6, 0.9, 0.2), 0.6, 0.12, 0, 0.55)
    return m


def tactical_stock():
    """A sliding stock lying on its side, its tube beside it: an open frame, a cheek rest, a rubber pad."""
    m = Model('SM_Item_TacticalStock')
    frame = rounded([(3.6, 4.6), (3.6, 0.2), (1.2, -0.4), (-4.8, -5.0), (-7.0, -7.2), (-9.6, -7.4), (-9.6, 5.2), (2.0, 5.2)], [0.8, 0.8, 1.4, 1.6, 0.8, 0.3, 0.3, 0.9], 3)
    hole = rounded([(-7.8, -0.6), (-1.6, -0.6), (-6.2, -4.6), (-7.8, -5.2)], [0.5, 0.7, 0.6, 0.4], 3)
    faces = m.extrude(frame, 0.45, 4.05, POLYMER, 0, holes=[hole], axis='z', edge=[(0.0, 0.62), (0.16, 0.18), (0.62, 0.0)])
    faces.high.cut(line([(-8.8, -6.6), (-8.8, 4.4)], 0.22), 0.07, 0.1).cut(line([(3.0, 1.0), (-8.0, 1.0)], 0.26), 0.07, 0.1).ribs(rect(-6.6, 1.9, 0.6, 4.2, 0.4), 0.7, 0.09, 0, 0.5).screw(2.3, 2.9, 0.40)
    m.lathe((14.0, 2.6, 2.25), -X, [(0.0, 0.0), (0.0, 1.30), (0.15, 1.45), (0.9, 1.45), (1.0, 1.36), (10.5, 1.36)], 18, BLACKENED)
    lever = m.box((-2.4, -1.3, 1.4), (2.0, -0.4, 3.1), BLACKENED, 0.14, axis='z', corner=0.3)
    lever.high.ribs(rect(-2.0, -1.2, 0.6, -0.5), 0.4, 0.06, 0)
    outline = rounded([(-9.5, 5.4), (-10.6, 5.2), (-11.0, 4.4), (-11.0, -7.0), (-10.6, -7.6), (-9.5, -7.6)], [0.1, 0.4, 0.8, 0.7, 0.3, 0.1], 3)
    butt = m.extrude(outline, 0.2, 4.3, RUBBER, 0.3, axis='z').wall(-1, 0)
    butt.ribs(rect(0.4, 0.5, butt.high[0] - 0.4, 4.0), 0.6, 0.10, 0, 0.6)
    return m


# ---------------------------------------------------------------------------------------------------------------------
# The supply box a fallen player leaves: 80 x 50 x 45, its lid shut.

def supply_box():
    m = Model('SM_Item_SupplyBox')
    under = (0.24, 0.25, 0.26)
    tub, cover = paint((0.262, 0.285, 0.232), 1.2, under=under), paint((0.240, 0.262, 0.212), 1.2, under=under)
    steel = Stuff('steel', (0.235, 0.24, 0.25), 1.4)
    amber = (0.86, 0.60, 0.14)
    x, y = 40.0, 25.0
    sides = m.extrude(rounded([(-x + 1.2, 3.2), (x - 1.2, 3.2), (x - 0.6, 35.4), (-x + 0.6, 35.4)], [2.4, 2.4, 0.3, 0.3], 3), -y + 1.0, y - 1.0, tub, 0, axis='y', edge=[(0.0, 1.0), (0.3, 0.3), (1.0, 0.0)], shared=False)
    for side in (sides.high, sides.low):
        flip = reads(side, sides)
        for a0, a1 in ((-32.5, -21.0), (21.0, 32.5)):
            side.cut(rect(a0, 6.5, a1, 26.0, 1.2), 0.7, 0.7).ribs(rect(a0 + 1.2, 8.0, a1 - 1.2, 24.5, 0.6), 3.3, 0.35, 90, 0.5)
        side.cut(rect(-18.5, 6.5, 18.5, 32.0, 1.2), 0.5, 0.6)
        side.text('SUPPLY', 0, 24.2, 6.6, STENCIL, worn=0.55, **flip).text('IV 0417   MAX 40 KG', 0, 16.6, 2.1, STENCIL, worn=0.55, **flip)
        hazard = rect(-16.0, 8.8, 16.0, 12.6, 0.2)
        for k in range(12):
            a = -18.0 + 3.2 * k
            stripe = poly([(a, 8.8), (a + 1.6, 8.8), (a + 5.4, 12.6), (a + 3.8, 12.6)])
            side.ink(lambda p, q, stripe=stripe: np.maximum(stripe(p, q), hazard(p, q)), amber, 1.0, 0.6)
    ends = m.extrude(rounded([(-y + 1.6, 3.4), (y - 1.6, 3.4), (y - 1.0, 35.4), (-y + 1.0, 35.4)], [2.0, 2.0, 0.3, 0.3], 3), -x + 0.4, x - 0.4, tub, 0.6, axis='x')
    ends.high.cut(rect(-13.0, 13.0, 13.0, 29.0, 1.4), 0.8, 0.6).shade(rect(-13.0, 24.0, 13.0, 29.0, 1.0), 0.4, 2.5)
    lid = m.extrude(rounded([(-x - 1.4, -y - 1.4), (x + 1.4, -y - 1.4), (x + 1.4, y + 1.4), (-x - 1.4, y + 1.4)], 3.0, 3), 36.2, 44.6, cover, 0, axis='z', edge=[(0.0, 1.6), (0.45, 0.5), (1.6, 0.0)], caps=(False, True))
    # An amber band round the lid and an amber panel on it: a player picks the crate out of dry grass from 15 m by them.
    signal = paint((0.88, 0.50, 0.09), 1.0, under=under)
    for wall in lid.walls:
        wall.lay(rect(wall.low[0] - 9, wall.low[1] + 0.6, wall.high[0] + 9, wall.high[1] - 0.6), signal)
    top = lid.high
    for a0, a1 in ((-36.5, -14.5), (14.5, 36.5)):
        top.lift(rect(a0, -21.0, a1, 21.0, 2.0), 0.7, 0.9).ribs(rect(a0 + 3.0, -17.5, a1 - 3.0, 17.5, 1.0), 5.0, 0.4, 0, 0.5)
    panel = rect(-11.5, -21.0, 11.5, 21.0, 2.0)
    top.lay(panel, signal).lift(panel, 0.7, 0.9).text('IV', 0.0, 0.0, 11.0, (0.13, 0.13, 0.12), worn=0.5, **ON_TOP)
    for b in (-13.2, 13.2):
        top.ink(rect(-9.5, b - 0.8, 9.5, b + 0.8, 0.1), (0.13, 0.13, 0.12), 1.0, 0.5)
    m.box((-x - 0.3, -y - 0.3, 35.0), (x + 0.3, y + 0.3, 36.4), RUBBER, 0.2, axis='z', corner=2.2, caps=(False, False))
    # A quarter of what is fixed to it, and its three mirrors: steel corners, their rivets, a toggle latch.
    first = m.mark()
    corner = [(x - 6.5, y + 0.1), (x - 0.7, y + 0.1), (x + 0.3, y - 0.9), (x + 0.3, y - 6.5), (x - 0.7, y - 6.5), (x - 0.7, y - 1.6), (x - 1.4, y - 0.9), (x - 6.5, y - 0.9)]
    m.extrude(corner, 1.2, 11.0, steel, 0.25, axis='z')
    m.extrude(corner, 27.0, 34.8, steel, 0.25, axis='z')
    for z in (6.0, 31.0):
        for sx, sy, direction in ((x - 4.6, y + 0.05, Y), (x + 0.25, y - 4.6, X)):
            m.lathe((sx, sy, z), direction, [(0.0, 0.85), (0.45, 0.55), (0.45, 0.0)], 8, steel, scale=0.7)
    latch = m.box((17.0, y - 0.6, 28.4), (22.0, y + 1.3, 37.2), steel, 0.3, axis='y', corner=0.6, caps=(False, True))
    latch.high.cut(rect(18.0, 29.6, 21.0, 33.4, 0.5), 0.4, 0.2).cut(line([(17.4, 34.6), (21.6, 34.6)], 0.3), 0.3, 0.1)
    m.box((17.6, y + 1.0, 35.4), (21.4, y + 2.4, 41.0), steel, 0.3, axis='y', corner=0.6, caps=(False, True))
    m.bar([(17.1, y + 1.7, 35.0), (21.9, y + 1.7, 35.0)], 0.55, 8, BARE)
    until = m.mark()
    for sx, sy in ((-1.0, 1.0), (1.0, -1.0), (-1.0, -1.0)):
        m.repeat(first, np.diag([sx, sy, 1.0]), until=until)
    # A handle on each end, two skids below.
    first = m.mark()
    for side in (-1, 1):
        m.box((x - 0.6, side * 9.0 - 1.4, 22.2), (x + 1.6, side * 9.0 + 1.4, 26.6), steel, 0.3, axis='x', corner=0.6, caps=(False, True))
    m.bar(bent([(x + 0.9, -9.0, 24.4), (x + 1.9, -8.6, 22.0), (x + 2.6, -6.0, 19.0), (x + 2.6, 6.0, 19.0), (x + 1.9, 8.6, 22.0), (x + 0.9, 9.0, 24.4)], 1), 0.95, 8, RUBBER)
    m.repeat(first, np.diag([-1.0, 1.0, 1.0]))
    first = m.mark()
    m.box((-34.0, 12.5, 0.0), (34.0, 18.5, 3.8), tub.but(color=(0.19, 0.20, 0.17)), 0.5, axis='x', corner=0.8)
    m.repeat(first, np.diag([1.0, -1.0, 1.0]))
    return m


ITEMS = {
    'ammo556': ammo556, 'ammo9': ammo9, 'ammo762': ammo762, 'ammo12': ammo12, 'ammo338': ammo338,
    'bandage': bandage, 'firstaid': first_aid, 'medkit': medkit, 'drink': energy_drink,
    'frag': frag, 'smoke': smoke, 'flash': flash, 'incendiary': incendiary,
    'helmet1': helmet1, 'helmet2': helmet2, 'helmet3': helmet3, 'vest1': vest1, 'vest2': vest2, 'vest3': vest3,
    'backpack1': backpack1, 'backpack2': backpack2, 'backpack3': backpack3,
    'reddot': red_dot, 'holo': holo, 'scope2': scope2, 'scope4': scope4, 'scope8': scope8, 'suppressor': suppressor,
    'mag': extended_mag, 'vgrip': vertical_grip, 'agrip': angled_grip, 'stock': tactical_stock, 'supply': supply_box,
}
WORN = {'vest1', 'vest2', 'vest3', 'backpack1', 'backpack2', 'backpack3'}
SIGHTS = {'reddot', 'holo', 'scope2', 'scope4', 'scope8'}


def look(pitch, yaw):
    p, y = np.radians(pitch), np.radians(yaw)
    return np.array([np.cos(p) * np.cos(y), np.cos(p) * np.sin(y), np.sin(p)])


def picture(name, folder, size=900):
    """The item as the interface shows it, and from another side (a sight from behind, as when aiming)."""
    from PIL import Image
    m = ITEMS[name]()
    low, high = m.bounds()
    sheet = Sheet(name, [m], 1024).bake(24)
    print('%s: %d triangles, %s to %s, %d charts, %.1f pixels a cm' % (name, m.triangles(), np.round(low, 1), np.round(high, 1), len(m.charts), sheet.density), flush=True)
    middle, reach = (low + high) / 2, np.linalg.norm(high - low) / 2
    out = Image.new('RGB', (size * 2, size))
    if name in WORN:
        # Stood up, turned a little from the camera.
        views = [(np.array([0.18, 0.52, 1.0]), (1, 0, 0), (0.8, 0.3, 0.8)), (np.array([0.45, -0.9, 0.7]), (1, 0, 0), (0.8, 0.3, 0.8))]
    else:
        views = [(-look(-26, -58), (0, 0, 1), (-0.5, 0.75, 0.75)), (-look(-20, 118) if name not in SIGHTS else -look(-6, 8), (0, 0, 1), (-0.5, -0.45, 0.75))]
    for i, (eye, up, sun) in enumerate(views):
        out.paste(render(sheet, m.name, middle + eye / np.linalg.norm(eye) * reach * 5, middle, size, size, fov=23, up=up, sun=sun, fine=2), (i * size, 0))
    out.save(os.path.join(folder, name + '.png'))


if __name__ == '__main__':
    if len(sys.argv) > 1:
        os.makedirs(sys.argv[1], exist_ok=True)
        for item in sys.argv[2:] or ITEMS:
            picture(item, sys.argv[1])
    else:
        fittings = SIGHTS | {'suppressor', 'mag', 'vgrip', 'agrip', 'stock'}
        sheets = {
            'Gear': [n for n in ITEMS if n.startswith(('vest', 'helmet'))],
            'Packs': [n for n in ITEMS if n.startswith('backpack')],
            'Fittings': [n for n in ITEMS if n in fittings],
            'Supply': ['supply'],
        }
        sheets['Small'] = [n for n in ITEMS if not any(n in names for names in sheets.values())]
        for title, names in sheets.items():
            models = [ITEMS[name]() for name in names]
            for model in models if title != 'Fittings' else []:
                # They lie on the ground: hardly anyone sees what is under them.
                model.favours = ((-Z, 0.3),)
            done = Sheet(title, models, 2048).bake(48)
            done.save()
            print('%s: %.1f pixels a cm; %s' % (title, done.density, ', '.join('%s %d' % (m.name, m.triangles()) for m in models)), flush=True)
