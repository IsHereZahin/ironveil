"""Pictures of the drop's transport without the engine: several meshes together, each moved as the game moves it, on the
tarmac, with the sun's shadow. What is lit by the engine is lit here as ItemModeller.render does it; what carries its own
light (the hold) is shown by the sum M_DropHold works out.
"""
import numpy as np
from PIL import Image

from ItemModeller import blend, cross2, raster, tangents, weights

#: The game's sun in the aircraft's space as it stands on its stand (its nose 40 degrees round, the sun's way 35).
SUN_ON_STAND = (-0.888, 0.078, 0.454)
SKY = (0.60, 0.68, 0.76)
#: Lamps and daylight in the hold, as M_DropHold has them.
LAMP_LIGHT = np.array((1.0, 0.94, 0.84))
DAY_LIGHT = np.array((0.94, 1.0, 1.08))
#: How much brighter than the light itself the picture is: outside, and in the hold, where the game's eye opens as far as it may
#: (read out of a film's window panes and walls; SliceGrade in IronveilMapCommandlet.cpp).
OUTSIDE_EXPOSURE, HOLD_EXPOSURE = 1.35, 2.5
#: What a round window looks out on: how far along the aircraft is (a share of WOODS_EVERY), how high over the ground (m), its nose up (degrees).
STANDING = (0.0, 2.9, 0.0)
#: The trees and the grass come round again after so many metres.
WOODS_EVERY = 64.0


#: So many spots are coloured at a time: this machine's memory is shared with other work.
BLOCK = 250000


class Piece:
    """Triangles as they stand: points and normals (n, 3, 3), sheet places, and the sheet (or one colour) they wear."""

    def __init__(self, points, normals, uv=None, sheet=None, color=(0.4, 0.4, 0.4), light=None, sees=None, casts=True):
        self.points, self.normals = np.asarray(points, float), np.asarray(normals, float)
        self.uv = np.zeros(self.points.shape[:2] + (2,)) if uv is None else np.asarray(uv, float)
        self.sheet, self.color, self.light, self.casts = sheet, np.broadcast_to(np.asarray(color, float), self.points.shape), light, casts
        self.sees = sees

    def moved(self, turn=None, shift=(0, 0, 0), about=(0, 0, 0)):
        turn, about = np.eye(3) if turn is None else np.asarray(turn, float), np.asarray(about, float)
        return Piece((self.points - about) @ turn.T + about + shift, self.normals @ turn.T, self.uv, self.sheet, self.color, self.light, self.sees, self.casts)


def tarmac(height, middle=(0, 0), half=6000.0, step=400.0, color=(0.33, 0.33, 0.32)):
    """The ground, in squares small enough to be drawn close to the eye."""
    at = np.arange(-half, half, step)
    x, y = (v.ravel() for v in np.meshgrid(at + middle[0], at + middle[1]))
    corner = lambda dx, dy: np.stack([x + dx * step, y + dy * step, np.full(len(x), float(height))], -1)  # noqa: E731
    points = np.concatenate([np.stack([corner(0, 0), corner(1, 0), corner(1, 1)], 1), np.stack([corner(0, 0), corner(1, 1), corner(0, 1)], 1)])
    return Piece(points, np.broadcast_to([0.0, 0.0, 1.0], points.shape), color=color, casts=False)


def clipped(values, depth, near):
    """Triangles cut off at the near plane; values (n, 3, k) of their corners."""
    front = depth > near
    count = front.sum(1)
    whole = values[count == 3]
    out = [whole]
    for i in np.nonzero((count == 1) | (count == 2))[0]:
        ring = []
        for k in range(3):
            j = (k + 1) % 3
            if front[i, k]:
                ring.append(values[i, k])
            if front[i, k] != front[i, j]:
                t = (near - depth[i, k]) / (depth[i, j] - depth[i, k])
                ring.append(values[i, k] + (values[i, j] - values[i, k]) * t)
        out.append(np.array([[ring[0], ring[k], ring[k + 1]] for k in range(1, len(ring) - 1)]))
    return np.concatenate(out)


