"""The drop's aircraft: the transport that rolls out of its bunker to the players, takes them aboard and lets them jump.

An own design. A stout high-winged freighter with the outline of its kind: a square body with a round nose and many panes,
four engines under a straight wing, each with five broad blades, one tall fin with a fillet before it, wheels in fairings low
at its sides, a loading ramp under the tail. Worn graphite above and pale grey below; amber set off by chalk on the tips of
wings and tail and in a band round the body, so that it is known from the ground and from the air; soot and oil, small
stencils, the game's mark and its number on the fin and large on the wings.

What is made, all in the aircraft's own space (centimetres; x forward, y to the right, z up, the origin the middle of its
body), so that the code moves parts about the places given here (IronveilDropPlane):
    SM_Drop_Plane       the airframe (DropAirframe.py)
    SM_Drop_Ramp        the ramp, its origin on the hinge
    SM_Drop_Propeller   what the eye makes of the turning propellers: four clear squares of M_DropBlur
    SM_Drop_Trails      the air the wing tips leave spinning, clear too
    DropWorks.parts     wheels, legs, doors, flaps, blades and rams, one mesh on bones (DropWorks.py), on the same sheet
    DropHold.parts      the hold (DropHold.py), on a sheet of its own that has its light in it
The first four are written like the items, for IronveilItemModels.cpp; the last two for IronveilDropAircraft.cpp.

    python Tools/BuildDrop.py                    the sheets, the models and the cloud
    python Tools/BuildDrop.py cloud              the cloud alone
    python Tools/BuildDrop.py <folder> [views]   pictures instead (DropLook.py)
"""
import os
import struct
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import DropAirframe  # noqa: E402
import DropHold  # noqa: E402
import DropHoldPaint  # noqa: E402
import DropLook  # noqa: E402
import DropWorks  # noqa: E402
import ItemModeller  # noqa: E402
from ItemModeller import MARGIN, OUT, mixed, sky_seen, tangents, turn_about  # noqa: E402
from VehicleCraft import VehicleSheet, step  # noqa: E402

#: The sides of the two sheets: 30 m of wings share the one, the other is small because its charts repeat.
SHEET, HOLD_SHEET = 2048, 1024
WORKS_LEVELS, HOLD_LEVELS = 4, 3


class Level:
    """One level of a model in parts: corners as they are written, wearing the first level's charts."""

    def __init__(self, sheet, first, model, bones, light=None):
        assert len(model.charts) == len(first.charts), 'the levels of %s wear different charts' % model.name
        points, normals, flat, part = model.corners()
        place = {id(chart): k for k, chart in enumerate(model.charts)}
        pixels = np.zeros(flat.shape)
        for i, p in enumerate(model.parts):
            chart, mine = first.charts[place[id(p.chart)]], part == i
            # A round thing with fewer sides is a little shorter about: it wears the whole chart all the same.
            share = (flat[mine] - p.chart.low) / np.maximum(p.chart.high - p.chart.low, 1e-9)
            pixels[mine] = sheet.uv(chart, chart.low + share * (chart.high - chart.low)) / sheet.size
            if hasattr(p, 'pane'):
                pixels[mine] = p.pane
        self.points, self.normals, self.uv = points, normals, pixels
        self.bone = np.array([bones.index(p.bone) for p in model.parts])[part]
        self.light = np.ones(points.shape) if light is None else light(model, points, normals, part)
        self.sees = np.array([hasattr(p, 'pane') for p in model.parts])[part]

    def rows(self):
        """Corners without their doubles: twelve numbers, a colour, a bone; and the triangles over them."""
        right, sign = tangents(self.points, self.uv, self.normals)
        rows = np.concatenate([self.points, self.normals, self.uv, right, sign[..., None]], -1).reshape(-1, 12).astype(np.float32)
        color = np.concatenate([self.light, np.ones(self.points.shape[:2] + (1,))], -1).reshape(-1, 4)
        color = (np.clip(color, 0, 1) * 255 + 0.5).astype(np.uint8)
        bone = np.repeat(self.bone, 3)
        keys = np.concatenate([np.round(rows[:, :3] * 1000), np.round(rows[:, 3:6] * 200), np.round(rows[:, 6:8] * 16384), rows[:, 11:12], color, bone[:, None]], 1)
        _, first, inverse = np.unique(keys, axis=0, return_index=True, return_inverse=True)
        return rows[first], color[first], bone[first].astype(np.int32), inverse.reshape(-1, 3).astype(np.int32)

    def piece(self, sheet, pose=None, bones=(), carries_light=False, casts=True):
        """The level for a picture, its bones as `pose` has them."""
        points, normals = self.points, self.normals
        if pose:
            points, normals = points.copy(), normals.copy()
            for index, (name, rest) in enumerate(bones):
                mine = self.bone == index
                turn, place, size = pose[name]
                points[mine], normals[mine] = (points[mine] - rest) @ turn.T * size + place, normals[mine] @ turn.T
        return DropLook.Piece(points, normals, self.uv, sheet, light=self.light if carries_light else None, sees=self.sees.astype(float), casts=casts)


