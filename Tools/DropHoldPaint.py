"""What the hold of the drop's transport is made of (DropHold.py): its coats and the charts of its one small sheet.

Every chart is one bay long where it repeats and stands in many places at once, so nothing on it may be a mark one would
know again: wear and grime are even, and the bays wear it by turns one way round and the other, which joins its ends.
The hold's material works out no light, so the light on the small shapes is laid into the colour here (`relief`).
"""
import numpy as np

import VehicleCraft as craft
from DropAirframe import MINT, SEAM, SLATE, dots
from ItemModeller import Stuff, both, disc, line, mixed, noise, rect, ring, without
from VehicleCraft import step

#: A bay's length: one seat's pitch. A cushion of the quilts is a quarter of it.
BAY, CUSHION = 58.0, 14.5
#: Half the length and half the breadth of a lamp's cover; a digit's tile; how high the stowed things' chart is.
LAMP, DIGIT, KIT_HIGH = (25.0, 8.2), 7.4, 156.0

PAINT = Stuff('sheet', (0.605, 0.662, 0.645))
BAND = Stuff('sheet', (0.735, 0.775, 0.750), worn=0.3)
FRAME = Stuff('sheet', (0.690, 0.742, 0.722))
WEB_OF_FRAME = Stuff('sheet', (0.560, 0.615, 0.598), worn=0.4)
KICK = Stuff('sheet', (0.300, 0.325, 0.325), worn=1.4)
DARK = Stuff('sheet', (0.125, 0.138, 0.142), worn=0.4)
QUILT = Stuff('quilt', (0.545, 0.600, 0.580))
DECK = Stuff('deck', (0.325, 0.343, 0.348))
GRIT = Stuff('deck', (0.215, 0.229, 0.234), rough=1.0)
METAL = Stuff('metal', (0.560, 0.575, 0.575))
DULL = Stuff('metal', (0.330, 0.345, 0.350))
#: The seats: canvas, rust red to sit on and olive to lean against, and the thread it is sewn with. The game's picture makes
#: colours stronger than they are here.
SEAT = Stuff('web', (0.398, 0.240, 0.190), fine=1.0, woven=1.0)
BACKING = Stuff('web', (0.335, 0.345, 0.275), fine=1.0, woven=1.0)
THREAD, PALE_THREAD = (0.535, 0.375, 0.310), (0.455, 0.462, 0.375)
#: Their belts, near the canvas in tone: dark ones read as stains from a few metres off.
BELT = Stuff('web', (0.420, 0.415, 0.345), fine=1.0)
TAN = Stuff('web', (0.505, 0.372, 0.252))
HARNESS = Stuff('web', (0.235, 0.247, 0.243), fine=1.0)
GLOW = Stuff('glow', (1.0, 0.99, 0.96))
CANVAS = Stuff('web', (0.355, 0.375, 0.290))
SAND = Stuff('sheet', (0.500, 0.455, 0.360))
BLUE = Stuff('sheet', (0.330, 0.390, 0.410))
AMBER = (0.98, 0.55, 0.16)


# ---------------------------------------------------------------------------------------------------------------------
# Coats. They read a spot's place on the chart: the chart is in many places of the hold.

def lumps(field, size, seed, octaves=3):
    return noise(np.stack([field.a, field.b, np.zeros(field.a.shape)], -1), size, seed, octaves)


def tinted(stuff, tone):
    return np.broadcast_to(stuff.color, tone.shape + (3,)) * tone[..., None]


def coat_sheet(stuff, field, height):
    """Painted metal indoors: clean on the whole, grey in its seams, rubbed pale and then bare at what stands out."""
    mid, small, fine = lumps(field, 26, 31), lumps(field, 5, 32), lumps(field, 1.3, 33)
    color = tinted(stuff, 0.95 + 0.07 * mid + 0.04 * (small - 0.5))
    deep = np.clip(-height * 0.9, 0, 1)
    color = mixed(color, color * np.array((0.52, 0.52, 0.50)), np.clip(deep * 0.6 + 0.30 * np.clip(field.crevice, 0, 1), 0, 0.8))
    worn = stuff.more.get('worn', 1.0)
    rub = np.clip(np.clip(field.rub, 0, 1) + 0.25 * np.clip(height, 0, 1), 0, 1) * (0.25 + fine) * worn
    color = mixed(color, np.array((0.80, 0.81, 0.79)), step(0.52, 0.85, rub) * 0.5)
    return color, np.full(field.a.shape, 0.72), np.zeros(field.a.shape), 0.02 * (small - 0.5)


def coat_quilt(stuff, field, height):
    """Coated cloth over the insulation: a dull sheen on its cushions, puckered toward the stitching."""
    mid, small = lumps(field, 30, 41), lumps(field, 7.0, 42, 2)
    color = tinted(stuff, 0.96 + 0.06 * (mid - 0.3) + 0.02 * (small - 0.5))
    deep = np.clip(-height * 0.36, 0, 1)
    color = mixed(color, color * np.array((0.66, 0.68, 0.69)), np.clip(deep * 0.7, 0, 0.8))
    return color, np.full(field.a.shape, 0.80), np.zeros(field.a.shape), 0.22 * (small - 0.5)


def coat_deck(stuff, field, height):
    """Floor plates: dark paint, walked pale and smooth along the aisle, dust where nobody treads."""
    mid, small, grit = lumps(field, 24, 51), lumps(field, 4, 52), lumps(field, 0.9, 53, 2)
    rough = stuff.more.get('rough', 0.0)
    color = tinted(stuff, 0.90 + 0.16 * mid + 0.10 * (small - 0.5) + (0.06 + 0.22 * rough) * (grit - 0.5))
    walked = np.clip(1 - np.abs(field.b - 21) / 24, 0, 1) * step(0.15, 0.85, 0.7 * mid + 0.3 * small)
    before = np.clip(1 - np.abs(field.b - 70) / 13, 0, 1) * np.clip(1 - np.abs(field.a - BAY / 2) / 24, 0, 1) * step(0.3, 0.8, small)
    trodden = np.maximum(walked, 0.8 * before)
    color = mixed(color, np.array((0.480, 0.485, 0.470)), trodden * (0.52 - 0.14 * rough))
    streak = step(0.62, 0.80, lumps(field, (17.0, 0.7, 9.0), 54, 2)) * trodden * step(0.35, 0.7, small)
    color = mixed(color, np.array((0.58, 0.585, 0.57)), streak * 0.30)
    dust = np.clip(np.clip(-height * 0.9, 0, 1) * 0.5 + 0.35 * np.clip((field.b - 88) / 20, 0, 1) * step(0.3, 0.8, small), 0, 0.7)
    color = mixed(color, np.array((0.225, 0.212, 0.190)), dust)
    return color, np.clip(0.50 - 0.16 * trodden + 0.45 * rough + 0.3 * dust, 0, 1), np.zeros(field.a.shape), 0.10 * rough * (grit - 0.5)


