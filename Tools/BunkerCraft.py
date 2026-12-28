"""What BuildBunker.py draws with: frames, weather, and a piece, the triangles of one look with all a corner carries.

A corner is COLUMNS numbers, in metres: position 3, normal 3, the way the texture's U runs 3, U and V 2, how far below the ledge the rain
falls from and how high over the ground 2, a shade 4 (tone, openness, run-off, 1 away from edges), a paint (PAINTS), a bone.
"""
import numpy as np

COLUMNS = 19
#: Coats over the finish, by number. warm and glow shine by themselves (the lamps' glass, the red ones), dark is a pane one sees nothing
#: behind; pitch is the one that never wears down to rust, for tyres and lamp posts; cast is no coat but the portal's own concrete, and the two
#: old ones are what is left of stripes painted on it; the last two are the flag's cloth and the mark on it, which the wind moves.
PAINTS = ('none', 'yellow', 'black', 'white', 'red', 'olive', 'brown', 'gate', 'mint', 'slate', 'warm', 'glow', 'dark', 'pitch', 'cast', 'old yellow', 'old black', 'cloth', 'cloth mark')
PAINT = {name: number for number, name in enumerate(PAINTS)}
#: Below no ledge at all: the finish keeps the weather off (centimetres, as M_BD_Wall reads it).
INDOORS = 20000.0
#: A seam between two pours: how wide it is drawn, and how dark.
SEAM, SEAM_OPEN = 0.035, 0.12
#: How far below the start of its streaks a level top of cast concrete counts to lie (m).
WASHED = 20.0
UP = np.array([0.0, 0.0, 1.0])


def unit(v):
    v = np.asarray(v, float)
    return v / max(np.linalg.norm(v), 1e-12)


class Frame:
    """A place and a turn about the upright, or any three axes."""

    def __init__(self, at=(0, 0, 0), turn=0.0, axes=None):
        c, s = np.cos(turn), np.sin(turn)
        self.at = np.asarray(at, float)
        self.axes = np.array([(c, s, 0), (-s, c, 0), (0, 0, 1)], float) if axes is None else np.asarray(axes, float)

    def __call__(self, *p):
        return self.at + np.asarray(p, float) @ self.axes

    def way(self, *v):
        return np.asarray(v, float) @ self.axes


class Weather:
    """
    What a face knows of the rain: the ledge over it (None in the open), the ground under it (a height, or a function of X and Y where it
    slopes), whether it is indoors, and how much runs down it.
    """

    def __init__(self, ledge=None, ground=0.0, indoors=False, run=1.0):
        self.ledge, self.ground, self.indoors, self.run = ledge, ground, indoors, run


OPEN_AIR = Weather()
INSIDE = Weather(indoors=True)


