"""Models the farm's milk churn, its lid on or laid beside it, and paints their sheet.

    python -E -P Tools/ChurnModel.py

Writes Local/Sources/Made/churn/churn.gltf with its .bin and textures/, which IronveilMapScans.cpp imports: the can, the
inside of its neck, its lid, and the lid lying on the ground. Built like VehicleModels.py's vehicles, in centimetres.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import VehicleCraft as craft  # noqa: E402
from VehicleCraft import MUD, Part, Stuff, Vehicle, VehicleSheet, disc, mixed, noise, rect, run_down, rust_color, spread, step, tilt  # noqa: E402
from BuildVehicles import OUT, write_gltf  # noqa: E402

SIDES = 20
#: The lid lies flat on the ground beside the can, tipped on a stone.
LID_OFF = np.array((9.0, -33.0, -62.6))
LID_TIP = tilt('x', 5.0)

TINNED = Stuff('tinned', (0.415, 0.415, 0.405))
#: Above the splashes: the lid is baked lying on the ground but worn on the can.
CLEAN = TINNED.but(clean=1.0)
INSIDE = Stuff('tinned', (0.40, 0.40, 0.385), clean=1.0)
EARTH = MUD * 0.55 + MUD.mean() * 0.45


def coat_tinned(stuff, field, height):
    """Dipped steel gone dull: grey bloom, the bright scuffs of being rolled on its foot rim, rust at its seams, dried milk under the rim."""
    p = field.points
    broad, mid, small, grit = noise(p, 26, 3.3), noise(p, 9, 4.3), noise(p, 2.2, 5.3), noise(p, 0.7, 6.3, 2)
    turn = np.arctan2(p[..., 1], p[..., 0])
    # Drawn sheet shows the light in soft upright bands; dull as it is, without them it reads as plaster.
    band = 0.5 * np.cos(2 * turn - 0.7) + 0.3 * np.cos(5 * turn + 1.1) + 0.2 * np.cos(9 * turn + 2.0)
    fine = noise(p, (0.9, 0.9, 22.0), 7.3, 2) - 0.5
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.92 + 0.12 * mid + 0.13 * band + 0.10 * fine)[..., None]
    bloom = step(0.44, 0.74, 0.55 * broad + 0.35 * mid + 0.20 * small)
    color = mixed(color, np.array((0.355, 0.36, 0.35)) * (0.88 + 0.2 * small)[..., None], bloom * 0.6)
    edge, seam = spread(np.clip(field.rub, 0, 1), field, 0.45), np.clip(np.abs(blurred(height, field)) * 5.0, 0, 1)
    scuff = np.clip(edge * step(0.35, 0.6, small) + step(0.70, 0.76, noise(p, (7.0, 7.0, 0.7), 8.3, 2)) * step(0.45, 0.7, mid) * 0.7, 0, 1)
    color = mixed(color, np.array((0.60, 0.605, 0.60)), scuff * 0.55)
    high = p[..., 2] + 200.0 * stuff.more.get('clean', 0.0)
    low = np.clip(1 - high / 7.0, 0, 1)
    pits = step(0.70, 0.80, 0.24 * grit + 0.36 * small + 0.34 * mid + 0.26 * low + 0.20 * seam + 0.10 * np.clip(field.crevice, 0, 1))
    color = mixed(color, rust_color(field, 2.0) * 0.8, pits * 0.8)
    stain = run_down(pits * step(0.5, 0.7, mid), field, 5.0) * np.ones(field.a.shape)
    color = mixed(color, np.array((0.33, 0.265, 0.20)), np.clip(stain - pits, 0, 1) * 0.35)
    mud = np.clip(1 - high / 11.0, 0, 1) * (0.25 + 0.9 * mid) + 0.55 * np.clip(field.crevice, 0, 1) * small
    drops = step(0.70, 0.76, 0.5 * grit + 0.4 * small + 0.25 * np.clip(1 - high / 26.0, 0, 1))
    film = np.clip(0.66 * step(0.18, 0.95, mud) + 0.35 * drops, 0, 0.7)
    color = mixed(color, EARTH * (0.72 + 0.3 * small)[..., None], film)
    rough = 0.40 + 0.18 * bloom + 0.10 * small + 0.35 * pits - 0.08 * scuff
    rough = rough + (0.9 - rough) * film
    return color, rough, np.zeros(field.a.shape), 0.03 * (small - 0.5) - 0.02 * pits + 0.10 * (noise(p, 13, 9.3, 2) - 0.5)


def blurred(height, field):
    return craft.blur(height, max(0.35 / field.pixel, 0.5))


craft.COATS['tinned'] = coat_tinned


def knocked(p):
    """The can out of true: dents pressed into its wall, and the wall itself no longer quite round."""
    out = p.copy()
    turn = np.arctan2(p[:, 1], p[:, 0])
    reach = np.hypot(p[:, 0], p[:, 1])
    wall = step(4.0, 9.0, p[:, 2]) * step(64.0, 56.0, p[:, 2])
    push = 0.22 * wall * (np.sin(2 * turn + 0.6) + 0.7 * np.sin(3 * turn + p[:, 2] * 0.07))
    for degrees, height, radius, deep in ((52.0, 27.0, 6.5, 1.5), (205.0, 16.0, 7.0, 1.7), (298.0, 43.0, 6.0, 1.3)):
        away = np.hypot((np.angle(np.exp(1j * (turn - np.radians(degrees))))) * reach, p[:, 2] - height)
        push -= deep * np.exp(-(away / radius) ** 2) * wall
    out[:, :2] *= (1 + push / np.maximum(reach, 1.0))[:, None]
    return out


#: Small dents on the can's wall: how far round and up (cm), how wide, how deep.
DINGS = ((13.0, 24.0, 2.6, 0.9), (17.4, 20.5, 1.7, 0.6), (33.0, 14.5, 2.2, 0.8), (40.5, 30.0, 3.0, 0.9), (61.0, 18.0, 2.0, 0.7), (66.0, 27.0, 3.2, 1.0), (72.0, 49.0, 2.0, 0.7), (88.0, 22.0, 2.4, 0.8), (28.0, 48.0, 2.2, 0.7))


def mark(can, first=0):
    """
    Where the next node's parts begin. The two halves of a round thing wear one chart, so in the parts since `first` only the
    half that reads it the right way round lays its places down in the bake: both would mix two sides' stains.
    """
    for part in can.parts[first:]:
        a, b = part.uv[:, 1] - part.uv[:, 0], part.uv[:, 2] - part.uv[:, 0]
        ahead = a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0] > 0
        if ahead.any() and not ahead.all():
            can.parts.append(Part(part.points[~ahead], part.uv[~ahead], part.chart, part.crease, part.glass, part.group, False))
            part.points, part.uv = part.points[ahead], part.uv[ahead]
    return can.mark()


def churn():
    """The parts, and which of them each node keeps."""
    can = Vehicle('churn')
    up = (0.0, 0.0, 1.0)
    outside = can.lathe((0, 0, 0), up, [(0.0, 16.5), (3.2, 16.8), (4.1, 16.0), (16.0, 16.0), (28.0, 16.0), (39.6, 16.0), (42.6, 15.2), (48.6, 12.0), (52.6, 10.4), (55.0, 10.0), (61.4, 10.0), (64.0, 11.4), (65.2, 12.0), (65.7, 11.7)],
                        SIDES, TINNED, crease=46.0, mirror=False)
    side = max(outside.runs, key=lambda run: run.high[1])
    around = side.high[0]
    # The chart's b is the outline's own length: the foot rim is its first 4.4 cm, the shoulder begins 40 cm up.
    side.cut(rect(-1, 4.6, around + 1, 5.0), 0.12, 0.2)
    for at in (9.6, 34.6):
        side.lift(rect(-1, at, around + 1, at + 1.5, 0.6), 0.42, 0.7)
    side.lift(rect(-1, 40.0, around + 1, 41.5), 0.18, 0.12)
    side.cut(rect(-1, 57.0, around + 1, 57.35), 0.10, 0.2)
    # Knocked about on lorries: the small dents are drawn here, the big ones pressed in below.
    for a, b, r, deep in DINGS:
        side.cut(disc(a, b, r * 0.75), deep, r * 1.5)
    for a in (0.0, around / 2, around):
        for b in (46.2, 59.6):
            side.lift(rect(a - 1.8, b, a + 1.8, b + 3.4, 1.2), 0.22, 0.12)
    can.warp(0, knocked)
    for sign in (-1.0, 1.0):
        path = [(0, sign * y, z) for y, z in ((9.6, 60.4), (13.4, 61.2), (16.6, 59.4), (17.5, 55.8), (16.4, 51.6), (12.6, 47.6))]
        can.bar(path, [0.85, 0.95, 1.0, 1.0, 0.95, 0.85], 6, TINNED, up=(1, 0, 0), crease=70.0)
    ends = [mark(can)]
    can.lathe((0, 0, 0), up, [(65.7, 11.7), (65.2, 10.9), (61.6, 9.4), (50.0, 9.4), (50.0, 0.0)], SIDES, INSIDE, crease=60.0, scale=0.45)
    ends.append(mark(can, ends[-1]))
    lid = can.lathe((0, 0, 0), up, [(63.6, 12.6), (65.4, 13.1), (67.3, 12.3), (69.1, 9.4), (69.9, 6.0), (70.1, 0.0)], SIDES, CLEAN, crease=52.0)
    top = lid.runs[-1]
    top.cut(lambda a, b: np.abs(np.hypot(a, b) - 7.2) - 0.25, 0.14, 0.25)
    top.cut(disc(3.5, -4.0, 0.8), 0.5, 3.0)
    grip = [(0, y, z) for y, z in ((-4.6, 69.7), (-4.2, 72.3), (-2.2, 73.3), (2.2, 73.3), (4.2, 72.3), (4.6, 69.7))]
    can.bar(grip, 0.62, 5, CLEAN, up=(1, 0, 0), crease=70.0)
    ends.append(mark(can, ends[-1]))
    return can, ends


def build(size=512, directions=48):
    can, (mouth, lid, end) = churn()
    # Baked with its lid off: laid on, it would leave the rim it is lifted from black.
    can.place(lid, LID_TIP, LID_OFF)
    sheet = VehicleSheet('churn', [can], size, 14.0)
    print('%.1f pixels a centimetre at %d' % (sheet.density, size))
    sheet.bake(directions)
    points, normals, uv, glass = sheet.meshes['churn']
    counts = np.cumsum([0] + [len(p.points) for p in can.parts])
    cut = lambda a, b: slice(counts[a], counts[b])  # noqa: E731
    pieces = {'can': cut(0, mouth), 'mouth': cut(mouth, lid), 'lid_off': cut(lid, end)}
    shapes = {name: (points[s], normals[s], uv[s], glass[s]) for name, s in pieces.items()}
    off = shapes['lid_off']
    shapes['lid'] = ((off[0] - LID_OFF) @ LID_TIP, off[1] @ LID_TIP) + off[2:]
    for name, shape in shapes.items():
        print(name, len(shape[0]), 'triangles')
    return sheet, shapes


if __name__ == '__main__':
    made, nodes = build(1024)
    made.save_maps(os.path.join(OUT, 'churn'), 'churn')
    write_gltf('churn', nodes, os.path.join(OUT, 'churn'))
