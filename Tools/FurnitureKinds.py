"""More kinds of what every home has, so that no two rooms repeat one another: what the firewood is kept in, the coats by the
door, the lamp from the ceiling and the luggage. BuildFurniture.py lays them on its `home` sheet with the rest.

Centimetres, each standing on (or hung from) its origin with its front to -Y, like the pieces they take turns with:
LogBox and CoalScuttle with LogBasket, CoatRailB and CoatRailC with CoatRail, HomeLampB and HomeLampC with HomeLamp, Trunk
and Hamper with Suitcases.
"""
import math
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import BuildFurniture as craft  # noqa: E402
from BuildFurniture import Piece, noise, relief, surface, tube, volume  # noqa: E402

#: Its own picks, so that a change here moves nothing on the pieces made before.
RNG = np.random.default_rng(207)


# ---------------------------------------------------------------------------------------------------------------------
# Surfaces.

def copper(size):
    """Beaten sheet, browned by hands and smoke, bright where it is rubbed, green in its hollows."""
    y, x = np.mgrid[0:size, 0:size] / size * 17
    row = np.floor(y)
    dimple = np.clip(1 - np.hypot((x + 0.5 * (row % 2)) % 1 - 0.5, y % 1 - 0.5) * 1.9, 0, 1) ** 0.7
    broad, small = noise(size, 3, 5, 0.6), noise(size, 14, 4)
    tone = (0.66 + 0.46 * broad + 0.05 * dimple)[..., None]
    color = np.array([0.43, 0.245, 0.165]) * tone
    color = color + (np.array([0.19, 0.12, 0.09]) - color) * np.clip((broad - 0.48) / 0.2, 0, 1)[..., None] * 0.6
    green = np.clip((small * 0.6 + broad * 0.5 - 0.66) / 0.08, 0, 1)[..., None] * 0.5
    return color * (1 - green) + np.array([0.27, 0.36, 0.30]) * green, 0.34 + 0.22 * broad + 0.3 * green[..., 0], relief(dimple * 0.28 + small * 0.1, 1.0)


def oilskin(size):
    """Waxed cotton: dark, a little shiny, cracked pale along the creases it was folded on."""
    broad = noise(size, 3, 5, 0.6)
    crease = np.zeros((size, size))
    for period, share in ((3, 1.0), (6, 0.6)):
        field = noise(size, period, 3, 0.5, (1.0, 0.55))
        crease = np.maximum(crease, np.clip(1 - np.abs(field - 0.5) / 0.035, 0, 1) * share)
    color = np.array([0.175, 0.205, 0.145]) * (0.72 + 0.6 * broad)[..., None]
    color = color + (np.array([0.33, 0.335, 0.25]) - color) * (crease * (0.25 + 0.5 * noise(size, 9, 3)))[..., None]
    return color, 0.44 + 0.2 * broad, relief(crease * 0.5 + broad * 0.8, 1.6)


def tweed(size):
    """Brown wool under a windowpane check. Its flecks stay faint: a jacket has one tile, and strong ones as wide as a thumb read as camouflage."""
    y, x = np.mgrid[0:size, 0:size] / size
    fleck = noise(size, 128, 1) - 0.5
    color = np.array([0.285, 0.232, 0.172]) * (1 + 0.16 * fleck + 0.14 * (noise(size, 4, 3, 0.5) - 0.5))[..., None]
    for at in (x, y):
        line = np.clip(1.6 - np.abs((at * 5) % 1 - 0.5) / 0.028, 0, 1)[..., None]
        color = color * (1 - 0.42 * line) + np.array([0.31, 0.15, 0.085]) * 0.42 * line
    return color, 0.95, relief(fleck * 0.35, 1.0)


def bark(size):
    """Birch and oak logs' bark, from the scan, dusty."""
    color = craft.acg('Bark014', 'Color', size)
    return craft.grade(color, (1.04, 0.98, 0.9), 0.4, 0.72), 0.92, craft.acg('Bark014', 'NormalDX', size)


def sawn_end(size):
    """A log's sawn end: rings round a heart a little off its middle, checks run out from it, the saw's marks across."""
    y, x = np.mgrid[0:size, 0:size] / size - 0.5
    u, v = x - 0.05, y + 0.03
    reach, turn = np.hypot(u, v), np.arctan2(v, u)
    wobble = noise(size, 3, 4)
    ring = 0.5 + 0.5 * np.sin((reach * (1 + 0.16 * (wobble - 0.5))) * 2 * math.pi * 21)
    color = np.array([0.60, 0.455, 0.29]) * (0.78 + 0.20 * ring + 0.22 * (wobble - 0.5))[..., None]
    color = color * (1 - 0.25 * np.clip(1 - reach / 0.16, 0, 1))[..., None]
    check = np.zeros((size, size))
    for angle, long in ((0.4, 0.42), (2.3, 0.33), (3.9, 0.45), (5.3, 0.25)):
        away = np.abs(np.angle(np.exp(1j * (turn - angle - 0.25 * (wobble - 0.5))))) * reach
        check = np.maximum(check, np.clip(1 - away / 0.011, 0, 1) * np.clip((long - reach) / 0.08, 0, 1))
    rim = np.clip((reach - 0.455) / 0.02, 0, 1)[..., None]
    color = color * (1 - 0.72 * check[..., None])
    saw = noise(size, 30, 2, 0.5, (0.1, 1.0))
    return color * (0.93 + 0.14 * saw[..., None]) * (1 - rim) + np.array([0.20, 0.155, 0.115]) * rim, 0.88, relief(-check + 0.2 * ring + 0.2 * saw, 1.2)


