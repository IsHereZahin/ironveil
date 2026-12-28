"""What stops a player and a shot at the aircraft bunker: convex bodies, written for the game's importer (IronveilBunkerModel.cpp).

What stands on the bunker brings its own bodies along from where it is drawn (Piece.stops). Here are the hall and the frame, the back
way, and the hill, whose drawn turf is laid out in patches that each lie within TURF_OFF of it. What only a player must not pass, as he
could between a fence's wires, a mast's bars or a gallery's rails, is kept apart: shots and the camera go through it.

check_solids() looks for a body in every place that has to be free, and for a gap under everything drawn to stand on.
"""
import struct

import numpy as np

import BunkerMeasures as M
from BunkerCraft import UP, Frame, unit

#: How far a patch of the hill's body may stand over the drawn turf, how thick it is at its corners (m), and of how many cells it may be.
TURF_OFF, TURF_THICK, TURF_CELLS = 0.1, 0.9, 16
#: How deep the bodies under the floors go (m).
FLOOR_DEEP = 0.6
#: How thick the walls' bodies are, and how much earth stays between the hill's body and what is hollow under it (m).
WALL, HOLLOW_FREE = 0.8, 0.12
#: How near one another a rock's corners are taken for one (m).
ROCK_BLUNT = 0.35
#: How high a player steps and how steep he walks; how much room he takes, a little more than his capsule (m).
STEP, STEEPEST, BODY, TALL = 0.45, 44.0, 0.42, 1.9


# ---------------------------------------------------------------------------------------------------------------------
# Convex bodies.

def planes_of(points):
    """The planes (a, b, c, d: inside where a x + b y + c z <= d) round the hull of a few points."""
    p = np.asarray(points, float)
    i, j, k = np.array([(i, j, k) for i in range(len(p)) for j in range(i + 1, len(p)) for k in range(j + 1, len(p))]).T
    normal = np.cross(p[j] - p[i], p[k] - p[i])
    size = np.linalg.norm(normal, axis=1)
    keep = size > 1e-6
    normal, at = normal[keep] / size[keep, None], p[i[keep]]
    far = (normal * at).sum(1)
    side = p @ normal.T - far
    over, under = side.max(0) < 1e-5, side.min(0) > -1e-5
    planes = np.concatenate([np.column_stack([normal, far])[over], -np.column_stack([normal, far])[under]])
    return np.unique(planes.round(6), axis=0)


def spanned(points):
    """The points that span the hull, without those inside it, on its faces or on its edges."""
    p = np.unique(np.asarray(points, float).round(4), axis=0)
    planes = planes_of(p)
    on = np.abs(p @ planes[:, :3].T - planes[:, 3]) < 2e-4
    # A corner of the hull lies on planes that look at least three ways.
    corner = [np.linalg.matrix_rank(planes[row, :3], tol=1e-3) == 3 for row in on]
    return p[corner]


def height_in(planes, places, top=True):
    """How high a hull's top (or bottom) lies at places on the plan; nan beside it."""
    a, b, c, d = planes.T
    x, y = np.asarray(places, float).T
    with np.errstate(divide='ignore', invalid='ignore'):
        level = (d - np.outer(x, a) - np.outer(y, b)) / c
    up = np.where(c > 1e-6, level, np.inf).min(1)
    low = np.where(c < -1e-6, level, -np.inf).max(1)
    beside = (np.where(np.abs(c) <= 1e-6, np.outer(x, a) + np.outer(y, b) - d, -1.0) > 1e-6).any(1)
    return np.where(beside | (low > up + 1e-6), np.nan, up if top else low)


class Body:
    """A convex body to look things up in: its planes, and the box round it that says quickly where it is not."""

    def __init__(self, points):
        points = np.asarray(points, float)
        self.planes, self.low, self.high = planes_of(points), points.min(0), points.max(0)

    def top(self, spot):
        """How high its top lies at one place on the plan; nan beside it."""
        return height_in(self.planes, [spot])[0] if (self.low[:2] <= spot).all() and (self.high[:2] >= spot).all() else np.nan

    def holds(self, points):
        """Which points lie in it."""
        out = ((points >= self.low) & (points <= self.high)).all(1)
        out[out] = (points[out] @ self.planes[:, :3].T <= self.planes[:, 3]).all(1)
        return out


