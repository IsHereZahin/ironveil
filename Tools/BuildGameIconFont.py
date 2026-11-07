"""Builds Content/UI/Fonts/GameIcons.ttf: the game's own action and weapon icons, drawn here in code.

One pictogram style for every icon, like the big mobile shooters' HUDs: solid white shapes, people drawn with thick
rounded limbs, weapons as side-on silhouettes. Each icon is built from simple shapes (circles, rings, thick rounded
lines, polygons, rounded boxes, cut-out holes) on a 512 x 512 canvas, y pointing down, then stored as a TrueType glyph
at a private-use codepoint from U+F300 up, a range Material Icons leaves free. The UI's icon font family
(UIronveilUIResources) draws that range from this font and everything else from Material Icons, so a game icon is
used like any other glyph (IronveilIcons).

Run from the project folder after changing an icon:  python -P Tools/BuildGameIconFont.py
Needs fontTools (pip install --user fonttools). Writes a preview list to GameIcons.codepoints.
"""
import math
import pathlib

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

PROJECT = pathlib.Path(__file__).resolve().parent.parent
OUTPUT = PROJECT / "Content" / "UI" / "Fonts" / "GameIcons.ttf"
CODEPOINTS = PROJECT / "Content" / "UI" / "Fonts" / "GameIcons.codepoints"
FIRST_CODEPOINT = 0xF300

# Material Icons' layout: a 512-unit em sitting on the baseline. The canvas is drawn into the same box.
UNITS_PER_EM = 512
STEPS_PER_CIRCLE = 72


# ---------------------------------------------------------------------------------------------------------------------
# Shapes. Each returns closed contours (lists of (x, y) on the canvas). Filled shapes and holes are given opposite
# windings when the glyph is assembled; a hole only cuts where exactly one filled shape lies under it.

def circle(cx, cy, r):
    return [[(cx + r * math.cos(a), cy + r * math.sin(a)) for a in angles(0, 360)]]


def angles(start, end, steps=None):
    span = end - start
    count = steps or max(8, int(STEPS_PER_CIRCLE * abs(span) / 360))
    return [math.radians(start + span * i / count) for i in range(count + 1)][:-1] if abs(span) >= 360 else \
        [math.radians(start + span * i / count) for i in range(count + 1)]


def line(x1, y1, x2, y2, width):
    """A thick line with round ends (a capsule)."""
    r = width / 2
    heading = math.degrees(math.atan2(y2 - y1, x2 - x1))
    points = [(x2 + r * math.cos(a), y2 + r * math.sin(a)) for a in angles(heading - 90, heading + 90, 16)]
    points += [(x1 + r * math.cos(a), y1 + r * math.sin(a)) for a in angles(heading + 90, heading + 270, 16)]
    return [points]


def path(points, width):
    """A thick polyline with round joints and ends: one capsule per segment, overlapping into one shape."""
    contours = []
    for (x1, y1), (x2, y2) in zip(points, points[1:]):
        contours += line(x1, y1, x2, y2, width)
    return contours


def poly(*points):
    return [list(points)]


def box(x1, y1, x2, y2, r=0):
    """A box, its corners rounded by r."""
    if r <= 0:
        return [[(x1, y1), (x2, y1), (x2, y2), (x1, y2)]]
    points = []
    for cx, cy, start in ((x2 - r, y1 + r, -90), (x2 - r, y2 - r, 0), (x1 + r, y2 - r, 90), (x1 + r, y1 + r, 180)):
        points += [(cx + r * math.cos(a), cy + r * math.sin(a)) for a in angles(start, start + 90, 10)]
    return [points]


def arc(cx, cy, r, start, end, width):
    """A thick arc with round ends, from start to end degrees (clockwise on screen)."""
    outer = [(cx + (r + width / 2) * math.cos(a), cy + (r + width / 2) * math.sin(a)) for a in angles(start, end)]
    inner = [(cx + (r - width / 2) * math.cos(a), cy + (r - width / 2) * math.sin(a)) for a in angles(end, start)]
    contours = [outer + inner]
    for a in (start, end):
        contours += circle(cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a)), width / 2)
    return contours


