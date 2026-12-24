"""The hamlet's vehicles, all of our own design: the farm's pickup, the shop's flatbed lorry, the farm's tractor and the
burnt-out saloon, each on a sheet of its own.

    python -E -P Tools/VehicleModels.py [pickup|lorry|tractor|wreck ...]

Writes Local/Sources/Made/<name>/ (<name>.gltf, its .bin and textures/) for IronveilMapScans.cpp, the panes in a node of
their own named <name>_glass, and Made/glass/textures/glass.png, the picture all panes share. VehicleCraft.py holds the
parts and the coats, BuildVehicles.py the wheels, the trailer and the yard's things.
"""
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from BuildVehicles import OUT, clouds, step, tilt, write_gltf  # noqa: E402
from VehicleCraft import (AMBER, CHROME, CLEAR_LENS, DARK, GALVANISED, LAMP, LINING, PLANKS, PLASTIC, PLATE, RED_LENS, RUBBER, RUSTED, SHEET, UNDER, VINYL, Glasshouse, Hull,  # noqa: E402, F401
                          Vehicle, VehicleSheet, arch_stations, bumper, disc, enamel, iron, leaf_spring, line, noise, poly, rect, ring, round_lamp, rounded, spun, steering, tyre)

#: The parts of the glass picture (left, top, width, height as shares): a windscreen's half, a side window, a back window's half.
SCREEN, SIDE_PANE, BACK_PANE = (0.0, 0.0, 0.5, 0.5), (0.5, 0.0, 0.5, 0.5), (0.0, 0.5, 0.5, 0.5)


def closed(points):
    return np.concatenate([points, points[:1]])


def shut(chart, outline, width=0.9, depth=0.6):
    """A panel's shut line: a closed gap pressed into a chart."""
    return chart.cut(line(closed(np.asarray(outline, float)), width), depth, 0.5)


# ---------------------------------------------------------------------------------------------------------------------
# The pickup.

PICKUP_ARCHES = ((148.0, 35.0, 44.0), (-146.0, 35.0, 44.0))


def pickup():
    """5.1 m of old farm pickup, bench seat and a planked bed; its wheels are placed with it."""
    car = Vehicle('pickup')
    slate = enamel((0.285, 0.365, 0.405), arches=PICKUP_ARCHES, foot=44.0, mud=44.0, rust=0.5)
    flank, nose, top = slate.but(hangs=True), slate.but(hangs=True, stones=0.7), slate.but(sun=0.4, mud=0.0, rust=0.62)
    sill = 44.0
    half = car.mark()
    rows = [44.0, 50.0, 60.0, 72.0, 82.0, 86.5, 88.0, 94.0, 95.5]
    width = lambda z: np.interp(z, [44.0, 50.0, 60.0, 75.0, 86.5, 88.0, 94.0, 95.5, 106.0], [90.0, 92.0, 93.3, 94.2, 94.5, 93.1, 93.1, 94.2, 91.8])  # noqa: E731
    front_arch, back_arch = PICKUP_ARCHES
    across = [0.0, 0.3, 0.56, 0.6, 0.66, 0.8, 0.94, 1.0]
    lean = lambda z: np.interp(z, [44.0, 60.0, 90.0, 106.0], [3.0, 0.5, 0.0, 2.5])  # noqa: E731
    body = Hull(-83.0, 234.0, [-60.0, -10.0, 40.0, 58.0, 90.0] + arch_stations(front_arch, sill) + [204.0, 214.0], across, rows, width, lambda x: 1.0 - 0.035 * step(110.0, 236.0, x),
                lambda x: 106.0 - 5.0 * step(60.0, 236.0, x), (front_arch,), sill, lean_nose=lean, corner=9.0, front_low=52.0)
    shell = body.draw(car, flank, lambda face, p: not (face == 'front' and 66.0 < p[2] < 91.0 and p[1] < 78.0) and not (face == 'back' and p[2] > 100.0), ends=nose)
    bonnet = body.deck(car, top, 52.0, 234.0, across, lambda x, share: (4.2 * (1 - share ** 2) + 1.8 * step(0.64, 0.56, share)) * step(226.0, 196.0, x))
    body.underside(car, lip=flank)
    # The cab's top round the glasshouse's foot.
    body.deck(car, top, -80.0, 52.5, [0.93, 0.97, 1.0], lambda x, share: 0.0 * share)
    # Shut lines: the door, the wing behind the arch, the bonnet, the cowl's slots under the screen.
    shut(shell.side, rounded([(-61.5, 50.0), (53.0, 50.0), (53.0, 112.0), (-61.5, 112.0)], 5.0))
    shell.side.cut(line([(-83.0, 48.5), (100.0, 48.5)], 0.7), 0.4, 0.5).cut(line([(57.5, 50.0), (57.5, 104.0)], 0.8), 0.5, 0.5)
    shell.side.lay(rect(192.0, 89.4, 203.0, 92.8, 0.8), AMBER).lift(rect(191.4, 88.8, 203.6, 93.4, 1.0), 0.5, 0.4)
    shell.side.cut(disc(-46.0, 90.6, 1.1), 0.4, 0.4).cut(rounded_plate(-52.5, 96.0, -39.5, 101.4), 1.0, 1.4)
    shut(bonnet, [(-79.0, 223.5), (-79.0, 59.0), (79.0, 59.0), (79.0, 223.5)], 1.0, 0.8)
    bonnet.lift(poly([(-30.0, 66.0), (30.0, 66.0), (38.0, 222.0), (-38.0, 222.0)]), 1.3, 3.0)
    for y in np.linspace(-62.0, 62.0, 11):
        bonnet.cut(rect(y - 4.2, 54.4, y + 4.2, 56.4, 0.8), 1.2, 0.5).lay(rect(y - 3.8, 54.7, y + 3.8, 56.1, 0.6), DARK)
    # The grille: a recess, its bars and frame, a round lamp in its own panel, a sidelight in the valance.
    face, deep = 234.0, 225.0
    for z, up in ((91.0, -1.0), (66.0, 1.0)):
        car.skin([[[face - 0.5, 0.0, z], [deep, 0.0, z]], [[face - 0.5, 78.5, z], [deep, 78.5, z]]], PLASTIC, [0.0, 0.0, up], scale=0.5)
    car.skin([[[face - 1.0, 78.5, 66.0], [deep, 78.5, 66.0]], [[face - 1.0, 78.5, 91.0], [deep, 78.5, 91.0]]], PLASTIC, [0.0, -1.0, 0.0], scale=0.5)
    core = car.skin([[[deep, 0.0, 66.0], [deep, 0.0, 91.0]], [[deep, 79.0, 66.0], [deep, 79.0, 91.0]]], iron(sun=0.3), [1.0, 0.0, 0.0], scale=0.6)
    core.ribs(rect(0.0, 0.0, 80.0, 25.0), 1.6, 0.6, 90.0)
    for z in np.linspace(69.5, 87.5, 5):
        car.slab([face - 2.6, 26.8, z], [1.7, 26.8, 0.9], GALVANISED, turn=tilt('y', 14.0), scale=0.7, faces='ftu')
    for y in (18.0, 36.0):
        car.slab([face - 3.2, y, 78.5], [1.4, 0.8, 12.4], GALVANISED, scale=0.6, faces='flr')
    for z in (66.6, 90.4):
        car.slab([face - 1.2, 39.0, z], [1.8, 39.6, 1.2], CHROME, scale=0.8, faces='ftu')
    car.slab([face - 2.4, 67.0, 78.5], [1.4, 12.6, 11.9], GALVANISED, 0.6)
    round_lamp(car, [face + 1.8, 67.0, 78.5], 9.4)
    car.slab([face - 0.6, 67.0, 59.5], [1.6, 9.0, 2.6], AMBER, 0.6)
    # Bumpers: a bent steel section wrapping the corners, on two irons.
    bumper(car, [(245.0, 0.0), (245.0, 40.0), (243.5, 72.0), (239.5, 88.0), (233.0, 95.0), (218.0, 97.0)], 48.0, 61.0)
    bumper(car, [(-265.0, 0.0), (-265.0, 60.0), (-263.5, 84.0), (-258.0, 93.0), (-246.0, 95.5)], 49.5, 61.0)
    for x in (237.0, -257.0):
        car.slab([x, 38.0, 54.5], [6.0, 3.0, 4.0], UNDER, scale=0.4)

    # The glasshouse, a quarter light divided off by a post at the front of each door's window.
    cabin = Glasshouse((62.0, 9.0, 85.5, 9.0, -80.0, 6.0), (24.0, 5.0, 73.0, 8.0, -74.0, 6.0), 105.5, 168.0)
    house = cabin.draw(car, slate.but(hangs=True, mud=0.0, rust=0.55, sun=0.2), top, {'front': SCREEN, 'side': SIDE_PANE, 'back': BACK_PANE})
    house.side.cut(line([(-61.5, 105.0), (-59.0, 168.0)], 0.9), 0.6, 0.5)
    car.bar([(27.0, 86.6, 109.0), (17.0, 79.4, 161.5)], 0.9, 4, RUBBER, scale=0.4)
    # Inside: the floor, the wall under each window, the bulkhead, the dash with its binnacle, the pleated bench.
    car.skin([[[-78.0, 0.0, 60.0], [-78.0, 86.0, 60.0]], [[52.0, 0.0, 60.0], [52.0, 86.0, 60.0]]], RUBBER, [0.0, 0.0, 1.0], scale=0.35)
    card = car.skin([[[-78.0, 86.5, 60.0], [-78.0, 84.0, 107.0]], [[52.0, 86.5, 60.0], [52.0, 84.0, 107.0]]], LINING, [0.0, -1.0, 0.0], scale=0.5)
    card.cut(line([(20.0, 26.0), (112.0, 26.0)], 1.0), 0.6, 0.6).lift(rect(40.0, 30.0, 84.0, 36.0, 2.0), 1.0, 1.0)
    for x, out in ((-78.0, 1.0), (52.0, -1.0)):
        car.skin([[[x, 0.0, 60.0], [x, 0.0, 107.0]], [[x, 87.0, 60.0], [x, 87.0, 107.0]]], LINING, [out, 0.0, 0.0], scale=0.35)
    dash = car.slab([42.0, 41.0, 99.0], [15.0, 42.0, 9.0], PLASTIC, 3.0, scale=0.6)
    del dash
    pleats = VINYL
    for center, size, turn in (([-40.0, 36.0, 74.0], [25.0, 36.5, 9.0], None), ([-66.0, 36.0, 101.0], [7.0, 36.5, 24.0], tilt('y', -12.0))):
        made = car.slab(center, size, pleats, 4.0, turn, scale=0.6)
        for chart in made.walls:
            chart.ribs(rect(0.0, -40.0, 200.0, 40.0), 8.0, 1.0, 90.0, 0.86)
    # A mirror on its arm, the door's handle, a wiper.
    car.bar([(43.0, 91.0, 105.0), (45.0, 99.0, 109.0), (46.0, 104.0, 114.0)], 0.8, 5, CHROME, scale=0.5)
    car.slab([45.5, 105.0, 122.5], [2.2, 7.0, 9.8], PLASTIC, 1.4, tilt('z', 8.0), scale=0.7)
    car.skin(np.array([[[-2.5, -5.8, -8.4], [-2.5, -5.8, 8.4]], [[-2.5, 5.8, -8.4], [-2.5, 5.8, 8.4]]]) @ tilt('z', 8.0).T + [45.5, 105.0, 122.5], CHROME, [-1.0, 0.0, 0.0], scale=0.6)
    car.slab([-46.0, 95.8, 98.9], [6.6, 1.0, 1.1], CHROME, 0.5)
    car.bar([(61.0, 12.0, 108.5), (48.0, 41.0, 126.0)], [0.9, 0.5], 4, PLASTIC, scale=0.4)

    # The bed: its skin, the rolled top edge, the ribbed inside, the wheel boxes, the plank floor.
    low = sill + 4.0
    bed = Hull(-252.0, -87.0, [-240.0, -222.0, -206.0] + arch_stations(back_arch, low) + [-96.0], across, [low] + rows[1:], width, lambda x: 1.0, lambda x: 106.0, (back_arch,), low, corner=5.0)
    box_ = bed.draw(car, flank, ends=nose.but(stones=0.2))
    bed.underside(car, lip=flank)
    shut(box_.back, [(-79.0, 64.0), (79.0, 64.0), (79.0, 112.0), (-79.0, 112.0)], 1.1, 0.8)
    box_.back.lift(rect(-66.0, 70.0, 66.0, 84.0, 2.0), 0.7, 1.4).cut(rounded_plate(-9.0, 92.0, 9.0, 99.0), 1.0, 1.0)
    car.slab([-253.0, 3.2, 95.6], [0.8, 3.2, 1.7], CHROME, scale=0.9, faces='brtu')
    inward = np.array([[np.clip(p[0], -246.0, -93.0), min(p[1], 84.0), 106.4] for p in bed.rim])
    car.skin(np.array([bed.rim, inward]), top, [0.0, 0.0, 1.0], group=bed.group)
    inside = slate.but(rust=0.9, mud=30.0, foot=66.0, arches=(), sun=0.45, hangs=False)
    down = np.array([inward, inward * [1, 1, 0] + [0.0, 0.0, 66.0]])
    wall = car.skin(down, inside, np.array([-170.0, 0.0, 86.0]) - (down[:-1, :-1] + down[1:, 1:]) / 2, scale=0.7)
    del wall
    floor = car.across((0.0, -247.0), (84.5, -92.0), PLANKS.but(board=13.0, upright=True), 0.7)
    grid = np.array([[(x, y, 66.0) for y in (0.0, 84.0)] for x in (-246.0, -93.0)])
    car.panel(grid, grid[..., [1, 0]], floor, [0.0, 0.0, 1.0])
    for y in np.arange(-78.0, 79.0, 13.0):
        floor.cut(line([(y, -247.0), (y, -92.0)], 1.2), 0.8, 0.5).lay(rect(y - 0.8, -247.0, y + 0.8, -92.0), GALVANISED)
    car.slab([-146.0, 73.0, 75.0], [43.0, 11.5, 10.0], inside, 3.0, scale=0.6)
    car.slab([-251.6, 88.3, 86.5], [2.0, 4.2, 7.0], RED_LENS, 0.7)
    car.slab([-251.6, 88.3, 76.0], [2.0, 4.2, 3.0], CLEAR_LENS, 0.7)
    # Under it: the frame's rails, the tray, the axles on their springs, the flaps behind the wheels.
    car.slab([-10.0, 40.0, 45.0], [236.0, 4.0, 5.5], UNDER, scale=0.3, faces='lru')
    car.skin([[[-250.0, 0.0, 50.0], [-250.0, 58.0, 50.0]], [[228.0, 0.0, 50.0], [228.0, 58.0, 50.0]]], UNDER, [0.0, 0.0, -1.0], scale=0.2)
    for x in (148.0, -146.0):
        car.bar([(x, 0.0, 35.0), (x, 72.0, 35.0)], 4.2, 7, UNDER, scale=0.35)
        leaf_spring(car, x, 52.0, 31.0, 48.0, 10.0, 2)
    car.lathe([-146.0, 0.0, 35.0], [1.0, 0.0, 0.0], [(-13.0, 5.0), (-8.0, 11.0), (4.0, 11.0), (12.0, 5.0)], 9, UNDER, scale=0.35)
    car.slab([-199.0, 80.0, 39.0], [0.7, 11.0, 14.0], RUBBER.but(kind='moulded', dusty=0.9), scale=0.5, faces='fbrl')
    car.reflect(half)

    # What there is one of: the wheel and its column, the gear lever, the number plates, the filler's cap, the exhaust, the aerial.
    steering(car, [21.0, -38.0, 113.0], -28.0)
    car.bar([(20.0, 0.0, 60.0), (12.0, 0.0, 84.0), (6.0, 0.0, 92.0)], [1.0, 0.9, 2.0], 6, PLASTIC, scale=0.4)
    car.slab([33.0, -38.0, 111.0], [8.0, 17.0, 5.0], PLASTIC, 2.5, scale=0.6)
    for x, sign in ((247.2, 1.0), (-267.2, -1.0)):
        number_plate(car, x, sign, 54.6)
    car.lathe([-100.0, -93.4, 92.0], [0.0, -1.0, 0.0], [(-0.6, 5.4), (0.8, 5.2), (1.4, 4.4), (1.4, 0.0)], 14, CHROME, crease=40.0)
    car.bar([(-60.0, 30.0, 42.0), (-200.0, 34.0, 42.0), (-262.0, 52.0, 40.0)], 2.6, 7, RUSTED, scale=0.4)
    car.bar([(66.0, 84.0, 104.0), (58.0, 85.0, 150.0), (46.0, 86.0, 196.0)], [0.35, 0.3, 0.2], 3, CHROME, scale=0.5)
    return car