def box(low, high):
    return [(x, y, z) for x in (low[0], high[0]) for y in (low[1], high[1]) for z in (low[2], high[2])]


# ---------------------------------------------------------------------------------------------------------------------
# The bunker's own.

def hall():
    """The hall's walls with their ribs, the ceiling, and the solid earth beside the gate that the pockets are in."""
    (jamb, kink), (soffit, ceiling) = M.SECTION[1], M.SECTION[2]
    walls, back, front = jamb + M.RIB_DEEP, M.HALL_BACK, M.RIB_FIRST + M.RIB_WIDE / 2
    out = [box((back, -soffit, ceiling + M.RIB_DEEP), (M.POCKET_BACK, soffit, ceiling + WALL))]
    for s in (1, -1):
        side = lambda x0, x1, y0, y1, z0, z1: box((x0, min(s * y0, s * y1), z0), (x1, max(s * y0, s * y1), z1))  # noqa: E731
        out.append(side(back, front, walls, walls + WALL, -0.5, kink + 0.2))
        # As deep as the ribs from the last of them to the gate, and on beside it: nobody gets into a pocket.
        out.append(side(front, M.PORTAL_BACK, jamb, walls + WALL, -0.5, kink + 0.2))
        out.append([(x, s * y, z) for x in (back, M.POCKET_BACK) for y, z in ((walls, kink), (soffit, ceiling + M.RIB_DEEP), (walls + WALL, kink), (soffit, ceiling + M.RIB_DEEP + WALL))])
        for k in range(M.RIB_COUNT):
            at = M.RIB_FIRST - k * M.RIB_EVERY
            out.append(side(at - M.RIB_WIDE / 2, at + M.RIB_WIDE / 2, jamb, walls + 0.1, -0.5, kink))
    door, half = float(M.PASSAGE[0, 1]), M.PASSAGE_HALF
    top = ceiling + M.RIB_DEEP
    for y0, y1, low in ((-walls, door - half, -0.5), (door - half, door + half, M.PASSAGE_HIGH), (door + half, walls, -0.5)):
        out.append(box((back - 0.4, y0, low), (back, y1, top)))
    return out


def frame():
    """Lintel, slanting beams, jambs and wing walls."""
    out = []
    (jamb, kink), (soffit, low), (side, high), landing = M.SECTION[1], M.SECTION[2], M.MITRE, M.WING_OUTER[0]
    front, back, bevel = M.PORTAL_FRONT, M.PORTAL_BACK, M.BEVEL_TOP
    out.append([(x, s * y, z) for s in (1, -1) for x, y, z in ((front, soffit, low), (back, soffit, M.INNER_BEAM[1]), (front, side, high), (front - bevel, side, M.LINTEL_TOP), (back, side, M.LINTEL_TOP))])
    beam_landing, _ = M.beam_edge()
    for s in (1, -1):
        slant = [(front, M.WING_INNER[0], kink), (back, jamb, kink), (front, soffit, low), (back, soffit, low), (front, side, high), (front - bevel, side + 0.1, M.LINTEL_TOP), (back, side + 0.1, M.LINTEL_TOP), (front, landing, kink), tuple(beam_landing), (back, landing, kink)]
        jambs = [(front, M.WING_FOOT[0], -0.5), (front, M.WING_INNER[0], kink), (back, jamb, -0.5), (back, jamb, kink), (front, landing, -0.5), (front, landing, kink), (back, landing, -0.5), (back, landing, kink)]
        end, lowest = M.WING_END, M.WING_LOW
        wing = [(front, M.WING_FOOT[0], -0.5), (front, M.WING_INNER[0], kink), (front, landing, kink), (front, landing + M.BEVEL_WING, kink - M.BEVEL_WING), (front, landing + M.BEVEL_WING, -0.5),
                (end, M.WING_FOOT[1], -0.5), (end, M.WING_INNER[1], lowest), (end, M.WING_OUTER[1], lowest), (end, M.WING_OUTER[1] + M.BEVEL_WING, lowest - M.BEVEL_WING), (end, M.WING_OUTER[1] + M.BEVEL_WING, -0.5)]
        out += [[(x, s * y, z) for x, y, z in part] for part in (slant, jambs, wing)]
    return out


