"""What the vehicles of VehicleModels.py are made of: a body's skin and glasshouse, lamps, bumpers, springs and tyres, and the
coats a machine wears after twenty years outdoors.

Built on ItemModeller.py (parts, charts, the baked sheet). A thing held in the hand is rubbed at its edges; a lorry chalks in
the sun, rusts from its seams and sills and is splashed from below, so the coats here read where a spot lies on the vehicle
(height over the ground, the nearest wheel arch, the seams cut into its chart) and not only its edges.

Centimetres in the engine's axes: x forward, y to the right, z up. One half (y >= 0) is modelled and reflected; both flanks
wear one chart, while what crosses the middle (bonnet, roof, nose, tailgate) has a chart from side to side, so no stain is
seen beside its own mirror image.
"""
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ItemModeller as craft  # noqa: E402
from ItemModeller import Faces, Model, Part, Sheet, Stuff, blur, disc, line, mixed, poly, rect, ring, rounded  # noqa: E402, F401
from BuildVehicles import CC0, step, tilt  # noqa: E402

#: The sheets are painted at this size and imported at half of it, which keeps their finest lines smooth.
SHEET = 2048


# ---------------------------------------------------------------------------------------------------------------------
# Stuffs.

def enamel(color, **more):
    """
    A panel's paint. `sun` 0..1 how far it has chalked and gathered dust (tops), `foot` the height where the mud begins to
    thin and `mud` how far up it reaches (cm), `arches` the wheels' (x, z, radius) that threw it, `rust` how far it has
    gone, `hangs` whether the chart's b is up, so stains run down it.
    """
    return Stuff('enamel', color, **more)


def iron(color=(0.135, 0.125, 0.115), **more):
    """Chassis black: greasy, dusty, rusting through."""
    return Stuff('iron', color, **more)


RUBBER = Stuff('seal', (0.085, 0.084, 0.082))
UNDER = iron()
CHROME = Stuff('chrome', (0.47, 0.475, 0.475))
GALVANISED = Stuff('chrome', (0.34, 0.345, 0.345), dull=0.5)
PLASTIC = Stuff('moulded', (0.115, 0.115, 0.114))
LINING = Stuff('moulded', (0.23, 0.215, 0.195), dusty=0.4)
VINYL = Stuff('vinyl', (0.285, 0.215, 0.155))
LAMP = Stuff('lamp', (0.72, 0.73, 0.72))
RED_LENS = Stuff('glasswork', (0.40, 0.045, 0.035))
AMBER = Stuff('glasswork', (0.66, 0.31, 0.05))
CLEAR_LENS = Stuff('glasswork', (0.62, 0.61, 0.57))
PLATE = Stuff('plate', (0.66, 0.64, 0.56))
DARK = Stuff('void', (0.028, 0.026, 0.025))
TYRE = Stuff('tyre', (0.118, 0.112, 0.106))
RUSTED = Stuff('rusted', (0.30, 0.19, 0.125))
PLANKS = Stuff('planks', (0.40, 0.355, 0.30))


#: Panels lie along the axes, where the lattice under the noise would show as stripes: it is read askew.
_ASKEW = tilt('z', 31.0) @ tilt('y', 24.0) @ tilt('x', 17.0)


def noise(points, size, seed=0, octaves=3):
    if np.ndim(size) == 0:
        return craft.noise(points @ _ASKEW, size, seed, octaves)
    # A grain keeps its direction, so its lattice is shaken loose instead.
    loose = [craft.noise(points @ _ASKEW, 19.0, seed + 60 + axis, 1) - 0.5 for axis in range(3)]
    return craft.noise(points + np.stack(loose, -1) * np.minimum(size, 6.0) * 5.0, size, seed, octaves)


_SCANS = {}


def scanned(name, a, b, across=90.0):
    """A CC0 scan's colour over a surface, `across` centimetres to a tile."""
    if name not in _SCANS:
        path = os.path.join(CC0, 'ambientCG', name, name + '_2K-JPG_Color.jpg')
        _SCANS[name] = np.asarray(Image.open(path).convert('RGB').resize((512, 512), Image.LANCZOS), np.float32) / 255.0
    image = _SCANS[name]
    x, y = (a / across * 512).astype(np.int64) % 512, (b / across * 512).astype(np.int64) % 512
    return image[y, x].astype(float)


def spread(mask, field, reach):
    """A mask of thin lines grown to soft bands `reach` centimetres either way, 1 along the line."""
    radius = reach / field.pixel
    return np.clip(blur(mask, radius) * max(radius, 0.4) * 2.3, 0, 1)


def run_down(mask, field, length):
    """What starts anywhere in the mask runs down the chart, fading over `length` centimetres."""
    rows_fall = abs(field.b[-1, 0] - field.b[0, 0]) > abs(field.b[0, -1] - field.b[0, 0])
    out = (mask if rows_fall else mask.T).copy()
    high_first = (field.b[0, 0] > field.b[-1, 0]) if rows_fall else (field.b[0, 0] > field.b[0, -1])
    out = out if high_first else out[::-1]
    fade = np.exp(-field.pixel / length)
    for row in range(1, len(out)):
        out[row] = np.maximum(out[row], out[row - 1] * fade)
    out = out if high_first else out[::-1]
    return out if rows_fall else out.T


MUD = np.array((0.42, 0.355, 0.27))
OLD_RUST = np.array((0.235, 0.135, 0.085))


def rust_color(field, seed):
    """The scan's bright orange gone to the browns of old rust, dark where it is thick."""
    scan = scanned('Rust009', field.a + seed * 31, field.b + seed * 17)
    grey = scan.mean(-1, keepdims=True)
    return (scan * 0.55 + grey * np.array((1.25, 0.86, 0.62)) * 0.45) * 0.62


def muddied(color, rough, field, stuff, seed):
    """Earth thrown up from the wheels: a film at the foot, streaked and speckled where it thins; dust on what lies flat."""
    p = field.points
    mid, small, grit = noise(p, 13, seed + 20), noise(p, 2.8, seed + 21), noise(p, 0.8, seed + 22, 2)
    foot, reach = stuff.more.get('foot', 34.0), stuff.more.get('mud', 46.0)
    amount = np.clip(1 - (p[..., 2] - foot) / reach, 0, 1) if reach > 0 else np.zeros(field.a.shape)
    for x, z, radius in stuff.more.get('arches', ()):
        # Thrown back and up from each wheel.
        behind = np.exp(-(((p[..., 0] - (x - radius * 1.25)) / (radius * 0.8)) ** 2)) * np.clip(1 - (p[..., 2] - z) / (radius * 1.9), 0, 1)
        amount = np.maximum(amount, 0.85 * behind)
    streak = noise(p, (3.0, 3.0, 26.0), seed + 23, 2)
    film = step(0.42, 1.05, amount * 1.15 + 0.42 * (mid - 0.5) + 0.34 * (small - 0.5) + 0.30 * (streak - 0.5))
    drops = step(0.86, 0.91, 0.55 * grit + 0.30 * small + 0.52 * amount) * np.minimum(amount * 4, 1)
    dust = stuff.more.get('sun', 0.0) * (0.16 + 0.34 * step(0.35, 0.9, mid) * noise(p, 60, seed + 24))
    dust = dust + 0.45 * np.clip(field.crevice, 0, 1) * (0.4 + 0.6 * small)
    share = np.clip(np.maximum(film * 0.80, drops * 0.70) + dust * (1 - film), 0, 0.88)
    tone = MUD * (0.78 + 0.32 * small + 0.16 * (grit - 0.5))[..., None]
    return mixed(color, tone, share), rough + (0.92 - rough) * share, film