def coat_metal(stuff, field, height):
    """Bare metal, brushed by what has been pushed along it."""
    mid, brushed = lumps(field, 11, 61), lumps(field, (15.0, 0.7, 9.0), 62, 2)
    color = tinted(stuff, 0.86 + 0.16 * mid + 0.24 * (brushed - 0.5))
    color = mixed(color, color * np.array((0.42, 0.41, 0.40)), np.clip(np.clip(-height * 0.9, 0, 1) * 0.7 + 0.3 * np.clip(field.crevice, 0, 1), 0, 0.8))
    return color, np.full(field.a.shape, 0.26), np.ones(field.a.shape), np.zeros(field.a.shape)


def coat_web(stuff, field, height):
    """Woven straps and seat cloth: its ribs, a fade where it is sat on, its hems pale."""
    mid, small, soft = lumps(field, 13, 71), lumps(field, 1.5, 72, 2), lumps(field, 7, 73, 2) - 0.5
    pitch = 1.15
    weave = np.sin(field.a * 2 * np.pi / pitch) * np.sin(field.b * 2 * np.pi / pitch)
    fine = stuff.more.get('fine', 0.0)
    # Canvas shows its weave more and is of one tone: blotched, it looks like leather.
    woven = stuff.more.get('woven', 0.0)
    color = tinted(stuff, 0.95 + (0.10 - 0.06 * woven) * (mid - 0.4) + 0.07 * (small - 0.5) + (0.05 + 0.05 * woven) * weave)
    color = mixed(color, color * 1.18 + 0.02, step(0.3, 0.9, np.clip(field.rub, 0, 1) * (0.5 + 0.7 * small)) * 0.6)
    color = mixed(color, color * 0.55, np.clip(np.clip(-height * 0.8, 0, 1) * 0.8 + 0.3 * np.clip(field.crevice, 0, 1), 0, 0.8))
    return color, np.full(field.a.shape, 0.9), np.zeros(field.a.shape), 0.42 * soft * (1 - fine)


def coat_glow(stuff, field, height):
    return tinted(stuff, np.ones(field.a.shape)), np.full(field.a.shape, 0.9), np.zeros(field.a.shape), np.zeros(field.a.shape)


craft.COATS.update(sheet=coat_sheet, quilt=coat_quilt, deck=coat_deck, web=coat_web, metal=coat_metal, glow=coat_glow)


# ---------------------------------------------------------------------------------------------------------------------
# Shapes on a chart.

def rows(b0, b1, more=6.0):
    """A strip from end to end of a chart one bay long, and past them."""
    return rect(-more, b0, BAY + more, b1)


def shadow(chart, shape, reach, amount=0.42, drop=0.0):
    """What stands out of the chart darkens what is round it, more below than above."""
    chart.shade(lambda a, b: np.maximum(shape(a, b + drop) - reach, -shape(a, b)), amount, reach)
    return chart


def proud(chart, shape, stuff, height, soft=0.9, reach=3.0, amount=0.42, drop=0.0):
    """A thing of its own stuff that stands on the chart."""
    return shadow(chart, shape, reach, amount, drop).lay(shape, stuff).lift(shape, height, soft)


def any_of(shapes):
    """Several shapes as one, so that a coat is laid once over them all."""
    return lambda a, b: np.minimum.reduce([shape(a, b) for shape in shapes])


def quilted(chart, a0, b0, a1, b1, stuff=QUILT, pitch=CUSHION, hole=None):
    """Cloth over the insulation, sewn in squares, each a cushion; none of it in the `hole`."""
    chart.lay(rect(a0, b0, a1, b1), stuff)
    down, across = np.arange(b0, b1 + 1, pitch), np.arange(a0, a1 + 1, pitch)
    seams = [any_of([line([(a0, b), (a1, b)], 0.5) for b in down]), any_of([line([(a, b0), (a, b1)], 0.5) for a in across])]
    if hole:
        seams = [without(seam, hole) for seam in seams]
    for seam in seams:
        chart.cut(seam, 1.25, 12.5)
    seam = any_of(seams)
    return chart.cut(seam, 0.18, 1.0).ink(seam, (0.33, 0.37, 0.36), 0.40, 0.0)


def around(shape, wide):
    """The rim of a shape, `wide` broad, inside its edge."""
    return lambda a, b: np.abs(shape(a, b) + wide / 2) - wide / 2


def screws(chart, spots, r=0.55, color=SEAM, strength=0.55):
    for a, b in spots:
        chart.ink(disc(a, b, r), color, strength, 0.0)
    return chart


def strap(chart, points, wide, stuff, height=0.9, amount=0.45):
    """Webbing laid along a line, or along several."""
    lines = points if np.ndim(points) == 3 else [points]
    return proud(chart, any_of([line(ends, wide) for ends in lines]), stuff, height, 0.7, 2.6, amount, 0.8)


# ---------------------------------------------------------------------------------------------------------------------
# The lining.

def paint_low(c):
    """From the floor up to the numbers: a kick plate, then the quilt that the seats hide."""
    quilted(c, -CUSHION, 25, BAY + CUSHION, 25 + 9 * CUSHION)
    c.lay(rows(-6, 23.4), KICK).lift(rows(20.6, 24.2), 0.8, 0.7).lay(rows(20.8, 24.0), FRAME)
    c.ink(dots([(0, 17.8), (BAY, 17.8)], CUSHION / 2, 0.5), SEAM, 0.7, 0.0).ink(dots([(0, 22.4), (BAY, 22.4)], CUSHION, 0.55), SEAM, 0.6, 0.0)
    for a in (17.0, 44.0):
        c.cut(line([(a - 6, 9), (a + 5, 11)], 0.8), 0.4, 1.2).ink(line([(a - 6, 9), (a + 5, 11)], 0.5), (0.60, 0.61, 0.60), 0.35, 0.3)
    c.shade(rows(-6, 5), 0.45, 12.0).shade(rows(44, 126), 0.20, 26.0)
    c.lay(rows(141.5, 150), FRAME).lift(rows(141.5, 150), 0.9, 0.9)
    c.ink(dots([(0, 145), (BAY, 145)], CUSHION / 3, 0.45), SEAM, 0.45, 0.0)


