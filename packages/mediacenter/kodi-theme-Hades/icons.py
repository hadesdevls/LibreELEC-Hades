"""icons.py <folder>: draws the line icons of the skin, white on nothing, 120 x 120 with a stroke of 6, and again in
<folder>/large, 320 x 320, for where a display of 4K shows them larger than they are (LARGE_ICONS in HadesStyle.h of Kodi).

The marks (mark-*.png), which are 18 to 28 pixels wide on the screen, have a heavier stroke and 64 x 64 pixels.

The same hand as the ones in the folder already: round ends, round corners, the marks of the player filled.
"""
import math
import pathlib
import sys

from PIL import Image, ImageDraw, ImageFont

SIDE, UP, STROKE = 120, 8, 6
JOST = pathlib.Path(__file__).resolve().parents[1] / "kodi/brand/src/Jost-VariableFont_wght.ttf"
out = pathlib.Path(sys.argv[1])
LARGE = 320
(out / "large").mkdir(exist_ok=True)


class Icon:
    def __init__(self, stroke=STROKE):
        self.stroke = stroke
        self.image = Image.new("L", (SIDE * UP, SIDE * UP), 0)
        self.draw = ImageDraw.Draw(self.image)
        self.tone = None

    def dot(self, x, y, radius, fill=255):
        self.draw.ellipse([(x - radius) * UP, (y - radius) * UP, (x + radius) * UP, (y + radius) * UP], fill=fill)
        return self

    def line(self, *points, closed=False, width=None, fill=255):
        width = width or self.stroke
        path = list(points) + ([points[0]] if closed else [])
        for (x1, y1), (x2, y2) in zip(path, path[1:]):
            self.draw.line([x1 * UP, y1 * UP, x2 * UP, y2 * UP], fill=fill, width=round(width * UP))
        for x, y in path:
            self.dot(x, y, width / 2, fill)
        return self

    def solid(self, *points, round_by=4):
        self.draw.polygon([(x * UP, y * UP) for x, y in points], fill=255)
        return self.line(*points, closed=True, width=round_by * 2)

    def arc(self, x, y, rx, start, end, ry=None, width=None, fill=255):
        """clockwise from `start` to `end` degrees; 0 is at three o'clock"""
        ry = ry or rx
        steps = max(8, round(abs(end - start) / 2))
        points = [(x + rx * math.cos(math.radians(start + (end - start) * i / steps)),
                   y + ry * math.sin(math.radians(start + (end - start) * i / steps))) for i in range(steps + 1)]
        return self.line(*points, width=width, fill=fill)

    def ring(self, x, y, radius):
        return self.arc(x, y, radius, 0, 360)

    def box(self, x1, y1, x2, y2, r):
        self.line((x1 + r, y1), (x2 - r, y1)).line((x1 + r, y2), (x2 - r, y2))
        self.line((x1, y1 + r), (x1, y2 - r)).line((x2, y1 + r), (x2, y2 - r))
        for x, y, start in ((x1 + r, y1 + r, 180), (x2 - r, y1 + r, 270), (x2 - r, y2 - r, 0), (x1 + r, y2 - r, 90)):
            self.arc(x, y, r, start, start + 90)
        return self

    def block(self, x1, y1, x2, y2, r=4, fill=255):
        self.draw.rounded_rectangle([v * UP for v in (x1, y1, x2, y2)], r * UP, fill=fill)
        return self

    def slash(self):
        self.line((16, 16), (104, 104), width=self.stroke * 3.4, fill=0)
        return self.line((16, 16), (104, 104))

    def coloured(self, x, y, radius, tone):
        """a dot in a colour of its own, the only thing on a mark that is not white"""
        self.tone = (x, y, radius + 2), tone
        return self.dot(x, y, radius)

    def badge(self, sign, tone):
        """a small disc on the corner of a mark, with a cross or an exclamation mark cut out of it"""
        self.dot(88, 88, 40, 0).coloured(88, 88, 29, tone)
        if sign == "x":
            return self.line((78, 78), (98, 98), width=9, fill=0).line((98, 78), (78, 98), width=9, fill=0)
        return self.line((88, 72), (88, 89), width=10, fill=0).dot(88, 104, 5.5, 0)

    def held(self):
        """a small padlock on the corner: what stays at its version"""
        self.block(62, 54, 120, 120, 12, 0)
        return self.block(72, 86, 112, 114, 6).arc(92, 82, 12, 180, 360, 14, width=7)

    def save(self, name, side=SIDE):
        self.save_part(name, (0, 0, SIDE, SIDE), (side, side))
        if side == SIDE:
            self.save_part(f"large/{name}", (0, 0, SIDE, SIDE), (LARGE, LARGE))

    def save_part(self, name, part, size):
        """a part of the drawing, for the controls that are not square"""
        alpha = self.image.resize(size, Image.LANCZOS, [v * UP for v in part])
        side = size[0]
        colour = Image.new("RGB", size, (255, 255, 255))
        if self.tone:
            (x, y, radius), tone = self.tone
            box = [v * side / SIDE for v in (x - radius, y - radius, x + radius, y + radius)]
            ImageDraw.Draw(colour).ellipse(box, fill=tone)
        Image.merge("RGBA", (*colour.split(), alpha)).save(out / f"{name}.png", optimize=True)