def coat_enamel(stuff, field, height):
    p, seed = field.points, float(np.sum(stuff.color * (7, 11, 13)) % 9)
    more = stuff.more
    broad, mid, small, grit = noise(p, 70, seed), noise(p, 15, seed + 1), noise(p, 3.4, seed + 2), noise(p, 0.9, seed + 3, 2)
    dip = np.clip(-height * 2.2, 0, 1)
    seam, edge = spread(dip, field, 1.0), spread(np.clip(field.rub, 0, 1), field, 1.0)
    # Water lies in one stretch of a seam and not in the next.
    wet = step(0.42, 0.78, noise(p, 31, seed + 7))
    seam, edge = seam * (0.25 + 0.95 * wet), edge * (0.35 + 0.75 * wet)
    sun = np.clip(more.get('sun', 0.0) + 0.18 * step(90, 170, p[..., 2]), 0, 1)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.88 + 0.20 * broad + 0.07 * (mid - 0.5))[..., None]
    grey = color.mean(-1, keepdims=True)
    chalk = color * 0.66 + grey * 0.34 + 0.09 * (1 - grey) ** 2
    color = mixed(color, chalk, np.clip(sun * (0.45 + 0.75 * mid), 0, 0.85))
    rough = 0.36 + 0.10 * mid + 0.42 * sun * (0.7 + 0.3 * mid)
    # Scratches along the way it drives and scuffs where things were leaned on it.
    scratch = step(0.80, 0.86, noise(p, (16.0, 9.0, 0.35), seed + 4, 2)) * step(0.45, 0.75, mid)
    color = mixed(color, color * 1.18 + 0.05, scratch * 0.55)
    # Chips along the edges and flying-stone marks on the nose: primer, then rust in the biggest.
    chip = edge * (0.32 + 0.75 * small) + 0.30 * (grit - 0.5) * np.minimum(edge * 3 + more.get('stones', 0.0), 1) + more.get('stones', 0.0) * 0.18 * mid
    primer = step(0.50, 0.58, chip)
    color = mixed(color, np.array((0.47, 0.405, 0.36)) * (0.85 + 0.3 * small)[..., None], primer * 0.85)
    # Rust: from seams, sills and arches, breaking out of the open panel only in scabs.
    low = np.clip(1 - (p[..., 2] - more.get('foot', 34.0)) / 26.0, 0, 1)
    arch = np.zeros(field.a.shape)
    for x, z, radius in more.get('arches', ()):
        arch = np.maximum(arch, np.exp(-np.maximum(np.hypot(p[..., 0] - x, p[..., 2] - z) - radius, 0) / 5.0))
    amount = more.get('rust', 0.5)
    grown = 0.33 * small + 0.30 * mid + 0.15 * broad + 0.12 * grit + 0.27 * seam + 0.22 * edge + 0.20 * low * (0.5 + 0.7 * wet) + 0.24 * arch * (0.4 + 0.8 * wet) + 0.30 * (amount - 0.5)
    rust = step(0.71, 0.75, grown)
    halo = step(0.60, 0.72, grown) * (1 - rust)
    stain = run_down(rust * step(0.35, 0.6, small), field, 13.0) if more.get('hangs') else blur(rust, 1.4 / field.pixel)
    stain = np.clip(stain - rust, 0, 1) * (0.35 + 0.65 * noise(p, (1.4, 1.4, 30.0), seed + 5, 2))
    color = mixed(color, np.array((0.40, 0.255, 0.155)), np.clip(0.55 * halo + 0.62 * stain, 0, 0.75))
    thick = rust_color(field, seed)
    color = mixed(color, mixed(thick, thick * 0.5, step(0.80, 1.0, grown)), rust)
    rough = rough + (0.9 - rough) * np.maximum(rust, 0.5 * halo)
    color, rough, film = muddied(color, rough, field, stuff, seed)
    metal = np.zeros(field.a.shape)
    fine = 0.05 * halo - 0.07 * rust + 0.035 * rust * (grit - 0.5) - 0.02 * primer + 0.03 * film * (grit - 0.3) + 0.5 * (noise(p, 46, seed + 6, 2) - 0.5)
    return color, rough, metal, fine


def coat_iron(stuff, field, height):
    p, seed = field.points, float(np.sum(stuff.color * (7, 11, 13)) % 9)
    mid, small, grit = noise(p, 11, seed), noise(p, 2.6, seed + 1), noise(p, 0.8, seed + 2, 2)
    edge = spread(np.clip(field.rub, 0, 1), field, 0.8)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.75 + 0.5 * mid)[..., None]
    rust = step(0.55, 0.72, 0.42 * mid + 0.34 * small + 0.12 * grit + 0.30 * edge + 0.35 * (stuff.more.get('rust', 0.5) - 0.5) + 0.12)
    color = mixed(color, rust_color(field, seed) * 0.85, rust * 0.8)
    rough = 0.62 + 0.3 * rust + 0.08 * small
    color, rough, film = muddied(color, rough, field, stuff.but(sun=stuff.more.get('sun', 0.55)), seed)
    return color, rough, np.zeros(field.a.shape), 0.04 * (small - 0.5) + 0.05 * rust * (grit - 0.5)


def coat_rusted(stuff, field, height):
    """Bare steel rusted through: a wreck's panels. `bleach` how far the fire's heat has greyed it, `soot` a function of x, y, z."""
    p, seed = field.points, float(np.sum(stuff.color * (7, 11, 13)) % 9)
    broad, mid, small, grit = noise(p, 85, seed), noise(p, 17, seed + 1), noise(p, 3.2, seed + 2), noise(p, 0.8, seed + 3, 2)
    seam, edge = spread(np.clip(-height * 2.2, 0, 1), field, 1.4), spread(np.clip(field.rub, 0, 1), field, 1.0)
    color = rust_color(field, seed) * (0.86 + 0.40 * mid + 0.18 * (small - 0.5))[..., None]
    # What is left of the paint clings in islands, blistered at their rims.
    left = step(0.60, 0.64, 0.55 * mid + 0.30 * small + 0.25 * broad + 0.10 * grit - 0.25 * edge - 0.2 * seam) * stuff.more.get('paint', 0.0)
    ash = step(0.46, 0.80, 0.45 * broad + 0.40 * mid + 0.25 * small) * stuff.more.get('bleach', 0.0)
    color = mixed(color, np.array((0.40, 0.365, 0.335)) * (0.82 + 0.36 * small)[..., None], ash * 0.72)
    if stuff.more.get('was') is not None:
        color = mixed(color, np.asarray(stuff.more['was']) * (0.7 + 0.45 * small)[..., None], left * 0.85)
    flecks = step(0.68, 0.76, 0.5 * grit + 0.35 * small + 0.25 * mid)
    color = mixed(color, np.array((0.36, 0.205, 0.115)), flecks * 0.55)
    if stuff.more.get('soot'):
        dark = np.clip(stuff.more['soot'](p[..., 0], p[..., 1], p[..., 2]) * (0.45 + 0.9 * mid) + 0.25 * (small - 0.5), 0, 0.92)
        color = mixed(color, np.array((0.055, 0.050, 0.047)), dark)
    pale = edge * step(0.35, 0.7, small)
    color = mixed(color, color * 1.35 + 0.03, pale * 0.6)
    run = run_down(np.clip(seam * step(0.4, 0.7, small), 0, 1), field, 16.0) if stuff.more.get('hangs') else 0.0
    color = mixed(color, OLD_RUST * 0.8, np.clip(run * 0.4, 0, 1) * np.ones(field.a.shape))
    color, rough, film = muddied(color, np.full(field.a.shape, 0.9), field, stuff, seed)
    return color, rough, np.zeros(field.a.shape), 0.10 * (small - 0.5) + 0.07 * (grit - 0.5) - 0.05 * left + 1.0 * (noise(p, 38, seed + 6, 2) - 0.5)