def paint_band(c):
    """The strip the seats' numbers stand on, with the one line of mint that runs through the whole hold."""
    c.ink(rows(0.9, 1.9), MINT, 0.85, 0.05)
    c.cut(rows(-6, 0.3), 0.8, 0.8).cut(rows(15.7, 22), 0.8, 0.8)
    screws(c, [(a, b) for a in (5.5, BAY - 5.5) for b in (4.4, 13.6)])


def paint_quilt(c, hole=None):
    quilted(c, 0, 0, BAY, BAY, hole=hole)
    studs = [(a, b) for a in (CUSHION, 3 * CUSHION) for b in (CUSHION, 3 * CUSHION)]
    c.cut(any_of([disc(a, b, 1.2) for a, b in studs]), 0.5, 2.6).lay(any_of([disc(a, b, 0.85) for a, b in studs]), METAL)


def paint_pane(c):
    """The same strip where a window is: the cloth cut round and held by the window's ring."""
    a, b = BAY / 2, 28.0
    paint_quilt(c, disc(a, b, 28.0))
    c.lay(disc(a, b, 27.4), FRAME).lift(disc(a, b, 27.4), 1.2, 1.2)
    shadow(c, disc(a, b, 27.4), 3.4, 0.45, 1.0)
    c.cut(ring(a, b, 26.2, 0.7), 0.5, 0.6).lay(disc(a, b, 20.6), DARK).cut(disc(a, b, 20.6), 1.3, 1.3)
    screws(c, [(a + 23.8 * np.cos(t), b + 23.8 * np.sin(t)) for t in np.linspace(0, 2 * np.pi, 13)[:-1]], 0.7)


def paint_high(c):
    """Over the windows: a stringer with its holes, and on the panel above it cables in their clips and a pipe."""
    c.lay(rows(0, 13.4), FRAME).cut(rows(3.2, 10.2), 1.2, 1.2)
    slots = any_of([rect(a - 4.2, 4.8, a + 4.2, 8.6, 1.9) for a in np.arange(CUSHION / 2, BAY, CUSHION)])
    c.cut(slots, 1.2, 0.9).ink(slots, (0.215, 0.240, 0.235), 0.75, 0.0)
    c.ink(dots([(0, 1.7), (BAY, 1.7)], CUSHION / 3, 0.45), SEAM, 0.45, 0.0).ink(dots([(0, 11.9), (BAY, 11.9)], CUSHION / 3, 0.45), SEAM, 0.45, 0.0)
    c.shade(rows(13.4, 17), 0.35, 5.0)
    for b, wide, color in ((19.0, 2.4, (0.15, 0.16, 0.165)), (22.3, 1.9, (0.44, 0.42, 0.36)), (25.2, 1.9, (0.17, 0.18, 0.185)), (28.4, 2.4, (0.27, 0.30, 0.31)), (34.5, 4.2, (0.66, 0.69, 0.68))):
        run = rows(b - wide / 2, b + wide / 2)
        proud(c, run, Stuff('sheet', color, worn=0.3), 1.0, wide * 0.8, 2.4, 0.5, 0.8)
        c.ink(rows(b + wide * 0.08, b + wide * 0.34), tuple(min(1.0, v * 1.5 + 0.07) for v in color), 0.55, 0.0)
    for a in (CUSHION, 3 * CUSHION):
        proud(c, rect(a - 1.5, 16.6, a + 1.5, 31.0, 0.8), METAL, 0.8, 0.6, 2.0)
        screws(c, [(a, 17.6), (a, 30.0)], 0.4)
        proud(c, rect(a - 1.8, 31.6, a + 1.8, 37.6, 0.8), METAL, 1.0, 0.6, 2.0)


def paint_race(c):
    """The lamps' channel between two lamps: a panel held by quarter turns, a grille that lets warm air down; its side above."""
    c.cut(around(rect(2.5, 2.0, BAY - 2.5, 24.0, 2.0), 0.7), 0.6, 0.6)
    for a in np.arange(17.0, 42.0, 3.0):
        slot = rect(a - 0.75, 6.0, a + 0.75, 20.0, 0.7)
        c.cut(slot, 1.0, 0.6).ink(slot, SEAM, 0.72, 0.0)
    screws(c, [(a, b) for a in (5.5, BAY - 5.5) for b in (5.0, 21.0)], 0.9)
    c.shade(rows(25.4, 26.6), 0.5, 0.8).ink(dots([(0, 29.6), (BAY, 29.6)], CUSHION / 2, 0.45), SEAM, 0.5, 0.0).shade(rows(30, 40), 0.3, 6.0)


def paint_lamp(c):
    """A lamp in the channel. All of it glows in the hold, so what does not is painted that much darker."""
    a, b = BAY / 2, 13.0
    dim = Stuff('glow', (0.235, 0.232, 0.222))
    c.lay(rows(-6, 40), dim)
    body = rect(a - LAMP[0], b - LAMP[1], a + LAMP[0], b + LAMP[1], 1.6)
    c.lay(rect(a - LAMP[0] - 1.5, b - LAMP[1] - 1.5, a + LAMP[0] + 1.5, b + LAMP[1] + 1.5, 2.4), Stuff('glow', (0.120, 0.120, 0.117))).lay(body, Stuff('glow', (0.90, 0.885, 0.86)))
    for low in (b - 5.0, b + 1.0):
        c.lay(rect(a - LAMP[0] + 1.6, low, a + LAMP[0] - 1.6, low + 4.0, 1.8), GLOW)
    c.ink(line([(a, b - LAMP[1]), (a, b + LAMP[1])], 1.0), (0.45, 0.44, 0.42), 1.0, 0.0)
    screws(c, [(p, q) for p in (2.4, BAY - 2.4) for q in (5.0, 21.0)], 0.7, (0.08, 0.08, 0.08))


