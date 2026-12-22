"""Separate the clouds of a pure-sky panorama from its blue, for the sky dome (IronveilMapArt's photographed clouds).

Reads an equirectangular, tonemapped pure-sky photograph (zenith at the top row, the horizon at the middle row) and
writes the sky above the horizon as an RGBA image: alpha is how much cloud each pixel holds, and the colour is the
cloud's own, with the photograph's blue taken out from behind it. The game draws its own blue sky and sun, so the
clouds lie over them; the photograph's sun and the glare round it are left out.

    python Tools/BuildSkyClouds.py <panorama.jpg> <out.png> [width]

Needs Pillow and numpy.
"""
import sys

import numpy as np
from PIL import Image

Image.MAX_IMAGE_PIXELS = None


def box(values, half, axis, wrap):
    """A box average 2 * half + 1 wide along one axis: wrapped round the panorama's seam, or edge-clamped."""
    if half < 1:
        return values
    pad = [(0, 0), (0, 0)]
    pad[axis] = (half + 1, half)
    padded = np.pad(values, pad, mode='wrap' if wrap else 'edge')
    total = np.cumsum(padded, axis=axis)
    upper = np.take(total, np.arange(2 * half + 1, total.shape[axis]), axis=axis)
    lower = np.take(total, np.arange(0, total.shape[axis] - 2 * half - 1), axis=axis)
    return (upper - lower) / (2 * half + 1)


def blur(values, radius):
    """About a Gaussian blur of radius (sigma) pixels: three box passes each way, wrapped across the seam."""
    half = max(int(round(radius * 0.9)), 1)
    for _ in range(3):
        values = box(values, half, 1, True)
        values = box(values, half, 0, False)
    return values


def smoothstep(edge0, edge1, x):
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def main():
    source, target = sys.argv[1], sys.argv[2]
    width = int(sys.argv[3]) if len(sys.argv) > 3 else 4096
    panorama = Image.open(source).convert('RGB')
    full_w, full_h = panorama.size
    sky = panorama.crop((0, 0, full_w, full_h // 2)).resize((width, width // 4), Image.LANCZOS)
    rgb = np.asarray(sky, dtype=np.float64) / 255.0
    height = rgb.shape[0]
    elevation = 90.0 * (1.0 - (np.arange(height) + 0.5) / height)[:, None] * np.ones((1, width))
    azimuth = 360.0 * (np.arange(width) + 0.5)[None, :] / width * np.ones((height, 1))

    # The sun: the brightest spot, found on a softened copy so a single hot pixel cannot win.
    glow = blur(rgb.mean(axis=2), width / 512.0)
    sun_row, sun_col = np.unravel_index(np.argmax(glow), glow.shape)
    sun_el = np.radians(elevation[sun_row, 0])
    sun_az = np.radians(azimuth[0, sun_col])
    el = np.radians(elevation)
    az = np.radians(azimuth)
    from_sun = np.degrees(np.arccos(np.clip(
        np.sin(el) * np.sin(sun_el) + np.cos(el) * np.cos(sun_el) * np.cos(az - sun_az), -1.0, 1.0)))

    # Clear sky is blue (B well over R); cloud is grey or white. A pixel nearly as blue as the bluest sky round it seeds
    # the clear sky (so the paler sky by the sun and the horizon seeds too); the seeds are then spread under the clouds
    # by normalised blurs, each wider one filling only what the narrower left empty, so every cloud pixel has the blue
    # that lies behind it.
    blueness = rgb[..., 2] - rgb[..., 0]
    soft_max = blur(np.maximum(blueness, 0.0) ** 4, width / 48.0) ** 0.25
    seed = smoothstep(0.7, 0.85, blueness / np.maximum(soft_max, 0.02))
    clear = np.zeros_like(rgb)
    filled = np.zeros(blueness.shape)
    for radius in (width / 96.0, width / 32.0, width / 10.0):
        weight = blur(seed, radius)
        share = np.clip(weight * 8.0, 0.0, 1.0) * (1.0 - filled)
        for channel in range(3):
            clear[..., channel] += share * blur(rgb[..., channel] * seed, radius) / np.maximum(weight, 1e-6)
        filled += share
    clear /= np.maximum(filled, 1e-6)[..., None]
    clear_blueness = np.maximum(clear[..., 2] - clear[..., 0], 0.02)

    # How much of the clear sky's blue a pixel has lost is how much cloud is in front of it.
    cover = np.clip(1.0 - blueness / clear_blueness, 0.0, 1.0)
    cover = smoothstep(0.18, 0.75, cover)
    # Brighter or darker than the clear sky also means cloud (white tops, grey bases).
    contrast = np.abs(rgb.mean(axis=2) - clear.mean(axis=2))
    cover = np.maximum(cover, smoothstep(0.06, 0.2, contrast) * smoothstep(0.08, 0.3, cover))
    # No photographed sun or glare (the game's atmosphere draws its own), and nothing at the horizon itself, where the
    # game's haze and far hills take over.
    cover *= smoothstep(12.0, 28.0, from_sun)
    cover *= smoothstep(0.5, 4.0, elevation)

    # The cloud's own colour: the photograph with the clear sky's share taken back out, then pulled toward grey so no
    # blue tint is left at thin edges.
    alpha = cover[..., None]
    cloud = (rgb - (1.0 - alpha) * clear) / np.maximum(alpha, 0.05)
    cloud = np.where(alpha > 0.05, cloud, rgb)
    grey = cloud.mean(axis=2, keepdims=True)
    cloud = np.clip(grey + (cloud - grey) * 0.5, 0.0, 1.0)

    out = np.concatenate([cloud, cover[..., None]], axis=2)
    Image.fromarray((out * 255.0 + 0.5).astype(np.uint8), mode='RGBA').save(target)
    print('sun at azimuth %.1f (of 360 across the image), elevation %.1f; cloud cover %.0f%%; %dx%d -> %s' % (
        np.degrees(sun_az), np.degrees(sun_el), cover.mean() * 100.0, width, height, target))


if __name__ == '__main__':
    main()
