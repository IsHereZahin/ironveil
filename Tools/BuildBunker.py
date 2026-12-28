"""The aircraft bunker, modelled once for the game and for looking at it beforehand: portal and wing walls, hall, gate, the mound
with its rocks, watch tower, mast and fence, and the apron. Its measures stand in BunkerMeasures.py.

    python BuildBunker.py [folder to write to] [quick]

Written as one <piece>_<level>.piece for each of what is drawn at once (its look in brackets), level 0 near, 1 from 100 m, 2 from
250 m on:
    Shell [concrete]  portal and wing walls as one cast frame (BunkerFrame.py), hall, tower and boxes; its finish is drawn here too,
                      Bunker_cast_c.png (in its alpha what darkens upright faces: ties, joints, runs) and its relief Bunker_cast_n.png
    Gate [steel]      the four leaves and the wickets in the outer two, shut, on six bones (BONES)
    Works [steel]     mast, poles, rails, lamps, barriers, all by paint
    Wire [clear card] the mast's lattice, the fence, the crates and the grass at the frame's edges, on Bunker_wire.png, drawn here too
    Mound [turf], Rocks [the map's granite], Paving [apron: hall floor and apron], Strip [apron: for the pictures, no part of the asset]
    Glow [clear, added] the lamps' pools of light (glow)
A .piece is 'IVBP', int32 version, int32 corners, int32 triangles, then 20 float32 a corner, then the triangles (int32 x 3):
    position (cm) and normal, the way the texture's U runs, U and V (cm, V down), how far below the ledge the rain falls from (20000
    indoors; on the wing walls' raking tops how far down from the beam's landing) and how high over the ground (cm), a shade (tone, openness, run-off, 1 away from edges), a paint (BunkerCraft.PAINTS),
    how much lamp light lies there, and the bone (on Works' rods how thick they are there: the radius, cm).
That is what M_BD_Wall reads (IronveilMapWallArt.h) and two numbers more: a paint laid over the finish, which wears off with it, and
the hall's painted light. On the mound the shade is (dry, earth, stony, moss) and in place of the rain stands how far the concrete is (cm, to
400), on Rocks the shade is (tone, metres over the soil, 1, one number for each); on Wire U and V are its sheet's own. On the
paints 'old yellow' and 'old black' the last two shades say how far across its bar and how far up it a place lies (0 to 1).
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import BunkerMeasures as M  # noqa: E402
import GameMark  # noqa: E402
from BunkerCraft import COLUMNS, INDOORS, INSIDE, OPEN_AIR, PAINT, UP, Frame, Piece, Weather, lay_light, rain_on, unit  # noqa: E402
from BunkerFrame import frame, fringe, tuft  # noqa: E402
from BunkerSheets import CRATE_LID, CRATE_LONG, CRATE_SHORT, CRATE_V, FENCE_V, GRASS, LATTICE_V, POST_CARD, POST_U, WIRE_HIGH, WIRE_U, cast_sheet, wire_sheet  # noqa: E402
from BunkerSolids import FLOOR_DEEP, all_solids, check_solids, write_solids  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
#: The gate's bones: the leaves in the order of BunkerMeasures.leaf_places, then the wickets' doors in the right and the left outer leaf. The
#: importer (IronveilBunkerModel.cpp) has the same names in the same order.
BONES = ('LeafRightInner', 'LeafRightOuter', 'LeafLeftInner', 'LeafLeftOuter', 'WicketRight', 'WicketLeft')


# ---------------------------------------------------------------------------------------------------------------------
# The hall.

def hall(shell, level):
    """The lining behind the gate, the gate's slot and pockets, the ribs and what lies between them, and the back wall."""
    near = level == 0
    outline = [(s * y, z) for s, line in ((1, M.SECTION), (-1, M.SECTION[::-1])) for y, z in line]
    first_rib = M.RIB_FIRST + M.RIB_WIDE / 2
    if level == 2:
        # From far off a bare hall: the gate stands open for most of a match.
        lining(shell, outline, M.PORTAL_BACK, M.HALL_BACK, 1, 1)
        (jamb, kink), (soffit, ceiling) = M.SECTION[1], M.SECTION[2]
        for y0, z0, y1, z1 in ((jamb, 0, jamb, kink), (jamb, kink, soffit, ceiling)):
            shell.face((M.HALL_BACK, -y0, z0), (M.HALL_BACK, y0, z0), (M.HALL_BACK, y1, z1), (M.HALL_BACK, -y1, z1), (1, 0, 0), weather=INSIDE)
        return
    lining(shell, outline, M.POCKET_BACK, first_rib, 6 if near else 2, 2 if near else 1)
    slot(shell, near)
    ribs = [M.RIB_FIRST - k * M.RIB_EVERY for k in range(M.RIB_COUNT)] if near else []
    walls = [grown(point, M.RIB_DEEP) for point in outline]
    stops = [first_rib] + ribs + [M.HALL_BACK]
    for start, stop in zip(stops[:-1], stops[1:]):
        lining(shell, walls, start, stop, 4 if near else 2, 3 if near else 1)
    for at in ribs:
        low, high = at - M.RIB_WIDE / 2, at + M.RIB_WIDE / 2
        for inner0, inner1, outer0, outer1 in zip(outline[:-1], outline[1:], walls[:-1], walls[1:]):
            inward = (0, -(inner0[0] + inner1[0]), 6.0 - (inner0[1] + inner1[1]) / 2)
            # Upright, they have corners at the wall lamps' height, which catch their light.
            across = 4 if inner0[1] == inner1[1] else 3 if inner0[0] == inner1[0] else 1
            shell.face((high, *inner0), (high, *inner1), (low, *inner1), (low, *inner0), inward, (across, 1), weather=INSIDE)
            # Of its two sides the one toward the gate is seen from outside.
            shell.face((high, *inner0), (high, *inner1), (high, *outer1), (high, *outer0), (1, 0, 0), (across, 1), weather=INSIDE, tone=0.9)
            shell.face((low, *inner0), (low, *inner1), (low, *outer1), (low, *outer0), (-1, 0, 0), weather=INSIDE, tone=0.9)
    if near:
        for y in (-7.4, 0.0, 7.4):
            shell.box(Frame((0, y, 0)), (M.HALL_BACK, -0.17, M.SECTION[2, 1] + 0.12), (M.RIB_FIRST, 0.17, M.SECTION[2, 1] + M.RIB_DEEP), 'xXZ', cuts={2: (5, 1), 3: (5, 1), 4: (5, 1)}, weather=INSIDE, tone=0.92)
    back_wall(shell, walls, near)


def lining(shell, outline, start, stop, across, up):
    """Walls, haunches and ceiling between two places of the hall."""
    for (y0, z0), (y1, z1) in zip(outline[:-1], outline[1:]):
        parts = across if z0 == z1 else (up if min(z0, z1) < 1 else 1)
        shell.face((start, y0, z0), (start, y1, z1), (stop, y1, z1), (stop, y0, z0), (0, -(y0 + y1), 6.0 - (z0 + z1) / 2), (parts, 1), weather=INSIDE)


def slot(shell, near):
    """What the leaves run in: square up to over their tops, and at both sides a pocket as deep as a leaf is wide."""
    front, back, high = M.POCKET_FRONT, M.POCKET_BACK, M.LEAF_HIGH + 0.2
    (jamb, kink), (soffit, ceiling) = M.SECTION[1], M.SECTION[2]
    dark = dict(weather=INSIDE, tone=0.95, openness=0.9, blocks=False)
    shell.face((front, -jamb, high), (front, jamb, high), (back, jamb, high), (back, -jamb, high), (0, 0, -1), (2, 1), **dark)
    for x, way in ((front, -1), (back, 1)):
        shell.face((x, -soffit, ceiling), (x, soffit, ceiling), (x, jamb, high), (x, -jamb, high), (way, 0, 0), **dark)
        for s in (1, -1):
            shell.face((x, s * soffit, ceiling), (x, s * jamb, kink), (x, s * jamb, high), (x, s * jamb, high), (way, 0, 0), **dark)
            # The pocket's back is seen through the slit beside the shut gate, from far off too.
            if near or x == back:
                shell.face((x, s * jamb, 0), (x, s * M.POCKET_END, 0), (x, s * M.POCKET_END, high), (x, s * jamb, high), (way, 0, 0), **dark)
    for s in (1, -1):
        if near:
            shell.face((front, s * M.POCKET_END, 0), (back, s * M.POCKET_END, 0), (back, s * M.POCKET_END, high), (front, s * M.POCKET_END, high), (0, -s, 0), **dark)
            shell.face((front, s * jamb, high), (front, s * M.POCKET_END, high), (back, s * M.POCKET_END, high), (back, s * jamb, high), (0, 0, -1), **dark)
            # Through the slit beside the outer leaf one saw sunlit grass at its foot.
            shell.face((front, s * jamb, 0.006), (front, s * M.POCKET_END, 0.006), (back, s * M.POCKET_END, 0.006), (back, s * jamb, 0.006), UP, **dark)


def grown(point, by):
    """A place on the section moved out into the wall: to the side, up, or both."""
    y, z = point
    if z >= M.SECTION[2, 1]:
        return (y + np.sign(y) * by * 0.42, z + by)
    return (y + np.sign(y) * by, z + (by * 0.42 if z > 1 else 0.0))


def back_wall(shell, walls, near):
    x = M.HALL_BACK
    (y1, z1), (y2, z2) = walls[1], walls[2]
    door, half, high = float(M.PASSAGE[0, 1]), M.PASSAGE_HALF, M.PASSAGE_HIGH
    for a, b, low in ((-y1, door - half, 0), (door - half, door + half, high), (door + half, y1, 0)):
        cuts = (max(1, int((b - a) / 5)), 3) if near else (1, 1)
        shell.face((x, a, low), (x, b, low), (x, b, z1), (x, a, z1), (1, 0, 0), cuts, weather=INSIDE)
    shell.face((x, -y1, z1), (x, y1, z1), (x, y2, z2), (x, -y2, z2), (1, 0, 0), (5, 1) if near else (1, 1), weather=INSIDE)
    passage(shell, near)


#: The back way's last length by rings, from its door to its bend: how far along they lie, how light its concrete is there (over 1 where it makes up
#: for the shade that indoors takes the sky too), and how much of the lamps' light has come. So set the walls keep their brightness, and go from the
#: day's grey to the lamps' brown by the same step every metre. Floor and ceiling have LEVEL of that lightness; and on the floor, which sees more of
#: the sky than the earthy slab before it, a little of the lamps' light lies up to the door.
DAY_RINGS = np.array([(0.0, 1.3, 0.0), (0.2, 1.12, 0.11), (0.4, 1.1, 0.165), (0.6, 1.1, 0.205), (0.8, 1.1, 0.26), (1.0, 0.7, 0.9)])
LEVEL, FLOOR_LAMP = 0.8, 0.1
#: The walls that hold the turf beside the cutting before its door: how thick they are, and how high their outer end; how far over the turf at them
#: their edge stands, and how far from the cutting's middle the turf ends within them, and lies as the hill has it again (m).
CHEEK_THICK, CHEEK_ENDS, CHEEK_OVER = 0.75, 0.45, 0.07
CHEEK_IN, BANK = M.PASSAGE_HALF + CHEEK_THICK - 0.04, 3.4


def cheek_top():
    """How high these walls begin at the door: as the turf's cut edge behind them."""
    return float(M.ground(M.PASSAGE[-1, 0] + 0.4, M.PASSAGE[-1, 1])) + 0.2


def passage(shell, near):
    """The back way: from the door in the back wall round its bend, and the little head it comes out by."""
    line, half, high = M.PASSAGE, M.PASSAGE_HALF, M.PASSAGE_HIGH
    if near:
        left, right, sides = way_out(half)
        rain = dict(weather=INSIDE, tone=0.6, blocks=False)
        before = len(shell.rows)
        for k in range(len(line) - 1):
            # In the last length the day goes over into the lamps' light, corner by corner (dusk): cut once, the walls changed colour along one line.
            cuts = (len(DAY_RINGS) - 1, 1) if k == len(line) - 2 else (1, 1)
            for wall, s in ((left, -1), (right, 1)):
                shell.face((*wall[k], 0), (*wall[k + 1], 0), (*wall[k + 1], high), (*wall[k], high), (*(sides[k] * s), 0), cuts, **rain)
            for z, way in ((0.01, 1), (high, -1)):
                shell.face((*left[k], z), (*left[k + 1], z), (*right[k + 1], z), (*right[k], z), (0, 0, way), cuts, **rain)
        for rows in shell.rows[before:]:
            along = (rows[:, 0] - line[-1, 0]) / (line[-2, 0] - line[-1, 0])
            tone = np.interp(along, DAY_RINGS[:, 0], DAY_RINGS[:, 1]) * (LEVEL if abs(rows[0, 5]) > 0.5 else 1.0)
            rows[:, 13] = np.where(along < 1, tone, rows[:, 13])
    # The door it comes out by, set in the hill: a beam over it, and two cheek walls that hold the turf beside the cutting before it.
    place = Frame((*line[-1], 0))
    top, long, outer = cheek_top() + 0.1, M.CUTTING_LONG, half + CHEEK_THICK
    head = Weather(ledge=top)
    shell.box(place, (-0.35, -outer, high), (0.55, outer, top), 'X', 0.06 if near else 0, weather=head, stops=True)
    for s in (1, -1):
        a, b = sorted((s * half, s * outer))
        cheek = [place(x, y, z) for x, y, z in ((0.0, a, -0.4), (-long, a, -0.4), (-long, b, -0.4), (0.0, b, -0.4), (0.0, a, top - 0.1), (-long, a, CHEEK_ENDS), (-long, b, CHEEK_ENDS), (0.0, b, top - 0.1))]
        shell.solid(cheek, SIDED, (0, 5), weather=head, stops=True)
    # It begins under the passage's own floor: edge to edge with that, turf showed between them as a green thread.
    shell.face(place(0.06, -half, 0.0), place(0.06, half, 0.0), place(-long - 1.5, half, 0.02), place(-long - 1.5, -half, 0.02), UP, weather=head, tone=0.85, blocks=False)
    if not near:
        shell.face(place(-0.1, -half, 0), place(-0.1, half, 0), place(-0.1, half, high), place(-0.1, -half, high), (-1, 0, 0), paint='dark')


#: How far outside the hall's and the back way's linings their cloak runs (m).
CLOAK = 0.25


