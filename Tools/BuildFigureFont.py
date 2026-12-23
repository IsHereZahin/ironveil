"""Builds Content/UI/Fonts/IronveilFigures-*.ttf: the digits every counter in the game is set in.

They are Barlow Semi Condensed's, cut down to the characters a number needs. Every digit gets the widest digit's width,
with its shape centred in it, and there is no kerning: a counter that changes never shifts the words beside it. Barlow
is under the SIL Open Font License 1.1, which asks a changed font to carry another name; its licence is beside it as
IronveilFigures-OFL.txt.

Run from the project folder:  python -P Tools/BuildFigureFont.py [output folder]
Needs fontTools. Reads BarlowSemiCondensed-*.ttf from Content/UI/Fonts.
"""
import pathlib
import sys

from fontTools import subset
from fontTools.ttLib import TTFont

FONT_FOLDER = pathlib.Path(__file__).resolve().parent.parent / "Content" / "UI" / "Fonts"
OUTPUT_FOLDER = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else FONT_FOLDER
STYLES = ("Medium", "SemiBold", "Bold")
DIGITS = "0123456789"
KEPT_CHARACTERS = DIGITS + " /:%+-.,x×#"
FAMILY = "Ironveil Figures"


def keep_characters(font):
    """Leaves only the kept characters, and none of the tables that would move them about."""
    options = subset.Options()
    options.layout_features = []
    options.name_IDs = ["*"]
    options.notdef_outline = True
    subsetter = subset.Subsetter(options)
    subsetter.populate(text=KEPT_CHARACTERS)
    subsetter.subset(font)
    for table in ("GPOS", "GSUB", "GDEF", "kern", "DSIG"):
        if table in font:
            del font[table]


def give_digits_one_width(font):
    characters = font.getBestCmap()
    metrics = font["hmtx"]
    outlines = font["glyf"]
    digits = [characters[ord(digit)] for digit in DIGITS]
    width = max(metrics[digit][0] for digit in digits)
    for digit in digits:
        advance, left = metrics[digit]
        shift = (width - advance) // 2
        outline = outlines[digit]
        if shift:
            outline.getCoordinates(outlines)[0].translate((shift, 0))
            outline.recalcBounds(outlines)
        metrics[digit] = (width, left + shift)


def rename(font, style):
    names = {1: FAMILY, 16: FAMILY, 4: f"{FAMILY} {style}", 6: f"IronveilFigures-{style}",
             3: f"IronveilFigures-{style};derived from Barlow Semi Condensed"}
    for record in font["name"].names:
        if record.nameID in names:
            record.string = names[record.nameID]


def main():
    OUTPUT_FOLDER.mkdir(parents=True, exist_ok=True)
    for style in STYLES:
        font = TTFont(FONT_FOLDER / f"BarlowSemiCondensed-{style}.ttf")
        keep_characters(font)
        give_digits_one_width(font)
        rename(font, style)
        target = OUTPUT_FOLDER / f"IronveilFigures-{style}.ttf"
        font.save(target)
        print(target.name, len(font.getGlyphOrder()), "glyphs")


if __name__ == "__main__":
    main()