def coat_chrome(stuff, field, height):
    p = field.points
    mid, small, grit = noise(p, 14, 3.1), noise(p, 2.2, 4.1), noise(p, 0.7, 5.1, 2)
    dull = stuff.more.get('dull', 0.0)
    # Nothing on a phone mirrors the surroundings: the ground, the dark horizon and the sky a bar shows are painted up its height.
    low, high = float(p[..., 2].min()), float(p[..., 2].max())
    up = (p[..., 2] - low) / max(high - low, 3.0) + 0.05 * (small - 0.5)
    mirror = np.interp(up, [0.0, 0.30, 0.42, 0.50, 0.58, 0.72, 1.0], [0.62, 0.92, 0.50, 0.46, 1.18, 1.42, 1.12])
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * ((0.90 + 0.18 * mid) * (mirror + (1 - mirror) * 0.7 * dull))[..., None]
    pits = step(0.76, 0.84, 0.26 * grit + 0.34 * small + 0.46 * mid + 0.22 * np.clip(field.crevice, 0, 1) + 0.10 * stuff.more.get('worn', 0.0))
    color = mixed(color, rust_color(field, 2.0), pits * 0.85)
    rough = 0.24 + 0.3 * dull + 0.18 * small + 0.45 * pits
    color, rough, _ = muddied(color, rough, field, stuff.but(sun=0.35), 2.0)
    return color, rough, np.full(field.a.shape, 0.5), -0.03 * pits


def coat_moulded(stuff, field, height):
    p = field.points
    mid, small = noise(p, 12, 6.1), noise(p, 2.0, 7.1)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.85 + 0.25 * mid)[..., None]
    pale = spread(np.clip(field.rub, 0, 1), field, 0.7)
    color = mixed(color, color * 1.5 + 0.04, pale * 0.5)
    dust = np.clip(stuff.more.get('dusty', 0.25) * (0.35 + 0.8 * mid) + 0.4 * np.clip(field.crevice, 0, 1), 0, 0.8)
    return mixed(color, MUD * 0.85, dust * 0.6), 0.58 + 0.25 * dust, np.zeros(field.a.shape), 0.02 * (small - 0.5)


def coat_seal(stuff, field, height):
    small = noise(field.points, 2.4, 8.1)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.8 + 0.4 * small)[..., None]
    return mixed(color, MUD * 0.7, 0.18 * small), np.full(field.a.shape, 0.75), np.zeros(field.a.shape), np.zeros(field.a.shape)


def coat_vinyl(stuff, field, height):
    """Pleated seat covering (the pleats are the chart's own ribs): faded on top, split at its edges to the foam."""
    p = field.points
    mid, small, grit = noise(p, 16, 9.1), noise(p, 2.6, 10.1), noise(p, 0.7, 11.1, 2)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.72 + 0.45 * mid)[..., None]
    edge = spread(np.clip(field.rub, 0, 1), field, 2.0)
    split = step(0.80, 0.84, 0.45 * mid + 0.30 * small + 0.12 * grit + 0.34 * edge)
    color = mixed(color, np.array((0.56, 0.48, 0.34)) * (0.8 + 0.3 * grit)[..., None], split * 0.9)
    return mixed(color, MUD * 0.8, 0.22 * mid), 0.5 + 0.4 * split, np.zeros(field.a.shape), -0.25 * split


def coat_lamp(stuff, field, height):
    """A silvered bowl seen through its fluted glass: bright round its rim, dark at the bulb's hole."""
    reach = np.hypot(field.a, field.b)
    reach = reach / max(float(np.abs(field.a).max()) - 4 * field.pixel, 1e-6)
    flutes = 0.5 + 0.5 * np.cos(field.a * 2 * np.pi / 1.5)
    up = np.clip(field.b / max(float(np.abs(field.b).max()), 1e-6), -1, 1)
    # A bowl shows the ground in its upper half and the sky in its lower.
    tone = 0.20 + 0.34 * step(0.15, -0.35, up + 0.12 * (flutes - 0.5)) + 0.14 * step(0.80, 0.98, reach) - 0.30 * step(0.30, 0.18, reach) + 0.12 * (flutes - 0.5)
    color = np.clip(tone, 0.03, 1)[..., None] * stuff.color / 0.73
    small = noise(field.points, 2.0, 12.1)
    color = mixed(color, MUD * 0.8, 0.06 + 0.20 * small * step(0.2, -0.8, up))
    return color, 0.14 + 0.16 * small, np.full(field.a.shape, 0.3), 0.05 * flutes


def coat_glasswork(stuff, field, height):
    """Coloured lens glass: ribbed, darker in the ribs, dusty."""
    p = field.points
    small = noise(p, 1.6, 13.1)
    ribs = 0.5 + 0.5 * np.cos(field.b * 2 * np.pi / 1.3)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.62 + 0.55 * ribs)[..., None]
    return mixed(color, MUD, 0.10 + 0.22 * small), 0.20 + 0.2 * small, np.zeros(field.a.shape), 0.05 * ribs


def coat_plate(stuff, field, height):
    p = field.points
    mid, small = noise(p, 7, 14.1), noise(p, 1.3, 15.1)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.85 + 0.2 * mid)[..., None]
    rust = step(0.66, 0.70, 0.5 * mid + 0.4 * small + 0.25 * np.clip(field.rub, 0, 1))
    return mixed(mixed(color, rust_color(field, 5.0), rust), MUD, 0.15 + 0.25 * mid), 0.55 + 0.3 * rust, np.zeros(field.a.shape), -0.03 * rust


def coat_void(stuff, field, height):
    return np.broadcast_to(stuff.color, field.a.shape + (3,)).copy(), np.full(field.a.shape, 0.95), np.zeros(field.a.shape), np.zeros(field.a.shape)


def coat_tyre(stuff, field, height):
    """Rubber gone grey, earth packed into the tread (what lies deeper than its blocks) and dried on the walls."""
    p = field.points
    small, grit = noise(p, 4.0, 16.1), noise(p, 0.9, 17.1, 2)
    deep = np.clip(field.crevice * 0.9 + np.clip(-height * 0.7, 0, 1) + stuff.more.get('packed', 0.0), 0, 1)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * (0.78 + 0.4 * small)[..., None]
    earth = np.clip(deep * (0.45 + 0.7 * small) + stuff.more.get('dirty', 0.35) * step(0.35, 0.85, small) + 0.15 * (grit - 0.5), 0, 0.9)
    color = mixed(color, MUD * (0.68 + 0.4 * grit)[..., None], earth)
    pale = spread(np.clip(field.rub, 0, 1), field, 0.8)
    color = mixed(color, color * 1.3 + 0.03, pale * 0.5)
    return color, 0.82 + 0.12 * earth, np.zeros(field.a.shape), 0.05 * (grit - 0.5) * earth


