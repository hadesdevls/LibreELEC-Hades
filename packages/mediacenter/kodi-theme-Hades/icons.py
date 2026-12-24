"""icons.py <folder>: draws the line icons of the skin, white on nothing, 120 x 120 with a stroke of 6.

The same hand as the ones in the folder already: round ends, round corners, the marks of the player filled.
"""
import math
import pathlib
import sys

from PIL import Image, ImageDraw, ImageFont

SIDE, UP, STROKE = 120, 8, 6
out = pathlib.Path(sys.argv[1])


class Icon:
    def __init__(self):
        self.image = Image.new("L", (SIDE * UP, SIDE * UP), 0)
        self.draw = ImageDraw.Draw(self.image)

    def dot(self, x, y, radius=STROKE / 2, fill=255):
        self.draw.ellipse([(x - radius) * UP, (y - radius) * UP, (x + radius) * UP, (y + radius) * UP], fill=fill)
        return self

    def line(self, *points, closed=False, width=STROKE, fill=255):
        path = list(points) + ([points[0]] if closed else [])
        for (x1, y1), (x2, y2) in zip(path, path[1:]):
            self.draw.line([x1 * UP, y1 * UP, x2 * UP, y2 * UP], fill=fill, width=round(width * UP))
        for x, y in path:
            self.dot(x, y, width / 2, fill)
        return self

    def solid(self, *points, round_by=4):
        self.draw.polygon([(x * UP, y * UP) for x, y in points], fill=255)
        return self.line(*points, closed=True, width=round_by * 2)

    def arc(self, x, y, rx, start, end, ry=None, width=STROKE):
        """clockwise from `start` to `end` degrees; 0 is at three o'clock"""
        ry = ry or rx
        steps = max(8, round(abs(end - start) / 2))
        points = [(x + rx * math.cos(math.radians(start + (end - start) * i / steps)),
                   y + ry * math.sin(math.radians(start + (end - start) * i / steps))) for i in range(steps + 1)]
        return self.line(*points, width=width)

    def ring(self, x, y, radius):
        return self.arc(x, y, radius, 0, 360)

    def box(self, x1, y1, x2, y2, r):
        self.line((x1 + r, y1), (x2 - r, y1)).line((x1 + r, y2), (x2 - r, y2))
        self.line((x1, y1 + r), (x1, y2 - r)).line((x2, y1 + r), (x2, y2 - r))
        for x, y, start in ((x1 + r, y1 + r, 180), (x2 - r, y1 + r, 270), (x2 - r, y2 - r, 0), (x1 + r, y2 - r, 90)):
            self.arc(x, y, r, start, start + 90)
        return self

    def block(self, x1, y1, x2, y2, r=4):
        self.draw.rounded_rectangle([v * UP for v in (x1, y1, x2, y2)], r * UP, fill=255)
        return self

    def slash(self):
        self.line((16, 16), (104, 104), width=STROKE * 3.4, fill=0)
        return self.line((16, 16), (104, 104))

    def save(self, name):
        alpha = self.image.resize((SIDE, SIDE), Image.LANCZOS)
        white = Image.new("L", (SIDE, SIDE), 255)
        Image.merge("RGBA", (white, white, white, alpha)).save(out / f"{name}.png", optimize=True)


def speaker():
    return Icon().line((14, 46), (34, 46), (58, 24), (58, 96), (34, 74), (14, 74), closed=True)


def word(text):
    """letters of the skin, for the key that changes what the keyboard writes"""
    font = ImageFont.truetype(pathlib.Path(__file__).resolve().parents[1] / "kodi/brand/src/Jost-VariableFont_wght.ttf", 66 * UP)
    font.set_variation_by_axes([500])
    icon = Icon()
    icon.draw.text((SIDE / 2 * UP, 80 * UP), text, font=font, fill=255, anchor="ms")
    return icon


def loop():
    icon = Icon().line((18, 58), (18, 48)).arc(32, 48, 14, 180, 270, 16).line((32, 32), (100, 32))
    icon.line((86, 18), (101, 32), (86, 46))
    icon.line((102, 62), (102, 72)).arc(88, 72, 14, 0, 90, 16).line((88, 88), (20, 88))
    return icon.line((34, 74), (19, 88), (34, 102))


def screen():
    return Icon().box(10, 18, 110, 88, 10).line((44, 104), (76, 104))


# what can be done with a title
film = Icon().box(12, 18, 108, 102, 8).line((34, 18), (34, 102)).line((86, 18), (86, 102))
for side in (12, 86):
    for y in (39, 60, 81):
        film.line((side, y), (side + 22, y))
film.save("film")
Icon().box(36, 12, 106, 82, 10).line((14, 42), (14, 94)).arc(24, 94, 10, 180, 90).line((24, 104), (76, 104)).save("versions")
Icon().box(12, 12, 108, 108, 14).line((60, 38), (60, 82)).line((38, 60), (82, 60)).save("extras")
Icon().arc(58, 60, 44, 20, 315).line((89, 29), (110, 49)).line((110, 21), (110, 49), (82, 49)).save("update")
Icon().arc(62, 60, 44, 160, -135).line((31, 29), (10, 49)).line((10, 21), (10, 49), (38, 49)).save("restart")
Icon().ring(60, 38, 22).arc(60, 106, 44, 180, 360, 34).line((16, 106), (104, 106)).save("person")
Icon().line((60, 14), (60, 78)).line((34, 53), (60, 79), (86, 53)).line((14, 84), (14, 106), (106, 106), (106, 84)).save("install")
Icon().line((16, 30), (104, 30)).line((44, 30), (44, 14), (76, 14), (76, 30)).line((26, 30), (33, 106), (87, 106), (94, 30)) \
    .line((50, 50), (52, 86)).line((70, 50), (68, 86)).save("remove")
