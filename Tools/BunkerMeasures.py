"""The aircraft bunker's measures, and the shape of the ground heaped over it: everything BuildBunker.py builds from and checks.

The bunker's own space, in metres: the middle of the threshold is the origin, X out of the gate, Y to the right of one who
walks out, Z up from the hall's floor. The numbers follow Local/Design/Bunker_Start_2026-12-27/Concept.md (third version)
and the two pictures it names; what the pictures alone could settle was fitted to them, corner by corner.
"""
import numpy as np

# The opening, and the hall's own section all the way in: half of it, from the floor up.
SECTION = np.array([(17.5, 0.0), (17.5, 7.7), (14.5, 10.5)])
LINTEL_TOP = 12.5
PORTAL_BACK, PORTAL_FRONT = -2.3, 0.6
UP = np.array([0.0, 0.0, 1.0])

# Lintel, slanting beams and wing walls are one band of concrete, as in the first picture. Lintel and beams have one plain front, at
# PORTAL_FRONT; where a beam lands, at WING_TOP, the band folds over in one level line and rakes down as the wing wall's top.
#: The wing walls: as broad at the foot as at the head, splayed outward a little; their inner and outer edge at both ends (Y).
WING_LEVEL, WING_END = 0.6, 12.0
WING_TOP, WING_LOW = 7.7, 1.8
WING_INNER, WING_OUTER = (18.2, 19.4), (22.2, 23.4)
#: Where the inner face stands on the ground at both ends (Y): it leans back at the jamb and stands upright at the wall's end.
WING_FOOT = (17.6, 19.4)
#: Where the upper edge of a beam's front meets the lintel's (y, z), and how far the bevel round the whole band goes back and outward from
#: there: at the lintel, and along the walls. Where the beams land it turns from the one way into the other (back, outward).
MITRE = (15.9, 12.2)
BEVEL_TOP, BEVEL_LANDING, BEVEL_WING = 0.3, (0.32, 0.34), 0.4
#: Behind the band hangs a second, lower beam, which hides the gate's slot: its lower corner (y, z). The fin goes under it. It hangs so far
#: back that the lintel's shadow covers it, and reaches back to the leaves: so it need not hang low to hide what is over them.
INNER_BEAM = (13.9, 10.0)
INNER_FRONT = -0.95

# The gate: four flat leaves on two tracks. The middle ones run before the outer ones, and all four end in pockets beside the jambs.
LEAF_WIDE, LEAF_HIGH, LEAF_THICK = 8.75, 10.55, 0.36
GATE_FRONT, GATE_BACK = -2.6, -3.1
POCKET_END = SECTION[0, 0] + LEAF_WIDE + 0.15
POCKET_FRONT, POCKET_BACK = PORTAL_BACK, -3.4
WICKET = dict(y=(12.3, 13.7), high=2.35)

HALL_BACK = -36.0
RIB_FIRST, RIB_EVERY, RIB_COUNT = -6.6, 4.5, 7
RIB_WIDE, RIB_DEEP = 0.55, 0.45

# The back way: from the back wall under the mound, round a bend, so that nobody holds hall and way with one look. It comes
# out where the hill is just high enough to cover it: at the concept's X -54 the turf is only a knee high.
PASSAGE = np.array([(-36.0, -9.0), (-41.5, -9.0), (-41.5, -4.0), (-48.5, -4.0)])
PASSAGE_HALF, PASSAGE_HIGH = 1.2, 2.5
#: Outside its door a paved cutting between two cheek walls, open to the sky: how far it is cut into the hill.
CUTTING_LONG = 5.4

# The mound by rows, straight between them: X, height in the middle, level out to +Y and -Y. Its foot lies at FOOT.
ROWS = np.array([(-53.0, 0.0, 18.0, 18.0), (-37.0, 11.6, 18.0, 18.0), (-25.0, 17.5, 21.0, 18.0), (-13.0, 17.5, 21.0, 18.0), (-3.0, 13.6, 27.0, 27.0), (0.0, 12.5, 27.0, 27.0)])
FOOT = (45.0, 44.0)
#: How steeply its front falls beside the portal, along the wing walls.
FRONT_FALL = 0.78
#: How much steeper the turf climbs from the slanting beams than elsewhere from the concrete: over the gate's pockets it has to be high soon.
BESIDE = 1.4
#: How softly the slopes run out into the flat at their foot (m).
TOE = 3.0
#: How far under the band's outermost edge the turf meets it, and how much of the walls' bevel it leaves bare.
EDGE_DROP = 0.05
BEVEL_BARE = 0.8
#: From here on (X) the turf falls away from the walls, so that their ends stand free of it; how high it still lies at the end, and how far it
#: comes round the end's outer corner: along the end's face (Y inward) and onto the paving's rim (x, y).
TURF_FALLS, TURF_LEFT = 6.5, 0.62
TURF_ROUND, TURF_RIM = 1.0, (14.3, 24.2)