def coat_planks(stuff, field, height):
    """Weathered softwood, its grain along the chart's a (or b, with `upright`): silvered, dark at its joints, earth in its grain."""
    along, over = (field.b, field.a) if stuff.more.get('upright') else (field.a, field.b)
    row = np.floor((over - stuff.more.get('first', 0.0)) / stuff.more.get('board', 14.0))
    q = np.stack([along + row * 137.0, over + row * 53.0, row * 29.0], -1)
    scan = scanned('Planks023A', along + row * 41, over * 1.7 + row * 23, 120.0).mean(-1)
    fibre, mid = noise(q, (22.0, 0.55, 9.0), 1.0, 3), noise(q, (60.0, 14.0, 9.0), 2.0)
    tone = 0.62 + 0.55 * fibre + 0.25 * (mid - 0.5) + 0.8 * (scan - scan.mean()) + 0.20 * (np.sin(row * 12.9898) * 43758.5453 % 1.0 - 0.5)
    color = np.broadcast_to(stuff.color, field.a.shape + (3,)) * tone[..., None]
    crack = step(0.80, 0.90, noise(q, (30.0, 0.5, 9.0), 3.0, 2))
    color = mixed(color, np.array((0.10, 0.085, 0.07)), crack * 0.75)
    if stuff.more.get('was') is not None:
        # Paint wears off with the grain: thin lines first, then along whole streaks.
        left = step(0.37, 0.54, 0.42 * noise(q, (34.0, 0.9, 9.0), 4.0, 2) + 0.38 * noise(q, (46.0, 5.0, 9.0), 5.0, 2) + 0.30 * fibre)
        color = mixed(color, np.asarray(stuff.more['was']) * (0.78 + 0.34 * fibre + 0.24 * (mid - 0.5))[..., None], left * 0.88)
    color = mixed(color, MUD * 0.8, np.clip(0.30 * step(0.4, 0.9, mid) + 0.45 * np.clip(field.crevice, 0, 1), 0, 0.7))
    return color, np.full(field.a.shape, 0.86), np.zeros(field.a.shape), 0.10 * (fibre - 0.5) - 0.12 * crack


COATS = {'enamel': coat_enamel, 'iron': coat_iron, 'rusted': coat_rusted, 'chrome': coat_chrome, 'moulded': coat_moulded, 'seal': coat_seal, 'vinyl': coat_vinyl, 'lamp': coat_lamp,
         'glasswork': coat_glasswork, 'plate': coat_plate, 'void': coat_void, 'tyre': coat_tyre, 'planks': coat_planks}


def pack(sizes, side):
    """
    Rectangles (width, height) into a square; None when they do not fit. A body's few great panels leave holes beside
    them that rows would waste, so every free rectangle is kept and each piece goes where it leaves the narrowest strip.
    """
    free, out = [(0, 0, side, side)], [None] * len(sizes)
    for index in sorted(range(len(sizes)), key=lambda i: (-sizes[i][0] * sizes[i][1], i)):
        w, h = sizes[index]
        fits = [(min(fw - w, fh - h), max(fw - w, fh - h), y, x) for x, y, fw, fh in free if fw >= w and fh >= h]
        if not fits:
            return None
        _, _, y, x = min(fits)
        out[index] = (x, y)
        parts = []
        for fx, fy, fw, fh in free:
            if x >= fx + fw or x + w <= fx or y >= fy + fh or y + h <= fy:
                parts.append((fx, fy, fw, fh))
                continue
            parts += [(fx, fy, x - fx, fh)] if x > fx else []
            parts += [(x + w, fy, fx + fw - x - w, fh)] if x + w < fx + fw else []
            parts += [(fx, fy, fw, y - fy)] if y > fy else []
            parts += [(fx, y + h, fw, fy + fh - y - h)] if y + h < fy + fh else []
        if not parts:
            free = []
            continue
        parts = np.array(sorted(set(parts)))
        low, high = parts[:, :2], parts[:, :2] + parts[:, 2:]
        within = (low[:, None] >= low[None]).all(2) & (high[:, None] <= high[None]).all(2)
        np.fill_diagonal(within, False)
        free = [tuple(int(v) for v in r) for r in parts[~within.any(1)]]
    return out


class VehicleSheet(Sheet):
    """The modeller's sheet, painted with the coats above; its panes laid over the shared glass picture and not over it."""

    def __init__(self, *args):
        plain, craft.pack = craft.pack, pack
        try:
            super().__init__(*args)
        finally:
            craft.pack = plain

    def bake(self, directions=48):
        plain = craft.surface
        craft.surface = lambda stuff, field, height: COATS[stuff.kind](stuff, field, height) if stuff.kind in COATS else plain(stuff, field, height)
        try:
            super().bake(directions)
        finally:
            craft.surface = plain
        for model in self.models:
            points, normals, uv, glass = self.meshes[model.name]
            if glass.any():
                uv[glass] = np.concatenate([p.pane for p in model.parts if p.glass])
        return self

    def save_maps(self, folder, name):
        """The three pictures the scans' importer reads: colour (its shade already laid in), shade and roughness, the normals (green up)."""
        textures = os.path.join(folder, 'textures')
        os.makedirs(textures, exist_ok=True)

        def write(values, kind):
            Image.fromarray((np.clip(values, 0, 1) * 255 + 0.5).astype(np.uint8)).save(os.path.join(textures, '%s_%s_2k.jpg' % (name, kind)), quality=95, subsampling=0)
        write(self.color, 'diff')
        write(np.stack([np.ones_like(self.rough), self.rough, np.zeros_like(self.rough)], -1), 'arm')
        write(self.normal * [0.5, -0.5, 0.5] + 0.5, 'nor_gl')


# ---------------------------------------------------------------------------------------------------------------------
# The model.

class Vehicle(Model):
    def panel(self, points, flat, chart, out, keep=None, group=None, crease=42.0):
        """A grid of quads, points[row, column] at flat[row, column] on the chart, facing `out` on the whole."""
        points, flat = np.asarray(points, float), np.asarray(flat, float)
        keep = np.ones((points.shape[0] - 1, points.shape[1] - 1), bool) if keep is None else keep
        if not keep.any():
            return
        cut = lambda g: (g[:-1, :-1][keep], g[1:, :-1][keep], g[1:, 1:][keep], g[:-1, 1:][keep])  # noqa: E731
        a, b, c, d = cut(points)
        ua, ub, uc, ud = cut(flat)
        out = np.broadcast_to(np.asarray(out, float), (points.shape[0] - 1, points.shape[1] - 1, 3))[keep]
        turned = ((np.cross(b - a, c - a) + np.cross(c - a, d - a)) * out).sum() < 0
        order = [0, 2, 1] if turned else [0, 1, 2]
        triangles = np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)])[:, order]
        uv = np.concatenate([np.stack([ua, ub, uc], 1), np.stack([ua, uc, ud], 1)])[:, order]
        self._put(triangles, uv, chart, crease, self._group() if group is None else group)

    def skin(self, points, stuff, out, keep=None, scale=1.0, group=None, crease=42.0):
        """The same with a chart of its own, laid out by the grid's lengths: a down its rows, b across its columns."""
        points = np.asarray(points, float)
        a = np.r_[0, np.cumsum(np.linalg.norm(np.diff(points, axis=0), axis=2).mean(1))]
        b = np.r_[0, np.cumsum(np.linalg.norm(np.diff(points, axis=1), axis=2).mean(0))]
        chart = self.chart((0, 0), (max(a[-1], 0.5), max(b[-1], 0.5)), stuff, scale)
        self.panel(points, np.stack(np.broadcast_arrays(a[:, None], b[None]), -1), chart, out, keep, group, crease)
        return chart

    def across(self, low, high, stuff, scale=1.0):
        """A chart that crosses the middle: its a is y, so the reflected half takes the other side of it."""
        chart = self.chart((-high[0], low[1]), high, stuff, scale)
        chart.whole = True
        return chart

    def pane(self, points, corner, size, out):
        """A sheet of glass, points[row, column], over a part of the glass picture (corner and size as shares of it)."""
        points = np.asarray(points, float)
        rows, columns = points.shape[:2]
        if getattr(self, 'clear', None) is None:
            self.clear = self.chart((0, 0), (0.5, 0.5), DARK, 0.1)
        u, v = np.meshgrid(np.linspace(0, 1, rows), np.linspace(0, 1, columns), indexing='ij')
        flat = np.stack([corner[0] + u * size[0], corner[1] + (1 - v) * size[1]], -1)
        first = len(self.parts)
        self.panel(points, flat, self.clear, out)
        for part in self.parts[first:]:
            part.glass, part.pane, part.uv, part.baked = True, part.uv.copy(), np.zeros_like(part.uv), False

    def reflect(self, mark, until=None):
        """The other half: what was made since the mark, seen in the vehicle's middle plane."""
        for part in self.parts[mark:until]:
            uv = part.uv[:, [0, 2, 1]].copy()
            whole = getattr(part.chart, 'whole', False)
            if whole:
                uv[..., 0] *= -1
            twin = Part((part.points * [1.0, -1.0, 1.0])[:, [0, 2, 1]], uv, part.chart, part.crease, part.glass, part.group, whole)
            if part.glass:
                twin.pane = part.pane[:, [0, 2, 1]]
            self.parts.append(twin)

    def slab(self, center, half, stuff, bevel=0.0, turn=None, scale=1.0, faces=None):
        """A box about its middle, turned; `faces` picks the sides worth drawing (letters of fblrtu: front, back, left, right, top, under)."""
        center, half = np.asarray(center, float), np.asarray(half, float)
        mark = self.mark()
        if bevel > 0:
            # Run along its longest side, so the rims and walls are its shorter ones.
            made = self.box(-half, half, stuff, bevel, axis='xyz'[int(np.argmax(half))], scale=scale)
        else:
            made = None
            group = self._group()
            for index, letter in enumerate('bflrut'):
                if faces is not None and letter not in faces:
                    continue
                axis, sign = index // 2, 1.0 if index % 2 else -1.0
                a, b = [k for k in range(3) if k != axis]
                grid = np.zeros((2, 2, 3))
                grid[..., axis] = sign * half[axis]
                grid[..., a] = np.array([[-half[a]], [half[a]]])
                grid[..., b] = np.array([[-half[b], half[b]]])
                out = np.zeros(3)
                out[axis] = sign
                self.skin(grid, stuff, out, scale=scale, group=group, crease=30.0)
        self.place(mark, turn, center)
        return made