def rounded_plate(a0, b0, a1, b1):
    return rect(a0, b0, a1, b1, min(abs(a1 - a0), abs(b1 - b0)) * 0.45)


def number_plate(car, x, sign, z, y=0.0, words='BK 2071'):
    """A pressed plate; its number is nobody's."""
    points = np.array([[[x, y - sign * a, z + b] for b in (-5.4, 5.4)] for a in (-22.0, 22.0)])
    chart = car.chart((-22.0, -5.4), (22.0, 5.4), PLATE)
    chart.lift(rect(-21.0, -4.4, 21.0, 4.4, 1.0), -0.4, 0.5).text(words, 0.0, 0.0, 6.0, (0.07, 0.07, 0.07), worn=0.8)
    car.panel(points, np.array([[(a, b) for b in (-5.4, 5.4)] for a in (-22.0, 22.0)]), chart, [sign, 0.0, 0.0])
    car.slab([x - sign * 0.6, y, z], [0.5, 22.4, 5.8], UNDER, scale=0.4, faces='lrtu')


# ---------------------------------------------------------------------------------------------------------------------
# The tractor.

def machine_wheel(model, middle, radius, half, rim, lugs, paint_, sides=28, **more):
    """A drive wheel: the lugged tyre on a dished steel disc, its bolts and hub; `middle` on the right, facing out."""
    x, y, z = middle
    tyre(model, middle, radius, half, rim, lugs, sides=sides, **more)
    r, w = rim, half * 0.80
    model.lathe(middle, [0.0, 1.0, 0.0], [(w + 0.6, r + 2.0), (w + 1.2, r + 0.4), (w - 0.6, r - 1.2), (w * 0.45, r - 3.2), (w * 0.30, r - 7.0)], sides, paint_, crease=46.0)
    face = model.lathe(middle, [0.0, 1.0, 0.0], [(w * 0.30, r - 6.0), (w * 0.12, r * 0.56), (w * 0.46, r * 0.36), (w * 0.52, r * 0.24)], sides // 2 * 2, paint_, crease=60.0)
    for run in face.runs:
        for a in np.arange(8) * np.pi / 4 + 0.2:
            run.lift(disc(r * 0.33 * np.cos(a), r * 0.33 * np.sin(a), r * 0.045), 0.9, 0.4)
            run.cut(disc(r * 0.68 * np.cos(a + 0.4), r * 0.68 * np.sin(a + 0.4), r * 0.06), 1.0, 0.5)
    model.lathe(middle, [0.0, 1.0, 0.0], [(w * 0.40, r * 0.25), (w * 0.86, r * 0.22), (w * 1.0, r * 0.15), (w * 1.0, 0.0)], 12, UNDER, crease=40.0, scale=0.7)
    model.lathe(middle, [0.0, -1.0, 0.0], [(w * 0.95, r + 1.0), (w * 0.3, r - 4.0), (w * 0.1, r * 0.3), (w * 0.1, 0.0)], 16, paint_.but(rust=0.8), crease=50.0, scale=0.4)


def tractor():
    """A two-wheel-drive farm tractor of forty years ago with a safety cab, 3.9 m long; it stands on its own wheels."""
    car = Vehicle('tractor')
    red = enamel((0.40, 0.105, 0.075), foot=62.0, mud=40.0, rust=0.52, arches=((-95.0, 80.0, 84.0),))
    cream = enamel((0.60, 0.575, 0.50), foot=20.0, mud=70.0, rust=0.55)
    frame = enamel((0.60, 0.575, 0.50), foot=80.0, mud=30.0, rust=0.45, hangs=True)
    cast = iron((0.17, 0.165, 0.155), rust=0.45)
    half = car.mark()
    machine_wheel(car, [-95.0, 76.0, 80.0], 80.0, 21.0, 43.0, 16, cream, sides=24, lug_high=5.4, lug_wide=8.0, scale=0.9, lug_scale=1.2)
    machine_wheel(car, [122.0, 64.0, 46.0], 46.0, 12.0, 25.0, 12, cream, sides=20, lug_high=3.4, lug_wide=5.2, scale=0.8, lug_scale=1.2)

    # The hood: its side sheet and its rounded top from the scuttle to the nose.
    along = np.array([12.0, 30.0, 60.0, 100.0, 140.0, 166.0, 176.0, 181.0, 183.0])
    wide = np.interp(along, [12.0, 60.0, 166.0, 176.0, 181.0, 183.0], [30.0, 27.5, 24.5, 24.0, 23.0, 21.5])
    tall = np.interp(along, [12.0, 166.0, 176.0, 181.0, 183.0], [142.0, 131.0, 128.6, 126.0, 123.5])
    section = np.radians([0.0, 22.5, 45.0, 67.5, 90.0])
    side = np.array([[(x, w, 94.0 + (t - 9.0 - 94.0) * share) for share in (0.0, 0.33, 0.66, 1.0)] for x, w, t in zip(along, wide, tall)])
    group = car._group()
    sheet = car.chart((11.5, 93.5), (183.5, 134.0), red.but(hangs=True, mud=22.0, foot=92.0, arches=()))
    car.panel(side, side[..., [0, 2]], sheet, [0.0, 1.0, 0.0], group=group)
    crown = np.array([[(x, 0.0, t + 2.0), (x, w * 0.35, t + 1.7), (x, w - 9.0, t)] + [(x, w - 9.0 + 9.0 * np.sin(a), t - 9.0 + 9.0 * np.cos(a)) for a in section[1:]] for x, w, t in zip(along, wide, tall)])
    girth = np.r_[0, np.cumsum(np.linalg.norm(np.diff(crown[2], axis=0), axis=1))]
    top = car.across((0.0, 11.5), (girth[-1] + 0.5, 183.5), red.but(sun=0.8, mud=0.0, rust=0.58, arches=()))
    car.panel(crown, np.stack(np.broadcast_arrays(girth[None], along[:, None]), -1), top, [0.0, 0.3, 1.0], group=group)
    # Louvres, a panel's shut line, the two catches, a pale band painted along the flank.
    for row in range(2):
        for x in np.arange(54.0, 112.0, 5.2):
            sheet.cut(rounded_plate(x, 100.0 + row * 12.0, x + 2.6, 110.0 + row * 12.0), 1.1, 0.5).lay(rounded_plate(x + 0.4, 100.4 + row * 12.0, x + 2.2, 109.6 + row * 12.0), DARK)
    sheet.cut(line([(38.0, 94.0), (38.0, 134.0)], 0.9), 0.6, 0.5).cut(line([(158.0, 94.0), (158.0, 134.0)], 0.9), 0.6, 0.5)
    sheet.lift(rounded_plate(118.0, 98.0, 152.0, 102.4), 0.5, 0.5).lay(rounded_plate(118.0, 98.0, 152.0, 102.4), cream.but(mud=0.0))
    for x in (46.0, 150.0):
        sheet.lay(rect(x - 1.4, 119.0, x + 1.4, 126.0, 0.8), CHROME).lift(rect(x - 1.4, 119.0, x + 1.4, 126.0, 0.8), 0.8, 0.4)
    top.cut(line([(-40.0, 158.0), (40.0, 158.0)], 0.9), 0.6, 0.5).cut(line([(-40.0, 38.0), (40.0, 38.0)], 0.9), 0.6, 0.5)
    car.skin(np.array([[(x, w, 94.0), (x, w - 3.0, 94.0)] for x, w in zip(along, wide)]), red.but(mud=0.0), [0.0, 0.0, -1.0], scale=0.3)
    # The nose: a painted frame round a recess with its slats, the lamps let into its top.
    nose, back = 183.0, 174.0
    brow = [(0.0, 125.5), (7.5, 125.2)] + [(12.5 + 9.0 * np.sin(a), 114.5 + 9.0 * np.cos(a)) for a in section]
    car.skin([[[nose, y, min(119.0, z - 0.1)], [nose, y, z]] for y, z in brow], red.but(mud=0.0), [1.0, 0.0, 0.0], scale=0.8)
    car.skin([[[nose, 21.5, 66.0], [nose, 21.5, 114.5]], [[nose, 18.0, 66.0], [nose, 18.0, 114.5]], [[back, 17.6, 66.0], [back, 17.6, 114.5]]], red.but(mud=20.0, foot=60.0), [0.6, -1.0, 0.0], crease=30.0, scale=0.8)
    car.skin([[[nose - 14.0, 21.5, 66.0], [nose - 14.0, 23.6, 94.0]], [[nose, 21.5, 66.0], [nose, 21.5, 94.0]]], red.but(mud=20.0, foot=60.0), [0.0, 1.0, 0.0], scale=0.8)
    car.skin([[[back, 0.0, 119.0], [nose, 0.0, 119.0]], [[back, 18.0, 119.0], [nose, 18.0, 119.0]]], DARK, [0.0, 0.0, -1.0], scale=0.3)
    core = car.skin([[[back, 0.0, 66.0], [back, 0.0, 119.0]], [[back, 18.0, 66.0], [back, 18.0, 119.0]]], iron(sun=0.3), [1.0, 0.0, 0.0], scale=0.7)
    core.ribs(rect(0.0, 0.0, 18.0, 53.0), 1.5, 0.6, 0.0)
    for z in np.arange(69.0, 102.0, 4.4):
        car.slab([nose - 1.8, 9.0, z], [1.5, 9.4, 0.85], cream.but(color=np.array((0.45, 0.43, 0.37)), mud=45.0, foot=60.0, rust=0.75), turn=tilt('y', 24.0), scale=0.8, faces='ftu')
    car.slab([nose - 1.6, 1.2, 85.0], [1.8, 1.2, 19.0], red, scale=0.6, faces='fl')
    round_lamp(car, [nose - 1.6, 9.8, 110.5], 6.9, sides=16)
    # Below the hood: the engine's block, sump, manifold and pump, the clutch housing, the gearbox and the axle's trumpets.
    engine = car.slab([88.0, 7.0, 82.0], [46.0, 8.0, 14.0], cast, 1.6, scale=0.6)
    del engine
    car.slab([88.0, 6.5, 100.0], [42.0, 11.0, 7.0], cast, 1.0, scale=0.5)
    car.slab([92.0, 5.0, 62.0], [36.0, 9.0, 7.0], cast, 2.0, scale=0.4)
    for x in np.linspace(60.0, 116.0, 4):
        car.bar([(x, 15.0, 98.0), (x + 1.0, 20.5, 95.0), (x + 5.0, 21.0, 88.0)], 2.3, 6, RUSTED, scale=0.4)
    car.bar([(56.0, 20.8, 88.0), (128.0, 20.8, 88.0)], 3.0, 7, RUSTED, scale=0.5)
    car.lathe([76.0, 19.5, 70.0], [0.0, 0.0, 1.0], [(-9.0, 0.0), (-9.0, 4.4), (6.0, 4.6), (8.0, 3.0), (8.0, 0.0)], 10, enamel((0.52, 0.40, 0.10), mud=0.0, rust=0.4), scale=0.7)
    car.lathe([142.0, 12.0, 90.0], [1.0, 0.0, 0.0], [(-3.0, 9.0), (-1.0, 7.4), (1.0, 7.4), (3.0, 9.0), (3.0, 0.0)], 12, UNDER, scale=0.5)
    car.slab([150.0, 6.0, 65.0], [34.0, 11.0, 8.0], cast, 1.5, scale=0.5)
    car.slab([10.0, 8.0, 80.0], [34.0, 10.0, 18.0], cast, 3.0, scale=0.5)
    car.slab([-72.0, 11.0, 78.0], [50.0, 13.0, 23.0], cast, 3.0, scale=0.6)
    car.lathe([-95.0, 0.0, 80.0], [0.0, 1.0, 0.0], [(18.0, 20.0), (24.0, 19.0), (30.0, 12.5), (52.0, 10.0), (54.0, 15.0), (58.0, 15.0), (58.0, 6.0), (72.0, 6.0)], 12, cast, crease=40.0, scale=0.5)
    # The front axle: its beam on the pivot, the knuckles and the track rod.
    car.bar([(122.0, 0.0, 53.0), (122.0, 30.0, 51.0), (122.0, 48.0, 48.0)], [5.5, 5.0, 4.4], 6, cast, scale=0.5)
    car.lathe([122.0, 46.0, 46.0], [0.0, 1.0, 0.0], [(0.0, 5.6), (7.0, 5.6), (9.0, 3.6), (18.0, 3.6)], 10, UNDER, scale=0.5)
    car.bar([(122.0, 49.0, 38.0), (122.0, 48.0, 62.0)], 3.0, 7, UNDER, scale=0.4)
    car.bar([(108.0, 0.0, 44.0), (108.0, 46.0, 44.0), (120.0, 50.0, 45.0)], 1.5, 6, UNDER, scale=0.4)
    # Weights hung on the front carrier.
    car.slab([190.0, 0.0, 66.0], [9.0, 20.0, 3.5], cast, 1.0, scale=0.4, faces='fbrlt')
    for y in (3.8, 11.4, 19.0):
        car.slab([200.0, y, 63.0], [7.5, 3.35, 13.0], red.but(mud=30.0, foot=52.0, rust=0.66), 1.6, scale=0.7)

    # The mudguards: over each rear wheel, with their inner walls down to the platform.
    guard = red.but(sun=0.5, rust=0.6)
    turn = np.radians(np.array([-8.0, 6.0, 22.0, 40.0, 58.0, 76.0, 94.0, 112.0, 130.0, 146.0]))
    arc = np.stack([-95.0 + 88.0 * np.cos(turn), 0 * turn, 80.0 + 88.0 * np.sin(turn)], -1)
    inside = np.array([-95.0, 0.0, 80.0])
    outward = (arc - inside) / 88.0
    lip = np.stack([arc + [0.0, 51.0, 0.0] - outward * 2.0, arc + [0.0, 53.0, 0.0], arc + [0.0, 76.0, 0.0] + outward * 1.6, arc + [0.0, 97.0, 0.0], arc + [0.0, 99.0, 0.0] - outward * 1.6, arc + [0.0, 98.6, 0.0] - outward * 5.0], 1)
    shell = car.skin(lip, guard, (outward[:-1] + outward[1:])[:, None] + [0.0, 0.35, 0.0], crease=50.0)
    shell.lift(line([(4.0, 26.0), (240.0, 26.0)], 5.0), 0.8, 1.2)
    car.skin(np.stack([arc + [0.0, 51.4, 0.0] - outward * 2.6, arc + [0.0, 76.0, 0.0] + outward * 0.4, arc + [0.0, 98.0, 0.0] - outward * 1.6], 1), UNDER.but(sun=0.0), -(outward[:-1] + outward[1:])[:, None], scale=0.35)
    # The wall is a fan of strips down to a chord between its ends.
    foot = arc[0] + (arc[-1] - arc[0]) * np.linspace(0, 1, len(arc))[:, None]
    wall = np.stack([arc + [0.0, 51.0, 0.0] - outward * 2.0, foot + [0.0, 51.0, 0.0]], 1)
    for sign, stuff, offset in ((-1.0, guard.but(sun=0.0, hangs=False), 0.0), (1.0, UNDER.but(sun=0.0), 0.8)):
        flat = wall[..., [0, 2]]
        chart = car.chart(flat.reshape(-1, 2).min(0) - 0.5, flat.reshape(-1, 2).max(0) + 0.5, stuff, 0.7 if sign < 0 else 0.3)
        car.panel(wall + [0.0, offset, 0.0], flat, chart, [0.0, sign, 0.0])
    # Lamps on the mudguards: tail and stop behind, a sidelight ahead.
    car.slab([-172.0, 88.0, 122.0], [2.2, 5.4, 5.0], RED_LENS, 0.8)
    car.slab([-169.0, 88.0, 122.0], [2.6, 6.4, 6.0], UNDER, 0.6, scale=0.5)
    car.slab([-12.0, 90.0, 132.0], [2.4, 4.6, 3.4], AMBER, 0.8)
    car.slab([-15.0, 90.0, 131.0], [2.0, 5.2, 4.4], UNDER, 0.6, scale=0.5)

    # The platform, its step and the battery's box.
    plate = car.slab([-18.0, 32.0, 69.0], [32.0, 20.0, 1.8], UNDER, 0.6, scale=0.7)
    del plate
    car.bar([(-2.0, 50.0, 68.0), (-2.0, 58.0, 50.0), (-2.0, 58.0, 41.0)], 1.5, 4, UNDER, scale=0.4)
    car.bar([(-26.0, 50.0, 68.0), (-26.0, 58.0, 50.0), (-26.0, 58.0, 41.0)], 1.5, 4, UNDER, scale=0.4)
    car.slab([-14.0, 59.0, 40.5], [14.0, 7.0, 1.2], GALVANISED, scale=0.6)
    car.slab([30.0, 28.0, 80.0], [15.0, 9.5, 11.0], UNDER, 1.2, scale=0.5)

    # The cab: posts, sills and rails, glass before and behind, open at the sides, a pressed roof.
    a_low, a_high, b_low, b_high = [12.0, 49.0, 96.0], [2.0, 47.0, 236.0], [-104.0, 50.0, 118.0], [-96.0, 47.0, 236.0]
    for foot_, head in ((a_low, a_high), (b_low, b_high)):
        car.bar([foot_, head], 3.6, 4, frame, up=(1, 0, 0), crease=30.0)
    car.bar([[-4.0, 50.0, 70.0], [10.0, 49.5, 98.0]], 3.4, 4, frame, up=(1, 0, 0), crease=30.0)
    for z, x in ((143.0, 8.8), (230.0, 2.4)):
        car.bar([[x, 0.0, z], [x, 47.5, z]], 2.6, 4, frame, up=(1, 0, 0), crease=30.0)
    for z, x in ((152.0, -101.8), (230.0, -96.4)):
        car.bar([[x, 0.0, z], [x, 48.5, z]], 2.6, 4, frame, up=(1, 0, 0), crease=30.0)
    car.bar([[2.0, 47.2, 230.0], [-96.0, 47.2, 230.0]], 2.6, 4, frame, crease=30.0)
    car.bar([[8.0, 49.0, 143.0], [-10.0, 50.0, 138.0], [-20.0, 51.5, 128.0]], 1.5, 6, PLASTIC, scale=0.5)
    # Each pane in its rubber.
    for (x0, z0, y0), (x1, z1, y1), part, out in (((9.0, 145.0, 46.0), (2.6, 228.0, 45.0), SCREEN, 1.0), ((-101.8, 154.0, 47.0), (-96.6, 228.0, 45.0), BACK_PANE, -1.0)):
        car.pane([[[x0, 0.0, z0], [x1, 0.0, z1]], [[x0, y0, z0], [x1, y1, z1]]], part[:2], part[2:], [out, 0.0, 0.2])
        for low_, high_ in (([x0, 0.0, z0 + 0.8], [x0, y0, z0 + 0.8]), ([x1, 0.0, z1 - 0.8], [x1, y1, z1 - 0.8]), ([x0, y0 - 0.6, z0], [x1, y1 - 0.6, z1])):
            car.bar([low_, high_], 1.0, 4, RUBBER, up=(1, 0, 0), scale=0.4)
    # The scuttle from the hood out to the posts, the dash behind it.
    car.skin([[[12.0, 27.0, 94.0], [12.0, 29.0, 134.0], [9.0, 22.0, 143.0]], [[12.0, 48.0, 94.0], [12.0, 48.0, 134.0], [9.0, 48.0, 143.0]]], red.but(mud=0.0, hangs=False, arches=()), [1.0, 0.0, 0.0], scale=0.8)
    car.skin([[[10.8, 0.0, 70.0], [10.8, 0.0, 143.0]], [[10.8, 48.0, 70.0], [10.8, 48.0, 143.0]]], LINING, [-1.0, 0.0, 0.0], scale=0.4)
    ring_ = np.array([(28.0, 0.0), (28.0, 34.0), (26.0, 46.0), (19.0, 54.0), (8.0, 57.0), (-60.0, 57.0), (-100.0, 57.0), (-109.0, 54.0), (-114.0, 46.0), (-115.0, 34.0), (-115.0, 0.0)])
    steps = [(0.0, 238.0), (0.0, 243.0), (0.03, 247.0), (0.10, 249.5), (0.16, 249.0), (0.24, 251.5), (0.6, 253.0), (1.0, 253.4)]
    shell = np.array([np.column_stack([ring_[:, 0] + (-43.0 - ring_[:, 0]) * share, ring_[:, 1] * (1 - share), np.full(len(ring_), z)]) for share, z in steps])
    roof = car.across((0.0, -120.0), (62.0, 33.0), cream.but(sun=0.7, mud=0.0, rust=0.6))
    # The rim's height is laid out past its edge, or it would have no room on the chart.
    flat = shell[..., [1, 0]].copy()
    flat[0] += np.sign(flat[0] - [0.0, -43.0]) * [4.0, 4.5]
    car.panel(shell, flat, roof, [0.0, 0.0, 1.0], crease=40.0)
    car.skin(np.array([shell[0], shell[0] * [1, 0, 1] + [0.0, 0.0, 1.0]]), LINING, [0.0, 0.0, -1.0], scale=0.35)
    for x, sign in ((30.0, 1.0), (-117.0, -1.0)):
        car.slab([x, 40.0, 242.0], [3.6, 6.4, 4.6], PLASTIC, 1.0, scale=0.7)
        car.slab([x + sign * 3.5, 40.0, 242.0], [0.5, 5.2, 3.5], LAMP, scale=1.0, faces='f' if sign > 0 else 'b')
    car.bar([(4.0, 48.0, 196.0), (12.0, 62.0, 200.0), (14.0, 70.0, 204.0)], 0.8, 5, UNDER, scale=0.5)
    car.slab([13.0, 73.0, 196.0], [1.8, 7.6, 11.5], PLASTIC, 1.2, tilt('z', 10.0), scale=0.7)
    # The hitch: lift arms, rods, lower links with their balls, a stay chain.
    car.bar([(-108.0, 16.0, 104.0), (-124.0, 20.0, 108.0), (-152.0, 26.0, 99.0)], [3.4, 3.0, 2.2], 6, cast, flat=0.6, scale=0.6)
    car.bar([(-152.0, 26.0, 99.0), (-154.0, 30.0, 54.0)], 1.7, 6, UNDER, scale=0.6)
    car.bar([(-112.0, 22.0, 48.0), (-152.0, 30.0, 52.0), (-186.0, 34.0, 50.0)], [2.8, 3.2, 2.6], 4, cast, flat=0.45, up=(0, 1, 0), scale=0.7)
    car.lathe([-189.0, 34.0, 50.0], [0.0, 1.0, 0.0], [(-2.2, 1.8), (-2.2, 4.4), (2.2, 4.4), (2.2, 1.8)], 10, UNDER, scale=0.7)
    car.bar([(-118.0, 40.0, 60.0), (-140.0, 34.0, 50.0), (-162.0, 32.0, 50.0)], 0.9, 5, RUSTED, scale=0.5)
    car.reflect(half)

    # One of each: the seat, the wheel, the levers, the pipes, the top link and the shaft's guard.
    pleats = VINYL.but(color=np.array((0.16, 0.15, 0.14)))
    for center, size, lean in (([-66.0, 0.0, 110.0], [20.0, 23.0, 5.0], tilt('y', -4.0)), ([-90.0, 0.0, 129.0], [4.5, 21.0, 17.0], tilt('y', -12.0))):
        made = car.slab(center, size, pleats, 3.0, lean, scale=0.7)
        for chart in made.walls:
            chart.ribs(rect(0.0, -40.0, 200.0, 40.0), 7.0, 0.9, 90.0, 0.86)
    car.slab([-68.0, 0.0, 99.0], [13.0, 12.0, 7.0], UNDER, 1.0, scale=0.4)
    steering(car, [-22.0, 0.0, 132.0], -62.0, 20.0, 36.0)
    car.slab([5.0, 0.0, 132.0], [6.0, 18.0, 9.0], PLASTIC, 2.5, scale=0.7).low.lay(disc(8.0, 132.0, 4.0), CLEAR_LENS)
    for y, x, z in ((9.0, -40.0, 100.0), (-9.0, -44.0, 98.0), (34.0, -70.0, 116.0), (39.0, -76.0, 114.0)):
        car.bar([(x + 10.0, y, 74.0), (x + 3.0, y, z - 8.0), (x, y, z)], [0.9, 0.8, 0.8], 5, UNDER, scale=0.4)
        car.lathe([x, y, z], [0.0, 0.0, 1.0], [(-1.0, 1.2), (0.6, 2.3), (2.6, 1.8), (3.4, 0.0)], 7, PLASTIC if y != 34.0 else RED_LENS, scale=0.6)
    car.bar([(104.0, 11.0, 128.0), (104.0, 11.0, 146.0)], 3.0, 8, RUSTED, up=(1, 0, 0), scale=0.7)
    car.lathe([104.0, 11.0, 146.0], [0.0, 0.0, 1.0], [(0.0, 3.0), (2.0, 6.8), (36.0, 6.8), (39.0, 3.1)], 14, RUSTED.but(paint=0.5, was=(0.08, 0.078, 0.075)), crease=40.0)
    car.bar([(104.0, 11.0, 184.0), (104.0, 11.0, 214.0), (98.0, 11.0, 222.0), (91.0, 11.0, 225.0)], 2.9, 9, RUSTED, up=(1, 0, 0), scale=0.8)
    car.lathe([66.0, -10.0, 134.0], [0.0, 0.0, 1.0], [(0.0, 4.4), (20.0, 4.4), (21.0, 8.8), (25.0, 9.6), (33.0, 9.0), (36.0, 5.0), (36.6, 0.0)], 14, UNDER, crease=36.0, scale=0.8)
    car.bar([(-122.0, 0.0, 96.0), (-150.0, 0.0, 95.0), (-180.0, 0.0, 92.0)], [2.0, 3.0, 2.0], 7, UNDER, scale=0.7)
    car.lathe([-120.0, 0.0, 70.0], [-1.0, 0.0, 0.0], [(0.0, 9.0), (3.0, 9.0), (4.0, 3.2), (15.0, 3.2), (15.0, 0.0)], 12, UNDER, scale=0.7)
    car.slab([-146.0, 0.0, 40.0], [34.0, 5.0, 2.4], cast, 0.8, scale=0.6)
    car.slab([-122.0, 0.0, 84.0], [3.0, 17.0, 16.0], cast, 1.0, scale=0.6)
    for y in (-14.0, 14.0):
        car.bar([(-126.0, y, 90.0), (-136.0, y * 1.2, 84.0), (-134.0, y * 1.5, 66.0), (-122.0, y * 1.4, 58.0)], 1.1, 5, RUBBER, scale=0.4)
    car.lathe([-70.0, 0.0, 253.0], [0.0, 0.0, 1.0], [(0.0, 6.0), (2.4, 5.6), (2.4, 4.6), (10.0, 4.2), (12.4, 2.6), (12.8, 0.0)], 12, AMBER, scale=0.8)
    number_plate(car, -117.4, -1.0, 146.0, words='BF 119')
    return car


# ---------------------------------------------------------------------------------------------------------------------
# The shop's lorry.

LORRY_ARCHES = ((165.0, 39.0, 48.0),)
LORRY_FLOOR = 100.0


def lorry():
    """A light forward-control flatbed, 5.6 m long, drop sides of plank; its wheels (twin behind) are placed with it."""
    car = Vehicle('lorry')
    sage = enamel((0.215, 0.305, 0.235), arches=LORRY_ARCHES, foot=50.0, mud=46.0, rust=0.5)
    ivory = enamel((0.60, 0.57, 0.475), foot=80.0, mud=0.0, rust=0.52)
    flank, nose = sage.but(hangs=True), sage.but(hangs=True, stones=0.7)
    half = car.mark()
    sill, belt = 52.0, 126.0
    rows = [52.0, 60.0, 72.0, 86.0, 98.0, 106.0, 107.5, 113.0, 114.5]
    width = lambda z: np.interp(z, [52.0, 60.0, 86.0, 106.0, 107.5, 113.0, 114.5, 126.0], [93.5, 95.5, 97.0, 97.0, 95.6, 95.6, 97.0, 95.0])  # noqa: E731
    across = [0.0, 0.3, 0.52, 0.56, 0.7, 0.86, 0.96, 1.0]
    lean = lambda z: np.interp(z, [52.0, 66.0, 100.0, 126.0], [2.5, 0.0, 0.0, 2.0])  # noqa: E731
    body = Hull(104.0, 262.0, [116.0] + arch_stations(LORRY_ARCHES[0], sill) + [222.0, 238.0], across, rows, width, lambda x: 1.0 - 0.03 * step(190.0, 262.0, x), lambda x: belt, LORRY_ARCHES, sill, lean_nose=lean,
                corner=13.0, front_low=56.0)
    shell = body.draw(car, flank, lambda face, p: not (face == 'front' and 72.0 < p[2] < 98.0 and p[1] < 49.0), ends=nose)
    body.underside(car, lip=flank)
    body.deck(car, ivory.but(hangs=False), 105.0, 262.0, [0.93, 0.97, 1.0], lambda x, share: 0.0 * share)
    # The cowl, under the foot of the screen, which bows back from the face at its corners.
    brow = body.rim[[i for i, kind in enumerate(body.kinds) if kind in ('front turn', 'front')]]
    car.skin(np.stack([brow, brow * [1.0, 0.93, 1.0] - [15.0, 0.0, -0.3]], 1), ivory.but(hangs=False), [0.0, 0.0, 1.0], group=body.group)
    # The door, a round filler flap, a step's recess, the panel lines of the face, a badge with nothing on it.
    shut(shell.side, rounded([(126.0, 91.0), (150.0, 91.0), (190.0, 91.0), (216.0, 68.0), (232.0, 68.0), (232.0, 131.0), (126.0, 131.0)], 4.0))
    shell.side.cut(rounded_plate(129.0, 116.4, 143.0, 121.8), 1.0, 1.4).cut(disc(136.0, 110.2, 1.1), 0.4, 0.4)
    shell.side.cut(rect(224.0, 53.5, 243.0, 62.5, 2.0), 2.2, 0.8).lay(rect(225.0, 54.5, 242.0, 61.5, 1.4), DARK)
    shell.side.lay(rect(240.0, 98.0, 247.0, 103.6, 1.2), AMBER).lift(rect(239.4, 97.4, 247.6, 104.2, 1.6), 0.5, 0.4)
    shut(shell.front, [(-74.0, 66.0), (74.0, 66.0), (74.0, 110.0), (-74.0, 110.0)], 0.9, 0.6)
    shell.front.lift(rounded_plate(-17.0, 113.2, 17.0, 120.0), 0.6, 0.6).lay(rounded_plate(-17.0, 113.2, 17.0, 120.0), GALVANISED)
    for a in np.linspace(-64.0, 64.0, 9):
        if abs(a) > 20:
            shell.front.cut(rect(a - 5.0, 115.6, a + 5.0, 117.4, 0.8), 1.2, 0.5).lay(rect(a - 4.6, 115.9, a + 4.6, 117.1, 0.5), DARK)
    # The grille between the lamps: a recess, its bars, a mesh behind them.
    face, deep = 262.0, 254.0
    for z, up in ((98.0, -1.0), (72.0, 1.0)):
        car.skin([[[face - 0.5, 0.0, z], [deep, 0.0, z]], [[face - 0.5, 49.5, z], [deep, 49.5, z]]], PLASTIC, [0.0, 0.0, up], scale=0.5)
    car.skin([[[face - 0.6, 49.5, 72.0], [deep, 49.5, 72.0]], [[face - 0.6, 49.5, 98.0], [deep, 49.5, 98.0]]], PLASTIC, [0.0, -1.0, 0.0], scale=0.5)
    core = car.skin([[[deep, 0.0, 72.0], [deep, 0.0, 98.0]], [[deep, 50.0, 72.0], [deep, 50.0, 98.0]]], iron(sun=0.3), [1.0, 0.0, 0.0], scale=0.6)
    core.ribs(rect(0.0, 0.0, 50.0, 26.0), 1.6, 0.6, 90.0)
    for z in np.linspace(76.0, 94.0, 4):
        car.slab([face - 1.6, 24.8, z], [1.8, 24.8, 1.2], ivory.but(foot=60.0, mud=40.0, sun=0.0, rust=0.62), turn=tilt('y', 14.0), scale=0.8, faces='ftu')
    car.slab([face + 0.4, 68.0, 85.0], [1.6, 15.5, 13.0], ivory.but(foot=60.0, mud=40.0, sun=0.0), 1.6, scale=0.9)
    round_lamp(car, [face + 4.8, 68.0, 85.0], 10.2)
    car.slab([face - 1.6, 76.0, 62.6], [2.2, 8.0, 3.2], AMBER, 0.7)
    bumper(car, [(275.0, 0.0), (275.0, 58.0), (273.0, 82.0), (266.0, 94.0), (252.0, 99.0), (238.0, 100.0)], 40.0, 58.0, iron((0.20, 0.195, 0.185), sun=0.3, foot=38.0, mud=40.0, rust=0.55), scale=0.9)
    car.slab([262.0, 34.0, 49.0], [11.0, 4.0, 5.0], UNDER, scale=0.4)

    # The cab's top half.
    cabin = Glasshouse((258.5, 9.0, 94.0, 13.0, 105.0, 5.0), (238.0, 6.0, 84.0, 12.0, 109.0, 6.0), belt, 204.0, sides=((0.16, 0.90),), back=0.62, sill=0.10)
    house = cabin.draw(car, ivory.but(hangs=True), ivory.but(sun=0.75, rust=0.6), {'front': SCREEN, 'side': SIDE_PANE, 'back': BACK_PANE})
    house.side.cut(line([(126.0, 125.0), (127.5, 204.0)], 0.9), 0.6, 0.5)
    car.bar([(212.0, 92.6, 134.0), (207.0, 86.6, 195.0)], 0.9, 4, RUBBER, scale=0.4)
    # Inside: the raised floor over the engine, door cards, the bench, a dash across.
    car.skin([[[106.0, 0.0, 92.0], [106.0, 91.0, 92.0]], [[256.0, 0.0, 92.0], [256.0, 91.0, 92.0]]], RUBBER, [0.0, 0.0, 1.0], scale=0.3)
    card = car.skin([[[106.0, 91.5, 90.0], [106.0, 91.0, 128.0]], [[250.0, 91.5, 90.0], [250.0, 91.0, 128.0]]], LINING, [0.0, -1.0, 0.0], scale=0.45)
    card.cut(line([(20.0, 18.0), (120.0, 18.0)], 1.0), 0.6, 0.6).lift(rect(44.0, 22.0, 90.0, 28.0, 2.0), 1.0, 1.0)
    car.skin([[[107.0, 0.0, 90.0], [107.0, 0.0, 128.0]], [[107.0, 92.0, 90.0], [107.0, 92.0, 128.0]]], LINING, [1.0, 0.0, 0.0], scale=0.3)
    car.slab([236.0, 42.0, 119.0], [13.0, 41.0, 9.0], PLASTIC, 3.0, scale=0.6)
    for center, size, turn in (([148.0, 42.0, 104.0], [25.0, 42.0, 9.0], None), ([120.0, 42.0, 134.0], [6.5, 42.0, 26.0], tilt('y', -9.0))):
        made = car.slab(center, size, VINYL.but(color=np.array((0.225, 0.20, 0.175))), 4.0, turn, scale=0.6)
        for chart in made.walls:
            chart.ribs(rect(0.0, -44.0, 200.0, 44.0), 8.0, 1.0, 90.0, 0.86)
    # Mirrors on hoops, handles, wipers.
    car.bar([(240.0, 95.0, 122.0), (246.0, 106.0, 128.0), (246.0, 109.0, 150.0), (246.0, 108.0, 186.0), (237.0, 86.0, 193.0)], 1.0, 5, UNDER, up=(1, 0, 0), scale=0.5)
    car.slab([244.5, 110.0, 166.0], [2.0, 8.0, 14.0], PLASTIC, 1.4, tilt('z', 8.0), scale=0.7)
    car.skin(np.array([[[-2.3, -6.8, -12.6], [-2.3, -6.8, 12.6]], [[-2.3, 6.8, -12.6], [-2.3, 6.8, 12.6]]]) @ tilt('z', 8.0).T + [244.5, 110.0, 166.0], CHROME, [-1.0, 0.0, 0.0], scale=0.6)
    car.slab([136.0, 98.4, 119.2], [6.6, 1.0, 1.1], CHROME, 0.5)
    car.bar([(258.0, 16.0, 129.5), (252.0, 52.0, 148.0)], [0.9, 0.5], 4, PLASTIC, scale=0.4)

    # The chassis: rails, cross members, axles on their springs, the differential.
    car.slab([-10.0, 40.0, 72.0], [262.0, 4.0, 8.0], UNDER, scale=0.35, faces='lrub')
    for x in (-250.0, -190.0, -60.0, 0.0, 60.0):
        car.slab([x, 18.0, 72.0], [3.5, 18.0, 5.0], UNDER, scale=0.3, faces='fbu')
    for x in (165.0, -125.0):
        car.bar([(x, 0.0, 39.0), (x, 80.0, 39.0)], 4.6, 7, UNDER, scale=0.35)
        leaf_spring(car, x, 40.0, 44.0, 58.0, 15.0, 3)
    car.lathe([-125.0, 0.0, 39.0], [1.0, 0.0, 0.0], [(-15.0, 5.0), (-9.0, 13.0), (5.0, 13.0), (14.0, 5.0)], 10, UNDER, scale=0.35)
    # The flatbed: bearers, the plank floor in its steel edge, three-plank sides on posts, their catches.
    left, right, tail, head, floor = 0.0, 104.0, -290.0, 92.0, LORRY_FLOOR
    timber = PLANKS.but(board=14.0, was=(0.20, 0.27, 0.21))
    steel = sage.but(foot=70.0, mud=40.0, rust=0.62, arches=())
    for x in np.linspace(-270.0, 76.0, 7):
        car.slab([x, 51.0, floor - 11.0], [4.0, 51.0, 6.0], PLANKS.but(board=20.0), scale=0.3, faces='fbru')
    grid = np.array([[(x, y, floor) for y in (0.0, right - 3.0)] for x in (tail + 3.0, head - 2.0)])
    boards = car.across((0.0, tail + 2.0), (right - 2.0, head - 1.0), PLANKS.but(board=14.0, upright=True, first=-105.0), 0.62)
    car.panel(grid, grid[..., [1, 0]], boards, [0.0, 0.0, 1.0])
    for y in np.arange(-91.0, 92.0, 14.0):
        boards.cut(line([(y, tail), (y, head)], 1.0), 0.8, 0.5)
    car.skin(grid - [0.0, 0.0, 5.0], PLANKS.but(board=14.0), [0.0, 0.0, -1.0], scale=0.2)
    car.slab([(tail + head) / 2, right - 1.0, floor - 3.0], [(head - tail) / 2, 2.4, 5.0], steel, scale=0.7, faces='rtu')
    car.slab([tail + 1.0, right / 2, floor - 3.0], [2.4, right / 2 + 1.0, 5.0], steel, scale=0.7, faces='btu')
    # A side is one leaf on hinges, its planks cut into its face; so is the tailboard.
    length, high = head - tail - 6.0, 42.0
    middle_x, middle_z = (head + tail) / 2, floor + 2.5 + high / 2
    outer = car.skin([[[tail + 3.0, right + 0.4, floor + 2.5], [tail + 3.0, right + 0.4, floor + 2.5 + high]], [[head - 3.0, right + 0.4, floor + 2.5], [head - 3.0, right + 0.4, floor + 2.5 + high]]], timber.but(foot=60.0),
                     [0.0, 1.0, 0.0], scale=0.85)
    inner = car.skin([[[tail + 3.0, right - 3.0, floor], [tail + 3.0, right - 3.0, floor + 2.5 + high]], [[head - 3.0, right - 3.0, floor], [head - 3.0, right - 3.0, floor + 2.5 + high]]], PLANKS.but(board=14.0), [0.0, -1.0, 0.0], scale=0.6)
    car.slab([middle_x, right - 1.3, floor + 2.5 + high], [length / 2, 1.7, 0.4], PLANKS.but(board=20.0), scale=0.5, faces='tu')
    back = car.across((0.0, floor + 2.0), (right - 2.0, floor + 3.0 + high), timber.but(first=floor + 2.5), 0.85)
    flat = np.array([[(y, z) for z in (floor + 2.5, floor + 2.5 + high)] for y in (0.0, right - 3.0)])
    car.panel(np.dstack([np.full((2, 2), tail - 0.4), flat]), flat, back, [-1.0, 0.0, 0.0])
    inside = car.skin(np.dstack([np.full((2, 2), tail + 3.0), flat]), PLANKS.but(board=14.0), [1.0, 0.0, 0.0], scale=0.6)
    car.slab([tail + 1.3, right / 2, floor + 2.5 + high], [1.7, right / 2, 0.4], PLANKS.but(board=20.0), scale=0.5, faces='tu')
    for chart, low_, span, start in ((outer, 0.0, length, 0.0), (inner, 0.0, length, 2.5), (inside, 0.0, right, 0.0), (back, -right, right, floor + 2.5)):
        for step_ in (14.0, 28.0):
            chart.cut(line([(low_, start + step_), (span, start + step_)], 1.3), 1.1, 0.5).shade(line([(low_, start + step_), (span, start + step_)], 1.0), -0.55, 0.5)
    for x in np.linspace(tail + 10.0, head - 10.0, 5):
        car.slab([x, right + 1.4, middle_z], [2.6, 1.2, high / 2 + 0.6], steel, scale=0.8, faces='fbrt')
        car.slab([x, right + 2.2, floor - 1.0], [4.2, 1.5, 4.0], UNDER, 0.6, scale=0.6)
    for y in (10.0, 52.0, 92.0):
        car.slab([tail - 1.6, y, middle_z], [1.2, 2.6, high / 2 + 0.6], steel, scale=0.8, faces='lrbt')
        car.slab([tail - 2.2, y, floor - 1.0], [1.5, 4.2, 4.0], UNDER, 0.6, scale=0.6)
    for x, y in ((tail + 1.0, right + 0.4), (head - 1.0, right + 0.4)):
        car.slab([x, y - 1.5, floor + 23.0], [2.8, 2.8, 24.0], steel, 0.6, scale=0.7)
        car.bar([(x + 4.0, y + 2.6, floor + 36.0), (x - 3.0, y + 3.2, floor + 37.0), (x - 3.0, y + 3.2, floor + 28.0)], 0.9, 5, GALVANISED, scale=0.6)
    # The headboard: a ladder of steel with planks behind, proud of the cab.
    top = 192.0
    car.slab([head + 1.0, right - 6.0, (floor + top) / 2], [2.8, 2.8, (top - floor) / 2], steel, scale=0.7, faces='fblr')
    car.slab([head + 1.0, 36.0, (floor + top) / 2], [2.4, 2.2, (top - floor) / 2], steel, scale=0.7, faces='fblr')
    car.slab([head + 1.0, (right - 3.0) / 2, top], [3.0, (right - 3.0) / 2, 2.8], steel, scale=0.7)
    for z in (floor + 22.0, floor + 50.0, floor + 76.0):
        plank = car.slab([head - 2.6, (right - 6.0) / 2, z], [1.2, (right - 6.0) / 2, 7.0], PLANKS.but(board=20.0), scale=0.6, faces='fbtu')
        del plank
    # The mudguards over the twin wheels, the flap behind.
    turn = np.radians(np.linspace(12.0, 168.0, 8))
    arc = np.stack([-125.0 + 46.0 * np.cos(turn), 0 * turn, 39.0 + 46.0 * np.sin(turn)], -1)
    outward = np.stack([np.cos(turn), 0 * turn, np.sin(turn)], -1)
    car.skin(np.stack([arc + [0.0, 50.0, 0.0], arc + [0.0, 98.0, 0.0], arc + [0.0, 98.4, 0.0] - outward * 4.0], 1), iron(sun=0.3), (outward[:-1] + outward[1:])[:, None] + [0.0, 0.3, 0.0], scale=0.5)
    car.skin(np.stack([arc + [0.0, 50.0, 0.0], arc + [0.0, 98.0, 0.0]], 1) - outward[:, None] * 0.6, UNDER, -(outward[:-1] + outward[1:])[:, None], scale=0.3)
    car.slab([-172.0, 74.0, 34.0], [0.7, 23.0, 15.0], RUBBER.but(kind='moulded', dusty=0.9), scale=0.5, faces='fbrl')
    # The tail: a bar carrying the lamps and the plate.
    car.slab([tail + 4.0, 50.0, 74.0], [2.4, 50.0, 5.0], steel, 0.6, scale=0.7)
    car.slab([tail + 0.4, 84.0, 74.0], [2.2, 9.5, 4.4], RED_LENS, 0.7)
    car.slab([tail + 0.4, 68.5, 74.0], [2.2, 5.0, 4.4], AMBER, 0.7)
    car.slab([tail + 10.0, 40.0, 84.0], [4.0, 3.0, 12.0], UNDER, scale=0.4, faces='bflr')
    car.reflect(half)

    # One of each: the wheel, the gear lever, the tank on the left, the toolbox and the spare on the right, the exhaust, the plates.
    steering(car, [214.0, -42.0, 134.0], -58.0, 21.0, 20.0)
    car.bar([(196.0, 0.0, 92.0), (190.0, 0.0, 116.0), (184.0, 2.0, 124.0)], [1.1, 0.9, 2.2], 6, PLASTIC, scale=0.4)
    car.lathe([-6.0, -74.0, 66.0], [1.0, 0.0, 0.0], [(0.0, 0.0), (0.0, 17.0), (2.0, 19.0), (22.0, 19.0), (24.0, 19.8), (26.0, 19.0), (54.0, 19.0), (56.0, 17.0), (56.0, 0.0)], 18, enamel((0.19, 0.185, 0.175), foot=46.0, mud=50.0, rust=0.62), crease=35.0)
    for x in (6.0, 38.0):
        car.lathe([x, -74.0, 66.0], [1.0, 0.0, 0.0], [(0.0, 19.0), (0.0, 20.0), (4.0, 20.0), (4.0, 19.0)], 18, GALVANISED, scale=0.6)
    car.lathe([44.0, -88.0, 80.0], [0.0, -0.6, 0.8], [(-1.0, 4.4), (2.2, 4.4), (2.2, 0.0)], 10, GALVANISED, scale=0.8)
    chest = car.slab([24.0, 76.0, 66.0], [32.0, 20.0, 17.0], steel.but(foot=48.0, rust=0.7), 1.6, scale=0.9)
    del chest
    car.slab([24.0, 96.6, 70.0], [4.0, 0.8, 2.4], GALVANISED, 0.4)
    car.bar([(150.0, 28.0, 62.0), (40.0, 30.0, 58.0), (-60.0, 30.0, 58.0), (-90.0, 62.0, 60.0), (-90.0, 100.0, 60.0)], 2.8, 7, RUSTED, scale=0.4)
    car.lathe([-10.0, 30.0, 58.0], [1.0, 0.0, 0.0], [(-24.0, 3.0), (-22.0, 8.0), (22.0, 8.0), (24.0, 3.0)], 12, RUSTED, scale=0.5)
    number_plate(car, 277.4, 1.0, 49.0, words='BL 3406')
    number_plate(car, tail - 0.6, -1.0, 74.0, y=-34.0, words='BL 3406')
    car.bar([(250.0, 88.0, 128.0), (244.0, 90.0, 180.0), (236.0, 92.0, 236.0)], [0.35, 0.3, 0.2], 3, CHROME, scale=0.5)
    return car


# ---------------------------------------------------------------------------------------------------------------------
# The burnt-out saloon.

WRECK_ARCHES = ((130.0, 27.0, 35.0), (-126.0, 27.0, 35.0))


def wreck():
    """A small saloon burnt to its shell and left on its rims (placed with it): no glass, its bonnet sprung, one door hanging open."""
    car = Vehicle('wreck')

    # Modelled at the height it drove at, then let down on to the rims: its springs went soft in the fire.
    drop = 9.0

    def smoke(x, y, z):
        """Out of the windows and up the roof's edge, round the engine and the arches."""
        z = z + drop
        window = np.exp(-(((z - 90.0) / 20.0) ** 2)) * step(-150.0, -90.0, x) * step(95.0, 45.0, x)
        engine = step(60.0, 120.0, x) * np.exp(-(((z - 78.0) / 26.0) ** 2)) * 0.8
        return np.clip(0.85 * window + engine, 0, 1)
    shell = RUSTED.but(bleach=0.55, paint=0.75, was=(0.30, 0.335, 0.33), soot=smoke, foot=26.0 - drop, mud=26.0, arches=[(x, z - drop, radius) for x, z, radius in WRECK_ARCHES])
    flank, top = shell.but(hangs=True), shell.but(bleach=1.0, paint=0.35, mud=0.0, soot=None)
    bare = RUSTED.but(bleach=0.2, soot=lambda x, y, z: 0 * x + 0.62, mud=0.0)
    steel = RUSTED.but(bleach=0.45, mud=14.0, foot=26.0 - drop, soot=lambda x, y, z: 0 * x + 0.22)
    half = car.mark()
    sill, belt = 25.0, 85.0
    rows = [25.0, 30.0, 40.0, 52.0, 63.0, 66.0, 67.2, 72.0]
    width = lambda z: np.interp(z, [25.0, 30.0, 52.0, 66.0, 67.2, 85.0], [76.0, 78.5, 81.0, 81.5, 80.3, 78.0])  # noqa: E731
    across = [0.0, 0.3, 0.55, 0.62, 0.8, 0.93, 1.0]
    lean = lambda z: np.interp(z, [25.0, 45.0, 70.0, 85.0], [5.0, 0.0, 0.0, 3.0])  # noqa: E731
    front_arch, back_arch = WRECK_ARCHES
    deck_z = lambda x: belt - 7.0 * step(70.0, 212.0, x) - 3.0 * step(-110.0, -214.0, x)  # noqa: E731
    body = Hull(-214.0, 212.0, [-192.0] + arch_stations(back_arch, sill, 13) + [-60.0, -28.0, 20.0, 62.0, 74.0] + arch_stations(front_arch, sill, 13) + [184.0, 196.0], across, rows, width,
                lambda x: 1.0 - 0.05 * step(100.0, 212.0, x) - 0.04 * step(-120.0, -214.0, x), deck_z, WRECK_ARCHES, sill, lean_nose=lean, lean_tail=lean, corner=11.0, front_low=30.0, back_low=30.0)
    in_door = lambda face, p: face == 'side' and -28.0 < p[0] < 62.0 and p[2] > 30.0  # noqa: E731
    skins = body.draw(car, flank, lambda face, p: not in_door(face, p) and not (face == 'front' and 52.0 < p[2] < 66.5 and p[1] < 71.0), ends=flank)
    body.underside(car, stuff=bare, depth=30.0)
    # What shows of a panel's back through the holes.
    behind = body.points - np.array([0.0, 2.2, 0.0])
    side = np.nonzero(body.kinds == 'side')[0]
    block = behind[side[0]:side[-1] + 1]
    middles = (block[:-1, :-1] + block[1:, 1:]) / 2
    car.skin(block, bare, [0.0, -1.0, 0.0], np.array([[not in_door('side', p) for p in row] for row in middles]), scale=0.3)
    shut(skins.side, rounded([(-90.0, 31.0), (-30.0, 31.0), (-30.0, 90.0), (-84.0, 90.0), (-84.0, 66.0)], 4.0))
    skins.side.cut(line([(74.0, 28.0), (74.0, 90.0)], 0.9), 0.6, 0.5).cut(rounded_plate(-79.0, 69.0, -67.0, 74.0), 0.9, 1.0)
    skins.back.cut(rect(-72.0, 58.0, -48.0, 70.0, 1.5), 2.5, 1.0).cut(rect(48.0, 58.0, 72.0, 70.0, 1.5), 2.5, 1.0).cut(line([(-62.0, 53.0), (62.0, 53.0)], 1.0), 0.6, 0.5)
    for at in ((-60.0, 64.0), (60.0, 64.0)):
        skins.back.lay(rect(at[0] - 11.0, at[1] - 5.0, at[0] + 11.0, at[1] + 5.0, 1.2), DARK)
        skins.back.lay(rect(at[0] - 10.0, at[1] - 3.6, at[0] - 1.0, at[1] + 3.6, 2.5), steel).lay(rect(at[0] + 1.0, at[1] - 3.6, at[0] + 10.0, at[1] + 3.6, 2.5), steel)
    skins.front.cut(line([(-70.0, 46.0), (70.0, 46.0)], 1.0), 0.8, 0.6)
    # The nose: what is left behind the grille's hole, the lamps' empty bowls.
    face, deep = 212.0, 201.0
    for z, up in ((66.3, -1.0), (52.0, 1.0)):
        car.skin([[[face - 0.6, 0.0, z], [deep, 0.0, z]], [[face - 0.6, 71.0, z], [deep, 71.0, z]]], bare, [0.0, 0.0, up], scale=0.4)
    car.skin([[[deep, 0.0, 52.0], [deep, 0.0, 66.3]], [[deep, 72.0, 52.0], [deep, 72.0, 66.3]]], bare, [1.0, 0.0, 0.0], scale=0.6).ribs(rect(0.0, 0.0, 44.0, 15.0), 1.7, 0.7, 90.0)
    car.lathe([face - 1.4, 59.0, 59.2], [1.0, 0.0, 0.0], [(-6.0, 7.6), (1.0, 8.2), (1.8, 7.4), (0.4, 6.8)], 16, steel, scale=0.9)
    car.lathe([face - 1.4, 59.0, 59.2], [1.0, 0.0, 0.0], [(0.4, 6.8), (-4.0, 5.4), (-6.2, 2.6), (-6.4, 0.0)], 16, bare, crease=70.0, scale=0.9)
    car.bar([(face - 2.0, 0.0, 61.5), (face - 2.4, 30.0, 61.0), (face - 1.0, 48.0, 62.0)], 0.9, 4, steel, flat=0.6, scale=0.5)
    car.bar([(face - 2.4, 0.0, 56.0), (face - 3.4, 26.0, 55.2), (face - 1.4, 48.0, 56.4)], 0.9, 4, steel, flat=0.6, scale=0.5)
    # The boot's lid and the scuttle on the shoulder; the wings' tops beside the open bonnet.
    lid = body.deck(car, top, -214.0, -104.0, across, lambda x, share: 2.6 * (1 - share ** 2) * step(-214.0, -190.0, x))
    shut(lid, [(-66.0, -206.0), (66.0, -206.0), (66.0, -110.0), (-66.0, -110.0)], 1.1, 0.8)
    body.deck(car, top, -104.0, 74.5, [0.93, 0.97, 1.0], lambda x, share: 0.0 * share)
    body.deck(car, top, 74.0, 212.0, [0.86, 0.93, 1.0], lambda x, share: 0.0 * share)
    car.skin([[[56.0, 0.0, 87.0], [75.0, 0.0, 86.4]], [[56.0, 74.0, 85.0], [75.0, 74.0, 84.4]]], top, [0.0, 0.0, 1.0], scale=0.8)
    # The engine's bay: inner wings, bulkhead, the front rail, and the block with its cover, pulley and leads gone.
    car.skin([[[75.0, 66.0, 84.0], [75.0, 62.0, 34.0]], [[206.0, 62.0, 78.0], [206.0, 58.0, 34.0]]], bare, [0.0, -1.0, 0.0], scale=0.5)
    car.skin([[[75.0, 67.0, 84.2], [75.0, 73.0, 84.2]], [[206.0, 62.0, 78.0], [206.0, 68.0, 78.0]]], bare, [0.0, 0.0, 1.0], scale=0.4)
    car.skin([[[75.0, 0.0, 34.0], [75.0, 0.0, 86.5]], [[75.0, 67.0, 34.0], [75.0, 67.0, 84.5]]], bare, [1.0, 0.0, 0.0], scale=0.5)
    car.skin([[[75.0, 0.0, 34.0], [75.0, 64.0, 34.0]], [[206.0, 0.0, 34.0], [206.0, 60.0, 34.0]]], bare, [0.0, 0.0, 1.0], scale=0.3)
    car.slab([200.0, 34.0, 72.0], [2.6, 34.0, 5.5], steel, 0.8, scale=0.5)
    # The cabin's shell: posts and roof with nothing in them.
    cabin = Glasshouse((62.0, 8.0, 72.0, 9.0, -110.0, 9.0), (20.0, 5.0, 58.0, 8.0, -82.0, 8.0), belt - 0.5, 126.0, sides=((0.06, 0.50), (0.555, 0.88)), front=0.93, back=0.86, sill=0.06, head=0.90)
    cabin.draw(car, flank.but(bleach=0.8), top, {}, lining=bare, seal=steel, gutter=False)
    # Inside: floor, tunnel, the sills under the doors, the parcel shelf, the dash's bare frame.
    car.skin([[[-100.0, 0.0, 30.0], [-100.0, 74.0, 30.0]], [[74.0, 0.0, 30.0], [74.0, 74.0, 30.0]]], bare.but(mud=30.0, foot=20.0), [0.0, 0.0, 1.0], scale=0.45)
    car.slab([-12.0, 0.0, 35.0], [84.0, 11.0, 6.0], bare, 1.5, scale=0.4)
    car.slab([17.0, 73.0, 31.0], [45.0, 3.6, 5.0], steel, 1.0, scale=0.5)
    car.skin([[[-100.0, 0.0, 30.0], [-104.0, 0.0, 84.0]], [[-100.0, 74.0, 30.0], [-104.0, 74.0, 84.0]]], bare, [1.0, 0.0, 0.2], scale=0.35)
    car.skin([[[-104.0, 0.0, 84.0], [-104.0, 72.0, 84.0]], [[-88.0, 0.0, 83.0], [-88.0, 72.0, 83.0]]], bare, [0.0, 0.0, 1.0], scale=0.4)
    car.slab([54.0, 34.0, 76.0], [8.0, 34.0, 7.0], bare, 1.5, scale=0.5)
    # Seats burnt to their frames and springs.
    for x, low_, reach in ((0.0, 40.0, 1.0), (-72.0, 40.0, 1.35)):
        y0, y1 = (16.0, 60.0) if reach == 1.0 else (2.0, 62.0)
        car.bar([(x + 20.0, y0, low_), (x + 20.0, y1, low_), (x - 18.0, y1, low_ - 2.0), (x - 18.0, y0, low_ - 2.0)], 1.3, 5, steel, closed=True, scale=0.5)
        car.bar([(x - 18.0, y0, low_), (x - 30.0, y0 + 1.0, low_ + 40.0), (x - 32.0, y0 + 5.0, low_ + 45.0), (x - 32.0, y1 - 5.0, low_ + 45.0), (x - 30.0, y1 - 1.0, low_ + 40.0), (x - 18.0, y1, low_)], 1.3, 5, steel, up=(1, 0, 0), scale=0.5)
        for share in (0.2, 0.4, 0.6, 0.8):
            y = y0 + (y1 - y0) * share
            car.bar([(x + 20.0, y, low_), (x + 4.0, y + 1.5, low_ + 2.5), (x - 10.0, y - 1.0, low_ - 1.0), (x - 18.0, y, low_), (x - 24.0, y + 1.5, low_ + 22.0), (x - 32.0, y, low_ + 45.0)], 0.7, 3, steel, up=(0, 1, 0), scale=0.4)
    # Underneath and behind.
    car.slab([0.0, 44.0, 27.0], [196.0, 4.0, 3.0], bare, scale=0.3, faces='lru')
    for x in (130.0, -126.0):
        car.bar([(x, 0.0, 21.0 + drop), (x, 66.0, 21.0 + drop)], 3.4, 6, bare, scale=0.35)
    bumper(car, [(-223.0, 0.0), (-223.0, 50.0), (-221.5, 68.0), (-215.0, 78.0), (-200.0, 80.0)], 36.0, 47.0, steel)
    for x in (208.0, -212.0):
        car.slab([x, 34.0, 40.0], [10.0, 3.0, 3.4], bare, scale=0.4, faces='lrtu')
    ends = car.mark()
    bumper(car, [(222.0, 0.0), (222.0, 46.0), (220.0, 64.0), (213.0, 74.0), (196.0, 77.0)], 33.0, 44.0, steel)
    front_bar = car.mark()
    # The bonnet thrown open by its hinge springs, its front half sagging since the fire: its skin, its back with the frame
    # pressed into it, its turned-down rim.
    way, shares = np.array([0.0, 14.0, 30.0, 46.0, 58.0, 66.0, 76.0, 92.0, 110.0, 126.0]), np.array([0.0, 0.2, 0.45, 0.7, 0.9, 1.0])
    lean = np.radians(np.interp(way, [0.0, 46.0, 66.0, 76.0, 126.0], [61.0, 63.0, 52.0, 41.0, 33.0]))
    gone = np.diff(way)
    x = 77.0 + np.r_[0, np.cumsum(gone * np.cos((lean[1:] + lean[:-1]) / 2))]
    z = 87.0 + np.r_[0, np.cumsum(gone * np.sin((lean[1:] + lean[:-1]) / 2))]
    inside = np.stack([np.sin(lean), 0 * lean, -np.cos(lean)], -1)[:, None]
    # Crowned across, dented where it folded.
    crown = 2.6 * (1 - shares ** 2) - 3.2 * np.exp(-((way[:, None] - 66.0) / 13.0) ** 2) * (1.1 - shares)
    plain = np.stack(np.broadcast_arrays(x[:, None], (68.0 - 3.0 * way[:, None] / 126.0) * shares, z[:, None]), -1)
    raised = plain - inside * crown[..., None]
    flat = np.stack(np.broadcast_arrays(raised[..., 1], way[:, None]), -1)
    skin_, frame = car.across((0.0, -0.5), (69.0, 126.5), top, 0.9), car.across((0.0, -0.5), (69.0, 126.5), bare.but(bleach=0.4, soot=lambda x, y, z: 0 * x + 0.45), 0.8)
    car.panel(raised, flat, skin_, [-0.7, 0.0, 0.7])
    car.panel(raised + inside * 1.6, flat, frame, [0.7, 0.0, -0.7])
    skin_.lift(poly([(-26.0, 6.0), (26.0, 6.0), (33.0, 118.0), (-33.0, 118.0)]), 1.0, 2.5)
    # The frame: a border, a cross and a ring for the catch, holes punched through its legs.
    frame.cut(rect(-60.0, 8.0, 60.0, 117.0, 5.0), 2.2, 1.4)
    for sign in (-1.0, 1.0):
        frame.lift(line([(-56.0 * sign, 12.0), (56.0 * sign, 113.0)], 9.0), 2.0, 1.4)
        for share in (0.14, 0.3, 0.7, 0.86):
            spot = disc(sign * (112.0 * share - 56.0), 12.0 + 101.0 * share, 2.6)
            frame.cut(spot, 1.6, 0.6).lay(spot, DARK)
    edge = np.concatenate([raised[:, -1], raised[-1, ::-1][1:]])
    turned_in = np.concatenate([np.broadcast_to(inside[:, 0], (len(way), 3)), np.broadcast_to(inside[-1, 0], (len(shares) - 1, 3))])
    car.skin(np.stack([edge, edge + turned_in * 3.4, edge + turned_in * 3.4 - [0.8, 1.2, 0.0]], 1), steel, [0.5, 0.8, 0.2], scale=0.6)
    # Its hinge's arm.
    car.bar([(76.0, 52.0, 80.0), (80.0, 52.0, 90.0), (86.0, 52.0, 104.0)], 1.2, 4, steel, flat=0.5, scale=0.5)
    # One leaf of the door, closed; the right one is swung out below.
    door = car.mark()
    spots = [i for i in side if -28.1 <= body.points[i, 0, 0] <= 62.1]
    leaf = body.points[spots][:, 1:]
    flat = leaf[..., [0, 2]]
    outer = car.chart(flat.reshape(-1, 2).min(0) - 0.5, flat.reshape(-1, 2).max(0) + 0.5, flank)
    outer.cut(rounded_plate(-22.0, 69.0, -10.0, 74.0), 0.9, 1.0).lift(rounded_plate(-21.0, 70.4, -11.0, 72.6), 0.8, 0.5)
    car.panel(leaf, flat, outer, [0.0, 1.0, 0.1])
    inner = leaf - [0.0, 5.5, 0.0]
    lining = car.chart(flat.reshape(-1, 2).min(0) - 0.5, flat.reshape(-1, 2).max(0) + 0.5, bare, 0.7)
    car.panel(inner, flat, lining, [0.0, -1.0, 0.0])
    lining.cut(rect(-16.0, 36.0, 14.0, 58.0, 5.0), 2.5, 1.0).cut(rect(22.0, 36.0, 52.0, 58.0, 5.0), 2.5, 1.0).lay(rect(-14.5, 37.5, 12.5, 56.5, 4.0), DARK).lay(rect(23.5, 37.5, 50.5, 56.5, 4.0), DARK)
    around = np.concatenate([leaf[:, 0], leaf[-1, 1:], leaf[::-1, -1][1:], leaf[0, ::-1][1:]])
    middle = around.mean(0)
    rim = np.stack([around, around - [0.0, 5.5, 0.0]], 1)
    car.skin(rim, steel, ((rim[:-1, :1] + rim[1:, :1]) / 2 - middle) * [1, 0, 1], scale=0.5)
    until = car.mark()
    car.reflect(half)
    # The right door hangs from its front edge, dropped on its hinge.
    swing = spun(tilt('z', -52.0) @ tilt('x', 3.0), [61.0, 78.0, 56.0])
    for part in car.parts[door:until]:
        part.points = swing(part.points.reshape(-1, 3)).reshape(-1, 3, 3) + [0.0, 0.0, -2.0]
    # The front bumper has come off its left iron.
    for first, last in ((ends, front_bar), (until + ends - half, until + front_bar - half)):
        for part in car.parts[first:last]:
            part.points = spun(tilt('x', 7.0), [215.0, 70.0, 40.0])(part.points.reshape(-1, 3)).reshape(-1, 3, 3)

    # The engine, the wheel's rim and column, a spring fallen through, the fuel tank's straps.
    car.slab([138.0, 4.0, 56.0], [30.0, 14.0, 15.0], bare, 2.0, scale=0.7)
    car.slab([138.0, 4.0, 74.0], [27.0, 7.5, 4.0], steel, 1.5, scale=0.7)
    for x in np.linspace(118.0, 158.0, 4):
        car.bar([(x, 18.0, 64.0), (x, 27.0, 63.0), (x + 2.0, 30.0, 52.0)], 2.2, 6, steel, scale=0.5)
        car.lathe([x, 4.0, 77.5], [0.0, 0.0, 1.0], [(0.0, 1.8), (3.0, 1.6), (3.4, 0.0)], 6, bare, scale=0.6)
    car.lathe([170.0, 4.0, 50.0], [1.0, 0.0, 0.0], [(-3.0, 8.0), (-1.0, 6.6), (1.0, 6.6), (3.0, 8.0), (3.0, 0.0)], 12, steel, scale=0.6)
    car.lathe([170.0, 4.0, 66.0], [1.0, 0.0, 0.0], [(-1.0, 5.0), (1.0, 5.0), (1.0, 0.0)], 10, steel, scale=0.6)
    car.lathe([128.0, -8.0, 74.0], [0.0, 0.0, 1.0], [(0.0, 9.5), (6.0, 10.0), (7.0, 9.0), (7.0, 0.0)], 14, steel, scale=0.7)
    car.slab([96.0, -40.0, 62.0], [9.0, 12.0, 8.0], bare, 1.0, scale=0.6)
    steering(car, [32.0, -36.0, 84.0], -30.0, 18.0, 26.0, steel)
    bend(car)
    car.warp(0, lambda p: p - [0.0, 0.0, drop])
    return car


def bend(car):
    """Heat and rough handling: every panel wanders a little, the roof sags, the left front corner is pushed in."""
    def move(p):
        drift = np.stack([noise(p, 62.0, 71.0 + axis, 2) - 0.5 for axis in range(3)], -1) * [2.0, 3.4, 3.0]
        rise = step(26.0, 60.0, p[:, 2])
        out = p + drift * rise[:, None]
        roof = step(112.0, 126.0, p[:, 2]) * np.exp(-((p[:, 0] + 30.0) / 34.0) ** 2 - ((p[:, 1] - 8.0) / 36.0) ** 2)
        out[:, 2] -= 7.0 * roof
        crushed = step(150.0, 224.0, p[:, 0]) * step(-10.0, -78.0, p[:, 1])
        out[:, 0] -= 13.0 * crushed
        out[:, 2] += 2.5 * crushed * rise
        # The bonnet hangs from one good hinge.
        aloft = step(92.0, 185.0, p[:, 2]) * (p[:, 0] > 70.0)
        out[:, 0] += 9.0 * aloft * p[:, 1] / 68.0
        out[:, 2] -= 7.0 * aloft * p[:, 1] / 68.0
        return out
    car.warp(0, move)


MODELS = {'pickup': pickup, 'tractor': tractor, 'lorry': lorry, 'wreck': wreck}


def paint_glass(folder):
    """The panes' dust: its colour, and in alpha how thick it lies: thickest along the foot and in the corners, wiped off the screen in fans."""
    size = 512
    v, u = np.mgrid[0:size // 2, 0:size // 2] / (size / 2 - 1.0)
    out = np.zeros((size, size, 4))
    for index, (left, top) in enumerate(((0, 0), (256, 0), (0, 256), (256, 256))):
        n, m = clouds(256, 256, 40, 81 + index), clouds(256, 256, 8, 91 + index, 3)
        dust = 0.05 + 0.42 * step(0.62, 1.05, v) * (0.4 + 0.8 * n) + 0.22 * step(0.82, 1.0, u) * n + 0.12 * step(0.45, 0.85, n) + 0.05 * m
        # Rain has run through it.
        dust *= 0.80 + 0.40 * clouds(256, 256, 5, 71 + index, 2).mean(0)[None]
        if index == 0:
            # Each blade's fan about its foot; the half pane's u runs from the middle out.
            reach = np.hypot((u - 0.2) * 1.5, 1.05 - v)
            wiped = step(0.98, 0.93, reach) * step(0.2, 0.26, reach)
            dust = (dust + 0.10) * (1 - 0.80 * wiped)
        out[top:top + 256, left:left + 256] = np.dstack([0.52 + 0.05 * n, 0.475 + 0.05 * n, 0.39 + 0.05 * n, np.clip(dust, 0.02, 0.7)])
    os.makedirs(os.path.join(folder, 'textures'), exist_ok=True)
    Image.fromarray((out * 255).astype(np.uint8)).save(os.path.join(folder, 'textures', 'glass.png'))


def build(name, size=SHEET, directions=32):
    model = MODELS[name]()
    print(name, model.triangles(), 'triangles,', sum(len(p.points) for p in model.parts if p.glass), 'of them glass')
    sheet = VehicleSheet(name, [model], size, 12.0)
    print(name, '%.2f pixels a centimetre at %d' % (sheet.density, size))
    return sheet.bake(directions)


if __name__ == '__main__':
    paint_glass(os.path.join(OUT, 'glass'))
    for wanted in sys.argv[1:] or list(MODELS):
        made = build(wanted)
        folder = os.path.join(OUT, wanted)
        made.save_maps(folder, wanted)
        write_gltf(wanted, {wanted: made.meshes[wanted]}, folder)