def paint_frame(c):
    """A ring frame unfolded: web, cap, web. Long beads pressed into the webs, a few holes to make them light, rivets along the cap."""
    c.lay(any_of([rows(-6, 8), rows(13.5, 28)]), WEB_OF_FRAME)
    for edge in (9.3, 12.2):
        c.ink(dots([(0, edge), (BAY, edge)], CUSHION / 3, 0.36), SEAM, 0.30, 0.0)
    for b in (4.2, 17.3):
        for a in (CUSHION, 3 * CUSHION):
            hole = rect(a - 4.6, b - 1.7, a + 4.6, b + 1.7, 1.7)
            c.lift(lambda u, v, k=hole: np.abs(k(u, v) - 0.5) - 0.4, 0.35, 0.6).cut(hole, 0.8, 0.6).ink(hole, (0.270, 0.300, 0.292), 0.80, 0.0)
    c.shade(rows(-6, 1.0), 0.42, 4.0).shade(rows(20.5, 28), 0.42, 4.0)
    c.ink(rows(8.0, 8.5), (0.86, 0.89, 0.87), 0.45, 0.3).ink(rows(13.0, 13.5), (0.86, 0.89, 0.87), 0.45, 0.3)


def paint_trim(c):
    """The doorway's surround: a pressed edge, a line of mint, bolts."""
    c.cut(rect(1.0, -6, 1.8, 200), 0.6, 0.6).ink(rect(2.4, -6, 3.5, 200), MINT, 0.9, 0.1).ink(dots([(5.2, 0), (5.2, BAY)], CUSHION / 2, 0.45), SEAM, 0.55, 0.0)


# ---------------------------------------------------------------------------------------------------------------------
# The floor.

def paint_deck(c):
    """Half a bay's floor, from its middle (b = 0) to the wall: strips of grit to walk on, the cargo track between them, rings to lash to."""
    edge = 119.0
    grits = [rect(3.2, 4.6, BAY - 3.2, 32.4, 2.4), rect(3.2, 50.6, 19.2, 76.4, 2.4), rect(BAY - 19.2, 50.6, BAY - 3.2, 76.4, 2.4)]
    for grit in grits:
        c.lay(grit, GRIT).stipple(grit, 1.25, 0.30).ink(around(grit, 0.8), (0.40, 0.415, 0.415), 0.5, 0.35)
    # The track: a channel with its rollers, one every quarter of a bay.
    b = 41.5
    c.shade(rows(b - 9, b + 9), 0.28, 3.0).lay(rows(b - 6.6, b + 6.6), METAL).cut(rows(b - 4.3, b + 4.3), 1.3, 0.7).lay(rows(b - 4.3, b + 4.3), DARK)
    for a in np.arange(CUSHION / 2, BAY, CUSHION):
        roller = rect(a - 2.7, b - 3.9, a + 2.7, b + 3.9, 0.5)
        c.lay(roller, METAL).lift(roller, 1.0, 1.0).ink(rect(a - 0.9, b - 3.7, a + 0.3, b + 3.7), (0.86, 0.87, 0.86), 0.65, 0.2).shade(rect(a + 1.2, b - 4, a + 2.9, b + 4), 0.45, 1.2).shade(rect(a - 2.9, b - 4, a - 2.0, b + 4), 0.35, 1.0)
    for low in (b - 5.5, b + 5.5):
        c.ink(dots([(0, low), (BAY, low)], CUSHION / 3, 0.42), SEAM, 0.55, 0.0)
    # A ring in its pan before every seat.
    a, b = BAY / 2, 63.5
    c.lay(disc(a, b, 7.2), DULL).lift(ring(a, b, 6.6, 1.0), 0.4, 0.5).cut(disc(a, b, 5.6), 1.6, 1.4).ink(disc(a, b, 5.4), (0.060, 0.064, 0.066), 0.80, 0.0)
    c.lay(ring(a, b - 0.3, 3.7, 1.35), METAL).lift(ring(a, b - 0.3, 3.7, 1.2), 1.2, 0.6).lay(rect(a - 1.6, b + 2.4, a + 1.6, b + 5.4, 0.7), METAL)
    screws(c, [(a + 6.6 * np.cos(t), b + 6.6 * np.sin(t)) for t in np.radians((45, 135, 225, 315))], 0.45)
    # Plates end under the seats' front edge and at the frames; a line of mint says where the aisle ends.
    for ends in ([(-6, 82), (BAY + 6, 82)], [(0, -6), (0, edge + 6)], [(BAY, -6), (BAY, edge + 6)]):
        c.cut(line(ends, 0.7), 0.6, 0.7).ink(line(ends, 0.6), SEAM, 0.6, 0.0)
    c.cut(rows(-6, 0.4), 0.6, 0.7)
    c.ink(rows(78.2, 79.6), MINT, 0.62, 0.55)
    c.ink(dots([(0, 84), (BAY, 84)], CUSHION / 2, 0.5), (0.52, 0.53, 0.52), 0.45, 0.0).ink(dots([(1.6, 0), (1.6, edge)], CUSHION / 2, 0.45), (0.52, 0.53, 0.52), 0.40, 0.0)
    c.shade(rows(107, edge + 6), 0.5, 20.0)


def paint_sill(c):
    """Where the floor ends at the ramp's hinge: a steel plate, its bolts, the hinge's knuckles along the edge."""
    c.cut(rows(13.6, 14.4), 0.6, 0.6).lift(rows(-6, 4.2), 0.8, 1.4)
    for a in np.arange(0, BAY + 1, CUSHION / 2):
        c.cut(rect(a - 0.45, -6, a + 0.45, 4.6), 0.8, 0.6).ink(rect(a - 0.4, -6, a + 0.4, 4.6), SEAM, 0.75, 0.0)
    screws(c, [(a, 9.0) for a in np.arange(CUSHION / 4, BAY, CUSHION / 2)], 0.8)
    slant = lambda a, b: np.where(((a + b) / CUSHION) % 1.0 < 0.5, -1.0, 1.0)  # noqa: E731
    strip = rows(14.8, 24)
    c.ink(lambda a, b: np.maximum(strip(a, b), slant(a, b)), MINT, 0.8, 0.45).ink(lambda a, b: np.maximum(strip(a, b), -slant(a, b)), SLATE, 0.85, 0.3)