def passage():
    """The back way: floor, walls and ceiling of each stretch, and the floor of the cutting before its door."""
    out, line, half, high, thick = [], M.PASSAGE, M.PASSAGE_HALF, M.PASSAGE_HIGH, 0.3
    last = len(line) - 2
    for k, (a, b) in enumerate(zip(line[:-1], line[1:])):
        ahead = unit(np.append(b - a, 0.0))
        place, long = Frame((*a, 0.0), axes=[ahead, np.cross(UP, ahead), UP]), np.linalg.norm(b - a)
        # Each stretch goes on past the corners at its ends, but for the first, which begins at the hall's back wall, and the last, which ends at the door.
        start, stop = (0.0 if k == 0 else -half), (long if k == last else long + half)
        turn = [np.cross(unit(np.append(line[n + 1] - line[n], 0.0)), unit(np.append(line[n + 2] - line[n + 1], 0.0)))[2] if 0 <= n < last else 0.0 for n in (k - 1, k)]
        out.append([place(*p) for p in box((start, -half - thick, -FLOOR_DEEP), (stop + (M.CUTTING_LONG + 1.5 if k == last else 0.0), half + thick, 0.02))])
        out.append([place(*p) for p in box((start, -half - thick, high), (stop, half + thick, high + thick))])
        for s in (1, -1):
            # The wall on the inner side of a bend ends where the other stretch opens.
            low = start + (2 * half if turn[0] * s > 0 else 0.0)
            top = stop - (2 * half if turn[1] * s > 0 else 0.0)
            wall = sorted((s * half, s * (half + thick)))
            out.append([place(*p) for p in box((low, wall[0], -0.5), (top, wall[1], high))])
        # Across the end of a stretch that turns there.
        for bends, at in ((turn[0], start - thick), (turn[1], stop)):
            if bends:
                out.append([place(*p) for p in box((at, -half - thick, -0.5), (at + thick, half + thick, high))])
    return out


# ---------------------------------------------------------------------------------------------------------------------
# The hill.

def hollow(places):
    """How high the highest hollow under the hill reaches at places on the plan: the hall, the back way, the leaves' pockets; -9 where there is none."""
    x, y = np.asarray(places, float).T
    side = np.abs(y)
    out = np.full(len(x), -9.0)
    inside = (x > M.HALL_BACK - 0.5) & (x < M.PORTAL_BACK) & (side < M.SECTION[0, 0] + M.RIB_DEEP + 0.3)
    out = np.where(inside, np.interp(side, M.SECTION[2:0:-1, 0], M.SECTION[2:0:-1, 1]) + M.RIB_DEEP, out)
    out = np.where((x > M.POCKET_BACK - 0.1) & (x < M.POCKET_FRONT + 0.1) & (side < M.POCKET_END), np.maximum(out, M.LEAF_HIGH), out)
    for a, b in zip(M.PASSAGE[:-1], M.PASSAGE[1:]):
        low, high = np.minimum(a, b) - M.PASSAGE_HALF - 0.3, np.maximum(a, b) + M.PASSAGE_HALF + 0.3
        out = np.where((x > low[0]) & (x < high[0]) & (y > low[1]) & (y < high[1]), np.maximum(out, M.PASSAGE_HIGH), out)
    return out