def cloak(shell, level):
    """
    What keeps the sun out of hall, pockets and back way: their outer skin, close round them in the earth, where nobody ever sees it. The turf
    itself throws no shadow (SaveBody in IronveilBunkerModel.cpp), or the whole hillside away from the sun lay as one black pit in the meadow.
    """
    def skin(a, b, c, d, out):
        shell.face(a, b, c, d, out, weather=INSIDE, tone=0.5, blocks=False)
        shell.buried.append((a, b, c, d))

    front, back, by = M.POCKET_FRONT + 0.1, M.HALL_BACK - M.RIB_DEEP, M.RIB_DEEP + 0.2
    (jamb, kink), (soffit, ceiling) = M.SECTION[1], M.SECTION[2]
    wall, bend, top, crown = jamb + by, kink + by, ceiling + by, soffit + by
    for s in (1, -1):
        skin((front, s * wall, 0), (back, s * wall, 0), (back, s * wall, bend), (front, s * wall, bend), (0, s, 0))
        skin((front, s * wall, bend), (back, s * wall, bend), (back, s * crown, top), (front, s * crown, top), (0, s, 1))
    skin((front, -crown, top), (back, -crown, top), (back, crown, top), (front, crown, top), UP)
    # Near by the way out behind goes through it.
    door, half, high = float(M.PASSAGE[0, 1]), M.PASSAGE_HALF + CLOAK, M.PASSAGE_HIGH + CLOAK
    for a, b, low in ((-wall, door - half, 0), (door - half, door + half, high), (door + half, wall, 0)) if level == 0 else ((-wall, wall, 0),):
        skin((back, a, low), (back, b, low), (back, b, bend), (back, a, bend), (-1, 0, 0))
    skin((back, -wall, bend), (back, wall, bend), (back, crown, top), (back, -crown, top), (-1, 0, 0))
    if level == 2:
        return
    behind, end, over = M.POCKET_BACK - 0.1, M.POCKET_END + 0.1, M.LEAF_HIGH + 0.23
    for s in (1, -1):
        inner, outer = s * (jamb + 0.05), s * end
        skin((front, s * soffit, over), (behind, s * soffit, over), (behind, outer, over), (front, outer, over), UP)
        skin((front, outer, 0), (behind, outer, 0), (behind, outer, over), (front, outer, over), (0, s, 0))
        if level == 0:
            for x, way in ((front, 1), (behind, -1)):
                skin((x, inner, 0), (x, outer, 0), (x, outer, over), (x, inner, over), (way, 0, 0))
    if level == 0:
        left, right, sides = way_out(half)
        # It ends within the beam over the door behind.
        for edge in (left, right):
            edge[-1, 0] += 0.5
        for k, side in enumerate(sides):
            for edge, s in ((left, 1), (right, -1)):
                skin((*edge[k], 0), (*edge[k + 1], 0), (*edge[k + 1], high), (*edge[k], high), (*(side * s), 0))
            skin((*left[k], high), (*left[k + 1], high), (*right[k + 1], high), (*right[k], high), UP)


def way_out(half):
    """The back way's left and right edge on the plan, so far from its middle, and the way to the left along each of its lengths."""
    line = M.PASSAGE
    ways = [unit(b - a) for a, b in zip(line[:-1], line[1:])]
    sides = [np.array([-w[1], w[0]]) for w in ways]
    turned = [sides[0]] + [a + b for a, b in zip(sides[:-1], sides[1:])] + [sides[-1]]
    left, right = (np.array([p + s * half * n for p, n in zip(line, turned)]) for s in (1, -1))
    return left, right, sides


#: The faces of a body given by its foot's four corners in order and then its top's four.
SIDED = [(0, 1, 2, 3), (4, 5, 6, 7), (0, 1, 5, 4), (3, 2, 6, 7), (1, 2, 6, 5), (0, 3, 7, 4)]
SQUARE = ((-1, -1), (1, -1), (1, 1), (-1, 1))


# ---------------------------------------------------------------------------------------------------------------------
# The watch tower and the low boxes.

#: How light the tower's, the boxes' and the barriers' concrete is: the frame's own front (BunkerFrame.TONE).
CAST_TONE = 0.77
#: And what stands in the tower's open gallery from far off.
GALLERY_TONE = 0.38


def tower(shell, works, level):
    """A battered block with a railed roof on posts over a low parapet, a stair up its rear, a searchlight on its front corner."""
    near = level == 0
    base = float(M.ground(*M.TOWER)) - 0.1
    place = Frame((*M.TOWER, base), M.TOWER_TURN)
    foot, top, high, deep = M.TOWER_SIDE / 2, M.TOWER_SIDE / 2 - 0.3, M.TOWER_WALL, M.TOWER_DEEP
    chamfer = 0.07 if near else 0.0
    stands = Weather(ledge=base + high, ground=M.ground)
    cast = dict(paint='cast', tone=CAST_TONE)
    shell.feet += [('tower', place(x * foot, y * foot, -deep)) for x, y in SQUARE]
    if level == 2:
        shell.box(place, (-foot, -foot, -deep), (foot, foot, high), 'z', weather=stands, **cast)
        shell.box(place, (-foot, -foot, high + 2.4), (foot, foot, high + 2.9), '', weather=stands, **cast)
        # The gallery is open to all sides: what of it is seen from far off is half in the shade and half the day behind it.
        shell.box(place, (-1.9, -1.9, high), (1.9, 1.9, high + 2.4), 'zZ', paint='cast', tone=GALLERY_TONE, weather=stands)
        return
    body = [place(x * h, y * h, z) for z, h in ((-deep, top + 0.145 * (high + deep)), (high, top)) for x, y in SQUARE]
    shell.solid(body, SIDED, (0,), chamfer, cuts={k: (1, 3) for k in (2, 3, 4, 5)} if near else None, weather=stands, stops=True, **cast)
    shell.box(place, (-top - 0.12, -top - 0.12, high), (top + 0.12, top + 0.12, high + 0.18), '', 0.04 if near else 0, weather=stands, stops=True, **cast)
    floor = high + 0.18
    under = floor + 2.3
    roof = Weather(ledge=base + under, ground=base + floor)
    if near:
        for turn in range(4):
            side = Frame(place.at, M.TOWER_TURN + turn * np.pi / 2)
            # The stair comes up at the rear side's end.
            for y0, y1 in (((-0.75, 2.3),) if turn == 2 else ((-2.3, 2.3),)):
                shell.box(side, (2.06, y0, floor), (2.3, y1, floor + 0.95), 'z', weather=roof, stops=True, **cast)
            for y in (-2.15, 0.0):
                shell.box(side, (1.96, y - 0.16, floor + 0.95), (2.32, y + 0.16, under), 'zZ', weather=roof, stops=True, **cast)
            railing(works, side, 2.65, under + 0.5, 0.85)
            # Round the gallery outside the parapet too, but for the stair's head, beside which it ends at a post.
            first = -0.75 if turn == 2 else None
            railing(works, side, 2.72, floor, RAIL_HIGH, first, turn == 1)
            works.rails.append([side(x, y, z) for x in (2.69, 2.75) for y in (first or -2.72, 2.72) for z in (floor, floor + RAIL_HIGH)])
        stair(shell, works, Frame(place.at, M.TOWER_TURN + np.pi), high, floor, stands)
        light = Frame(place(2.3, 2.1, under + 0.5), M.TOWER_TURN - 0.25)
        works.rod(light(0, 0, 0), light(0, 0, 1.0), 0.05, 4)
        # A drum that widens to its glass.
        works.rod(light(-0.28, 0, 1.22), light(0.34, 0, 1.22), 0.21, 6, 0.30, paint='olive', caps=True)
        works.face(*(light(0.352, y * 0.18, 1.22 + z * 0.18) for y, z in SQUARE), light.way(1, 0, 0), paint='warm', blocks=False)
    else:
        shell.box(place, (-2.3, -2.3, floor), (2.3, 2.3, floor + 0.95), 'z', weather=roof, **cast)
        shell.box(place, (-2.1, -2.1, floor + 0.95), (2.1, 2.1, under), 'zZ', paint='cast', tone=GALLERY_TONE, weather=roof)
    shell.box(place, (-2.95, -2.95, under), (2.95, 2.95, under + 0.5), '', chamfer, weather=Weather(ledge=base + under + 0.5, ground=base + floor), stops=True, **cast)


#: The gallery's and the stair's rails, and how long the landing at the stair's head is (m).
RAIL_HIGH, LANDING = 0.9, 1.3


def stair(shell, works, side, high, floor, weather):
    """Steps up a side of the tower, on a solid flank, to a gap in the parapet; a rail on their open side and round the landing at their head."""
    out, wide, start, stop, count = M.TOWER_SIDE / 2, 1.1, 2.2, -1.6, 8
    more = dict(weather=weather, paint='cast', tone=CAST_TONE)
    ys, zs = np.linspace(start, stop, count + 1), np.linspace(0.0, floor, count + 1)
    for k in range(count):
        a, b, low, z = ys[k], ys[k + 1], zs[k], zs[k + 1]
        shell.face(side(out - 0.4, a, low), side(out + wide, a, low), side(out + wide, a, z), side(out - 0.4, a, z), side.way(0, 1, 0), blocks=False, **more)
        shell.face(side(out - 0.4, a, z), side(out + wide, a, z), side(out + wide, b, z), side(out - 0.4, b, z), UP, blocks=False, **more)
    shell.face(side(out + wide, start, -M.TOWER_DEEP), side(out + wide, stop, -M.TOWER_DEEP), side(out + wide, stop, floor), side(out + wide, start, 0.0), side.way(1, 0, 0), **more)
    shell.box(side, (2.3, stop - LANDING, -M.TOWER_DEEP), (out + wide, stop, floor), 'zx', stops=True, **more)
    # On the flank's outer face, so that the steps keep their whole width; it stops players alone, as the gallery's does.
    edge, end = out + wide + 0.04, stop - LANDING - 0.04
    line = [np.array(side(*p)) for p in ((edge, start - 0.25, 0.25), (edge, stop, floor), (edge, end, floor), (M.TOWER_SIDE / 2 - 0.28, end, floor))]
    for a, b in zip(line[:-1], line[1:]):
        for z in (RAIL_HIGH, RAIL_HIGH / 2):
            works.rod(a + UP * z, b + UP * z, 0.03, 3)
        across = unit(np.cross(b - a, UP)) * 0.03
        works.rails.append([p + UP * z + across * s for p in (a, b) for z in (-0.2, RAIL_HIGH) for s in (1, -1)])
    for foot in (line[0], (line[0] + line[1]) / 2, line[1], line[2]):
        works.rod(foot - UP * 0.2, foot + UP * RAIL_HIGH, 0.03, 3)
    # Walked as a ramp from half a step before its foot.
    ahead = (start - stop) / count / 2
    shell.stops.append([side(x, y, z) for x in (out - 0.4, out + wide) for y, z in ((start + ahead, -M.TOWER_DEEP), (start + ahead, 0.0), (stop, floor), (stop, -M.TOWER_DEEP))])


def railing(works, side, out, floor, high, start=None, ends=False):
    """One side of a square of rails, or what is left of it from `start` on. The next side brings the post at its far end, unless it `ends` there."""
    first = -out if start is None else start
    for z in (high, high * 0.5):
        works.rod(side(out, first, floor + z), side(out, out, floor + z), 0.03, 3)
    for y in ((-out, -out / 3, out / 3) if start is None else (first, out / 3)) + ((out,) if ends else ()):
        works.rod(side(out, y, floor), side(out, y, floor + high), 0.03, 3)


#: How broad the slope is that sheds the rain round a box's top.
BOX_BEVEL = 0.3


def boxes(shell, level):
    """The low concrete boxes on the crest: the hall's air goes in and out by them."""
    long, deep, high = M.BOX[0] / 2, M.BOX[1] / 2, M.BOX[2]
    for at, turn in M.BOXES:
        base = float(M.ground(*at)) - 0.1
        place = Frame((*at, base), turn)
        more = dict(weather=Weather(ledge=base + high, ground=M.ground), paint='cast')
        tiers = [[place(x * (long + out), y * (deep + out), z) for x, y in SQUARE] for z, out in ((-M.BOX_DEEP, 0.0), (high - BOX_BEVEL, 0.0), (high, -BOX_BEVEL))]
        shell.feet += [('box', corner) for corner in tiers[0]]
        shell.solid(tiers[0] + tiers[1], SIDED, (0, 1), cuts={k: (1, 3) for k in (2, 3, 4, 5)} if level == 0 else None, tone=CAST_TONE, **more)
        shell.solid(tiers[1] + tiers[2], SIDED, (0,), tone=CAST_TONE * 1.1, **more)
        shell.stops.append(np.concatenate(tiers))
        if level < 2:
            # Air holes under a little hood: a wide one in the long side toward the apron, a smaller one in the end.
            for way, half, wide in ((np.pi / 2, deep, 0.95), (0, long, 0.5)):
                side = Frame(place.at, turn + way)
                x = half + 0.012
                shell.face(side(x, -wide, 0.6), side(x, wide, 0.6), side(x, wide, 1.15), side(x, -wide, 1.15), side.way(1, 0, 0), paint='dark', blocks=False)
                if level == 0:
                    shell.box(side, (x - 0.1, -wide - 0.15, 1.15), (x + 0.16, wide + 0.15, 1.27), 'x', tone=CAST_TONE, **more)


# ---------------------------------------------------------------------------------------------------------------------
# The gate.

def gate(piece, level):
    """The four leaves, shut, each on its own bone."""
    for bone, (sign, first, _, plane) in enumerate(M.leaf_places(0.0)):
        piece.bone = bone
        # In a leaf's own space x runs out of the gate and u from the opening's middle to its side.
        place = Frame((plane, sign * first, 0), axes=[(1, 0, 0), (0, sign, 0), (0, 0, 1)])
        before = len(piece.rows)
        leaf(piece, place, sign, first > 0, level)
        for rows in piece.rows[before:]:
            # All behind its middle plane stands in the hall's light, and nothing before it does because it looks down.
            behind = rows[:, 0] < plane - 1e-3
            rows[behind, 11] = INDOORS / 100
            rows[~behind & (rows[:, 5] < -0.6), 11] = 4.0
    piece.bone = 0


#: What closes a leaf's outer edge: how far the outer one's stands off the pocket's front, and how far the middle one's reaches past the edge of
#: its neighbour's frame and lies beside both leaves' ends (m). Standing off that one too, and edge to edge with its own leaf, it left a bright
#: hairline up the whole gate.
SEAL_FREE, SEAL_LAPS, SEAL_OUT = 0.012, 0.03, 0.01
#: A leaf from its middle plane out: where its skin lies and how far the frame stands before that; its foot, in the floor by a finger's breadth, for
#: a slit under it flickered as a line of dashes; its rails, stiles, girders and ribs.
SKIN, PROUD, FOOT = 0.06, M.LEAF_THICK / 2, -0.01
RAIL, STILE, GIRDERS, GIRDER = 0.74, 0.4, (3.5, 7.05), 0.2
RIBS = np.linspace(STILE, M.LEAF_WIDE - STILE, 8)[1:-1]
#: How broad the wicket's yellow frame is.
WICKET_FRAME = 0.12


