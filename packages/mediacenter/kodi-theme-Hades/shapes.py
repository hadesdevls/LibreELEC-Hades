#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""shapes.py <overlay/media/hades>: draws the rounded shapes that every window of the skin is made of.

The build does not run it: the pictures are in the tree. White ones take their colour from the window.
r<radius>.png          a filled shape for buttons, rows and groups, border="<radius>"
large/                 those that a window shows larger than they are, for a display of 4K (LARGE_SHAPES in HadesStyle.h)
vinyl.png              the record in the place of the cover that a song does not have, and vinyl-label.png its middle
whole.png              a circle that fills its square
pad.png, round.png     the same with an empty margin of 20, for the buttons that Estuary draws one over the other
ring.png               the outline of the picture that has the focus, border="28"
ring25.png             the outline of a 50-pixel row, border="25"
badge.png              the outline of a badge, such as 4K, border="12"
sheet.png              a panel with its hairline, border="34"
sheet-inset.png        the same with an empty margin of 40, for a panel that Kodi places by its picture, border="74"
shadow.png             the shadow below a panel or a card, border="96", 60 wider on each side
mask-*.png             the round corners of a picture, as its diffuse texture
mask-continue.png      the same for a film in progress, whose left goes into its card
over.png               the ground above the rows, once they move under the menu
fade.png               the darkness at the foot of the controls of the player
cardfade.png           the darkness below the year and the name on a card: both are read on a white picture
corner-*.png           the shade under the format of a film in the corner of its card, one for each kind of mask
guide-veil.png         the darkness on the picture behind the guide: the left side and all below the words
plot-veil.png          extra shade under the wide plot as the backdrop veil fades
pause-veil.png         the shade under what is said of a paused video: the left half of the picture, and nothing of the other
pause-veil-above.png   the same, which ends above the subtitles
bar.png                a thin line with round ends, border="5"
rail.png               the line of a slider, as high as its knob, border="13,0,13,0"
knob.png               the knob of a slider, which is seen on a dark row and on the light plate of the focus
knob-held.png          the same while the arrows move it
stripe.png             a line that stands, with round ends, for the kind of a programme, border="3"
now.png, now-down.png  the moment on the guide, border="4,48,20,20" and "156,4,20,20"
switch-*.png           the switch of a setting, also as it looks on the light plate of the focus

Those that the look of the user puts in place of them (guilib/HadesStyle.h, PieceOf()):
*-round.png            the same with corners half as round again
*-straight.png         the same with corners that are hardly round
view-*.png             the views of a list, each one as it is on the screen (DialogHadesViews.xml); white, for Kodi to tint
look-*.png             the settings of the look: what each choice changes, the themes, and the rail of the hues
ground-*.png           the backgrounds, small. Kodi draws them itself (HadesGroundShader.h): these are for where it does not
*-white.png            what has a colour inside, in white and grey: Kodi gives it that of the theme"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

out = Path(sys.argv[1])
(out / "large").mkdir(exist_ok=True)


def edge(width, height, radius, inset=0.0):
    """How far inside a rounded rectangle the middle of each pixel is, in pixels (negative: outside)."""
    y, x = np.mgrid[0:height, 0:width] + 0.5
    dx = np.abs(x - width / 2) - (width / 2 - radius)
    dy = np.abs(y - height / 2) - (height / 2 - radius)
    far = np.hypot(np.maximum(dx, 0), np.maximum(dy, 0)) + np.minimum(np.maximum(dx, dy), 0)
    return radius - far - inset


def cover(distance):
    return np.clip(distance + 0.5, 0, 1)


def save(name, alpha, colour=(255, 255, 255)):
    pixels = np.empty(alpha.shape + (4,), np.uint8)
    pixels[..., :3] = colour
    pixels[..., 3] = np.round(np.clip(alpha, 0, 1) * 255)
    Image.fromarray(pixels).save(out / name, optimize=True)


for radius in (5, 14, 18, 22, 25, 28, 32, 37, 40, 46, 52, 60):
    side = radius * 2 + 8
    save(f"r{radius:02}.png", cover(edge(side, side, radius)))

side = 104
save("pad.png", np.pad(cover(edge(side - 40, side - 40, 30)), 20))
save("pad-straight.png", np.pad(cover(edge(side - 40, side - 40, 8)), 20))
y, x = np.mgrid[0:240, 0:240] + 0.5
save("round.png", cover(80 - np.hypot(x - 120, y - 120)))
save("whole.png", cover(120 - np.hypot(x - 120, y - 120)))
y, x = np.mgrid[0:600, 0:600] + 0.5
save("large/round.png", cover(200 - np.hypot(x - 300, y - 300)))
save("large/whole.png", cover(300 - np.hypot(x - 300, y - 300)))