class Piece:
    """Triangles of one look."""

    def __init__(self, name):
        self.name = name
        self.rows, self.corners, self.count = [], [], 0
        #: Flat faces large enough to keep the sky from others, each four corners.
        self.blockers = []
        #: How far above each corner the sky over it is looked for, set where corners lie in the earth.
        self.lifts = []
        #: Where what stands on the hill ends under it: a name and a corner each.
        self.feet = []
        #: What stops a player and a shot (BunkerSolids.py): convex bodies, each by corners that span it.
        self.stops = []
        #: What stops a player alone, as a fence's wires or a rail do: shots and the camera go between them.
        self.rails = []
        #: Faces nobody is ever to see, by their four corners: they have to lie in the earth all over.
        self.buried = []
        #: Of a piece that is one grid of corners, column by column: how many columns, and how many corners in each.
        self.grid = None
        #: The bone what is added next hangs on.
        self.bone = 0
        #: Whether its rods tell how thick they are (their radius, cm) in the bone's place: by it the engine never draws one thinner than a pixel.
        self.tells_thickness = False
        #: How much painted lamp light each corner has of its own (sheet).
        self.warmed = []

    def add(self, points, normals, along, uv, rain, shade, paint, triangles, out=None):
        """Corners with all they carry; the triangles are wound to be seen from where their normals point."""
        n = len(points)
        row = np.zeros((n, COLUMNS), np.float32)
        row[:, 0:3], row[:, 3:6], row[:, 6:9], row[:, 9:11], row[:, 11:13], row[:, 13:17], row[:, 17], row[:, 18] = points, normals, along, uv, rain, shade, paint, self.bone
        t = np.asarray(triangles, int).reshape(-1, 3)
        p = row[:, :3].astype(float)
        cross = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
        keep = np.linalg.norm(cross, axis=1) > 1e-9
        t, cross = t[keep], cross[keep]
        facing = row[t, 3:6].sum(1) if out is None else np.broadcast_to(out, cross.shape)
        wrong = (cross * facing).sum(1) < 0
        t[wrong] = t[wrong][:, [0, 2, 1]]
        self.rows.append(row)
        self.warmed.append(np.zeros(n))
        self.corners.append(t + self.count)
        self.count += n

    def face(self, a, b, c, d, out, cuts=(1, 1), seams=(), rows=(), weather=OPEN_AIR, tone=1.0, openness=1.0, edge=False, paint='none', blocks=True):
        """
        A flat face by its four corners in order round it, seen from `out`, cut into parts from a to b and from a to d for the
        light that changes over it. seams are upright joints, at metres from a toward b; rows the same from a toward d.
        """
        a, b, c, d = (np.asarray(p, float) for p in (a, b, c, d))
        normal = np.cross(c - a, d - b)
        length = np.linalg.norm(normal)
        if length < 1e-9:
            return
        normal = normal / length * (1 if normal @ np.asarray(out, float) > 0 else -1)
        # No rain reaches what looks down: it keeps its finish.
        weather = INSIDE if normal[2] < -0.6 and weather.run > 0 else weather
        if paint == 'cast' and normal[2] > 0.5:
            # Cast concrete that lies open to the rain is washed, not run down; so far from where streaks begin there are none.
            weather = Weather(a[2] + WASHED, weather.ground, run=0.0)
        along = unit(np.cross(UP, normal)) if abs(normal[2]) < 0.92 else np.array([1.0, 0, 0])
        down = np.cross(normal, along) if abs(normal[2]) < 0.92 else np.array([0, 1.0, 0])
        if abs(normal[2]) < 0.92 and down[2] > 0:
            down = -down
        wide, high = np.linalg.norm((b - a + c - d) / 2), np.linalg.norm((d - a + c - b) / 2)
        for (s0, s1, seam_s) in self._stretches(cuts[0], seams, wide):
            for (t0, t1, seam_t) in self._stretches(cuts[1], rows, high):
                s, t = np.meshgrid(np.linspace(s0, s1, 2 if seam_s else self._parts(cuts[0], s1 - s0) + 1), np.linspace(t0, t1, 2 if seam_t else self._parts(cuts[1], t1 - t0) + 1), indexing='ij')
                self._grid(a, b, c, d, s, t, normal, along, down, weather, tone, (seam_s or seam_t) or openness, edge, paint, weather.run)
        if blocks and wide * high > 1.0:
            self.blockers.append((a, b, c, d))

    def sheet(self, points, out, uv, below, tone=1.0, run=1.0, edge=False, away=None, warm=0.0, paint='none', smooth=False, round_to=None, blocks=True):
        """
        A face by a grid of corners (n x m x 3), seen from `out`. Two sheets that take their corners from one line close without a seam.
        uv, below (how far under the ledge the rain falls from; None indoors), tone, run, away and warm are one number or one a corner;
        smooth lets the light turn slowly where the face is a little twisted; round_to bends the light on it that way, as on a worn edge.
        """
        points = np.asarray(points, float)
        n, m = points.shape[:2]
        a, b, c, d = points[:-1, :-1], points[1:, :-1], points[1:, 1:], points[:-1, 1:]
        cross = np.cross(c - a, d - b)
        cross *= np.where(cross @ np.asarray(out, float) < 0, -1, 1)[..., None]
        if smooth:
            normal = np.zeros_like(points)
            for part in ((slice(None, -1), slice(None, -1)), (slice(1, None), slice(None, -1)), (slice(1, None), slice(1, None)), (slice(None, -1), slice(1, None))):
                normal[part] += cross
            normal = normal.reshape(-1, 3) / np.linalg.norm(normal.reshape(-1, 3), axis=1, keepdims=True)
        else:
            normal = np.broadcast_to(unit(unit(cross.sum((0, 1))) + (0 if round_to is None else np.asarray(round_to, float))), (n * m, 3))
        flat, uv = points.reshape(-1, 3), np.asarray(uv, float).reshape(-1, 2)
        along = unit(np.linalg.lstsq(np.column_stack([flat - flat.mean(0)]), uv[:, 0] - uv[:, 0].mean(), rcond=1e-6)[0])
        of = lambda value: np.broadcast_to(np.asarray(value, float), (n, m)).ravel()  # noqa: E731
        rain = np.column_stack([np.full(n * m, INDOORS / 100) if below is None else np.maximum(of(below), 0.0), flat[:, 2]])
        shade = np.column_stack([of(tone), np.ones(n * m), of(run), of(0.0 if edge else 1.0) if away is None else of(away)])
        index = np.arange(n * m).reshape(n, m)
        q = [index[:-1, :-1], index[1:, :-1], index[1:, 1:], index[:-1, 1:]]
        # Each cell is split along its shorter diagonal.
        first = np.linalg.norm(flat[q[0]] - flat[q[2]], axis=-1) <= np.linalg.norm(flat[q[1]] - flat[q[3]], axis=-1) + 1e-6
        one = np.where(first[..., None], np.stack([q[0], q[1], q[2]], -1), np.stack([q[0], q[1], q[3]], -1)).reshape(-1, 3)
        two = np.where(first[..., None], np.stack([q[0], q[2], q[3]], -1), np.stack([q[1], q[2], q[3]], -1)).reshape(-1, 3)
        self.add(flat, normal, along, uv, rain, shade, PAINT[paint], np.concatenate([one, two]), out)
        self.warmed[-1] = of(warm)
        if blocks:
            self.blockers.append((points[0, 0], points[-1, 0], points[-1, -1], points[0, -1]))

    @staticmethod
    def _parts(cuts, share):
        return max(1, int(round(cuts * share)))

    @staticmethod
    def _stretches(cuts, seams, length):
        """The stretches between seams, and the seams themselves, as shares of the whole."""
        marks, at = [], 0.0
        for seam in sorted(seam for seam in seams if SEAM < seam < length - SEAM):
            low, high = (seam - SEAM / 2) / length, (seam + SEAM / 2) / length
            marks += [(at, low, 0), (low, high, SEAM_OPEN)]
            at = high
        return marks + [(at, 1.0, 0)]

    def _grid(self, a, b, c, d, s, t, normal, along, down, weather, tone, openness, edge, paint, run):
        nu, nv = s.shape
        s, t = s.reshape(-1, 1), t.reshape(-1, 1)
        points = (a * (1 - s) + b * s) * (1 - t) + (d * (1 - s) + c * s) * t
        n = len(points)
        index = np.arange(n).reshape(nu, nv)
        q = [index[:-1, :-1], index[1:, :-1], index[1:, 1:], index[:-1, 1:]]
        triangles = np.concatenate([np.stack([q[0], q[1], q[2]], -1).reshape(-1, 3), np.stack([q[0], q[2], q[3]], -1).reshape(-1, 3)])
        self.add(points, normal, along, np.stack([points @ along, points @ down], 1), rain_on(points, weather), (tone, openness, run, 0.0 if edge else 1.0), PAINT[paint], triangles, normal)

    def solid(self, points, faces, hidden=(), chamfer=0.0, cuts=None, seams=None, weather=OPEN_AIR, tone=1.0, paint='none', edge_paint=None, stops=False):
        """
        A convex body by its corners and its faces (corner numbers in order round each), the edges between shown faces cut back by
        chamfer. cuts and seams go by the face's number. With stops nobody passes through it.
        """
        points = np.asarray(points, float)
        if stops:
            self.stops.append(points)
        middle = points.mean(0)
        shown = [k for k in range(len(faces)) if k not in hidden]
        normals = {}
        for k in shown:
            ring = points[list(faces[k])]
            normal = np.cross(ring[2] - ring[0], ring[-1] - ring[1])
            normals[k] = unit(normal) * (1 if normal @ (ring.mean(0) - middle) > 0 else -1)
        beside = {}
        for k in shown:
            for i, j in zip(faces[k], faces[k][1:] + faces[k][:1]):
                beside.setdefault(frozenset((i, j)), []).append(k)
        inner = {}
        for k in shown:
            ring = list(faces[k])
            for place, corner in enumerate(ring):
                before, after = ring[place - 1], ring[(place + 1) % len(ring)]
                u, v = unit(points[before] - points[corner]), unit(points[after] - points[corner])
                sine = max(np.linalg.norm(np.cross(u, v)), 0.2)
                step = np.zeros(3)
                if len(beside[frozenset((before, corner))]) == 2:
                    step += v * chamfer / sine
                if len(beside[frozenset((corner, after))]) == 2:
                    step += u * chamfer / sine
                inner[k, corner] = points[corner] + step
        for k in shown:
            ring = [inner[k, corner] for corner in faces[k]]
            ring = ring if len(ring) == 4 else ring + [ring[-1]]
            self.face(*ring[:4], normals[k], (cuts or {}).get(k, (1, 1)), (seams or {}).get(k, ()), weather=weather, tone=tone, paint=paint)
        if chamfer <= 0:
            return
        for pair, both in beside.items():
            if len(both) == 2:
                i, j = tuple(pair)
                self.face(inner[both[0], i], inner[both[0], j], inner[both[1], j], inner[both[1], i], normals[both[0]] + normals[both[1]], weather=weather, tone=min(tone * 1.06, 1.0), edge=True, paint=edge_paint or paint, blocks=False)
        for corner in range(len(points)):
            at = [k for k in shown if corner in faces[k]]
            if len(at) == 3:
                a, b, c = (inner[k, corner] for k in at)
                self.face(a, b, c, c, sum(normals[k] for k in at), weather=weather, edge=True, paint=edge_paint or paint, blocks=False)

    def box(self, frame, low, high, hidden='', chamfer=0.0, **more):
        """A box in a frame's own space; hidden names faces no one sees: x X y Y z Z, small for the low side."""
        low, high = np.asarray(low, float), np.asarray(high, float)
        corner = [frame(*(high[k] if i >> k & 1 else low[k] for k in range(3))) for i in range(8)]
        faces = [(0, 2, 6, 4), (1, 5, 7, 3), (0, 4, 5, 1), (2, 3, 7, 6), (0, 1, 3, 2), (4, 6, 7, 5)]
        self.solid(corner, faces, ['xXyYzZ'.index(k) for k in hidden], chamfer, **more)

    def band(self, first, last, outs, bevel=0.0, cuts=(4, 1), seams=(), weather=OPEN_AIR, **more):
        """
        Flat strips between two profiles (as many corners each), joined in order; outs says from where each strip is seen. The edges
        between them are cut back by bevel.
        """
        first, last = np.asarray(first, float), np.asarray(last, float)
        count = len(first) - 1
        near, far = [], []
        for line, kept in ((first, near), (last, far)):
            for k in range(count):
                along = unit(line[k + 1] - line[k])
                kept.append((line[k] + along * (bevel if k else 0), line[k + 1] - along * (bevel if k < count - 1 else 0)))
        for k in range(count):
            self.face(near[k][0], far[k][0], far[k][1], near[k][1], outs[k], cuts, seams, weather=weather, **more)
            if bevel and k < count - 1:
                self.face(near[k][1], far[k][1], far[k + 1][0], near[k + 1][0], np.add(outs[k], outs[k + 1]), (1, 1), seams, weather=weather, edge=True, blocks=False, **more)

    def rod(self, a, b, radius, sides=4, end=None, weather=OPEN_AIR, tone=1.0, paint='none', caps=False):
        """A bar or a tube from a to b, its sides smooth."""
        a, b = np.asarray(a, float), np.asarray(b, float)
        axis = unit(b - a)
        side = unit(np.cross(axis, UP if abs(axis[2]) < 0.9 else (1.0, 0, 0)))
        turn = np.arange(sides + 1) * 2 * np.pi / sides + np.pi / 4
        out = np.cos(turn)[:, None] * side + np.sin(turn)[:, None] * np.cross(side, axis)
        points = np.concatenate([a + out * radius, b + out * (radius if end is None else end)])
        around = turn * radius
        uv = np.concatenate([np.stack([around, np.zeros(sides + 1)], 1), np.stack([around, np.full(sides + 1, np.linalg.norm(b - a))], 1)])
        low = np.arange(sides)
        high = low + sides + 1
        triangles = np.concatenate([np.stack([low, low + 1, high + 1], 1), np.stack([low, high + 1, high], 1)])
        bone = self.bone
        if self.tells_thickness and not caps:
            self.bone = np.repeat([radius, radius if end is None else end], sides + 1) * 100
        self.add(points, np.concatenate([out, out]), np.cross(np.concatenate([out, out]), axis), uv, rain_on(points, weather), (tone, 1, 1, 1), PAINT[paint], triangles)
        self.bone = bone
        if caps:
            for at, way, size in ((a, -axis, radius), (b, axis, radius if end is None else end)):
                ring = at + out[:-1] * size
                self.add(ring, way, side, ring[:, :2], rain_on(ring, weather), (tone, 1, 1, 0), PAINT[paint], [(0, k, k + 1) for k in range(1, sides - 1)], way)

    def table(self):
        return (np.concatenate(self.rows), np.concatenate(self.corners)) if self.rows else (np.zeros((0, COLUMNS), np.float32), np.zeros((0, 3), int))