def opal(size):
    """Milk glass, clouded like marble, its dust and a few flies lying where the bowl is deepest (the tile's foot)."""
    y, _ = np.mgrid[0:size, 0:size] / size
    vein = np.clip(1 - np.abs(noise(size, 3, 5, 0.6) - 0.5) / 0.07, 0, 1)
    color = np.array([0.83, 0.79, 0.68]) * (0.93 + 0.1 * noise(size, 4, 4)[..., None]) - np.array([0.06, 0.09, 0.13]) * vein[..., None] * 0.55
    dust = np.clip((y - 0.72) / 0.28, 0, 1) * (0.4 + 0.7 * noise(size, 9, 4))
    return color * (1 - 0.24 * dust[..., None]), 0.2 + 0.3 * dust, np.zeros((size, size, 3)) + [0.5, 0.5, 1.0]


def canvas(size):
    """A trunk's painted canvas: blue-green rubbed through to the buff weave, scraped by a hundred luggage vans."""
    broad, small = noise(size, 4, 6, 0.65), noise(size, 20, 4)
    scrape = np.clip((noise(size, 5, 5, 0.55, (0.5, 3.0)) - 0.70) / 0.05, 0, 1)
    worn = np.clip((broad * 0.7 + small * 0.4 - 0.70) / 0.05, 0, 1)
    color = np.array([0.165, 0.205, 0.20]) * (0.75 + 0.5 * broad)[..., None]
    # Broad patches rubbed bare looked like camouflage from across a room: they only fade, the scrapes alone show the weave.
    lost = np.clip(worn * 0.16 + scrape * 0.45, 0, 1)[..., None]
    color = color * (1 - lost) + np.array([0.43, 0.365, 0.265]) * (0.75 + 0.5 * small)[..., None] * lost
    return color, 0.62 + 0.28 * lost[..., 0], relief(craft.weave(size, 40) * 0.5 - lost[..., 0] * 0.5, 1.0)


