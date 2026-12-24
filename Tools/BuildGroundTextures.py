"""Builds the small map's ground, grass and road textures from the CC0 scans in Local/Sources/CC0.

python -E -P Tools/BuildGroundTextures.py [layers] [grass] [road] [preview]
With no argument everything is built. Written to Local/Sources/Ground, from where the map generator imports them
(IronveilMapGround.cpp); the imported copies are saved in the project, so the game builds without this folder.

ground_<layer>_c.png   sRGB colour, height in alpha (for blending one ground into the next by what stands higher)
ground_<layer>_n.png   linear: normal X, normal Y, roughness, ambient occlusion
grass_sheet.png        cut-out grass, crop, weeds and fallen leaves (cells listed in SHEET below)
road_wear.png          linear: tone, cracks and holes, stains, paint wear, over 6.5 m by 13 m of carriageway
Every ground layer tiles. Sizes in metres are given beside each layer; the material repeats them at those sizes.
"""
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
SCANS = ROOT / 'Local/Sources/CC0'
OUT = ROOT / 'Local/Sources/Ground'
AMBIENT = SCANS / 'ambientCG'
HAVEN = SCANS / 'PolyHaven'

LAYER_SIZE = 1024
# Working pixels per output pixel: blades a few pixels wide are painted large and averaged down.
WORK = 2


# ---------------------------------------------------------------------------------------------------- helpers

def to_linear(srgb):
    srgb = np.asarray(srgb, np.float32)
    return np.where(srgb <= 0.04045, srgb / 12.92, ((srgb + 0.055) / 1.055) ** 2.4)


def to_srgb(linear):
    linear = np.clip(linear, 0.0, 1.0)
    return np.where(linear <= 0.0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - 0.055)


def rgb255(r, g, b):
    """An sRGB colour given as 0-255, in linear light."""
    return to_linear(np.array([r, g, b], np.float32) / 255.0)


def scan(name, kind, size=None):
    """One map of an ambientCG set as linear floats: colour (H, W, 3) or a single channel (H, W)."""
    folder = AMBIENT / name
    path = next(folder.glob(f'{name}_2K-*_{kind}.*'))
    image = Image.open(path)
    if image.mode.startswith('I'):
        data = np.asarray(image, np.float32) / 65535.0
    elif kind in ('Color', 'NormalDX'):
        data = np.asarray(image.convert('RGB'), np.float32) / 255.0
    else:
        data = np.asarray(image.convert('L'), np.float32) / 255.0
    if kind == 'Color':
        data = to_linear(data)
    if size and size != data.shape[0]:
        data = resize(data, size, size)
    return data


def resize(data, width, height):
    if data.ndim == 2:
        return np.asarray(Image.fromarray(data.astype(np.float32), 'F').resize((width, height), Image.BOX if width < data.shape[1] else Image.BICUBIC))
    return np.stack([resize(data[..., c], width, height) for c in range(data.shape[2])], -1)


def luminance(rgb):
    return rgb[..., 0] * 0.2126 + rgb[..., 1] * 0.7152 + rgb[..., 2] * 0.0722


def blur(data, sigma):
    """A Gaussian blur that wraps round, so what it makes still tiles."""
    fy = np.fft.fftfreq(data.shape[0])[:, None]
    fx = np.fft.rfftfreq(data.shape[1])[None, :]
    kernel = np.exp(-2.0 * (math.pi * sigma) ** 2 * (fx * fx + fy * fy))
    return np.fft.irfft2(np.fft.rfft2(data) * kernel, s=data.shape).astype(np.float32)


def noise(size, cells, seed, height=None):
    """Smooth tiling noise, 0 to 1, with about `cells` features across."""
    rng = np.random.default_rng(seed)
    height = height or size
    field = blur(rng.standard_normal((height, size)).astype(np.float32), size / cells / 2.5)
    field = (field - field.mean()) / max(field.std(), 1e-6)
    return np.clip(0.5 + field * 0.22, 0.0, 1.0)


