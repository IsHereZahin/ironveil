"""The aircraft bunker's own sheets: its cast concrete, and the clear cards' wire, lattice and grass."""
import os

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
#: The map's own photographs: this tree's, or for a worktree without them the main tree's, three folders up, which are only read.
PHOTOS = next(folder for folder in (os.path.join(ROOT, *up, 'Local', 'Sources') for up in ((), ('..',) * 3)) if os.path.isdir(os.path.join(folder, 'CC0')))


def load(name, size=None):
    image = Image.open(os.path.join(PHOTOS, name))
    if size:
        image = image.resize((size, size), Image.LANCZOS)
    return np.asarray(image, np.float32) / 255


def linear(v):
    return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)


def stored(v):
    v = np.clip(v, 0, 1)
    return np.where(v <= 0.0031308, v * 12.92, 1.055 * v ** (1 / 2.4) - 0.055)


def blurred(a, across, down):
    """A soft copy that goes on over the sheet's edges; across and down in pixels."""
    fx, fy = np.fft.rfftfreq(a.shape[1]), np.fft.fftfreq(a.shape[0])
    return np.fft.irfft2(np.fft.rfft2(a) * np.exp(-2 * np.pi ** 2 * ((fx * across) ** 2 + (fy[:, None] * down) ** 2)), a.shape).astype(np.float32)


def even(a):
    """Spread of one, about zero."""
    return (a - a.mean()) / max(a.std(), 1e-9)


# ---------------------------------------------------------------------------------------------------------------------
# Concrete cast against boards.

#: The sheet's side in pixels and in metres. It repeats, but its panels are staggered and its marks lie nowhere alike.
CAST, CAST_WIDE = 2048, 5.0
#: Mean of what is stored, as the wall material wants it of a finish (ScanMean, IronveilMapWallArt.cpp).
CAST_MEAN = 0.45
#: The boards' height and the steps between them (m), the pours' height and the shutters' width.
BOARD, STEP, POUR, SHUTTER = 0.2, 0.0007, 2.5, 2.5