def turned(contours, degrees, cx=256, cy=256):
    """Contours turned about (cx, cy), clockwise on screen."""
    a = math.radians(degrees)
    c, s = math.cos(a), math.sin(a)
    return [[(cx + (x - cx) * c - (y - cy) * s, cy + (x - cx) * s + (y - cy) * c) for x, y in contour] for contour in contours]


def icon(filled, holes=()):
    return (filled, list(holes))


# ---------------------------------------------------------------------------------------------------------------------
# The icons. People face right; weapons point right.

LIMB = 58
TORSO = 84


def bullet():
    """One cartridge, point up: the fire button."""
    tip = [(256 + 48 * math.cos(a), 168 + 112 * math.sin(a)) for a in angles(180, 360, 24)]
    shapes = [tip + [(304, 176), (208, 176)]]
    shapes += box(208, 196, 304, 404)
    shapes += box(194, 412, 318, 446, 6)
    return shapes


def fire():
    return icon(turned(bullet(), 40))


def scope():
    ring = circle(256, 256, 186)
    shapes = ring + line(256, 36, 256, 186, 34) + line(256, 326, 256, 476, 34)
    shapes += line(36, 256, 186, 256, 34) + line(326, 256, 476, 256, 34) + circle(256, 256, 30)
    return icon(shapes, circle(256, 256, 150))


def helmeted_head(cx, cy):
    """A soldier's head in a helmet, facing right: the helmet's dome and brim over the face."""
    shapes = circle(cx, cy + 10, 44)
    shapes += [[(cx - 4 + 58 * math.cos(a), cy + 2 + 50 * math.sin(a)) for a in angles(180, 360, 24)]]
    shapes += line(cx - 58, cy + 4, cx + 62, cy + 4, 18)
    return shapes


def held_rifle(x1, y1, x2, y2):
    """A rifle shouldered from (x1, y1) at the stock to (x2, y2) at the muzzle, magazine hanging below."""
    shapes = line(x1, y1, x2, y2, 26)
    length = math.hypot(x2 - x1, y2 - y1)
    ux, uy = (x2 - x1) / length, (y2 - y1) / length
    mx, my = x1 + ux * length * 0.42, y1 + uy * length * 0.42
    shapes += poly((mx - ux * 14, my - uy * 14), (mx + ux * 22, my + uy * 22), (mx + ux * 30 - uy * 70, my + uy * 30 + ux * 70),
                   (mx - ux * 4 - uy * 66, my - uy * 4 + ux * 66))
    return shapes


def crouch():
    # A soldier down on one knee, rifle shouldered: helmet, leaning back, front shin upright, back knee on the ground.
    shapes = helmeted_head(300, 108)
    shapes += line(284, 190, 226, 304, TORSO)
    shapes += path([(226, 310), (336, 318), (330, 448)], LIMB)
    shapes += path([(214, 316), (190, 446), (90, 450)], LIMB)
    shapes += box(316, 448 - 26, 392, 474, 12)
    shapes += held_rifle(236, 214, 490, 184)
    shapes += path([(282, 198), (334, 238), (392, 210)], 42)
    return icon(shapes)


def jump():
    # A leap forward over the ground: leading leg reaching ahead, trailing leg kicked back, arms swinging.
    shapes = circle(318, 88, 50)
    shapes += line(300, 164, 248, 272, TORSO)
    shapes += path([(252, 278), (340, 300), (412, 368)], LIMB)
    shapes += path([(238, 282), (176, 348), (96, 318)], LIMB)
    shapes += path([(296, 180), (366, 168), (420, 112)], 44)
    shapes += path([(284, 186), (214, 210), (166, 168)], 44)
    shapes += box(70, 456, 442, 478, 10)
    return icon(shapes)