def speaker():
    return Icon().line((14, 46), (34, 46), (58, 24), (58, 96), (34, 74), (14, 74), closed=True)


def word(text):
    """letters of the skin, for the key that changes what the keyboard writes"""
    font = ImageFont.truetype(JOST, 66 * UP)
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


def versions(stroke=STROKE):
    icon = Icon(stroke).box(36, 12, 106, 82, 10).line((14, 42), (14, 94)).arc(24, 94, 10, 180, 90)
    return icon.line((24, 104), (76, 104))


def extras(stroke=STROKE):
    return Icon(stroke).box(12, 12, 108, 108, 14).line((60, 38), (60, 82)).line((38, 60), (82, 60))


def restart(stroke=STROKE):
    return Icon(stroke).arc(62, 60, 44, 160, -135).line((31, 29), (10, 49)).line((10, 21), (10, 49), (38, 49))


def bell(stroke=STROKE):
    icon = Icon(stroke).arc(60, 52, 32, 180, 360, 38)
    return icon.line((28, 52), (28, 74), (16, 90), (104, 90), (92, 74), (92, 52)).arc(60, 94, 12, 20, 160)


def record(stroke=STROKE):
    return Icon(stroke).ring(60, 60, 46).dot(60, 60, 20)


def watched(stroke=STROKE):
    return Icon(stroke).ring(60, 60, 46).line((39, 62), (54, 77), (82, 46))


def begun(stroke=STROKE):
    """how far one got, on the edge of the eclipse"""
    return Icon(stroke).arc(60, 60, 46, 150, 270, fill=96).arc(60, 60, 46, -90, 150).dot(20.2, 83, stroke * 1.5)


def resume(stroke=STROKE):
    return begun(stroke).solid((50, 43), (50, 77), (78, 60), round_by=3)


def again(stroke=STROKE):
    return begun(stroke).line((41, 62), (55, 76), (80, 48))


def clock(stroke=STROKE, x=60, y=60, radius=48):
    return Icon(stroke).ring(x, y, radius).line((x, y), (x, y - radius * 0.55)).line((x, y), (x + radius * 0.42, y + radius * 0.24))


def clocks(stroke=STROKE):
    """a timer that comes back: a second one behind it"""
    icon = Icon(stroke).ring(74, 46, 40).dot(48, 72, 40 + stroke * 1.9, 0).ring(48, 72, 40)
    return icon.line((48, 72), (48, 50)).line((48, 72), (64, 81))


def shield(held=False):
    check = ((35, 51), (47, 63), (69, 39)) if held else ((41, 59), (55, 73), (80, 46))
    return Icon().line((60, 12), (102, 27), (102, 58), (94, 80), (80, 96), (60, 108), (40, 96), (26, 80), (18, 58), (18, 27), closed=True) \
        .line(*check)


def cloud(held=False):
    return Icon().line((34, 94), (88, 94)).arc(34, 72, 22, 90, 262).arc(58, 56, 32, 195, 350).arc(88, 74, 20, -90, 90)