def leaf(piece, place, sign, outer, level):
    """
    One leaf: a steel skin in a frame of channels, upright ribs behind two girders, wheels in boxes at its foot and a band of stripes there.
    The middle ones carry arrows of stripes up the edge they meet with, the lock's bolts and a board; the outer ones have the wicket.
    """
    wide, high = M.LEAF_WIDE, M.LEAF_HIGH
    rain = Weather(ledge=high)
    near = level == 0

    def flat(u0, u1, z0, z1, x, side=1, **more):
        """A stretch of an upright plane, at x before (or behind) the middle one."""
        piece.face(place(side * x, u0, z0), place(side * x, u1, z0), place(side * x, u1, z1), place(side * x, u0, z1), (side, 0, 0), weather=rain, blocks=False, **more)

    def bar(u0, u1, z0, z1, side=1, out=PROUD, hidden='', **more):
        """A bar on the skin, seen from its front and the sides not hidden."""
        x0, x1 = sorted((side * SKIN, side * out))
        piece.box(place, (x0, u0, z0), (x1, u1, z1), ('x' if side > 0 else 'X') + hidden, weather=rain, **more)

    paint = dict(paint='gate')
    if level == 2:
        flat(0, wide, FOOT, high, PROUD, **paint)
        if not outer:
            # It stops short of the leaf's end, which stands in one plane with the hall's wall while the gate is open.
            flat(0.2, 1.2, FOOT, high, PROUD + 0.03, paint='yellow', tone=0.7)
        return
    door = [y - M.LEAF_WIDE for y in M.WICKET['y']] if outer else None
    for side in (1, -1) if near else (1,):
        # Its rear, seen from the hall alone, has the same bars without their lesser sides.
        plain = 'yYzZ' if side < 0 or not near else ''
        cuts = (3, 3) if near and side > 0 else (2, 1)
        # Nothing of the leaf crosses the wicket's doorway, neither skin nor rail.
        beside = ((0, door[0] - WICKET_FRAME), (door[1] + WICKET_FRAME, wide)) if door else ((0, wide),)
        if door:
            head = M.WICKET['high'] + WICKET_FRAME
            for u0, u1 in beside:
                flat(u0, u1, FOOT, head, SKIN, side, openness=0.8, **paint)
            flat(0, wide, head, high, SKIN, side, cuts=cuts, openness=0.8, **paint)
        else:
            flat(0, wide, FOOT, high, SKIN, side, cuts=cuts, openness=0.8, **paint)
        for u0, u1 in beside:
            bar(u0, u1, FOOT, FOOT + RAIL, side, hidden=plain or 'yYz', **paint)
        bar(0, wide, high - 0.45, high, side, hidden=plain or 'yYZ', **paint)
        for u0, u1, hide in ((0, STILE, 'yzZ'), (wide - STILE, wide, 'YzZ')):
            bar(u0, u1, FOOT + RAIL, high - 0.45, side, hidden=plain or hide, **paint)
        for z in GIRDERS:
            bar(0.02, wide - 0.02, z - GIRDER, z + GIRDER, side, PROUD + 0.05, 'yY' + ('z' if plain else ''), **paint)
        for u in RIBS if side > 0 else RIBS[1::2]:
            foot = M.WICKET['high'] + 0.3 if door and door[0] - 0.3 < u < door[1] + 0.3 else FOOT + RAIL
            for z0, z1 in ((foot, GIRDERS[0] - GIRDER), (GIRDERS[0] + GIRDER, GIRDERS[1] - GIRDER), (GIRDERS[1] + GIRDER, high - 0.45)) if near and side > 0 else ((foot, high - 0.45),):
                bar(u - 0.09, u + 0.09, z0, z1, side, PROUD - 0.02, 'zZ', **paint)
    for u, way in ((0.0, -1), (wide, 1)):
        # Shut, an outer leaf's ends are seen from the hall alone: its neighbour stands before the one, the wall before the other.
        piece.face(place(-PROUD, u, FOOT), place(PROUD, u, FOOT), place(PROUD, u, high), place(-PROUD, u, high), place.way(0, way, 0), weather=INSIDE if outer else rain, blocks=False, **paint)
    seal(piece, place, sign, outer, rain)
    foot_stripes(piece, place, rain, door, near)
    if outer:
        wicket(piece, place, sign, door, rain, near)
        return
    arrows(piece, place, high, near)
    board(piece, place, sign, rain, near)


def seal(piece, place, sign, outer, rain):
    """
    A steel strip up a leaf's outer edge, which goes with it: on the outer leaves it closes the pocket's mouth beside the jamb, on the middle
    ones the gap before the outer leaf, through which one would see the hall's lamps.
    """
    wide, high = M.LEAF_WIDE, M.LEAF_HIGH
    if outer:
        u, x0, x1, ways = wide + 0.10, 0.0, M.POCKET_FRONT - M.GATE_BACK - SEAL_FREE, (-1,)
    else:
        u, x0, x1, ways = wide + SEAL_OUT, PROUD - (M.GATE_FRONT - M.GATE_BACK) - SEAL_LAPS, PROUD - 0.01, (1, -1)
    for way in ways:
        # Its side toward the gate's middle ends what is seen past the leaf from the hall.
        piece.face(place(x0, u, FOOT), place(x1, u, FOOT), place(x1, u, high), place(x0, u, high), place.way(0, way, 0), paint='gate', weather=rain if way > 0 else INSIDE, blocks=False)


def foot_stripes(piece, place, rain, door, near):
    """The band along the foot, and the wheels' boxes on it."""
    wide, x = M.LEAF_WIDE, PROUD + 0.012
    z0, z1, count = FOOT + 0.06, FOOT + RAIL - 0.08, 12 if near else 6
    step = wide / count
    for k in range(count):
        for paint, a, b in (('yellow', k, k + 0.5), ('black', k + 0.5, k + 1)):
            low, high = (np.clip([a * step - lean, b * step - lean], 0, wide) for lean in (0.0, 0.42))
            if door and low[1] > door[0] - WICKET_FRAME and high[0] < door[1] + WICKET_FRAME:
                continue
            piece.face(place(x, low[0], z0), place(x, low[1], z0), place(x, high[1], z1), place(x, high[0], z1), place.way(1, 0, 0), paint=paint, weather=rain, blocks=False)
    if near:
        for u in (1.3, wide - 1.3):
            piece.box(place, (PROUD, u - 0.45, FOOT), (PROUD + 0.14, u + 0.45, FOOT + 0.52), 'xz', 0.03, weather=rain, paint='black')


def arrows(piece, place, high, near):
    """Up the edge where two leaves meet: stripes that make arrows with the other leaf's, on a plate flush with the frame; the lock's bolts."""
    wide, tall, bars = 1.25, 0.86, 11
    rain = Weather(ledge=high)
    low, top = FOOT + RAIL, high - 0.45
    x = PROUD + 0.03
    piece.box(place, (SKIN, 0.0, low), (x, wide, top), 'xyzZ', paint='gate', weather=rain)
    for k in range(bars + 2):
        z = low + (k - 1) * tall
        ring = [(0.0, z), (wide, z - 0.8), (wide, z + tall - 0.8), (0.0, z + tall)]
        ring = [(u, np.clip(v, low, top)) for u, v in ring]
        piece.face(*(place(x + 0.012, u, v) for u, v in ring), place.way(1, 0, 0), paint='yellow' if k % 2 else 'black', weather=rain, blocks=False)
    if near:
        for z in (1.75, 5.3, 8.6):
            # Flat enough to go into the pocket with the leaf.
            piece.box(place, (x, 0.16, z - 0.26), (x + 0.08, 0.98, z + 0.26), 'x', 0.02, tone=0.62, weather=Weather(ledge=z + 0.26))
            piece.rod(place(x + 0.04, -0.02, z), place(x + 0.04, 0.18, z), 0.045, 6, tone=1.0, weather=rain)


def board(piece, place, sign, rain, near):
    """A plate bolted over the ribs of a middle leaf: on the viewer's left the bunker's number, on the other the game's mark."""
    middle, z, half, tall = 4.85, 5.28, 1.6, 1.12
    x = PROUD + 0.05
    if near:
        piece.box(place, (SKIN, middle - half, z - tall), (x, middle + half, z + tall), 'x', 0.03, paint='slate', weather=rain)
    else:
        piece.face(*(place(x, middle + a * half, z + b * tall) for a, b in SQUARE), (1, 0, 0), paint='slate', weather=rain, blocks=False)
    lift = x + (0.012 if near else 0.04)
    # Seen from outside the left leaf's own U runs to the reader's left.
    on = lambda a, b: place(lift, middle - sign * a, z + b)  # noqa: E731
    more = dict(out=(1, 0, 0), weather=rain)
    if sign < 0:
        shape(piece, on, mark_shapes(0.88), paint='mint', **more)
    else:
        number(piece, on, 1.44, paint='white', **more)


def shape(piece, place, rings, **more):
    """Flat four-cornered shapes on a surface given by a function of two lengths."""
    for corners in rings:
        piece.face(*(place(*corner) for corner in corners), blocks=False, **more)


def band_of(ring, inner):
    """The band between two rings of as many corners, as four-cornered shapes."""
    return [(ring[k - 1], ring[k], inner[k], inner[k - 1]) for k in range(len(ring))]


def mark_shapes(half):
    """The game's mark, half to each side, by the measures the aircraft's paint takes it from (GameMark.py): an eight-cornered rim and two chevrons."""
    ring = lambda size, cut: [(cut, -size), (size, -cut), (size, cut), (cut, size), (-cut, size), (-size, cut), (-size, -cut), (-cut, -size)]  # noqa: E731
    rim, straight = GameMark.RIM * half, (1 - GameMark.CORNER) * half
    shapes = band_of(ring(half, straight), ring(half - rim, straight - rim * (np.sqrt(2) - 1)))
    wide, high = GameMark.CHEVRON_WIDE * half, GameMark.CHEVRON_HIGH * half
    broad = GameMark.CHEVRON_BROAD * half / 2 * np.hypot(wide, high) / wide
    for at in GameMark.CHEVRONS_AT:
        for s in (1, -1):
            shapes.append([(0, at * half - broad), (s * wide, at * half + high - broad), (s * wide, at * half + high + broad), (0, at * half + broad)])
    return shapes


#: The numerals 0 and 1 as GameMark.LETTERS has them, in shares of a capital's height, from the middle of both together: the outer and the
#: inner ring's reach of the 0 (left, right, low, high) and how round their corners are; the 1's stem and its flag.
ZERO = (((-0.533, 0.089, -0.516, 0.514), 0.27), ((-0.331, -0.113, -0.343, 0.340), 0.10))
ONE = (((0.331, -0.5), (0.533, -0.5), (0.533, 0.5), (0.331, 0.5)), ((0.331, 0.5), (0.174, 0.417), (0.197, 0.280), (0.331, 0.346)))


def number(piece, place, high, **more):
    """The bunker's number, 01, in the letters of the aircraft's."""
    rings = []
    for (left, right, low, top), turn in ZERO:
        ring = []
        for k, (x, y) in enumerate(((right - turn, top - turn), (left + turn, top - turn), (left + turn, low + turn), (right - turn, low + turn))):
            ring += [((x + turn * np.cos(t)) * high, (y + turn * np.sin(t)) * high) for t in (k + np.array([0.0, 0.5, 1.0])) * np.pi / 2]
        rings.append(ring)
    shape(piece, place, band_of(*rings) + [[(x * high, y * high) for x, y in ring] for ring in ONE], **more)


def wicket(piece, place, sign, door, rain, near):
    """
    The door for one in an outer leaf, flush and shut: a yellow frame, a lamp over it; the door itself on a bone of its own. From far off all
    of it is flat.
    """
    u0, u1 = door
    high, wide = M.WICKET['high'], WICKET_FRAME
    door_bone = BONES.index('WicketRight' if sign > 0 else 'WicketLeft')
    frame_ = ((u0 - wide, u0, FOOT, high + wide, 'z'), (u1, u1 + wide, FOOT, high + wide, 'z'), (u0, u1, high, high + wide, 'yY'))
    if not near:
        flat = lambda a, b, low, top, x, **more: piece.face(place(x, a, low), place(x, b, low), place(x, b, top), place(x, a, top), (1, 0, 0), weather=rain, blocks=False, **more)  # noqa: E731
        for a, b, low, top, _ in frame_:
            flat(a, b, low, top, PROUD + 0.03, paint='yellow')
        body, piece.bone = piece.bone, door_bone
        flat(u0, u1, FOOT, high, 0.1, tone=0.95)
        piece.bone = body
        return
    for a, b, low, top, hide in frame_:
        # In two parts, which meet at the door's rear: the one stands in the hall's light, the other out of doors.
        piece.box(place, (-0.05, a, low), (PROUD + 0.03, b, top), hide + 'x', paint='yellow', weather=rain)
        piece.box(place, (-PROUD, a, low), (-0.05, b, top), hide + 'XZ', paint='yellow', weather=rain)
    piece.box(place, (SKIN, u0 + 0.35, high + 0.22), (PROUD + 0.1, u1 - 0.35, high + 0.4), 'x', paint='black', weather=rain)
    piece.face(place(PROUD + 0.108, u0 + 0.4, high + 0.25), place(PROUD + 0.108, u1 - 0.4, high + 0.25), place(PROUD + 0.108, u1 - 0.4, high + 0.37), place(PROUD + 0.108, u0 + 0.4, high + 0.37), (1, 0, 0), paint='warm', blocks=False)
    body, piece.bone = piece.bone, door_bone
    piece.box(place, (-0.05, u0, FOOT), (0.1, u1, high), 'yYzZ', weather=rain, tone=0.95)
    for z in (0.75, 1.75):
        piece.box(place, (0.1, u0 + 0.14, z - 0.3), (0.13, u1 - 0.14, z + 0.3), 'x', tone=0.85, weather=rain)
    piece.box(place, (0.1, u0 + 0.08, 1.05), (0.2, u0 + 0.16, 1.4), 'x', paint='black', weather=rain)
    piece.bone = body


# ---------------------------------------------------------------------------------------------------------------------
# Steel and small things.

def card(wire, a, b, c, d, u, v, out):
    """A clear card by its corners, a to b along the sheet's U."""
    points = np.array([a, b, c, d], float)
    wire.add(points, out, unit(points[1] - points[0]), [(u[0], v[0]), (u[1], v[0]), (u[1], v[1]), (u[0], v[1])], rain_on(points, OPEN_AIR), (1, 1, 1, 1), 0, [(0, 1, 2), (0, 2, 3)], out)