def reload():
    # A curved magazine, rounds showing, inside an arrow going round it: change the magazine.
    shapes = poly((214, 160), (290, 160), (318, 370), (246, 386))
    shapes += [[(252 + 34 * math.cos(a), 142 + 48 * math.sin(a)) for a in angles(180, 360, 16)] + [(286, 146), (218, 146)]]
    shapes += arc(256, 256, 192, -60, 210, 42)
    end = math.radians(210)
    ex, ey = 256 + 192 * math.cos(end), 256 + 192 * math.sin(end)
    tx, ty = -math.sin(end), math.cos(end)
    nx, ny = math.cos(end), math.sin(end)
    shapes += poly((ex + tx * 64, ey + ty * 64), (ex + nx * 50 - tx * 10, ey + ny * 50 - ty * 10), (ex - nx * 50 - tx * 10, ey - ny * 50 - ty * 10))
    holes = box(230, 204, 288, 218, 6) + box(238, 258, 296, 272, 6)
    return icon(shapes, holes)


def medkit():
    shapes = box(76, 160, 436, 432, 46) + arc(256, 168, 64, 180, 360, 34)
    cross = poly((226, 222), (286, 222), (286, 274), (338, 274), (338, 334), (286, 334), (286, 386), (226, 386),
                 (226, 334), (174, 334), (174, 274), (226, 274))
    return icon(shapes, cross)


def pick_up():
    # An open hand reaching down to take something.
    shapes = box(160, 236, 372, 420, 70)
    for x, top in ((190, 120), (238, 86), (286, 92), (334, 128)):
        shapes += line(x, 280, x, top, 46)
    shapes += line(176, 344, 98, 262, 50)
    shapes += poly((226, 448), (306, 448), (266, 494))
    return icon(shapes)


def swap():
    shapes = arc(256, 256, 160, 200, 330, 40) + poly((426, 200), (470, 300), (366, 296))
    shapes += arc(256, 256, 160, 20, 150, 40) + poly((86, 312), (42, 212), (146, 216))
    return icon(shapes)


def health():
    shapes = circle(180, 196, 104) + circle(332, 196, 104)
    shapes += poly((84, 236), (256, 452), (428, 236), (256, 150))
    return icon(shapes)


def armor():
    vest = poly((148, 92), (214, 92), (256, 156), (298, 92), (364, 92), (388, 176), (410, 420), (256, 456), (102, 420), (124, 176))
    holes = box(166, 236, 346, 262, 10) + box(160, 312, 352, 338, 10)
    return icon(vest, holes)


def sprint():
    shapes = circle(352, 92, 50)
    shapes += line(330, 168, 250, 286, TORSO)
    shapes += path([(256, 292), (342, 352), (300, 450)], LIMB)
    shapes += path([(244, 296), (176, 392), (82, 380)], LIMB)
    shapes += path([(320, 184), (412, 222), (452, 176)], 46)
    shapes += path([(312, 190), (226, 196), (178, 262)], 46)
    return icon(shapes)


def rifle():
    shapes = poly((26, 206), (112, 200), (128, 214), (128, 262), (64, 280), (26, 286))   # stock
    shapes += box(118, 216, 168, 240)                                                    # buffer tube
    shapes += box(160, 196, 318, 252, 6)                                                 # receiver
    shapes += box(170, 182, 312, 198, 3)                                                 # top rail
    shapes += box(196, 146, 284, 186, 16)                                                # optic
    shapes += box(310, 204, 424, 248, 8)                                                 # handguard
    shapes += box(418, 218, 466, 232)                                                    # barrel
    shapes += box(460, 210, 490, 240, 5)                                                 # muzzle brake
    shapes += box(408, 178, 418, 206)                                                    # front sight
    shapes += poly((194, 248), (232, 248), (220, 334), (180, 330))                      # grip
    shapes += poly((258, 248), (304, 248), (322, 334), (276, 348))                      # curved magazine
    holes = box(330, 218, 352, 234, 6) + box(362, 218, 384, 234, 6) + box(394, 218, 412, 234, 6)  # vents
    return icon(shapes, holes)