def smooth(low, high, x):
    t = np.clip((x - low) / (high - low), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def normal_from_height(height, strength):
    """X and Y of a tangent-space normal (green down, as Unreal reads it) from a tiling height field."""
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 0.5 * strength
    dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * 0.5 * strength
    scale = 1.0 / np.sqrt(dx * dx + dy * dy + 1.0)
    return -dx * scale, -dy * scale


def match(rgb, target, keep=0.6, cut=None):
    """
    Colours drawn to a target mean: every pixel keeps its brightness against the mean and `keep` of its own hue, so a
    scan shot in another season or light sits with the rest. With `cut`, only the covered pixels count.
    """
    inside = rgb.reshape(-1, 3) if cut is None or not (cut > 0.5).any() else rgb[cut > 0.5]
    mean = np.maximum(inside.mean(0), 1e-4)
    grey = luminance(rgb)[..., None] / luminance(mean)
    own = rgb / np.maximum(luminance(rgb)[..., None], 1e-4)
    own_mean = mean / luminance(mean)
    tint = target / luminance(target)
    hue = tint * ((1.0 - keep) + keep * own / own_mean)
    out = luminance(target) * np.minimum(grey, 3.0) * np.maximum(hue, 0.0)
    counted = out.reshape(-1, 3) if cut is None or not (cut > 0.5).any() else out[cut > 0.5]
    return out * (target / np.maximum(counted.mean(0), 1e-5))


def levelled(rgb, target):
    """Brought to a target's brightness, with only a third of the way to its hue, so no single channel is pushed."""
    mean = rgb.reshape(-1, 3).mean(0)
    whole = luminance(target) / luminance(mean)
    return rgb * (whole * (target / mean / whole) ** 0.34)


def contrast(rgb, amount):
    mean = rgb.reshape(-1, 3).mean(0)
    return np.maximum(mean + (rgb - mean) * amount, 0.0)


# ---------------------------------------------------------------------------------------------------- blades

def strips():
    """
    Scanned blades straightened into strips: brightness along (128) and across (9) each blade against its own mean, so
    any blade can be bent along a new line and coloured for the season without losing its veins, spots and dry tears.
    """
    found = []
    fresh = Image.open(AMBIENT / 'Foliage001/Foliage001_2K-PNG_Color.png').convert('RGB')
    cut = np.asarray(Image.open(AMBIENT / 'Foliage001/Foliage001_2K-PNG_Opacity.png').convert('L'), np.float32) / 255.0
    boxes = [(60, 180, 190, 1860), (295, 110, 385, 1860), (685, 190, 775, 1840), (1480, 215, 1610, 1860)]
    sources = [(np.asarray(fresh, np.float32) / 255.0, cut, boxes)]
    dry = np.asarray(Image.open(HAVEN / 'grass_medium_02/textures/grass_medium_02_dry_diff_2k.png'), np.float32) / 255.0
    sources.append((dry[..., :3], dry[..., 3], [(735, 470, 840, 1480), (1375, 420, 1450, 1820), (1625, 530, 1750, 1270), (1860, 330, 1990, 2000)]))
    for colour, alpha, boxes in sources:
        lum = luminance(to_linear(colour))
        for x0, y0, x1, y1 in boxes:
            part, mask = lum[y0:y1, x0:x1], alpha[y0:y1, x0:x1] > 0.5
            rows = [r for r in range(mask.shape[0]) if mask[r].sum() > 3]
            strip = []
            for k in np.linspace(len(rows) - 1, 0, 128):
                r = rows[int(k)]
                edge = np.flatnonzero(mask[r])
                xs = np.linspace(edge[0] + 1, edge[-1] - 1, 9).astype(int)
                strip.append(part[r, xs])
            strip = np.array(strip, np.float32)
            strip /= max(strip.mean(), 1e-4)
            found.append(np.clip(0.35 + 0.65 * strip, 0.45, 1.7))
    return found


class Canvas:
    """A working picture: linear colour, coverage and height, painted from the back to the front."""

    def __init__(self, width, height, wrap=False):
        self.width, self.height, self.wrap = width, height, wrap
        self.rgb = np.zeros((height, width, 3), np.float32)
        self.a = np.zeros((height, width), np.float32)
        self.h = np.zeros((height, width), np.float32)

    def put(self, x, y, rgb, h):
        x, y = np.round(x).astype(np.int64), np.round(y).astype(np.int64)
        if self.wrap:
            x, y = x % self.width, y % self.height
        else:
            inside = (x >= 0) & (y >= 0) & (x < self.width) & (y < self.height)
            x, y, rgb, h = x[inside], y[inside], rgb[inside], h[inside]
        self.rgb[y, x] = rgb
        self.a[y, x] = 1.0
        self.h[y, x] = h

    def blade(self, strip, spine, width, root, tip, light=1.0, low=0.0, high=1.0, fold=0.16, taper=0.75, root_width=0.7):
        """One blade along `spine` (points, root first), `width` pixels at its widest, coloured root to tip."""
        spine = np.asarray(spine, np.float32)
        steps = np.hypot(*np.diff(spine, axis=0).T)
        along = np.concatenate([[0.0], np.cumsum(steps)])
        length = along[-1]
        if length < 1.0:
            return
        n = max(int(length * 1.7), 6)
        t = np.linspace(0.0, 1.0, n, dtype=np.float32)
        px, py = np.interp(t * length, along, spine[:, 0]), np.interp(t * length, along, spine[:, 1])
        tx, ty = np.gradient(px), np.gradient(py)
        size = np.maximum(np.hypot(tx, ty), 1e-5)
        nx, ny = -ty / size, tx / size
        half = width * 0.5 * np.minimum(root_width + (1 - root_width) * t / 0.25, 1.0) * np.clip((1.0 - t) / (1.0 - 0.35), 0.0, 1.0) ** taper
        half = np.maximum(half, 0.5 * (1.0 - t) + 0.12)
        across = np.linspace(-1.0, 1.0, max(int(width * 1.7) | 1, 3), dtype=np.float32)
        x = px[:, None] + nx[:, None] * half[:, None] * across
        y = py[:, None] + ny[:, None] * half[:, None] * across
        detail = strip[(t * 127).astype(int)[:, None], ((across * 0.5 + 0.5) * 8).astype(int)[None, :]]
        shade = detail * (1.0 + fold * np.sign(across)[None, :]) * light
        colour = (root + (tip - root) * t[:, None])[:, None, :] * shade[..., None]
        z = (low + (high - low) * t)[:, None] + 0.04 * (1.0 - across[None, :] ** 2)
        self.put(x.ravel(), y.ravel(), colour.reshape(-1, 3), z.ravel())

    def sprite(self, rgb, alpha, at, scale, angle=0.0, light=1.0, h=1.0, flip=False):
        """A cut-out picture set down with its bottom middle (or its middle, angle not None) at `at`."""
        rows, columns = alpha.shape
        reach = math.hypot(rows, columns) * scale
        x0, x1 = int(at[0] - reach), int(at[0] + reach) + 1
        y0, y1 = int(at[1] - reach), int(at[1] + reach) + 1
        gx, gy = np.meshgrid(np.arange(x0, x1), np.arange(y0, y1))
        dx, dy = (gx - at[0]) / scale, (gy - at[1]) / scale
        c, s = math.cos(angle), math.sin(angle)
        u, v = dx * c + dy * s, -dx * s + dy * c
        u = (-u if flip else u) + columns * 0.5
        v = v + rows
        inside = (u >= 0) & (v >= 0) & (u < columns - 1) & (v < rows - 1)
        iu, iv = u[inside].astype(int), v[inside].astype(int)
        keep = alpha[iv, iu] > 0.45
        x, y = gx[inside][keep], gy[inside][keep]
        self.put(x.astype(np.float32), y.astype(np.float32), rgb[iv, iu][keep] * light, np.full(keep.sum(), h, np.float32))

    def reduced(self, factor):
        """Averaged down by `factor`: colour weighted by coverage and carried on past the edges, so mips stay clean."""
        def pool(data):
            return data.reshape(data.shape[0] // factor, factor, data.shape[1] // factor, factor, *data.shape[2:]).mean((1, 3))
        a = pool(self.a)
        rgb = pool(self.rgb * self.a[..., None])
        return fill(rgb, a), a, pool(self.h)


def fill(premultiplied, a):
    """Colour behind the cut-outs taken from the nearest painted pixels, by averaging down and back up."""
    levels = [(premultiplied, a)]
    while min(levels[-1][1].shape) > 2:
        rgb, w = levels[-1]
        rows, columns = w.shape[0] // 2 * 2, w.shape[1] // 2 * 2
        rgb = rgb[:rows, :columns].reshape(rows // 2, 2, columns // 2, 2, 3).sum((1, 3))
        w = w[:rows, :columns].reshape(rows // 2, 2, columns // 2, 2).sum((1, 3))
        scale = 1.0 / np.maximum(w, 1.0)
        levels.append((rgb * scale[..., None], w * scale))
    rgb, w = levels[-1]
    colour = rgb / np.maximum(w, 1e-4)[..., None]
    for rgb, w in reversed(levels[:-1]):
        up = np.repeat(np.repeat(colour, 2, 0), 2, 1)
        up = np.pad(up, ((0, max(rgb.shape[0] - up.shape[0], 0)), (0, max(rgb.shape[1] - up.shape[1], 0)), (0, 0)), 'edge')[:rgb.shape[0], :rgb.shape[1]]
        colour = rgb + up * np.clip(1.0 - w, 0.0, 1.0)[..., None]
    return colour


def curve(x, y, angle, length, bend, points=14, kink=None):
    """
    A blade's line from (x, y): setting off at `angle` (0 up, radians), turning by `bend` along its length; with `kink`
    (where, how much) it is broken there and hangs.
    """
    t = np.linspace(0.0, 1.0, points)
    turn = angle + bend * t ** 1.4
    if kink:
        turn = turn + np.where(t > kink[0], kink[1], 0.0)
    step = length / (points - 1)
    px = x + np.concatenate([[0.0], np.cumsum(np.sin(turn[:-1]) * step)])
    py = y - np.concatenate([[0.0], np.cumsum(np.cos(turn[:-1]) * step)])
    return np.stack([px, py], -1)


# ---------------------------------------------------------------------------------------------------- colours

DRY_ROOT = rgb255(70, 66, 38)
DRY_TIPS = [rgb255(168, 146, 92), rgb255(154, 132, 82), rgb255(140, 120, 72), rgb255(176, 156, 106), rgb255(126, 104, 62)]
GREEN_ROOT = rgb255(62, 62, 34)
GREEN_TIPS = [rgb255(102, 112, 54), rgb255(90, 102, 48), rgb255(118, 120, 62), rgb255(82, 92, 44)]
DEAD_TIPS = [rgb255(110, 88, 56), rgb255(94, 76, 50), rgb255(128, 106, 70)]
GOLD_ROOT = rgb255(96, 78, 42)
GOLD_TIPS = [rgb255(186, 152, 86), rgb255(172, 138, 74), rgb255(196, 164, 100)]


def pick(rng, colours):
    return colours[rng.integers(len(colours))]


# ---------------------------------------------------------------------------------------------------- ground layers

def save_layer(name, rgb, height, normal, rough, ao):
    height = (height - np.percentile(height, 0.5)) / max(np.percentile(height, 99.5) - np.percentile(height, 0.5), 1e-5)
    colour = np.concatenate([to_srgb(rgb), np.clip(height, 0.0, 1.0)[..., None]], -1)
    Image.fromarray((np.clip(colour, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGBA').save(OUT / f'ground_{name}_c.png')
    packed = np.stack([normal[0] * 0.5 + 0.5, normal[1] * 0.5 + 0.5, np.clip(rough, 0, 1), np.clip(ao, 0, 1)], -1)
    Image.fromarray((np.clip(packed, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGBA').save(OUT / f'ground_{name}_n.png')
    mean = to_srgb(rgb.reshape(-1, 3).mean(0)) * 255
    print(f'{name}: mean sRGB {mean.round().astype(int).tolist()}, roughness {rough.mean():.2f}')


def scanned_normal(name, size, strength=1.0):
    data = scan(name, 'NormalDX', size) * 2.0 - 1.0
    return data[..., 0] * strength, data[..., 1] * strength


def turf(blades, green):
    """
    Short dry grass matted down over thatch, 2 m across: tufts of scanned blades radiating from their middles, the lower
    ones dark and flat, the top ones pale; `green` is the share of blades still growing. The same tufts either way, so
    the dry and the green one can be mixed anywhere without a seam.
    """
    size = LAYER_SIZE * WORK
    per_metre = size / 2.0
    rng = np.random.default_rng(11)
    tint = np.random.default_rng(12)
    canvas = Canvas(size, size, wrap=True)
    # What shows between the tufts: earth with moss and twigs, in the scan's own detail.
    base = resize(scan('Ground037', 'Color'), size, size)
    base = match(contrast(base, 0.9), rgb255(92, 80, 50) * 0.8, 0.45)
    canvas.rgb[:] = base
    canvas.h[:] = 0.10 + 0.12 * resize(scan('Ground037', 'Displacement'), size, size)
    lay = noise(size, 7, 21)
    thin = noise(size, 9, 22)
    passes = [
        # tufts, blades each, length m, width m, light, height, dead share
        (900, 13, (0.05, 0.11), 0.0030, 0.62, (0.18, 0.34), 0.65),
        (1000, 14, (0.045, 0.10), 0.0028, 0.84, (0.34, 0.60), 0.22),
        (760, 13, (0.035, 0.085), 0.0026, 1.06, (0.55, 1.00), 0.08),
    ]
    for tufts, count, lengths, width, light, (low, high), dead in passes:
        for _ in range(tufts):
            cx, cy = rng.uniform(0, size, 2)
            open_ground = thin[int(cy), int(cx)]
            fan = lay[int(cy), int(cx)] * 4 * math.pi
            fresh = tint.random() < green
            tone = rng.uniform(0.85, 1.15)
            for _ in range(count):
                around = fan + rng.normal(0.0, 1.15) if rng.random() < 0.7 else rng.uniform(0, 2 * math.pi)
                length = rng.uniform(*lengths) * per_metre * rng.uniform(0.75, 1.1)
                x, y = cx + rng.normal(0, 0.012 * per_metre), cy + rng.normal(0, 0.012 * per_metre)
                spine = curve(x, y, around, length, rng.uniform(-0.9, 0.9), 9)
                kind, roll, shade, strip = rng.random(), tint.random(), rng.uniform(0.8, 1.2), blades[rng.integers(len(blades))]
                choice = rng.integers(8)
                if open_ground < 0.3 and kind < 0.75:
                    continue
                if kind < dead:
                    root, tip = DRY_ROOT * 0.7, DEAD_TIPS[choice % len(DEAD_TIPS)]
                elif fresh or roll < green * 0.35:
                    root, tip = GREEN_ROOT, GREEN_TIPS[choice % len(GREEN_TIPS)]
                else:
                    root, tip = DRY_ROOT, DRY_TIPS[choice % len(DRY_TIPS)]
                canvas.blade(strip, spine, width * per_metre * rng.uniform(0.7, 1.25), root, tip, light * tone * shade, low, high, fold=0.1)
    rgb, height = canvas.rgb, canvas.h
    # Light finds its way down between the blades less the deeper they lie.
    soft = blur(height, 5.0)
    ao = np.clip(1.0 - 1.5 * np.maximum(soft - height, 0.0) - 0.35 * np.clip(0.42 - height, 0, 1), 0.35, 1.0)
    rgb = rgb * (0.72 + 0.28 * ao[..., None])
    nx, ny = normal_from_height(blur(height, 0.8), 9.0)
    pool = lambda d: resize(d, LAYER_SIZE, LAYER_SIZE)
    rgb = pool(rgb)
    target = rgb255(122, 108, 64) if green < 0.4 else rgb255(94, 98, 50)
    rgb = levelled(rgb, target) if green < 0.4 else match(rgb, target, 0.5)
    save_layer('green' if green >= 0.4 else 'dry', rgb, pool(height), (pool(nx), pool(ny)), 0.93 - 0.08 * pool(height), pool(ao))


def earth():
    """Bare trodden earth, 2.4 m across: the scan's brown soil, its fresh green leaves turned to dry ones."""
    rgb = scan('Ground106', 'Color', LAYER_SIZE)
    lum = luminance(rgb)
    greenness = np.clip((rgb[..., 1] - rgb[..., 0]) / np.maximum(lum, 1e-3) * 4.0, 0.0, 1.0)[..., None]
    rgb = rgb * (1 - greenness) + greenness * lum[..., None] * (rgb255(120, 92, 58) / luminance(rgb255(120, 92, 58))) * 0.7
    # The scan's black damp blotches would repeat as dark spots over a whole yard.
    broad = blur(luminance(rgb), 26.0)
    rgb = rgb * np.clip(broad.mean() / np.maximum(broad, 1e-3), 0.6, 1.9)[..., None] ** 0.7
    rgb = match(contrast(rgb, 0.85), rgb255(124, 104, 74), 0.55)
    # Fine grit and small stones over it, from the gravel scan taken small.
    height = scan('Ground106', 'Displacement', LAYER_SIZE)
    height = height - 0.6 * (blur(height, 60.0) - height.mean())
    nx, ny = scanned_normal('Ground106', LAYER_SIZE, 1.25)
    save_layer('earth', rgb, height, (nx, ny), np.clip(scan('Ground106', 'Roughness', LAYER_SIZE) * 0.25 + 0.72, 0, 1), scan('Ground106', 'AmbientOcclusion', LAYER_SIZE))


def gravel():
    """Crushed stone and grit trodden into earth, 1 m across: the pebble scan small, sunk to half its depth in soil."""
    def twice(data):
        half = resize(data, LAYER_SIZE // 2, LAYER_SIZE // 2)
        return np.tile(half, (2, 2) + (1,) * (data.ndim - 2))
    stone = contrast(match(twice(scan('Gravel022', 'Color')), rgb255(150, 138, 116), 0.3), 0.72)
    height = twice(scan('Gravel022', 'Displacement'))
    normal = twice(scan('Gravel022', 'NormalDX') * 2.0 - 1.0)
    # Two copies of the scan side by side would show: the soil lies over a different half of the stones in each.
    level = 0.42 + 0.34 * (noise(LAYER_SIZE, 5, 31) - 0.5) + 0.22 * (noise(LAYER_SIZE, 30, 32) - 0.5)
    soil = match(scan('Ground106', 'Color', LAYER_SIZE), rgb255(122, 106, 80), 0.3)
    soil_height = level + 0.10 * (scan('Ground106', 'Displacement', LAYER_SIZE) - 0.5)
    cover = smooth(-0.05, 0.07, soil_height - height)
    rgb = stone * (1 - cover[..., None]) + soil * cover[..., None]
    fine = scanned_normal('Ground106', LAYER_SIZE)
    nx = normal[..., 0] * (1 - cover) + fine[0] * cover
    ny = normal[..., 1] * (1 - cover) + fine[1] * cover
    rgb = levelled(rgb, rgb255(136, 124, 102))
    ao = twice(scan('Gravel022', 'AmbientOcclusion')) * (1 - cover) + cover
    save_layer('gravel', rgb, np.maximum(height, soil_height), (nx, ny), 0.8 + 0.12 * cover, ao)


def leaves():
    """
    The floor of a broadleaf wood, 1.6 m across: the scan of small leaves, rotted down to dark brown, and over it whole
    oak and maple leaves and dead twigs of this autumn, a few of them still tan or rust.
    """
    size = LAYER_SIZE * WORK
    per_metre = size / 1.6
    rng = np.random.default_rng(43)
    canvas = Canvas(size, size, wrap=True)
    base = match(contrast(resize(scan('ScatteredLeaves009', 'Color'), size, size), 1.15), rgb255(84, 61, 39), 0.5)
    canvas.rgb[:] = base
    canvas.h[:] = 0.08 + 0.5 * resize(scan('ScatteredLeaves009', 'Displacement'), size, size)
    drift = noise(size, 4, 44)
    pictures = [shrunk(p, 0.12 * per_metre) for p in leaf_pictures()]
    tones = [rgb255(96, 66, 42), rgb255(116, 80, 48), rgb255(84, 58, 40), rgb255(138, 98, 58), rgb255(126, 74, 38), rgb255(150, 116, 72)]
    for light, low, count in ((0.62, 0.5, 260), (0.85, 0.65, 220), (1.0, 0.82, 130)):
        for _ in range(count):
            x, y = rng.uniform(0, size, 2)
            if drift[int(y), int(x)] < 0.42 and rng.random() < 0.7:
                continue
            colour, cut = pictures[rng.integers(len(pictures))]
            tone = tones[min(int(rng.random() ** 1.4 * len(tones)), len(tones) - 1)]
            canvas.sprite(match(colour, tone, 0.45, cut), cut, (x, y), rng.uniform(0.42, 0.85), rng.uniform(0, 7), light * rng.uniform(0.8, 1.15), low + rng.uniform(0, 0.12))
    flat = np.ones((128, 9), np.float32)
    for _ in range(46):
        x, y = rng.uniform(0, size, 2)
        tone = rgb255(92, 76, 60) * rng.uniform(0.6, 1.2)
        canvas.blade(flat, curve(x, y, rng.uniform(0, 7), rng.uniform(0.07, 0.30) * per_metre, rng.uniform(-0.6, 0.6), 10), rng.uniform(0.004, 0.009) * per_metre, tone, tone * 1.1,
                     1.0, 0.8, 1.0, fold=0.25, taper=0.3)
    height = canvas.h
    ao = np.clip(1.0 - 1.5 * np.maximum(blur(height, 6.0) - height, 0.0), 0.35, 1.0)
    nx, ny = normal_from_height(blur(height, 1.2), 9.0)
    pool = lambda d: resize(d, LAYER_SIZE, LAYER_SIZE)
    rgb = pool(canvas.rgb * (0.7 + 0.3 * ao[..., None]))
    rgb = levelled(rgb, rgb255(92, 68, 44))
    save_layer('leaves', rgb, pool(height), (pool(nx), pool(ny)), np.full((LAYER_SIZE, LAYER_SIZE), 0.86, np.float32) - 0.12 * pool(height), pool(ao))


def moss():
    """Moss over the wood's floor with its twigs and rotting leaves, 2 m across: the scan, its spring green deepened."""
    rgb = scan('Ground037', 'Color', LAYER_SIZE)
    rgb = match(contrast(rgb, 1.2), rgb255(78, 76, 42), 0.36)
    save_layer('moss', rgb, scan('Ground037', 'Displacement', LAYER_SIZE), scanned_normal('Ground037', LAYER_SIZE, 1.5),
               np.clip(scan('Ground037', 'Roughness', LAYER_SIZE) * 0.2 + 0.78, 0, 1), scan('Ground037', 'AmbientOcclusion', LAYER_SIZE))


def leaf_pictures():
    """Single dry leaves cut from the leaf scans: (colour, coverage) with the stalk at the bottom."""
    out = []
    for name, columns, rows, turn in (('LeafSet008', 2, 3, 3), ('LeafSet011', 3, 2, 0), ('LeafSet012', 2, 4, 1)):
        colour, cut = scan(name, 'Color'), scan(name, 'Opacity')
        for r in range(rows):
            for c in range(columns):
                y0, y1 = r * 2048 // rows, (r + 1) * 2048 // rows
                x0, x1 = c * 2048 // columns, (c + 1) * 2048 // columns
                a = cut[y0:y1, x0:x1]
                ys, xs = np.flatnonzero((a > 0.5).sum(1) > 3), np.flatnonzero((a > 0.5).sum(0) > 3)
                part = np.s_[y0 + ys[0]:y0 + ys[-1] + 1, x0 + xs[0]:x0 + xs[-1] + 1]
                out.append((np.rot90(colour[part], turn), np.rot90(cut[part], turn)))
    return out


def shrunk(picture, longest):
    colour, cut = picture
    scale = longest / max(cut.shape)
    width, height = max(int(cut.shape[1] * scale), 2), max(int(cut.shape[0] * scale), 2)
    return resize(colour, width, height), resize(cut, width, height)


def needles():
    """The floor of the fir wood, 1.6 m across: brown needles in layers over dark duff, a few cones' scales and twigs."""
    size = LAYER_SIZE * WORK
    per_metre = size / 1.6
    rng = np.random.default_rng(41)
    canvas = Canvas(size, size, wrap=True)
    canvas.rgb[:] = match(resize(scan('Ground106', 'Color'), size, size), rgb255(66, 52, 36), 0.35)
    canvas.h[:] = 0.15 + 0.1 * resize(scan('Ground106', 'Displacement'), size, size)
    flat = np.ones((128, 9), np.float32)
    tones = [rgb255(122, 88, 54), rgb255(104, 74, 46), rgb255(140, 106, 68), rgb255(92, 68, 46), rgb255(150, 120, 82)]
    drift = noise(size, 6, 42)
    for light, low, high, count in ((0.6, 0.2, 0.35, 9000), (0.82, 0.4, 0.6, 9000), (1.05, 0.65, 0.95, 7000)):
        for _ in range(count):
            x, y = rng.uniform(0, size, 2)
            if drift[int(y), int(x)] < 0.36 and rng.random() < 0.6:
                continue
            around = rng.uniform(0, 2 * math.pi)
            tone = tones[rng.integers(len(tones))] * light * rng.uniform(0.8, 1.2)
            for side in (-0.12, 0.12):
                canvas.blade(flat, curve(x, y, around + side, rng.uniform(0.022, 0.045) * per_metre, rng.uniform(-0.4, 0.4), 6), 0.0016 * per_metre, tone * 0.85, tone,
                             1.0, low, high, fold=0.12, taper=0.4)
    for _ in range(38):
        x, y = rng.uniform(0, size, 2)
        tone = rgb255(96, 80, 62) * rng.uniform(0.8, 1.2)
        canvas.blade(flat, curve(x, y, rng.uniform(0, 7), rng.uniform(0.08, 0.26) * per_metre, rng.uniform(-0.7, 0.7), 10), rng.uniform(0.004, 0.008) * per_metre, tone, tone * 1.1,
                     1.0, 0.8, 1.0, fold=0.25, taper=0.3)
    small = [shrunk(p, 0.05 * per_metre) for p in leaf_pictures()]
    for _ in range(26):
        colour, cut = small[rng.integers(len(small))]
        canvas.sprite(match(colour, rgb255(120, 92, 58), 0.5, cut), cut, rng.uniform(0, size, 2), 1.0, rng.uniform(0, 7), rng.uniform(0.7, 1.05), 1.0)
    height = canvas.h
    ao = np.clip(1.0 - 1.4 * np.maximum(blur(height, 5.0) - height, 0.0), 0.4, 1.0)
    nx, ny = normal_from_height(blur(height, 0.8), 7.0)
    pool = lambda d: resize(d, LAYER_SIZE, LAYER_SIZE)
    rgb = pool(canvas.rgb * (0.75 + 0.25 * ao[..., None]))
    rgb = rgb * (rgb255(80, 60, 40) / rgb.reshape(-1, 3).mean(0))
    save_layer('needles', rgb, pool(height), (pool(nx), pool(ny)), np.full((LAYER_SIZE, LAYER_SIZE), 0.92, np.float32), pool(ao))


def chaff(blades):
    """A cut field's floor, 2 m across: chopped straw and chaff strewn over worked earth."""
    size = LAYER_SIZE * WORK
    per_metre = size / 2.0
    rng = np.random.default_rng(51)
    canvas = Canvas(size, size, wrap=True)
    canvas.rgb[:] = match(resize(scan('Ground106', 'Color'), size, size), rgb255(108, 88, 60), 0.4)
    canvas.h[:] = 0.2 + 0.25 * resize(scan('Ground106', 'Displacement'), size, size)
    drift = noise(size, 8, 52)
    tips = GOLD_TIPS + DRY_TIPS
    for light, low, high, count in ((0.7, 0.3, 0.45, 2600), (0.9, 0.5, 0.65, 3000), (1.08, 0.75, 1.0, 2600)):
        for _ in range(count):
            x, y = rng.uniform(0, size, 2)
            if drift[int(y), int(x)] < 0.45 and rng.random() < 0.7:
                continue
            tone = tips[rng.integers(len(tips))] * light * rng.uniform(0.75, 1.1)
            canvas.blade(blades[rng.integers(len(blades))], curve(x, y, rng.uniform(0, 7), rng.uniform(0.02, 0.16) * per_metre, rng.uniform(-0.25, 0.25), 7),
                         rng.uniform(0.002, 0.0042) * per_metre, tone * 0.85, tone, 1.0, low, high, fold=0.14, taper=0.15, root_width=1.0)
    height = canvas.h
    ao = np.clip(1.0 - 1.4 * np.maximum(blur(height, 5.0) - height, 0.0), 0.4, 1.0)
    nx, ny = normal_from_height(blur(height, 0.8), 7.0)
    pool = lambda d: resize(d, LAYER_SIZE, LAYER_SIZE)
    rgb = pool(canvas.rgb * (0.75 + 0.25 * ao[..., None]))
    rgb = rgb * (rgb255(142, 118, 76) / rgb.reshape(-1, 3).mean(0))
    save_layer('chaff', rgb, pool(height), (pool(nx), pool(ny)), np.full((LAYER_SIZE, LAYER_SIZE), 0.9, np.float32), pool(ao))


def layers():
    blades = strips()
    turf(blades, 0.12)
    turf(blades, 0.72)
    earth()
    gravel()
    leaves()
    needles()
    chaff(blades)
    moss()


def woods():
    """The woods' three floors alone."""
    leaves()
    needles()
    moss()


# ---------------------------------------------------------------------------------------------------- grass sheet

SHEET_SIZE = 2048
SHEET_WORK = 3
# row: top, cell width, cell height, metres across a cell. The cells of a row stand side by side from the left.
SHEET = {
    'short': (0, 256, 160, 0.26),
    'low': (160, 256, 160, 0.26),
    'tall': (320, 256, 512, 0.50),
    'crop': (832, 256, 512, 0.50),
    'flat': (1344, 256, 256, 0.45),
    'stubble': (1600, 256, 160, 0.40),
    'fringe': (1760, 256, 144, 0.30),
}


def cell(row):
    _, width, height, metres = SHEET[row]
    canvas = Canvas(width * SHEET_WORK, height * SHEET_WORK)
    return canvas, width * SHEET_WORK / metres


def tuft(blades, rng, row, greens, count, height, spread, width, lean=0.55, broken=0.12, roots=None):
    """
    A clump seen from the side: `count` blades from a root `roots` of the cell wide, up to `height` metres, fanned by
    `lean` radians, the back ones darker; `greens` is the share still growing, `broken` the share snapped over.
    """
    canvas, per_metre = cell(row)
    middle, foot = canvas.width * 0.5, canvas.height - 2.0
    roots = (roots or 0.16) * canvas.width
    order = np.sort(rng.random(count))
    for depth in order:
        side = rng.normal(0.0, 0.5)
        angle = np.clip(side * lean + rng.normal(0, 0.12), -1.25, 1.25)
        tall = height * rng.uniform(0.55, 1.0) * (1.0 - 0.22 * abs(angle))
        length = tall * per_metre * rng.uniform(1.0, 1.15)
        bend = np.sign(angle if abs(angle) > 0.08 else rng.normal()) * rng.uniform(0.35, 1.05)
        kink = (rng.uniform(0.45, 0.75), np.sign(bend) * rng.uniform(0.9, 1.7)) if rng.random() < broken else None
        x = middle + side * roots * 0.5 + rng.normal(0, roots * 0.18)
        light = (0.66 + 0.42 * depth) * rng.uniform(0.9, 1.1)
        if rng.random() < greens:
            root, tip = GREEN_ROOT, pick(rng, GREEN_TIPS)
        elif kink or rng.random() < 0.15:
            root, tip = DRY_ROOT, pick(rng, DEAD_TIPS)
        else:
            root, tip = DRY_ROOT, pick(rng, DRY_TIPS)
        # Kept inside the cell: a blade cut off by its card's edge gives the card away.
        spine = curve(x, foot, angle, length, bend, 16, kink)
        reach = np.abs(spine[:, 0] - middle).max() / (canvas.width * 0.485)
        up = (foot - spine[:, 1].min()) / (canvas.height * 0.97)
        over = max(reach, up, 1.0)
        spine = np.stack([middle + (spine[:, 0] - middle) / over, foot + (spine[:, 1] - foot) / over], -1)
        canvas.blade(blades[rng.integers(len(blades))], spine, width * per_metre * rng.uniform(0.7, 1.3), root, tip, light)
    return canvas


def pieces(path, cut_path, boxes):
    """Cut-outs from a scan by their boxes (pixels), as (linear colour, coverage)."""
    colour = to_linear(np.asarray(Image.open(path).convert('RGB'), np.float32) / 255.0)
    if cut_path is None:
        cut = smooth(0.0012, 0.006, luminance(colour))
    else:
        image = Image.open(cut_path)
        cut = np.asarray(image, np.float32) / (65535.0 if image.mode.startswith('I') else 255.0)
        cut = cut if cut.ndim == 2 else cut[..., 0]
    return [(colour[y0:y1, x0:x1], cut[y0:y1, x0:x1]) for x0, y0, x1, y1 in boxes]


def seed_stalks():
    folder = AMBIENT / 'Foliage003'
    return pieces(folder / 'Foliage003_2K-PNG_Color.png', folder / 'Foliage003_2K-PNG_Opacity.png',
                  [(50, 250, 370, 1330), (410, 320, 1065, 1590), (1055, 320, 1530, 1590), (1500, 340, 1965, 1640)])


def sprouts():
    return pieces(HAVEN / 'grass_bermuda_01/textures/grass_bermuda_01_diff_2k.jpg', None,
                  [(100, 850, 370, 1110), (590, 820, 950, 1110), (1095, 740, 1470, 1120), (720, 60, 970, 640), (1090, 60, 1370, 480)])


def docks():
    folder = HAVEN / 'weed_plant_02/textures'
    # Turned so the stalk is at the bottom.
    found = pieces(folder / 'weed_plant_02_diff_2k.jpg', folder / 'weed_plant_02_alpha_2k.png',
                   [(20, 250, 520, 1190), (480, 10, 1420, 595), (540, 620, 1290, 920), (290, 990, 1380, 1600), (690, 1560, 1860, 2044)])
    for _, cut in found:
        cut[:, :6] = cut[:, -6:] = 0.0
    turns = [2, 3, 3, 3, 3]
    return [(np.rot90(c, k), np.rot90(a, k)) for (c, a), k in zip(found, turns)]


def ears():
    return pieces(HAVEN / 'grass_bermuda_01/textures/grass_bermuda_01_diff_2k.jpg', None, [(1796, 1212, 1836, 1440)])


def ear(canvas, picture, blades, rng, spine_end, angle, per_metre, light, awns=7):
    """A bearded ear of wheat on the end of a stalk, nodding along `angle`."""
    tone = pick(rng, GOLD_TIPS) * light
    length = rng.uniform(0.085, 0.115) * per_metre
    tip = (spine_end[0] + math.sin(angle) * length * 0.8, spine_end[1] - math.cos(angle) * length * 0.8)
    for _ in range(awns):
        start = rng.uniform(0.2, 0.9)
        x, y = spine_end[0] + (tip[0] - spine_end[0]) * start, spine_end[1] + (tip[1] - spine_end[1]) * start
        canvas.blade(blades[0] * 0 + 1.0, curve(x, y, angle + rng.normal(0, 0.24), rng.uniform(0.05, 0.085) * per_metre, rng.normal(0, 0.2), 5), 0.0014 * per_metre, tone, tone * 1.12,
                     1.0, fold=0.0, taper=0.4)
    colour, cut = picture
    scale = length / cut.shape[0]
    grain = match(np.maximum(colour, 0.002), tone, 0.25, cut)
    # The ear picture is slimmer than a wheat ear: widened by drawing it twice, side by side.
    for shift in (-0.0022, 0.0022):
        canvas.sprite(grain, cut, (spine_end[0] + shift * per_metre * math.cos(angle), spine_end[1] + shift * per_metre * math.sin(angle)), scale, angle, rng.uniform(0.9, 1.1),
                      flip=shift > 0)


def wheat(blades, rng, picture, stalks, height, lean, broken):
    """A stool of ripe wheat from the side: stalks and dry leaves below, bearded ears nodding at different heights."""
    canvas, per_metre = cell('crop')
    middle, foot = canvas.width * 0.5, canvas.height - 2.0
    for depth in np.sort(rng.random(stalks)):
        light = 0.6 + 0.48 * depth
        side = rng.uniform(-1.0, 1.0)
        angle = lean + side * 0.10 + rng.normal(0, 0.04)
        snapped = rng.random() < broken
        tall = height * rng.uniform(0.74, 1.0) * (0.75 if snapped else 1.0)
        kink = (rng.uniform(0.5, 0.8), np.sign(rng.normal()) * rng.uniform(1.1, 1.9)) if snapped else None
        x = middle + side * canvas.width * 0.19 - math.sin(lean) * tall * per_metre * 0.6
        spine = curve(x, foot, angle, tall * per_metre, rng.normal(0, 0.16) + lean * 0.4, 14, kink)
        spine[:, 0] = np.clip(spine[:, 0], canvas.width * 0.17, canvas.width * 0.83)
        canvas.blade(blades[rng.integers(len(blades))], spine, 0.0042 * per_metre, GOLD_ROOT * 0.8, pick(rng, GOLD_TIPS), light, taper=0.12, root_width=1.0)
        for _ in range(rng.integers(1, 3)):
            at = rng.integers(3, 9)
            way = np.sign(rng.normal())
            canvas.blade(blades[rng.integers(len(blades))], curve(spine[at, 0], spine[at, 1], way * rng.uniform(0.3, 0.9), rng.uniform(0.12, 0.24) * per_metre, way * rng.uniform(0.8, 1.8), 10),
                         0.0065 * per_metre, GOLD_ROOT, pick(rng, DRY_TIPS), light * rng.uniform(0.75, 1.0))
        direction = math.atan2(spine[-1, 0] - spine[-3, 0], spine[-3, 1] - spine[-1, 1])
        ear(canvas, picture, blades, rng, spine[-1], direction + rng.normal(0, 0.3) + np.sign(direction + 1e-3) * rng.uniform(0.1, 0.6), per_metre, light * 0.92)
    return canvas


def placed(sheet, row, column, canvas):
    top, width, height, _ = SHEET[row]
    rgb, a, _ = canvas.reduced(SHEET_WORK)
    sheet[top:top + height, column * width:(column + 1) * width, :3] = to_srgb(rgb)
    sheet[top:top + height, column * width:(column + 1) * width, 3] = a


def grass():
    blades = strips()
    rng = np.random.default_rng(77)
    sheet = np.zeros((SHEET_SIZE, SHEET_SIZE, 4), np.float32)

    # Short tufts, six to fifteen centimetres: three gone dry, three turning, two still green.
    for column, (greens, count, height, lean) in enumerate([(0.05, 46, 0.12, 1.0), (0.1, 38, 0.145, 0.8), (0.0, 54, 0.095, 1.25), (0.4, 44, 0.13, 0.9), (0.55, 40, 0.11, 1.15),
                                                            (0.35, 50, 0.15, 0.75), (0.85, 46, 0.12, 1.0), (0.9, 36, 0.10, 1.2)]):
        placed(sheet, 'short', column, tuft(blades, rng, 'short', greens, count, height, 0.3, 0.0030, lean, 0.12, 0.24))

    # Low growth: trodden dead tufts, dock and plantain leaves, small sprigs, tufts with seed heads.
    for column in range(2):
        placed(sheet, 'low', column, tuft(blades, rng, 'low', 0.0, 52, 0.075, 0.4, 0.0034, 1.7, 0.5, 0.42))
    dock, sprig, stalk = docks(), sprouts(), seed_stalks()
    for column in range(2, 4):
        canvas, per_metre = cell('low')
        for index in np.argsort(rng.random(8)):
            angle = (index - 3.5) / 3.5 * 1.15 + rng.normal(0, 0.1)
            colour, cut = shrunk(dock[rng.integers(5)], rng.uniform(0.07, 0.125) * per_metre)
            aged = rng.random() < 0.3
            colour = match(colour, rgb255(112, 96, 52) if aged else rgb255(84, 88, 50), 0.4, cut)
            canvas.sprite(colour, cut, (canvas.width * 0.5 + angle * 12, canvas.height - 3), 1.0, angle, rng.uniform(0.75, 1.1))
        placed(sheet, 'low', column, canvas)
    for column in range(4, 6):
        canvas, per_metre = cell('low')
        for index in range(5):
            colour, cut = shrunk(sprig[(index + column) % 5], rng.uniform(0.06, 0.105) * per_metre)
            colour = match(np.maximum(colour, 0.001), rgb255(98, 100, 54) if rng.random() < 0.6 else rgb255(134, 114, 66), 0.3, cut)
            canvas.sprite(colour, cut, (canvas.width * (0.2 + 0.15 * index) + rng.normal(0, 14), canvas.height - 2), 1.0, rng.normal(0, 0.25), rng.uniform(0.8, 1.05), flip=rng.random() < 0.5)
        placed(sheet, 'low', column, canvas)
    for column in range(6, 8):
        canvas = tuft(blades, rng, 'low', 0.2, 26, 0.10, 0.3, 0.0028, 0.9, 0.1, 0.24)
        per_metre = canvas.width / SHEET['low'][3]
        for _ in range(4):
            colour, cut = shrunk(stalk[rng.integers(4)], 0.145 * per_metre)
            canvas.sprite(match(colour, rgb255(150, 126, 80), 0.2, cut), cut, (canvas.width * 0.5 + rng.normal(0, 26), canvas.height - 2), 1.0, rng.normal(0, 0.22), rng.uniform(0.8, 1.05))
        placed(sheet, 'low', column, canvas)

    # Tall grass: ten to fourteen thin blades over shorter ones, a third broken; seed heads on the last three.
    for column, (greens, count, height, lean, heads) in enumerate([(0.0, 44, 0.92, 0.5, 0), (0.05, 40, 0.80, 0.68, 0), (0.0, 46, 0.98, 0.42, 0), (0.25, 44, 0.86, 0.58, 0), (0.45, 40, 0.74, 0.72, 0),
                                                                   (0.05, 34, 0.80, 0.55, 3), (0.0, 32, 0.76, 0.6, 4), (0.15, 34, 0.85, 0.5, 3)]):
        canvas = tuft(blades, rng, 'tall', greens, count, height, 0.3, 0.0056, lean, 0.33, 0.24)
        per_metre = canvas.width / SHEET['tall'][3]
        for _ in range(heads):
            colour, cut = shrunk(stalk[rng.integers(4)], rng.uniform(0.6, 0.86) * per_metre)
            canvas.sprite(match(colour, rgb255(156, 132, 84), 0.2, cut), cut, (canvas.width * 0.5 + rng.normal(0, 16), canvas.height - 2), 1.0, rng.normal(0, 0.10), rng.uniform(0.8, 1.05), flip=rng.random() < 0.5)
        placed(sheet, 'tall', column, canvas)

    # The crop: three standing stools and one laid over, then two dead weed stalks and two broken tall clumps.
    head = ears()[0]
    for column, (stalks, height, lean, broken) in enumerate([(26, 0.86, 0.02, 0.04), (24, 0.82, 0.10, 0.08), (28, 0.84, -0.06, 0.04), (22, 0.62, 0.42, 0.3)]):
        placed(sheet, 'crop', column, wheat(blades, rng, head, stalks, height, lean, broken))
    for column in range(4, 6):
        canvas, per_metre = cell('crop')
        for index in range(5):
            colour, cut = shrunk(stalk[(index * 3 + column) % 4], rng.uniform(0.5, 0.84) * per_metre)
            canvas.sprite(match(colour, rgb255(94, 84, 58), 0.15, cut), cut, (canvas.width * 0.5 + rng.normal(0, 12), canvas.height - 2), 1.0, rng.normal(0, 0.12), rng.uniform(0.7, 1.05), flip=rng.random() < 0.5)
        placed(sheet, 'crop', column, canvas)
    for column in range(6, 8):
        placed(sheet, 'crop', column, tuft(blades, rng, 'crop', 0.0, 30, 0.62, 0.3, 0.0046, 1.05, 0.65, 0.3))

    # Seen from above: two dock rosettes, three patches of ears, two scatters of leaves, one of straw.
    for column in range(2):
        canvas, per_metre = cell('flat')
        turn = rng.uniform(0, 7)
        for index in range(9):
            colour, cut = shrunk(dock[rng.integers(5)], rng.uniform(0.10, 0.19) * per_metre)
            colour = match(colour, rgb255(118, 98, 54) if rng.random() < 0.3 else rgb255(86, 90, 52), 0.4, cut)
            canvas.sprite(colour, cut, (canvas.width * 0.5, canvas.height * 0.5), 1.0, turn + index * 2.4, 0.7 + 0.04 * index)
        placed(sheet, 'flat', column, canvas)
    for column in range(2, 5):
        canvas, per_metre = cell('flat')
        half = canvas.width * 0.5
        for depth in np.sort(rng.random(34)):
            around, reach = rng.uniform(0, 2 * math.pi), math.sqrt(rng.random()) * half * 0.55
            x, y = half + math.cos(around) * reach, half + math.sin(around) * reach
            way = rng.uniform(0, 2 * math.pi)
            line = curve(x - math.sin(way) * 0.05 * per_metre, y + math.cos(way) * 0.05 * per_metre, way, 0.05 * per_metre, 0.2, 5)
            canvas.blade(blades[4], line, 0.0045 * per_metre, GOLD_ROOT, GOLD_TIPS[0], 0.55 + 0.4 * depth, taper=0.1, root_width=1.0)
            ear(canvas, head, blades, rng, line[-1], way + rng.normal(0, 0.25), per_metre, 0.62 + 0.46 * depth, 8)
        placed(sheet, 'flat', column, canvas)
    fallen = leaf_pictures()
    for column in range(5, 7):
        canvas, per_metre = cell('flat')
        for _ in range(9):
            colour, cut = shrunk(fallen[rng.integers(len(fallen))], rng.uniform(0.05, 0.085) * per_metre)
            colour = match(colour, pick(rng, [rgb255(150, 98, 46), rgb255(112, 78, 46), rgb255(170, 128, 58), rgb255(142, 74, 36), rgb255(178, 142, 74)]), 0.5, cut)
            canvas.sprite(colour, cut, (rng.uniform(0.22, 0.78) * canvas.width, rng.uniform(0.22, 0.78) * canvas.height), 1.0, rng.uniform(0, 7), rng.uniform(0.8, 1.1))
        placed(sheet, 'flat', column, canvas)
    canvas, per_metre = cell('flat')
    for _ in range(34):
        tone = pick(rng, DEAD_TIPS + DRY_TIPS[-1:]) * rng.uniform(0.6, 1.0)
        canvas.blade(blades[rng.integers(len(blades))], curve(rng.uniform(0.25, 0.75) * canvas.width, rng.uniform(0.25, 0.75) * canvas.height, rng.uniform(0, 7), rng.uniform(0.04, 0.12) * per_metre,
                     rng.uniform(-0.3, 0.3), 7), 0.0042 * per_metre, tone * 0.85, tone, 1.0, taper=0.15, root_width=1.0)
    placed(sheet, 'flat', 7, canvas)

    # Stubble, a tuft to a cell: two to five stools of square-cut stalks, the tallest near the middle and the outer ones short and
    # few, splayed a little every way, with a few loose straws. Cells of 1.6 m of solid row stood in the field as strips with cut ends
    # (2026-12-24).
    for column in range(8):
        canvas, per_metre = cell('stubble')
        middle = 0.5 * canvas.width
        stools = np.clip(rng.normal(0.0, 0.42, 2 + column % 4), -0.8, 0.8)
        tall = rng.uniform(0.75, 1.0, len(stools)) * (1.0 - 0.35 * np.abs(stools))
        for depth in np.sort(rng.random(16 * len(stools) + 14)):
            stool = rng.integers(len(stools))
            x = middle + (stools[stool] * 0.44 + rng.normal(0, 0.035)) * canvas.width
            length = rng.uniform(0.55, 1.0) * tall[stool] * 0.2 * per_metre
            spine = curve(x, canvas.height - 1, 0.35 * stools[stool] + rng.normal(0, 0.24), length, rng.normal(0, 0.14), 6)
            spine[:, 0] = np.clip(spine[:, 0], 0.02 * canvas.width, 0.98 * canvas.width)
            canvas.blade(blades[4 + rng.integers(4)], spine, 0.0042 * per_metre, DRY_ROOT, pick(rng, GOLD_TIPS[:1] + DRY_TIPS) * 0.95, 0.6 + 0.45 * depth, taper=0.05, root_width=1.0)
        for _ in range(9):
            x = middle + np.clip(rng.normal(0, 0.2), -0.3, 0.3) * canvas.width
            way = np.sign(rng.normal()) * rng.uniform(0.9, 1.45)
            canvas.blade(blades[rng.integers(8)], curve(x, canvas.height - rng.uniform(1, 0.04 * per_metre), way, rng.uniform(0.04, 0.075) * per_metre, rng.normal(0, 0.3), 7), 0.0042 * per_metre,
                         GOLD_ROOT, pick(rng, DRY_TIPS), rng.uniform(0.7, 1.05), taper=0.2)
        placed(sheet, 'stubble', column, canvas)

    # Thick upright growth for the stands of rank grass, four dry and four greener: most blades within twenty degrees of upright,
    # shorter and fewer toward the cell's sides so that neighbours run into one another. Low and spreading, they lay on the ground
    # like combs (2026-12-24).
    for column in range(8):
        greens = 0.1 if column < 4 else 0.45
        canvas, per_metre = cell('fringe')
        middle = 0.5 * canvas.width
        for depth in np.sort(rng.random(95)):
            side = np.clip(rng.normal(0.0, 0.42), -1.0, 1.0)
            x = middle + side * 0.34 * canvas.width
            foot = canvas.height - 1 - 0.06 * side * side * rng.random() * canvas.height
            angle = np.clip(0.3 * side + rng.normal(0, 0.24), -0.9, 0.9)
            length = rng.uniform(0.07, 0.17) * per_metre * (1.0 - 0.4 * abs(side))
            spine = curve(x, foot, angle, length, np.sign(angle) * rng.uniform(0.15, 0.95), 9, (rng.uniform(0.5, 0.8), np.sign(angle) * rng.uniform(0.8, 1.5)) if rng.random() < 0.12 else None)
            # Kept inside the cell, as in a tuft.
            over = max(np.abs(spine[:, 0] - middle).max() / (0.485 * canvas.width), (foot - spine[:, 1].min()) / (0.96 * foot), 1.0)
            spine = np.stack([middle + (spine[:, 0] - middle) / over, foot + (spine[:, 1] - foot) / over], -1)
            root, tip = (GREEN_ROOT, pick(rng, GREEN_TIPS)) if rng.random() < greens else (DRY_ROOT, pick(rng, DRY_TIPS + DEAD_TIPS[:1]))
            canvas.blade(blades[rng.integers(8)], spine, 0.0032 * per_metre * rng.uniform(0.75, 1.25), root, tip, 0.62 + 0.45 * depth)
        placed(sheet, 'fringe', column, canvas)

    Image.fromarray((np.clip(sheet, 0, 1) * 255 + 0.5).astype(np.uint8), 'RGBA').save(OUT / 'grass_sheet.png')
    print('grass_sheet: coverage', round(float((sheet[..., 3] > 0.33).mean()), 3))


# ---------------------------------------------------------------------------------------------------- road

def road():
    """
    What time has done to 6.5 m by 13 m of carriageway (1024 by 2048, 6.35 mm a pixel): R its tone (0.5 the mean), G
    cracks and broken ground, B stains and tyre polish, A how much paint is left. The repairs are the material's own
    (M_SL_Road), each in one place only: four here came round every 13 m, a chequerboard from the air (2026-12-24).
    """
    width, height = 1024, 2048
    per_metre = width / 6.5
    rng = np.random.default_rng(61)
    tone = np.full((height, width), 0.5, np.float32)
    crack = np.zeros((height, width), np.float32)
    stain = np.zeros((height, width), np.float32)
    yy, xx = np.mgrid[0:height, 0:width].astype(np.float32)
    ragged = noise(width, 90, 62, height) - 0.5
    broad = noise(width, 5, 63, height) - 0.5
    tone += 0.22 * broad + 0.10 * (noise(width, 26, 64, height) - 0.5)

    def cracked_line(points, strength, wide):
        points = np.asarray(points, np.float32)
        along = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(points, axis=0).T))])
        n = int(along[-1] * 1.5)
        x, y = np.interp(np.linspace(0, along[-1], n), along, points[:, 0]), np.interp(np.linspace(0, along[-1], n), along, points[:, 1])
        wander = np.cumsum(rng.normal(0, 0.35, n))
        wander -= np.linspace(0, wander[-1], n)
        fade = np.clip(np.minimum(np.linspace(0, 6, n), np.linspace(6, 0, n)), 0, 1) * (0.6 + 0.4 * np.sin(np.linspace(0, rng.uniform(6, 20), n)))
        for off in np.linspace(-wide, wide, max(int(wide * 3) | 1, 3)):
            ix, iy = (np.round(x + wander + off).astype(int)) % width, np.round(y + off * 0.3 + wander * 0.4).astype(int) % height
            crack[iy, ix] = np.maximum(crack[iy, ix], strength * fade)

    # Long cracks along the wheel tracks and the middle joint, short ones across, and a web where the edge gives way.
    for x0 in (1.0, 3.28, 5.1):
        y = rng.uniform(0, 3)
        while y < 13:
            run = rng.uniform(1.2, 3.8)
            cracked_line([(x0 * per_metre + rng.normal(0, 14), y * per_metre), ((x0 + rng.normal(0, 0.12)) * per_metre, (y + run) * per_metre)], rng.uniform(0.6, 1.0), 0.8)
            y += run + rng.uniform(0.4, 2.6)
    for _ in range(9):
        y, x = rng.uniform(0, 13), rng.uniform(0.2, 4.5)
        cracked_line([(x * per_metre, y * per_metre), ((x + rng.uniform(0.7, 2.6)) * per_metre, (y + rng.normal(0, 0.25)) * per_metre)], rng.uniform(0.5, 0.95), 0.7)
    for _ in range(3):
        cx, cy = rng.choice([0.8, 5.7]) + rng.normal(0, 0.2), rng.uniform(1, 12)
        for _ in range(26):
            angle = rng.choice([0.2, 1.75]) + rng.normal(0, 0.35)
            x, y, run = cx + rng.normal(0, 0.28), cy + rng.normal(0, 0.55), rng.uniform(0.15, 0.5)
            cracked_line([(x * per_metre, y * per_metre), ((x + math.cos(angle) * run) * per_metre, (y + math.sin(angle) * run) * per_metre)], rng.uniform(0.5, 0.9), 0.6)

    # The scanned damage itself, laid along the carriageway's edges and once in the lane.
    cut = scan('AsphaltDamageSet001', 'Opacity')
    rows = [(0, 520), (540, 990), (1040, 1480), (1530, 2047)]
    for index, x_metres, y_metres, long, flip in ((1, 0.35, 0.8, 3.4, False), (3, 6.05, 4.2, 3.0, True), (2, 0.55, 7.6, 3.2, False), (0, 6.1, 9.0, 3.6, True), (1, 3.35, 4.6, 2.6, False)):
        part = np.rot90(cut[rows[index][0]:rows[index][1]])
        part = part[:, ::-1] if flip else part
        scale = long * per_metre / part.shape[0]
        part = resize(part, max(int(part.shape[1] * scale), 2), int(part.shape[0] * scale))
        x0, y0 = int(x_metres * per_metre - part.shape[1] / 2), int(y_metres * per_metre)
        for r in range(part.shape[0]):
            columns = np.arange(part.shape[1]) + x0
            keep = (columns >= 0) & (columns < width)
            line = (y0 + r) % height
            crack[line, columns[keep]] = np.maximum(crack[line, columns[keep]], part[r, keep] * 0.85)

    # Polished wheel tracks, an oil line down each lane's middle, drips, and a few dark spills.
    for lane, weight in ((1.625, 1.0), (4.875, 0.9)):
        for off in (-0.78, 0.78):
            stain += 0.22 * weight * np.exp(-((xx / per_metre - lane - off + broad * 0.2) / 0.26) ** 2)
        stain += 0.30 * weight * np.exp(-((xx / per_metre - lane + broad * 0.15) / 0.2) ** 2) * (0.5 + noise(width, 14, 66, height))
    for _ in range(46):
        cx, cy, size = rng.choice([1.62, 4.87]) + rng.normal(0, 0.3), rng.uniform(0, 13), rng.uniform(0.02, 0.09)
        stain = np.maximum(stain, 0.8 * np.exp(-(((xx / per_metre - cx) ** 2 + (yy / per_metre - cy) ** 2) / size ** 2)))
    for cx, cy, size in ((2.1, 5.2, 0.34), (4.6, 1.5, 0.26), (1.2, 11.9, 0.3)):
        reach = np.hypot(xx / per_metre - cx, (yy / per_metre - cy) * 0.8) + ragged * 0.12 + broad * 0.12
        stain = np.maximum(stain, 0.75 * smooth(size, size * 0.55, reach))
    stain += 0.35 * smooth(0.55, 0.0, np.minimum(xx, width - xx) / per_metre)

    # Paint goes where wheels cross it and where the aggregate stands through; the pits keep theirs.
    grain = resize(scan('Asphalt031', 'Displacement'), 340, 340)
    grain = np.tile(grain, (height // 340 + 1, width // 340 + 1))[:height, :width]
    grain = (grain - grain.mean()) / grain.std()
    paint = 0.62 + 0.55 * (noise(width, 12, 67, height) - 0.5) - 0.16 * grain + 0.25 * (noise(width, 70, 68, height) - 0.5)
    paint = np.clip(smooth(0.30, 0.62, paint) * (1.0 - 0.9 * np.clip(crack, 0, 1)), 0.0, 1.0)

    packed = np.stack([np.clip(tone, 0, 1), np.clip(crack, 0, 1), np.clip(stain, 0, 1), paint], -1)
    Image.fromarray((packed * 255 + 0.5).astype(np.uint8), 'RGBA').save(OUT / 'road_wear.png')
    print('road_wear: cracked', round(float(crack.mean()), 3), 'paint left', round(float(paint.mean()), 2))


# ---------------------------------------------------------------------------------------------------- preview

def preview():
    """A quick look without the engine: each layer lit from low on one side, and the grass sheet over grey."""
    sun = np.array([-0.62, -0.5, 0.6], np.float32)
    sun /= np.linalg.norm(sun)
    names = ['dry', 'green', 'earth', 'gravel', 'leaves', 'needles', 'chaff', 'moss']
    tiles = []
    for name in names:
        c = np.asarray(Image.open(OUT / f'ground_{name}_c.png'), np.float32) / 255.0
        n = np.asarray(Image.open(OUT / f'ground_{name}_n.png'), np.float32) / 255.0
        x, y = n[..., 0] * 2 - 1, n[..., 1] * 2 - 1
        z = np.sqrt(np.clip(1 - x * x - y * y, 0.05, 1))
        light = np.clip(x * sun[0] + y * sun[1] + z * sun[2], 0, 1) * 1.15 + 0.42 * n[..., 3]
        tiles.append((to_srgb(to_linear(c[..., :3]) * light[..., None]) * 255).astype(np.uint8))
    sheet = Image.new('RGB', (4 * 640, 2 * 640))
    for index, tile in enumerate(tiles):
        sheet.paste(Image.fromarray(tile).crop((0, 0, 640, 640)), ((index % 4) * 640, (index // 4) * 640))
    sheet.save(OUT / 'preview_layers.jpg', quality=90)
    grass_sheet = Image.open(OUT / 'grass_sheet.png')
    back = Image.new('RGBA', grass_sheet.size, (112, 100, 78, 255))
    cutout = np.asarray(grass_sheet).copy()
    cutout[..., 3] = np.where(cutout[..., 3] > 85, 255, 0)
    back.alpha_composite(Image.fromarray(cutout, 'RGBA'))
    back.convert('RGB').save(OUT / 'preview_grass.jpg', quality=90)


if __name__ == '__main__':
    OUT.mkdir(parents=True, exist_ok=True)
    wanted = sys.argv[1:] or ['layers', 'grass', 'road', 'preview']
    for step in wanted:
        {'layers': layers, 'grass': grass, 'road': road, 'preview': preview, 'woods': woods}[step]()