def spun(turn, about):
    """A turn about a point, for Vehicle.warp."""
    about = np.asarray(about, float)
    return lambda p: (p - about) @ np.asarray(turn).T + about


# ---------------------------------------------------------------------------------------------------------------------
# A car's body.

def unrolled(block, axis, straight):
    """A chart's way along a wall, points[station, row]: the coordinate itself along its straight stations, the true length round the corners beyond."""
    out = block[..., axis].copy()
    first, last = np.nonzero(straight)[0][[0, -1]]
    sign = np.sign(out[last].mean() - out[first].mean()) or 1.0
    steps = np.linalg.norm(np.diff(block[..., :2], axis=0), axis=2)
    for i in range(last + 1, len(out)):
        out[i] = out[i - 1] + sign * steps[i - 1]
    for i in range(first - 1, -1, -1):
        out[i] = out[i + 1] - sign * steps[i]
    return out


def climbed(block, first):
    """A chart's way up a wall, points[station, row]: the height itself, and from row `first`, where the wall rounds over to the deck, the true length."""
    up = block[..., 2].copy()
    steps = np.linalg.norm(np.diff(block, axis=1), axis=2)
    for j in range(first, block.shape[1]):
        up[:, j] = up[:, j - 1] + steps[:, j - 1]
    return up


def arch_floor(x, arches, sill):
    """The body's lower edge over x: the sill, or a wheel arch's curve."""
    floor = np.full(np.shape(x), float(sill))
    for center, middle, radius in arches:
        inside = np.abs(x - center) < radius
        rise = middle + np.sqrt(np.maximum(radius ** 2 - (x - center) ** 2, 0))
        floor = np.where(inside, np.maximum(floor, rise), floor)
    return floor


def arch_gap(x, z, arches):
    """How far (cm) a point lies outside the nearest arch's edge."""
    gap = np.full(np.broadcast(x, z).shape, 1e3)
    for center, middle, radius in arches:
        gap = np.minimum(gap, np.hypot(x - center, z - middle) - radius)
    return gap


def arch_stations(arch, sill, count=15):
    """Columns round an arch, closest where its edge is steepest."""
    center, middle, radius = arch
    reach = np.sqrt(radius ** 2 - (sill - middle) ** 2)
    return [center - reach * np.cos(a) for a in np.linspace(0, np.pi, count)]