def paint_steps(c):
    """A riser (b to 20) and a tread over it, its nose edged."""
    c.lay(rect(-6, -6, 60, 20), KICK).cut(around(rect(2, 2, 60, 17.6, 2), 0.8), 0.5, 0.7)
    grit = rect(-6, 23.4, 60, 38.4)
    c.lay(rect(-6, 20, 60, 60), DECK).lay(grit, GRIT).stipple(grit, 1.25, 0.3).ink(rect(-6, 20.2, 60, 22.2), MINT, 0.85, 0.35)
    c.shade(rect(-6, 36, 60, 46), 0.4, 6.0).shade(rect(-6, -6, 60, 3), 0.35, 6.0)


# ---------------------------------------------------------------------------------------------------------------------
# The seats.

def hemmed(c, a0, b0, a1, b1, wide, thread):
    """An edge turned over and sewn down with two rows of thread; worn a little paler."""
    edge = rect(a0, b0, a1, b1, 0.8)
    c.lift(around(edge, wide), 0.35, 0.8).ink(around(edge, wide), thread, 0.10, 0.5)
    for deep in (0.7, wide - 0.6):
        x0, y0, x1, y1 = a0 + deep, b0 + deep, a1 - deep, b1 - deep
        c.stitch([(x0, y0), (x1, y0), (x1, y1), (x0, y1), (x0, y0)], thread, 1.7, 0.36)


def paint_pan(c):
    """A seat's canvas, unfolded: slung over the tube before and at both sides, plain, its hems sewn down, the lap belt laid across its back."""
    wide, deep = 60.0, 49.7
    hemmed(c, 5.2, 5.0, wide - 5.2, deep + 8, 3.4, THREAD)
    # Worn pale where one sits, drawn into a few folds toward the front tube.
    c.shade(rect(20, 20, 40, 32, 6), -0.11, 11.0)
    for a, lean in ((17.0, 2.5), (29.0, -1.0), (42.5, -2.5)):
        c.cut(line([(a, 9.5), (a + lean, 21)], 0.4), 0.35, 3.2)
    # Darker only where it goes round the tubes and under the back.
    c.shade(rect(-6, -6, 70, 1.4), 0.35, 3.5).shade(rect(-6, -6, 1.4, 70), 0.30, 3.0).shade(rect(wide - 1.4, -6, 70, 70), 0.30, 3.0).shade(rect(-6, 47, 70, 60), 0.30, 7.0)
    strap(c, [(3, 42.0), (28, 40.6)], 4.2, BELT, 0.8, 0.22)
    strap(c, [(wide - 3, 42.4), (31, 40.6)], 4.2, BELT, 0.8, 0.22)
    buckle = rect(26.4, 37.6, 33.6, 43.6, 1.0)
    proud(c, buckle, METAL, 1.2, 0.6, 1.6, 0.25, 0.6).lay(rect(28.4, 39.3, 31.6, 41.9, 0.6), DULL)


def paint_net(c):
    """The back: one length of olive canvas between its tubes, a seam at each third, the shoulder straps hanging over it."""
    wide, tall = 52.0, 62.0
    hemmed(c, 0.8, 1.0, wide - 0.8, tall - 1.0, 3.6, PALE_THREAD)
    for a in (wide / 3, 2 * wide / 3):
        c.cut(line([(a, 5), (a, tall - 5)], 0.5), 0.45, 1.8)
        for off in (-1.1, 1.1):
            c.stitch([(a + off, 5), (a + off, tall - 5)], PALE_THREAD, 1.7, 0.30)
    # It gives where backs lean on it.
    c.shade(rect(16, 26, wide - 16, 42, 6), -0.10, 12.0)
    for a, lean in ((15.5, 3.0), (wide - 15.5, -3.0)):
        strap(c, [(a, tall + 6), (a + lean * 0.4, 34), (a + lean, 7)], 4.0, BELT, 0.8, 0.24)
        slide = rect(a + lean * 0.4 - 2.8, 36.4, a + lean * 0.4 + 2.8, 40.6, 0.7)
        proud(c, slide, METAL, 1.0, 0.5, 1.4, 0.25, 0.5).lay(rect(a + lean * 0.4 - 1.6, 37.8, a + lean * 0.4 + 1.6, 39.2, 0.3), DULL)
        proud(c, rect(a + lean - 2.4, 3.6, a + lean + 2.4, 8.2, 0.8), METAL, 1.0, 0.5, 1.4, 0.25, 0.5)
    c.shade(rect(-6, -6, wide + 6, 3), 0.30, 8.0)


def paint_head(c):
    """The band behind the head: padded, in the seat's canvas, sewn in three."""
    wide, tall = 52.0, 19.0
    c.lift(rect(1.5, 1.5, wide - 1.5, tall - 1.5, 2.5), 0.6, 3.2)
    for a in (wide / 3, 2 * wide / 3):
        c.cut(line([(a, 1.5), (a, tall - 1.5)], 0.6), 0.7, 4.0).stitch([(a, 1.5), (a, tall - 1.5)], THREAD, 1.7, 0.36)
    c.stitch([(2.4, 2.6), (wide - 2.4, 2.6), (wide - 2.4, tall - 2.6), (2.4, tall - 2.6), (2.4, 2.6)], THREAD, 1.7, 0.36)
    c.shade(rect(-6, -6, wide + 6, 1.4), 0.3, 4.0)


def paint_strap(c):
    """A loose end with its buckle, over the front edge."""
    c.lay(rect(-0.2, 4.0, 4.2, 9.5, 0.6), METAL).lay(rect(1.0, 5.6, 3.0, 8.0, 0.3), DARK).shade(rect(-6, 14, 10, 24), 0.3, 6.0)


def paint_digits(c):
    """Stencilled: the ring of a digit is broken where the stencil held together."""
    for digit in range(10):
        a = DIGIT * (digit + 0.5)
        c.text(str(digit), a, 6.1, 9.6, SLATE, worn=0.10)
        if digit in (0, 6, 8, 9):
            c.ink(rect(a - 0.42, -6, a + 0.42, 20), BAND.color, 1.0, 0.0)