class Shade:
    """Which spots the sun reaches: the nearest surface seen from it."""

    def __init__(self, pieces, sun, size=1400):
        self.sun = np.asarray(sun, float) / np.linalg.norm(sun)
        self.side = np.cross(self.sun, [0.0, 0.0, 1.0])
        self.side /= np.linalg.norm(self.side)
        self.up = np.cross(self.side, self.sun)
        points = np.concatenate([p.points for p in pieces if p.casts])
        flat = np.stack([points @ self.side, points @ self.up], -1)
        self.low = flat.reshape(-1, 2).min(0)
        self.zoom, self.size = (size - 2) / (flat.reshape(-1, 2).max(0) - self.low).max(), size
        self.near, _ = raster((flat - self.low) * self.zoom + 1, -(points @ self.sun), size, size)

    def lit(self, spots, normals):
        p = spots + normals * 2.0
        lit = np.zeros(len(p))
        for dx, dy in ((-0.7, -0.4), (0.7, -0.6), (-0.4, 0.7), (0.5, 0.6)):
            at = ((np.stack([p @ self.side, p @ self.up], 1) - self.low) * self.zoom + 1 + (dx, dy)).astype(int)
            inside = ((at >= 0) & (at < self.size)).all(1)
            at = np.clip(at, 0, self.size - 1)
            lit += ~inside | (-(p @ self.sun) <= self.near[at[:, 1], at[:, 0]] + 1.2 / self.zoom + 1.0)
        return lit / 4


def shoot(pieces, eye, target, path=None, width=1200, height=680, fov=55.0, sun=SUN_ON_STAND, fine=2, background=SKY, open_=1.0, shadows=True, roll=0.0, shade=None, lamps=1.0,
          exposure=OUTSIDE_EXPOSURE, outside=STANDING):
    """
    The pieces from one eye. `open_` is how far the ramp stands open, for the daylight in the hold, `lamps` how bright its lamps look:
    to an eye out in the day less, and the glass of its windows less still.
    """
    w, h = width * fine, height * fine
    eye, target = np.asarray(eye, float), np.asarray(target, float)
    ahead = (target - eye) / np.linalg.norm(target - eye)
    right = np.cross([np.sin(np.radians(roll)) * ahead[1], -np.sin(np.radians(roll)) * ahead[0], np.cos(np.radians(roll))], ahead)
    right /= np.linalg.norm(right)
    over = np.cross(ahead, right)
    zoom = w / 2 / np.tan(np.radians(fov / 2))
    shade = shade or (Shade(pieces, sun) if shadows else None)
    sun = np.asarray(sun, float) / np.linalg.norm(sun)
    near, owner, image = np.full((h, w), np.inf), np.full((h, w), -1, np.int32), np.broadcast_to(np.asarray(background, float) ** 2.2, (h, w, 3)).copy()
    drawn = []
    for index, piece in enumerate(pieces):
        points = piece.points
        face = np.cross(points[:, 1] - points[:, 0], points[:, 2] - points[:, 0])
        toward = (face * (eye - points[:, 0])).sum(1) > 0
        lights = np.zeros(points.shape) if piece.light is None else piece.light
        frames, sign = tangents(points, piece.uv, piece.normals) if piece.sheet is not None else (np.zeros(points.shape), np.ones(points.shape[:2]))
        sees = np.zeros(points.shape[:2] + (1,)) if piece.sees is None else np.broadcast_to(piece.sees[:, None, None], points.shape[:2] + (1,))
        values = np.concatenate([points, piece.normals, piece.uv, piece.color, lights, frames, sign[..., None], sees], -1)[toward]
        depth = (values[..., :3] - eye) @ ahead
        values = clipped(values, depth, 4.0)
        if not len(values):
            drawn.append(None)
            continue
        local = values[..., :3] - eye
        z = local @ ahead
        flat = np.stack([w / 2 + local @ right / z * zoom, h / 2 - local @ over / z * zoom], -1)
        keep = np.nonzero(np.abs(cross2(flat[:, 1] - flat[:, 0], flat[:, 2] - flat[:, 0])) > 1e-9)[0]
        before = near.copy()
        number = np.full((h, w), -1, np.int32)
        raster(flat[keep], -1.0 / z[keep], w, h, near, number)
        owner[near < before] = index
        drawn.append((values[keep], flat[keep], z[keep], number))
    for index, piece in enumerate(pieces):
        if drawn[index] is None:
            continue
        rows, columns = np.nonzero(owner == index)
        if not len(rows):
            continue
        values, flat, z, number = drawn[index]
        for start in range(0, len(rows), BLOCK):
            r, c = rows[start:start + BLOCK], columns[start:start + BLOCK]
            at = number[r, c]
            share = weights(flat, at, c + 0.5, r + 0.5) / z[at]
            share /= share.sum(1, keepdims=True)
            image[r, c] = coloured(piece, blend(values, at, share), eye, sun, shade, right, open_, lamps, outside)
    image = image * exposure
    image = np.clip((image * (2.51 * image + 0.03)) / (image * (2.43 * image + 0.59) + 0.14), 0, 1) ** (1 / 2.2)
    small = image.reshape(height, fine, width, fine, 3).mean((1, 3))
    picture = Image.fromarray((small * 255 + 0.5).astype(np.uint8))
    if path:
        picture.save(path, quality=93)
    return picture