def pistol():
    shapes = box(102, 168, 418, 236, 10)                                       # slide
    shapes += box(408, 186, 432, 220, 6)                                       # muzzle
    shapes += box(120, 230, 360, 256)                                          # frame
    shapes += poly((122, 248), (218, 248), (196, 404), (106, 404))             # grip
    shapes += arc(250, 266, 34, 0, 180, 18)                                    # trigger guard
    shapes += box(118, 154, 146, 170) + box(380, 154, 400, 170)                # sights
    return icon(shapes)


def smg():
    shapes = path([(156, 214), (64, 214), (64, 268)], 22)                      # folded stock
    shapes += box(146, 196, 336, 258, 8)                                       # receiver
    shapes += box(330, 210, 420, 244, 6) + box(414, 218, 470, 236)             # handguard and barrel
    shapes += box(184, 180, 300, 198)                                          # top rail
    shapes += poly((172, 254), (210, 254), (198, 330), (160, 330))             # grip
    shapes += box(240, 254, 278, 380, 6)                                       # straight magazine
    return icon(shapes)


def headshot():
    shapes = circle(256, 256, 186) + circle(256, 256, 64)
    shapes += line(256, 26, 256, 110, 30) + line(256, 402, 256, 486, 30)
    shapes += line(26, 256, 110, 256, 30) + line(402, 256, 486, 256, 30)
    return icon(shapes, circle(256, 256, 154))


def kill():
    # A skull: the kill feed's mark between the eliminator and the eliminated.
    shapes = circle(256, 222, 168) + box(168, 300, 344, 452, 34)
    holes = circle(190, 236, 48) + circle(322, 236, 48) + poly((256, 258), (232, 296), (280, 296))
    holes += box(206, 392, 226, 452) + box(246, 392, 266, 452) + box(286, 392, 306, 452)
    return icon(shapes, holes)


def prone():
    # A soldier lying flat behind a rifle: helmet up front, body and legs stretched back along the ground.
    shapes = helmeted_head(352, 292)
    shapes += line(304, 342, 168, 360, 74)
    shapes += path([(170, 360), (96, 366), (30, 380)], 50)
    shapes += path([(170, 374), (110, 396), (40, 414)], 46)
    shapes += held_rifle(318, 332, 494, 318)
    shapes += path([(300, 340), (370, 370), (424, 344)], 38)
    shapes += box(20, 438, 492, 456, 9)
    return icon(shapes)


def grenade():
    # A frag grenade: ribbed body, fuze on top, the lever down its side and the pull ring.
    body = [[(236 + 132 * math.cos(a), 318 + 150 * math.sin(a)) for a in angles(0, 360)]]
    shapes = body + box(190, 132, 282, 182, 12)
    shapes += path([(276, 140), (346, 156), (372, 290)], 32)
    shapes += circle(156, 136, 46)
    holes = circle(156, 136, 26)
    holes += box(124, 254, 348, 272, 9) + box(110, 326, 362, 344, 9) + box(124, 398, 348, 416, 9)
    return icon(shapes, holes)


def backpack():
    # A backpack seen from the front: carry handle, rounded body, a front pocket and the flap's seam.
    shapes = box(124, 150, 388, 456, 64) + arc(256, 150, 48, 180, 360, 28)
    shapes += box(186, 306, 326, 404, 22)
    holes = box(166, 286, 346, 424, 32) + box(150, 222, 362, 238, 8)
    return icon(shapes, holes)


# ---------------------------------------------------------------------------------------------------------------------
# The lobby's icons: currencies, the menus, the social buttons and the emotes.

def regular_polygon(cx, cy, r, sides, start=-90):
    return [[(cx + r * math.cos(math.radians(start + 360 * i / sides)), cy + r * math.sin(math.radians(start + 360 * i / sides)))
             for i in range(sides)]]


def iron():
    # The everyday currency: a hex nut, flat on top, its bore through the middle.
    return icon(regular_polygon(256, 256, 214, 6, 0), circle(256, 256, 92))


