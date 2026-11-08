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


# ---------------------------------------------------------------------------------------------------------------------
# Gear: the helmet, the other weapons, each throwable and healing item, ammunition and the attachments, so every item
# shows what it is in the HUD, the loot list and the bag. Weapons point right, side on.

def helmet():
    # A combat helmet side on, facing right: the dome, the brim band flaring at the back, the mount at the front, the
    # chin strap hanging under it.
    shapes = [[(250 + 190 * math.cos(a), 304 + 178 * math.sin(a)) for a in angles(180, 360, 48)]]
    shapes += box(56, 292, 448, 334, 14)
    shapes += poly((60, 300), (34, 356), (112, 356), (126, 322))
    shapes += box(394, 196, 448, 252, 10)
    shapes += path([(146, 330), (190, 424), (300, 424), (350, 330)], 22)
    holes = box(104, 236, 210, 252, 7)
    return icon(shapes, holes)


def shotgun():
    shapes = poly((22, 204), (124, 196), (150, 210), (150, 254), (88, 288), (22, 294))   # stock
    shapes += box(144, 196, 268, 252, 8)                                                 # receiver
    shapes += box(262, 200, 490, 222, 4)                                                 # barrel
    shapes += box(262, 226, 432, 244, 4)                                                 # magazine tube
    shapes += box(312, 216, 408, 262, 12)                                                # pump
    shapes += poly((168, 248), (206, 248), (196, 326), (156, 322))                      # grip
    shapes += arc(218, 256, 24, 0, 180, 14)                                              # trigger guard
    shapes += box(474, 190, 486, 202)                                                    # bead
    holes = box(326, 232, 394, 240, 4) + box(326, 244, 394, 252, 4)                      # pump grooves
    return icon(shapes, holes)


def dmr():
    shapes = poly((22, 200), (118, 196), (134, 210), (134, 262), (70, 282), (22, 288))   # stock
    shapes += box(124, 214, 166, 238)                                                    # buffer tube
    shapes += box(160, 198, 312, 252, 6)                                                 # receiver
    shapes += box(306, 208, 422, 244, 8)                                                 # handguard
    shapes += box(416, 220, 494, 232)                                                    # long barrel
    shapes += box(188, 138, 302, 170, 14)                                                # scope tube
    shapes += box(170, 130, 200, 178, 8) + box(290, 128, 326, 180, 8)                    # scope bells
    shapes += box(214, 168, 228, 200) + box(266, 168, 280, 200)                          # rings
    shapes += poly((192, 248), (228, 248), (218, 330), (180, 326))                      # grip
    shapes += box(252, 248, 298, 320, 4)                                                 # box magazine
    return icon(shapes)


def sniper():
    shapes = poly((20, 214), (60, 196), (152, 200), (180, 226), (180, 252), (130, 252), (96, 292), (28, 294))  # stock
    shapes += box(172, 210, 322, 248, 6)                                                 # action
    shapes += box(316, 218, 484, 232)                                                    # barrel
    shapes += box(478, 212, 500, 238, 4)                                                 # muzzle brake
    shapes += box(178, 150, 318, 180, 14)                                                # scope tube
    shapes += box(160, 140, 196, 190, 8) + box(302, 134, 346, 196, 8)                    # bells, the objective bigger
    shapes += box(214, 178, 228, 212) + box(270, 178, 284, 212)                          # rings
    shapes += path([(226, 238), (208, 270)], 14) + circle(204, 276, 13)                  # bolt handle
    shapes += poly((196, 244), (232, 244), (220, 312), (186, 308))                      # grip
    shapes += path([(412, 232), (444, 300)], 12) + path([(422, 232), (386, 300)], 12)    # bipod
    return icon(shapes)


def smoke():
    # A smoke canister: the cylinder banded, its fuze, lever and ring, the smoke billowing from the top.
    shapes = box(150, 214, 300, 456, 22)
    shapes += box(180, 172, 270, 218, 8)
    shapes += path([(262, 180), (324, 198), (332, 300)], 26)
    shapes += circle(140, 168, 34)
    shapes += circle(340, 124, 54) + circle(410, 88, 44) + circle(404, 158, 40) + circle(462, 124, 34)
    holes = circle(140, 168, 18) + box(170, 300, 280, 318, 8) + box(170, 362, 280, 380, 8)
    return icon(shapes, holes)


def flash():
    # A stun grenade: a vented cylinder with its fuze and lever, rays bursting over it.
    shapes = box(178, 216, 300, 444, 18)
    shapes += box(200, 178, 278, 218, 8)
    shapes += path([(270, 186), (322, 206), (328, 298)], 24)
    for degrees in range(-150, 31, 30):
        a = math.radians(degrees)
        shapes += line(240 + 126 * math.cos(a), 164 + 126 * math.sin(a), 240 + 206 * math.cos(a), 164 + 206 * math.sin(a), 22)
    holes = []
    for y in (272, 332, 392):
        holes += circle(214, y, 12) + circle(264, y, 12)
    return icon(shapes, holes)