Icon().line((60, 20), (60, 100)).line((20, 60), (100, 60)).save("add")
Icon().line((68, 12), (26, 68), (58, 68), (52, 108), (94, 52), (62, 52), closed=True).save("bolt")
Icon().line((60, 22), (102, 72), (18, 72), closed=True).line((18, 98), (102, 98)).save("eject")
Icon().box(10, 18, 110, 102, 10).line((30, 44), (48, 60), (30, 76)).line((58, 78), (86, 78)).save("terminal")
Icon().arc(60, 52, 32, 180, 360, 38).line((28, 52), (28, 74), (16, 90), (104, 90), (92, 74), (92, 52)).arc(60, 94, 12, 20, 160).save("bell")
Icon().box(12, 22, 108, 106, 10).line((12, 48), (108, 48)).line((36, 12), (36, 32)).line((84, 12), (84, 32)).save("calendar")
Icon().ring(60, 66, 42).line((60, 66), (60, 42)).line((60, 66), (76, 76)).line((46, 11), (74, 11)).line((60, 11), (60, 24)).save("timer")
Icon().ring(60, 60, 46).dot(60, 60, 20).save("record")
Icon().box(10, 18, 110, 102, 10).line((10, 44), (110, 44)).line((40, 44), (40, 102)).line((40, 73), (110, 73)).line((76, 44), (76, 73)).save("guide")
Icon().box(26, 54, 94, 106, 10).arc(60, 40, 24, 180, 360, 28).line((36, 40), (36, 54)).line((84, 40), (84, 54)).dot(60, 80, 7).save("lock")
Icon().line((14, 28), (106, 28)).line((14, 60), (106, 60)).line((14, 92), (106, 92)).dot(40, 28, 13).dot(78, 60, 13).dot(48, 92, 13).save("tune")

# the player
Icon().block(30, 18, 50, 102, 5).block(70, 18, 90, 102, 5).save("pause")
Icon().block(22, 22, 98, 98, 10).save("stop")
Icon().solid((22, 24), (22, 96), (76, 60)).block(88, 20, 100, 100, 4).save("next")
Icon().solid((98, 24), (98, 96), (44, 60)).block(20, 20, 32, 100, 4).save("previous")
Icon().solid((14, 30), (14, 90), (54, 60)).solid((64, 30), (64, 90), (104, 60)).save("forward")
Icon().solid((106, 30), (106, 90), (66, 60)).solid((56, 30), (56, 90), (16, 60)).save("rewind")
Icon().line((30, 14), (90, 14), (90, 106), (60, 84), (30, 106), closed=True).save("bookmark")
Icon().box(8, 22, 112, 98, 12).line((28, 60), (52, 60)).line((66, 60), (92, 60)).line((28, 78), (70, 78)).line((84, 78), (92, 78)).save("subtitles")
speaker().arc(58, 60, 24, -45, 45).arc(58, 60, 44, -45, 45).save("volume")
speaker().line((78, 46), (106, 74)).line((106, 46), (78, 74)).save("mute")
Icon().line((14, 26), (106, 26)).line((14, 54), (106, 54)).line((14, 82), (58, 82)).solid((78, 72), (78, 104), (104, 88), round_by=3).save("playlist")
loop().save("repeat")
loop().line((52, 54), (60, 48), (60, 74)).save("repeat-one")
loop().slash().save("repeat-off")


def mixed():
    icon = Icon().line((12, 34), (34, 34), (76, 86), (104, 86)).line((12, 86), (34, 86), (48, 69)).line((62, 51), (76, 34), (104, 34))
    return icon.line((90, 20), (105, 34), (90, 48)).line((90, 72), (105, 86), (90, 100))


mixed().save("shuffle")
mixed().slash().save("shuffle-off")
Icon().box(8, 38, 54, 84, 12).box(66, 38, 112, 84, 12).line((54, 54), (66, 54)).save("stereo")
bars = Icon()
for x, half in ((14, 10), (32, 26), (50, 42), (68, 20), (86, 34), (104, 12)):
    bars.line((x, 60 - half), (x, 60 + half))
bars.save("scopes")
screen().line((34, 53), (84, 53)).line((68, 37), (84, 53), (68, 69)).save("output")
screen().line((40, 40), (80, 40)).line((60, 40), (60, 68)).save("teletext")
Icon().ring(60, 60, 46).dot(60, 60, 6).line((60, 60), (84, 36)).arc(60, 60, 28, 150, 270).save("meter")

# the keyboard
SHIFT = (60, 14), (104, 60), (80, 60), (80, 92), (40, 92), (40, 60), (16, 60)
Icon().line(*((x, y + 7) for x, y in SHIFT), closed=True).save("key-shift")
Icon().line(*((x, y - 4) for x, y in SHIFT), closed=True).line((40, 108), (80, 108)).save("key-caps")
Icon().line((42, 26), (110, 26), (110, 94), (42, 94), (10, 60), closed=True).line((56, 46), (84, 74)).line((84, 46), (56, 74)) \
    .save("key-delete")
Icon().line((12, 50), (12, 74), (108, 74), (108, 50)).save("key-space")
word("áéö").save("key-accents")
word("abc").save("key-letters")

# in place of a picture that is not there, in the cards that fit it whole: with its margin, and in the grey of the rest
for name in ("livetv", "radio", "record", "timer", "search"):
    drawing = Image.open(out / f"{name}.png").getchannel("A")
    alpha = Image.new("L", (200, 200), 0)
    alpha.paste(drawing, (40, 40))
    Image.merge("RGBA", [Image.new("L", (200, 200), level) for level in (198, 201, 208)] + [alpha]).save(out / f"card-{name}.png", optimize=True)