def veil():
    # The premium currency: a cut shard, table on top, facets meeting at the point.
    shapes = poly((150, 96), (362, 96), (452, 206), (256, 452), (60, 206))
    holes = poly((172, 128), (232, 128), (200, 190), (104, 190)) + poly((280, 128), (340, 128), (408, 190), (312, 190))
    holes += poly((236, 140), (276, 140), (300, 190), (212, 190)) + poly((126, 222), (220, 222), (248, 380))
    holes += poly((292, 222), (386, 222), (264, 380))
    return icon(shapes, holes)


def mail():
    shapes = box(52, 112, 460, 400, 22)
    holes = poly((92, 146), (420, 146), (256, 272)) + poly((84, 184), (226, 292), (84, 366)) + poly((428, 184), (428, 366), (286, 292))
    holes += poly((116, 368), (246, 300), (256, 308), (266, 300), (396, 368))
    return icon(shapes, holes)


def bust(cx, cy, scale=1.0):
    """A person from the chest up, facing the viewer: head and rounded shoulders."""
    head = circle(cx, cy - 92 * scale, 70 * scale)
    body = [[(cx + 132 * scale * math.cos(a), cy + 110 * scale + 120 * scale * math.sin(a)) for a in angles(180, 360, 28)]
            + [(cx + 132 * scale, cy + 140 * scale), (cx - 132 * scale, cy + 140 * scale)]]
    return head + body


def friends():
    # Two people side by side, the second a step behind and higher, a clear gap between them.
    return icon(bust(188, 282, 0.86) + bust(374, 210, 0.66))


def store():
    # A shopping bag: the body widening down, two handles, a fold along the top.
    shapes = poly((110, 170), (402, 170), (436, 452), (76, 452))
    shapes += arc(206, 172, 56, 180, 360, 30) + arc(306, 172, 56, 180, 360, 30)
    holes = box(132, 196, 380, 214, 6)
    return icon(shapes, holes)


def armory():
    # A rifle racked over an ammunition case: the loadout.
    shapes = box(70, 300, 442, 468, 16) + box(196, 270, 316, 304, 10)
    holes = box(100, 354, 412, 372, 8) + box(236, 396, 276, 440, 6)
    gun = turned(rifle()[0], -12, 256, 220)
    return icon(gun + shapes, holes)


def operator():
    # A soldier's bust, facing the viewer: helmet with its brim and strap, shoulders with a collar.
    shapes = [[(256 + 118 * math.cos(a), 176 + 112 * math.sin(a)) for a in angles(180, 360, 32)] + [(374, 186), (138, 186)]]
    shapes += box(118, 176, 394, 206, 14)
    shapes += circle(256, 236, 74)
    shapes += [[(256 + 196 * math.cos(a), 470 + 150 * math.sin(a)) for a in angles(180, 360, 32)] + [(452, 490), (60, 490)]]
    holes = poly((222, 336), (290, 336), (256, 398))
    return icon(shapes, holes)


def veil_pass():
    # The season pass: a pennant hanging from a bar, two chevrons cut through it.
    shapes = box(96, 64, 416, 104, 12) + poly((128, 96), (384, 96), (384, 448), (256, 372), (128, 448))
    holes = poly((172, 168), (256, 222), (340, 168), (340, 210), (256, 264), (172, 210))
    holes += poly((172, 258), (256, 312), (340, 258), (340, 300), (256, 354), (172, 300))
    return icon(shapes, holes)


def missions():
    # A clipboard of orders, the first two ticked.
    shapes = box(96, 92, 416, 468, 26) + box(186, 52, 326, 128, 18)
    holes = box(130, 150, 382, 436, 10)
    shapes += path([(156, 214), (184, 244), (230, 188)], 26) + box(256, 202, 356, 226, 10)
    shapes += path([(156, 308), (184, 338), (230, 282)], 26) + box(256, 296, 356, 320, 10)
    shapes += box(160, 386, 230, 410, 10) + box(256, 386, 356, 410, 10)
    return icon(shapes, holes)


def event():
    # A calendar page with a star: a limited-time event.
    shapes = box(60, 100, 452, 456, 26) + box(132, 52, 172, 140, 14) + box(340, 52, 380, 140, 14)
    holes = box(96, 188, 416, 420, 8)
    star = []
    for i in range(10):
        r = 104 if i % 2 == 0 else 44
        a = math.radians(-90 + i * 36)
        star.append((256 + r * math.cos(a), 314 + r * math.sin(a)))
    return icon(shapes + [star], holes)