def hill(mound, turf):
    """The drawn turf in patches of neighbouring cells, each a body with straight sides."""
    table, corners = mound.table()
    columns, rows = mound.grid
    grid = table[:, :3].astype(float).reshape(columns, rows, 3)
    drawn = np.zeros((columns - 1, rows - 1), bool)
    across, along = corners // rows, corners % rows
    drawn[across.min(1), along.min(1)] = True
    # What lies under the floor all over is no part of it.
    drawn &= np.maximum.reduce([grid[:-1, :-1, 2], grid[1:, :-1, 2], grid[1:, 1:, 2], grid[:-1, 1:, 2]]) > -0.3
    share = np.linspace(0, 1, 4)
    u, v = (k.ravel() for k in np.meshgrid(share, share))

    def body(c0, c1, r0, r1):
        """The patch over the cells c0..c1, r0..r1 if it keeps to the turf, else None."""
        top = grid[c0:c1 + 1, r0:r1 + 1].reshape(-1, 3)
        thick = np.minimum(TURF_THICK, np.maximum(top[:, 2] - hollow(top[:, :2]) - HOLLOW_FREE, 0.1))
        points = np.concatenate([top, top - UP * thick[:, None]])
        planes = planes_of(points)
        a, b, c, d = (grid[c0 + i:c1 + i, r0 + j:r1 + j].reshape(-1, 1, 3) for i, j in ((0, 0), (1, 0), (1, 1), (0, 1)))
        w = lambda f: f[None, :, None]  # noqa: E731
        spots = ((a * w(1 - u) + b * w(u)) * w(1 - v) + (d * w(1 - u) + c * w(u)) * w(v)).reshape(-1, 3)[:, :2]
        real = turf(spots)
        high, low = height_in(planes, spots), height_in(planes, spots, False)
        known = real > -0.2
        if np.nanmax(np.where(known, high - real, -1)) > TURF_OFF:
            return None
        if np.nanmin(low - hollow(spots)) < 0.02:
            return None
        return spanned(points)

    free, out = drawn.copy(), []
    for r in range(rows - 1):
        for c in range(columns - 1):
            if not free[c, r]:
                continue
            best, c1, r1 = body(c, c + 1, r, r + 1), c + 1, r + 1
            if best is None:
                # A cell too bent for one body is two, as its two triangles are.
                out += halves(grid[c:c + 2, r:r + 2], turf)
            grown = best is not None
            while grown and (c1 - c) * (r1 - r) < TURF_CELLS:
                grown = False
                for a, b in ((c1 + 1, r1), (c1, r1 + 1)):
                    wider = body(c, a, r, b) if a < columns and b < rows and free[c:a, r:b].all() else None
                    if wider is not None:
                        best, c1, r1, grown = wider, a, b, True
            free[c:c1, r:r1] = False
            if best is not None:
                out.append(best)
    return out


def halves(cell, turf):
    """The two triangles of one cell as bodies, split as it is drawn."""
    ring = [cell[0, 0], cell[1, 0], cell[1, 1], cell[0, 1]]
    middle = lambda i, j: (ring[i] + ring[j]) / 2  # noqa: E731
    straight = abs(float(turf(middle(0, 2)[None, :2])[0]) - middle(0, 2)[2]) <= abs(float(turf(middle(1, 3)[None, :2])[0]) - middle(1, 3)[2])
    out = []
    for three in ((0, 1, 2), (0, 2, 3)) if straight else ((0, 1, 3), (1, 2, 3)):
        top = np.array([ring[k] for k in three])
        if np.linalg.norm(np.cross(top[1] - top[0], top[2] - top[0])[:]) < 1e-3:
            continue
        thick = np.minimum(TURF_THICK, np.maximum(top[:, 2] - hollow(top[:, :2]) - HOLLOW_FREE, 0.1))
        out.append(np.concatenate([top, top - UP * thick[:, None]]))
    return out


def blunted(points):
    """A rock's corners, those close together taken for one: the one farthest out."""
    points = spanned(points)
    middle, kept = points.mean(0), []
    for point in points[np.argsort(-np.linalg.norm(points - middle, axis=1))]:
        if all(np.linalg.norm(point - other) > ROCK_BLUNT for other in kept):
            kept.append(point)
    return np.array(kept)


# ---------------------------------------------------------------------------------------------------------------------
# The ways through and over it.