def file(held=False):
    icon = Icon().line((70, 12), (30, 12)).arc(30, 22, 10, 270, 180).line((20, 22), (20, 98)).arc(30, 98, 10, 180, 90)
    icon.line((30, 108), (90, 108)).arc(90, 98, 10, 90, 0).line((100, 98), (100, 42), (70, 12), (70, 42), (100, 42))
    x, y = (42, 83) if held else (60, 91)
    return icon.line((x, y - 35), (x, y - 1)).line((x - 12, y - 12), (x, y), (x + 12, y - 12))


# what can be done with a title
film = Icon().box(12, 18, 108, 102, 8).line((34, 18), (34, 102)).line((86, 18), (86, 102))
for side in (12, 86):
    for y in (39, 60, 81):
        film.line((side, y), (side + 22, y))
film.save("film")
versions().save("versions")
extras().save("extras")
Icon().arc(58, 60, 44, 20, 315).line((89, 29), (110, 49)).line((110, 21), (110, 49), (82, 49)).save("update")
restart().save("restart")
Icon().ring(60, 38, 22).arc(60, 106, 44, 180, 360, 34).line((16, 106), (104, 106)).save("person")
Icon().line((60, 14), (60, 78)).line((34, 53), (60, 79), (86, 53)).line((14, 84), (14, 106), (106, 106), (106, 84)).save("install")
Icon().line((16, 30), (104, 30)).line((44, 30), (44, 14), (76, 14), (76, 30)).line((26, 30), (33, 106), (87, 106), (94, 30)) \
    .line((50, 50), (52, 86)).line((70, 50), (68, 86)).save("remove")
Icon().line((60, 20), (60, 100)).line((20, 60), (100, 60)).save("add")
Icon().line((68, 12), (26, 68), (58, 68), (52, 108), (94, 52), (62, 52), closed=True).save("bolt")
Icon().line((60, 22), (102, 72), (18, 72), closed=True).line((18, 98), (102, 98)).save("eject")
Icon().box(10, 18, 110, 102, 10).line((30, 44), (48, 60), (30, 76)).line((58, 78), (86, 78)).save("terminal")
bell().save("bell")
Icon().box(12, 22, 108, 106, 10).line((12, 48), (108, 48)).line((36, 12), (36, 32)).line((84, 12), (84, 32)).save("calendar")
Icon().ring(60, 66, 42).line((60, 66), (60, 42)).line((60, 66), (76, 76)).line((46, 11), (74, 11)).line((60, 11), (60, 24)).save("timer")
record().save("record")
Icon().box(10, 18, 110, 102, 10).line((10, 44), (110, 44)).line((40, 44), (40, 102)).line((40, 73), (110, 73)).line((76, 44), (76, 73)).save("guide")
Icon().box(26, 54, 94, 106, 10).arc(60, 40, 24, 180, 360, 28).line((36, 40), (36, 54)).line((84, 40), (84, 54)).dot(60, 80, 7).save("lock")
Icon().line((14, 28), (106, 28)).line((14, 60), (106, 60)).line((14, 92), (106, 92)).dot(40, 28, 13).dot(78, 60, 13).dot(48, 92, 13).save("tune")

# what a folder holds: the kinds of the library and of the add-ons, and the drives
Icon().line((14, 56), (14, 14), (56, 14), (106, 64), (64, 106), closed=True).dot(37, 37, 7).save("tag")
Icon().ring(60, 60, 46).line((14, 60), (106, 60)).arc(98, 60, 60, 130, 230).arc(22, 60, 60, -50, 50).save("globe")
Icon().box(26, 12, 94, 108, 8).line((52, 108), (52, 88), (68, 88), (68, 108)).dot(46, 34, 5).dot(74, 34, 5).dot(46, 60, 5).dot(74, 60, 5).save("studio")
Icon().box(12, 34, 108, 86, 10).line((28, 60), (64, 60)).dot(90, 60, 6).save("drive")
Icon().line((60, 100), (60, 20)).line((48, 34), (60, 18), (72, 34)).line((60, 84), (34, 66), (34, 52)).line((60, 72), (86, 56), (86, 44)) \
    .dot(60, 102, 9).dot(34, 48, 7).block(79, 32, 93, 46, 2).save("usb")
