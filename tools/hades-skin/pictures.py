#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The pictures that the add-on has of its own.

    pictures.py <kodi>           makes them again, in overlay/
    pictures.py <kodi> --check   says whether those that are there are the ones that this makes

<kodi> is the source of Kodi of LibreELEC Hades. The drawn backgrounds of Hades are a shader of it: here they are pictures
of light, that the skin colours with the theme, and small ones to choose by. The rest is the mark, the name and what the
list of add-ons shows. make.py takes them as they are: only this needs numpy and Pillow.
"""
import argparse
import io
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from look import SHINE, Look, Tables, parts  # noqa: E402

BRAND = HERE.parents[1] / "packages/mediacenter/kodi/brand"
OWN = HERE.parents[1] / "packages/mediacenter/kodi-theme-Hades/overlay/media/hades"

# backgrounds: shaders/GLES/2.0/gles_hades_ground.frag

GROUNDS = ("glow", "slope", "crown", "horizon", "curtains", "dusk")


def lights_of(ground, x, y, wide):
    """What each light has of itself at x, y (0 to 1): light, second, dark, spark"""
    px, py = (x - 0.5) * wide, y
    exp = np.exp

    def soft(d, reach):
        return 1 / (1 + (d / reach) ** 2) ** 2

    def step(low, high, v):
        t = np.clip((v - low) / (high - low), 0, 1)
        return t * t * (3 - 2 * t)

    def far(ax, ay, across):
        return np.hypot((px - ax) * across, py - ay)
    dark = spark = np.zeros_like(x)
    if ground == "glow":
        light = soft(far(0.20 * wide, -0.22, 0.55), 0.80)
        second = 0.75 * soft(far(-0.60 * wide, 1.10, 0.75), 0.66)
    elif ground == "slope":
        along = np.clip((px / wide + 0.5) * 0.62 + (1 - py) * 0.38, 0, 1)
        light = along * along * (3 - 2 * along) * 0.92
        second = 0.80 * (1 - along) ** 2.4
    elif ground == "crown":
        qx, qy = px - 0.24 * wide, py - 0.45
        r = np.hypot(qx, qy)
        away = r - 0.315
        turn = np.clip(0.5 + 0.5 * (qx * 0.66 - qy * 0.75) / np.maximum(r, 0.001), 0, 1)
        edge = step(-0.0015, 0.0015, away)
        away = np.maximum(away, 0)
        light = edge * (0.16 * exp(-away * 95) + (0.18 + 0.70 * turn ** 3) * exp(-away * 5.5) + 0.24 * soft(away, 0.50))
        second = 0.55 * edge * soft(away, 0.80)
        dark = 0.55 * (1 - edge)
        spark = edge * (2.2 * turn ** 30 * exp(-away * 34) + (0.25 + 2.2 * turn ** 7) * exp(-away * 140))
    elif ground == "horizon":
        up, bow = 1 - py, px / wide
        light = exp(-up * (2.6 + 4.5 * bow * bow)) * (1 - 0.9 * bow * bow)
        second = 0.80 * exp(-up * 1.5) * (1 - exp(-up * 3.2))
    elif ground == "curtains":
        a = py - (0.40 + 0.085 * np.sin(px * 2.3 + 0.4) - 0.13 * px)
        b = py - (0.70 + 0.070 * np.sin(px * 1.9 + 2.9) - 0.20 * px)
        rays = 0.84 + 0.10 * np.sin(px * 9 + 3 * a) + 0.06 * np.sin(px * 21 + 1.7)
        light = 0.96 * rays * np.where(a < 0, exp(-a * a * 8), exp(-a * a * 90)) * step(-1.05, 0.35, px)
        second = 0.95 * np.where(b < 0, exp(-b * b * 7), exp(-b * b * 50)) * (1 - step(-0.4, 1.2, px))
    elif ground == "dusk":
        light = 0.98 * soft(far(0.60 * wide, -0.02, 0.62), 0.80)
        second = soft(far(-0.60 * wide, 1.02, 0.62), 0.80)
    else:
        raise ValueError(f"no such background: {ground}")
    return light, second, dark, spark


def field(width, height):
    y, x = np.mgrid[0:height, 0:width]
    return (x + 0.5) / width, (y + 0.5) / height


def even(width, height):
    """The even pattern of the shader, from -0.5 to 0.5"""
    y, x = np.mgrid[0:height, 0:width]
    return np.modf(52.9829189 * np.modf(x * 0.06711056 + y * 0.00583715)[0])[0] - 0.5


def png(alpha, steps=0.0):
    """White, as much as `alpha` says. `steps` of 255 of the pattern hide the edges between one step and the next: a
    light this dark has fewer of them on the screen than the eye sees"""
    height, width = alpha.shape
    level = alpha * 255
    level = level + even(width, height) * steps * np.minimum(1, level / 6)
    # one byte for each point: an index of a palette that is white, with that opacity
    picture = Image.fromarray(np.clip(np.rint(level), 0, 255).astype(np.uint8), "P")
    picture.putpalette([255] * 768)
    out = io.BytesIO()
    picture.save(out, "PNG", optimize=True, transparency=bytes(range(256)))
    return out.getvalue()


def grounds(patterns, drawings):
    """The pictures of light of each background: name, data. `patterns`: the drawings of Estuary, and how each is read"""
    wide = 16 / 9
    for ground in GROUNDS:
        size = (1280, 720) if ground == "crown" else (960, 540)
        light, second, dark, spark = lights_of(ground, *field(*size), wide)
        yield f"{ground}-second.png", png(np.clip(second, 0, 1), 5)
        yield f"{ground}-light.png", png(np.clip(light, 0, 1), 5)
        if ground == "crown":
            yield f"{ground}-dark.png", png(dark)
            yield f"{ground}-spark.png", png(np.clip(spark / SHINE, 0, 1), 2)
    for at, (data, (dark, light, strength)) in enumerate(zip(patterns, drawings, strict=True), 1):
        red = np.asarray(Image.open(io.BytesIO(data)).convert("RGB").resize((1280, 720), Image.Resampling.LANCZOS), dtype=float)
        yield f"drawing{at}.png", png(np.clip((red[..., 0] - dark) / (light - dark), 0, 1) * strength)


def seen(ground, look, tables, width, height, pattern=None, landscape=None):
    """The small picture of a background that the settings show, as Kodi puts the others together"""
    big = (width * 3, height * 3)
    if ground == "landscape":
        return Image.open(io.BytesIO(landscape)).convert("RGB").resize((width, height), Image.Resampling.LANCZOS)
    behind, light_color, second_color = (np.array(parts(color), dtype=float) for color in look.lights(tables))
    out = np.tile(behind, (big[1], big[0], 1))
    if ground != "plain":
        light, second, dark, spark = lights_of("glow" if pattern else ground, *field(*big), 16 / 9)
        if pattern:
            light, second = light * 0.55, second * 0.70

        def lay(color, alpha):
            return out + (color - out) * np.clip(alpha, 0, 1)[..., None]
        out = out * (1 - dark[..., None])
        out = lay(second_color, second)
        out = lay(light_color, light)
        out = np.minimum(out + light_color * spark[..., None], 255)
        if pattern:
            data, (low, high, strength) = pattern
            red = np.asarray(Image.open(io.BytesIO(data)).convert("RGB").resize(big, Image.Resampling.LANCZOS), dtype=float)
            out = lay(light_color, np.clip((red[..., 0] - low) / (high - low), 0, 1) * strength)
    picture = Image.fromarray(np.clip(np.rint(out), 0, 255).astype(np.uint8), "RGB")
    return picture.resize((width, height), Image.Resampling.LANCZOS)


def drawings_of(header):
    """How each drawing is read, from guilib/HadesStyle.h"""
    table = re.search(r"DRAWINGS\{\s*\{\{(.*?)\}\}\};", header, re.S)[1]
    return [(int(a), int(b), float(c)) for a, b, c in re.findall(r"(\d+), (\d+), ([\d.]+)f", table)]


def thumbnails(tables, patterns, drawings, landscape):
    """What the page of the backgrounds shows of each, in the colours of the look as it comes, and what a card without a
    picture has behind when the background is not the landscape"""
    now = Look(tables.themes["SKINDEFAULT"])
    size = (320, 180)

    def data(picture):
        out = io.BytesIO()
        picture.save(out, "PNG", optimize=True)
        return out.getvalue()
    out = {}
    for ground in ("landscape", "plain", *GROUNDS):
        out[f"hades/ground-{ground}.png"] = data(seen(ground, now, tables, *size, landscape=landscape))
    for at, of in enumerate(zip(patterns, drawings, strict=True), 1):
        out[f"hades/ground-drawing{at}.png"] = data(seen(f"drawing{at}", now, tables, *size, pattern=of))
    out["hades/ground/card.png"] = data(seen("dusk", now, tables, 640, 360))
    return out


def logotype(data):
    """The mark and HADES, out of the mark and LibreELEC over HADES: this is a skin, and not that system"""
    whole = Image.open(io.BytesIO(data)).convert("RGBA")
    solid = whole.getchannel("A").point(lambda value: 255 * (value > 8))
    wide, high = whole.size
    columns = [bool(solid.crop((x, 0, x + 1, high)).getbbox()) for x in range(wide)]
    start = columns.index(True)
    gaps = [(at, columns.index(True, at)) for at in range(start + 1, wide) if not columns[at] and columns[at - 1] and
            True in columns[at:]]
    end, begin = next(gap for gap in gaps if gap[0] > high // 2)  # after the mark
    name = whole.crop((begin, 0, wide, high))
    rows = [bool(solid.crop((begin, y, wide, y + 1)).getbbox()) for y in range(high)]
    last = max(y for y in range(high) if rows[y])
    first = last - next(step for step in range(last) if not rows[last - step]) + 1  # the line below
    name = name.crop((0, first, wide - begin, last + 1))
    out = Image.new("RGBA", whole.size)
    out.paste(whole.crop((0, 0, end, high)), (0, 0))
    out.paste(name, (begin, (high - name.height) // 2))
    keep = io.BytesIO()
    out.save(keep, "PNG", optimize=True)
    return keep.getvalue()


def descriptor(landscape, icon):
    """What the list of add-ons shows: the mark, opaque, and the landscape"""
    out = {}
    mark = Image.open(io.BytesIO(icon)).convert("RGBA")
    ground = Image.new("RGBA", mark.size, (8, 8, 11, 255))
    ground.alpha_composite(mark)
    for name, picture, kind, given in (("icon.png", ground.convert("RGB"), "PNG", dict(optimize=True)),
                                       ("fanart.jpg", Image.open(io.BytesIO(landscape)).convert("RGB").resize((1920, 1080)),
                                        "JPEG", dict(quality=90, optimize=True))):
        keep = io.BytesIO()
        picture.save(keep, kind, **given)
        out[f"resources/{name}"] = keep.getvalue()
    return out


def everything(kodi):
    tables = Tables((kodi / "xbmc/guilib/HadesPalette.h").read_text())
    drawings = drawings_of((kodi / "xbmc/guilib/HadesStyle.h").read_text())
    patterns = [(kodi / f"addons/skin.estuary/extras/backgrounds/pattern{at}.png").read_bytes() for at in range(1, 8)]
    landscape = (OWN / "meridian.png").read_bytes()
    media = {f"hades/ground/{name}": data for name, data in grounds(patterns, drawings)}
    media.update(thumbnails(tables, patterns, drawings, landscape))
    media["hades/mark.png"] = (BRAND / "vendor_icon.png").read_bytes()
    media["hades/logo.png"] = logotype((BRAND / "vendor_logo.png").read_bytes())
    return {**{f"media/{name}": data for name, data in media.items()},
            **descriptor(landscape, (BRAND / "icon256x256.png").read_bytes())}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("kodi", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    made, wrong = everything(args.kodi), []
    for name, data in sorted(made.items()):
        path = HERE / "overlay" / name
        if not args.check:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            continue
        # (the same picture: how it is packed depends on the library)
        if not path.is_file():
            wrong.append(f"{name} is not there")
            continue
        old, new = (np.asarray(Image.open(io.BytesIO(one)).convert("RGBA")).astype(int) for one in (path.read_bytes(), data))
        if old.shape != new.shape or np.abs(old - new).max() > (24 if name.endswith(".jpg") else 0):
            wrong.append(f"{name} is not the one that is made now")
    there = {path.relative_to(HERE / "overlay").as_posix() for path in (HERE / "overlay/media").rglob("*.png")}
    wrong += [f"{name} is not made by this" for name in sorted(there - set(made))]
    print("\n".join(wrong) or f"{len(made)} pictures")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