#: On the land beside the hill, whose height only the place knows (Z, m).
LAND = -100.0
#: The watch tower's rear side, where its stair is.
_REAR = Frame((*M.TOWER, 0.0), M.TOWER_TURN + np.pi)
#: The ways one has to be able to walk, there and back (X, Y); the game's own check walks them too (ironveil.WalkRoutes). A place on the land
#: has LAND for its height, and the first of a way under a roof its own; the others lie on what one stands on there.
WAYS = {
    'over the crest': [(-26.0, -48.0, LAND), (-24.5, -40.0), (-21.5, -26.0), (-18.6, -17.5), (-17.3, -14.4), (-18.2, -9.0), (-18.6, -3.0), (-18.3, 6.0), (-18.0, 12.0), (-18.6, 20.0), (-19.5, 30.0), (-21.0, 41.0), (-22.0, 49.0, LAND)],
    'up the watch tower': [(-18.0, 12.0)] + [tuple(_REAR(*place, 0)[:2]) for place in ((3.4, 3.4), (3.4, -2.2), (2.5, -1.35), (0.8, -1.0))],
    'the back way into the hall': [(-60.0, -4.0, LAND), (-54.0, -4.0), (-41.5, -4.0), (-41.5, -9.0), (-33.0, -9.0), (-10.0, -13.0), (4.0, -13.0)],
    'the small door on the right': [(-12.0, 9.0, 0.0), (-6.0, 13.0), (4.0, 13.0), (14.0, 12.0)],
    'round the right flank': [(17.0, -31.0, LAND), (9.0, -44.0, LAND), (-22.0, -50.0, LAND), (-46.0, -38.0, LAND), (-60.0, -14.0, LAND), (-60.0, -4.0, LAND)],
    'round the left flank': [(14.0, 54.5, LAND), (-20.0, 51.0, LAND), (-46.0, 40.0, LAND), (-60.0, 14.0, LAND), (-60.0, -4.0, LAND)],
}


def floor_at(bodies, spot, below):
    """The highest top of a body at a place on the plan, of those no higher than `below`; nan where there is none."""
    tops = [body.top(spot) for body in bodies]
    return max((top for top in tops if top <= below), default=np.nan)


def ways(bodies):
    """The ways with the height of every place: where it is not given, the floor one comes to on the way there."""
    out = {}
    for name, places in WAYS.items():
        line, z = [], 99.0
        for place in places:
            if len(place) == 3:
                line.append(place)
                z = place[2] if place[2] != LAND else 99.0
                continue
            if line and line[-1][2] != LAND:
                for spot in between(line[-1], place):
                    z = floor_at(bodies, spot, z + STEP)
            else:
                z = floor_at(bodies, place, 99.0)
            line.append((*place, z))
        out[name] = line
    return out


def between(a, b, every=0.2):
    """Places on the plan from one to another, the last one with them."""
    a, b = np.asarray(a, float)[:2], np.asarray(b, float)[:2]
    count = max(1, int(np.ceil(np.linalg.norm(b - a) / every)))
    return [a + (b - a) * k / count for k in range(1, count + 1)]


# ---------------------------------------------------------------------------------------------------------------------
# Whether it is right.

def walked(name, line, bodies, rails):
    """What hinders one who walks a way: too steep, too high a step, no floor, or a body in his way."""
    around = np.array([(np.cos(t), np.sin(t)) for t in np.arange(8) * np.pi / 4])
    faults, steepest = [], 0.0
    for a, b in zip(line[:-1], line[1:]):
        if LAND in (a[2], b[2]):
            continue
        z, trail = a[2], [a[2]]
        for spot in between(a, b):
            floor = floor_at(bodies, spot, z + STEP)
            if not floor > z - 1.0:
                faults.append('no floor at (%.1f, %.1f)' % tuple(spot))
                break
            z = floor
            trail.append(z)
            # A body round him, over the height he steps up to.
            here = np.array([(*(spot + way * BODY), z + high) for way in around for high in (STEP + 0.12, 1.0, TALL)])
            if any(body.holds(here).any() for body in bodies + rails):
                faults.append('no room at (%.1f, %.1f, %.1f)' % (*spot, z))
        if len(trail) > 5:
            # Over one metre, as the capsule feels it.
            rise = np.abs(np.array(trail[5:]) - np.array(trail[:-5])).max() / (5 * np.hypot(b[0] - a[0], b[1] - a[1]) / (len(trail) - 1))
            steepest = max(steepest, float(np.degrees(np.arctan(rise))))
    if steepest > STEEPEST:
        faults.append('too steep')
    print('way %s: steepest %.0f degrees; %s' % (name, steepest, ', '.join(faults[:4]) or 'free'))
    return not faults