def outline(side, radius, thickness):
    # Both contours follow the same arc. Moving its center too would thin the corners.
    distance = edge(side, side, radius)
    return cover(distance) - cover(distance - thickness)


save("ring.png", outline(72, 28, 4))
save("ring25.png", outline(58, 25, 4))
save("badge.png", outline(28, 10, 1.7))
for name, size, radius, thickness in (("ring-round", 96, 42, 4), ("ring-straight", 32, 11, 4), ("ring25-straight", 32, 11, 4),
                                      ("badge-round", 32, 13, 1.7), ("badge-straight", 28, 5, 1.7)):
    save(f"{name}.png", outline(size, radius, thickness))

for kind, radius in (("", 34), ("-round", 52), ("-straight", 8)):
    side = radius * 2 + 12
    depth = edge(side, side, radius)
    inside, line = cover(depth), 1 - cover(depth - 1.5)
    sheet = np.empty((side, side, 4), np.uint8)
    light = (line * 0.09)[..., None]
    sheet[..., 3] = np.round(inside * 255)  # (nothing of what is behind is read through it)
    # (the white one is tinted with twice the colour of the panel: so its line can be lighter than it)
    for white, face in (("", np.array((21, 23, 28)) * (1 - light) + 255 * light), ("-white", 127.5 * (1 + line[..., None]))):
        sheet[..., :3] = np.round(face)
        Image.fromarray(sheet).save(out / f"sheet{kind}{white}.png", optimize=True)
        Image.fromarray(np.pad(sheet, ((40, 40), (40, 40), (0, 0)))).save(out / f"sheet-inset{kind}{white}.png", optimize=True)

side = 200
away = -edge(side, side, 94, 60)
save("shadow.png", 0.62 * np.exp(-np.square(np.clip(away + 12, 0, None) / 30)), (0, 0, 0))

for name, width, height, radius in (("wide", 760, 428, 40), ("poster", 520, 780, 40), ("square", 520, 520, 40),
                                    ("still", 1280, 720, 52), ("photo", 760, 507, 46), ("banner", 1704, 314, 44),
                                    ("swatch", 292, 112, 44), ("map", 864, 350, 12)):
    save(f"mask-{name}.png", cover(edge(width, height, radius)))
    if name != "map":
        save(f"mask-{name}-round.png", cover(edge(width, height, min(radius * 1.6, height / 2))))
        save(f"mask-{name}-straight.png", cover(edge(width, height, radius * 0.3)))
    if name in ("wide", "poster", "square", "photo"):
        for kind, corner in (("", 2 * radius), ("-round", min(3.2 * radius, height)), ("-straight", 0.6 * radius)):
            save(f"large/mask-{name}{kind}.png", cover(edge(2 * width, 2 * height, corner)))
    elif name == "map":
        save("large/mask-map.png", cover(edge(2 * width, 2 * height, 2 * radius)))

# a record: its grooves, brighter where the light falls on them, and the space between two songs. Its middle is apart, for
# it has the accent of the look
side = 960
y, x = np.mgrid[0:side, 0:side] + 0.5 - side / 2
far, turn = np.hypot(x, y), np.arctan2(y, x)
light = np.clip(np.cos(turn - np.radians(-52)), -1, 1) ** 2
light = light ** 14 + 0.45 * np.clip(np.cos(turn - np.radians(-30)), -1, 1) ** 60
groove = 0.5 + 0.5 * np.cos(far * 2 * np.pi / 7)
gaps = sum(np.exp(-np.square((far - at) / 3.2)) for at in (238, 291, 352, 401))
played = np.clip((far - 188) / 6, 0, 1) * np.clip((452 - far) / 6, 0, 1)
body = 0.085 + played * (0.055 * groove + light * (0.20 + 0.16 * groove)) * (1 - 0.75 * np.clip(gaps, 0, 1))
rim = 0.40 * cover(474 - far) * cover(far - 469)
save("vinyl.png", np.clip(body * cover(474 - far) * cover(far - 172) + rim, 0, 1))
save("vinyl-label.png", cover(160 - far) * cover(far - 15) * (0.80 + 0.20 * cover(far - 152) - 0.34 * cover(118 - far) * cover(far - 114)))