def cast_sheet():
    """
    Concrete as it comes out of a form: boards, each with its own tone, the shutters' joints, a pour every two metres and a half, the holes
    of the ties, some of them plugged and some with a run of rust under them, and pores. Returns colour (its alpha: how much is left where
    holes, joints and runs darken, for upright faces alone) and relief.
    """
    n, metre = CAST, CAST / CAST_WIDE
    rng = np.random.default_rng(41)
    noise = lambda across, down: even(blurred(rng.standard_normal((n, n)).astype(np.float32), across * metre, down * metre))  # noqa: E731
    y, x = np.mgrid[0:n, 0:n].astype(np.float32) / metre
    wrap = lambda d: (d + CAST_WIDE / 2) % CAST_WIDE - CAST_WIDE / 2  # noqa: E731
    # The map's own scan of cast concrete, once as it lies and once cut into the boards; what is broader than a board is taken out of it.
    scan = load('CC0/ambientCG/Concrete042A/Concrete042A_2K-JPG_Color.jpg', n // 2)[..., :3]
    scan = np.log(np.maximum(linear(scan).mean(-1), 1e-4))
    scan = even(scan - 0.6 * blurred(scan, 0.55 * metre, 0.55 * metre))
    tops = np.concatenate([[0], np.cumsum(rng.uniform(0.85, 1.15, int(round(CAST_WIDE / BOARD))))])
    tops = tops / tops[-1] * n
    tone, lift, ends, boarded = (np.zeros((n, n), np.float32) for _ in range(4))
    for low, high in zip(np.round(tops[:-1]).astype(int), np.round(tops[1:]).astype(int)):
        butt, shift = rng.integers(0, n), rng.integers(0, n // 2, 2)
        first = (np.arange(n) - butt) % n < n * rng.uniform(0.35, 0.65)
        for part in (first, ~first):
            tone[low:high, part], lift[low:high, part] = rng.normal(0, 1, 2)
        for edge in np.nonzero(np.diff(first.astype(int), append=first[:1].astype(int)))[0]:
            ends[low:high] = np.maximum(ends[low:high], np.exp(-(np.minimum(abs(np.arange(n) - edge), n - abs(np.arange(n) - edge)) / 1.3) ** 2))
        rows = (np.arange(low, high) + shift[0]) % (n // 2)
        boarded[low:high] = scan[rows][:, (np.arange(n) + shift[1]) % (n // 2)]
    whole = np.tile(scan, (2, 2))
    whole[n // 2:] = np.roll(whole[n // 2:], n // 5, 1)[:, ::-1]
    from_top = np.min([np.abs(np.arange(n)[:, None] - top) for top in tops], 0).astype(np.float32)
    between = np.exp(-(from_top / 1.2) ** 2) * np.clip(0.55 + 0.45 * noise(0.5, 0.01), 0, 1.3)
    # Joints between shutters, staggered from pour to pour, and the pours' own uneven line with what has run out of it.
    pour = np.floor(y / POUR)
    upright = np.abs((x - 0.5 * SHUTTER * (pour % 2) + SHUTTER / 2) % SHUTTER - SHUTTER / 2)
    wander = 0.012 * blurred(rng.standard_normal((n, n)).astype(np.float32), 0.25 * metre, 60 * metre) / 0.004
    level = (y - np.clip(wander, -0.02, 0.02) + POUR / 2) % POUR - POUR / 2
    joint = np.exp(-(upright / 0.0045) ** 2) * 0.8 + 0.12 * np.exp(-(upright / 0.05) ** 2)
    seam = np.exp(-(level / 0.006) ** 2) + 0.35 * np.exp(-(level / 0.05) ** 2)
    streaks = np.clip(noise(0.022, 0.5) * 0.5 + noise(0.09, 0.8) * 0.5, 0, None)
    run = np.where(level > 0, np.exp(-level / 0.45), 0) * streaks
    dark, rust, height = joint * 0.30 + seam * 0.42 + run * 0.10, np.zeros((n, n), np.float32), np.zeros((n, n), np.float32)
    light = 0.5 * np.exp(-((level + 0.05) / 0.05) ** 2) * np.clip(noise(0.3, 0.05), 0, 1)
    for across in range(4):
        for down in range(4):
            fate = rng.random()
            if fate < 0.3:
                continue
            at = SHUTTER / 4 + across * SHUTTER / 2 + rng.normal(0, 0.015) + SHUTTER / 2 * (down // 2 % 2), 0.55 + down * POUR / 2 + rng.normal(0, 0.012)
            dx, dy = wrap(x - at[0]), wrap(y - at[1])
            far = np.hypot(dx, dy)
            if fate < 0.6:
                # Plugged with mortar, a shade off the face and a little deeper.
                light += 0.8 * np.clip((0.030 - far) / 0.007, 0, 1) * (1 if fate < 0.45 else -1)
                height -= 0.0015 * np.clip((0.030 - far) / 0.007, 0, 1)
                continue
            dark += 0.95 * np.clip((0.017 - far) / 0.004, 0, 1) + 0.15 * np.exp(-(far / 0.05) ** 2)
            height -= 0.008 * np.clip((0.017 - far) / 0.005, 0, 1)
            # Only some have wept, long or short.
            if rng.random() < 0.5:
                continue
            long = rng.uniform(0.04, 0.22)
            tail = np.where(dy > 0, np.exp(-(dx / (0.012 + 0.02 * np.clip(dy, 0, 1))) ** 2) * np.exp(-np.clip(dy, 0, 9) / long), 0) * np.clip(0.75 + 0.3 * streaks, 0, 1.2)
            dark += 0.28 * tail
            rust += tail * (1.2 if fate > 0.8 else 0.2)
    pores = np.zeros((n, n), np.float32)
    for px, py, size in zip(rng.integers(0, n, 2600), rng.integers(0, n, 2600), rng.gamma(2.0, 0.42, 2600) + 0.5):
        reach = int(size * 2) + 2
        j, i = np.arange(py - reach, py + reach + 1), np.arange(px - reach, px + reach + 1)
        spot = np.clip(size + 0.6 - np.hypot((j - py)[:, None] * 1.25, i - px), 0, 1)
        pores[np.ix_(j % n, i % n)] = np.maximum(pores[np.ix_(j % n, i % n)], spot)
    # The tone of it all, as shares of its mean.
    face = 1 + 0.045 * whole + 0.035 * boarded + 0.020 * tone + 0.030 * noise(0.35, 0.3) + 0.018 * even(rng.standard_normal((n, n)))
    face *= (1 - 0.13 * between) * (1 - 0.12 * ends) * (1 - 0.42 * pores) * (1 + 0.10 * light)
    hue = noise(0.6, 0.5)[..., None] * np.array([0.012, 0.0, -0.016]) + rust[..., None] * np.array([0.10, -0.06, -0.20])
    color = face[..., None] * (1 + hue)
    color = color / color.mean((0, 1)) * CAST_MEAN
    left = np.clip(1 - dark, 0.05, 1)
    height += lift * STEP - 0.0012 * between - 0.0012 * ends - 0.0022 * pores - 0.0014 * np.exp(-(upright / 0.005) ** 2) - 0.0025 * np.exp(-(level / 0.006) ** 2)
    height = blurred(height, 0.8, 0.8)
    grain = np.tile(load('CC0/ambientCG/Concrete042A/Concrete042A_2K-JPG_NormalDX.jpg', n // 2)[..., :2] * 2 - 1, (2, 2, 1)) * 0.38
    slope = np.stack([(np.roll(height, 1, 1) - np.roll(height, -1, 1)), (np.roll(height, 1, 0) - np.roll(height, -1, 0))], -1) * metre / 2
    tilt = grain + slope * 0.9
    relief = np.dstack([tilt, np.ones((n, n))])
    relief /= np.linalg.norm(relief, axis=-1, keepdims=True)
    picture = lambda a, mode: Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype('uint8'), mode)  # noqa: E731
    return picture(np.dstack([stored(color), left]), 'RGBA'), picture(relief * 0.5 + 0.5, 'RGB')


# ---------------------------------------------------------------------------------------------------------------------
# The clear cards.

#: Bunker_wire.png, twice as high as wide. From the top by V: the mast's lattice (two bays along U); an empty part where the fence's look draws its wire from
#: post to post (U 0 to WIRE_U, WIRE_HIGH up V) and beside it a post's forked top (POST_U, POST_CARD wide); and a strip of the map's own short grass,
#: GRASS metres long and high, three tufts that each run out to nothing at both ends (TUFTS, by U); then, by coat, a crate's long and short side.
WIRE_SHEET, WIRE_HIGH, POST_CARD = 512, 2.5, 0.8
LATTICE_V, FENCE_V, GRASS_V = (0.0, 0.25), (0.2575, 0.5), (0.51, 0.60)
TUFTS = ((0.008, 0.238), (0.262, 0.576), (0.600, 0.992))
WIRE_U, POST_U, GRASS = 0.78, (0.8, 0.98), (1.8, 0.32)
CRATE_V, CRATE_LONG, CRATE_SHORT = dict(olive=(0.612, 0.800), brown=(0.806, 0.994)), (0.004, 0.612), (0.628, 0.996)
#: How much of a crate's height is its lid.
CRATE_LID = 0.2


def wire_sheet():
    """The sheet of the clear cards: steel bars and wire, their cover in alpha, drawn four times as large and shrunk."""
    big, half = WIRE_SHEET * 4, WIRE_SHEET * 2
    cover = Image.new('L', (big, big), 0)
    draw = ImageDraw.Draw(cover)
    bar = 58
    for bay in range(2):
        x0, x1 = bay * half, (bay + 1) * half
        draw.line([(x0, 0), (x1, half)], fill=255, width=bar)
        draw.line([(x0, half), (x1, 0)], fill=255, width=bar)
        draw.line([(x0, 0), (x0, half)], fill=255, width=bar)
    draw.line([(big, 0), (big, half)], fill=255, width=bar)
    # Under it lies the fence's cell, clear: its look draws wire and forks itself, for out of a sheet's holes they broke into dots far off.
    draw.rectangle([0, half, big, big], fill=0)
    alpha = np.asarray(cover.resize((WIRE_SHEET, WIRE_SHEET), Image.BOX), np.float32) / 255
    rng = np.random.default_rng(7)
    rust = np.asarray(Image.fromarray((rng.random((32, 32)) * 255).astype('uint8')).resize((WIRE_SHEET, WIRE_SHEET), Image.BICUBIC), np.float32) / 255
    color = np.array([118, 122, 124.0]) * (1 - rust[..., None] * 0.5) + np.array([112, 84, 62.0]) * rust[..., None] * 0.5
    sheet = Image.new('RGBA', (WIRE_SHEET, WIRE_SHEET * 2))
    sheet.paste(Image.fromarray(np.dstack([color, alpha * 255]).clip(0, 255).astype('uint8'), 'RGBA'), (0, 0))
    low, high = (int(v * 2 * WIRE_SHEET) for v in GRASS_V)
    sheet.paste(grass_strip(high - low), (0, low))
    for coat, (first, last) in CRATE_V.items():
        for (u0, u1), metres in ((CRATE_LONG, 2.1), (CRATE_SHORT, 1.25)):
            x0, x1, y0, y1 = int(u0 * WIRE_SHEET), int(u1 * WIRE_SHEET), int(first * 2 * WIRE_SHEET), int(last * 2 * WIRE_SHEET)
            # A little more than the cell, so that nothing of the clear sheet comes in from beside it.
            side = crate_side(coat, metres).resize((x1 - x0, y1 - y0), Image.LANCZOS)
            sheet.paste(side.resize((x1 - x0 + 6, y1 - y0 + 4)), (x0 - 3, y0 - 2))
            sheet.paste(side, (x0, y0))
    return sheet


#: A crate's paint, and the bare wood where it has rubbed off (sRGB).
COATS = dict(olive=(92, 95, 72), brown=(118, 97, 76))
BARE = np.array([150, 128, 98.0])


def crate_side(coat, wide, high=1.28, metre=400):
    """One side of an army crate: planks behind a frame of battens, a lid with two catches, a yellow band; rubbed at the edges, dirty at the foot."""
    w, h = int(wide * metre), int(high * metre)
    rng = np.random.default_rng(int(wide * 100) + len(coat))
    y, x = np.mgrid[0:h, 0:w].astype(np.float32) / metre
    fine = lambda across, down: even(blurred(rng.standard_normal((h, w)).astype(np.float32), across * metre, down * metre))  # noqa: E731
    lid = CRATE_LID * high
    tone, raised = np.ones((h, w), np.float32), np.zeros((h, w), np.float32)
    # Planks with their gaps.
    for k, top in enumerate(np.arange(lid, high, (high - lid) / 5)):
        plank = (y >= top) & (y < top + (high - lid) / 5)
        tone[plank] *= 1 + rng.normal(0, 0.06)
        tone *= 1 - 0.55 * np.exp(-((y - top) / 0.006) ** 2)
    battens = [(0, 0.11), (wide - 0.11, wide)] + ([(wide / 2 - 0.62, wide / 2 - 0.51), (wide / 2 + 0.51, wide / 2 + 0.62)] if wide > 1.6 else [])
    for left, right in battens:
        raised = np.maximum(raised, ((x >= left) & (x < right) & (y > lid)).astype(np.float32))
    raised = np.maximum(raised, (y > high - 0.12).astype(np.float32))
    raised = np.maximum(raised, (y < lid).astype(np.float32))
    # Battens stand out: their own light, and their shadow down and to one side of them.
    shadow = np.clip(np.roll(raised, (int(0.028 * metre), int(0.012 * metre)), (0, 1)) - raised, 0, 1)
    tone *= (1 + 0.10 * raised) * (1 - 0.45 * blurred(shadow, 0.006 * metre, 0.006 * metre))
    rim = np.clip(raised - blurred(raised, 0.012 * metre, 0.012 * metre), 0, 1) * 2
    tone *= 1 + 0.05 * fine(0.12, 0.003) + 0.03 * fine(0.02, 0.02)
    rubbed = np.clip((rim + 0.22 * fine(0.05, 0.02) + 0.15 * fine(0.3, 0.2) - 0.62) * 4, 0, 1) * 0.75
    color = np.array(COATS[coat], np.float32) * tone[..., None]
    band = (np.abs(x - wide * 0.5) < 0.17) & (y > lid + 0.22) & (y < lid + 0.36)
    color = np.where((band & (fine(0.012, 0.008) < 1.6))[..., None], np.array([188, 150, 52.0]) * tone[..., None] * 0.95, color)
    rubbed[band] *= 0.3
    color = color * (1 - rubbed[..., None]) + BARE * tone[..., None] * rubbed[..., None]
    for at in (wide * 0.24, wide * 0.76):
        catch = (np.abs(x - at) < 0.035) & (np.abs(y - lid) < 0.075)
        color[(np.abs(x - at) < 0.045) & (np.abs(y - lid - 0.008) < 0.085)] *= 0.55
        color[catch] = np.array([96, 94, 88.0]) * (1 + 0.25 * (y[catch] < lid - 0.02))[:, None]
    dirt = np.exp(-(high - y) / 0.16) * np.clip(0.75 + 0.35 * fine(0.08, 0.05), 0, 1) * 0.6
    color = color * (1 - dirt[..., None]) + np.array([96, 84, 66.0]) * dirt[..., None]
    return Image.fromarray(np.dstack([color, np.full((h, w), 255.0)]).clip(0, 255).astype('uint8'), 'RGBA')


#: The rows of the map's grass sheet that short tufts stand in (pixels from its top), eight a row.
TUFT_ROWS = ((0, 162), (1772, 1905))


def grass_strip(high):
    """The strip's tufts (TUFTS), each of small ones from the map's own grass sheet: tallest somewhere in its middle, nothing left of it at its ends."""
    source, rng = Image.open(os.path.join(PHOTOS, 'Ground', 'grass_sheet.png')).convert('RGBA'), np.random.default_rng(19)
    metre, wide = WIRE_SHEET / GRASS[0], source.size[0] // 8
    strip = Image.new('RGBA', (WIRE_SHEET, high))
    for first, last in TUFTS:
        x0, x1 = first * WIRE_SHEET, last * WIRE_SHEET
        count, crown = int((x1 - x0) / metre / 0.04), rng.uniform(0.35, 0.65)
        for share in rng.permutation((np.arange(count) + 0.5) / count):
            (top, foot), column = TUFT_ROWS[rng.integers(0, 2)], rng.integers(0, 8)
            # From nothing at the ends up to its crown, no two blades alike.
            to_end = min(share, 1 - share) * (x1 - x0) / metre
            rise = min(share / crown, (1 - share) / (1 - crown))
            tall = metre * (0.03 + 0.26 * rise * min(1.0, to_end / 0.15) * rng.uniform(0.35, 1.05) ** 1.3)
            # No broader than leaves it whole within the tuft's own stretch.
            tall = min(tall, metre * 2 * to_end * (foot - top) / wide)
            tuft = source.crop((column * wide, top, (column + 1) * wide, foot))
            tuft = tuft.resize((max(2, int(wide * tall / (foot - top))), max(2, int(tall))), Image.LANCZOS)
            x = int(x0 + share * (x1 - x0) - tuft.size[0] / 2)
            strip.alpha_composite(tuft, (max(x, 0), high - tuft.size[1]))
    pixels = np.asarray(strip, np.float32) * (0.82, 0.93, 0.66, 1)
    return Image.fromarray(pixels.clip(0, 255).astype('uint8'), 'RGBA')
