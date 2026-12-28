"""The puffs of cloud a jumping player falls past (M_DropPuffs, IronveilDropCloudModel.cpp).

Four of them, each worked out as a real heap of cloud, and looked at from the front: how much of what lies behind it hides,
and how bright it is with the sun on its right, on its left and over it. The game mixes those three by where its sun stands
to the eye, so that one small picture is lit rightly from every side. Red: from the right. Green: from the left. Blue: from
above. Alpha: how thick.

    python Tools/BuildDropClouds.py [folder]
"""
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ItemModeller import OUT  # noqa: E402

#: The side of one puff's picture, and of the block of air it is worked out in.
SIDE, CELLS = 256, 128
#: Of each: its seed, the lumps it is grown from (across, up, and how wide, in half blocks), and how far the air has eaten into them.
PUFFS = (
    (212, ((-0.45, -0.14, 0.44), (-0.10, 0.02, 0.60), (0.29, -0.09, 0.49), (0.57, -0.17, 0.31)), 1.0),
    (124, ((-0.52, -0.17, 0.35), (-0.22, -0.07, 0.49), (0.17, 0.05, 0.57), (0.50, -0.10, 0.42)), 1.1),
    (236, ((-0.53, -0.09, 0.39), (-0.17, 0.09, 0.47), (0.09, -0.12, 0.52), (0.45, 0.02, 0.47)), 1.15),
    (247, ((-0.38, 0.03, 0.49), (0.02, -0.12, 0.44), (0.34, 0.07, 0.39), (0.60, -0.12, 0.29)), 1.25))
#: The game's card shows so much of the picture's height, above and below its middle (HeapHeight there): a heap taller than
#: that ended in a ruled line.
TALL = 0.64
#: How quickly the light is lost on its way in, and the sight on its way through; how much light comes from all round.
LOST, HIDES, ALL_ROUND = 5.0, 3.4, 0.16
#: The level a heap stands on, in half blocks: under it the cloud ends within a few metres, as it does where the rising air
#: turns to cloud. Left to the noise, one was two tufts with a tail hanging from it (drop's world, round 3, 2026-12-27).
FOOT = -0.27


def noise(seed, cells):
    """Lumps from a third of the block down to its cells, 0 in the mean and 1 in the spread."""
    steps = np.fft.fftfreq(cells) * cells
    far = np.sqrt(sum(axis ** 2 for axis in np.meshgrid(steps, steps, steps, indexing='ij')))
    waves = np.fft.fftn(np.random.default_rng(seed).normal(size=(cells,) * 3))
    grown = np.real(np.fft.ifftn(waves / np.maximum(far, 2.0) ** 2.2 * (far > 0)))
    return (grown - grown.mean()) / grown.std()


def heap(seed, lumps, eaten):
    """How dense the air is, by across, up and toward the eye: lumps grown into one another over a flatter foot, frayed all over."""
    at = (np.arange(CELLS) + 0.5) / CELLS * 2 - 1
    across, up, toward = np.meshgrid(at, at, at, indexing='ij')
    random = np.random.default_rng(seed)
    grown = np.zeros((CELLS,) * 3)
    for x, y, wide in lumps:
        z = random.uniform(-0.16, 0.16)
        high = up - y
        high = np.where(high < 0, high * 1.45, high)
        out = np.sqrt((across - x) ** 2 + high ** 2 + (toward - z) ** 2) / wide
        grown += np.exp(-2.6 * out ** 2)
    # Nothing may reach the card's edge, or it is seen cut off there: the air thins toward it, so the lumps end by themselves.
    edge = np.clip(((np.abs(across) ** 2.6 + np.abs(up / TALL) ** 2.6) ** (1 / 2.6) - 0.62) / 0.36, 0, 1)
    air = noise(seed, CELLS)
    under = np.clip((FOOT + 0.09 * air - up) / 0.24, 0, 1)
    body = np.minimum(grown, 1.2) - 0.36 + air * 0.28 * eaten - 1.5 * edge ** 1.5 - 1.5 * under
    return np.clip(body * 1.9, 0, 1)


def lit(dense, axis, forward):
    """The share of a light that shines along one axis which is left at each place."""
    before = np.cumsum(dense if forward else np.flip(dense, axis), axis=axis)
    return np.exp(-LOST * (before if forward else np.flip(before, axis)) / CELLS * 2)


def picture(seed, lumps, eaten):
    dense = heap(seed, lumps, eaten)
    step = 2.0 / CELLS
    # From the eye inward.
    passed = np.cumsum(np.flip(dense, 2), axis=2) * step
    seen = np.exp(-HIDES * passed)
    kept = np.concatenate([np.ones(dense.shape[:2] + (1,)), seen], 2)
    share = kept[..., :-1] - kept[..., 1:]
    hidden = share.sum(2)
    out = []
    for axis, forward in ((0, False), (0, True), (1, False)):
        light = ALL_ROUND + (1 - ALL_ROUND) * lit(dense, axis, forward)
        out.append((np.flip(light, 2) * share).sum(2) / np.maximum(hidden, 1e-4))
    out.append(hidden)
    flat = [np.asarray(Image.fromarray(np.flipud(channel.T).astype(np.float32)).resize((SIDE, SIDE), Image.BICUBIC)) for channel in out]
    alpha = np.clip(flat[3], 0, 1)
    # Outside it the light runs on, so no dark rim grows in the small mips.
    mean = [float((c * alpha).sum() / alpha.sum()) for c in flat[:3]]
    return np.stack([np.clip(c * np.minimum(alpha * 30, 1) + m * (1 - np.minimum(alpha * 30, 1)), 0, 1) for c, m in zip(flat[:3], mean)] + [alpha], -1)


def save(folder):
    cells = [picture(*puff) for puff in PUFFS]
    sheet = np.concatenate([np.concatenate(cells[:2], 1), np.concatenate(cells[2:], 1)], 0)
    os.makedirs(folder, exist_ok=True)
    Image.fromarray((sheet * 255 + 0.5).astype(np.uint8), 'RGBA').save(os.path.join(folder, 'DropPuffs.png'))


if __name__ == '__main__':
    save(sys.argv[1] if len(sys.argv) > 1 else OUT)