down = np.linspace(0, 1, 256)[:, None]
save("cardfade.png", np.repeat(0.86 * np.clip((down - 0.25) / 0.60, 0, 1) ** 1.2, 8, 1), (0, 0, 0))
for name, width, height, deep in (("wide", 190, 107, 0.80), ("poster", 130, 195, 0.58), ("square", 130, 130, 0.80), ("photo", 190, 127, 0.72),
                                  ("banner", 426, 78, 1.15)):
    y, x = np.mgrid[0:height, 0:width] + 0.5
    low, far = np.clip((y / height / deep - 0.15) / 0.85, 0, 1), x / width
    save(f"corner-{name}.png", 0.72 * (1 - low * low * (3 - 2 * low)) * (1 - 0.35 * far * far * (3 - 2 * far)), (0, 0, 0))
save("fade.png", np.repeat(0.78 * np.clip((down - 0.42) / 0.58, 0, 1) ** 1.35, 8, 1), (0, 0, 0))
y = np.arange(230)[:, None] + 0.5
save("over.png", np.repeat(1 - np.clip((y - 150) / 80, 0, 1) ** 0.8, 8, 1))
# the picture of a film in progress: it comes out of the left, with round corners on the right
wide = cover(edge(1520 + 80, 732, 40))[:, 80:]
save("mask-continue.png", wide * np.clip((np.arange(1520)[None, :] + 0.5) / 420, 0, 1) ** 1.5)
save("bar.png", cover(edge(16, 10, 5)))
save("rail.png", np.pad(cover(edge(26, 8, 4)), ((10, 10), (1, 1))))
for name, face in (("knob", (255, 255, 255)), ("knob-held", (255, 222, 179)), ("knob-held-white", (255, 255, 255))):
    depth = edge(28, 28, 14)
    alpha, inside = cover(depth), cover(depth - 4)[..., None]
    pixels = np.empty((28, 28, 4), np.uint8)
    pixels[..., :3] = np.round(np.array((11, 11, 13)) * (1 - inside) + np.array(face) * inside)
    pixels[..., 3] = np.round(alpha * 255)
    Image.fromarray(pixels).save(out / f"{name}.png", optimize=True)
save("stripe.png", cover(edge(6, 16, 3)))
# a key has its own room around it: the rows of the keyboard have none between them
for kind, radius in (("", 18), ("-round", 27), ("-straight", 6)):
    save(f"key-face{kind}.png", np.pad(cover(edge(56, 56, radius)), 4))


# The plot ends at x=1039. Ease in as the main veil thins, then fade
# out before the right edge of the backdrop. No solid box around text.
y, x = (np.mgrid[0:62, 0:200] + 0.5) * 8
fade = np.clip(np.minimum((y - 60) / 144, (490 - y) / 96), 0, 1)
fade *= fade * (3 - 2 * fade)
end = np.clip((1590 - x) / 540, 0, 1)
save("plot-veil.png", 0.62 * np.minimum(x / 1040, 1) ** 1.7 * fade * end**2 * (3 - 2 * end), (0, 0, 0))


# Dark under the words, and nothing at all where the clean half of the picture begins
y, x = (np.mgrid[0:270, 0:480] + 0.5) * np.array((4, 2)).reshape(2, 1, 1)
x, y = np.clip((x - 640) / 314, 0, 1), np.clip((y - 780) / 110, 0, 1)
shade = 0.8 * (1 - x * x * (3 - 2 * x))
save("pause-veil.png", shade, (0, 0, 0))
save("pause-veil-above.png", shade * (1 - y * y * (3 - 2 * y)), (0, 0, 0))


side_y, side_x = np.mgrid[0:270, 0:480]
left = 0.9 * np.clip(1 - (side_x + 0.5) / 480 / 0.78, 0, 1) ** 0.9
below = np.clip(((side_y + 0.5) / 270 - 0.12) / 0.26, 0, 1)
below = 0.94 * below * below * (3 - 2 * below)
save("guide-veil.png", 1 - (1 - left) * (1 - below) * 0.86, (3, 4, 6))


def moment(width, height, across, along):
    """A dot with a line below it."""
    y, x = np.mgrid[0:height, 0:width] + 0.5
    line = 0.7 * np.clip(2 - np.abs(x - across), 0, 1) * (y > along)
    return np.maximum(line, cover(9 - np.hypot(x - across, y - along)))


save("now.png", moment(44, 84, 34, 36))
save("now-down.png", moment(44, 190, 34, 146).T)

