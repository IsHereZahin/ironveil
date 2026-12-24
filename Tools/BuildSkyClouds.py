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
SHADE = 1.5
# Clouds left out, as (azimuth, elevation, radius) in degrees: a hollow ring of a wisp that the eye found again in every
# view to the east (gate 2, 2026-12-24).
LEFT_OUT = ((76.0, 25.6, 6.5),)


def box(values, half, axis, wrap):
    """A box average 2 * half + 1 wide along one axis: wrapped round the panorama's seam, or edge-clamped."""
    if half < 1:
        return values
    pad = [(0, 0), (0, 0)]
    pad[axis] = (half + 1, half)
    padded = np.pad(values, pad, mode='wrap' if wrap else 'edge')
    # Summed in double: over thousands of pixels a float's rounding would show as bands.
    total = np.cumsum(padded, axis=axis, dtype=np.float64)
    upper = np.take(total, np.arange(2 * half + 1, total.shape[axis]), axis=axis)
    lower = np.take(total, np.arange(0, total.shape[axis] - 2 * half - 1), axis=axis)
    return ((upper - lower) / (2 * half + 1)).astype(np.float32)


def blur(values, radius):
    """About a Gaussian blur of radius (sigma) pixels: three box passes each way, wrapped across the seam."""
    half = max(int(round(radius * 0.9)), 1)
    for _ in range(3):
        values = box(values, half, 1, True)
        values = box(values, half, 0, False)
    return values