# On and before it.
TOWER = np.array([-11.0, 16.4])
TOWER_TURN = np.radians(-39.0)
#: Its foot, and its walls' height at the crest. In the second picture it is 6 wide and at its front corner 7 high to the roof; 7 by 8 (the
#: concept's) stands a third too large beside the portal.
TOWER_SIDE, TOWER_WALL = 6.0, 1.7
#: How far the tower, the boxes and the mast go on under the turf at their middle (m): the slope falls away from under their corners.
TOWER_DEEP, BOX_DEEP, MAST_DEEP = 2.4, 3.0, 2.0
MAST = np.array([-14.0, -17.0])
MAST_HIGH = 14.0
BOXES = ((np.array([-15.0, -5.0]), np.radians(-36.0)), (np.array([-8.0, -19.0]), np.radians(-36.0)))
BOX = (4.4, 2.8, 1.8)
FLAGPOLE = np.array([-13.5, 9.0])
FLAGPOLE_HIGH = 10.0
BEACON = np.array([-13.0, -1.0])
BEACON_HIGH = 6.0

# The apron. The pictures' slabs narrow from the portal's width to the strip's; the waiting players' side opens off it.
APRON_NEAR, APRON_FAR = 14.0, 75.0
APRON_NEAR_HALF, STRIP_HALF = 24.0, 12.0
WAITING_X, WAITING_Y = (16.0, 45.0), 52.0
STRIP_END = 370.0
#: How the strip rises beyond the level apron, and how long the bend is it begins with: the place's own numbers, here those of the first bunker.
STRIP_RISE, STRIP_BEND = 0.036, 40.0

# The aircraft it is built for: span at the wing tips' height, fin, length, and its middle's place in the hall and on the apron.
AIRCRAFT = dict(span=28.6, tip=5.0, fin=8.8, length=23.0, hall=-17.0, stand=40.0)


def smooth(low, high, value):
    t = np.clip((np.asarray(value, float) - low) / (high - low), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def lattice(x, y, seed):
    """A value from 0 to 1 for each whole place."""
    n = (x.astype(np.int64) * 374761393 + y.astype(np.int64) * 668265263 + seed * 69069) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFF) / 65535.0


def lumps(x, y, size, seed):
    """Slow noise from 0 to 1, its lumps about size across."""
    x, y = np.asarray(x, float) / size, np.asarray(y, float) / size
    ix, iy = np.floor(x), np.floor(y)
    fx, fy = x - ix, y - iy
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    low = lattice(ix, iy, seed) * (1 - fx) + lattice(ix + 1, iy, seed) * fx
    high = lattice(ix, iy + 1, seed) * (1 - fx) + lattice(ix + 1, iy + 1, seed) * fx
    return low * (1 - fy) + high * fy


def lower(a, b, soft):
    """The lower of two heights, their meeting rounded off."""
    share = np.clip(0.5 + 0.5 * (b - a) / soft, 0, 1)
    return b + (a - b) * share - soft * share * (1 - share)


def half_width(z):
    """Half the opening's width at a height."""
    return np.interp(z, SECTION[:, 1], SECTION[:, 0])


def wing_top(x):
    """The wing walls' top at a distance before the portal."""
    return np.interp(x, [WING_LEVEL, WING_END], [WING_TOP, WING_LOW])


def wing_inner(x, z):
    """The inner face of a wing wall (Y), from its foot to its upper edge."""
    foot, top = (np.interp(x, [WING_LEVEL, WING_END], ends) for ends in (WING_FOOT, WING_INNER))
    return foot + (top - foot) * np.asarray(z, float) / wing_top(x)


def beam_edge():
    """The outermost edge of a slanting beam, behind its bevel: where it lands and where it meets the lintel (x, y, z)."""
    along = np.array([WING_OUTER[0] - MITRE[0], WING_TOP - MITRE[1]])
    out = np.array([-along[1], along[0]]) / np.linalg.norm(along)
    high = np.array(MITRE) + out * BEVEL_TOP
    high = high + along * (LINTEL_TOP - high[1]) / along[1]
    back, outward = BEVEL_LANDING
    return np.array([(PORTAL_FRONT - back, WING_OUTER[0] + outward, WING_TOP), (PORTAL_FRONT - BEVEL_TOP, *high)])