def mixed_to(one, other, share):
    return one + (other - one) * share


def smooth(low, high, x):
    t = np.clip((x - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def through_window(sight, uv, outside):
    """What M_DropHold shows in a round window's pane (IronveilDropAircraft.cpp has the same sums): by the way the eye looks through it."""
    gone, high, nose = outside
    up = np.radians(nose)
    level = sight[:, 0] * np.cos(up) - sight[:, 2] * np.sin(up)
    side = np.maximum(np.abs(sight[:, 1]), 0.05)
    past, rise = level / side, (sight[:, 0] * np.sin(up) + sight[:, 2] * np.cos(up)) / side
    turns = lambda metres: (gone + past * metres / WOODS_EVERY) * 2 * np.pi  # noqa: E731
    seen = mixed_to(np.array((0.146, 0.150, 0.146)), np.array((0.062, 0.094, 0.138)), np.clip(rise * 2.2, 0, 1)[:, None])
    # Two ranges of hills, the land up to them, and trees beside the strip.
    ridge = 0.046 + 0.016 * np.sin(past * 3.1 + 0.6) + 0.009 * np.sin(past * 11.0) + 0.003 * np.sin(past * 29.0) - high / 2000
    seen = mixed_to(seen, np.array((0.096, 0.112, 0.120)), smooth(0, 0.004, ridge - rise)[:, None])
    ridge = 0.024 + 0.014 * np.sin(past * 4.3 + 2.4) + 0.006 * np.sin(past * 17.0) + 0.002 * np.sin(past * 47.0) - high / 1200
    seen = mixed_to(seen, np.array((0.058, 0.070, 0.056)), smooth(0, 0.003, ridge - rise)[:, None])
    far = high / np.maximum(-rise, high / 1200)
    row = turns(far)
    grass = mixed_to(np.array((0.064, 0.066, 0.030)), np.array((0.088, 0.092, 0.066)), np.clip(far / 400, 0, 1)[:, None])
    tufts = (0.14 * np.sin(row * 3 + np.sin(far * 0.23) * 2) + 0.10 * np.sin(row * 7 + np.sin(far * 0.9))) * np.clip(1.2 - far / 90, 0, 1)
    fields = 0.12 * np.sin(far * 0.021 + np.sin(past * 5) * 2) * np.clip(far / 60 - 1, 0, 1)
    grass = grass * (1 + tufts + fields)[:, None]
    seen = mixed_to(seen, grass, smooth(0, 0.003, -rise - high / 1200)[:, None])
    wood = turns(90.0)
    crowns = 0.35 + 0.65 * np.sqrt(np.abs(np.sin(wood * 3 + 0.5 * np.sin(wood * 2))))
    tops = 1.3 + crowns * np.maximum(4.6 + 3.4 * np.sin(wood + 1.0) + 2.6 * np.sin(wood * 2 + 0.3), 0) + 0.5 * np.sin(wood * 19)
    trees = smooth(0, 0.006, (tops - high) / 90 - rise) * smooth(-0.003, 0.003, rise + high / 90)
    lit = np.clip((rise * 90 + high) / 9, 0, 1) * (0.6 + 0.4 * crowns)
    seen = mixed_to(seen, mixed_to(np.array((0.016, 0.019, 0.011)), np.array((0.058, 0.052, 0.022)), lit[:, None]), trees[:, None])
    # The glass: a little of the lit hold in it, more the flatter one looks along it, and two soft streaks that wander with the eye.
    band = uv[:, 0] - 2.5 + (0.5 - uv[:, 1]) * 0.6 + past * 0.12
    glass = 0.004 + 0.05 * (1 - np.minimum(side, 1)) ** 4 + 0.016 * np.exp(-60 * (band + 0.10) ** 2) + 0.010 * np.exp(-500 * (band - 0.12) ** 2)
    far = np.hypot(uv[:, 0] - 2.5, uv[:, 1] - 0.5)[:, None]
    seen = (seen * 0.94 + glass[:, None] * LAMP_LIGHT) * np.clip(1.15 - 1.6 * far ** 3, 0, 1)
    return mixed_to(seen, np.array((0.014, 0.016, 0.016)), np.clip((far - 0.490) / 0.012, 0, 1))


def coloured(piece, v, eye, sun, shade, right, open_, lamps, outside):
    spots, n, uv, plain, light, tangent, turn, sees = v[:, :3], v[:, 3:6], v[:, 6:8], v[:, 8:11], v[:, 11:14], v[:, 14:17], v[:, 17], v[:, 18]
    n = n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    count = len(spots)
    view = eye - spots
    view /= np.linalg.norm(view, axis=1, keepdims=True)
    if piece.sheet is not None:
        sheet = piece.sheet
        x, y = np.clip((uv[:, 0] * sheet.size).astype(int), 0, sheet.size - 1), np.clip((uv[:, 1] * sheet.size).astype(int), 0, sheet.size - 1)
        color, rough, metal, sky_share = sheet.color[y, x].astype(float) ** 2.2, sheet.rough[y, x], sheet.metal[y, x], sheet.shade[y, x]
    else:
        color, rough, metal, sky_share = plain ** 2.2, np.full(count, 0.7), np.zeros(count), np.ones(count)
    if piece.light is not None:
        # M_DropHold: lamps in red, the open ramp's day in green, the windows' in blue, all at half their strength.
        glow = color * 2.0 * (light[:, :1] * lamps * LAMP_LIGHT + (light[:, 1:2] * open_ + light[:, 2:3]) * DAY_LIGHT)
        # A pane: nearer a round window's, farther the flight deck's.
        seen = through_window(-view, uv, outside) * np.clip(1 - 1.35 * (1 - lamps), 0, 1)
        # The flight deck's windscreen: grass, a ridge, the sky and a streak across the glass.
        way = -view
        ridge = 0.018 + 0.007 * np.sin(way[:, 0] * 23 + way[:, 1] * 19) + 0.0015 * np.sin(way[:, 0] * 131 - way[:, 1] * 117)
        soft = lambda low, high, at: (lambda t: t * t * (3 - 2 * t))(np.clip((at - low) / (high - low), 0, 1))[:, None]  # noqa: E731
        sky = mixed_to(np.array((0.060, 0.070, 0.075)), np.array((0.036, 0.054, 0.072)), np.clip(way[:, 2:3] * 8, 0, 1))
        grass = mixed_to(np.array((0.036, 0.041, 0.021)), np.array((0.020, 0.025, 0.011)), np.clip(way[:, 2:3] * -16, 0, 1))
        ahead = mixed_to(grass, mixed_to(np.array((0.026, 0.035, 0.038)), sky, soft(ridge - 0.002, ridge + 0.002, way[:, 2])), soft(-0.002, 0.002, way[:, 2]))
        ahead = (ahead + 0.006 * (1 - soft(0.03, 0.09, np.abs(uv[:, 0] - 4.30 - uv[:, 1] * 0.22)))) * (1 - 0.6 * (1 - lamps))
        return np.where(sees[:, None] > 0.5, np.where(uv[:, :1] > 3.5, ahead, seen), glow)
    if piece.sheet is not None:
        bump = piece.sheet.normal[y, x]
        down = np.cross(n, tangent) * turn[:, None]
        n = tangent * bump[:, :1] + down * bump[:, 1:2] + n * bump[:, 2:]
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    facing = np.clip((n * view).sum(1), 0.02, 1)
    spec, body = 0.04 * (1 - metal)[:, None] + color * metal[:, None], color * (1 - metal)[:, None]
    out = np.zeros((count, 3))
    # Without its shadows worked out the sun is left away: what is seen is indoors.
    lit = np.clip(n @ sun, 0, 1) * (0.15 + 0.85 * shade.lit(spots, v[:, 3:6]) if shade is not None else 0)
    half = view + sun
    half /= np.linalg.norm(half, axis=1, keepdims=True)
    nh = np.clip((n * half).sum(1), 0, 1)
    a2 = np.maximum(rough, 0.1) ** 4
    d = a2 / (np.pi * (nh * nh * (a2 - 1) + 1) ** 2)
    k = (rough + 1) ** 2 / 8
    g = 1 / ((facing * (1 - k) + k) * (lit * (1 - k) + k) * 4)
    f = spec + (1 - spec) * ((1 - np.clip((view * half).sum(1), 0, 1)) ** 5)[:, None]
    out += (body / np.pi + (d * g)[:, None] * f) * (lit * 3.4)[:, None] * np.array((1.0, 0.94, 0.84))

    def sky(direction, blur):
        t = np.clip(direction[:, 2] / (0.25 + blur) * 0.5 + 0.5, 0, 1)[:, None]
        return np.array((0.20, 0.18, 0.15)) * (1 - t) + np.array((0.62, 0.72, 0.86)) * t
    out += body * sky(n, 1.0) * 0.8 * sky_share[:, None]
    mirror = 2 * (n * view).sum(1)[:, None] * n - view
    f = spec + (np.maximum(1 - rough[:, None], spec) - spec) * ((1 - facing) ** 5)[:, None]
    return out + f * sky(mirror, rough) * (sky_share * (1 - 0.35 * rough))[:, None]