# ---------------------------------------------------------------------------------------------------------------------
# Tubes: a runs from the lit side (0) round to the far one, b along.

def paint_round(bright, dark):
    def paint(c):
        wide = c.high[0]
        c.ink(rect(-6, -99, wide * 0.10, 999), bright, 0.85, 0.0).ink(rect(wide * 0.10, -99, wide * 0.24, 999), bright, 0.35, 0.0)
        for share in (0.42, 0.56, 0.70, 0.84):
            c.shade(rect(wide * share, -99, wide * 2, 999), dark, wide * 0.14)
    return paint


def paint_duct(c):
    """Wrapped in foil cloth, a band round it at every frame."""
    paint_round((0.84, 0.87, 0.86), 0.17)(c)
    for b in (0.0, BAY / 2, BAY):
        band = rect(-6, b - 1.1, 99, b + 1.1)
        shadow(c, band, 1.4, 0.28).ink(band, (0.79, 0.82, 0.81), 0.8, 0.0)
    for b in np.arange(BAY / 8, BAY, BAY / 4):
        c.shade(rect(-6, b - 0.5, 99, b + 0.5), 0.16, 3.0)


def paint_hook(c):
    """What a jumper's line hangs from the cable by: a snap hook over its folded strap."""
    c.lay(rect(-1, -6, 6, 7.6), HARNESS.but(color=(0.430, 0.425, 0.365))).shade(rect(-1, -6, 6, 1.0), 0.4, 2.5).cut(line([(2.4, -6), (2.4, 6.6)], 0.4), 0.5, 0.8)
    c.lay(rect(-1, 7.6, 6, 30), METAL).ink(disc(2.4, 10.8, 1.25), SEAM, 0.85, 0.0)


def paint_bottle(c):
    paint_round((1.0, 0.72, 0.42), 0.16)(c)
    c.ink(rect(-6, 20, 99, 30), (0.86, 0.87, 0.84), 0.95, 0.0).ink(rect(-6, 23.6, 99, 25.0), SLATE, 0.6, 0.0).lay(rect(-6, 41, 99, 99), DULL)


# ---------------------------------------------------------------------------------------------------------------------
# What is stowed and the crew's things.

def paint_kit(c):
    """Cases and bags piled against the wall, a net drawn over them."""
    c.lay(rect(-6, -6, 70, 200), DARK)
    for box, stuff in ((rect(2, 3, 56, 39, 2.5), BLUE), (rect(5, 41, 36, 68, 2), SAND)):
        proud(c, box, stuff, 2.2, 1.8, 4.0, 0.5)
        c.cut(around(box, 1.0), 0.0, 0.5)
    for a in (12.0, 45.0):
        c.cut(rect(a - 4, 4, a + 4, 38, 1), 0.7, 1.0)
        proud(c, rect(a - 2.6, 25, a + 2.6, 33, 0.8), METAL, 0.8, 0.6, 1.6)
    c.cut(line([(2, 29), (56, 29)], 0.7), 0.8, 0.8).ink(rect(22, 9, 36, 20, 1), (0.70, 0.72, 0.69), 0.75, 0.2).text('07', 29, 14.5, 7.0, SLATE, worn=0.2)
    c.cut(line([(5, 61), (36, 61)], 0.7), 0.8, 0.8)
    proud(c, rect(17, 57.5, 24, 64, 0.8), METAL, 0.8, 0.6, 1.6)
    roll = rect(38, 41, 57, 70, 8)
    proud(c, roll, CANVAS, 5.0, 11.0, 4.0, 0.5)
    strap(c, [[(38, b), (57, b)] for b in (49.0, 61.0)], 2.2, HARNESS, 0.5)
    for box, stuff in ((rect(1, 71, 41, 101, 13), CANVAS.but(color=(0.300, 0.335, 0.330))), (rect(30, 74, 58, 103, 12), CANVAS), (rect(3, 101, 34, 128, 12), TAN.but(color=(0.400, 0.335, 0.250))), (rect(31, 104, 57, 131, 12), CANVAS.but(color=(0.330, 0.345, 0.300)))):
        proud(c, box, stuff, 6.0, 15.0, 5.0, 0.55, 2.0)
    strap(c, [[(12, 72), (12, 100)], [(29, 73), (29, 99)], [(44, 76), (44, 102)], [(12, 103), (12, 126)], [(26, 103), (26, 126)], [(44, 106), (44, 129)]], 2.4, HARNESS, 0.6)
    c.lay(rect(-6, 130, 70, 170), CANVAS.but(color=(0.36, 0.38, 0.33))).cut(line([(-6, 141), (70, 139)], 1.2), 1.2, 5.0)
    c.shade(rect(-6, -6, 70, 8), 0.4, 14.0)
    # The net: rope on the slant, knotted, and a web where one length of it is hooked to the next.
    cord = Stuff('web', (0.690, 0.665, 0.560), fine=1.0)
    strap(c, [ends for k in range(-5, 13) for ends in ([(-6, k * CUSHION - 6), (BAY + 6, k * CUSHION + BAY + 6)], [(-6, k * CUSHION + BAY + 6), (BAY + 6, k * CUSHION - 6)])], 1.15, cord, 0.8, 0.5)
    strap(c, [[(a, -6), (a, 200)] for a in (0.0, BAY)], 5.0, TAN, 1.2, 0.5)