class Hull:
    """
    A body's skin from tail to nose along one side and round both ends to the middle: `stations` along x between the
    corners, `across` the ends' columns as shares of the breadth, `rows` heights, `width(z)` half the body's breadth,
    `taper(x)` its share there, `deck(x)` the shoulder's height, `lean_nose(z)` and `lean_tail(z)` how far the ends stand
    back at a height. `shoulder` the rounding on to the deck: (inset, drop) pairs.
    """

    def __init__(self, tail, nose, stations, across, rows, width, taper, deck, arches, sill, lean_nose=lambda z: 0 * z, lean_tail=lambda z: 0 * z, corner=8.0, front_low=None,
                 back_low=None, shoulder=((0.0, -4.5), (0.6, -2.3), (2.2, -0.6), (4.5, 0.0)), flare=2.4):
        self.tail, self.nose, self.corner, self.arches, self.sill = tail, nose, corner, arches, sill
        turns = np.radians([22.5, 45.0, 67.5])
        # A station: its kind, its x or its share of the breadth, how far round the corner.
        plan = [('back', f, 0) for f in across] + [('back turn', 0, a) for a in turns[::-1]] + [('side', x, 0) for x in [tail + corner] + list(stations) + [nose - corner]] \
            + [('front turn', 0, a) for a in turns] + [('front', f, 0) for f in across[::-1]]
        self.plan, self.kinds = plan, np.array([p[0] for p in plan])
        heights = [('row', z) for z in rows] + [('shoulder', s) for s in shoulder]
        self.points = np.zeros((len(plan), len(heights), 3))
        for i, (kind, value, angle) in enumerate(plan):
            for j, (what, amount) in enumerate(heights):
                here = {'back': tail, 'back turn': tail + corner * (1 - np.sin(angle)), 'front turn': nose - corner * (1 - np.sin(angle)), 'front': nose}.get(kind, value)
                top, inset = deck(here), 0.0
                if what == 'row':
                    # Rows above the last fixed one are squeezed under the shoulder where the deck falls.
                    z = min(amount, top + shoulder[0][1] - 0.5 - 0.4 * (rows[-1] - amount))
                else:
                    inset, drop = amount
                    z = top + drop
                low = float(arch_floor(np.array(here), arches, sill)) if kind == 'side' else (front_low if kind.startswith('front') else back_low) or sill
                z = max(z, low)
                half = float(width(z)) * float(taper(here)) - inset
                front_x, back_x, round_ = nose - lean_nose(z) - inset, tail + lean_tail(z) + inset, max(corner - inset, 0.5)
                if kind == 'side':
                    # The ends' lean fades in over the last 40 cm.
                    x = value - lean_nose(z) * step(nose - 48.0, nose - corner, value) + lean_tail(z) * step(tail + 48.0, tail + corner, value) * (value < nose - 60.0)
                    y = half
                elif kind in ('front', 'back'):
                    x, y = front_x if kind == 'front' else back_x, value * (half - round_)
                else:
                    x = front_x - round_ * (1 - np.sin(angle)) if kind == 'front turn' else back_x + round_ * (1 - np.sin(angle))
                    y = half - round_ * (1 - np.cos(angle))
                self.points[i, j] = x, y, z
        # The arches' lips stand out a little.
        gap = arch_gap(self.points[..., 0], self.points[..., 2], arches)
        side = self.kinds == 'side'
        self.points[side, :, 1] += (flare * np.exp(-np.maximum(gap, 0) ** 2 / 45.0))[side]
        self.rim, self.rows = self.points[:, -1], len(rows)

    def draw(self, model, stuff, keep=lambda face, p: True, ends=None, low=None):
        """The skin's faces where keep(face, middle of the face) holds. Gives back its charts: .side (a = x, b = z), .front and .back (a = y, b = z)."""
        points = self.points
        middle = (points[:-1, :-1] + points[1:, 1:]) / 2
        half = len(self.kinds) - 1
        faces = np.array(['back' if self.kinds[i].startswith('back') and self.kinds[i + 1] != 'side' else 'front' if self.kinds[i + 1].startswith('front') and self.kinds[i] != 'side'
                          else 'side' for i in range(half)])
        kept = np.array([[bool(keep(faces[i], middle[i, j])) for j in range(middle.shape[1])] for i in range(half)])
        group, charts = model._group(), {}
        for face, out in (('back', [-1.0, 0.3, 0.2]), ('side', [0.0, 1.0, 0.2]), ('front', [1.0, 0.3, 0.2])):
            rows = np.nonzero(faces == face)[0]
            block = points[rows[0]:rows[-1] + 2]
            here = kept[rows[0]:rows[-1] + 1]
            if not here.any():
                charts[face] = None
                continue
            straight = self.kinds[rows[0]:rows[-1] + 2] == face
            flat = np.stack([unrolled(block, 0 if face == 'side' else 1, straight), climbed(block, self.rows)], -1)
            used = np.zeros(block.shape[:2], bool)
            for dr in (0, 1):
                for dc in (0, 1):
                    used[dr:dr + here.shape[0], dc:dc + here.shape[1]] |= here
            lowest, highest = flat[used].min(0) - 0.5, flat[used].max(0) + 0.5
            chart = model.chart(lowest, highest, stuff) if face == 'side' else model.across(lowest, highest, ends or stuff)
            model.panel(block, flat, chart, out, here, group)
            charts[face] = chart
        self.group = group
        return Faces(**charts)

    def deck(self, model, stuff, low, high, columns, height, scale=1.0, joined=True):
        """The top between two x, from the shoulder in to the middle: height(x, share of the breadth) over the shoulder's. Its chart: a = y, b = x."""
        rim = self.rim
        side = [i for i, kind in enumerate(self.kinds) if low - 0.1 <= rim[i, 0] <= high + 0.1 and kind in ('side', 'front turn', 'back turn')]
        ends = [i for i, kind in enumerate(self.kinds) if kind in ('front', 'back') and low - 0.1 <= rim[i, 0] <= high + 0.1 and abs(self.plan[i][1] - max(columns)) < 1e-6]
        rows = sorted(side + ends, key=lambda i: rim[i, 0])
        points = np.array([[(rim[i, 0], rim[i, 1] * share / max(columns), rim[i, 2] + height(rim[i, 0], share)) for share in columns] for i in rows])
        flat = points[..., [1, 0]]
        inner = flat[..., 0].min()
        lowest, highest = flat.reshape(-1, 2).min(0) - 0.5, flat.reshape(-1, 2).max(0) + 0.5
        # A strip along each side needs no chart across the middle.
        chart = model.across(lowest, highest, stuff, scale) if inner < 1.0 else model.chart(lowest, highest, stuff, scale)
        model.panel(points, flat, chart, [0.0, 0.0, 1.0], group=self.group if joined else None)
        return chart

    def underside(self, model, depth=34.0, stuff=UNDER, lip=None):
        """The sill turned in under the body, the wheel wells' dark shells and, in `lip`'s stuff, a rolled edge round each arch."""
        side = np.nonzero(self.kinds == 'side')[0]
        edge = self.points[side, 0]
        model.skin(np.stack([edge, edge - [0.0, 3.5, 0.0]], 1), stuff, [0.0, 0.0, -1.0], scale=0.3)
        for center, middle, radius in self.arches:
            # From just under the sill, over the wheel.
            foot = np.arcsin(np.clip((self.sill - 0.5 - middle) / (radius + 1.5), -1, 1))
            turn = np.linspace(foot, np.pi - foot, 13)
            curve = np.stack([center + (radius + 1.5) * np.cos(turn), np.zeros(13), middle + (radius + 1.5) * np.sin(turn)], -1)
            outer = float(np.interp(center, edge[:, 0], edge[:, 1])) - 3.0
            rows = np.stack([curve + [0.0, outer, 0.0], curve + [0.0, outer - depth, 0.0]])
            model.skin(rows, stuff, np.array([center, 0.0, middle]) - (curve[:-1] + curve[1:])[None] / 2, scale=0.3)
            back = np.stack([rows[1], np.broadcast_to([center, outer - depth, middle], rows[1].shape)])
            model.skin(back, stuff, [0.0, 1.0, 0.0], scale=0.3)
            if lip is not None:
                foot = np.arcsin(np.clip((self.sill - middle) / radius, -1, 1))
                turn = np.linspace(foot, np.pi - foot, 15)
                # The body draws in toward its sill, and the lip with it.
                face = np.interp(center + radius * np.cos(turn), edge[:, 0], edge[:, 1])
                bands = []
                for reach, stand in ((3.2, -0.6), (2.6, 1.0), (0.2, 1.4), (-0.8, 0.7), (-0.8, -4.0)):
                    x, z = center + (radius + reach) * np.cos(turn), middle + (radius + reach) * np.sin(turn)
                    bands.append(np.stack([x, face + stand, np.maximum(z, self.sill)], -1))
                model.skin(np.stack(bands, 1), lip, [0.0, 1.0, 0.0], scale=0.8, crease=55.0)