def lay_surfaces(sheet):
    sheet.place('copper', 128, *copper(256))
    sheet.place('tweed', 128, *tweed(256))
    sheet.place('canvas', 128, *canvas(256))
    # Four more on one square, each a tile by its own name (the sheet's last large one).
    size, each = 256, 128
    inner = size - 2 * craft.PAD
    color, rough, normal = np.zeros((size, size, 3)), np.zeros((size, size)), np.zeros((size, size, 3))
    names = ('oilskin', 'bark', 'sawn', 'opal')
    for k, make in enumerate((oilskin, bark, sawn_end, opal)):
        y, x = k // 2 * each, k % 2 * each
        part = make(256 if make is not bark else 128)
        for into, values in ((color, part[0]), (normal, part[2])):
            into[y:y + each, x:x + each] = craft.resized(np.asarray(values, float), each)
        rough[y:y + each, x:x + each] = craft.resized(np.broadcast_to(part[1], part[0].shape[:2])[..., None].astype(float), each)[..., 0]
    sheet.place('kinds', size, color, rough, normal)
    x, y, _ = sheet.tiles['kinds']
    for k, name in enumerate(names):
        sheet.tiles[name] = (x + craft.PAD + k % 2 * inner // 2, y + craft.PAD + k // 2 * inner // 2, inner // 2)


# ---------------------------------------------------------------------------------------------------------------------
# What the firewood is kept in.

def log(k, middle, length, radius, yaw=0.0, roll=0.0, pitch=0.0, split=360.0):
    """A length of a trunk along X, whole or split to a wedge of `split` degrees: bark round it, sawn ends, pale split faces."""
    whole = split >= 360.0
    count = 9 if whole else max(3, int(split / 38)) + 1
    turn = np.radians(np.linspace(0, split, count) + roll)
    rough = radius * RNG.uniform(0.92, 1.06, count)
    if whole:
        rough[-1] = rough[0]
    a, b, c, s = math.radians(yaw), math.radians(pitch), math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    along = np.array([c * math.cos(b), s * math.cos(b), math.sin(b)])
    side = np.array([-math.sin(a), math.cos(a), 0.0])
    up = np.cross(along, side)
    round_ = np.cos(turn)[:, None] * side + np.sin(turn)[:, None] * up
    # A wedge is laid by its middle, not by the heart it was split from.
    heart = np.asarray(middle, float) - (0 if whole else round_[count // 2] * radius * 0.5)
    ends = [heart + along * length * share for share in (-0.5, 0.5)]
    skin = np.stack([end + round_ * rough[:, None] for end in ends])
    u, v = np.meshgrid(np.linspace(0.05, 0.05 + 0.9 * min(1.0, split / 360.0 * radius / 6.0), count), (0.04, 0.96))
    surface(k, skin, 'bark', np.stack([round_, round_]), np.stack([u, v], -1), around=whole)
    share = 0.47 * np.stack([np.cos(turn), np.sin(turn)], -1) + 0.5
    for end, way, row in ((ends[0], -along, skin[0]), (ends[1], along, skin[1])):
        t, tc = k.sheet.uv('sawn', share), k.sheet.uv('sawn', np.array([0.5, 0.5]))
        for i in range(count - 1):
            corners = [end, row[i], row[i + 1]] if np.cross(row[i] - end, row[i + 1] - end) @ way > 0 else [end, row[i + 1], row[i]]
            places = [tc, t[i], t[i + 1]] if corners[1] is row[i] else [tc, t[i + 1], t[i]]
            k.add([corners], np.broadcast_to(way, (1, 3, 3)), [places])
    if not whole:
        start = RNG.uniform(0, 0.6)
        for i, away in ((0, -1), (count - 1, 1)):
            out = np.cross(along, round_[i]) * away
            k.quad(ends[0], ends[1], skin[1, i], skin[0, i], 'pine', ((0.05, start), (0.4, start), (0.4, start + 0.08), (0.05, start + 0.08)), out)
    return k


def stick(k, a, b, thick, tile='pine'):
    """A split stick from a to b, its grain along it."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    along = (b - a) / np.linalg.norm(b - a)
    side = np.cross(along, [0.6, 0.8, 0.0])
    side /= np.linalg.norm(side)
    other = np.cross(along, side)
    ring = [side * thick, other * thick * 1.3, -side * thick * 0.8, -other * thick]
    start = RNG.uniform(0, 0.55, 2)
    for i in range(4):
        p, q = ring[i], ring[(i + 1) % 4]
        k.quad(a + p, b + p, b + q, a + q, tile, start + np.array([(0, 0), (0.35, 0), (0.35, 0.03), (0, 0.03)]) + [0, 0.05 * i], p + q)
    k.quad(b + ring[0], b + ring[1], b + ring[2], b + ring[3], tile, start + np.array([(0, 0), (0.02, 0), (0.02, 0.02), (0, 0.02)]), along)


def log_box(sheet):
    """A box knocked together from boards on four posts, an iron strap on its corners, split logs and kindling in it."""
    k = Piece(sheet)
    wide, deep = 54.0, 36.0
    for y in (-1, 1):
        for level, (z, tall) in enumerate(((7.6, 12.6), (20.9, 12.8))):
            k.box((RNG.uniform(-0.6, 0.6), y * (deep / 2 - 1.0), z), (wide, 2.0, tall), 'oak', 120, 0.45, along=0)
    for x in (-1, 1):
        for z, tall in ((7.6, 12.6), (20.9, 12.8)):
            k.box((x * (wide / 2 - 2.4), 0, z), (2.0, deep - 4, tall), 'oak', 120, 0.3, along=1)
        k.box((x * (wide / 2 - 0.4), 0, 24.6), (2.2, 19, 4.6), 'pine', 120, 0.5, along=1)
        for y in (-1, 1):
            k.box((x * (wide / 2 - 5.2), y * (deep / 2 - 3.6), 14.6), (3.4, 3.4, 29.2), 'pine', 120, 0, along=2)
            k.box((x * (wide / 2 - 4.2), y * (deep / 2 + 0.1), 14.4), (3.0, 0.5, 22), 'dark', 60, 0)
    k.box((0, 0, 1.6), (wide - 4, deep - 4, 1.2), 'dark', 60, 0)
    # The low rows fill it; the top one is seen.
    for y, z, radius, roll, split, yaw in ((-10.4, 19.0, 6.0, 40, 180, 1.5), (-0.6, 18.4, 6.2, 0, 360, -2.0), (10.2, 19.2, 6.0, 10, 180, 2.0),
                                           (-6.6, 26.2, 6.6, 200, 140, -4.0), (4.6, 27.0, 5.4, 0, 360, 3.0), (12.2, 27.6, 6.6, 215, 120, -6.0), (-1.2, 33.4, 6.8, 185, 130, 9.0)):
        log(k, (RNG.uniform(-1.5, 1.5), y, z), 43 + RNG.uniform(-3, 3), radius, yaw, roll, 0.0, split)
    for i in range(7):
        stick(k, (-20 + i * 1.5, -13.2 + (i % 3) * 1.8, 14), (-23.5 + i * 2.4, -14.6 + (i % 3) * 3.4, 37 + (i % 4) * 2.2), 0.95)
    return k


def lump(k, middle, size, tile):
    """A broken lump: twenty faces, each flat."""
    gold = (1 + 5 ** 0.5) / 2
    corners = np.array([(-1, gold, 0), (1, gold, 0), (-1, -gold, 0), (1, -gold, 0), (0, -1, gold), (0, 1, gold), (0, -1, -gold), (0, 1, -gold), (gold, 0, -1), (gold, 0, 1), (-gold, 0, -1), (-gold, 0, 1)])
    faces = np.array([(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)])
    corners = corners / np.linalg.norm(corners[0]) * RNG.uniform(0.72, 1.12, (12, 1)) * size * RNG.uniform(0.75, 1.15, 3)
    turn, _ = np.linalg.qr(RNG.normal(size=(3, 3)))
    points = (corners @ turn.T + np.asarray(middle, float))[faces]
    normal = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
    normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-9)
    inward = (normal * (points.mean(1) - np.asarray(middle, float))).sum(1) < 0
    normal[inward] *= -1
    places = k.sheet.uv(tile, RNG.uniform(0.05, 0.75, (len(faces), 1, 2)) + np.array([(0, 0), (0.2, 0), (0, 0.2)]))
    k.add(points, normal[:, None].repeat(3, 1), places)


def scuttle(sheet):
    """A helmet scuttle of beaten copper on a foot ring, its lip drawn out to the front, coal in it and the shovel stuck in the coal."""
    k = Piece(sheet)
    turn = np.linspace(0, 2 * math.pi, 21)
    ahead = np.clip(-np.sin(turn), 0, 1)
    behind = np.clip(np.sin(turn), 0, 1)
    out = np.stack([np.cos(turn), np.sin(turn), np.zeros_like(turn)], -1)

    def ring(share, inset=0.0):
        # Round at the foot; toward the rim its front leans out into a lip and its back stands up.
        reach = 9.2 + 7.0 * math.sin(share * 1.45) - inset
        lip = share ** 2.2
        x = np.cos(turn) * reach * (1 + 0.06 * share)
        y = np.sin(turn) * reach - ahead ** 1.6 * 10.5 * lip + 1.0
        z = 4.2 + share * 19.5 + lip * (6.5 * ahead ** 2 + 3.5 * behind ** 2) - 2.0 * lip * np.abs(np.cos(turn)) ** 3
        return np.stack([x, y, z + inset * 0.4], -1)
    outer = np.stack([ring(s) for s in (0.0, 0.22, 0.48, 0.74, 1.0)])
    u, v = np.meshgrid(np.linspace(0, 1, 21), np.linspace(1, 0, 5))
    surface(k, outer, 'copper', np.stack([out] * 5) + [0, 0, -0.25], np.stack([u, v], -1))
    surface(k, np.stack([ring(s, 0.7) for s in (1.0, 0.72, 0.45)]), 'copper', -np.stack([out] * 3), np.stack([u[:3], v[:3] * 0.5], -1))
    tube(k, ring(1.0, 0.2), np.full(21, 0.75), 'gilt', 5, uv=(0.3, 1.0))
    k.turned((0, 1.0, 0), [(11.6, 0), (11.8, 1.0), (9.0, 2.6), (8.8, 4.6)], 'copper', 16, 60, cap=False)
    # The bail from ear to ear, leaning back, a turned grip on it; a second grip behind for tipping it.
    arc = np.linspace(0.0, math.pi, 11)
    tube(k, np.stack([np.cos(arc) * 16.8, 1.0 + np.sin(arc) * 5.5, 20.5 + np.sin(arc) * 19.5], -1), np.full(11, 0.62), 'gilt', 5, uv=(0.3, 1.0))
    k.rod((-5, 6.4, 40.0), (5, 6.4, 40.0), 1.35, 'walnut', 7)
    for x in (-1, 1):
        k.turned((x * 16.0, 1.0, 20.5), [(1.9, 0), (1.7, 1.2), (0.4, 1.7)], 'gilt', 8, axis=(x, 0, 0), cap=False)
    tube(k, [(0, 15.6, 21), (0, 20.2, 20.4), (0, 21.6, 16.6), (0, 19.0, 12.6), (0, 15.0, 11.6)], [0.7, 0.8, 0.85, 0.8, 0.7], 'gilt', 5, uv=(0.3, 1.0))
    for x, y, z, size in ((-7, 5, 20, 5.0), (3, 7, 20.5, 5.4), (9, 1, 20, 4.4), (-2, -2, 21, 5.2), (-10, -3, 19.6, 4.2), (5, -7, 21, 4.8), (-5, -10, 21.6, 4.4), (2, 1, 24.5, 4.2), (1, -15, 24.2, 3.4)):
        lump(k, (x, y, z), size, 'coal')
    # The shovel: a dished blade in the coal, its rod up over the back.
    tube(k, [(6, -2, 24), (7.4, 6, 30), (9.0, 14, 36.5), (9.8, 18, 39.8)], [0.6, 0.55, 0.55, 0.6], 'iron', 5, uv=(0.3, 1.0))
    tube(k, [(9.8, 18, 39.8), (10.6, 22.4, 43.4)], [1.3, 1.1], 'walnut', 6, uv=(0.3, 0.5))
    k.quad((1.6, -3.6, 23.6), (9.4, -4.8, 24.4), (7.6, -11.6, 20.6), (0.4, -10.4, 20.0), 'iron', out=(0, 0.3, 1))
    return k


# ---------------------------------------------------------------------------------------------------------------------
# The coats by the door.

HANG = ((0, 0.2, 0.34), (0.035, 0.42, 0.7), (0.1, 0.86, 0.92), (0.17, 0.98, 1.0), (0.4, 0.9, 1.0), (0.62, 0.93, 1.06), (0.84, 1.02, 1.14), (1, 1.06, 1.16), (0.985, 0.6, 0.6))


def sleeve(k, x, side, wide, drop, reach, tile, swing=0.0, thick=1.0):
    """An arm hung empty from its shoulder, bent a little at the elbow; its cuff open."""
    edge = x + side * wide * 0.46
    # Its head lies in the coat's own shoulder line; standing over it, the arm looks put on beside the coat.
    path = [(edge - side * 6.5, -6.4, 0.6 - drop * 0.1), (edge - side * 0.4, -6.9, -0.6 - drop * 0.15), (edge + side * (3.6 + swing * 0.5), -7.2, -2 - drop * 0.24), (edge + side * (4.6 + swing), -7.6, 4 - reach * 0.55), (edge + side * (4.2 + swing * 1.4), -9.4, 4 - reach * 0.8), (edge + side * (2.6 + swing), -12, 4 - reach), (edge + side * (2.4 + swing), -11.6, 6 - reach)]
    tube(k, path, [r * thick for r in (2.2, 4.6, 5.3, 5.2, 4.9, 4.8, 3.4)], tile, 9, 0.86, (0.4, 0.8))


def lapels(k, x, deep, tile, long, broad):
    for side in (-1, 1):
        tube(k, [(x + side * 1.4, -deep * 0.2, 4.4), (x + side * 7.4, -deep * 0.52, 2.2), (x + side * 5.4 * broad, -deep * 0.86, -long * 0.35), (x + side * 1.6, -deep * 1.02, -long)], [1.8, 2.6 * broad, 2.5 * broad, 0.7], tile, 7, uv=(0.7, 0.9))


def coat_rail_oilskin(sheet):
    """Turned pegs on a painted board: a long waxed coat with its cape, a yellow sou'wester and a leather satchel by its strap."""
    k = Piece(sheet)
    k.box((0, -1, 0), (90, 2, 9), 'sage', 120, 0.5)
    for x in (-36, -13, 13, 36):
        k.turned((x, -1.6, 0.6), [(1.5, 0), (1.0, 1.2), (0.9, 6.0), (1.6, 7.4), (1.5, 8.6), (0.3, 9.2)], 'oak', 7, 40, axis=(0, -1, 0.16), cap=False)
    x, wide, drop, deep = -13, 47, 118, 16
    k.join(volume(sheet, x, 4, wide, drop, deep, 'oilskin', HANG, 1.3, 0.12))
    for side in (-1, 1):
        sleeve(k, x, side, wide, drop, 64, 'oilskin', 1.0, 1.06)
    # The cape over its shoulders, loose of the coat, and a cord collar.
    k.join(volume(sheet, x, 4.6, wide * 1.06, 37, deep * 1.16, 'oilskin', ((0.02, 0.24, 0.4), (0.12, 0.46, 0.74), (0.34, 0.92, 0.98), (0.62, 1.04, 1.08), (1, 1.1, 1.16), (0.97, 0.9, 0.9)), 0.4, 0.05))
    lapels(k, x, deep * 1.16, 'wool', 15, 1.45)
    k.box((x + 1.4, -deep - 1.1, 2 - drop * 0.62), (3.6, 0.9, drop * 0.6), 'oilskin', 90, 0.3)
    for i in range(4):
        k.box((x + 1.4, -deep - 1.8, -drop * (0.38 + 0.15 * i)), (3.4, 0.7, 1.7), 'gilt', 30, 0)
    # The hat hangs by its cord: crown to the room, its long brim behind and down.
    hat = [(12.8, -1.2), (12.2, 0.4), (8.6, 1.2), (8.2, 4.6), (6.6, 8.2), (3.4, 10.4), (0.4, 10.9)]
    brim = Piece(sheet).turned((13, -6.6, -9.0), hat, 'mustard', 15, 40, axis=(0.08, -0.9, 0.42), cap=False)
    for points in brim.p:
        low = np.clip((-11.0 - points[..., 2]) / 8.0, 0, 1)
        points[..., 2] -= 7.5 * low ** 1.5
        points[..., 1] += 1.6 * low
    k.join(brim)
    tube(k, [(9.6, -7, -1.4), (12.2, -8.4, 1.8), (13.6, -9, 2.0), (16.4, -7, -1.4)], [0.35] * 4, 'coal', 4, uv=(0.2, 0.4))
    # The satchel: its flap over the front, two buckled straps, hung from the end peg.
    k.box((35, -5.2, -49), (27, 7.4, 21), 'leather', 60, 1.6)
    k.box((35, -9.2, -45.6), (27.6, 0.9, 14.6), 'leather', 60, 0.35)
    for side in (-1, 1):
        k.box((35 + side * 7.6, -9.9, -49), (2.2, 0.6, 17), 'coal', 40, 0)
        k.box((35 + side * 7.6, -10.3, -52.6), (3.2, 0.5, 2.6), 'gilt', 30, 0)
        tube(k, [(35 + side * 12.6, -5, -41), (35 + side * 8.6, -6.4, -20), (36 + side * 1.4, -8.4, 0.6), (36, -8.6, 2.6)], [0.9, 0.9, 0.9, 0.8], 'leather', 4, 1.6, (0.3, 1.0))
    return k


def coat_rail_wool(sheet):
    """A walnut board with a hat shelf over it, brass hooks: a tweed jacket, a checked apron, a brimmed hat and a folded scarf above."""
    k = Piece(sheet)
    k.box((0, -1, 0), (90, 2, 11), 'walnut', 150, 0.5)
    k.box((0, -11.5, 13.4), (92, 23, 1.9), 'walnut', 150, 0.5)
    for x in (-38, 38):
        k.box((x, -1.6, 9.0), (2.4, 2.4, 9), 'walnut', 150, 0, along=2)
        tube(k, [(x, -1.6, 5.4), (x, -7.0, 7.2), (x, -13.6, 12.2)], [1.0, 1.1, 1.0], 'walnut', 4, uv=(0.2, 0.4))
    for x in (-33, -11, 11, 33):
        tube(k, [(x, -1.8, 1.6), (x, -5.4, -1.8), (x, -8.6, -1.0), (x, -9.4, 2.2)], [0.65, 0.6, 0.6, 0.85], 'gilt', 5, uv=(0.3, 0.6))
    x, wide, drop, deep = 13, 47, 76, 15
    k.join(volume(sheet, x, 3, wide, drop, deep, 'tweed', HANG, 2.9, 0.07))
    for side in (-1, 1):
        sleeve(k, x, side, wide, drop, 61, 'tweed', 0.4)
    lapels(k, x, deep, 'tweed', 27, 1.25)
    for i in range(3):
        k.turned((x + 1.0, -deep - 0.6, -34 - 11 * i), [(1.35, 0), (1.1, 0.6)], 'leather', 8, axis=(0, -1, 0))
    for side in (-1, 1):
        # Pocket flaps.
        k.box((x + side * 12.0, -deep * 0.94, -52), (12.6, 1.2, 5.0), 'tweed', 50, 0.35, yaw=side * 16)
    # The apron hangs by its neck loop, falling in from the hook to its hem.
    u, v = np.meshgrid(np.linspace(-1, 1, 9), np.linspace(0, 1, 9))
    half = np.interp(v, [0, 0.1, 0.32, 0.4, 1], [3.2, 9.0, 10.5, 15.0, 17.0])
    fold = (0.6 + 1.9 * v) * np.sin(u * 7.5 + 0.6) + 0.7 * np.sin(u * 13 + 2)
    apron = np.stack([-33 + u * half * (1 - 0.06 * np.sin(v * 9)), -6.4 - 1.4 * fold * np.minimum(v * 3, 1) - 2.6 * (1 - u ** 2) * v, 0.5 - v * 84 + 1.4 * np.abs(u) * (1 - v)], -1)
    surface(k, apron, 'check', np.array([0.0, -1.0, 0.0]), np.stack([(u + 1) / 2, v], -1), around=False)
    k.box((-33, -10.6, -50), (15, 0.7, 13), 'check', 40, 0.2)
    # On the shelf.
    k.turned((-19, -14.9, 14.4), [(14.4, 0.9), (13.4, 0.1), (9.4, 0.9), (9.0, 2.0), (9.1, 4.0), (8.3, 10.6), (5.6, 12.2), (3.0, 10.9), (0.4, 10.7)], 'felt', 16, 60, axis=(0.03, 0.05, 1), cap=False)
    k.turned((-19, -14.9, 14.4), [(9.25, 1.9), (9.3, 4.2)], 'coal', 16, 60, axis=(0.03, 0.05, 1), cap=False)
    for level, (w, d) in enumerate(((25, 15), (23.6, 14.4))):
        k.box((22 + level * 0.8, -10, 16.1 + level * 3.1), (w, d, 3.1), 'navy', 50, 1.3, yaw=level * 4 - 3)
    return k


# ---------------------------------------------------------------------------------------------------------------------
# The lamp from the ceiling.

def bowl_lamp(sheet):
    """A bowl of milk glass hung on three chains from a brass rose, a knob at its foot."""
    k = Piece(sheet)
    k.turned((0, 0, -3.4), [(1.2, 0), (4.6, 0.8), (6.2, 2.2), (6.4, 3.4)], 'gilt', 12, 40, cap=False)
    for degrees in (90, 210, 330):
        c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
        k.rod((c * 17.6, s * 17.6, -41), (c * 3.4, s * 3.4, -2.6), 0.5, 'gilt', 4)
        k.box((c * 18.4, s * 18.4, -41.2), (2.6, 2.6, 2.4), 'gilt', 30, 0, yaw=degrees)
    turn = np.linspace(0, 2 * math.pi, 23)
    out = np.stack([np.cos(turn), np.sin(turn), np.zeros_like(turn)], -1)
    # Its wall scalloped a little, as pressed glass is.
    rows = ((19.6, -41.4), (20.2, -42.2), (19.2, -45.0), (15.4, -48.6), (9.2, -51.0), (2.2, -52.0))
    grid = np.stack([out * [1, 1, 0] * r * (1 + 0.018 * np.cos(11 * turn) * min(1, r / 14))[:, None] + [0, 0, z] for r, z in rows])
    u, v = np.meshgrid(np.linspace(0, 1, 23), (0.0, 0.08, 0.28, 0.58, 0.84, 1.0))
    surface(k, grid, 'opal', np.stack([out * [1, 1, 0] + [0, 0, 0.3 if r > 20 else -0.6] for r, _ in rows]), np.stack([u, v], -1))
    surface(k, np.stack([out * [19.6, 19.6, 0] + [0, 0, -41.4], out * [17.8, 17.8, 0] + [0, 0, -43.6]]), 'opal', np.stack([-out + [0, 0, 0.6]] * 2), np.stack([u[:2], v[:2]], -1))
    k.turned((0, 0, -54.2), [(0.3, 0), (1.4, 0.7), (1.0, 1.7), (2.6, 2.4), (2.4, 2.9)], 'gilt', 9, 30, cap=False)
    return k


def bare_bulb(sheet):
    """A bulb in a brown holder on a plaited cord that has been shortened with a knot."""
    k = Piece(sheet)
    k.turned((0, 0, -3.2), [(2.2, 0), (4.4, 0.7), (4.8, 3.2)], 'leather', 11, 30)
    tube(k, [(0, 0, -2), (0.5, 0.2, -12), (0.1, -0.3, -17), (0.0, 0.0, -34)], [0.42, 0.42, 0.42, 0.42], 'ochre', 5, uv=(0.2, 1.0))
    tube(k, [(0.1, 0.4, -14.6), (1.7, 0.9, -16.4), (1.1, -1.4, -18.4), (-1.5, -0.6, -17.2), (-0.7, 1.4, -15.6), (0.5, 0.3, -18.0)], [0.55] * 6, 'ochre', 5, uv=(0.2, 1.0))
    k.turned((0, 0, -42.6), [(2.0, 0), (2.5, 0.8), (2.5, 4.6), (1.9, 6.2), (1.5, 8.4), (0.6, 9.4)], 'leather', 11, 30)
    k.turned((0, 0, -43.8), [(1.35, 0), (1.45, 1.6)], 'gilt', 10, 20)
    bulb = [(0.3, -53.0), (1.9, -52.5), (2.9, -51.2), (3.1, -49.8), (2.7, -47.9), (1.7, -45.7), (1.35, -43.6)]
    k.turned((0, 0, 0), bulb, 'china', 12, 40, cap=False)
    return k


# ---------------------------------------------------------------------------------------------------------------------
# The luggage.

def trunk(sheet):
    """A travelling trunk: painted canvas between ash slats, capped corners, a hasp and two catches, a strap handle at each end."""
    k = Piece(sheet)
    wide, deep, low, high = 82.0, 45.0, 30.0, 12.6
    k.box((0, 0, 1.4 + low / 2), (wide, deep, low), 'canvas', 84, 0.8)
    k.box((0, 0, 1.9 + low + high / 2), (wide + 0.8, deep + 0.8, high), 'canvas', 84, 1.6)
    top = 1.9 + low + high
    for z in (1.4 + low - 1.3, 1.9 + low + 1.3):
        # The seam where it opens, bound in brass.
        k.box((0, 0, z), (wide + 1.5, deep + 1.5, 2.2), 'gilt', 90, 0.25)
    for y in (-13.5, 0, 13.5):
        k.box((0, y, top + 0.6), (wide - 3, 4.6, 1.5), 'oak', 120, 0.4)
    for y in (-1, 1):
        k.box((0, y * (deep / 2 + 0.6), 14.5), (wide - 3, 1.5, 4.6), 'oak', 120, 0.4)
        for x in (-26, 26):
            k.box((x, y * (deep / 2 + 0.7), 15.2), (4.2, 1.7, 27), 'oak', 120, 0, along=2)
    for x in (-1, 1):
        for y in (-1, 1):
            for z in (4.0, top - 2.2):
                k.box((x * (wide / 2 - 2.0), y * (deep / 2 - 2.0), z), (5.8, 5.8, 5.6), 'gilt', 50, 0.9)
        for y in (-7, 7):
            k.box((x * (wide / 2 + 0.7), y, 22.6), (1.4, 3.2, 3.8), 'gilt', 40, 0)
        tube(k, [(x * (wide / 2 + 0.8), -7, 23), (x * (wide / 2 + 3.6), -5, 20.2), (x * (wide / 2 + 4.0), 0, 19.0), (x * (wide / 2 + 3.6), 5, 20.2), (x * (wide / 2 + 0.8), 7, 23)], [1.0, 1.3, 1.4, 1.3, 1.0], 'leather', 5, uv=(0.4, 1.0))
    # Hasp in the middle, a catch to either side.
    k.box((0, -deep / 2 - 1.3, low + 1.0), (7.0, 1.4, 10.5), 'gilt', 40, 0.35)
    k.turned((0, -deep / 2 - 1.9, low - 1.2), [(2.1, 0), (1.9, 0.8), (0.4, 1.0)], 'dark', 8, 30, axis=(0, -1, 0), cap=False)
    for x in (-30, 30):
        k.box((x, -deep / 2 - 1.1, low + 1.4), (3.6, 1.2, 7.6), 'dark', 40, 0)
    return k


def hamper(sheet):
    """A willow hamper bound at every edge, its lid held by two buckled straps, a corner of a rug shut in it."""
    k = Piece(sheet)
    wide, deep, tall = 60.0, 40.0, 31.0

    def panel(corners, out, columns, rows, bulge=0.9):
        # The weave starts afresh in every cell, whose edges fall between two strands.
        a, b, c, d = (np.asarray(p, float) for p in corners)
        u, v = np.meshgrid(np.linspace(0, 1, columns + 1), np.linspace(0, 1, rows + 1))
        at = (a * (1 - u[..., None]) + b * u[..., None]) * (1 - v[..., None]) + (d * (1 - u[..., None]) + c * u[..., None]) * v[..., None]
        at = at + np.asarray(out, float) * (bulge * np.sin(u * math.pi) ** 0.6 * np.sin(v * math.pi) ** 0.6)[..., None]
        for row in range(rows):
            for column in range(columns):
                low = (3 * row + 5 * column) % 7 / 14
                cell_u, cell_v = np.meshgrid((0.0, 0.8), (low, low + 6 / 14))
                surface(k, at[row:row + 2, column:column + 2], 'wicker', np.asarray(out, float), np.stack([cell_u, cell_v], -1), around=False)

    def withy(a, b, thick):
        # One strand of the picture wound along the rod.
        a, b = np.asarray(a, float), np.asarray(b, float)
        along = (b - a) / np.linalg.norm(b - a)
        side = np.cross(along, [0.0, 0.0, 1.0] if abs(along[2]) < 0.8 else [0.0, 1.0, 0.0])
        side /= np.linalg.norm(side)
        turn = np.linspace(0, 2 * math.pi, 6)
        round_ = np.cos(turn)[:, None] * side + np.sin(turn)[:, None] * np.cross(along, side)
        row = int(RNG.integers(0, 13))
        u, v = np.meshgrid((0.0, 1.0), (row + 0.5 + 0.34 * np.cos(turn)) / 14, indexing='ij')
        surface(k, np.stack([a + round_ * thick, b + round_ * thick]), 'wicker', np.stack([round_, round_]), np.stack([u, v], -1), around=True)
    foot, rim = np.array([wide / 2 - 2.6, deep / 2 - 2.2]), np.array([wide / 2, deep / 2])

    def corner(half, x, y, z):
        return (x * half[0], y * half[1], z)
    for out, one, two, columns in (((0, -1, 0), (-1, -1), (1, -1), 4), ((0, 1, 0), (1, 1), (-1, 1), 4), ((-1, 0, 0), (-1, 1), (-1, -1), 3), ((1, 0, 0), (1, -1), (1, 1), 3)):
        panel((corner(rim, *one, tall), corner(rim, *two, tall), corner(foot, *two, 1.2), corner(foot, *one, 1.2)), out, columns, 3)
        # The lid's own rim lies a finger over the body's.
        lid = rim + 1.0
        for half, z, thick in ((foot, 1.3, 1.3), (rim, tall, 1.25), (lid, tall + 2.6, 1.3)):
            withy(corner(half, *one, z), corner(half, *two, z), thick)
        panel((corner(lid - 1.2, *one, tall + 5.4), corner(lid - 1.2, *two, tall + 5.4), corner(lid, *two, tall + 2.4), corner(lid, *one, tall + 2.4)), out, 2, 1, 0.0)
        withy(corner(foot, *one, 1.3), corner(rim, *one, tall), 1.15)
    top = rim - 0.2
    panel((corner(top, -1, 1, tall + 5.3), corner(top, 1, 1, tall + 5.3), corner(top, 1, -1, tall + 5.3), corner(top, -1, -1, tall + 5.3)), (0, 0, 1), 5, 4, 2.4)
    for x in (-16, 16):
        # Over the lid and down the front to the buckle.
        path = [(x, 17, tall + 6.6), (x, 0, tall + 8.2), (x, -17, tall + 6.9), (x, -deep / 2 - 1.6, tall + 4.2), (x, -deep / 2 - 2.4, tall + 0.5), (x, -deep / 2 - 1.6, tall - 12)]
        grid = np.stack([np.asarray(path) + [-1.7, 0, 0], np.asarray(path) + [1.7, 0, 0]], 1)
        surface(k, grid, 'leather', np.array([[0, 0, 1], [0, 0, 1], [0, -0.2, 1], [0, -0.8, 0.6], [0, -1, 0.1], [0, -1, 0]], float)[:, None], around=False)
        k.box((x, -deep / 2 - 2.8, tall - 3.0), (5.2, 0.8, 4.2), 'gilt', 40, 0.25)
    for x in (-1, 1):
        tube(k, [(x * (wide / 2 - 0.4), -6.5, tall - 6), (x * (wide / 2 + 2.6), -5, tall - 9.2), (x * (wide / 2 + 3.0), 0, tall - 10.6), (x * (wide / 2 + 2.6), 5, tall - 9.2), (x * (wide / 2 - 0.4), 6.5, tall - 6)], [0.9, 1.1, 1.15, 1.1, 0.9], 'leather', 5, uv=(0.4, 1.0))
    # The rug's corner, hung out over the front edge.
    u, v = np.meshgrid(np.linspace(-1, 1, 6), np.linspace(0, 1, 4))
    half = 9.5 * (1 - 0.82 * v)
    rug = np.stack([1.0 + u * half + 1.5 * v, -deep / 2 - 1.3 - 1.1 * np.sin(v * 2.6) - 0.5 * np.sin(u * 5) * v, tall + 1.6 - v * 13], -1)
    surface(k, rug, 'blanket', np.array([0.0, -1.0, 0.1]), np.stack([(u + 1) / 2 * 0.3 + 0.1, v * 0.25 + 0.1], -1), around=False)
    return k


# ---------------------------------------------------------------------------------------------------------------------

def home_kinds(sheet, out):
    """Lays the surfaces on what is left of the home sheet and adds the pieces, with the triangles each keeps near."""
    lay_surfaces(sheet)
    out['LogBox'] = (log_box(sheet), 1200)
    out['CoalScuttle'] = (scuttle(sheet), 1300)
    out['CoatRailB'] = (coat_rail_oilskin(sheet), 2000)
    out['CoatRailC'] = (coat_rail_wool(sheet), 2000)
    out['HomeLampB'] = (bowl_lamp(sheet), 500)
    out['HomeLampC'] = (bare_bulb(sheet), 470)
    out['Trunk'] = (trunk(sheet), 1030)
    out['Hamper'] = (hamper(sheet), 900)