def concrete_edge():
    """
    The line where turf meets concrete, from before the right wall's end over the lintel to before the left one's: its corners (x, y, z).
    Every level of the mound keeps them all, so that no turf cuts across the concrete.
    """
    out, down = BEVEL_WING * BEVEL_BARE, BEVEL_WING * BEVEL_BARE - 0.02
    landing, mitre = beam_edge()
    outer = lambda x: float(np.interp(x, [WING_LEVEL, WING_END], WING_OUTER))  # noqa: E731
    side = np.array([(*TURF_RIM, -0.1), (WING_END + 0.02, WING_OUTER[1] - TURF_ROUND, -0.05), (WING_END + 0.02, WING_OUTER[1] + BEVEL_WING - 0.02, TURF_LEFT),
                     (TURF_FALLS, outer(TURF_FALLS) + out, float(wing_top(TURF_FALLS)) - down), (landing[0] + 0.4, outer(WING_LEVEL) + out + 0.03, float(wing_top(landing[0] + 0.4)) - down),
                     landing - UP * EDGE_DROP, mitre - (0.15, 0, -0.02)])
    return np.concatenate([side, side[::-1] * (1, -1, 1)])


_EDGE = concrete_edge()


def near_edge(x, y):
    """How far (on the plan) from the concrete's edge a place is, and how high that edge is there."""
    point = np.stack([np.asarray(x, float), np.asarray(y, float)], -1)
    best, height = np.full(point.shape[:-1], 1e9), np.zeros(point.shape[:-1])
    for a, b in zip(_EDGE[:-1], _EDGE[1:]):
        along = b[:2] - a[:2]
        t = np.clip(((point - a[:2]) @ along) / max(along @ along, 1e-9), 0, 1)
        d = np.linalg.norm(point - (a[:2] + t[..., None] * along), axis=-1)
        closer = d < best
        best, height = np.where(closer, d, best), np.where(closer, a[2] + (b[2] - a[2]) * t, height)
    return best, height


def slope(inside, rise):
    """A slope's height at a distance in from its foot: hollow at the foot, as a natural bank is, and on down under the ground outside it."""
    inside = np.asarray(inside, float)
    return rise * ((inside + np.hypot(inside, TOE)) / 2 - 0.1 * TOE) + 0.45 * np.minimum(inside + 2.2 * TOE, 0)


def roof(x, y):
    """The mound's own slopes, as if no portal had been cut into it."""
    x, y = np.asarray(x, float), np.asarray(y, float)
    side = np.abs(y)
    high = np.interp(x, ROWS[:, 0], ROWS[:, 1])
    level = np.where(y > 0, np.interp(x, ROWS[:, 0], ROWS[:, 2]), np.interp(x, ROWS[:, 0], ROWS[:, 3]))
    foot = np.where(y > 0, *FOOT)
    # Its ridges are rounded and its foot is no ruled line.
    wander = (1.4 * np.sin(x / 7.3 + 0.4) + 0.9 * np.sin(x / 3.9 + np.sign(y) * 1.7)) * smooth(30, 38, side)
    flank = slope(foot + wander - side, high / (foot - level))
    # On the players' side its front foot draws back beside the pocket, off the paving where they wait.
    ahead = slope(ROWS[-1, 1] / FRONT_FALL - 3.6 * smooth(25, 30, y) - x, FRONT_FALL)
    behind = slope(x - ROWS[0, 0] + 0.6 + 0.6 * np.sin(y / 8.3), ROWS[1, 1] / (ROWS[1, 0] - ROWS[0, 0]))
    top = high + 0.35 + 0.25 * np.sin(y / 6.0) * smooth(-3, -12, x)
    return lower(lower(top, np.where(x > -1, ahead, 99.0), 0.8), lower(flank, np.where(x < -30, behind, 99.0), 0.8), 0.7)