def rank():
    # Three stacked chevrons: the player's rank insignia.
    shapes = []
    for top in (96, 210, 324):
        shapes += poly((76, top), (256, top + 92), (436, top), (436, top + 74), (256, top + 166), (76, top + 74))
    return icon(shapes)


def clan():
    # A shield bearing a star: the player's clan.
    shapes = poly((256, 40), (436, 104), (424, 268), (256, 474), (88, 268), (76, 104))
    star = []
    for i in range(10):
        r = 110 if i % 2 == 0 else 46
        a = math.radians(-90 + i * 36)
        star.append((256 + r * math.cos(a), 242 + r * math.sin(a)))
    return icon(shapes, [star])


def turntable():
    # Turn the hero round: a flattened arrow circling a standing figure.
    shapes = circle(256, 96, 44) + line(256, 156, 256, 300, 66) + path([(232, 296), (220, 420)], 44) + path([(280, 296), (292, 420)], 44)
    shapes += line(222, 172, 182, 274, 36) + line(290, 172, 330, 274, 36)
    rx, ry, cy = 220, 60, 410
    ring = [(256 + rx * math.cos(a), cy + ry * math.sin(a)) for a in angles(200, 500, 64)]
    shapes += path(ring, 30)
    # The arrowhead at the ring's end, pointing on round the ellipse.
    end = math.radians(500)
    ex, ey = 256 + rx * math.cos(end), cy + ry * math.sin(end)
    tx, ty = -rx * math.sin(end), ry * math.cos(end)
    length = math.hypot(tx, ty)
    tx, ty = tx / length, ty / length
    nx, ny = -ty, tx
    shapes += poly((ex + tx * 62, ey + ty * 62), (ex + nx * 40, ey + ny * 40), (ex - nx * 40, ey - ny * 40))
    return icon(shapes)


def wave():
    # An open hand raised in greeting, fingers spread, tilted as it waves.
    shapes = box(150, 236, 356, 450, 84)
    for x, top, lean in ((176, 104, -22), (230, 64, -8), (284, 70, 6), (334, 116, 18)):
        shapes += line(x, 300, x + lean, top, 48)
    shapes += line(170, 352, 74, 258, 52)
    return icon(turned(shapes, -14))


def salute():
    # A soldier at attention, side on, saluting: the hand at the helmet's brim, elbow out.
    shapes = helmeted_head(222, 120)
    shapes += line(222, 200, 222, 330, TORSO) + path([(212, 330), (206, 470)], LIMB) + path([(236, 330), (246, 470)], LIMB)
    shapes += path([(232, 212), (352, 196), (286, 104)], 44)
    shapes += line(206, 214, 196, 338, 40)
    return icon(shapes)


def cheer():
    # Arms thrown up in a V: a win, a cheer.
    shapes = circle(256, 172, 54) + line(256, 248, 256, 356, TORSO)
    shapes += path([(232, 254), (168, 168), (130, 64)], 46) + path([(280, 254), (344, 168), (382, 64)], 46)
    shapes += circle(124, 56, 34) + circle(388, 56, 34)
    shapes += path([(240, 356), (218, 480)], LIMB) + path([(272, 356), (294, 480)], LIMB)
    return icon(shapes)


def spar():
    # A clenched fist, knuckles forward, thumb across: a fighting stance.
    shapes = box(108, 150, 404, 392, 70) + box(160, 360, 352, 470, 26)
    holes = box(196, 186, 212, 262, 8) + box(268, 186, 284, 262, 8) + box(340, 194, 356, 262, 8)
    holes += box(140, 286, 330, 304, 9)
    return icon(shapes, holes)


def invite():
    # A person with a plus: add to the squad.
    shapes = bust(214, 270, 0.92)
    shapes += box(352, 196, 392, 356, 10) + box(292, 256, 452, 296, 10)
    return icon(shapes)


