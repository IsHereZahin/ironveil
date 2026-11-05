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


def crouch():
    # Down on one knee, rifle-ready: head, bent back, front thigh level, back knee on the ground, arms forward.
    shapes = circle(318, 104, 54)
    shapes += line(286, 186, 222, 312, TORSO)
    shapes += path([(222, 316), (338, 322), (330, 446)], LIMB)
    shapes += path([(214, 322), (196, 446), (96, 448)], LIMB)
    shapes += path([(286, 198), (350, 252), (428, 222)], 48)
    shapes += box(330, 446 - 26, 396, 470, 12)
    return icon(shapes)


def jump():
    # Up in the air: arms thrown up, both knees tucked, the ground left below.
    shapes = circle(256, 112, 54)
    shapes += line(256, 196, 256, 300, TORSO)
    shapes += path([(232, 198), (178, 142), (152, 66)], 46)
    shapes += path([(280, 198), (334, 142), (360, 66)], 46)
    shapes += path([(238, 304), (178, 352), (226, 418)], LIMB)
    shapes += path([(274, 304), (334, 352), (286, 418)], LIMB)
    shapes += box(150, 460, 362, 482, 10)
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
    shapes = poly((34, 214), (150, 204), (150, 262), (78, 292), (34, 292))      # stock
    shapes += box(146, 200, 306, 254, 6)                                       # receiver
    shapes += box(300, 210, 404, 246, 6)                                       # handguard
    shapes += box(400, 220, 478, 236)                                          # barrel
    shapes += box(384, 186, 396, 212)                                          # front sight
    shapes += box(160, 188, 296, 202) + box(170, 176, 196, 192)                # rail and rear sight
    shapes += poly((188, 250), (226, 250), (214, 330), (176, 330))             # grip
    shapes += poly((242, 250), (288, 250), (312, 340), (266, 350))             # magazine
    return icon(shapes)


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


# Codepoints follow this order from U+F300; append new icons at the end so existing codepoints never move.
ICONS = [
    ("fire", fire), ("scope", scope), ("crouch", crouch), ("jump", jump), ("reload", reload), ("medkit", medkit),
    ("pick_up", pick_up), ("swap", swap), ("health", health), ("armor", armor), ("sprint", sprint),
    ("rifle", rifle), ("pistol", pistol), ("smg", smg), ("headshot", headshot), ("kill", kill),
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