def mast(works, wire, level):
    """The lattice mast: four legs, its lattice on cards, two platforms, two dishes, a whip and a red lamp on top."""
    base = float(M.ground(*M.MAST)) - 0.1
    turn = np.radians(20.0)
    place = Frame((*M.MAST, base), turn)
    waist, top, tip = 7.8, 11.4, M.MAST_HIGH
    size = lambda z: np.interp(z, [-M.MAST_DEEP, waist, top], [1.6, 0.62, 0.58])  # noqa: E731
    stops = [-M.MAST_DEEP, waist, top]
    if level == 2:
        works.rod(place(0, 0, -M.MAST_DEEP), place(0, 0, tip), 0.55, 3, 0.2)
        works.feet += [('mast', place(x * 0.55, y * 0.55, -M.MAST_DEEP)) for x, y in SQUARE]
        return
    works.feet += [('mast', place(x * size(stops[0]), y * size(stops[0]), stops[0])) for x, y in SQUARE]
    for x, y in SQUARE:
        for low, high in zip(stops[:-1], stops[1:]):
            works.rod(place(x * size(low), y * size(low), low), place(x * size(high), y * size(high), high), 0.075, 3)
            works.stops.append([place(x * size(z) + a * 0.075, y * size(z) + b * 0.075, z) for z in (low, high) for a, b in SQUARE])
    # Between its legs shots go through, no player does.
    works.rails.append([place(x * size(z), y * size(z), z) for z in (-0.9, 3.0) for x, y in SQUARE])
    bays = [-0.9, 3.0, 5.7, waist, 9.6, top] if level == 0 else [-0.9, waist, top]
    for low, high in zip(bays[:-1], bays[1:]):
        for k in range(4):
            (x0, y0), (x1, y1) = SQUARE[k], SQUARE[(k + 1) % 4]
            a, b = size(low), size(high)
            repeat = 1.0 if level == 0 else round((high - low) / 2.4)
            card(wire, place(x0 * a, y0 * a, low), place(x0 * b, y0 * b, high), place(x1 * b, y1 * b, high), place(x1 * a, y1 * a, low), (0, repeat), LATTICE_V, place.way(x0 + x1, y0 + y1, 0))
    works.rod(place(0, 0, top - 0.3), place(0, 0, tip), 0.06, 3, 0.025)
    for z in (waist, top):
        works.box(place, (-0.85, -0.85, z), (0.85, 0.85, z + 0.07), tone=0.8)
    # As in the second picture: the large dish high on the right, a small one at the waist on the left.
    for z, way, out, radius in ((10.7, -62.0, 0.95, 1.0), (8.5, 74.0, 0.95, 0.66)):
        dish(works, place(0, 0, z), np.radians(way), out, radius, level == 0)
    works.box(place, (-0.09, -0.09, tip - 0.1), (0.09, 0.09, tip + 0.12), 'z', paint='glow')


def dish(works, at, turn, out, radius, near):
    """A round dish on a bracket: a bowl, and its slightly domed white cover before it."""
    frame = Frame(at, turn)
    works.rod(frame(0.4, 0, 0), frame(out, 0, 0), 0.07, 3)
    sides, rings = (12, (1.0, 0.6)) if near else (6, (1.0,))
    around = np.arange(sides) * 2 * np.pi / sides
    circle = np.column_stack([np.zeros(sides), np.cos(around), np.sin(around)])
    # Depth from the rim's plane by the share of the radius: how far the bowl goes back and the cover comes forward there.
    for way, deep, shares, tone in ((-1, 0.42, rings, 0.72), (1, 0.12, (1.0,), 1.0)):
        places = np.concatenate([circle * share * radius + (way * deep * radius * (1 - share * share), 0, 0) for share in shares] + [[(way * deep * radius, 0, 0)]])
        slopes = np.concatenate([circle * 2 * deep * share + (way, 0, 0) for share in shares] + [[(way, 0, 0)]])
        k, after = np.arange(sides), (np.arange(sides) + 1) % sides
        last = (len(shares) - 1) * sides
        triangles = [np.column_stack([last + k, last + after, np.full(sides, last + sides)])]
        for r in range(0, last, sides):
            triangles += [np.column_stack([r + k, r + after, r + sides + k]), np.column_stack([r + after, r + sides + after, r + sides + k])]
        points = np.array([frame(out + 0.42, 0, 0) + frame.way(*p) for p in places])
        normals = np.array([unit(frame.way(*slope)) for slope in slopes])
        works.add(points, normals, frame.way(0, 1, 0), places[:, 1:], rain_on(points, OPEN_AIR), (tone, 1, 1, 1), PAINT['white'], np.concatenate(triangles))


def poles(works, level):
    """The flagpole with the game's own mark, and the pole with the red beacon."""
    base = float(M.ground(*M.FLAGPOLE))
    foot, high = np.array([*M.FLAGPOLE, base - 0.3]), M.FLAGPOLE_HIGH
    sides = 5 if level == 0 else 3
    # Bare steel and as thick as the flag bears: a thinner white one went out before every white cloud.
    works.rod(foot, foot + UP * (high + 0.3), 0.085, sides, 0.06, tone=0.62)
    works.stops.append([foot + (a * 0.07, b * 0.07, z) for z in (0.0, high + 0.3) for a, b in SQUARE])
    flag(works, base + high - 0.15, level)
    base = float(M.ground(*M.BEACON))
    foot, high = np.array([*M.BEACON, base - 0.3]), M.BEACON_HIGH
    works.rod(foot, foot + UP * (high - 0.2), 0.11, sides, 0.075, tone=0.8)
    works.stops += [[foot + (a * r, b * r, z) for z in (0.0, top) for a, b in SQUARE] for r, top in ((0.28, 0.55), (0.1, high))]
    if level == 0:
        works.box(Frame(foot), (-0.28, -0.28, 0), (0.28, 0.28, 0.55), 'z', tone=0.7)
        works.box(Frame(foot + UP * (high - 0.25)), (-0.24, -0.24, 0), (0.24, 0.24, 0.08), tone=0.6)
    works.rod(foot + UP * (high - 0.17), foot + UP * (high + 0.25), 0.15, sides, 0.12, paint='glow', caps=True)


#: The flag: how long and how high it is, how far its fly end sags, the way it flies and the way its waves go (both on the plan); in how many
#: parts it is cut so that they bend it, and how far its mark lies off the cloth.
FLAG = dict(long=2.7, tall=1.7, sag=0.34, way=unit((0.35, -1.0, 0.0)), blown=unit((1.0, 0.35, 0.0)), parts=(12, 9), lift=(0.045, 0.07))


def flag(works, top, level):
    """
    The flag hanging still and flat; its look blows it: each corner has how far from the pole (its run-off) and how far down (its distance
    from edges) it is, in metres, and the wind's waves are the same for the cloth and for the mark on it.
    """
    long, tall, way, blown = (FLAG[k] for k in ('long', 'tall', 'way', 'blown'))
    count, lift = FLAG['parts'][level], FLAG['lift'][level]
    cuts = np.linspace(0, long, count + 1)

    def lay(ring, side, paint):
        """A flat shape of places (from the pole, down) on one side of it, cut where the cloth is."""
        for low, high in zip(cuts[:-1], cuts[1:]):
            part = between(np.asarray(ring, float), low, high)
            if len(part) < 3:
                continue
            u, v = part.T
            off = lift * side if paint == 'cloth mark' else 0.0
            points = np.array([*M.FLAGPOLE, top]) + way * (u + 0.06)[:, None] - UP * (v + FLAG['sag'] * (u / long) ** 2)[:, None] + blown * off
            shade = np.column_stack([np.ones((len(u), 2)), u, v])
            works.add(points, blown * side, way, part, np.full((len(u), 2), 4.0), shade, PAINT[paint], [(0, k, k + 1) for k in range(1, len(u) - 1)], blown * side)

    for side in (1, -1):
        lay([(0, 0), (long, 0), (long, tall), (0, tall)], side, 'cloth')
        for ring in mark_shapes(0.62):
            lay([(long / 2 + a, tall / 2 - b) for a, b in ring], side, 'cloth mark')


def between(ring, low, high):
    """What of a flat shape lies between two values of its first number."""
    for sign, bound in ((1, low), (-1, -high)):
        out, off = [], ring[:, 0] * sign - bound
        for k in range(len(ring)):
            after = (k + 1) % len(ring)
            if off[k] >= 0:
                out.append(ring[k])
            if off[k] * off[after] < 0:
                out.append(ring[k] + (ring[after] - ring[k]) * off[k] / (off[k] - off[after]))
        ring = np.array(out).reshape(-1, 2)
    return ring


#: The wire: along the back crest from beside the tower, then forward to the right box and down the right flank on the highest line one sees
#: from the front, as in the second picture. Between the two runs the walk goes through.
FENCES = ([(-20.0, 11.5), (-20.5, 4.0), (-20.0, -8.0), (-18.4, -13.4)], [(-16.4, -15.6), (-15.6, -19.0), (-8.6, -22.0), (-4.8, -25.4), (-1.5, -27.4), (2.2, -30.6), (4.8, -32.0), (6.2, -35.0), (6.8, -39.5)])
FENCE_POST = 3.0


#: How thick a post is, and how high it goes: near by to its fork, which is a card, from far off to the topmost wire (m).
POST_THICK, POST_ENDS = 0.05, (1.9, 2.3)


def fence(works, wire, bed, level):
    """Posts with forked tops and barbed wire between them: a post is a rod, which never breaks into dots, its fork and each stretch of wire a clear card."""
    fork = 1.7
    for run in FENCES:
        line = np.array(run)
        total = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))])
        count = max(1, int(round(total[-1] / (FENCE_POST if level == 0 else FENCE_POST * 2))))
        way = np.linspace(0, total[-1], count + 1)
        spots = np.column_stack([np.interp(way, total, line[:, k]) for k in (0, 1)])
        feet = np.column_stack([spots, bed(spots)])
        for k, foot in enumerate(feet):
            ahead = unit(feet[min(k + 1, count)] - feet[max(k - 1, 0)]) * (1, 1, 0)
            works.rod(foot - UP * 0.2, foot + UP * (POST_ENDS[level] - 0.2), POST_THICK, 3, tone=0.6)
            if level == 0:
                side = Frame(turn=np.pi / 4).way(*unit(ahead)) * POST_CARD / 2
                low, high = foot + UP * (fork - 0.2), foot + UP * (WIRE_HIGH - 0.2)
                card(wire, low - side, low + side, high + side, high - side, POST_U, (FENCE_V[1] - (FENCE_V[1] - FENCE_V[0]) * fork / WIRE_HIGH, FENCE_V[0]), np.cross(side, UP))
        for a, b in zip(feet[:-1], feet[1:]):
            card(wire, a + UP * WIRE_HIGH, b + UP * WIRE_HIGH, b, a, (0.0, WIRE_U), FENCE_V, np.cross((b - a) * (1, 1, 0), UP))
            out = unit(np.cross((b - a) * (1, 1, 0), UP)) * 0.06
            wire.rails.append([p + UP * z + out * s for p in (a, b) for z in (-0.2, WIRE_HIGH) for s in (1, -1)])


def hall_lamps():
    """The hall's lamps, as in the second picture: a place, the way they throw their light, half their length and its direction, their strength."""
    out = []
    ceiling, across, ahead = M.SECTION[2, 1], np.array([0, 1.0, 0]), np.array([1.0, 0, 0])
    # Two long ones under the lintel, before the gate, light it while it is shut.
    for y in (-7.6, 8.2):
        out.append(dict(at=np.array([(M.PORTAL_BACK + M.INNER_FRONT) / 2, y, M.INNER_BEAM[1] - 0.2]), way=-UP, along=across, half=1.05, power=22.0))
    for k in (1, 3, 5):
        for y in (-8.9, -3.0, 3.0, 8.9):
            out.append(dict(at=np.array([M.RIB_FIRST - M.RIB_EVERY * (k + 0.5), y, ceiling + 0.02]), way=-UP, along=across, half=0.8, power=26.0))
    # On the splay under both slanting beams, half way up: it looks inward and a little out to the apron, so both are seen from there.
    foot, tip = (np.array([[M.PORTAL_FRONT, y0, z], [M.INNER_FRONT, y1, z]]) for y0, y1, z in ((M.WING_INNER[0], *M.SECTION[1]), (M.SECTION[2, 0], *M.SECTION[2])))
    middle, slope = np.concatenate([foot, tip]).mean(0), unit(tip.mean(0) - foot.mean(0))
    way = unit(np.cross(tip[1] - foot[0], foot[1] - tip[0]))
    way *= -np.sign(way[2])
    for s in (1, -1):
        out.append(dict(at=middle * (1, s, 1), way=way * (1, s, 1), along=slope * (1, s, 1), half=0.6, power=9.0))
    # Low on the walls between the ribs, and three on the back wall.
    for k in range(5):
        for s in (1, -1):
            out.append(dict(at=np.array([M.RIB_FIRST - M.RIB_EVERY * (k + 0.5), s * (M.SECTION[0, 0] + M.RIB_DEEP - 0.02), 4.3]), way=np.array([0, -s, 0.0]), along=ahead, half=0.3, power=5.0))
    for y in (-3.0, 3.6, 9.6):
        out.append(dict(at=np.array([M.HALL_BACK + 0.02, y, 5.0]), way=ahead, along=across, half=0.6, power=8.0))
    return out


def warning_plate(s):
    """One steel plate bears red lamp and horn, flat on the wall, which leans and turns outward there; the lamp stands on a shelf of it."""
    x, z = 1.0, 5.4
    foot = np.array([x, s * float(M.wing_inner(x, z)), z])
    along = unit(np.array([x + 1, s * float(M.wing_inner(x + 1, z)), z]) - foot)
    up = unit(np.array([x, s * float(M.wing_inner(x, z + 1)), z + 1]) - foot)
    return Frame(foot, axes=[s * np.cross(along, up), along, up])