def wide_blur(values, radius):
    """blur() for a radius of many pixels, worked out at an eighth of the size: the same picture for a fraction of the time."""
    rows, columns = values.shape
    small = values.reshape(rows // 8, 8, columns // 8, 8).mean(axis=(1, 3))
    small = blur(small, radius / 8.0).astype(np.float32)
    return np.asarray(Image.fromarray(small).resize((columns, rows), Image.BICUBIC))


def smoothstep(edge0, edge1, x):
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def main():
    source, target = sys.argv[1], sys.argv[2]
    target_width = int(sys.argv[3]) if len(sys.argv) > 3 else 4096
    panorama = Image.open(source).convert('RGB')
    full_w, full_h = panorama.size
    # Worked out at twice the size and halved at the end where the photograph is that large, so its compression noise
    # averages out.
    halved = target_width * 2 <= full_w
    width = target_width * 2 if halved else target_width
    sky = panorama.crop((0, 0, full_w, full_h // 2)).resize((width, width // 4), Image.LANCZOS)
    rgb = np.asarray(sky, dtype=np.float32) / 255.0
    height = rgb.shape[0]
    elevation = 90.0 * (1.0 - (np.arange(height) + 0.5) / height)[:, None] * np.ones((1, width), np.float32)
    azimuth = 360.0 * (np.arange(width) + 0.5)[None, :] / width * np.ones((height, 1), np.float32)

    # The sun: the brightest spot, found on a softened copy so a single hot pixel cannot win.
    glow = wide_blur(rgb.mean(axis=2), width / 512.0)
    sun_row, sun_col = np.unravel_index(np.argmax(glow), glow.shape)
    sun_el = np.radians(elevation[sun_row, 0])
    sun_az = np.radians(azimuth[0, sun_col])
    el = np.radians(elevation)
    az = np.radians(azimuth)

    def degrees_from(center_az, center_el):
        return np.degrees(np.arccos(np.clip(
            np.sin(el) * np.sin(center_el) + np.cos(el) * np.cos(center_el) * np.cos(az - center_az), -1.0, 1.0)))

    from_sun = degrees_from(sun_az, sun_el)

    # Clear sky is blue (B well over R); cloud is grey or white. A pixel nearly as blue as the bluest sky round it seeds
    # the clear sky (so the paler sky by the sun and the horizon seeds too); the seeds are then spread under the clouds
    # by normalised blurs, each wider one filling only what the narrower left empty, so every cloud pixel has the blue
    # that lies behind it.
    # The colour of a compressed photograph is coarse and noisy where its light is not: left as it is, it cut the
    # clouds' edges into specks (gate 1, 2026-12-23).
    blueness = blur(rgb[..., 2] - rgb[..., 0], width / 2700.0)
    soft_max = wide_blur(np.maximum(blueness, 0.0) ** 4, width / 48.0) ** 0.25
    seed = smoothstep(0.7, 0.85, blueness / np.maximum(soft_max, 0.02))
    clear = np.zeros_like(rgb)
    filled = np.zeros(blueness.shape, np.float32)
    for radius in (width / 96.0, width / 32.0, width / 10.0):
        weight = wide_blur(seed, radius)
        share = np.clip(weight * 8.0, 0.0, 1.0) * (1.0 - filled)
        for channel in range(3):
            clear[..., channel] += share * wide_blur(rgb[..., channel] * seed, radius) / np.maximum(weight, 1e-6)
        filled += share
    clear /= np.maximum(filled, 1e-6)[..., None]
    clear_blueness = np.maximum(clear[..., 2] - clear[..., 0], 0.02)

    # How much of the clear sky's blue a pixel has lost is how much cloud is in front of it, in proportion: a curve that
    # rose faster cut the wisps between the clouds out and filled the veils in to solid white (round 14). By the sun the
    # sky itself is nearly white and the measure is mostly noise: the floor under the clear sky's blue keeps it from being
    # blown up.
    lost = np.clip((clear_blueness - blueness) / np.maximum(clear_blueness, 0.1), 0.0, 1.0)
    cover = np.clip((lost - 0.07) / 0.83, 0.0, 1.0)
    # Brighter or darker than the clear sky also means cloud (white tops, grey bases).
    light = blur(rgb.mean(axis=2), width / 4000.0)
    contrast = np.abs(light - clear.mean(axis=2))
    cover = np.maximum(cover, smoothstep(0.05, 0.25, contrast) * smoothstep(0.05, 0.4, lost))
    # Nothing but cloud is darker than the clear sky round it: the shaded undersides toward the sun, too blue for the
    # measure above, were holes with the sky showing through.
    shaded = smoothstep(0.05, 0.16, clear.mean(axis=2) - light)
    cover = np.maximum(cover, shaded)
    # A cloud's blue-grey shade is as blue as the sky behind it and would be a hole in the middle of it: what is cloud
    # all round is cloud.
    cover = np.maximum(cover, smoothstep(0.45, 0.85, blur(cover, width / 700.0)))
    cover = np.maximum(cover, smoothstep(0.6, 0.85, wide_blur(cover, width / 220.0)))
    # Between a cloud's bright rim and its dark underside runs a band exactly as bright as the sky: cloud as well.
    cover = np.maximum(cover, smoothstep(0.06, 0.2, wide_blur(shaded, width / 130.0)) * smoothstep(0.35, 0.55, wide_blur(cover, width / 130.0)))
    # No photographed sun or glare (the game's atmosphere draws its own), and nothing at the horizon itself, where the
    # game's haze and far hills take over.
    cover *= smoothstep(3.0, 11.0, from_sun)
    cover *= smoothstep(0.5, 4.0, elevation)
    for left_az, left_el, radius in LEFT_OUT:
        cover *= smoothstep(radius * 0.75, radius, degrees_from(np.radians(left_az), np.radians(left_el)))

    # The cloud's own colour: the photograph with the clear sky's share taken back out, then pulled toward grey so no
    # blue tint is left. Thin edges hold too little of it to be measured: they take the colour of the cloud beside them.
    alpha = cover[..., None]
    cloud = np.clip((rgb - (1.0 - alpha) * clear) / np.maximum(alpha, 0.3), 0.0, 1.0)
    weight = cover ** 3
    near = np.stack([wide_blur(cloud[..., channel] * weight, width / 500.0) for channel in range(3)], axis=2)
    near /= np.maximum(wide_blur(weight, width / 500.0), 1e-4)[..., None]
    sure = smoothstep(0.35, 0.9, cover)[..., None]
    cloud = np.clip(near, 0.0, 1.0) * (1.0 - sure) + cloud * sure
    grey = cloud.mean(axis=2, keepdims=True)
    cloud = grey + (cloud - grey) * 0.35
    # The sunlit tops come to white and the shaded undersides stay a clear step darker. What counts as a sunlit top is
    # measured ring by ring round the sun: the photograph's glare had burnt the clouds near it out to one flat white.
    rings = np.arange(5.0, 140.0, 10.0)
    solid = cover > 0.8
    tops = [np.percentile(grey[..., 0][solid & (np.abs(from_sun - ring) < 10.0)], 97) if np.any(solid & (np.abs(from_sun - ring) < 10.0)) else np.nan for ring in rings]
    known = ~np.isnan(tops)
    top = np.interp(from_sun, rings[known], np.asarray(tops)[known]).astype(np.float32)[..., None]
    cloud = np.clip(cloud / top, 0.0, 1.0)
    # A wisp thin enough to see the sky through is lit all through: its measured colour is mostly the photograph's own
    # darker sky, which left smudges on the game's. Not so a thick cloud's own thin edge, which keeps that cloud's colour.
    wisp = (1.0 - smoothstep(0.25, 0.75, cover)) * (1.0 - smoothstep(0.01, 0.12, wide_blur(weight, width / 250.0)))
    cloud = np.maximum(cloud, 0.93 * wisp[..., None])
    # The game's film curve presses bright greys together: spread here, the shade under a cloud reaches the screen as deep
    # as it is in the photograph.
    cloud = cloud ** SHADE

    out = np.concatenate([cloud, cover[..., None]], axis=2)
    if halved:
        # With the colours weighted by their cover, so clear sky never bleeds into an edge.
        out[..., :3] *= np.maximum(out[..., 3:], 1e-3)
        out = (out[0::2, 0::2] + out[1::2, 0::2] + out[0::2, 1::2] + out[1::2, 1::2]) / 4.0
        out[..., :3] = np.clip(out[..., :3] / np.maximum(out[..., 3:], 1e-3), 0.0, 1.0)
    Image.fromarray((out * 255.0 + 0.5).astype(np.uint8), mode='RGBA').save(target)
    print('sun at azimuth %.1f (of 360 across the image), elevation %.1f; cloud cover %.0f%%; %dx%d -> %s' % (
        np.degrees(sun_az), np.degrees(sun_el), cover.mean() * 100.0, out.shape[1], out.shape[0], target))


if __name__ == '__main__':
    main()
