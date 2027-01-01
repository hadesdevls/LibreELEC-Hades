#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""large.py <overlay/media/hades> <media of Estuary>: the large pictures of what no program here draws.

The build does not run it: the pictures are in the tree. Run it before icons.py, which puts some of them on a card. That one
and shapes.py write in <folder>/large those that they draw. The rest are flat drawings of one color, kept as pictures:
here they are made larger and their edge is made one pixel wide again, so that a display of 4K shows them as sharp as the
text beside them. Kodi has the list of those that it takes from that folder, and from which size on (LARGE_* in
guilib/HadesStyle.h)."""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

out, estuary = map(Path, sys.argv[1:3])
ICONS = """activity addons arrow back collection default-stream disc dismiss dot favorites folder fullscreen games info less
livetv more movies music musicvideos pictures play power profiles radio search selected services settings surface tvshows
video weather""".split()
# (those of Estuary for what has no picture)
DEFAULTS = """Actor Addon AddonGame AddonMusic AddonPicture AddonProgram AddonVideo Artist Audio Favourites Folder
FolderBack FolderBackSquare FolderSquare Genre MovieTitle Movies MusicArtists MusicCompilations MusicGenres
MusicPlaylists MusicSongs MusicVideos Picture Playlist Program Sets TVShowTitle TVShows Video VideoCover VideoPlaylists
Year""".split()


def sharp(level, size):
    """level: how much of each pixel is covered. Four times too large, without the steps of the pixels it had, cut where a
    half is covered, and back to its size"""
    grown = Image.fromarray(np.uint8(np.round(level * 255))).resize((size[0] * 4, size[1] * 4), Image.BICUBIC)
    grown = grown.filter(ImageFilter.GaussianBlur(0.42 * size[0] * 4 / level.shape[1]))
    cut = np.clip((np.asarray(grown) / 255 - 0.5) * 6 + 0.5, 0, 1)
    return np.asarray(Image.fromarray(np.float32(cut)).resize(size, Image.BOX))


def enlarge(source, target, shorter):
    picture = Image.open(source)
    scale = shorter / min(picture.size)
    size = round(picture.width * scale), round(picture.height * scale)
    if picture.mode in ("LA", "RGBA"):
        pixels = np.asarray(picture.convert("RGBA"))
        colors = np.unique(pixels[pixels[..., 3] > 200][:, :3], axis=0)
        if np.ptp(colors.astype(int), axis=0).max() > 6:
            raise SystemExit(f"{source}: it has more than one color")
        level = sharp(pixels[..., 3] / 255, size)
        made = np.empty((size[1], size[0], 4), np.uint8)
        made[..., :3] = np.median(colors, axis=0)
        made[..., 3] = np.round(level * 255)
    else:  # (light on dark, both of one tone)
        pixels = np.asarray(picture.convert("L")).astype(float)
        dark, light = pixels.min(), pixels.max()
        level = sharp((pixels - dark) / (light - dark), size)
        made = np.uint8(np.round(dark + level * (light - dark)))
    Image.fromarray(made).save(target, optimize=True)


(out / "large").mkdir(exist_ok=True)
for name in ICONS:
    enlarge(out / f"{name}.png", out / "large" / f"{name}.png", 320)
for name, side in (("circle", 288), ("down", 76)):
    enlarge(out / f"{name}.png", out / "large" / f"{name}.png", side)
for name in DEFAULTS:
    enlarge(estuary / f"Default{name}.png", out / "large" / f"Default{name}.png", 960)
# (for an album Estuary has the case of a CD, which seen large is taken for a loudspeaker: the disc of this skin)
disc = np.pad(np.asarray(Image.open(out / "disc.png").getchannel("A")) / 255, 48)
disc = np.uint8(np.round(sharp(disc, (960, 960)) * 255))
for name in ("AlbumCover", "MusicAlbums"):
    Image.merge("RGBA", [Image.new("L", (960, 960), 255)] * 3 + [Image.fromarray(disc)]).save(
        out / "large" / f"Default{name}.png", optimize=True)