def lamps(works, level):
    """The lamps' boxes and their glowing faces; round the apron low posts with a lit head, at the threshold red ones let into the slabs."""
    lights = hall_lamps()
    ceilings = 14
    for number_, lamp in enumerate(lights if level == 0 else lights[:2] + lights[ceilings:ceilings + 2]):
        at, way, along = lamp['at'], unit(lamp['way']), lamp['along']
        a = along * lamp['half']
        if number_ < (ceilings if level == 0 else 2):
            # Under the ceiling: a trough with two lit faces, one toward the gate and one toward the hall's end, on a dark body.
            ahead, foot = np.array([0.2, 0, 0]), at - UP * 0.24
            for s in (1, -1):
                works.face(at + ahead * s - a, at + ahead * s + a, foot + a, foot - a, (s, 0, -1), paint='warm', weather=INSIDE, blocks=False)
                if level == 0:
                    works.face(at + ahead * s - a, at + ahead * s + a, at + ahead * s + a + UP * 0.5, at + ahead * s - a + UP * 0.5, (s, 0, 0), paint='black', weather=INSIDE, blocks=False)
                    works.face(at + ahead + a * s + UP * 0.5, at - ahead + a * s + UP * 0.5, foot + a * s, foot + a * s, a * s, paint='black', weather=INSIDE, blocks=False)
            continue
        side = unit(np.cross(way, along))
        # The coarser beam is not hollow as the near one is, so its lamp stands further out.
        w, deep = side * 0.19, 0.1 if level == 0 else 0.2
        # A box where one sees its sides, on the slanting beams; elsewhere the lit face is enough.
        if level == 0 and number_ < ceilings + 2:
            for p, q in ((a, w), (-a, w), (w, a), (-w, a)):
                works.face(at + p * 1.06 - q * 1.06, at + p * 1.06 + q * 1.06, at + p * 1.06 + q * 1.06 + way * deep, at + p * 1.06 - q * 1.06 + way * deep, p, paint='black', weather=INSIDE, blocks=False)
        front = at + way * (deep + 0.004)
        works.face(front - a - w, front + a - w, front + a + w, front - a + w, way, paint='warm', weather=INSIDE, blocks=False)
    for x, y in rim_lamps():
        post(works, x, y, level)
    if level:
        return
    for x, y in THRESHOLD_LAMPS:
        works.box(Frame((x, y, 0)), (-0.17, -0.22, 0.0), (0.17, 0.22, 0.1), 'z', tone=0.6)
        works.box(Frame((x, y, 0.1)), (-0.11, -0.16, 0.0), (0.11, 0.16, 0.12), 'z', paint='glow')
    for x, y in SLAB_LAMPS:
        works.box(Frame((x, y, 0)), (-0.13, -0.13, 0.0), (0.13, 0.13, 0.08), 'z', paint='warm')
    # On the jambs: a red lamp that turns before the gate moves, and under it the horn.
    for s in (1, -1):
        wall = warning_plate(s)
        works.box(wall, (0, -0.24, -0.62), (0.05, 0.24, 0.82), 'x', tone=0.75, paint='slate')
        works.box(wall, (0.05, -0.17, 0.30), (0.36, 0.17, 0.38), 'x', tone=0.6, paint='slate')
        works.rod(wall(0.2, 0, 0.38), wall(0.2, 0, 0.70), 0.12, 6, 0.1, paint='glow', caps=True)
        works.rod(wall(0.05, 0, -0.28), wall(0.52, -0.1, -0.34), 0.05, 6, 0.2, paint='slate', caps=True)


#: What the hall's walls throw back of its lamps, besides what falls on a place straight from them; and the share of all lamp light that is
#: left by height. The pictures' hall is a dark mouth with warm lamps in it, but its floor and the lowest three metres are lit, so that one
#: who stands in it is seen.
THROWN_BACK = 0.27
#: How much of the day's blue the hall lets in; its lamps make up for it, so that its walls are warm.
DAY_INSIDE = 0.8
DUSK = ((3.0, 0.78), (5.2, 0.46), (7.7, 0.36), (11.0, 0.26))


def dusk(shell, leaves):
    """The hall's light once all has been counted: the frame's, the hall's, that of the gate's rear, and the way out behind, where the day takes over."""
    rows, _ = shell.table()
    # The frame stands in the open, its underside too: a crease between its faces takes only a part of their light.
    cast = rows[:, 17] >= PAINT['cast']
    shell.sky[cast] = 1 - 0.45 * (1 - shell.sky[cast])
    indoors = (rows[:, 11] > 100) & ~cast
    shell.lamp += THROWN_BACK * (indoors & (rows[:, 0] < 0.8))
    shell.lamp *= np.where(indoors, np.interp(rows[:, 2], *zip(*DUSK)), 1.0)
    # So does the little day that comes in by the gate; toward the door behind both go over into what the wall out there has.
    (door, _), deep = M.PASSAGE[-1], M.PASSAGE[-2, 0]
    share = np.where(indoors, np.clip((rows[:, 0] - door) / (deep - door), 0, 1), 0.0)
    lit = np.interp(share, DAY_RINGS[:, 0], DAY_RINGS[:, 2])
    shell.lamp *= np.where(indoors, np.where(rows[:, 5] > 0.5, np.maximum(lit, FLOOR_LAMP * (1 + share)), lit), 1.0)
    shell.sky *= 1 - share * (1 - (np.interp(rows[:, 2], *zip(*DUSK)) * 0.9 + 0.1) * DAY_INSIDE)
    rows, _ = leaves.table()
    rear = rows[:, 11] > 100
    leaves.lamp = np.where(rear, (leaves.lamp + THROWN_BACK) * np.interp(rows[:, 2], *zip(*DUSK)), leaves.lamp)
    leaves.sky *= np.where(rear, (np.interp(rows[:, 2], *zip(*DUSK)) * 0.9 + 0.1) * DAY_INSIDE, 1.0)


#: The lamps' warm pools: their half width (m), how strong they are, and how far toward the eye they stand before their lamp, so that no wall
#: beside it cuts them (m). The hall's go out with its lamps; the warning ones shine and turn only while the gate moves.
GLOW = dict(lintel=(1.7, 0.85, 1.8), hall=(1.3, 0.75, 1.3), red=(0.55, 0.80, 0.35), slab=(0.38, 0.60, 0.35), rim=(0.55, 0.50, 0.35), beam=(1.2, 0.7, 1.5),
            warning=(1.25, 0.95, 0.6), wall=(1.3, 0.75, 0.0))
#: Their long streaks in the damp slabs: half as broad as this at one metre from the eye, and how strong.
STREAK = dict(lintel=(0.0075, 0.35), beam=(0.0060, 0.25), slab=(0.0050, 0.85), red=(0.0055, 0.95))
GLOW_KIND = ('lintel', 'hall', 'red', 'slab', 'rim', 'beam', 'streak', 'red streak', 'warning', 'wall')


def glow(level):
    """
    A soft pool of light round every lamp, all in one draw of clear cards that turn to the eye about their middle (which U, V and the half
    width give): the shade is (half width, strength, how far before the lamp, 1), the bone the kind (GLOW_KIND). Those of the lamps low on the
    hall's walls lie on their walls, or a wall would cut them. A streak is a card on the
    slabs, half a metre to each side of its lamp: its look draws it from where the lamp is mirrored toward the eye, and its shade is
    (half width at one metre, strength, the lamp's height, 1). So no slab has to work out any lamp.
    """
    piece = Piece('Glow')
    places, across = [], np.array([0, 1.0, 0])
    for number_, lamp in enumerate(hall_lamps()):
        # Two under the lintel and two on the slanting beams burn day and night.
        kind = 'lintel' if number_ < 2 else 'hall' if number_ < 14 else 'beam' if number_ < 16 else 'wall'
        if level == 0 or number_ < (16 if level == 1 else 14) and (level == 1 or kind == 'lintel'):
            places.append((lamp['at'] + unit(lamp['way']) * 0.12, kind, lamp['along']))
    if level < 2:
        places += [(np.array([x, y, 0.2]), 'red', across) for x, y in THRESHOLD_LAMPS] + [(np.array([x, y, 0.12]), 'slab', across) for x, y in SLAB_LAMPS]
        places += [(warning_plate(s)(0.2, 0, 0.54), 'warning', across) for s in (1, -1)]
    if level == 0:
        places += [(np.array([x, y, 0.47]), 'rim', across) for x, y in rim_lamps()]
    corner = np.array([(0, 0), (1, 0), (1, 1), (0, 1)])
    for at, kind, along in places:
        if level < 2 and kind in STREAK:
            piece.bone = GLOW_KIND.index('red streak' if kind == 'red' else 'streak')
            flat = at * (1, 1, 0) + np.column_stack([corner - 0.5, np.full(4, 0.03)])
            piece.add(flat, UP, (1, 0, 0), corner, (4, 1), (*STREAK[kind], at[2], 1), PAINT['glow' if kind == 'red' else 'warm'], [(0, 1, 2), (0, 2, 3)], UP)
        piece.bone = GLOW_KIND.index(kind)
        side = along if kind == 'wall' else across
        points = at + (np.outer(corner[:, 0] * 2 - 1, side) + np.outer(corner[:, 1] * 2 - 1, UP)) * GLOW[kind][0]
        piece.add(points, (1, 0, 0), (0, 1, 0), corner, (4, 1), (*GLOW[kind], 1), PAINT['warm' if kind in ('lintel', 'hall', 'slab', 'rim', 'beam', 'wall') else 'glow'], [(0, 1, 2), (0, 2, 3)], (1, 0, 0))
    piece.sky, piece.lamp = (np.zeros(piece.count) for _ in range(2))
    return piece


#: Red at the ends of the threshold and one in it; white ones let into the slabs across it, as in the second picture.
THRESHOLD_LAMPS = [(3.0, 16.6), (3.0, -16.6), (9.8, 5.4)]
SLAB_LAMPS = [(9.8, 11.2), (9.8, -11.2), (15.0, 18.4), (15.0, -18.4)]


def rim_lamps():
    """Posts along the apron's edge, and at the corners of the waiting players' side."""
    out = []
    for x in (18.5, 28.0, 37.5, 47.0, 56.5, 66.0):
        for s in (1, -1):
            if s < 0 or x > M.WAITING_X[1]:
                out.append((x, s * (apron_half(x) - 0.55)))
    low, high, far = *M.WAITING_X, M.WAITING_Y
    return out + [(high - 0.5, 31.0), (high - 0.5, 41.0), (high - 0.5, far - 0.6), (low + 0.5, 34.0), (low + 0.5, far - 0.6)]


#: Half the apron's width by X, as the pictures' white line runs.
APRON = np.array([(M.APRON_NEAR, M.APRON_NEAR_HALF + 0.3), (30.0, 23.4), (43.0, 20.6), (53.0, 17.8), (66.0, 13.4), (M.APRON_FAR, M.STRIP_HALF)])


def apron_half(x):
    return np.interp(x, APRON[:, 0], APRON[:, 1])


def post(works, x, y, level):
    foot = np.array([x, y, 0.0])
    if level:
        works.rod(foot, foot + UP * 0.55, 0.11, 3, paint='white')
        return
    works.rod(foot, foot + UP * 0.34, 0.15, 5, 0.1, paint='pitch')
    works.rod(foot + UP * 0.34, foot + UP * 0.56, 0.11, 5, paint='warm', caps=True)


#: Stores, as in the first picture: before both walls' ends green crates, at the left jamb brown ones; x, y, z, turn in degrees, size, coat.
#: No two are turned alike and none touches another or the walls.
CRATES = [(13.2, 21.1, 0, 101, (2.1, 1.2, 1.3), 'olive'), (13.45, 23.9, 0, 76, (2.0, 1.2, 1.25), 'olive'), (13.4, 23.8, 1.25, 97, (1.5, 0.95, 0.9), 'olive'), (15.7, 26.3, 0, 72, (2.3, 1.2, 1.35), 'olive'),
          (13.1, -20.9, 0, 80, (2.0, 1.2, 1.25), 'olive'), (13.45, -23.6, 0, 106, (2.1, 1.2, 1.3), 'olive'),
          (9.65, 18.2, 0, 11, (1.1, 0.8, 0.95), 'brown'), (11.05, 18.3, 0, -15, (0.95, 0.8, 0.9), 'brown'), (12.55, 17.8, 0, 22, (0.9, 0.8, 0.95), 'brown'),
          (-12.0, 16.4, 0, 3, (2.0, 1.2, 1.15), 'olive'), (-24.0, -16.5, 0, 2, (2.0, 1.2, 1.15), 'olive'), (-33.8, 5.0, 0, 90, (2.1, 1.2, 1.2), 'brown')]
#: Cover on the apron, off the aircraft's way, off the ground where all run aboard (X 20 to 42, Y 0 to 25) and out of the box they wait in
#: (X 17 to 43.4, Y 22 to 50.2): both are walked through in BunkerSolids.free_places.
COVER = [(19.2, -19.9, 0, 12, (2.6, 1.7, 1.3), 'olive'), (19.8, -22.0, 0, 24, (1.8, 1.2, 1.0), 'olive'), (36.4, -18.7, 0, -14, (2.4, 1.5, 1.25), 'brown'),
         (16.15, 29.4, 0, 92, (2.6, 1.4, 1.3), 'olive'), (16.2, 32.4, 0, 87, (2.3, 1.3, 1.2), 'olive'), (16.15, 40.2, 0, 88, (2.6, 1.4, 1.3), 'olive'), (16.2, 43.3, 0, 94, (2.2, 1.3, 1.15), 'brown')]
#: Low concrete barriers: on the apron's right side, and round the waiting box where the aircraft is not: x, y, turn.
BARRIERS = [(27.6, -20.4, 8.0), (30.9, -19.9, 9.0), (43.9, 47.5, 90.0), (43.9, 36.5, 90.0), (28.0, 50.8, 0.0), (33.5, 50.9, 1.0), (39.0, 50.8, -1.0)]


def crate(wire, x, y, z, turn, size, coat, near=True):
    """An army crate: its sides are cells of the clear cards' sheet; near by its lid stands over a little."""
    place = Frame((x, y, z), turn)
    long, wide, high = size[0] / 2, size[1] / 2, size[2]
    wire.stops.append([place(a * long, b * wide, c) for a, b in SQUARE for c in (0.0, high)])
    top, foot = CRATE_V[coat]
    seam = top + (foot - top) * CRATE_LID
    lid = high * (1 - CRATE_LID)
    parts = [(0.0, lid, 0.0, foot, seam), (lid, high, 0.035, seam, top)] if near else [(0.0, high, 0.0, foot, top)]
    for low, up, over, v0, v1 in parts:
        l, w = long + over, wide + over
        for (x0, y0), (x1, y1), u in (((-l, -w), (l, -w), CRATE_LONG), ((l, w), (-l, w), CRATE_LONG), ((l, -w), (l, w), CRATE_SHORT), ((-l, w), (-l, -w), CRATE_SHORT)):
            card(wire, place(x0, y0, low), place(x1, y1, low), place(x1, y1, up), place(x0, y0, up), u, (v0, v1), place.way(y1 - y0, x0 - x1, 0))
    card(wire, place(-l, -w, high), place(l, -w, high), place(l, w, high), place(-l, w, high), CRATE_LONG, (foot, seam), UP)