def ground(x, y):
    """How high the mound stands at a place outside the concrete."""
    x, y = np.asarray(x, float), np.asarray(y, float)
    away, edge = near_edge(x, y)
    # Level enough over the gate's pockets that nothing of them shows.
    rough = smooth(1, 7, away) * (1 - 0.8 * smooth(9, 4, np.abs(np.abs(y) - 22.0)) * smooth(8, 4, np.abs(x + 3)))
    # Over the hall's back end it only rises: there the earth is thinnest.
    sunk = 0.5 - 0.45 * smooth(-28, -34, x) * smooth(23, 17, np.abs(y))
    body = roof(x, y) + (lumps(x, y, 9.0, 3) - sunk) * 1.1 * rough + (lumps(x, y, 3.7, 4) - sunk) * 0.4 * rough
    beside = smooth(15.5, 19.0, np.abs(y)) * smooth(1.6, 0.2, x)
    body = np.maximum(body, edge - 0.6 * away)
    height = lower(edge + (0.42 + BESIDE * beside) * away, body, 0.5) + 0.125 * smooth(1.2, 0, away)
    # The hill's corner beside each slanting beam is cut back to one even slope from the pocket down: there the ledges lie on it.
    corner = smooth(22.0, 24.0, np.abs(y)) * smooth(30.0, 27.0, np.abs(y)) * smooth(3.5, 1.5, x) * smooth(-4.0, -2.5, x)
    height = height + (lower(height, 12.9 - 1.1 * (x + 2.0), 0.5) - height) * corner
    # However uneven, its front foot ends before the waiting side's paving.
    return np.where((y > WING_OUTER[1]) & (x > 4), np.minimum(height, (WAITING_X[0] - 0.7 - x) * 0.7), height)


def strip_height(x):
    """How high the strip lies at a distance before the gate."""
    on = np.clip(np.asarray(x, float), APRON_FAR, STRIP_END) - APRON_FAR
    return STRIP_RISE * np.where(on < STRIP_BEND, on ** 2 / (2 * STRIP_BEND), on - STRIP_BEND / 2)


def leaf_places(share):
    """The four leaves' inner and outer edges (Y) and their plane (X) while the gate is open by a share: right middle, right outer, left middle, left outer."""
    out = []
    for sign in (1, -1):
        for first, plane in ((0.0, GATE_FRONT), (LEAF_WIDE, GATE_BACK)):
            at = first + (SECTION[0, 0] - first) * share
            out.append((sign, at, at + LEAF_WIDE, plane))
    return out


def check():
    """Whether the gate finds its room in the mound and the aircraft its own in the hall; prints both, true if they do."""
    fine = True
    for sign in (1, -1):
        x, y = np.meshgrid(np.linspace(POCKET_BACK - 0.3, POCKET_FRONT + 0.3, 9), sign * np.linspace(SECTION[0, 0], POCKET_END + 0.3, 30), indexing='ij')
        cover = ground(x, y) - (LEAF_HIGH + 0.1)
        at = np.unravel_index(cover.argmin(), cover.shape)
        fine &= bool(cover.min() > 0.2)
        print('pocket at Y %+.1f to %+.1f: earth over the open leaves at least %.2f m (at X %.1f, Y %+.1f)' % (sign * SECTION[0, 0], sign * POCKET_END, cover.min(), x[at], y[at]))
    x, y = np.meshgrid(np.linspace(HALL_BACK - 0.6, GATE_BACK - 1, 40), np.linspace(-18.2, 18.2, 40), indexing='ij')
    roofed = ground(x, y) - np.interp(np.abs(y), [14.5, 17.5], [SECTION[2, 1], SECTION[1, 1]]) - RIB_DEEP
    fine &= bool(roofed.min() > 0.5)
    print('earth over the hall at least %.1f m' % roofed.min())
    side = half_width(AIRCRAFT['tip']) - AIRCRAFT['span'] / 2
    print('beside each wing tip %.2f m, over the fin %.2f m in the hall and %.2f m under the beam before the gate, nose to gate %.1f m, behind the tail %.1f m' % (
        side, SECTION[2, 1] - AIRCRAFT['fin'], INNER_BEAM[1] - AIRCRAFT['fin'], GATE_BACK - (AIRCRAFT['hall'] + AIRCRAFT['length'] / 2), AIRCRAFT['hall'] - AIRCRAFT['length'] / 2 - HALL_BACK))
    x, y = np.meshgrid(np.arange(-70, 25, 0.5), np.arange(-70, 70, 0.5), indexing='ij')
    foot = ground(x, y) > 0.05
    print('mound: %.0f wide, %.0f deep, crest %.1f' % (np.ptp(y[foot]), np.ptp(x[foot]), ground(x, y)[x < -2].max()))
    return fine and side > 1.5 and INNER_BEAM[1] - AIRCRAFT['fin'] > 0.75


if __name__ == '__main__':
    print('fits' if check() else 'does not fit')