def paint_board(c):
    """A panel to work something by: rows of switches, two dials, lamps, a small lit field."""
    wide, tall = 36.0, 50.0
    c.cut(around(rect(1.2, 1.2, wide - 1.2, tall - 1.2, 1.5), 0.8), 0.7, 0.6).lay(rect(3, 3, wide - 3, tall - 3, 1), Stuff('sheet', (0.235, 0.255, 0.260), worn=0.4))
    screws(c, [(a, b) for a in (1.9, wide - 1.9) for b in (1.9, tall - 1.9)], 0.6)
    for a in (10.5, 25.5):
        c.lay(disc(a, 39, 5.4), METAL).lay(disc(a, 39, 4.6), DARK).ink(line([(a, 39), (a + 2.6, 41.6)], 0.7), (0.95, 0.95, 0.92), 1.0, 0.0)
        c.ink(dots([(a + 3.6 * np.cos(t), 39 + 3.6 * np.sin(t)) for t in np.radians(np.arange(-30, 211, 30))], 1.88, 0.28), (0.85, 0.87, 0.85), 0.9, 0.0)
    c.lay(rect(6, 25.5, 30, 31.5, 0.6), DARK).ink(rect(7.2, 27.0, 18.0, 28.2), MINT, 1.0, 0.0).ink(rect(7.2, 29.2, 24.0, 30.2), MINT, 0.7, 0.0).ink(rect(26.0, 27.0, 28.6, 30.2), AMBER, 1.0, 0.0)
    for j, b in enumerate((8.5, 17.0)):
        for i, a in enumerate((8.0, 14.7, 21.4, 28.1)):
            c.lay(disc(a, b, 1.9), METAL).lay(rect(a - 0.8, b - 0.4, a + 0.8, b + 3.4, 0.6), Stuff('metal', (0.80, 0.81, 0.80)))
            c.shade(rect(a - 1.6, b - 3.4, a + 1.6, b - 1.0), 0.35, 1.4).ink(rect(a - 1.8, b + 4.2, a + 1.8, b + 4.9), (0.82, 0.84, 0.82), 0.8, 0.0)
            if (i + j) % 3 == 0:
                c.ink(disc(a, b + 6.2, 0.75), (MINT, AMBER)[j], 1.0, 0.0)


def paint_signal(c):
    """The light the jumpers wait for: the upper lamp lit, the lower one not yet. All of it glows, so the box is painted darker."""
    c.lay(rect(-6, -6, 40, 30), Stuff('glow', (0.115, 0.122, 0.124)))
    for a, color, rim in ((7.4, (1.0, 0.46, 0.13), (0.42, 0.18, 0.05)), (18.6, (0.045, 0.125, 0.085), (0.16, 0.17, 0.17))):
        c.lay(disc(a, 9.2, 5.0), Stuff('glow', rim)).lay(disc(a, 9.2, 4.1), Stuff('glow', color))
    c.ink(disc(7.4, 9.2, 2.2), (1.0, 0.80, 0.50), 0.9, 0.0).ink(disc(17.4, 10.8, 1.0), (0.22, 0.34, 0.28), 0.8, 0.0)
    c.ink(rect(3.0, 1.6, 11.8, 2.5), (0.42, 0.44, 0.43), 0.9, 0.0).ink(rect(14.2, 1.6, 23.0, 2.5), (0.42, 0.44, 0.43), 0.9, 0.0)


def paint_bulb(c):
    c.lay(rect(-6, -6, 40, 30), Stuff('glow', (0.20, 0.20, 0.19))).lay(rect(1.4, 1.2, 18.6, 7.8, 2.6), GLOW)
    for a in (7.2, 12.8):
        c.ink(rect(a - 0.45, -6, a + 0.45, 20), (0.25, 0.25, 0.24), 1.0, 0.0)


def paint_cushion(c):
    """The crew's own folding seat: a thin pad on a plate."""
    pad = rect(2.5, 2.5, 41.5, 41.5, 4)
    proud(c, pad, Stuff('web', (0.290, 0.320, 0.325)), 2.0, 4.0, 2.5)
    for b in (15.5, 28.5):
        c.cut(line([(3, b), (41, b)], 0.6), 1.0, 4.0)
    c.stitch([(4.4, 4.4), (39.6, 4.4), (39.6, 39.6), (4.4, 39.6), (4.4, 4.4)], MINT, 1.9, 0.5)