def barrier(shell, x, y, turn, near):
    """A low concrete barrier, two metres and a half long, a yellow edge on it."""
    place = Frame((x, y, 0), turn)
    more = dict(paint='cast', tone=CAST_TONE * 1.1, weather=Weather(ledge=0.85), blocks=False)
    if not near:
        shell.box(place, (-1.25, -0.2, 0), (1.25, 0.2, 0.85), 'z', paint='cast', tone=CAST_TONE * 1.1, weather=Weather(ledge=0.85))
        return
    profile = [(-0.3, 0.0), (-0.3, 0.14), (-0.11, 0.42), (-0.08, 0.85), (0.08, 0.85), (0.11, 0.42), (0.3, 0.14), (0.3, 0.0)]
    for part in ((0, 1, 2, 5, 6, 7), (2, 3, 4, 5)):
        shell.stops.append([place(x, *profile[k]) for x in (-1.25, 1.25) for k in part])
    outs = [(0, -1, 0), (0, -1, 0.7), (0, -1, 0.1), (0, 0, 1), (0, 1, 0.1), (0, 1, 0.7), (0, 1, 0)]
    for (y0, z0), (y1, z1), out in zip(profile[:-1], profile[1:], outs):
        coat = dict(more, paint='yellow', tone=0.85) if out[2] == 1 else more
        shell.face(place(-1.25, y0, z0), place(1.25, y0, z0), place(1.25, y1, z1), place(-1.25, y1, z1), place.way(*out), **coat)
    for s in (1, -1):
        shell.face(place(s * 1.25, -0.3, 0.05), place(s * 1.25, 0.3, 0.05), place(s * 1.25, 0.09, 0.85), place(s * 1.25, -0.09, 0.85), place.way(s, 0, 0), **more)


#: Where a map's land ends the strip is closed: heavy barriers across it and its shoulders, no two in line, and a striped bar over the middle ones.
#: Half its width, its barriers' distance and the bar's half length and height (m).
CLOSED_HALF, CLOSED_STEP, CLOSED_BAR, CLOSED_HIGH = 14.4, 2.88, 4.2, 1.12


def strip_barrier(level):
    """A piece of its own round its own middle, across Y, seen from both sides: the game sets it down where the strip leaves its land."""
    piece = Piece('Barrier')
    near = level == 0
    places = np.arange(-CLOSED_HALF + CLOSED_STEP / 2, CLOSED_HALF, CLOSED_STEP)
    for k, y in enumerate(places):
        # As a lorry's crane sets them down: a hand's breadth out of line, turned by a degree or three.
        barrier(piece, (0.0, 0.14, -0.10, 0.06)[k % 4], y + (0.05, -0.06, 0.02)[k % 3], np.radians(90.0 + (2.5, -1.5, 3.0, -2.6, 0.8)[k % 5]), near)
    if level == 2:
        return piece
    away = 0.75
    for s in (1, -1):
        # Two trestles bear the bar, on the side that looks at the land one comes from.
        piece.solid([(-away + a, s * (CLOSED_BAR - 0.7) + b, z) for a, b, z in ((-0.35, -0.05, 0), (0.35, -0.05, 0), (0.35, 0.05, 0), (-0.35, 0.05, 0), (-0.05, -0.05, 1.0), (0.05, -0.05, 1.0), (0.05, 0.05, 1.0), (-0.05, 0.05, 1.0))],
                    [(0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)], tone=0.7, paint='slate')
    # The stripes lean, as on the gate: each a panel of its own, on both sides of the bar.
    low, high, thick, wide = CLOSED_HIGH - 0.14, CLOSED_HIGH + 0.14, 0.04, 0.6
    count = int(round(2 * CLOSED_BAR / wide))
    for k in range(count):
        a, b = (-CLOSED_BAR + (k + i) * wide for i in (0, 1))
        coat = dict(paint='yellow' if k % 2 else 'black', tone=0.9, blocks=False)
        lean = lambda y: float(np.clip(y + 0.14, -CLOSED_BAR, CLOSED_BAR))  # noqa: E731
        foot = lambda y: float(np.clip(y - 0.14, -CLOSED_BAR, CLOSED_BAR))  # noqa: E731
        for s in (1, -1):
            x = -away + s * thick
            piece.face((x, foot(a), low), (x, foot(b), low), (x, lean(b), high), (x, lean(a), high), (s, 0, 0), **coat)
    piece.face((-away - thick, -CLOSED_BAR, high), (-away - thick, CLOSED_BAR, high), (-away + thick, CLOSED_BAR, high), (-away + thick, -CLOSED_BAR, high), UP, paint='yellow', tone=0.9, blocks=False)
    return piece


def stores(shell, wire, level):
    near = level == 0
    for x, y, z, turn, size, coat in CRATES + COVER:
        if near or x > 0:
            crate(wire, x, y, z, np.radians(turn), size, coat, near)
    for x, y, turn in BARRIERS:
        barrier(shell, x, y, np.radians(turn), near)


def rails(works):
    """In the threshold, let in flush: two tracks across the opening."""
    end = M.POCKET_END
    for x in (M.GATE_FRONT, M.GATE_BACK):
        works.face((x - 0.06, -end, 0.012), (x + 0.06, -end, 0.012), (x + 0.06, end, 0.012), (x - 0.06, end, 0.012), UP, tone=0.5, weather=INSIDE, blocks=False)


# ---------------------------------------------------------------------------------------------------------------------
# The mound and its rocks.

#: The middle its columns turn about.
MOUND_MIDDLE = np.array([-20.0, 0.0])
#: How deep under the floor its outermost ring lies, and how much further out than where the mound has gone under the flat (m).
RIM_DEEP, RIM_OUT = -4.0, 3.6


def mound(level):
    """Turf from the concrete's edge out to the foot and under the ground, finer toward the portal."""
    piece = Piece('Mound')
    edge = M.concrete_edge()
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(edge, axis=0), axis=1))])
    # Even the coarsest has to cover the parked leaves and the hall's end.
    columns = {0: 49, 1: 25, 2: 15}[level]
    rows = {0: (0, 0.015, 0.05, 0.1, 0.17, 0.26, 0.36, 0.47, 0.58, 0.69, 0.79, 0.88, 0.95, 1.0), 1: (0, 0.07, 0.2, 0.4, 0.62, 0.84, 1.0), 2: (0, 0.12, 0.38, 0.68, 1.0)}[level]
    # Every column starts at the edge and ends at the foot. The edge's own corners are kept at every level, the others are shared out between them.
    parts = np.ones(len(length) - 1, int)
    while parts.sum() < columns - 1:
        parts[np.argmax(np.diff(length) / parts)] += 1
    spread = np.concatenate([np.linspace(a, b, n, endpoint=False) for a, b, n in zip(length[:-1], length[1:], parts)] + [length[-1:]])
    starts = np.column_stack([np.interp(spread, length, edge[:, k]) for k in range(3)])
    # Over the lintel the turf comes forward here and stays back there.
    above = (np.abs(starts[:, 1]) < M.MITRE[0] - 0.5) & (starts[:, 2] > M.LINTEL_TOP - 0.2)
    starts[above, 0] -= 0.45 * M.lumps(starts[above, 1], 0 * starts[above, 1], 2.6, 71)
    # Round the foot from beside the right block, over the rear, to the left one: closer together at the flanks.
    turn = np.interp(spread / length[-1], [0, 0.2, 0.5, 0.8, 1], np.radians([33, 82, 180, 278, 327]))
    (out, side), beside = M.PASSAGE[-1], []
    if level < 2:
        # Four columns run down beside the way out behind, two at each side of its cutting.
        away = np.pi + (np.array([-BANK, -CHEEK_IN, CHEEK_IN, BANK]) - side) / (MOUND_MIDDLE[0] - out)
        beside = np.sort(np.argsort(np.abs(turn - away.mean()))[:4])
        turn[beside] = away
    far = np.array([foot_of(MOUND_MIDDLE, (np.cos(t), np.sin(t))) for t in turn])
    if level:
        # A column of its own runs over each of the hall's rear corners: a straight piece from one side of it to the other would cut into the hall.
        for s in (1, -1):
            ways = HALL_CORNER * (1, s) - starts[:, :2]
            aim = (ways * (far - starts[:, :2])).sum(1) / np.linalg.norm(ways, axis=1) / np.linalg.norm(far - starts[:, :2], axis=1)
            aim[beside] = -1
            nearest = int(np.argmax(aim))
            far[nearest] = foot_of(starts[nearest, :2], unit(ways[nearest]))
    grid = np.zeros((columns, len(rows), 3))
    shares = np.tile(rows, (columns, 1))
    if level:
        shares[:, 2 if level == 2 else 3:-1] = shouldered(starts, far, shares[:, 2 if level == 2 else 3:-1], level)
    for j in range(len(rows)):
        r = shares[:, j:j + 1]
        plan = starts[:, :2] * (1 - r) + far * r
        grid[:, j] = np.column_stack([plan, M.ground(plan[:, 0], plan[:, 1]) if j else starts[:, 2]])
    # Its outermost ring goes on down into the land, so that the mound stands on any that lies up to three metres lower there.
    outward = far - starts[:, :2]
    grid[:, -1, :2] += outward / np.linalg.norm(outward, axis=1, keepdims=True) * RIM_OUT
    grid[:, -1, 2] = np.minimum(grid[:, -1, 2], RIM_DEEP)
    # Its two ends run out along the paving's rim, just under the flat.
    grid[[0, -1], :, 2] = np.minimum(grid[[0, -1], :, 2], -0.1)
    index = np.arange(columns * len(rows)).reshape(columns, len(rows))
    cut = []
    if len(beside):
        # From the door's beam outward these columns run straight along the cutting, and there is no turf between the inner two: they run down
        # within the cheek walls, just under their upper edges. Where the turf came up over an edge it had bitten steps into it.
        first = int(np.argmin(np.abs(grid[beside[1], :, 0] - out)))
        end = out - M.CUTTING_LONG
        run = np.append(np.linspace(out + 0.3, end, len(rows) - first - 1), end - 2.5)
        top = np.interp(run, [end, out], [CHEEK_ENDS, cheek_top()]) - CHEEK_OVER
        for column, off in zip(beside, (BANK, CHEEK_IN, -CHEEK_IN, -BANK)):
            across = np.full(len(run), side + off)
            grid[column, first:] = np.column_stack([run, across, M.ground(run, across)])
            if abs(off) == CHEEK_IN:
                grid[column, first:-1, 2] = np.minimum(grid[column, first:-1, 2], top[:-1])
            grid[column, -1] += (-RIM_OUT, 0, RIM_DEEP - grid[column, -1, 2])
        cut = index[beside[1]:beside[2], first:-1].ravel()
    q = [index[:-1, :-1], index[1:, :-1], index[1:, 1:], index[:-1, 1:]]
    points = grid.reshape(-1, 3)
    # Each cell is split along its shorter diagonal.
    straight = np.linalg.norm(points[q[0]] - points[q[2]], axis=-1) <= np.linalg.norm(points[q[1]] - points[q[3]], axis=-1)
    one = np.where(straight[..., None], np.stack([q[0], q[1], q[2]], -1), np.stack([q[0], q[1], q[3]], -1)).reshape(-1, 3)
    two = np.where(straight[..., None], np.stack([q[0], q[2], q[3]], -1), np.stack([q[1], q[2], q[3]], -1)).reshape(-1, 3)
    triangles = np.concatenate([one, two])
    # A cell goes by its first corner, twice over: once for each of its triangles.
    shown = (points[triangles][:, :, 2].max(1) > -1.5) & ~np.isin(np.tile(q[0].ravel(), 2), cut)
    triangles = triangles[shown]
    normals = np.zeros_like(points)
    cross = np.cross(points[triangles[:, 1]] - points[triangles[:, 0]], points[triangles[:, 2]] - points[triangles[:, 0]])
    cross *= np.where(cross[:, 2:] < 0, -1, 1)
    for k in range(3):
        np.add.at(normals, triangles[:, k], cross)
    normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)
    # In place of the rain: how far the turf is from the concrete, whose shadow its look lays there.
    far = np.column_stack([np.minimum(M.near_edge(points[:, 0], points[:, 1])[0], 4.0), points[:, 2]])
    piece.add(points, normals, (1, 0, 0), points[:, :2], far, soil(points, normals, level), 0, triangles, UP)
    piece.grid = columns, len(rows)
    return piece


#: The height at which the coarser mounds bend down to their foot: just over the hall. And a place over the hall's rear corner (+Y).
SHOULDER = 12.0
HALL_CORNER = np.array([M.HALL_BACK - 0.8, 16.5])


def shouldered(starts, far, shares, level):
    """The coarser levels' middle rows, column by column: one lies where the mound falls below its shoulder, the others go by it."""
    out = shares.copy()
    for column, (start, foot) in enumerate(zip(starts, far)):
        way = np.linspace(0.3, 0.95, 131)
        plan = start[:2] + (foot - start[:2]) * way[:, None]
        over = np.flatnonzero(M.ground(plan[:, 0], plan[:, 1]) > SHOULDER)
        if len(over):
            bend = way[over[-1]]
            out[column] = (0.5 * (0.12 + bend), bend) if level == 2 else (0.5 * (0.2 + bend), bend, 0.5 * (1 + bend))
    return out


def foot_of(start, way):
    """Where the mound has gone well under the flat, in a direction from a place on it."""
    line = start + np.array(way) * np.arange(20, 90, 0.25)[:, None]
    return line[np.argmax(M.roof(line[:, 0], line[:, 1]) < -1.2)]


def soil(points, normals, level):
    """What grows and lies on the mound: (dry grass, bare earth, stones, moss)."""
    x, y, z = points.T
    away, _ = M.near_edge(x, y)
    # Turf grows right up to the portal, however steep it is there.
    steep = M.smooth(0.86, 0.68, normals[:, 2]) * M.smooth(2.0, 5.0, away)
    dry = np.clip(0.25 + 0.75 * M.lumps(x, y, 13.0, 31) + 0.2 * M.smooth(12, 17, z) - 0.15, 0, 1)
    if level:
        # Between corners so far apart the dry patches ran out into one green.
        dry = np.clip(0.5 + 1.7 * (dry - 0.5), 0, 1)
    worn = M.smooth(0.63, 0.8, M.lumps(x, y, 6.5, 37)) * M.smooth(1.5, 4.0, away)
    # Rain washes a little soil bare along the concrete, and feet do on the walk over the crest.
    # Over the lintel, where the earth is thin, more of it lies bare.
    along = np.where(z > M.LINTEL_TOP - 0.3, 0.45 * np.exp(-away / 0.5), 0.25 * np.exp(-away / 0.2)) * (0.35 + 0.65 * M.lumps(x, y, 3.0, 41))
    path = np.exp(-np.abs(x + 17.0 + 1.5 * np.sin(y / 7)) / 0.9) * (np.abs(y) < 22)
    earth = np.clip(0.55 * worn + along + 0.55 * path + 0.7 * steep * M.lumps(x, y, 4.0, 43), 0, 1)
    stones = np.clip(steep * 0.7 + 0.3 * worn, 0, 1) * M.smooth(0.35, 0.7, M.lumps(x, y, 5.0, 47))
    moss = M.smooth(0.55, 0.75, M.lumps(x, y, 8.0, 53)) * (1 - earth)
    return np.stack([dry, earth, stones, moss], 1)