Icon().ring(60, 60, 46).dot(38, 50, 6).dot(60, 36, 6).dot(82, 50, 6).ring(70, 80, 9).save("palette")
Icon().arc(60, 60, 46, 9.2, 267.5).arc(78, 44, 36, 40.4, 236.3).save("moon")
Icon().box(38, 8, 82, 112, 14).ring(60, 36, 10).line((52, 66), (68, 66)).line((52, 84), (68, 84)).save("remote")
Icon().box(32, 8, 88, 112, 14).line((53, 95), (67, 95)).save("phone")
Icon().arc(62, 60, 44, 160, -135).line((31, 29), (10, 49)).line((10, 21), (10, 49), (38, 49)).line((62, 60), (62, 36)).line((62, 60), (79, 70)).save("history")
Icon().line((22, 104), (22, 66)).line((60, 104), (60, 16)).line((98, 104), (98, 42)).save("ranking")
Icon().line((70, 12), (30, 12)).arc(30, 22, 10, 270, 180).line((20, 22), (20, 98)).arc(30, 98, 10, 180, 90).line((30, 108), (90, 108)) \
    .arc(90, 98, 10, 90, 0).line((100, 98), (100, 42), (70, 12), (70, 42), (100, 42)).save("file")
word("Aa").save("letters")

# the disc of a notification: what it is about, cut out of it
Icon().dot(60, 60, 50).line((60, 56), (60, 88), width=11, fill=0).dot(60, 34, 7, 0).save("notice-info")
Icon().dot(60, 60, 50).line((60, 30), (60, 66), width=11, fill=0).dot(60, 87, 7, 0).save("notice-warning")
Icon().dot(60, 60, 50).line((43, 43), (77, 77), width=11, fill=0).line((77, 43), (43, 77), width=11, fill=0).save("notice-error")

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
Icon().box(30, 8, 90, 112, 12).ring(60, 74, 18).dot(60, 34, 7).save("sound")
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
screen().line((40, 54), (54, 68), (82, 39)).save("checkup")
screen().line((40, 40), (80, 40)).line((60, 40), (60, 68)).save("teletext")
screen().block(62, 46, 94, 66, 5).save("commentary")
Icon().line((12, 60), (60, 16), (108, 60)).line((26, 50), (26, 102), (94, 102), (94, 50)).line(
    (48, 102), (48, 72), (72, 72), (72, 102)).save("discmenu")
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

# what is known of a title, in the lists
watched().save("watched")
resume().save("resume")
again().save("watched-resume")
Icon().dot(60, 60, 9).save("unwatched")
Icon().arc(60, 77, 51, 199, 341).arc(60, 43, 51, 19, 161).dot(60, 60, 13).save("seen")

# an add-on, in the lists: how it is, and where it comes from (a padlock: it stays at its version)
Icon().ring(60, 60, 46).line((28, 28), (92, 92)).save("off")
Icon().line((8, 62), (34, 88), (78, 38)).line((102, 34), (102, 66)).dot(102, 88, 5).save("addon-old")
Icon().line((60, 16), (110, 102), (10, 102), closed=True).line((60, 48), (60, 72)).dot(60, 87, 4.5).save("addon-broken")
Icon().line((14, 40), (14, 14), (40, 14)).line((80, 14), (106, 14), (106, 40)).line((106, 80), (106, 106), (80, 106)) \
    .line((40, 106), (14, 106), (14, 80)).line((40, 60), (80, 60)).save("addon-orphan")
for name, drawn in (("official", shield), ("repository", cloud), ("file", file)):
    drawn().save(f"addon-{name}")
    drawn(held=True).held().save(f"addon-{name}-held")