def write_parts(path, levels, bones):
    """'IVPT', a version, how many bones and levels; the bones (name, place); each level's corners, colours, bones, triangles."""
    with open(path, 'wb') as out:
        out.write(b'IVPT' + struct.pack('<3i', 1, len(bones), len(levels)))
        for name, place in bones:
            out.write(name.encode().ljust(32, b'\0') + struct.pack('<3f', *place))
        for level in levels:
            rows, color, bone, triangles = level.rows()
            out.write(struct.pack('<2i', len(rows), len(triangles)))
            for values in (rows, color, bone, triangles):
                out.write(values.tobytes())


#: Where fin and tail plane stand on the body's end (cm in the aircraft's space, both sides alike), how softly that runs out, and how much of the shade there is left.
TAIL_ROOT, ROOT_RUNS_OUT, ROOT_SHADE = np.array([(-1160, 0, 95), (-780, 150, 300)], float), 90.0, 0.5


def open_root(points, seen):
    """
    Three surfaces meet at the tail's root and each takes the others' sky: in full, that shade lay there as two dark smudges
    (review of the opening, round 1), in the paint and in the mask, and the game's own shadows come on top. Half of it is left.
    """
    at = np.abs(points * [0, 1, 0]) + points * [1, 0, 1]
    off = np.linalg.norm(np.maximum(np.maximum(TAIL_ROOT[0] - at, at - TAIL_ROOT[1]), 0), axis=1)
    return 1 - (1 - seen) * (1 - (1 - ROOT_SHADE) * (1 - step(0, ROOT_RUNS_OUT, off)))


def soft_sky(model_points, points, normals, count=48):
    """
    The sky every spot sees, for something up to 30 m wide: from a finer picture of it than the items need, and then evened
    out among neighbours that face alike, or the picture's own steps show on the paint as blotches.
    """
    seen = sky_seen(model_points, points, normals, count, 900)
    cell = float(np.clip(np.ptp(points, axis=0).max() / 130, 3.0, 24.0))
    at = (points - points.min(0)) / cell
    low = np.floor(at).astype(np.int64)
    part, (_, wide, high) = at - low, low.max(0) + 2
    corners = [(np.array(corner), np.prod(np.where(corner, part, 1 - part), 1)) for corner in np.ndindex(2, 2, 2)]
    out, whole = np.zeros(len(points)), np.zeros(len(points))
    for axis in range(3):
        for sign in (-1, 1):
            facing = np.clip(normals[:, axis] * sign, 0, 1) ** 2
            index = [((low[:, 0] + c[0]) * wide + low[:, 1] + c[1]) * high + low[:, 2] + c[2] for c, _ in corners]
            count_ = max(int(i.max()) for i in index) + 1
            held = sum(np.bincount(i, facing * share, count_) for i, (_, share) in zip(index, corners))
            mean = sum(np.bincount(i, facing * share * seen, count_) for i, (_, share) in zip(index, corners)) / np.maximum(held, 1e-9)
            out += facing * sum(mean[i] * share for i, (_, share) in zip(index, corners))
            whole += facing
    return open_root(points, out / np.maximum(whole, 1e-9))


def baked(sheet, sky, *more):
    """The sheet painted with its own way to work out how much sky a spot sees."""
    plain, ItemModeller.sky_seen = ItemModeller.sky_seen, sky
    try:
        return sheet.bake(*more)
    finally:
        ItemModeller.sky_seen = plain