#: Rocks, own shapes, half sunk: where, how long and wide at the turf and how far out of it (m), their length's turn on the plan (degrees from X
#: toward +Y), how much of the slope they lean with, and a number their planes come from. As the pictures have them: two boulders beside the
#: left wall, with turf between them and it; broad ledges end to end along the right flank; then the backs in the turf over the lintel, and
#: small ones.
ROCKS = [
    (6.4, 27.6, 7.6, 5.4, 1.85, 80, 0.95, 3), (1.6, 31.4, 7.2, 5.2, 1.65, 95, 0.95, 8),
    (0.9, -27.2, 6.6, 4.4, 0.8, -84, 1.0, 21), (3.4, -32.0, 7.0, 3.4, 0.8, -72, 1.0, 14), (7.2, -28.2, 7.0, 3.2, 0.8, -66, 1.0, 9), (8.8, -34.0, 6.4, 3.0, 0.7, -80, 1.0, 17),
    (-5.2, 7.4, 6.0, 3.0, 0.8, 88, 0.9, 26), (-5.4, -8.4, 6.6, 3.2, 0.85, 92, 0.9, 6), (-3.4, 14.0, 2.8, 1.8, 0.6, 60, 0.9, 23), (-8.0, -34.6, 3.8, 2.6, 0.55, 4, 0.8, 11),
    (10.0, 29.8, 2.8, 2.0, 0.7, 100, 1.0, 19), (49.2, 24.5, 1.5, 1.2, 0.5, 70, 0.0, 2), (51.0, 22.7, 1.3, 0.9, 0.35, 20, 0.0, 15), (-40.0, 21.0, 4.4, 3.0, 1.0, 150, 0.95, 25)]
#: By level: how many of them there are, how wide their edges are broken (m), and how many of them have their shoulders cut off.
ROCK_CUT = [(14, 0.13, 14), (11, 0.0, 8), (6, 0.0, 0)]
#: How far under the turf, as it is drawn, a rock's sides go before they end (m).
ROCK_SUNK = 0.4
#: The two boulders and the stone before them, in every picture of the front, and the one on the steep behind the hall, which showed its underside:
#: how much deeper they lie than the others (m), or they seem set down on the turf.
DEEPER = {0: 0.3, 1: 0.3, 10: 0.3, 13: 0.45}


#: The rocks that stand in grass at their lower edge, and in how many tufts; how far along it these go (shares of half its length).
OVERGROWN, TUFTS_TO = {0: 11, 1: 10, 2: 3, 3: 3, 4: 3, 5: 3, 10: 5, 11: 3, 12: 3}, (0.62, 0.9)


def overgrown(wire, earth, stone):
    """Grass at the lower edge of the large rocks, where water comes off them: no rim meets the turf as if cut with a knife."""
    for k, count in OVERGROWN.items():
        x, y, long, wide, _, turn, _, _ = ROCKS[k]
        west, east, near, far = earth(np.array([(x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)]))
        # On the flat, the side the players come from.
        down = unit((west - east, near - far)) if west != east or near != far else np.array([1.0, 0.0])
        along, ahead = np.array([-down[1], down[0]]), np.array([np.cos(np.radians(turn)), np.sin(np.radians(turn))])
        reach = (abs(ahead @ along) * long + abs(ahead @ down) * wide) / 2
        for j, share in enumerate(np.linspace(-1, 1, count) * TUFTS_TO[count > 3]):
            # From below up to where the stone begins.
            line = np.array([x, y]) + along * (share + 0.27 / count * ((k + 2 * j) % 3 - 1)) * reach + down * np.linspace(long, 0, 80)[:, None]
            met = np.nonzero(stone(line) > earth(line))[0]
            if len(met):
                foot = line[met[0]] + down * 0.07
                tuft(wire, np.array([*foot, float(earth(foot[None])[0]) - 0.04]), (*along, 0), (k + j) % 3, UP * GRASS[1] * (0.95 + 0.27 * ((k + 2 * j) % 3)) + (*down * 0.1, 0), (*down * 0.5, 0.9), j % 2)


def cutting_grass(wire, earth):
    """Grass that hangs over the edges of the walls beside the way out behind, here and there: how far before its door, how high, and which tuft."""
    (door, middle), off = M.PASSAGE[-1], CHEEK_IN + 0.03
    for k, (before, high, cell) in enumerate(((0.75, 0.95, 2), (2.1, 0.8, 1), (4.3, 1.1, 2))):
        for s in (1, -1):
            x, y = door - before - 0.35 * (s < 0), middle + s * off
            root = np.array([x, y, float(earth(np.array([[x, y + 0.05 * s]]))[0]) - 0.03])
            tuft(wire, root, (1, 0, 0), (cell + (s < 0)) % 3, UP * GRASS[1] * high - (0, 0.09 * s, 0), (0, -0.4 * s, 0.9), (k + (s < 0)) % 2)


def polygon(plane, others):
    """The corners, in order round it, of what the other planes (a, b, c, d: inside where a x + b y + c z < d) leave of one plane."""
    normal = plane[:3]
    side = unit(np.cross(normal, UP if abs(normal[2]) < 0.9 else (1.0, 0, 0)))
    up = np.cross(normal, side)
    ring = [normal * plane[3] + side * x + up * y for x, y in ((-60, -60), (60, -60), (60, 60), (-60, 60))]
    for other in others:
        out, away = [], [point @ other[:3] - other[3] for point in ring]
        for k, point in enumerate(ring):
            after = (k + 1) % len(ring)
            if away[k] <= 0:
                out.append(point)
            if (away[k] < 0) != (away[after] < 0) and abs(away[k] - away[after]) > 1e-9:
                out.append(point + (ring[after] - point) * away[k] / (away[k] - away[after]))
        ring = out
    return ring


def block(seed, half, high, shoulders):
    """
    A rock's planes in its own space, z out of the slope: a top a little aslant, six leaning sides through its outline at the turf, and
    shoulders that cut its corners off. Tried again until no edge is a mere splinter.
    """
    rng = np.random.default_rng(seed)
    for _ in range(200):
        around = (np.arange(6) + rng.uniform(-0.24, 0.24, 6)) * np.pi / 3
        lean = np.radians(rng.uniform(22, 48, 6))
        way = np.column_stack([np.cos(around), np.sin(around)])
        rim = way * half
        sides = np.column_stack([way / half * np.cos(lean)[:, None], np.sin(lean)])
        sides[:, :2] *= (np.cos(lean) / np.linalg.norm(sides[:, :2], axis=1))[:, None]
        planes = np.column_stack([sides, (sides[:, :2] * rim).sum(1)])
        top = unit((*rng.uniform(-0.13, 0.13, 2), 1.0))
        planes = np.vstack([planes, (*top, top[2] * high)])
        turn = rng.uniform(0, 2 * np.pi) + np.array([0.0, 2.5]) + rng.uniform(-0.4, 0.4, 2)
        for t in turn:
            normal = unit((np.cos(t) / half[0], np.sin(t) / half[1], rng.uniform(1.0, 1.7) / max(high, 0.8)))
            planes = np.vstack([planes, (*normal, normal @ (0.62 * half[0] * np.cos(t), 0.62 * half[1] * np.sin(t), 0.80 * high))])
        rings = [polygon(plane, [*np.delete(planes, k, 0), (0, 0, -1.0, 0.0)]) for k, plane in enumerate(planes)]
        edges = [np.linalg.norm(np.subtract(ring, np.roll(ring, 1, 0)), axis=1).min() for ring in rings if len(ring) > 2]
        if min(len(ring) for ring in rings) > 2 and min(edges) > 0.13 * min(half[1], 1.6):
            break
    return planes if shoulders else planes[:7]


def rocks(level, turf):
    """All rocks of a level; `turf` gives the height of the ground as this level draws it."""
    piece = Piece('Rocks')
    count, broken, cut = ROCK_CUT[level]
    for number_, (x, y, long, wide, high, turn, leaning, seed) in enumerate(ROCKS[:count]):
        ahead = np.array([np.cos(np.radians(turn)), np.sin(np.radians(turn))])
        at, rise = lie(turf, np.array([x, y]), ahead, long, wide)
        up = unit((*(-leaning * rise), 1))
        at = at - up * DEEPER.get(number_, 0.0)
        along = unit(np.array([*ahead, 0.0]) - up * (np.array([*ahead, 0.0]) @ up))
        axes = np.array([along, np.cross(up, along), up])
        planes = np.vstack([block(seed, np.array([long, wide]) / 2, high, number_ < cut), beside_concrete(at, axes)])
        corners, normals, triangles, rim = chipped(planes, broken)
        corners = sunk(at + corners @ axes, rim, turf)
        piece.stops.append(corners)
        lay_sheet(piece, corners, normals @ axes, triangles, axes, seed, turf)
    return piece


def lie(turf, middle, ahead, long, wide):
    """How a rock lies on the turf under it: its middle, and the turf's rise along X and Y, evened out over its whole outline."""
    u, v = (k.ravel() for k in np.meshgrid(np.linspace(-0.4, 0.4, 9) * long, np.linspace(-0.4, 0.4, 9) * wide))
    places = middle + u[:, None] * ahead + v[:, None] * np.array([-ahead[1], ahead[0]])
    high = turf(places)
    known = high > 0.01 if (high > 0.01).sum() > 20 else np.ones(len(high), bool)
    fit = np.linalg.lstsq(np.column_stack([places - middle, np.ones(len(places))])[known], high[known], rcond=None)[0]
    return np.array([*middle, fit[2]]), fit[:2]


def beside_concrete(at, axes):
    """
    A plane in a rock's own space that keeps it off the concrete: it rises steeply from the beam's back edge, or from the wing wall's outer
    one, so that no slot opens between them.
    """
    if at[0] > M.APRON_NEAR:
        return np.zeros((0, 4))
    sign = np.array([1.0, np.sign(at[1]), 1.0])
    landing, mitre = M.beam_edge()
    planes = []
    for a, b in ((mitre, landing), (landing, np.array([M.WING_END, M.WING_OUTER[1] + M.BEVEL_WING, M.WING_LOW - M.BEVEL_WING]))):
        along = unit(b - a)
        out = unit((b[1] - a[1], a[0] - b[0], 0.0)) + UP * 0.12
        normal = unit(out - along * (out @ along)) * sign
        planes.append((normal, normal @ (a * sign)))
    normal, far = max(planes, key=lambda plane: plane[1] - plane[0] @ at)
    return np.array([[*(axes @ normal), far - normal @ at]])


def sunk(corners, rim, turf):
    """Lets a rock's lower rim down until, looked at every quarter of a metre, it lies under the drawn turf."""
    def bed(places):
        """The turf, or where the concrete begins the height it begins at."""
        x, y = np.asarray(places, float).T
        concrete = (x > M.INNER_FRONT - 0.75) & (x < M.WING_END) & (np.abs(y) < M.WING_OUTER[1] + M.BEVEL_WING)
        high = turf(places)
        return np.where(concrete & (high <= 0), M.near_edge(x, y)[1], high)

    low = np.unique(rim)
    corners[low, 2] = np.minimum(corners[low, 2], bed(corners[low, :2]) - ROCK_SUNK)
    for _ in range(12):
        for i, j in rim:
            share = np.linspace(0, 1, int(np.linalg.norm(corners[j] - corners[i]) / 0.25) + 2)[:, None]
            points = corners[i] + (corners[j] - corners[i]) * share
            over = (points[:, 2] - bed(points[:, :2]) + ROCK_SUNK).max()
            if over > 0:
                # Corners at one place are one, whatever face they belong to.
                same = (np.linalg.norm(corners - corners[i], axis=1) < 1e-4) | (np.linalg.norm(corners - corners[j], axis=1) < 1e-4)
                corners[same, 2] -= over
    return corners


def chipped(planes, broken):
    """
    What lies within the planes and over the rock's own ground: corners, normals, triangles, and the edges of its open lower rim. Its
    edges are broken by narrow faces that take their normals from the faces beside them: flat planes, worn edges, few triangles.
    """
    floor = np.array([(0, 0, -1.0, 0.0)])
    rings = [np.array(polygon(plane, [*np.delete(planes, k, 0), *floor])).reshape(-1, 3) for k, plane in enumerate(planes)]
    corners, normals, triangles, rim, inner = [], [], [], [], {}
    named = lambda ring: [tuple(point.round(5) + 0.0) for point in ring]  # noqa: E731
    for k, ring in enumerate(rings):
        first, low = len(corners), ring[:, 2] < 1e-6 if len(ring) else []
        for j, (point, name) in enumerate(zip(ring, named(ring))):
            step, next_ = np.zeros(3), (j + 1) % len(ring)
            u, v = ring[j - 1] - point, ring[next_] - point
            sine = max(np.linalg.norm(np.cross(unit(u), unit(v))), 0.25)
            # Not cut back from the rim, which no one sees.
            for way, other in ((v, j - 1), (u, next_)):
                if not (low[j] and low[other]):
                    step += unit(way) * min(broken / sine, 0.4 * np.linalg.norm(way))
            inner[k, name] = len(corners)
            corners.append(point + step)
            normals.append(planes[k, :3])
            if low[j] and low[next_]:
                rim.append((first + j, first + next_))
        triangles += [(first, first + j, first + j + 1) for j in range(1, len(ring) - 1)]
    if broken:
        edges, meeting = {}, {}
        for k, ring in enumerate(rings):
            names = named(ring)
            for a, b in zip(names, names[1:] + names[:1]):
                edges.setdefault(frozenset((a, b)), []).append(k)
                meeting.setdefault(a, []).append(k)
        for pair, faces in edges.items():
            if len(faces) == 2 and len(pair) == 2:
                (a, b), (k, m) = tuple(pair), faces
                triangles += [(inner[k, a], inner[k, b], inner[m, b]), (inner[k, a], inner[m, b], inner[m, a])]
                rim += [(inner[k, name], inner[m, name]) for name in (a, b) if name[2] < 1e-6]
        for point, faces in meeting.items():
            if len(faces) > 2:
                triangles += [(inner[faces[0], point], inner[faces[j], point], inner[faces[j + 1], point]) for j in range(1, len(faces) - 1)]
    return np.array(corners), np.array(normals), np.array(triangles), np.array(rim)