for name, back, knob, left in (("on", (255, 222, 179, 255), (11, 11, 13), 33), ("on-white", (255, 255, 255, 255), (11, 11, 13), 33), ("off", (255, 255, 255, 56), (255, 255, 255), 5),
                               ("on-focus", (11, 11, 13, 255), (255, 255, 255), 33),
                               ("off-focus", (11, 11, 13, 70), (255, 255, 255), 5)):
    big = 2
    # 20 of nothing on its right: Kodi leaves 8 there, and the rows 28
    track = np.pad(cover(edge(68 * big, 40 * big, 20 * big)), ((0, 0), (0, 20 * big)))
    y, x = np.mgrid[0:40 * big, 0:88 * big] + 0.5
    dot = cover(15 * big - np.hypot(x - (left + 15) * big, y - 20 * big))
    a = track * back[3] / 255
    pixels = np.empty(track.shape + (4,), np.uint8)
    alpha = dot + a * (1 - dot)
    for i in range(3):
        pixels[..., i] = np.round((knob[i] * dot + back[i] * a * (1 - dot)) / np.maximum(alpha, 1e-6))
    pixels[..., 3] = np.round(alpha * 255)
    Image.fromarray(pixels).save(out / f"switch-{name}.png", optimize=True)


# --- the settings of the look -----------------------------------------------------------------------------------------
def hue_line(wide, light=0.86, chroma=0.11):
    """The hues in a row, as light and as strong as each other (OKLCH), in linear light."""
    hue = np.linspace(0, 2 * np.pi, wide)
    a, b = chroma * np.cos(hue), chroma * np.sin(hue)
    lms = np.stack((light + 0.3963377774 * a + 0.2158037573 * b, light - 0.1055613458 * a - 0.0638541728 * b,
                    light - 0.0894841775 * a - 1.2914855480 * b)) ** 3
    return np.clip(np.array(((4.0767416621, -3.3077115913, 0.2309699292), (-1.2684380046, 2.6097574011, -0.3413193965),
                             (-0.0041960863, -0.7034186147, 1.7076147010))) @ lms, 0, 1)


def coded(linear):
    return np.where(linear <= 0.0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - 0.055)


def look(name, face, shade, kind="look"):
    """A picture of the look: a colour (one, or one for each pixel) under its cover."""
    pixels = np.empty((*shade.shape, 4), np.uint8)
    pixels[..., :3] = np.round(face)
    pixels[..., 3] = np.round(np.clip(shade, 0, 1) * 255)
    Image.fromarray(pixels).save(out / f"{kind}-{name}.png", optimize=True)