class Glasshouse:
    """
    What stands on the belt: a ring of pillars up to the roof, its windows cut out, sealed, glazed and lined, and the roof.
    Each ring (low, high): the nose's x at the middle, its bow, half the breadth, the front corners' radius, the back's x,
    the back corners' radius. `sides` the side windows as shares of the side's length.
    """

    def __init__(self, low, high, low_z, high_z, bulge=1.5, sides=((0.055, 0.87),), front=0.93, back=0.86, sill=0.085, head=0.885):
        self.low, self.high, self.low_z, self.high_z, self.bulge = low, high, low_z, high_z, bulge
        seam = 0.022
        self.front = [0.0, front * 0.38, front * 0.75, front, front + seam]
        self.side, self.windows = [], []
        for start, end in sides:
            self.windows.append((len(self.side) + 1, len(self.side) + 4))
            self.side += [start - seam, start, start + (end - start) * 0.36, start + (end - start) * 0.7, end, end + seam]
        self.back = [back + seam, back, back * 0.55, 0.0]
        self.levels = [0.0, sill - 0.03, sill, 0.3, 0.6, head, head + 0.03, 1.0]

    def ring(self, spec, inset=0.0):
        nose, bow, half, front_round, tail, back_round = spec
        nose, half, tail = nose - inset, half - inset, tail + inset
        wide = half - front_round
        points = [(nose - bow * share ** 2, wide * share) for share in self.front]
        corner = np.array([nose - bow - front_round, wide])
        points += [tuple(corner + front_round * np.array([np.sin(angle), np.cos(angle)])) for angle in np.radians([67.5, 45, 22.5])]
        start, end = corner[0], tail + back_round
        points += [(start + (end - start) * share, half) for share in self.side]
        points += [(end - back_round * np.sin(angle), half - back_round * (1 - np.cos(angle))) for angle in np.radians([22.5, 45, 67.5])]
        points += [(tail, (half - back_round) * share) for share in self.back]
        return np.array(points)

    def wall(self, inset):
        low, high = self.ring(self.low, inset), self.ring(self.high, inset)
        rows = []
        for level in self.levels:
            flat = low + (high - low) * level
            swell = 1.0 + self.bulge / 80.0 * np.sin(np.pi * level)
            rows.append(np.column_stack([flat[:, 0], flat[:, 1] * swell, np.full(len(low), self.low_z + (self.high_z - self.low_z) * level)]))
        return np.array(rows).transpose(1, 0, 2)

    def draw(self, model, stuff, roof, glazed, lining=LINING, seal=RUBBER, gutter=True):
        """`glazed` maps front, side and back to the part of the glass picture each wears; one left out has no glass. Gives back .front, .side, .back, .roof."""
        front, side, back = len(self.front), len(self.side), len(self.back)
        outer, inner, glass = self.wall(0.0), self.wall(4.0), self.wall(1.6)
        first_side = front + 3
        first_back = first_side + side + 3
        openings = [('front', 0, 3)] + [('side', first_side + a, first_side + b) for a, b in self.windows] + [('back', first_back + 1, first_back + 3)]
        hole = np.zeros((len(outer) - 1, len(self.levels) - 1), bool)
        frame = np.zeros_like(hole)
        for _, low, high in openings:
            hole[low:high, 2:5] = True
        for _, low, high in openings:
            frame[max(low - 1, 0):high + 1, 1:6] = True
        frame &= ~hole
        place = np.arange(len(outer) - 1)
        group, charts = model._group(), {}
        for face, chosen, out in (('front', place < front + 1, [1.0, 0.2, 0.1]), ('side', (place >= front + 1) & (place < first_back - 2), [0.0, 1.0, 0.1]), ('back', place >= first_back - 2, [-1.0, 0.2, 0.1])):
            rows = np.nonzero(chosen)[0]
            block, here = outer[rows[0]:rows[-1] + 2], slice(rows[0], rows[-1] + 1)
            stations = np.arange(rows[0], rows[-1] + 2)
            straight = {'front': stations < front, 'side': (stations >= first_side) & (stations < first_side + side), 'back': stations >= first_back}[face]
            flat = np.stack([unrolled(block, 0 if face == 'side' else 1, straight), block[..., 2]], -1)
            lowest, highest = flat.reshape(-1, 2).min(0) - 0.5, flat.reshape(-1, 2).max(0) + 0.5
            charts[face] = model.chart(lowest, highest, stuff) if face == 'side' else model.across(lowest, highest, stuff)
            model.panel(block, flat, charts[face], out, ~hole[here] & ~frame[here], group)
            model.skin(block, seal, out, frame[here], scale=0.35, group=group)
            model.skin(inner[rows[0]:rows[-1] + 2], lining, -np.array(out), ~hole[here], scale=0.35)
        for name, low, high in openings:
            # The reveal round each opening, from the skin in to the lining, and the pane set in it.
            loop = [(low, j) for j in range(2, 6)] + [(i, 5) for i in range(low + 1, high + 1)] + [(high, j) for j in range(4, 1, -1)] + [(i, 2) for i in range(high - 1, low - 1, -1)]
            if name in ('front', 'back'):
                # The half's edge at the middle has no reveal: the other half carries on.
                loop = [(i, 2) for i in range(low, high + 1)] + [(high, j) for j in range(3, 6)] + [(i, 5) for i in range(high - 1, low - 1, -1)] if name == 'front' else \
                    [(i, 2) for i in range(high, low - 1, -1)] + [(low, j) for j in range(3, 6)] + [(i, 5) for i in range(low + 1, high + 1)]
            edge = np.array([[outer[i, j], inner[i, j]] for i, j in loop])
            middle = outer[low:high + 1, 2:6].reshape(-1, 3).mean(0) * ([1, 0, 1] if name != 'side' else [1, 1, 1])
            model.skin(edge, seal, middle - (edge[:-1, :-1] + edge[1:, 1:]) / 2, scale=0.35)
            if name in glazed:
                sheet = glass[low:high + 1, 2:6]
                model.pane(sheet if name != 'back' else sheet[::-1], glazed[name][:2], glazed[name][2:], {'front': [1.0, 0.0, 0.4], 'side': [0.0, 1.0, 0.1], 'back': [-1.0, 0.0, 0.1]}[name])
        # The roof: the ring drawn in to the middle line over a rounded edge, a rain gutter's lip along its foot.
        top = outer[:, -1]
        middle_x = (self.high[0] + self.high[4]) / 2
        steps = [(0.0, 0.0), (-0.016, 0.6), (-0.016, 1.9), (0.012, 2.1), (0.03, 4.4), (0.08, 5.8), (0.2, 7.2), (0.5, 8.6), (0.8, 9.2), (1.0, 9.4)]
        if not gutter:
            steps = [steps[0]] + [(0.0, 2.0)] + steps[4:]
        shell = np.array([np.column_stack([top[:, 0] + (middle_x - top[:, 0]) * share, top[:, 1] * (1 - share), top[:, 2] + rise]) for share, rise in steps])
        # On the chart each station lies as far out as the way over the roof's rounded edge is long.
        reach = np.zeros(shell.shape[:2])
        reach[:-1] = np.cumsum(np.linalg.norm(np.diff(shell, axis=0), axis=2)[::-1], 0)[::-1]
        spoke = top[:, :2] - [middle_x, 0.0]
        spoke /= np.linalg.norm(spoke, axis=1, keepdims=True)
        flat = (reach[..., None] * spoke[None] + [middle_x, 0.0])[..., [1, 0]]
        charts['roof'] = model.across(flat.reshape(-1, 2).min(0) - 0.5, flat.reshape(-1, 2).max(0) + 0.5, roof)
        model.panel(shell, flat, charts['roof'], [0.0, 0.0, 1.0], group=group, crease=38.0)
        under = inner[:, -1]
        model.skin(np.array([under, np.column_stack([np.full(len(under), middle_x), under[:, 1] * 0, under[:, 2] + 2.0])]), lining, [0.0, 0.0, -1.0], scale=0.3)
        return Faces(**charts)


# ---------------------------------------------------------------------------------------------------------------------
# Parts.

def bumper(model, path, low, high, stuff=CHROME, scale=0.9):
    """A pressed bar along a plan path from the middle round the corner: (height share, how far it stands out) up its face."""
    path = np.asarray(path, float)
    along = np.gradient(path, axis=0)
    along /= np.linalg.norm(along, axis=1, keepdims=True)
    out = np.column_stack([along[:, 1], -along[:, 0]])
    out = -out if (out[0] * path[0]).sum() < 0 else out
    face = [(0.0, -3.0), (0.0, 0.0), (0.12, 1.5), (0.36, 1.7), (0.44, 0.6), (0.56, 0.6), (0.64, 1.7), (0.88, 1.5), (1.0, 0.0), (1.0, -3.0)]
    points = np.array([[np.r_[p + n * stand, low + (high - low) * share] for share, stand in face] for p, n in zip(path, out)])
    # Up its face by the way over its folds, or the sheet would be drawn out along its lips.
    up = np.r_[0, np.cumsum(np.hypot(*np.diff(np.array(face) * [high - low, 1.0], axis=0).T))]
    flat = np.stack(np.broadcast_arrays(np.r_[0, np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))][:, None], up[None]), -1)
    chart = model.across((0, -0.5), (flat[-1, 0, 0] + 0.5, up[-1] + 0.5), stuff, scale * 0.85)
    toward = (out[:-1] + out[1:]) / 2
    model.panel(points, flat, chart, np.column_stack([toward, np.zeros(len(toward))])[:, None], crease=38.0)
    back = np.array([[np.r_[p - n * 3.0, low], np.r_[p - n * 3.0, high]] for p, n in zip(path, out)])
    model.skin(back, UNDER, -np.column_stack([toward, np.zeros(len(toward))])[:, None], scale=0.3)
    return chart