def rain_on(points, weather):
    above = points[:, 2] - (weather.ground(points[:, 0], points[:, 1]) if callable(weather.ground) else weather.ground)
    if weather.indoors:
        return np.stack([np.full(len(points), INDOORS / 100), above], 1)
    below = np.full(len(points), 4.0) if weather.ledge is None else np.maximum(weather.ledge - points[:, 2], 0.0)
    return np.stack([below, above], 1)


# ---------------------------------------------------------------------------------------------------------------------
# Painted light.

def directions(count):
    """Directions over the upper half, evenly over what a level face gathers."""
    k = np.arange(count) + 0.5
    r, turn = np.sqrt(k / count), k * np.pi * (1 + 5 ** 0.5)
    return np.stack([r * np.cos(turn), r * np.sin(turn), np.sqrt(1 - r * r)], 1)


def blocked(origins, ways, quads):
    """Whether each ray (origins and ways alike in length) meets one of the flat faces."""
    hit = np.zeros(len(origins), bool)
    for a, b, c, d in quads:
        normal = np.cross(c - a, d - b)
        slope = ways @ normal
        with np.errstate(divide='ignore', invalid='ignore'):
            t = ((a - origins) @ normal) / slope
        near = np.nonzero((t > 0.03) & ~hit & (np.abs(slope) > 1e-9))[0]
        if not len(near):
            continue
        p = origins[near] + ways[near] * t[near, None]
        inside = np.ones(len(near), bool)
        for u, v in ((a, b), (b, c), (c, d), (d, a)):
            if np.abs(v - u).max() > 1e-6:
                inside &= np.cross(v - u, p - u) @ normal >= -1e-6 * (normal @ normal)
        hit[near[inside]] = True
    return hit


