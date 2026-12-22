"""Paint the Brackenford slice's own textures: its standing wheat, the corner shop's sign and the far trees.

    python Tools/BuildSliceTextures.py <out folder> <font.ttf>

Writes four PNGs into the folder (the map generator imports them from Local/Sources/Slice, IronveilMapSlice):
- wheat_stalks.png, 512 square, repeating across: the crop seen from the side, its ears in the top quarter over
  stalks 1 to 2 cm wide and the dark gaps between them, down to its foot at the bottom row;
- wheat_heads.png, 256 square, repeating both ways: the same crop seen from above, a mat of ears;
- shop_sign.png, 2048 x 128: the shop's name in white on its blue board, painted for a board 17.6 times as wide as it
  is high (the texture is stretched to a power of two afterwards, so the letters come out true on the board);
- far_trees.png, 512 square with alpha: eight trees for the cards on the hills round the slice, each in a cell 128
  wide and 256 high, the conifers along the top row (two firs, a tall pine, a spruce) and the autumn broadleaves along
  the bottom (orange, red, gold, late green), lit from the upper left, their colour run out past their outlines so the
  smaller mips keep no dark fringe.

The lettering is the engine's own Roboto Bold (Engine/Content/Slate/Fonts, Apache 2.0). Needs Pillow and numpy.
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

# Painted at twice the size and scaled down, for soft edges.
SCALE = 2


def gradient(top, foot, height, width):
    """A colour running from top (row 0) to foot (the last row), as a float image."""
    t = np.linspace(0.0, 1.0, height)[:, None, None]
    return np.asarray(top, float) * (1.0 - t) + np.asarray(foot, float) * t + np.zeros((height, width, 3))


def noisy(rng, image, strength, blur_cells):
    """Soft blotches over an image: coarse noise scaled up, so the gaps are not one flat colour."""
    height, width = image.shape[:2]
    coarse = rng.uniform(-1.0, 1.0, (max(height // blur_cells, 2), max(width // blur_cells, 2)))
    field = np.asarray(Image.fromarray(((coarse + 1.0) * 127.5).astype(np.uint8)).resize((width, height), Image.BICUBIC), float) / 127.5 - 1.0
    return image * (1.0 + strength * field[:, :, None])


def shade(color, factor):
    return tuple(int(max(0, min(255, round(c * factor)))) for c in color)


def mix(a, b, t):
    return tuple(int(round(x + (y - x) * t)) for x, y in zip(a, b))


def to_image(array):
    return Image.fromarray(np.clip(array, 0, 255).astype(np.uint8), 'RGB')


def paint_stalks(size=512, seed=11):
    """The crop from the side: three depths of stalks, each with its ear and awns, the odd dry leaf."""
    s = size * SCALE
    rng = np.random.default_rng(seed)
    # The gaps lighter at the foot than in shade: a dark band there read as a trench along the crop's edge.
    back = gradient((96, 76, 42), (66, 51, 30), s, s)
    image = to_image(noisy(rng, back, 0.18, 24))
    draw = ImageDraw.Draw(image)
    stalk_low = (128, 102, 56)
    stalk_high = (204, 170, 102)
    ear = (218, 184, 112)
    awn = (226, 204, 150)
    leaf = (150, 128, 72)

    def wrapped_line(points, color, width):
        for dx in (-s, 0, s):
            draw.line([(x + dx, y) for x, y in points], fill=color, width=int(round(width)), joint='curve')

    def wrapped_ellipse(cx, cy, rx, ry, color):
        for dx in (-s, 0, s):
            draw.ellipse((cx + dx - rx, cy - ry, cx + dx + rx, cy + ry), fill=color)

    for depth, (count, light, thick) in enumerate(((150, 0.58, 0.8), (130, 0.78, 0.9), (110, 1.0, 1.0))):
        for _ in range(count):
            x0 = rng.uniform(0, s)
            # The ear's foot a sixth to a third of the way down, so the ears fill the top quarter.
            ear_foot = s * rng.uniform(0.15, 0.32)
            lean = rng.normal(0.0, 0.05) * s
            bend = rng.normal(0.0, 0.02) * s
            width = rng.uniform(2.2, 3.6) * SCALE * thick
            brightness = light * rng.uniform(0.82, 1.12)
            segments = 10
            spine = []
            for step in range(segments + 1):
                t = step / segments
                y = s + 4 - (s + 4 - ear_foot) * t
                x = x0 + lean * t + bend * math.sin(math.pi * t)
                spine.append((x, y))
            for step in range(segments):
                t = (step + 0.5) / segments
                wrapped_line(spine[step:step + 2], shade(mix(stalk_low, stalk_high, t ** 0.8), brightness), width)
            # A lit edge down the sun's side.
            wrapped_line([(x + width * 0.3, y) for x, y in spine[3:]], shade(stalk_high, brightness * 1.08), max(1.0, width * 0.35))
            # A dry leaf off a node now and then, curving out and down.
            if rng.uniform() < 0.32:
                node = spine[rng.integers(2, 6)]
                side = 1.0 if rng.uniform() < 0.5 else -1.0
                length = s * rng.uniform(0.08, 0.16)
                points = []
                for step in range(7):
                    t = step / 6
                    points.append((node[0] + side * length * t, node[1] - length * 0.35 * math.sin(math.pi * t * 0.8) + length * 0.25 * t * t))
                for step in range(6):
                    wrapped_line(points[step:step + 2], shade(leaf, brightness * rng.uniform(0.9, 1.05)), max(1.0, width * (1.2 - step * 0.17)))
            # The ear: spikelets in two rows up a short nodding stem, awns off its top half.
            top_x, top_y = spine[-1]
            ear_length = s * rng.uniform(0.07, 0.1)
            nod = rng.normal(0.0, 0.25)
            ear_width = width * 1.5
            spikelets = 9
            for k in range(spikelets):
                t = (k + 0.5) / spikelets
                cx = top_x + math.sin(nod) * ear_length * t + (ear_width * 0.28 if k % 2 else -ear_width * 0.28)
                cy = top_y - math.cos(nod) * ear_length * t
                taper = 1.0 - 0.45 * t
                color = shade(ear, brightness * rng.uniform(0.9, 1.08) * (0.9 if k % 2 else 1.04))
                wrapped_ellipse(cx, cy, ear_width * 0.42 * taper, ear_length / spikelets * 0.85, color)
                if t > 0.35 and rng.uniform() < 0.8:
                    out = (1.0 if k % 2 else -1.0) * rng.uniform(0.1, 0.35)
                    awn_length = s * rng.uniform(0.025, 0.05)
                    wrapped_line([(cx, cy), (cx + math.sin(nod + out) * awn_length, cy - math.cos(nod + out) * awn_length)], shade(awn, brightness), max(1.0, SCALE * 0.6))
    return image.resize((size, size), Image.LANCZOS)


def paint_heads(size=256, seed=12):
    """The crop from above: ears lying every way over their own shadow, a few stalks showing between."""
    s = size * SCALE
    rng = np.random.default_rng(seed)
    # A mid ochre between the ears, not a dark brown: the top's average then matches the sides' gold, where a darker
    # one made the top a different tone from the side painting (vegetation review 8, 2026-12-22).
    floor = np.full((s, s, 3), (84, 66, 36), float)
    image = to_image(noisy(rng, floor, 0.25, 16))
    draw = ImageDraw.Draw(image)
    ear = (212, 178, 106)
    stalk = (150, 122, 66)

    def wrapped_polygon(points, color):
        for dx in (-s, 0, s):
            for dy in (-s, 0, s):
                draw.polygon([(x + dx, y + dy) for x, y in points], fill=color)

    def wrapped_line(points, color, width):
        for dx in (-s, 0, s):
            for dy in (-s, 0, s):
                draw.line([(x + dx, y + dy) for x, y in points], fill=color, width=int(round(width)))

    for _ in range(90):
        x, y = rng.uniform(0, s, 2)
        angle = rng.uniform(0, 2 * math.pi)
        length = s * rng.uniform(0.05, 0.12)
        wrapped_line([(x, y), (x + math.cos(angle) * length, y + math.sin(angle) * length)], shade(stalk, rng.uniform(0.7, 1.0)), SCALE * 2)
    # The ears nod mostly one way (the wind's), each a tapered lozenge with a lit side.
    lean = rng.uniform(0, 2 * math.pi)
    # Seen from over the crop the ears stand nearly end on, so they come out short.
    for _ in range(520):
        x, y = rng.uniform(0, s, 2)
        angle = lean + rng.normal(0.0, 0.7)
        length = s * rng.uniform(0.045, 0.085)
        half = s * rng.uniform(0.011, 0.016)
        brightness = rng.uniform(0.72, 1.12)
        along = (math.cos(angle), math.sin(angle))
        across = (-along[1], along[0])
        outline = []
        for k in range(13):
            t = k / 12
            w = half * math.sin(math.pi * min(1.0, t * 1.15)) ** 0.6
            outline.append((x + along[0] * length * t + across[0] * w, y + along[1] * length * t + across[1] * w))
        for k in range(12, -1, -1):
            t = k / 12
            w = half * math.sin(math.pi * min(1.0, t * 1.15)) ** 0.6
            outline.append((x + along[0] * length * t - across[0] * w, y + along[1] * length * t - across[1] * w))
        wrapped_polygon(outline, shade(ear, brightness * 0.8))
        wrapped_line([(x + across[0] * half * 0.35, y + across[1] * half * 0.35),
                      (x + along[0] * length * 0.9 + across[0] * half * 0.2, y + along[1] * length * 0.9 + across[1] * half * 0.2)],
                     shade(ear, brightness * 1.08), max(1.0, half * 0.7))
    return image.resize((size, size), Image.LANCZOS)


def paint_sign(font_path, width=2048, height=128, board_ratio=17.6, seed=13):
    """The shop's name across its board, a keyline above and below, a little weathered."""
    w = width * SCALE
    h = int(round(w / board_ratio))
    rng = np.random.default_rng(seed)
    board = np.full((h, w, 3), (30, 82, 156), float)
    board = noisy(rng, board, 0.05, 8)
    # Weathering: the top edge caught by the sun, grime gathered along the bottom, faint rain streaks down it.
    rows = np.linspace(0.0, 1.0, h)[:, None, None]
    board *= 1.06 - 0.18 * np.clip((rows - 0.7) / 0.3, 0.0, 1.0)
    streaks = rng.uniform(0.94, 1.0, (1, w // 40, 1))
    board *= np.asarray(Image.fromarray((streaks[:, :, 0] * 255).astype(np.uint8)).resize((w, 1), Image.BICUBIC), float)[:, :, None] / 255.0
    image = to_image(board)
    draw = ImageDraw.Draw(image)
    keyline = (214, 220, 226)
    margin = int(h * 0.55)
    for y in (int(h * 0.1), int(h * 0.9)):
        draw.line([(margin, y), (w - margin, y)], fill=keyline, width=max(2, int(h * 0.025)))
    text = 'BRACKENFORD STORES'
    # Letters about half the board's height: still readable from across the road.
    font = ImageFont.truetype(font_path, int(h * 0.8))
    tracking = h * 0.05
    advances = [font.getlength(ch) for ch in text]
    total = sum(advances) + tracking * (len(text) - 1)
    ascent, _ = font.getmetrics()
    cap = font.getbbox('H')
    x = (w - total) * 0.5
    y = (h - (cap[3] - cap[1])) * 0.5 - cap[1]
    for ch, advance in zip(text, advances):
        draw.text((x, y), ch, font=font, fill=(240, 239, 232))
        x += advance + tracking
    # Fine flecks where the paint has lifted.
    pixels = np.asarray(image, float)
    flecks = rng.uniform(0.0, 1.0, (h, w)) > 0.9985
    pixels[flecks] = pixels[flecks] * 0.6 + np.array([120, 120, 115]) * 0.4
    image = to_image(pixels)
    return image.resize((width, height), Image.LANCZOS)


def paint_far_trees(size=512, seed=14):
    """Eight tree silhouettes for the far woods: lit from the upper left, a ragged outline, sky through the crowns."""
    s = size * SCALE
    cell_w, cell_h = s // 4, s // 2
    rng = np.random.default_rng(seed)
    image = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)

    def lit(base, light, dark, t):
        """Base toward light (t < 0) or dark (t > 0)."""
        return mix(base, light, -t) if t < 0 else mix(base, dark, t)

    def trunk(ox, oy, cx, top, foot, width, color):
        draw.polygon([(ox + cx - width * 0.5, oy + foot), (ox + cx + width * 0.5, oy + foot), (ox + cx + width * 0.2, oy + top),
                      (ox + cx - width * 0.2, oy + top)], fill=color + (255,))

    def conifer(ox, oy, top, foot, half, tiers, colors, droop, ragged):
        """A cone of drooping tiers, each a sawtooth fringe, the lit side to the left."""
        base, light, dark = colors

        def placed(points):
            return [(ox + x, oy + y) for x, y in points]

        cx = cell_w * 0.5 + rng.uniform(-2, 2) * SCALE
        trunk(ox, oy, cx, top + (foot - top) * 0.5, cell_h - 3 * SCALE, half * 0.16, (70, 52, 38))
        for tier in range(tiers):
            t0 = tier / tiers
            t1 = (tier + 1) / tiers
            y_top = top + (foot - top) * t0 * 0.92
            y_low = top + (foot - top) * t1
            width = half * (0.12 + 0.88 * t1 ** 0.9) * rng.uniform(0.85, 1.1)
            points = [(cx, y_top)]
            teeth = 7
            for k in range(teeth + 1):
                a = k / teeth
                x = cx + width * (1.0 - 2.0 * a)
                y = y_low + droop * (1.0 - abs(1.0 - 2.0 * a)) * -0.4 + rng.uniform(-ragged, ragged)
                points.append((x, y + rng.uniform(0, ragged)))
                if k < teeth:
                    xm = cx + width * (1.0 - 2.0 * (a + 0.5 / teeth))
                    points.append((xm, y - rng.uniform(ragged * 0.6, ragged * 1.8)))
            shade_t = 0.15 + 0.5 * t1
            draw.polygon(placed(points), fill=lit(base, light, dark, shade_t) + (255,))
            # The lit flank: a narrower fringe on the left, the shade side darker on the right.
            left = [(cx - width * 0.05, y_top + (y_low - y_top) * 0.15)] + [(px, py - ragged * 0.5) for px, py in points[1:] if px < cx - width * 0.15]
            if len(left) > 2:
                draw.polygon(placed(left), fill=lit(base, light, dark, -0.55 + 0.4 * t1) + (255,))
            right = [(cx + width * 0.05, y_top + (y_low - y_top) * 0.3)] + [(px, py) for px, py in points[1:] if px > cx + width * 0.25]
            if len(right) > 2:
                draw.polygon(placed(right), fill=lit(base, light, dark, 0.55 + 0.3 * t1) + (255,))
        draw.polygon(placed([(cx, top - (foot - top) * 0.04), (cx + half * 0.06, top + (foot - top) * 0.05), (cx - half * 0.06, top + (foot - top) * 0.05)]),
                     fill=lit(base, light, dark, -0.2) + (255,))

    def lumps(ox, oy, cx, cy, rx, ry, count, radius, colors, sky_gaps):
        """A crown of overlapping round lumps inside an ellipse, each darker below and lit at its upper left."""
        base, light, dark = colors
        spots = []
        for _ in range(count):
            angle = rng.uniform(0, 2 * math.pi)
            reach = math.sqrt(rng.uniform(0, 1))
            spots.append((cx + math.cos(angle) * rx * reach, cy + math.sin(angle) * ry * reach, radius * rng.uniform(0.6, 1.15)))
        spots.sort(key=lambda p: p[1])
        for x, y, r in spots:
            depth = (y - (cy - ry)) / (2 * ry)
            draw.ellipse([ox + x - r, oy + y - r, ox + x + r, oy + y + r], fill=lit(base, light, dark, 0.45 * depth - 0.05) + (255,))
            draw.ellipse([ox + x - r * 0.85, oy + y - r * 0.9, ox + x + r * 0.35, oy + y + r * 0.2],
                         fill=lit(base, light, dark, 0.45 * depth - 0.45) + (255,))
        for _ in range(sky_gaps):
            angle = rng.uniform(0, 2 * math.pi)
            reach = rng.uniform(0.35, 0.8)
            x = cx + math.cos(angle) * rx * reach
            y = cy + math.sin(angle) * ry * reach
            r = radius * rng.uniform(0.12, 0.25)
            draw.ellipse([ox + x - r, oy + y - r, ox + x + r, oy + y + r], fill=(0, 0, 0, 0))

    fir = ((36, 60, 40), (70, 98, 60), (20, 36, 28))
    spruce = ((30, 50, 38), (58, 84, 60), (16, 30, 26))
    pine = ((44, 66, 42), (82, 108, 64), (24, 40, 30))
    w, h = cell_w, cell_h
    conifer(0, 0, h * 0.05, h * 0.9, w * 0.4, 11, fir, 6 * SCALE, 3 * SCALE)
    conifer(w, 0, h * 0.04, h * 0.86, w * 0.34, 13, fir, 5 * SCALE, 2.5 * SCALE)
    # The tall pine: a bare trunk to half way, its crown in a few flat clumps.
    trunk(2 * w, 0, w * 0.5, h * 0.12, h - 3 * SCALE, w * 0.07, (120, 82, 58))
    for k, (dx, dy, rx) in enumerate([(-0.12, 0.16, 0.24), (0.14, 0.24, 0.26), (-0.06, 0.33, 0.3), (0.1, 0.42, 0.22), (0.0, 0.08, 0.16)]):
        draw.line([(2 * w + w * 0.5, h * (dy + 0.05)), (2 * w + w * (0.5 + dx * 1.6), h * dy)], fill=(96, 70, 50, 255), width=int(2 * SCALE))
        lumps(2 * w, 0, w * (0.5 + dx * 1.6), h * dy, w * rx, h * 0.045, 14, w * 0.07, pine, 2)
    conifer(3 * w, 0, h * 0.06, h * 0.92, w * 0.46, 9, spruce, 10 * SCALE, 4 * SCALE)

    broad = [((190, 100, 36), (236, 150, 66), (112, 52, 24)),
             ((166, 50, 32), (214, 92, 58), (96, 26, 22)),
             ((200, 156, 44), (238, 198, 92), (126, 92, 30)),
             ((86, 106, 46), (128, 148, 68), (48, 64, 30))]
    for column, colors in enumerate(broad):
        ox, oy = column * w, h
        cx = w * 0.5 + rng.uniform(-3, 3) * SCALE
        trunk(ox, oy, cx, h * 0.55, h - 3 * SCALE, w * 0.09, (78, 62, 50))
        for side in (-1, 1):
            draw.line([(ox + cx, oy + h * 0.74), (ox + cx + side * w * 0.22, oy + h * 0.58)], fill=(78, 62, 50, 255), width=int(3 * SCALE))
        lumps(ox, oy, cx, h * 0.5, w * 0.37, h * 0.25, 70, w * 0.12, colors, 6)

    # Colour run out past every outline (alpha left as painted), so filtered and smaller mips keep no dark fringe:
    # each empty pixel takes the average of the painted ones near it, ring by ring outward.
    pixels = np.asarray(image, float)
    alpha = pixels[:, :, 3]
    # Needles and leaves: a fine speckle over the flat paint, a few pixels across once scaled down.
    speckle = np.asarray(Image.fromarray(rng.integers(0, 256, (s // 3, s // 3), dtype=np.uint8)).resize((s, s), Image.BILINEAR), float) / 255.0
    colour = pixels[:, :, :3] * (0.84 + 0.32 * speckle[:, :, None])
    known = alpha > 0.0

    def box(field):
        padded = np.pad(field, ((2, 2), (2, 2)) + ((0, 0),) * (field.ndim - 2), mode='wrap')
        total = np.zeros_like(field)
        for dy in range(5):
            for dx in range(5):
                total += padded[dy:dy + field.shape[0], dx:dx + field.shape[1]]
        return total

    for _ in range(40):
        if known.all():
            break
        weight = known.astype(float)
        summed = box(colour * weight[:, :, None])
        counted = box(weight)
        grow = (~known) & (counted > 0.0)
        colour[grow] = summed[grow] / counted[grow][:, None]
        known = known | grow
    colour[~known] = colour[known].mean(axis=0)
    out = np.dstack([np.clip(colour, 0, 255), alpha]).astype(np.uint8)
    return Image.fromarray(out, 'RGBA').resize((size, size), Image.LANCZOS)


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(1)
    folder, font_path = sys.argv[1], sys.argv[2]
    os.makedirs(folder, exist_ok=True)
    paint_stalks().save(os.path.join(folder, 'wheat_stalks.png'))
    paint_heads().save(os.path.join(folder, 'wheat_heads.png'))
    paint_sign(font_path).save(os.path.join(folder, 'shop_sign.png'))
    paint_far_trees().save(os.path.join(folder, 'far_trees.png'))
    print('wrote', folder)


if __name__ == '__main__':
    main()