wide, high = 1172, 44
rail = cover(np.pad(edge(wide - 12, 16, 8), ((14, 14), (6, 6)), constant_values=-9))
look("hues", np.broadcast_to((coded(hue_line(wide)) * 255).T[None], (high, wide, 3)), rail)
look("vivid", np.array((255, 255, 255)), rail * np.linspace(0.16, 1, wide)[None])
for name, radius in (("nib", 13), ("nib-focus", 20)):
    side = 44
    disc = np.pad(edge(radius * 2, radius * 2, radius), side // 2 - radius, constant_values=-9)
    dark = np.clip(cover(disc + 1.5) * 0.55, 0, 1)
    look(name, 255 * cover(disc - 1.5)[..., None] * np.ones(3), np.maximum(cover(disc), dark))
look("circle", np.array((255, 255, 255)), cover(edge(240, 240, 120)) - cover(edge(240, 240, 120) - 10))

# what each choice changes: white, and Kodi tints it with the colour of the words beside it
W, H = 160, 120


def card(x, y, wide, high, radius, light, line=0):
    canvas = np.full((H, W), -999.0)
    canvas[y:y + high, x:x + wide] = edge(wide, high, radius)
    return (cover(canvas) - (cover(canvas - line) if line else 0)) * light


def over(*parts):
    light = np.zeros((H, W))
    for part in parts:
        light = light + part * (1 - light)
    return light


for name, radius in (("rounded", 20), ("round", 34), ("straight", 6)):
    look(name, np.array((255, 255, 255)), over(card(12, 12, 136, 96, radius, 1, 6), card(12, 12, 136, 96, radius, 0.22)))
look("cards", np.array((255, 255, 255)), over(*(card(8 + i * 50, 30, 42, 60, 8, 0.9 if i == 1 else 0.4) for i in range(3))))
look("cards-large", np.array((255, 255, 255)), over(card(6, 12, 68, 96, 12, 0.9), card(86, 12, 68, 96, 12, 0.4)))


def letter(size, x, base):
    """An A of this height."""
    yy, xx = np.mgrid[0:H, 0:W] + 0.5
    half, thick = size * 0.40, size * 0.085
    down = np.clip((yy - (base - size)) / size, 0, 1)
    legs = np.abs(np.abs(xx - x) - down * half)
    inside = (yy > base - size) & (yy < base)
    stroke = np.clip(thick + 0.5 - legs * 0.93, 0, 1) * inside
    bar = np.clip(thick * 0.85 + 0.5 - np.abs(yy - (base - size * 0.32)), 0, 1) * (np.abs(xx - x) < half * 0.72)
    return np.maximum(stroke, bar)


look("text", np.array((255, 255, 255)), letter(56, W / 2, 88))
look("text-large", np.array((255, 255, 255)), letter(92, W / 2, 106))
look("motion", np.array((255, 255, 255)), over(card(84, 30, 64, 60, 12, 1), card(56, 30, 64, 60, 12, 0.42), card(32, 30, 64, 60, 12, 0.24), card(10, 30, 64, 60, 12, 0.12)))
look("motion-soft", np.array((255, 255, 255)), card(30, 24, 100, 72, 14, 1) * np.linspace(0.12, 1, W)[None])
look("motion-none", np.array((255, 255, 255)), card(30, 24, 100, 72, 14, 1))

# the themes: a corner of a window in the colours of each one, read from the files that have them
folder = Path(__file__).resolve().parent / "overlay" / "colors"


def colors_of(name):
    import xml.etree.ElementTree as ET
    found = {c.get("name"): c.text for c in ET.parse(folder / "defaults.xml").getroot()}
    if name != "hades":
        found.update({c.get("name"): c.text for c in ET.parse(folder / f"{name.capitalize()}.xml").getroot()})
    return {k: np.array([int(v[i:i + 2], 16) for i in (2, 4, 6, 0)], float) for k, v in found.items()}


def theme(name):
    colors = colors_of(name)
    wide, high = 544, 300
    picture = np.empty((high, wide, 3))
    picture[:] = colors["primary_background"][:3]

    def lay(x, y, w, h, radius, color):
        shade = cover(edge(w, h, radius))[..., None] * color[3] / 255
        picture[y:y + h, x:x + w] = picture[y:y + h, x:x + w] * (1 - shade) + color[:3] * shade

    lay(36, 36, 150, 228, 24, colors["dialog_tint"])
    lay(56, 58, 110, 40, 14, colors["focus"])
    lay(74, 72, 62, 12, 6, colors["on_focus"])
    for i, tone in enumerate(("silver", "grey", "grey")):
        lay(74, 122 + i * 42, (74, 58, 66)[i], 12, 6, colors[tone])
    lay(214, 36, 294, 132, 24, colors["dialog_header_tint"])
    lay(238, 62, 150, 18, 9, colors["white"])
    lay(238, 94, 210, 12, 6, colors["silver"])
    lay(238, 132, 246, 8, 4, colors["rest_strong"])
    lay(238, 132, 120, 8, 4, colors["warm"])
    for i in range(3):
        lay(214 + i * 102, 192, 90, 72, 18, colors["warm"] if i == 0 else colors["rest_strong"])
    Image.fromarray(np.round(picture).astype(np.uint8)).save(out / f"look-theme-{name}.png", optimize=True)


for name in ("hades", "lunar", "solar", "eclipse", "aurora"):
    theme(name)

# (small and plain: a Kodi that draws with OpenGL ES never shows them)
for name in ("theme", "landscape", "glow", "slope", "crown", "horizon", "curtains", "dusk", "plain", *(f"drawing{n}" for n in range(1, 8))):
    fall = np.linspace(1, 0.35, 45)[:, None, None] * np.ones((45, 80, 1))
    Image.fromarray(np.round(np.array((34, 37, 44)) * fall).astype(np.uint8)).save(out / f"ground-{name}.png", optimize=True)

# --- the views of a list, to choose one by seeing it ------------------------------------------------------------------
# The screen of 1920 x 1080 in 410 x 226, with what has the focus in full light
W, H = 410, 226


def lines(x, y, *wide):
    """The title of something, and what is said of it."""
    return [card(x, y + (0 if i == 0 else 4 + 15 * i), w, 10 if i == 0 else 7, 3, 0.8 if i == 0 else 0.42) for i, w in enumerate(wide)]


def rows(x, y, wide, high, chosen, step=22):
    """A list on its plate."""
    parts = [card(x, y, wide, high, 12, 0.15)]
    for i in range((high - 8) // step):
        top = y + 6 + step * i
        if i == chosen:
            parts.append(card(x + 4, top, wide - 8, step - 2, 7, 1))
        else:
            parts.append(card(x + 14, top + 7, round((wide - 28) * (0.52, 0.74, 0.44, 0.66, 0.58, 0.8, 0.48)[i % 7]), 6, 3, 0.5))
    return parts


def posters(x, y, columns, lanes, chosen, wide=47, high=70, across=54, down=78):
    parts = []
    for i in range(columns * lanes):
        grow = 3 if i == chosen else 0
        parts.append(card(x + across * (i % columns) - grow, y + down * (i // columns) - grow, wide + 2 * grow, high + 2 * grow, 7,
                          1 if i == chosen else 0.42))
    return parts


def programmes(x, y, wide, high, upright, chosen):
    """The guide: the channels, and what each one has, across or down."""
    parts, cell, gap = [], 23 if not upright else 62, 4
    for i in range((wide if upright else high) // cell):
        at = 0
        length = high - 18 if upright else wide - 62
        parts.append(card(x + cell * i, y, cell - gap, 14, 4, 0.62) if upright else card(x, y + cell * i, 56, cell - gap, 5, 0.62))
        for k in range(6):
            size = min(round(length * (0.3, 0.46, 0.22, 0.38, 0.27)[(i * 2 + k * 3) % 5]), length - at)
            if size < 12:
                break
            light = 1 if (i, k) == chosen else 0.3
            parts.append(card(x + cell * i, y + 18 + at, cell - gap, size - gap, 5, light) if upright
                         else card(x + 62 + at, y + cell * i, size - gap, cell - gap, 5, light))
            at += size
    return parts


beside = [card(20, 43, 94, 53, 8, 0.42), *lines(20, 106, 74, 50, 86, 66)]
groups = [card(20 + 62 * i, 43, 56, 16, 8, 0.8 if i == 1 else 0.3) for i in range(6)]
VIEWS = {
    "50": [card(20, 43, 136, 76, 10, 0.42), *lines(20, 130, 104, 70, 124, 96), *rows(171, 43, 219, 165, 2)],
    "51": [*lines(20, 50, 118, 90, 210, 176), *posters(20, 128, 7, 1, 3)],
    "52": [card(20 + 94 * (i % 4), 43 + 34 * (i // 4), 88, 28, 7, 1 if i == 5 else 0.36) for i in range(20)],
    "53": [*(card(x, 56, 60, 90, 8, 0.42) for x in (11, 93, 257, 339)), card(166, 42, 78, 118, 9, 1), card(160, 172, 90, 10, 3, 0.8), card(125, 191, 160, 7, 3, 0.42)],
    "54": [*beside, *posters(128, 43, 5, 2, 1)],
    "55": [*beside, *rows(128, 43, 262, 165, 2)],
    "500": posters(20, 43, 7, 2, 9),
    "501": [card(214, 43, 176, 158, 12, 0.13), *(card(20, 43 + 41 * i, 180, 35, 7, 1 if i == 1 else 0.42) for i in range(4))],
    "502": [*rows(20, 43, 134, 165, 2), card(168, 43, 222, 124, 12, 0.42), *lines(168, 177, 112, 174)],
    "503": [*rows(20, 43, 234, 165, 2), card(268, 43, 122, 69, 10, 0.42), *lines(268, 123, 92, 64, 110)],
    "504": [*beside, *(part for i in range(5) for part in (card(128, 43 + 33 * i, 262, 28, 8, 1 if i == 1 else 0.2),
                                                          *(() if i == 1 else (card(140, 54 + 33 * i, 90 + 22 * (i % 3), 7, 3, 0.55),))))],
    "guide-50": [*groups, *programmes(20, 70, 370, 138, False, (2, 1))],
    "guide-51": [*groups, *programmes(20, 70, 372, 138, True, (2, 1))],
    "guide-52": programmes(20, 43, 370, 161, False, (3, 1)),
    "guide-53": programmes(20, 43, 372, 164, True, (2, 1)),
}
for name, parts in VIEWS.items():
    look(name, np.array((255, 255, 255)), over(card(20, 18, 62, 11, 4, 0.8), *parts), "view")
