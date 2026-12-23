"""Puts zoomed crops of pictures side by side, so a review can compare detail instead of thumbnails.

python Tools/ZoomCompare.py <out.jpg> <picture>[@x,y,w,h] [<picture>[@x,y,w,h] ...]
x, y, w, h are fractions of the picture (0-1), e.g. frame.jpg@0.2,0.5,0.3,0.3. Without them the whole picture is used.
Every crop is scaled to the same height, in the order given. Only the output file is written.
"""
import sys
from PIL import Image

HEIGHT = 900


def crop(argument):
    path, _, box = argument.rpartition('@') if '@' in argument else (argument, '', '')
    picture = Image.open(path).convert('RGB')
    if box:
        x, y, w, h = (float(v) for v in box.split(','))
        picture = picture.crop((int(x * picture.width), int(y * picture.height),
                                int((x + w) * picture.width), int((y + h) * picture.height)))
    return picture.resize((max(1, picture.width * HEIGHT // picture.height), HEIGHT), Image.LANCZOS)


crops = [crop(a) for a in sys.argv[2:]]
sheet = Image.new('RGB', (sum(c.width for c in crops) + 12 * (len(crops) - 1), HEIGHT), (255, 0, 255))
x = 0
for c in crops:
    sheet.paste(c, (x, 0))
    x += c.width + 12
sheet.save(sys.argv[1], quality=92)
print(sys.argv[1], sheet.size)