# the marks: over a picture, and in the guide
MARK, SMALL, RED, AMBER = 10, 64, (206, 68, 33), (242, 162, 60)
for name, icon in {
    "watched": watched(MARK),
    "resume": resume(MARK),
    "watched-resume": again(MARK),
    "playing": Icon(16).line((26, 52), (26, 92)).line((60, 26), (60, 92)).line((94, 66), (94, 92)),
    "seen": Icon(MARK).arc(60, 77, 51, 199, 341).arc(60, 43, 51, 19, 161).dot(60, 60, 15),
    "versions": versions(MARK),
    "extras": extras(MARK),
    "set": Icon(MARK).box(14, 14, 40, 106, 6).box(48, 14, 74, 106, 6).line((86, 20), (104, 100)),
    "bell": bell(MARK),
    "record": Icon(MARK).ring(60, 60, 48).coloured(60, 60, 25, RED),
    "recorded": Icon(MARK).box(10, 20, 110, 100, 14).solid((49, 44), (49, 76), (76, 60), round_by=4),
    "archive": restart(MARK).solid((55, 46), (55, 74), (78, 60), round_by=3),
    "new": Icon(MARK).dot(60, 60, 33),
    "timer": clock(MARK),
    "timer-off": clock(MARK).slash(),
    "timer-error": clock(MARK).badge("x", RED),
    "timer-conflict": clock(MARK).badge("!", AMBER),
    "timers": clocks(MARK),
    "timers-off": clocks(MARK).slash(),
    "timers-error": clocks(MARK).badge("x", RED),
    "timers-conflict": clocks(MARK).badge("!", AMBER),
}.items():
    icon.save(f"mark-{name}", SMALL)
    if name == "record":  # (that of the live controls is as large as a button)
        icon.save("large/mark-record", 2 * SMALL)

# how loud
speaker().save("volume-low")
speaker().arc(58, 60, 24, -45, 45).save("volume-middle")

# the weather
Icon().line((41, 41), (60, 12), (79, 41)).arc(60, 68, 36, -45, 225).arc(60, 68, 19, 15, 80).save("humidity")
Icon().line((34, 74), (88, 74)).arc(34, 54, 20, 90, 262).arc(58, 40, 28, 195, 350).arc(88, 56, 18, -90, 90) \
    .line((40, 90), (34, 106)).line((64, 90), (58, 106)).line((88, 90), (82, 106)).save("rain")
Icon().line((10, 42), (52, 42)).arc(52, 29, 13, 90, -140).line((10, 60), (92, 60)).arc(92, 43, 17, 90, -140) \
    .line((28, 78), (68, 78)).arc(68, 92, 14, -90, 140).save("wind")
for name, tip in (("sunrise", (60, 89)), ("sunset", (60, 111))):
    x, y = tip
    way = 1 if y < 100 else -1
    Icon().line((10, 74), (110, 74)).arc(60, 74, 24, 180, 360).line((60, 20), (60, 34)).line((22, 36), (32, 46)).line((98, 36), (88, 46)) \
        .line((60, 89), (60, 111)).line((x - 11, y + 11 * way), tip, (x + 11, y + 11 * way)).save(name)

# the arrows and the handles of the controls
Icon(8).line((26, 47), (60, 73), (94, 47)).save_part("down", (12, 36, 108, 84), (96, 48))
Icon(8).line((42, 70), (60, 50), (78, 70)).save_part("spin-up", (32, 0, 88, 120), (56, 120))
Icon(8).line((42, 50), (60, 70), (78, 50)).save_part("spin-down", (32, 0, 88, 120), (56, 120))
Icon().block(15, 30, 105, 90, 30).line((46, 48), (34, 60), (46, 72), fill=0).line((74, 48), (86, 60), (74, 72), fill=0) \
    .save_part("seek", (15, 30, 105, 90), (54, 36))
# (that of a film goes under the dot of its progress, that is a window of its own: the arrows are at its sides)
Icon(5).block(6.5, 36, 113.5, 84, 24).line((32, 50.5), (22.5, 60), (32, 69.5), fill=0).line((88, 50.5), (97.5, 60), (88, 69.5), fill=0) \
    .save_part("seek-film", (6.5, 36, 113.5, 84), (80, 36))
Icon().block(24, 42, 96, 71, 9).save_part("colour", (0, 30, 120, 91), (150, 76))