def free_places():
    """Places that no body may take: the aircraft's and everybody's way out of the hall, and where the players wait and run aboard."""
    grid = lambda xs, ys, zs: np.stack(np.meshgrid(xs, ys, zs, indexing='ij'), -1).reshape(-1, 3)  # noqa: E731
    hall_ = grid(np.arange(M.HALL_BACK + 0.2, M.APRON_NEAR, 0.5), np.arange(-17.4, 17.41, 0.4), np.arange(0.1, 10.0, 0.45))
    hall_ = hall_[np.abs(hall_[:, 1]) < np.where(hall_[:, 0] > M.PORTAL_FRONT, np.minimum(M.wing_inner(np.clip(hall_[:, 0], M.WING_LEVEL, M.WING_END), 0), 17.4), M.half_width(hall_[:, 2])) - 0.08]
    waiting = grid(np.arange(17.0, 43.41, 0.4), np.arange(22.0, 50.21, 0.4), np.arange(0.1, 2.6, 0.4))
    boarding = grid(np.arange(20.0, 42.01, 0.4), np.arange(0.0, 25.01, 0.4), np.arange(0.1, 2.6, 0.4))
    away = grid(np.arange(12.0, 75.0, 0.5), np.arange(-12.0, 12.01, 0.5), np.arange(0.1, 9.0, 0.6))
    return dict(hall=hall_, waiting=waiting, boarding=boarding, taxiing=away)


def check_solids(solids, rails, turf):
    """Whether every place that has to be free is free, the drawn turf has its body under it and every way can be walked; prints all three."""
    fine = True
    bodies = {name: [Body(points) for points in part] for name, part in solids.items()}
    print('bodies: %s; for players alone %d' % (', '.join('%s %d' % (name, len(part)) for name, part in solids.items()), len(rails)))
    for place, points in free_places().items():
        for name, part in bodies.items():
            # Stores stand in the hall at its walls.
            if place == 'hall' and name == 'stands':
                continue
            taken = np.any([body.holds(points) for body in part], 0)
            if taken.any():
                fine = False
                print('%s: %d places taken by %s, the first at %s' % (place, taken.sum(), name, points[taken][0]))
    x, y = (k.ravel() for k in np.meshgrid(np.arange(-56.0, 13.0, 0.6), np.arange(-46.0, 46.0, 0.6), indexing='ij'))
    spots = np.column_stack([x, y])
    seen = turf(spots)
    spots, seen = spots[seen > 0.1], seen[seen > 0.1]
    top = np.fmax.reduce([height_in(body.planes, spots) for body in bodies['hill']])
    off = top - seen
    bare = np.isnan(off) | (off < -0.05)
    print('the hill\'s body: %.2f m over the drawn turf at most, missing or under it at %d of %d places' % (np.nanmax(off), bare.sum(), len(off)))
    fine &= not bare.any()
    every = [body for part in bodies.values() for body in part]
    fenced = [Body(points) for points in rails]
    for name, line in ways(every).items():
        fine &= walked(name, line, every, fenced)
    return bool(fine)


# ---------------------------------------------------------------------------------------------------------------------

def all_solids(pieces, turf):
    """Every body by where it comes from: a list of the corners of each."""
    return dict(hall=hall(), frame=frame(), passage=passage(), hill=hill(pieces['Mound'], turf), rocks=[blunted(points) for points in pieces['Rocks'].stops],
                floor=pieces['Paving'].stops, stands=[spanned(points) for name in ('Shell', 'Works', 'Wire') for points in pieces[name].stops])


def write_solids(path, solids, rails):
    """
    'IVBS', version, how many bodies stop everything, how many only a player, how many ways there are; each body's number of corners and
    its corners (cm); each way's name (length, letters), number of places and its places (cm).
    """
    whole = [np.asarray(points, float) for part in solids.values() for points in part]
    rails = [np.asarray(points, float) for points in rails]
    routes = ways([Body(points) for points in whole])
    with open(path, 'wb') as file:
        file.write(struct.pack('<4s4i', b'IVBS', 1, len(whole), len(rails), len(routes)))
        for points in whole + rails:
            file.write(struct.pack('<i', len(points)) + (points * 100).astype('<f4').tobytes())
        for name, places in routes.items():
            file.write(struct.pack('<i', len(name)) + name.encode('ascii') + struct.pack('<i', len(places)) + (np.array(places) * 100).astype('<f4').tobytes())