def lay_sheet(piece, corners, normals, triangles, axes, seed, turf):
    """
    Adds a rock. Its sheet is wrapped round its sides in one piece, whose only seam lies toward the hill, and laid on its top from above;
    corners are not shared between the two.
    """
    ground = turf(corners[:, :2])
    shade = np.ones((len(corners), 4))
    # Its look darkens it toward the soil by this height (m); every rock has a tone of its own.
    shade[:, 1] = np.clip(corners[:, 2] - ground, -0.6, 4)
    shade[:, 3] = seed * 0.37 % 1.0
    flat = np.cross(corners[triangles[:, 1]] - corners[triangles[:, 0]], corners[triangles[:, 2]] - corners[triangles[:, 0]]) @ axes.T
    level = np.abs(flat[:, 2]) * 1.15 > np.hypot(flat[:, 0], flat[:, 1])
    local = (corners - corners[0]) @ axes.T
    middle, half = (local.max(0) + local.min(0))[:2] / 2, np.ptp(local, axis=0)[:2] / 2
    # Round an oval as long and as wide as the rock, from its side toward the hill (-X) on.
    turn = lambda way: np.arctan2(way[..., 1] / half[1], way[..., 0] / half[0])  # noqa: E731
    first = turn(-axes[:2, 0])
    around = np.linspace(0, 2 * np.pi, 181)
    oval = np.column_stack([half[0] * np.cos(around + first), half[1] * np.sin(around + first)])
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(oval, axis=0), axis=1))])
    angle = (turn(local[:, :2] - middle) - first) % (2 * np.pi)
    ahead = unit_rows(np.column_stack([-half[0] * np.sin(angle + first), half[1] * np.cos(angle + first)]) @ axes[:2])
    for upper in (False, True):
        chosen = triangles[level == upper]
        if not len(chosen):
            continue
        # A triangle over the seam goes on past the oval's end.
        past = np.zeros(chosen.shape, int) if upper else (np.ptp(angle[chosen], axis=1) > np.pi)[:, None] & (angle[chosen] < np.pi)
        keys, corner = np.unique(np.column_stack([chosen.ravel(), past.ravel()]), axis=0, return_inverse=True)
        used, over = keys.T
        uv = local[used][:, :2] * (1, -1) if upper else np.column_stack([np.interp(angle[used], around, length) + over * length[-1], -local[used, 2]])
        piece.add(corners[used], normals[used], axes[0] if upper else ahead[used], uv + seed * np.array([1.7, 2.9]), rain_on(corners[used], OPEN_AIR), shade[used], 0, corner.reshape(-1, 3))
        # What lies in the earth takes the sky of the turf over it.
        piece.lifts.append(np.maximum(0.3 - shade[used, 1], 0.0))


def unit_rows(rows):
    return rows / np.maximum(np.linalg.norm(rows, axis=1, keepdims=True), 1e-9)


def drawn(piece):
    """The ground as a piece's triangles draw it: a function from places (n x 2) to heights, the flat (0) where there is no triangle."""
    rows, corners = piece.table()
    a, b, c = (rows[corners[:, k], :3].astype(float) for k in range(3))
    turned = lambda u, v: u[..., 0] * v[..., 1] - u[..., 1] * v[..., 0]  # noqa: E731
    across = turned(b - a, c - a)
    keep = np.abs(across) > 1e-9
    a, b, c, across = a[keep], b[keep], c[keep], across[keep]
    ab, ac = b - a, c - a

    def height(places):
        out = np.zeros(len(places))
        for start in range(0, len(places), 400):
            p = np.asarray(places[start:start + 400], float)[:, None] - a[:, :2]
            u, v = turned(p, ac) / across, turned(ab, p) / across
            z = np.where((u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6), a[:, 2] + u * ab[:, 2] + v * ac[:, 2], 0.0)
            out[start:start + 400] = z.max(1)
        return out
    return height


# ---------------------------------------------------------------------------------------------------------------------
# The apron, and the hall's floor with it: one paving, its slabs, lines and damp all painted by its look.

def paving(level):
    """The hall's floor and the apron, as far as it is level."""
    piece = Piece('Paving')
    near = level == 0
    walls, shut, rim = M.SECTION[0, 0] + M.RIB_DEEP, M.POCKET_FRONT, 0.45

    def slab(ring, cuts, **more):
        piece.face(*((x, y, 0) for x, y in ring), UP, cuts, **more)
        if np.ptp([x for x, _ in ring]) > 0:
            piece.stops.append([(x, y, z) for x, y in ring for z in (0.0, -FLOOR_DEEP)])

    slab([(M.HALL_BACK, -walls), (shut, -walls), (shut, walls), (M.HALL_BACK, walls)], (8, 7) if near else (1, 1), weather=INSIDE)
    # Out to the end blocks as wide as the wings stand, then along the apron's edge.
    line = [(shut, walls), (M.WING_END, M.WING_INNER[1] + 0.5), (M.WING_END, M.WING_OUTER[1] + 0.3), (M.APRON_NEAR, APRON[0, 1] + rim)] + [(x, y + rim) for x, y in APRON[1:]]
    for (x0, y0), (x1, y1) in zip(line[:-1], line[1:]):
        slab([(x0, -y0), (x1, -y1), (x1, y1), (x0, y0)], (2 if near and x1 < 13 else 1, 6 if near and x1 < 32 else 1))
    low, high = M.WAITING_X
    side = [(low - rim, apron_half(low)), (high + rim, apron_half(high))]
    slab([*side, (high + rim, M.WAITING_Y + rim), (low - rim, M.WAITING_Y + rim)], (2, 2) if near else (1, 1))
    return piece


def strip(level):
    """The strip beyond the apron as the first bunker's has it, for the pictures: in the game every place lays its own, over its own land."""
    piece = Piece('Strip')
    near, end = level == 0, M.STRIP_HALF + 0.45
    bend = np.append(M.APRON_FAR + M.STRIP_BEND * np.linspace(0, 1, 5 if near else 2), M.STRIP_END)
    for x0, x1 in zip(bend[:-1], bend[1:]):
        z0, z1 = (float(M.strip_height(x)) for x in (x0, x1))
        piece.face((x0, -end, z0), (x1, -end, z1), (x1, end, z1), (x0, end, z0), UP)
    return piece


# ---------------------------------------------------------------------------------------------------------------------

def build(level, light=True):
    """All pieces of a level by name, their light laid on."""
    shell, leaves, works, wire = Piece('Shell'), Piece('Gate'), Piece('Works'), Piece('Wire')
    works.tells_thickness = True
    turf = mound(level)
    stones = rocks(level, drawn(turf))
    earth, stone = drawn(turf), drawn(stones)
    bed = lambda places: np.maximum(earth(places), stone(places))  # noqa: E731
    frame(shell, level)
    hall(shell, level)
    cloak(shell, level)
    tower(shell, works, level)
    boxes(shell, level)
    # The gate keeps no sky from anything: it is there or not.
    gate(leaves, level)
    mast(works, wire, level)
    if level < 2:
        poles(works, level)
        fence(works, wire, bed, level)
        lamps(works, level)
        stores(shell, wire, level)
    if level == 0:
        rails(works)
        fringe(wire)
        overgrown(wire, earth, stone)
        cutting_grass(wire, earth)
    pieces = [shell, leaves, works, wire, turf, stones, paving(level), strip(level)]
    lintel = [(M.PORTAL_BACK, s * M.MITRE[0], M.LINTEL_TOP) for s in (1, -1)]
    hill = [tuple(np.array(p, float) for p in (lintel[0], lintel[1], (-13.0, -18.0, 17.0), (-13.0, 21.0, 17.0)))]
    # The lamps shine in the hall and out over the threshold.
    lay_light(pieces, shell.blockers + hill, hall_lamps(), lambda p: (p[:, 0] < 8) & (p[:, 2] < 10.9) & (np.abs(p[:, 1]) < 19.5), (40, 12, 6)[level] if light else 1)
    dusk(shell, leaves)
    closed = strip_barrier(level)
    closed.sky, closed.lamp = np.ones(closed.count), np.zeros(closed.count)
    return {piece.name: piece for piece in pieces + [glow(level), closed]}


#: The least the turf has to lie under the concrete it meets, and over the hall (m).
TURF_UNDER, EARTH_OVER = 0.03, 0.5


def turf_keeps_off(level, pieces):
    """Whether the turf, as it is drawn at a level, lies under all concrete that is meant to be seen and well over the hall; prints both."""
    turf = drawn(pieces['Mound'])
    rows, corners = pieces['Shell'].table()
    cast = corners[(rows[corners[:, 0], 17] >= PAINT['cast']) & (rows[corners[:, 0], 5] > 0.3)]
    share = np.array([(i, j, 24 - i - j) for i in range(25) for j in range(25 - i)]) / 24
    spots = np.einsum('sk,tkc->tsc', share, rows[cast][:, :, :3].astype(float)).reshape(-1, 3)
    # What runs on under the turf on purpose is left out: the last of the walls' bevel, and all behind the lintel's and the beams'.
    outer = np.interp(spots[:, 0], [M.WING_LEVEL, M.WING_END], M.WING_OUTER) + M.BEVEL_WING * M.BEVEL_BARE
    spots = spots[(spots[:, 0] >= M.PORTAL_FRONT - M.BEVEL_TOP + 0.005) & ((spots[:, 0] < M.PORTAL_FRONT + 0.02) | (np.abs(spots[:, 1]) <= outer))]
    under = (spots[:, 2] - turf(spots[:, :2])).min()
    x, y = (k.ravel() for k in np.meshgrid(np.linspace(M.HALL_BACK - 0.5, M.PORTAL_BACK, 60), np.linspace(-18, 18, 73), indexing='ij'))
    over = (turf(np.column_stack([x, y])) - np.interp(np.abs(y), M.SECTION[2:0:-1, 0], M.SECTION[2:0:-1, 1]) - M.RIB_DEEP).min()
    # And the hall's cloak lies in the earth all over.
    s, t = (k.ravel()[:, None] for k in np.meshgrid(np.linspace(0, 1, 25), np.linspace(0, 1, 9)))
    skin = np.concatenate([(np.array(a) * (1 - s) + np.array(b) * s) * (1 - t) + (np.array(d) * (1 - s) + np.array(c) * s) * t for a, b, c, d in pieces['Shell'].buried])
    earth = (turf(skin[:, :2]) - skin[:, 2]).min()
    print('level %d: turf at least %.2f m under the concrete, earth over the hall at least %.2f m, over its cloak %.2f m' % (level, under, over, earth))
    return under >= TURF_UNDER and over >= EARTH_OVER and earth >= TURF_UNDER


#: How deep everything that stands on the hill has to end in the drawn turf (m); the wickets' doorways are free over their threshold (m).
FOOT_UNDER, THRESHOLD = 0.2, 0.1


def feet_in_turf(level, pieces):
    """Whether tower, boxes and mast end under the turf as it is drawn at a level; prints the least of each."""
    turf, least = drawn(pieces['Mound']), {}
    for name, corner in pieces['Shell'].feet + pieces['Works'].feet:
        under = float(turf(corner[None, :2])[0]) - corner[2]
        least[name] = min(least.get(name, under), under)
    print('level %d: feet under the turf: %s' % (level, ', '.join('%s %.2f m' % each for each in least.items())))
    return min(least.values()) >= FOOT_UNDER


def doorways_free(level, gate_):
    """Whether no steel of the leaves themselves crosses the wickets' doorways; the coarsest level has none."""
    if level == 2:
        return True
    rows, corners = gate_.table()
    steel = corners[~np.isin(rows[corners[:, 0], 18], [BONES.index('WicketRight'), BONES.index('WicketLeft')])]
    low, high = rows[steel][:, :, 1:3].min(1), rows[steel][:, :, 1:3].max(1)
    crossing = 0
    for s in (1, -1):
        near, far = sorted(s * y for y in M.WICKET['y'])
        crossing += int(((high[:, 0] > near + 1e-3) & (low[:, 0] < far - 1e-3) & (high[:, 1] > THRESHOLD) & (low[:, 1] < M.WICKET['high'] - 1e-3)).sum())
    print('level %d: %d triangles of the leaves cross the wickets\' doorways' % (level, crossing))
    return not crossing


def table_of(piece):
    """A piece's corners as they are written (centimetres), and its triangles."""
    rows, corners = piece.table()
    out = np.zeros((len(rows), COLUMNS + 1), np.float32)
    out[:, :18], out[:, 18], out[:, 19] = rows[:, :18], piece.lamp, rows[:, 18]
    out[:, 0:3] *= 100
    out[:, 11:13] *= 100
    if piece.name not in ('Wire', 'Glow'):
        out[:, 9:11] *= 100
    if piece.name == 'Rocks':
        out[:, 13] = 0.35 + 0.65 * piece.sky
    elif piece.name not in ('Mound', 'Glow'):
        out[:, 13] *= 0.25 + 0.75 * piece.sky
    return out, corners


def write(folder, name, level, table, corners):
    with open(os.path.join(folder, '%s_%d.piece' % (name, level)), 'wb') as file:
        file.write(struct.pack('<4s3i', b'IVBP', 1, len(table), len(corners)))
        file.write(table.astype('<f4').tobytes())
        file.write(corners.astype('<i4').tobytes())


def main():
    words = [word for word in sys.argv[1:] if word != 'quick']
    out = words[0] if words else os.path.join(ROOT, 'Local', 'Sources', 'Made', 'Bunker')
    os.makedirs(out, exist_ok=True)
    if not M.check():
        sys.exit('The measures do not fit each other: nothing is built.')
    if 'quick' not in sys.argv or not os.path.exists(os.path.join(out, 'Bunker_cast_n.png')):
        wire_sheet().save(os.path.join(out, 'Bunker_wire.png'))
        for name, sheet in zip('cn', cast_sheet()):
            sheet.save(os.path.join(out, 'Bunker_cast_%s.png' % name))
    for level in range(3):
        counts = {}
        # "quick" leaves the sky's light out, to look at shapes.
        pieces = build(level, 'quick' not in sys.argv)
        if level == 0:
            turf = drawn(pieces['Mound'])
            solids, rails = all_solids(pieces, turf), pieces['Works'].rails + pieces['Wire'].rails
            if not check_solids(solids, rails, turf):
                sys.exit('A body stands where one has to pass, or is missing under one\'s feet: see above.')
            write_solids(os.path.join(out, 'Bunker.solid'), solids, rails)
        if not all([turf_keeps_off(level, pieces), feet_in_turf(level, pieces), doorways_free(level, pieces['Gate'])]):
            sys.exit('Turf over the concrete or in the hall, a foot in the air or steel across a doorway: see above.')
        for name, piece in pieces.items():
            table, corners = table_of(piece)
            write(out, name, level, table, corners)
            # The strip is a map's own, and its barrier a mesh of its own.
            if name not in ('Strip', 'Barrier'):
                counts[name] = len(corners)
        print('level %d: the strip\'s barrier %d triangles' % (level, len(pieces['Barrier'].table()[1])))
        print('level %d: %d triangles in %d draws; %s' % (level, sum(counts.values()), sum(count > 0 for count in counts.values()), ', '.join('%s %d' % item for item in counts.items())))


if __name__ == '__main__':
    main()