def one_with_skin(sheet, hull):
    """Gives the plates the names stand on the paint of the skin behind them, stains and seams and all, so that only the letters show."""
    heights = np.linspace(-90, 60, 301)
    ways = np.array([DropAirframe.BODY.around(456.0, z) for z in heights])
    for chart, side in hull.plates:
        x, y, w, h, lying = chart.place
        down, right = np.mgrid[0:h, 0:w] + 0.5
        a, b = (h - down, right) if lying else (right, down)
        a, b = (a - MARGIN) / chart.density + chart.low[0], chart.high[1] - (b - MARGIN) / chart.density
        behind = sheet.uv(hull.body, np.stack([DropAirframe.NAMES[0] + a * side, np.interp(b + DropAirframe.NAMES[1], heights, ways)], -1)).astype(int)
        here, there = (slice(y, y + h), slice(x, x + w)), (behind[..., 1], behind[..., 0])
        tone = sheet.color[here].mean(-1)
        paper = np.median(tone)
        letters = step(0.25, 0.75, (paper - tone) / (paper - np.mean(DropAirframe.STENCIL)))
        skin = sheet.color[there]
        sheet.color[here] = mixed(skin, np.array(DropAirframe.STENCIL) * skin.mean(-1, keepdims=True) / paper, letters)
        for layer in (sheet.rough, sheet.metal, sheet.shade):
            layer[here] = layer[there]


class Aircraft:
    """Both sheets painted, and all the models on them."""

    def __init__(self, directions):
        self.solid, self.clear = [DropAirframe.transport(), DropAirframe.ramp_model()], [DropAirframe.propellers(), DropAirframe.trails()]
        works = [DropWorks.works(k) for k in range(WORKS_LEVELS)]
        self.bones, worn = works[0].bones, DropWorks.opened(DropWorks.works())
        self.sheet = baked(VehicleSheet('Drop', self.solid + [worn], SHEET, 6.0), soft_sky, directions)
        one_with_skin(self.sheet, self.solid[0])
        names = [name for name, _ in self.bones]
        self.works = [Level(self.sheet, worn, model, names) for model in works]

        holds = [DropHold.hold(k) for k in range(HOLD_LEVELS)]
        # No sky reaches in here: what light there is comes from DropHold.light.
        self.lining = baked(VehicleSheet('DropHold', holds[:1], HOLD_SHEET, 12.0), lambda model_points, points, *more: np.ones(len(points), np.float32))
        DropHoldPaint.relief(self.lining, holds[0])
        self.holds = [Level(self.lining, holds[0], model, ['Root'], DropHold.lit) for model in holds]

        hull, ramp = (m.triangles() for m in self.solid)
        parts, lining = ([len(level.points) for level in levels] for levels in (self.works, self.holds))
        print('%.2f and %.2f pixels a cm; airframe %d, ramp %d, works %s, hold %s' % (self.sheet.density, self.lining.density, hull, ramp, parts, lining))
        print('on the ground %d triangles, over the land %d and the ramp' % (hull + ramp + parts[0] + lining[0] + 8, hull + parts[-1] + lining[-1] + 16), flush=True)

    def save(self, folder=OUT):
        for model in self.clear:
            points, normals, _, _ = model.corners()
            self.sheet.meshes[model.name] = (points, normals, np.concatenate([p.pane for p in model.parts]), np.ones(len(points), bool))
        self.sheet.models = self.solid + self.clear
        self.sheet.save(folder)
        write_parts(os.path.join(folder, 'DropWorks.parts'), self.works, self.bones)
        write_parts(os.path.join(folder, 'DropHold.parts'), self.holds, [('Root', (0.0, 0.0, 0.0))])
        Image.fromarray((self.lining.color * 255 + 0.5).astype(np.uint8)).save(os.path.join(folder, 'DropHold_color.png'))

    def pieces(self, ramp=DropWorks.RAMP_DOWN, gear=1.0, flap=0.0, rolled=0.0, spin=0.0, ground=True, level=0, inside=False):
        """Everything for a picture, moved as the game moves it; from inside, the hull is left away as the game does."""
        hull, leaf = (DropLook.Piece(*self.sheet.meshes[m.name][:3], self.sheet) for m in self.solid)
        out = [leaf.moved(turn_about('y', -ramp), (DropAirframe.HINGE, 0, DropAirframe.FLOOR)),
               self.works[3 if inside or level > 1 else level].piece(self.sheet, DropWorks.pose(gear, flap, ramp, rolled, spin), self.bones),
               self.holds[level].piece(self.lining, carries_light=True, casts=False)] + ([] if inside else [hull])
        return out + [DropLook.tarmac(DropAirframe.GROUND)] if ground else out


def cloud(folder=None, size=256):
    """Soft puffs without an edge, for the cloud that streams over the screen: the near layer in red, the far one in green."""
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