def round_lamp(model, at, radius, axis=(1.0, 0.0, 0.0), sides=18, rim=CHROME, deep=0.62):
    """A round headlamp: a bright rim, the silvered bowl sunk behind it, its bulb's cap."""
    r = radius
    model.lathe(at, axis, [(-deep * r, r * 1.02), (0.16 * r, r * 1.16), (0.28 * r, r * 1.08), (0.28 * r, r), (0.0, r * 0.97)], sides, rim, crease=50.0)
    # Shallow enough for each ring of it to lie on one flat chart, which its silvering is painted across.
    model.lathe(at, axis, [(0.0, r * 0.97), (-0.12 * r, r * 0.72), (-0.21 * r, r * 0.38), (-0.24 * r, 0.0)], sides, LAMP, crease=70.0)
    model.lathe(at, axis, [(-0.22 * r, r * 0.2), (-0.04 * r, r * 0.18), (0.0, 0.0)], 8, CHROME, scale=0.6)


def leaf_spring(model, x, y, z, reach, rise, leaves=3, width=6.0, stuff=UNDER):
    """Leaves bowed down to the axle at x, each shorter than the one over it."""
    for leaf in range(leaves):
        far = reach * (1 - 0.24 * leaf)
        bend = np.linspace(-1, 1, 7)
        top = np.stack([x + far * bend, np.full(7, y), z - leaf * 1.7 + rise * (bend * far / reach) ** 2], -1)
        model.bar(top, width / 2, 4, stuff, flat=0.27, scale=0.35, mirror=False, crease=30.0)


def loop_bar(model, middle, radius, thick, turn, stuff=PLASTIC, count=16, sides=6):
    """A steering wheel's rim about `middle`, its own axis turned from x by `turn`; gives back a function for points in its plane."""
    at = lambda a, r: np.asarray(middle, float) + turn @ np.array([0.0, r * np.cos(a), r * np.sin(a)])  # noqa: E731
    model.bar([at(a, radius) for a in np.linspace(0, 2 * np.pi, count + 1)[:-1]], thick, sides, stuff, closed=True, up=turn @ np.array([1.0, 0, 0]), scale=0.5, crease=70.0)
    return at


def steering(model, hub, lean, radius=18.5, reach=24.0, stuff=PLASTIC):
    """The wheel, its three spokes, its boss and column; `lean` how far (degrees) its plane is laid back."""
    turn = tilt('y', lean)
    at = loop_bar(model, hub, radius, 1.35, turn, stuff)
    for a in np.radians([90.0, 210.0, 330.0]):
        model.bar([hub, at(a, radius * 0.97)], [1.5, 0.8], 4, stuff, scale=0.4)
    model.lathe(hub, turn @ np.array([-1.0, 0.0, 0.0]), [(-2.0, 3.4), (1.4, 3.2), (2.2, 0.0)], 10, stuff, scale=0.5)
    model.bar([hub, np.asarray(hub, float) + turn @ np.array([reach, 0.0, 0.0])], 2.2, 7, stuff, scale=0.4)


def tyre(model, middle, radius, half, rim, lugs, stuff=TYRE, sides=28, lug_high=4.0, lug_wide=4.6, scale=1.0, bulge=1.06, lug_scale=None):
    """
    A tractor's tyre about `middle`, its axle along y: carcass and walls turned, `lugs` pairs of
    bars standing out of the crown, each from near the middle back to the shoulder and down on to the wall, left and right
    by turns. `rim` the radius where the bead sits.
    """
    crown = radius - lug_high
    profile = [(-half * 0.80, rim), (-half * bulge, rim + (crown - rim) * 0.45), (-half * 0.98, rim + (crown - rim) * 0.78), (-half * 0.80, crown - 2.0), (0.0, crown),
               (half * 0.80, crown - 2.0), (half * 0.98, rim + (crown - rim) * 0.78), (half * bulge, rim + (crown - rim) * 0.45), (half * 0.80, rim)]
    model.lathe(middle, [0.0, 1.0, 0.0], profile, sides, stuff, crease=60.0, scale=scale)
    # One lug's section swept from the crown's middle to the wall: (share of the half breadth, angle back, radius of its top, of its foot).
    line_ = [(-0.10, 0.0, radius, crown - 1.5), (0.45, 0.42, radius - 0.4, crown - 2.0), (0.90, 0.72, radius - 1.6, crown - 4.5), (1.09, 0.80, rim + (crown - rim) * 0.66, rim + (crown - rim) * 0.60)]
    pitch = 2 * np.pi / lugs
    mark = model.mark()
    wide = lug_wide / radius / 2
    rows = []
    for share, back, high, low in line_:
        y = share * half
        corners = []
        for angle, r in ((-1.3 * wide, low), (-0.80 * wide, high), (0.80 * wide, high), (1.3 * wide, low)):
            a = back * pitch * 1.25 + angle
            corners.append([r * np.sin(a), y, r * np.cos(a)])
        rows.append(corners)
    rows = np.asarray(rows)
    group = model._group()
    outward = (rows[:-1, :-1] + rows[1:, 1:]) / 2 * [1.0, 0.0, 1.0]
    centre = (rows[:-1].mean(1) + rows[1:].mean(1))[:, None] / 2 * [1.0, 0.0, 1.0]
    facing = outward - centre + centre / np.linalg.norm(centre, axis=-1, keepdims=True) * 1.0
    model.skin(rows, stuff.but(packed=0.0), facing, group=group, crease=35.0, scale=lug_scale or scale * 1.2)
    # Its blunt end by the middle; the other runs out into the wall.
    model.skin(np.array([[rows[0, 0], rows[0, 3]], [rows[0, 1], rows[0, 2]]]), stuff, [0.0, -1.0, 0.0], group=group, crease=35.0, scale=0.6)
    made = model.mark()
    for lug in range(lugs):
        for flip in (False, True):
            turn = tilt('y', np.degrees((lug + 0.5 * flip) * pitch)) @ np.diag([1.0, -1.0 if flip else 1.0, 1.0])
            model.repeat(mark, turn, middle, until=made)
    # The first lug stands on the sheet for all of them; the one they were copied from goes.
    for part in model.parts[made:made + made - mark]:
        part.baked = True
    del model.parts[mark:made]


# ---------------------------------------------------------------------------------------------------------------------
# A look without the engine.

def look(sheet, name, eye, target, path, width=1100, height=640, fov=50.0, fine=2, glass=0.64, **more):
    """A picture with its panes as the engine draws them: dark glass that lets a third through and mirrors the sky at a slant."""
    points, normals, uv, clear = sheet.meshes[name]
    sheet.meshes['solid'] = tuple(m[~clear] for m in (points, normals, uv, clear))
    solid = np.asarray(craft.render(sheet, 'solid', eye, target, width, height, fov, fine=fine, **more), float) / 255.0
    if clear.any() and glass:
        class Marked:
            size, rough, metal, shade = 8, np.ones((8, 8)), np.zeros((8, 8)), np.ones((8, 8))
            color, normal = np.zeros((8, 8, 3)), np.broadcast_to([0.0, 0.0, 1.0], (8, 8, 3))
        # Panes in green, all else in red: a pane shows where it is the nearest thing.
        Marked.color[:4], Marked.color[4:] = (0.0, 0.8, 0.0), (0.8, 0.0, 0.0)
        Marked.meshes = {'all': (points, normals, np.broadcast_to(np.where(clear[:, None, None], 0.1, 0.9), uv.shape).copy(), clear)}
        mask = np.asarray(craft.render(Marked, 'all', eye, target, width, height, fov, fine=1, background=(0, 0, 0)), float)
        share = ((mask[..., 1] > mask[..., 0] * 1.3) & (mask[..., 1] > 8))[..., None] * glass
        solid = solid * (1 - share) + np.array((0.10, 0.125, 0.14)) * share
    Image.fromarray((np.clip(solid, 0, 1) * 255).astype(np.uint8)).save(path, quality=92)