def paint_dash(c):
    """The instruments, left place, middle and right: lit fields under a hood, dials below."""
    sky, land = (0.20, 0.52, 0.66), (0.42, 0.29, 0.17)
    c.shade(rect(-6, 38, 99, 50), 0.6, 6.0)
    for a0 in (5.0, 63.0):
        for a, kind in ((a0, 'level'), (a0 + 13.0, 'map')):
            field = rect(a, 19, a + 11, 34, 0.8)
            c.lay(rect(a - 1, 18, a + 12, 35, 1.2), DULL).lay(field, Stuff('glow', (0.035, 0.055, 0.062)))
            if kind == 'level':
                c.ink(both(field, rect(a, 26.0, a + 11, 40)), sky, 1.0, 0.0).ink(both(field, rect(a, 10, a + 11, 26.0)), land, 1.0, 0.0).ink(rect(a + 2, 25.7, a + 9, 26.4), (0.95, 0.96, 0.94), 1.0, 0.0)
            else:
                c.ink(both(field, ring(a + 5.5, 21, 9.5, 0.5)), MINT, 0.9, 0.0).ink(both(field, ring(a + 5.5, 21, 5.5, 0.5)), MINT, 0.6, 0.0).ink(both(field, line([(a + 5.5, 21), (a + 7.6, 33)], 0.7)), (0.95, 0.60, 0.85), 0.9, 0.0)
    c.lay(rect(33, 16, 59, 36, 1), DULL).lay(rect(34, 17, 58, 35, 0.6), Stuff('glow', (0.035, 0.055, 0.062)))
    for k, high in enumerate((9, 10, 7.5, 8, 12, 11)):
        c.ink(rect(36 + 3.6 * k, 19, 38 + 3.6 * k, 19 + high), (MINT, MINT, AMBER)[k // 2], 1.0, 0.0)
    for a in np.r_[np.arange(7, 31, 7.6), np.arange(62, 90, 7.6), 38.0, 46.0, 54.0]:
        c.lay(disc(a, 9, 3.0), DULL).lay(disc(a, 9, 2.4), DARK).ink(line([(a, 9), (a + 1.3, 10.6)], 0.55), (0.92, 0.94, 0.90), 1.0, 0.0)


def paint_console(c):
    """Between the seats: its face (b to 30), and its top with the levers' slots and lit keys."""
    c.cut(around(rect(2, 2, 26, 27, 2), 0.9), 0.7, 0.7)
    c.lay(rect(2, 32, 26, 82, 1), Stuff('sheet', (0.200, 0.216, 0.220), worn=0.4))
    for a in (8, 12, 16, 20):
        c.cut(rect(a - 0.6, 56, a + 0.6, 76, 0.5), 0.8, 0.5).ink(rect(a - 0.5, 56, a + 0.5, 76), SEAM, 0.8, 0.0).lay(rect(a - 1.3, 64, a + 1.3, 68, 0.8), Stuff('metal', (0.78, 0.79, 0.78)))
    for a in (6.5, 11.5, 16.5, 21.5):
        for b in (36, 42, 48):
            c.lay(rect(a - 1.8, b - 1.8, a + 1.8, b + 1.8, 0.4), DARK).ink(rect(a - 1.2, b - 0.4, a + 1.2, b + 0.4), MINT if (a * 2 + b) % 5 < 2 else (0.80, 0.82, 0.80), 0.9, 0.0)


def paint_roof(c):
    """Switches over the crew's heads."""
    c.cut(around(rect(1.5, 1.5, 58.5, 28.5, 1.5), 0.8), 0.6, 0.6)
    for a in np.arange(6, 56, 6.0):
        for b in (7, 15, 23):
            c.lay(disc(a, b, 1.4), METAL)
            if (a + 2 * b) % 4 < 1:
                c.ink(disc(a + 2.4, b, 0.8), MINT if b < 20 else AMBER, 1.0, 0.0)


def paint_chair(c):
    """A crew seat's back, its headrest above it."""
    for shape in (rect(2, 2, 48, 73, 7), rect(3, 78, 47, 96, 6)):
        proud(c, shape, Stuff('web', (0.215, 0.238, 0.245)), 1.6, 3.0, 2.5).ink(around(shape, 0.8), MINT, 0.6, 0.1)
    for b in (26, 50):
        c.cut(line([(4, b), (46, b)], 0.6), 0.9, 4.0)
    c.cut(rect(16, 6, 34, 20, 2), 0.8, 1.2)


#: Every chart: its size, what it is of, how finely it is painted, the way light falls on it (a, b), its painter. None: painted with its light.
WALL, CEILING = (0.0, 1.0), (0.0, 0.6)
CHARTS = {
    'low': ((BAY, 148.0), QUILT, 0.52, WALL, paint_low), 'band': ((BAY, 16.0), BAND, 1.0, WALL, paint_band),
    'quilt': ((BAY, BAY), QUILT, 1.0, WALL, paint_quilt), 'pane': ((BAY, BAY), QUILT, 1.0, WALL, paint_pane), 'high': ((BAY, 48.8), PAINT, 1.0, WALL, paint_high),
    'race': ((BAY, 33.0), PAINT, 0.85, None, paint_race), 'lamp': ((BAY, 26.0), PAINT, 0.8, None, paint_lamp), 'frame': ((BAY, 21.5), FRAME, 1.0, (0.6, 0.0), paint_frame),
    'trim': ((7.0, BAY), FRAME, 1.0, (-0.6, 0.4), paint_trim), 'deck': ((BAY, 119.0), DECK, 1.05, (-0.5, 0.0), paint_deck), 'sill': ((BAY, 18.0), METAL, 0.8, (0.0, -0.6), paint_sill),
    'steps': ((34.0, 40.0), DECK, 0.8, (0.0, 0.6), paint_steps), 'pan': ((60.0, 49.7), SEAT, 1.2, (0.0, 0.5), paint_pan), 'net': ((52.0, 62.0), BACKING, 1.12, WALL, paint_net),
    'head': ((52.0, 19.0), SEAT, 1.1, WALL, paint_head), 'strap': ((4.0, 17.0), HARNESS, 1.0, WALL, paint_strap), 'digits': ((10 * DIGIT, 12.5), BAND, 1.5, None, paint_digits),
    'tube': ((8.0, 8.0), Stuff('sheet', (0.560, 0.580, 0.575), worn=0.0), 1.0, None, paint_round((0.86, 0.88, 0.87), 0.27)),
    'grab': ((8.0, 8.0), Stuff('sheet', tuple(0.82 * v for v in MINT), worn=0.0), 1.0, None, paint_round((0.50, 0.80, 0.70), 0.24)),
    'wire': ((5.0, 6.0), Stuff('sheet', (0.340, 0.355, 0.360), worn=0.0), 1.0, None, paint_round((0.74, 0.76, 0.76), 0.24)),
    'duct': ((18.0, BAY), Stuff('sheet', (0.655, 0.680, 0.670), worn=0.2), 0.75, None, paint_duct), 'hook': ((4.8, 14.0), TAN, 1.2, None, paint_hook),
    'bottle': ((13.0, 54.0), Stuff('sheet', (0.800, 0.360, 0.130), worn=0.2), 0.8, None, paint_bottle),
    'kit': ((BAY, KIT_HIGH), CANVAS, 0.72, WALL, paint_kit), 'board': ((36.0, 50.0), FRAME, 1.1, WALL, paint_board), 'signal': ((26.0, 17.0), DARK, 1.2, None, paint_signal),
    'bulb': ((20.0, 9.0), GLOW, 0.9, None, paint_bulb), 'cushion': ((44.0, 44.0), KICK, 0.6, WALL, paint_cushion),
    'dash': ((92.0, 44.0), DARK, 0.72, None, paint_dash), 'console': ((28.0, 84.0), DARK, 0.6, None, paint_console), 'roof': ((60.0, 30.0), DARK, 0.5, None, paint_roof),
    'chair': ((50.0, 98.0), DARK, 0.5, WALL, paint_chair), 'plain': ((10.0, 10.0), PAINT, 1.0, None, lambda c: None), 'dark': ((10.0, 10.0), Stuff('sheet', (0.200, 0.220, 0.228), worn=0.0), 1.0, None, lambda c: None),
}


def relief(sheet, model):
    """Lays the light on the sheet's small shapes into its colour, each chart from the side its light comes from."""
    for chart in model.charts:
        x, y, w, h, lying = chart.place
        here = slice(y, y + h), slice(x, x + w)
        slope = sheet.normal[here]
        light = 0.52 + 0.48 * slope[..., 2]
        if chart.lit:
            # A tall chart lies on its side in the sheet.
            a, b = chart.lit
            right, down = (-b, -a) if lying else (a, -b)
            light = light + 0.80 * (slope[..., 0] * right + slope[..., 1] * down)
        sheet.color[here] *= np.clip(light, 0.42, 1.55)[..., None]
    sheet.color = np.clip(sheet.color, 0, 1)