#: The states the pictures show, and in each the views: from where, whereto, how wide; what else differs.
GROUND, SHUT, CLIMB, LAND = {}, dict(ramp=-17.0), dict(ramp=-17.0, flap=0.5, ground=False), dict(ramp=9.0, gear=0.0, ground=False, level=2)
#: How bright the hold's lamps look over the land to an eye out in the day (1 less HoldDimmedByDay, IronveilDropPlane.cpp).
LAMPS_BY_DAY = 0.3
#: From inside, as the phone's screen shows it: from the seats 5 and 16 (as the game counts them), from both ends, from the aisle.
INSIDE = {
    'seat5_across': (GROUND, (284, 104, -18), (250, -150, -40), 80), 'seat5_along': (GROUND, (284, 100, -18), (-380, -40, -50), 80),
    'seat16_across': (GROUND, (-64, -104, -18), (-20, 150, -40), 80), 'seat16_along': (GROUND, (-64, -100, -18), (640, 30, -30), 80),
    'aft_down': (GROUND, (560, 0, 40), (-380, 0, -60), 80), 'aft_shut': (SHUT, (560, 0, 40), (-380, 0, -60), 80), 'forward': (SHUT, (-330, 0, 40), (640, 0, -40), 80),
    'aisle_forward': (GROUND, (0, 0, 25), (640, 40, -30), 80), 'aisle_aft': (GROUND, (0, 0, 25), (-600, -60, -70), 80),
}
OUTSIDE = {
    # From the waiting place as it stands before the players, from behind it, and from the way round its tail.
    'wait': (GROUND, (-200, 3600, -70), (-60, 0, 60), 55), 'behind': (GROUND, (-1950, -1220, -60), (-150, 0, 40), 62), 'round': (GROUND, (-1550, 900, -70), (-200, 0, 0), 62),
    'ramp': (GROUND, (-1150, 90, -70), (-300, 0, -95), 62), 'foot': (GROUND, (-840, -40, -80), (-200, 0, -70), 75),
    'gear': (GROUND, (420, 640, -130), (0, 190, -150), 50), 'gear_behind': (GROUND, (-420, 560, -110), (0, 190, -140), 50),
    'nose': (GROUND, (1420, 330, -100), (820, 0, -90), 50), 'side': (SHUT, (-30, 5200, 160), (-30, 0, 170), 28), 'front': (SHUT, (6000, 0, 140), (0, 0, 170), 30), 'above': (SHUT, (-60, 1, 6000), (-30, 0, 0), 30),
    'quarter': (GROUND, (2500, -1650, 60), (60, 0, 90), 50),
    'belly': (dict(gear=0.0, ramp=-17.0), (500, 700, -200), (0, 150, -130), 55), 'opening': (dict(gear=0.55, ramp=-17.0, ground=False), (700, 750, -330), (100, 120, -170), 60),
    'climb': (CLIMB, (2500, 1500, -500), (0, 0, 40), 45), 'flaps': (CLIMB, (-900, 1150, 120), (150, 420, 160), 60),
    # Over the land, as the camera follows it.
    'land': (LAND, (-2900, 300, 1000), (0, 0, 40), 52), 'land_behind': (LAND, (-2300, 300, -150), (-200, 0, 10), 45),
}


def pictures(aircraft, folder, names=None):
    os.makedirs(folder, exist_ok=True)
    for name in names or [*INSIDE, *OUTSIDE]:
        inside = name in INSIDE
        state, eye, target, fov = (INSIDE if inside else OUTSIDE)[name]
        # In flight the sun stands higher and off to the side.
        sun = DropLook.SUN_ON_STAND if state.get('ground', True) else (-0.55, 0.45, 0.70)
        DropLook.shoot(aircraft.pieces(**state, inside=inside), eye, target, os.path.join(folder, name + '.jpg'), 1600 if inside else 1200, 720 if inside else 680, fov, sun=sun,
                       open_=0.0 if state.get('ramp') == SHUT['ramp'] else 1.0, shadows=not inside, lamps=LAMPS_BY_DAY if state is LAND else 1.0,
                       exposure=DropLook.HOLD_EXPOSURE if inside else DropLook.OUTSIDE_EXPOSURE)


if __name__ == '__main__':
    if sys.argv[1:] == ['cloud']:
        cloud()
    elif len(sys.argv) > 1:
        pictures(Aircraft(16), sys.argv[1], sys.argv[2:])
    else:
        Aircraft(48).save()
        cloud()