def chat():
    # A speech bubble with three dots.
    shapes = box(52, 84, 460, 376, 54) + poly((132, 360), (220, 360), (112, 460))
    holes = circle(166, 230, 30) + circle(256, 230, 30) + circle(346, 230, 30)
    return icon(shapes, holes)


def manual():
    # A field manual: a closed book with a strap and a cross on the cover.
    shapes = box(108, 52, 412, 460, 22)
    holes = box(132, 76, 160, 436)
    holes += poly((242, 186), (290, 186), (290, 234), (338, 234), (338, 282), (290, 282), (290, 330), (242, 330),
                  (242, 282), (194, 282), (194, 234), (242, 234))
    shapes += box(400, 220, 440, 292, 8)
    return icon(shapes, holes)


# Codepoints follow this order from U+F300; append new icons at the end so existing codepoints never move.
ICONS = [
    ("fire", fire), ("scope", scope), ("crouch", crouch), ("jump", jump), ("reload", reload), ("medkit", medkit),
    ("pick_up", pick_up), ("swap", swap), ("health", health), ("armor", armor), ("sprint", sprint),
    ("rifle", rifle), ("pistol", pistol), ("smg", smg), ("headshot", headshot), ("kill", kill),
    ("prone", prone), ("grenade", grenade), ("backpack", backpack),
    ("iron", iron), ("veil", veil), ("mail", mail), ("friends", friends), ("store", store), ("armory", armory),
    ("operator", operator), ("veil_pass", veil_pass), ("missions", missions), ("event", event), ("rank", rank),
    ("clan", clan), ("turntable", turntable), ("wave", wave), ("salute", salute), ("cheer", cheer), ("spar", spar),
    ("invite", invite), ("chat", chat), ("manual", manual),
]


# ---------------------------------------------------------------------------------------------------------------------
# Glyphs.

def signed_area(contour):
    return sum(x1 * y2 - x2 * y1 for (x1, y1), (x2, y2) in zip(contour, contour[1:] + contour[:1])) / 2


def to_font(x, y):
    return (round(x * UNITS_PER_EM / 512), round(UNITS_PER_EM - y * UNITS_PER_EM / 512))


def glyph_from(filled, holes):
    pen = TTGlyphPen(None)
    # TrueType fills by winding: every filled shape one way round, every hole the other.
    for contours, want_positive in ((filled, False), (holes, True)):
        for contour in contours:
            points = [to_font(x, y) for x, y in contour]
            if (signed_area(points) > 0) != want_positive:
                points.reverse()
            pen.moveTo(points[0])
            for point in points[1:]:
                pen.lineTo(point)
            pen.closePath()
    return pen.glyph()


def main():
    names = [".notdef"] + [name for name, _ in ICONS]
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    cmap = {}
    for index, (name, draw) in enumerate(ICONS):
        glyphs[name] = glyph_from(*draw())
        cmap[FIRST_CODEPOINT + index] = name

    font = FontBuilder(UNITS_PER_EM, isTTF=True)
    font.setupGlyphOrder(names)
    font.setupCharacterMap(cmap)
    font.setupGlyf(glyphs)
    glyf = font.font["glyf"]
    font.setupHorizontalMetrics({name: (UNITS_PER_EM, getattr(glyf[name], "xMin", 0)) for name in names})
    font.setupHorizontalHeader(ascent=UNITS_PER_EM, descent=0)
    font.setupNameTable({"familyName": "Ironveil Game Icons", "styleName": "Regular"})
    font.setupOS2(sTypoAscender=UNITS_PER_EM, sTypoDescender=0, sTypoLineGap=0, usWinAscent=UNITS_PER_EM, usWinDescent=0)
    font.setupPost()
    font.save(str(OUTPUT))

    CODEPOINTS.write_text("".join("%s %x\n" % (name, cp) for cp, name in sorted(cmap.items())), encoding="utf-8")
    print("wrote %s (%d icons) and %s" % (OUTPUT, len(ICONS), CODEPOINTS.name))


if __name__ == "__main__":
    main()