def incendiary():
    # A fire bottle: the bottle with its label, the neck, a rag stuffed in it and the flame on the rag.
    shapes = box(170, 232, 330, 458, 42) + box(222, 152, 278, 238, 10)
    shapes += poly((224, 152), (276, 152), (292, 104), (238, 92))
    shapes += poly((262, 18), (316, 70), (322, 112), (296, 142), (264, 134), (238, 102), (246, 64))
    holes = box(202, 302, 298, 398, 14)
    return icon(shapes, holes)


def bandage():
    # A roll of bandage, its wound layers showing on the end, the loose end unrolling to the right.
    shapes = circle(200, 232, 144)
    shapes += poly((200, 340), (474, 352), (470, 404), (196, 376))
    # The layer line as one band without round ends: overlapping holes would fill each other back in.
    layer = [(200 + 104 * math.cos(a), 232 + 104 * math.sin(a)) for a in angles(200, 470)]
    layer += [(200 + 88 * math.cos(a), 232 + 88 * math.sin(a)) for a in angles(470, 200)]
    holes = circle(200, 232, 46) + [layer]
    return icon(shapes, holes)


def first_aid():
    # A first aid pouch: soft and rounded, a carry loop, the flap's seam and the cross.
    shapes = box(96, 150, 416, 432, 70) + box(190, 112, 322, 160, 16)
    holes = box(134, 204, 378, 218, 7)
    holes += poly((232, 240), (280, 240), (280, 280), (320, 280), (320, 328), (280, 328), (280, 368), (232, 368), (232, 328),
                  (192, 328), (192, 280), (232, 280))
    return icon(shapes, holes)


def energy_drink():
    # A can with a lightning bolt on it.
    shapes = box(160, 112, 352, 460, 30) + box(178, 82, 334, 118, 12)
    bolt = poly((284, 150), (204, 302), (256, 302), (226, 424), (312, 252), (260, 252), (292, 150))
    return icon(shapes, bolt)


def ammo():
    # Three cartridges standing side by side: a box of rounds.
    shapes = []
    for cx in (144, 256, 368):
        tip = [(cx + 40 * math.cos(a), 176 + 92 * math.sin(a)) for a in angles(180, 360, 20)]
        shapes += [tip + [(cx + 40, 182), (cx - 40, 182)]]
        shapes += box(cx - 40, 196, cx + 40, 410)
        shapes += box(cx - 48, 416, cx + 48, 448, 6)
    return icon(shapes)


def red_dot():
    # A reflex sight: the housing with its window and the dot in it, on its mount.
    shapes = poly((96, 382), (96, 222), (152, 152), (378, 152), (420, 202), (420, 382))
    shapes += box(70, 382, 446, 422, 10)
    holes = box(140, 198, 384, 344, 30)
    shapes += circle(262, 270, 28)
    return icon(shapes, holes)


def scope_sight():
    # A telescopic sight side on: the tube, the eyepiece and the larger objective, a turret, the rings and the mount.
    shapes = box(110, 222, 400, 270, 20)
    shapes += box(56, 208, 130, 284, 14) + box(380, 196, 466, 296, 16)
    shapes += box(230, 176, 278, 226, 8)
    shapes += box(170, 268, 196, 332) + box(318, 268, 344, 332)
    shapes += box(140, 328, 380, 352, 6)
    return icon(shapes)


def suppressor():
    # A suppressor: a long fluted can and the thread that screws onto the muzzle.
    shapes = box(110, 200, 470, 312, 40) + box(48, 230, 120, 282, 8)
    holes = box(180, 236, 420, 250, 7) + box(180, 262, 420, 276, 7)
    return icon(shapes, holes)


def grip():
    # A vertical foregrip under a length of rail, finger grooves cut in it.
    shapes = box(90, 150, 422, 198, 10) + box(196, 192, 302, 452, 40)
    holes = box(218, 252, 280, 264, 6) + box(218, 304, 280, 316, 6) + box(218, 356, 280, 368, 6)
    return icon(shapes, holes)


def magazine():
    # A long curved magazine with a round showing at its lips.
    shapes = poly((180, 140), (300, 140), (344, 440), (240, 462))
    shapes += [[(240 + 46 * math.cos(a), 128 + 40 * math.sin(a)) for a in angles(180, 360, 16)] + [(286, 132), (194, 132)]]
    holes = box(214, 218, 296, 234, 8) + box(222, 288, 310, 304, 8) + box(232, 358, 322, 374, 8)
    return icon(shapes, holes)


def stock():
    # A rifle's buttstock with its cut-out, on the buffer tube.
    shapes = poly((56, 176), (300, 194), (332, 214), (332, 272), (252, 302), (56, 352)) + box(322, 218, 474, 254, 6)
    holes = poly((124, 236), (240, 238), (222, 286), (124, 300))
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
    ("helmet", helmet), ("shotgun", shotgun), ("dmr", dmr), ("sniper", sniper), ("smoke", smoke), ("flash", flash),
    ("incendiary", incendiary), ("bandage", bandage), ("first_aid", first_aid), ("energy_drink", energy_drink),
    ("ammo", ammo), ("red_dot", red_dot), ("scope_sight", scope_sight), ("suppressor", suppressor), ("grip", grip),
    ("magazine", magazine), ("stock", stock),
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