# the calibration of the screen: the outside of a corner is the edge of the picture
Icon().block(0, 0, 84, 12, 6).block(0, 0, 12, 84, 6).block(0, 0, 10, 10, 0).save("corner", 256)
Icon(3).box(6, 6, 114, 114, 8).ring(60, 60, 42).line((60, 6), (60, 18)).line((60, 102), (60, 114)).line((6, 60), (18, 60)) \
    .line((102, 60), (114, 60)).line((60, 54), (60, 66)).line((54, 60), (66, 60)).save("proportion", 1000)
Icon().block(0, 58.4, 120, 61.6, 1.6).save_part("line", (0, 45.8, 120, 74.2), (760, 180))

# how far a wait has got: a light that goes round the edge of the eclipse
Icon().ring(60, 60, 50).save("ring-all", 200)
for part in range(101):
    done = Icon()
    if part:
        done.arc(60, 60, 50, -90, -90 + 3.6 * part)
        done.dot(60 + 50 * math.sin(math.radians(3.6 * part)), 60 - 50 * math.cos(math.radians(3.6 * part)), 9)
    done.save(f"ring-{part}", 200)

# out of five
for stars in range(6):
    row = Image.new("L", (188 * 4, 32 * 4), 0)
    for i in range(5):
        spikes = [(16 + 39 * i + reach * math.sin(math.radians(36 * k)), 17.2 - reach * math.cos(math.radians(36 * k)))
                  for k, reach in enumerate((14, 6.4) * 5)]
        tone, pen = 255 if i < stars else 64, ImageDraw.Draw(row)
        pen.polygon([(4 * x, 4 * y) for x, y in spikes], fill=tone)
        pen.line([(4 * x, 4 * y) for x, y in spikes + spikes[:2]], fill=tone, width=6, joint="curve")
    row = row.resize((188, 32), Image.LANCZOS)
    Image.merge("RGBA", [Image.new("L", row.size, 255)] * 3 + [row]).save(out / f"stars-{stars}.png", optimize=True)

# what a subtitle is: for those who do not hear well, and made for this very file
for name, text, width in (("cc", "CC", 44), ("sync", "SYNC", 68)):
    font = ImageFont.truetype(JOST, 17 * UP)
    font.set_variation_by_axes([600])
    plate = Image.new("L", (width * UP, 28 * UP), 0)
    pen = ImageDraw.Draw(plate)
    pen.rounded_rectangle([0, 0, width * UP - 1, 28 * UP - 1], 9 * UP, fill=255)
    pen.text((width / 2 * UP, 20 * UP), text, font=font, fill=0, anchor="ms")
    plate = plate.resize((width * 2, 56), Image.LANCZOS)
    Image.merge("RGBA", [Image.new("L", plate.size, 255)] * 3 + [plate]).save(out / f"subtitles-{name}.png", optimize=True)

# an episode whose picture would tell too much
hidden = Image.new("RGB", (640, 360), (29, 31, 37))
eye = Icon().arc(60, 77, 51, 199, 341).arc(60, 43, 51, 19, 161).dot(60, 60, 15).slash().image
hidden.paste((112, 116, 127), (245, 105), eye.resize((150, 150), Image.LANCZOS))
hidden.save(out.parent / "OverlaySpoiler.png", optimize=True)
hidden = Image.new("RGB", (1920, 1080), (29, 31, 37))
hidden.paste((112, 116, 127), (735, 315), eye.resize((450, 450), Image.LANCZOS))
hidden.save(out / "large" / "OverlaySpoiler.png", optimize=True)

# in place of a picture that is not there, in the cards that fit it whole: with its margin, and in the grey of the rest
for name in ("livetv", "radio", "record", "timer", "search", "video"):
    drawing = Image.open(out / f"large/{name}.png").getchannel("A").resize((384, 384), Image.LANCZOS)
    alpha = Image.new("L", (640, 640), 0)
    alpha.paste(drawing, (128, 128))
    Image.merge("RGBA", [Image.new("L", (640, 640), level) for level in (198, 201, 208)] + [alpha]).save(out / f"card-{name}.png", optimize=True)