def lay_light(pieces, quads, lights, inside, rays):
    """Finds the share of sky every corner sees (piece.sky) and the lamps' light on it (piece.lamp); only what stands in `inside` is lit by lamps."""
    ways = directions(rays)
    for piece in pieces:
        rows, _ = piece.table()
        piece.sky, piece.lamp = np.ones(len(rows)), np.concatenate([np.zeros(0), *piece.warmed])
        if not len(rows):
            continue
        points, normals = rows[:, :3].astype(float), rows[:, 3:6].astype(float)
        if piece.lifts:
            points = points + UP * np.concatenate(piece.lifts)[:, None]
        normals = np.where(np.linalg.norm(normals, axis=1, keepdims=True) > 0.5, normals, UP)
        side = np.cross(normals, np.where(np.abs(normals[:, 2:]) < 0.9, UP, (1.0, 0, 0)))
        side /= np.linalg.norm(side, axis=1, keepdims=True)
        other = np.cross(normals, side)
        sky = np.zeros(len(rows))
        for way in ways:
            ray = side * way[0] + other * way[1] + normals * way[2]
            stopped = blocked(points + normals * 0.04, ray, quads)
            # The ground throws a third of the day back up.
            sky += np.where(stopped, 0.0, np.where(ray[:, 2] > 0, 1.0, 0.36))
        level = np.abs(normals[:, 2])
        whole = np.where(normals[:, 2] > 0, 1.0, 1.0 + 0.64 * normals[:, 2]) * (0.5 + 0.5 * level) + 0.68 * (0.5 - 0.5 * level)
        piece.sky = np.clip(sky / rays / np.maximum(whole, 0.3), 0, 1)
        for light in lights:
            way = unit(light['way'])
            to = light['at'] + way * 0.15 - points
            far = np.maximum(np.linalg.norm(to, axis=1), 0.05)
            to /= far[:, None]
            thrown = np.clip(-(to @ way), 0, 1) * 0.85 + 0.15
            piece.lamp += light['power'] * thrown * (0.12 + 0.88 * np.clip((to * normals).sum(1), 0, 1)) / (far ** 2 + 1.2) * inside(points)
