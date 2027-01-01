#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Draws the boot menu of LibreELEC Hades on a UEFI computer: a theme of GRUB (gfxmenu) with the mark of
# the build (packages/mediacenter/kodi/brand/src/make-brand-images.py, whose drawing it uses), its type
# (Jost) and each entry of the menu explained in a line.
#
#   make-boot-theme.py --jost <Jost-VariableFont_wght.ttf> --brand <make-brand-images.py> --out <folder>
#                      --bios-out <folder> --splash <folder> --mono <LiberationMono-Regular.ttf>
#                      --mono-licence <LICENSE of liberation-fonts-ttf> --writer <screens-test> --kit <folder>
#                      [--zopflipng <zopflipng>] [--only-fonts]
#
# writes into <folder> what GRUB reads from EFI/BOOT/hades: theme.cfg (which grub.cfg reads), fonts/
# (the fonts that GRUB writes its own text with, .pf2, and the licence of Jost), and a folder for each
# mode that has a theme of its own (SETS; the folder is named WIDTHxHEIGHT), with
# theme.txt, the background, two pictures per entry (icons/<class>.png, and icons/<class>-on.png while it is
# the chosen one), the heading, the hint and what the countdown says (heading.png, hint.png, count.png), the pieces
# of the plate of the chosen entry, the point that the ring of the countdown is made of (tick.png), and boot.png,
# the picture of the start (made from the splash screens of the system in --splash,
# distributions/LibreELEC/splash: boot_picture); and systems.txt, systems-list.txt and systems-text.txt, the
# themes of the menu of the systems of a computer (systems_themes; usr/lib/libreelec/hades-systems-menu).
#
# What has writing in it is drawn by the program of the screens before the interface
# (packages/sysutils/hades-picture/src/menu.c), which draws it in the language of the person as well, on the computer,
# once one is chosen (the init, hades_menu_lang). Here in English: --writer is that program for the build host
# (src/screens-test.c), and --kit the typefaces and the texts that its recipe makes. Where each picture goes, and how
# large it is, theme.txt says ("# hades-menu:"): there is one design, and it is here.
#
# What GRUB can do, and why the theme is made so:
#   - GRUB draws text only with fonts of one bit per pixel (grub-core/font/font.c), without smoothing.
#     The names and the explanations of the entries are therefore drawn smooth, as one picture per entry,
#     which GRUB puts in its row (the "icon" of the class of the entry, as wide as the row); the title that
#     GRUB would write itself has a transparent colour and a font whose letters have no width (NOTHING). GRUB
#     writes only the names of the systems where there are no pictures of them, with a font made here from
#     Jost at sizes where one bit per pixel reads well, and its terminal (the editor of an entry, the command
#     line) with a monospaced font made from Liberation Mono (mono_pf2).
#   - The countdown is a ring around the eclipse: GRUB's circular_progress, whose points go out one after
#     another, from the top, as the time goes. It moves once a second, which is how often GRUB says how much is
#     left. In its middle it shows a picture, which says it in words; GRUB takes the ring and the picture away
#     when a key stops the count.
#   - The chosen entry is a white plate with dark writing, as in the interface. The writing is a picture, so
#     the chosen entry needs a second one: GRUB takes it since grub-9029 (selected_item_icon_suffix), with
#     the plate that goes with it (selected_item_icon_pixmap_style: focus_*.png). A GRUB without that patch
#     (one of before that Secure Boot keeps in its place) leaves both lines out and draws what it drew: the
#     dark plate of select_*.png and the light writing. Never one of the two with the other's half. (A GRUB of
#     before, locked down, has not the font without width either: its rows are a little wider, no more.)
#   - The sizes of a theme are pixels. Each mode in SETS has its own set, and the menu is drawn in the
#     mode that the firmware is in where it has one (write_cfg): in the common case nothing switches.
#   - When an entry starts, GRUB clears its terminal (and, with grub-9001 and quiet_start, does so also
#     when the wait runs out, without writing "Booting `Run'"). The terminal of the theme is the whole
#     screen and its background is boot.png, the splash screen that the system draws next, as it lands on
#     that screen: so the screen goes from the menu to that picture at once and nothing moves until the
#     interface, with no box of the terminal in between (write_cfg).
#
# Needs Python 3 with Pillow (FreeType) and NumPy, as the brand script does. The same files every time.
import argparse
import importlib.util
import os
import shutil
import struct
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.dont_write_bytecode = True  # (the brand script is imported: no cache next to it)

ARGS = None
B = None  # the brand script, as a module
COUNT_SIZES = []  # the sizes of the fonts of Jost that theme.cfg loads

# The entries, by the class that scripts/mkimage and internal-disks give them in grub.cfg: it names the picture. Their
# titles there are the ones that the init, internal-disks and the installers know, and do not change; what a person
# reads is in the pictures (menu.c, entries: "Start LibreELEC Hades", and "Run" at the end of its row, for who follows a
# guide). What each line says is what the code does:
#   Run: initcall_blacklist=nvme_init,ahci_pci_driver_init from a USB drive, hades.otherdisks=hide on
#     an internal disk (scripts/mkimage, the init): the NVMe and SATA disks other than its own stay hidden
#   Run (internal disks read-only): those disks mounted read-only (the init)
#   Live: /storage in memory (grub_live: LIVE=yes in the init)
#   Installer: two questions, "no" chosen first, before a disk is wiped or its free space is used (installer:
#     do_install_quick, hades_beside_new)
# hades-internal-write is the other picture of the entry that shows the internal disks: the system gives the entry this
# class in place of its own while a start by it mounts the partitions chosen in the settings with write access (the
# setting on, and partitions given write access: internal-disks, label).
ENTRIES = ("hades-run", "hades-internal", "hades-live", "hades-installer")
OTHER_PICTURES = ("hades-internal-write",)

# The modes that have a theme of their own: the ones that a firmware is commonly in when it starts a
# boot loader (the panel of a laptop or a monitor, a TV), so that the menu is drawn in the mode that the
# screen already has and nothing switches; and, first, the three that are asked for where the mode of
# the firmware has none (1920x1080, 1280x720, 1024x768).
FALLBACK = ((1920, 1080), (1280, 720), (1024, 768))
SETS = FALLBACK + ((1280, 800), (1280, 1024), (1360, 768), (1366, 768), (1440, 900), (1600, 900),
                   (1600, 1200), (1680, 1050), (1920, 1200), (2560, 1080), (2560, 1440), (2560, 1600),
                   (3840, 2160))
# What GRUB may take in the place of a mode of 4:3 or 5:4 that the firmware is in on a wide screen (grub-9034): the wide ones.
# Not 3840x2160: a screen of that size shows 1920x1080 without in-betweens, and GRUB draws it four times as fast
INSTEAD = tuple((W, H) for W, H in SETS if W * 100 >= H * 145 and H < 2160)


def geometry(W, H):
    """How the design for 1920x1080 is laid on a screen: s, the scale (the height, or the width where the
    screen is narrower than 16:9 allows: the column and the eclipse must both fit), and dy, the space
    above it (the design in the middle of the height)."""
    s = min(H / 1080.0, W / 1650.0)
    return s, (H - 1080.0 * s) / 2.0

# The chosen entry, as in the interface (packages/mediacenter/kodi-theme-Hades/overlay/colors/defaults.xml: focus), and
# the light of what moves (hades-picture, src/paint.h: C_WARM)
FOCUS = np.array([0xF7, 0xF6, 0xF2]) / 255.0
LIGHT = np.array([0xFF, 0xDE, 0xB3]) / 255.0
# The font whose letters have no width: GRUB makes a list at least as wide as its pictures and "Typical OS" in the font
# of its entries, and the pictures here are as wide as the list
NOTHING = "Hades Nothing Regular 1"


def load_brand(path, jost):
    spec = importlib.util.spec_from_file_location("brand", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.ARGS = argparse.Namespace(jost=jost)
    return mod


def font(px, weight, ss=1):
    f = ImageFont.truetype(ARGS.jost, int(round(px * ss)), layout_engine=ImageFont.Layout.BASIC)
    f.set_variation_by_axes([weight])
    return f


def rgba(premul, alpha):
    """Premultiplied colour and alpha to straight RGBA in 8 bits (what PNG keeps)."""
    out = np.zeros(premul.shape[:2] + (4,), np.uint8)
    a = np.clip(alpha, 0.0, 1.0)
    col = np.where(a[..., None] > 0, premul / np.maximum(a[..., None], 1e-9), 0.0)
    out[..., :3] = np.clip(np.rint(np.clip(col, 0, 1) * 255.0), 0, 255).astype(np.uint8)
    out[..., 3] = np.clip(np.rint(a * 255.0), 0, 255).astype(np.uint8)
    return out


def same(path, array):
    """Whether the picture is there already with these pixels: it is then left as it is, so that a change of one of
    them does not write the others again (with another zlib, or without zopflipng, the bytes would differ)."""
    try:
        with Image.open(path) as old:
            old = np.asarray(old.convert("RGBA" if array.shape[2] == 4 else "RGB"))
    except OSError:
        return False
    return old.shape == array.shape and bool((old == array).all())


def save(rel, array, out=None):
    path = os.path.join(out or ARGS.out, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if not same(path, array):
        Image.fromarray(array).save(path, optimize=True)
        smaller(path)


def smaller(path):
    """The PNG written again by zopflipng (--zopflipng), only where it is smaller and every pixel is the
    same, which is checked here. Without zopflipng the file stays as Pillow wrote it."""
    if not ARGS.zopflipng:
        return
    tmp = path + ".z.png"
    subprocess.run([ARGS.zopflipng, "-y", path, tmp], check=True, stdout=subprocess.DEVNULL)
    a = np.asarray(Image.open(path).convert("RGBA"))
    b = np.asarray(Image.open(tmp).convert("RGBA"))
    if a.shape != b.shape or not (a == b).all():
        raise SystemExit("zopflipng changed a pixel of " + path)
    if os.path.getsize(tmp) < os.path.getsize(path):
        os.replace(tmp, path)
    else:
        os.remove(tmp)


# ---- the fonts that GRUB writes with (PFF2: grub-core/font/font.c reads them)

def pf2(name, px, weight, path, chars=range(32, 127)):
    """A font of GRUB: one bit per pixel, drawn by FreeType without smoothing (Pillow's mode "1").

    Sections FILE, NAME, FAMI, WEIG, SLAN, PTSZ, MAXW, MAXH, ASCE, DESC, CHIX (code, flags, offset of the
    glyph in the file, ascending codes) and DATA (to the end of the file). A glyph: width, height, x
    offset, y offset of its bottom row from the baseline, advance, then its rows one after the other,
    one bit per pixel, padded only at the end.
    """
    f = font(px, weight)
    ascent, descent = f.getmetrics()
    glyphs = []
    for code in chars:
        ch = chr(code)
        adv = int(round(f.getlength(ch)))
        pad = px
        img = Image.new("1", (adv + 3 * pad, ascent + descent + 2 * pad), 0)
        d = ImageDraw.Draw(img)
        d.fontmode = "1"
        base = pad + ascent
        d.text((pad, base), ch, font=f, fill=1, anchor="ls")
        box = img.getbbox()
        if box is None:
            glyphs.append((code, 0, 0, 0, 0, adv, b""))
            continue
        bits = np.asarray(img.crop(box), dtype=np.uint8).reshape(-1)
        bits = np.concatenate([bits, np.zeros((-len(bits)) % 8, np.uint8)])
        glyphs.append((code, box[2] - box[0], box[3] - box[1], box[0] - pad, base - box[3], adv,
                       np.packbits(bits).tobytes()))

    def section(tag, payload):
        return tag + struct.pack(">I", len(payload)) + payload

    head = b"".join([
        section(b"FILE", b"PFF2"),
        section(b"NAME", name.encode() + b"\0"),
        section(b"FAMI", b"Jost\0"),
        section(b"WEIG", (b"bold" if weight >= 600 else b"normal") + b"\0"),
        section(b"SLAN", b"normal\0"),
        section(b"PTSZ", struct.pack(">H", px)),
        section(b"MAXW", struct.pack(">H", max(g[1] for g in glyphs))),
        section(b"MAXH", struct.pack(">H", max(g[2] for g in glyphs))),
        section(b"ASCE", struct.pack(">H", ascent)),
        section(b"DESC", struct.pack(">H", descent)),
    ])
    write_pf2(path, head, glyphs)


def write_pf2(path, head, glyphs):
    """The index (CHIX) and the glyphs (DATA) after the sections of the head; glyphs in ascending codes."""
    at = len(head) + 8 + 9 * len(glyphs) + 8
    index, blob = b"", b""
    for code, w, h, xo, yo, adv, data in glyphs:
        index += struct.pack(">IBI", code, 0, at)
        g = struct.pack(">HHhhh", w, h, xo, yo, adv) + data
        blob += g
        at += len(g)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as fh:
        fh.write(head + struct.pack(">4sI", b"CHIX", len(index)) + index + b"DATA" + struct.pack(">I", 0xFFFFFFFF) + blob)


# ---- the font of GRUB's terminal: its editor of an entry, its command line and its messages
#
# GRUB's terminal is a grid of cells as wide as the widest letter of its font (gfxterm.c), and it draws the frame of
# the editor with the heavy lines of Unicode's box drawing (normal/menu_text.c: U+250F, U+2501, U+2513, U+2503,
# U+2517, U+251B) and marks lines that go on with arrows (U+2190 to U+2195). Jost is not a font of cells and has
# none of them: its letters stood far apart and every line of the frame was the glyph of a missing letter. The
# terminal writes with a monospaced font made here from Liberation Mono (--mono), with the lines of the frame drawn
# here to fill their cell exactly, so that they join.
#
# Liberation Mono is under the SIL Open Font License 1.1 with the Reserved Font Name "Liberation" (and, in its
# digitized data, "Cousine"): a font made from it is a Modified Version, which may not carry those names, so it is
# called "Hades Mono", and the licence goes with it (--mono-licence, fonts/mono-LICENSE.txt).

MONO_NAME = "Hades Mono Regular"
# the letters of the terminal: ASCII, Latin-1, the arrows and the blocks and lines of box drawing that the font has
MONO_CHARS = list(range(32, 127)) + list(range(160, 256)) + [0x2190, 0x2191, 0x2192, 0x2193, 0x2195] + \
    list(range(0x2500, 0x25A0))
# the lines drawn here, by their arms (left, up, right, down): 0 none, 1 light, 2 heavy
BOX = {}
for _code, _arms in (
        (0x2500, (1, 0, 1, 0)), (0x2501, (2, 0, 2, 0)), (0x2502, (0, 1, 0, 1)), (0x2503, (0, 2, 0, 2)),
        (0x250C, (0, 0, 1, 1)), (0x250F, (0, 0, 2, 2)), (0x2510, (1, 0, 0, 1)), (0x2513, (2, 0, 0, 2)),
        (0x2514, (0, 1, 1, 0)), (0x2517, (0, 2, 2, 0)), (0x2518, (1, 1, 0, 0)), (0x251B, (2, 2, 0, 0)),
        (0x251C, (0, 1, 1, 1)), (0x2523, (0, 2, 2, 2)), (0x2524, (1, 1, 0, 1)), (0x252B, (2, 2, 0, 2)),
        (0x252C, (1, 0, 1, 1)), (0x2533, (2, 0, 2, 2)), (0x2534, (1, 1, 1, 0)), (0x253B, (2, 2, 2, 0)),
        (0x253C, (1, 1, 1, 1)), (0x254B, (2, 2, 2, 2)),
        (0x2574, (1, 0, 0, 0)), (0x2575, (0, 1, 0, 0)), (0x2576, (0, 0, 1, 0)), (0x2577, (0, 0, 0, 1)),
        (0x2578, (2, 0, 0, 0)), (0x2579, (0, 2, 0, 0)), (0x257A, (0, 0, 2, 0)), (0x257B, (0, 0, 0, 2))):
    BOX[_code] = _arms


def mono_px(s):
    """The size of the terminal's font on a screen of scale s: 25 pixels on 1080 lines, in steps of 5 (Liberation
    Mono is 0.6 em wide: every cell is then a whole number of pixels), at least 15."""
    return max(15, 5 * int(round(25.0 * s / 5.0)))


def mono_pf2(px, path):
    """The terminal's font at px pixels: every glyph in a cell of the advance of the font by its ascent and descent
    (the cell of gfxterm is as high as the highest glyph, so nothing is higher than the cell, and lines that fill it
    join the lines of the next row), the lines of BOX drawn on the cell, the rest as FreeType draws it without
    smoothing. Returns the name of the font."""
    f = ImageFont.truetype(ARGS.mono, px, layout_engine=ImageFont.Layout.BASIC)
    ascent, descent = f.getmetrics()
    adv = f.getlength("M")
    if abs(adv - round(adv)) > 1e-6:
        raise SystemExit("mono: a cell of %s pixels at %d pixels is not a whole number" % (adv, px))
    adv = int(round(adv))
    cell_h = ascent + descent
    missing = f.getmask("￿")
    missing = (missing.size, bytes(missing))
    # the weight of the lines: the thickness of the font's own light line (its U+2500), the heavy one twice that
    probe = Image.new("1", (adv * 3, cell_h * 3), 0)
    ImageDraw.Draw(probe).text((adv, cell_h * 2), "─", font=f, fill=1, anchor="ls")
    rows = np.asarray(probe, dtype=np.uint8).any(axis=1)
    light = max(1, int(rows.sum()))
    heavy = max(light + 1, 2 * light)
    glyphs = []
    for code in MONO_CHARS:
        ch = chr(code)
        cell = np.zeros((cell_h, adv), np.uint8)
        if code in BOX:
            # (the lines on the middle of the cell; an arm runs from its edge across the band of the lines that
            # cross it, so that a corner closes without a step)
            cx, cy = adv // 2, cell_h // 2
            thick = lambda w: 0 if not w else (light if w == 1 else heavy)
            left, up, right, down = BOX[code]
            tv, th = max(thick(up), thick(down)), max(thick(left), thick(right))
            for arm, weight in enumerate(BOX[code]):
                t = thick(weight)
                if not t:
                    continue
                if arm in (0, 2):
                    b = tv or t
                    x0, x1 = (0, cx - b // 2 + b) if arm == 0 else (cx - b // 2, adv)
                    cell[cy - t // 2:cy - t // 2 + t, x0:x1] = 1
                else:
                    b = th or t
                    y0, y1 = (0, cy - b // 2 + b) if arm == 1 else (cy - b // 2, cell_h)
                    cell[y0:y1, cx - t // 2:cx - t // 2 + t] = 1
        else:
            m = f.getmask(ch)
            if (m.size, bytes(m)) == missing:
                continue
            img = Image.new("1", (adv + 2 * px, cell_h + 2 * px), 0)
            d = ImageDraw.Draw(img)
            d.fontmode = "1"
            d.text((px, px + ascent), ch, font=f, fill=1, anchor="ls")
            full = np.asarray(img, dtype=np.uint8)
            if 0x2500 <= code < 0x25A0:
                # (the rest of box drawing and the blocks fill their cell: what the font draws past it is cut off)
                cell = full[px:px + cell_h, px:px + adv].copy()
            else:
                ys, xs = np.nonzero(full)
                if len(ys) == 0:
                    glyphs.append((code, 0, 0, 0, 0, adv, b""))
                    continue
                # (a letter keeps its own box, cut to the height of the cell)
                y0, y1 = max(ys.min(), px), min(ys.max() + 1, px + cell_h)
                x0, x1 = xs.min(), xs.max() + 1
                bits = full[y0:y1, x0:x1]
                packed = np.concatenate([bits.reshape(-1), np.zeros((-bits.size) % 8, np.uint8)])
                glyphs.append((code, x1 - x0, y1 - y0, x0 - px, (px + ascent) - y1, adv, np.packbits(packed).tobytes()))
                continue
        packed = np.concatenate([cell.reshape(-1), np.zeros((-cell.size) % 8, np.uint8)])
        glyphs.append((code, adv, cell_h, 0, -descent, adv, np.packbits(packed).tobytes()))
    for code in (0x2501, 0x2503, 0x250F, 0x2513, 0x2517, 0x251B, 0x2190, 0x2191, 0x2192, 0x2193, 0x2195):
        if code not in [g[0] for g in glyphs]:
            raise SystemExit("mono: no glyph for U+%04X, which GRUB's terminal writes" % code)
    name = "%s %d" % (MONO_NAME, px)

    def section(tag, payload):
        return tag + struct.pack(">I", len(payload)) + payload

    head = b"".join([
        section(b"FILE", b"PFF2"),
        section(b"NAME", name.encode() + b"\0"),
        section(b"FAMI", b"Hades Mono\0"),
        section(b"WEIG", b"normal\0"),
        section(b"SLAN", b"normal\0"),
        section(b"PTSZ", struct.pack(">H", px)),
        section(b"MAXW", struct.pack(">H", max(g[1] for g in glyphs))),
        section(b"MAXH", struct.pack(">H", max(g[2] for g in glyphs))),
        section(b"ASCE", struct.pack(">H", ascent)),
        section(b"DESC", struct.pack(">H", descent)),
    ])
    if max(g[2] for g in glyphs) != cell_h:
        raise SystemExit("mono: the highest glyph is not the cell")
    write_pf2(path, head, glyphs)
    return name


def nothing_pf2(path):
    """The font NOTHING: every letter of ASCII, without a pixel and without width. (GRUB refuses a font that says that
    its largest letter is 0 wide or 0 high, or that has no ascent: 1 of each.)"""
    def section(tag, payload):
        return tag + struct.pack(">I", len(payload)) + payload

    one = struct.pack(">H", 1)
    write_pf2(path, b"".join([
        section(b"FILE", b"PFF2"), section(b"NAME", NOTHING.encode() + b"\0"), section(b"FAMI", b"Hades Nothing\0"),
        section(b"WEIG", b"normal\0"), section(b"SLAN", b"normal\0"), section(b"PTSZ", one), section(b"MAXW", one),
        section(b"MAXH", one), section(b"ASCE", one), section(b"DESC", one),
    ]), [(code, 0, 0, 0, 0, 0, b"") for code in range(32, 127)])


# ---- the plate of the chosen entry, and the points of the countdown

def plate(h, r, fill, alpha, border=0.0):
    """The three pieces of a plate as high as the row, with corners of the radius r: its left end, a column of its
    middle, which GRUB makes as wide as it has to be, and its right end. Only the three: GRUB leaves out the pieces
    that are not there, so the plate adds nothing above or below the row. border: the light of a line around it."""
    ss, W = 4, int(np.ceil(r))
    r = min(r, h / 2.0)
    out = []
    for mirror in (False, True):
        yy, xx = np.mgrid[0:h * ss, 0:W * ss].astype(np.float64) + 0.5
        xx, yy = xx / ss, yy / ss
        if mirror:
            xx = W - xx
        dist = np.hypot(np.clip(r - xx, 0, None), np.clip(np.abs(yy - h / 2.0) - (h / 2.0 - r), 0, None))
        a = (dist <= r) * np.where(dist > r - 1.5, max(border, alpha), alpha)
        a = a.astype(np.float64).reshape(h, ss, W, ss).mean(axis=(1, 3))
        out.append(rgba(a[..., None] * fill[None, None, :], a))
    # (the column next to a corner is the middle)
    return out[0], out[0][:, -1:].copy() if r <= W else out[0], out[1]


def tick(px, colour):
    """One point of the ring of the countdown: round, px across."""
    ss = 8
    y, x = np.mgrid[0:px * ss, 0:px * ss] + 0.5
    a = (np.hypot(x - px * ss / 2.0, y - px * ss / 2.0) <= px * ss / 2.0).astype(np.float64)
    a = a.reshape(px, ss, px, ss).mean(axis=(1, 3))
    return rgba(a[..., None] * colour[None, None, :], a)


def ring_place(W, H, d):
    """The eclipse and the ring around it, in the middle of what the column leaves free: centre x, y, the radius of the
    disc and of the ring, in pixels. On a screen narrower than 16:9 both are smaller, whole."""
    s, dy = geometry(W, H)
    end = (d["menu_x"] + d["menu_w"]) * s
    room = (W - end) / 2.0
    ring = min(d["ring_r"] * s, room - d["ring_room"] * s)
    return end + room, d["ring_y"] * s + dy, ring * d["disc_r"] / d["ring_r"], ring


def background(W, H, d, heading=None):
    """The picture behind the menu, in 8 bits: black where there is no light (an OLED panel stays off). The eclipse at
    the right, where the ring of the countdown goes around it, and the name over the column of the entries.
    heading: a picture of the heading, for a menu that cannot show one (write_bios)."""
    s, dy = geometry(W, H)
    img = np.zeros((H, W, 3))
    cx, cy, disc, _ = ring_place(W, H, d)
    B.mark_on(img, cx, cy, disc)
    wm = B.wide(int(round(330 * s)), int(round(92 * s)))
    x0, y0 = int(round((d["col_x"] + d["name_x"]) * s)), int(round(d["name_y"] * s + dy))
    part = img[y0:y0 + wm.shape[0], x0:x0 + wm.shape[1]]
    part[:] = part * (1 - wm[..., None]) + B.NAME_TOP[None, None, :] * wm[..., None] * 0.92
    if heading:
        words = np.asarray(Image.open(heading).convert("RGBA")).astype(np.float64) / 255.0
        x0, y0 = int(round(d["col_x"] * s)), int(round(d["head_y"] * s + dy))
        part = img[y0:y0 + words.shape[0], x0:x0 + words.shape[1]]
        words = words[:part.shape[0], :part.shape[1]]
        part[:] = part * (1 - words[..., 3:]) + words[..., :3] * words[..., 3:]
    return B.to8(img)


def boot_picture(W, H):
    """The picture of the start on a screen of WxH: what the init draws next on that screen, pixel for pixel. The init
    takes the splash screen of the height of the screen, or the one of 1080 lines where there is none of that height
    (load_splash), and ply-image "fit" (plymouth-lite-9000) makes it as large as fits with its own proportions, with
    the pixels that ply_image_resize() picks (the size is worked out in integers, the step in a C float), not at all
    where it fits as it is, and puts it in the middle of black (left and top halved down). Returns RGB in 8 bits, and
    the name of the picture it was made from."""
    name = "splash-%d.png" % H
    path = os.path.join(ARGS.splash, name)
    if not os.path.exists(path):
        name = "splash-1080.png"
        path = os.path.join(ARGS.splash, name)
    src = np.asarray(Image.open(path).convert("RGB"))
    h, w = src.shape[:2]
    if w * H > h * W:
        nw, nh = W, h * W // w
    else:
        nw, nh = w * H // h, H
    nw, nh = max(1, nw), max(1, nh)
    if (nw, nh) == (w, h):
        scaled = src
    else:
        sx, sy = np.float32(float(w) / nw), np.float32(float(h) / nh)
        xs = (np.arange(nw, dtype=np.float32) * sx).astype(np.int64)
        ys = (np.arange(nh, dtype=np.float32) * sy).astype(np.int64)
        scaled = src[ys][:, xs]
    out = np.zeros((H, W, 3), np.uint8)
    left, top = (W - nw) // 2, (H - nh) // 2
    out[top:top + nh, left:left + nw] = scaled
    return out, name


# The look, approved on 2026-12-22 for 3.0 as the one of every screen before the interface (it continues "Horizon", the
# one chosen on 2026-11-03): the name, a heading and the entries in two lines each at the left, the chosen one a white
# plate; at the right the eclipse, and around it the ring of the countdown. Sizes for 1080 lines.
LOOK = dict(menu_x=110, menu_y=388, menu_w=1010, row_h=124, row_gap=12, radius=36, row_pad=4,
            col_x=146, name_x=-10, name_y=152, head_y=284, head_w=974, head_h=80, hint_y=950, hint_w=974, hint_h=44,
            ring_y=540, ring_r=310, disc_r=236, ring_room=22, ticks=128, tick_px=5, says_gap=38, says_h=136, count_px=26)
# The rows of the menu of the systems of this computer: two lines each, as above, up to as many as there are entries
# above; one line each for more, seen six at a time; and the names written by GRUB itself (systems_themes)
LIST = dict(row_h=76, row_gap=8, rows=6, radius=26, title_px=34)


def count_size(s, d):
    """The size of the letters that GRUB writes itself, on a screen of scale s"""
    return max(16, int(round(d["count_px"] * s)))


def theme_fonts(s, d):
    """The fonts of a screen of the scale s: the names of the theme's (Jost) and the terminal's."""
    count_px = count_size(s, d)
    fname = "Jost Regular %d" % count_px
    pf2(fname, count_px, 400, os.path.join(ARGS.out, "fonts", "jost-%d.pf2" % count_px))
    return fname, mono_pf2(mono_px(s), os.path.join(ARGS.out, "fonts", "mono-%d.pf2" % mono_px(s)))


def theme_set(name, W, H, d):
    """The folder of one size of screen, but for what has writing in it; returns the names of its fonts: the theme's
    (Jost) and the terminal's."""
    s, dy = geometry(W, H)

    def px(key):
        return int(round(d[key] * s))

    def top(key):
        return int(round(d[key] * s + dy))

    save(name + "/background.png", background(W, H, d))
    row_h, gap, left, wide = px("row_h"), px("row_gap"), px("menu_x"), px("menu_w")
    # (the dark plate is for a GRUB without grub-9029, under the light writing)
    for style, pieces in (("select", plate(row_h, px("radius"), np.array([0.62, 0.66, 0.76]), 0.12, 0.34)),
                          ("focus", plate(row_h, px("radius"), FOCUS, 1.0))):
        for piece, pic in zip("wce", pieces):
            save("%s/%s_%s.png" % (name, style, piece), pic)
        edge = pieces[0].shape[1]
    iw = wide - 2 * edge
    boot, made_from = boot_picture(W, H)
    save(name + "/boot.png", boot)
    cx, cy, _, ring = ring_place(W, H, d)
    dot = max(3, px("tick_px"))
    # (the ring of GRUB goes through the middle of its points, half a point and a pixel inside of its component,
    # which is a square for it: the height is for the words under it)
    cw = 2 * int(round(ring + dot / 2.0 + 1))
    says = int(round(ring + d["says_gap"] * s))
    ch = 2 * (says + px("says_h"))
    cl, ct = int(round(cx - cw / 2.0)), int(round(cy - ch / 2.0))
    if ct < 0 or ct + ch > H or cl + cw > W or left + wide > cl + cw / 2.0 - ring:
        raise SystemExit("%s: the ring does not fit" % name)
    save(name + "/tick.png", tick(dot, LIGHT))
    fname, mname = theme_fonts(s, d)

    def picture(file, x, y, w, h):
        return ["+ image {", "  left = %d" % x, "  top = %d" % y, "  width = %d" % w, "  height = %d" % h,
                '  file = "%s"' % file, "}"]

    lines = [
        "# LibreELEC Hades: the boot menu on a screen of %dx%d (written by make-boot-theme.py)" % (W, H),
        "# hades-menu: scale=%.5f heading=%dx%d hint=%dx%d count=%dx%d says=%d pad=%d tick=%d" % (
            s, px("head_w"), px("head_h"), px("hint_w"), px("hint_h"), cw, ch, ch // 2 + says, px("row_pad"), dot),
        "# (the line above is for the program that draws the writing: hades-picture, src/menu.c)",
        'title-text: ""',
        'desktop-image: "background.png"',
        'desktop-color: "#000000"',
        'terminal-font: "%s"' % mname,
        "# (the terminal is the whole screen, and theme.cfg gives it boot.png as its background, the splash",
        "# screen of the system on this screen (%s): GRUB clears the terminal when an entry starts, and" % made_from,
        "# the screen is then that picture, not a black box over the menu; the editor of an entry and the",
        "# command line take the picture off while they are shown (grub-9002) and write with a monospaced font)",
        'terminal-left: "0"', 'terminal-top: "0"', 'terminal-width: "100%"', 'terminal-height: "100%"',
        'terminal-border: "0"',
    ]
    lines += picture("heading.png", px("col_x"), top("head_y"), px("head_w"), px("head_h"))
    lines += picture("hint.png", px("col_x"), top("hint_y"), px("hint_w"), px("hint_h"))
    lines += [
        "+ boot_menu {",
        "  left = %d" % left, "  top = %d" % top("menu_y"),
        "  width = %d" % wide, "  height = %d" % (len(ENTRIES) * (row_h + gap)),
        "  # (the title is in the picture of the entry: GRUB's own writing of it is transparent, and its letters",
        "  # have no width, which GRUB would add to the one of the menu)",
        '  item_font = "%s"' % NOTHING, '  selected_item_font = "%s"' % NOTHING,
        '  item_color = "#00000000"', '  selected_item_color = "#00000000"',
        "  icon_width = %d" % iw, "  icon_height = %d" % row_h,
        "  item_icon_space = 0", "  item_height = %d" % row_h, "  item_padding = 0",
        "  item_spacing = %d" % gap,
        '  selected_item_pixmap_style = "select_*.png"',
        "  # (the chosen entry: a white plate and the picture of the entry in dark, together or not at all;",
        "  # a GRUB without grub-9029 leaves both lines out and draws the plate above under the light one)",
        '  selected_item_icon_suffix = "-on"',
        '  selected_item_icon_pixmap_style = "focus_*.png"',
        "  scrollbar = false",
        "}",
        "+ circular_progress {",
        '  id = "__timeout__"', "  left = %d" % cl, "  top = %d" % ct, "  width = %d" % cw, "  height = %d" % ch,
        '  center_bitmap = "count.png"', '  tick_bitmap = "tick.png"',
        "  # (a circle of GRUB has 256 steps: the points are at every second one)",
        "  num_ticks = %d" % d["ticks"], "  ticks_disappear = true",
        "}",
    ]
    with open(os.path.join(ARGS.out, name, "theme.txt"), "w") as fh:
        fh.write("\n".join(lines) + "\n")
    systems_themes(name, s, lines, iw, edge + px("row_pad"), edge)
    return fname, mname


def systems_themes(name, s, lines, iw, start, edge):
    """The themes of the menu of the systems of this computer (usr/lib/libreelec/hades-systems-menu, which has the
    names of its entries drawn into EFI/BOOT/hades-systems when the menu is turned on), from the one of the boot menu:

      systems.txt       the names in pictures, two lines to a row: up to as many entries as the boot menu has
      systems-list.txt  the same with one line to a row, for more; what does not fit scrolls, with a bar that says so
      systems-text.txt  the names written by GRUB, one line to a row, where there are no pictures for this screen"""
    head = "# LibreELEC Hades: the menu of the systems of this computer (written by make-boot-theme.py)"
    row_h, gap, r = (int(round(LIST[k] * s)) for k in ("row_h", "row_gap", "radius"))
    for style, pieces in (("select-list", plate(row_h, r, np.array([0.62, 0.66, 0.76]), 0.12, 0.34)),
                          ("focus-list", plate(row_h, r, FOCUS, 1.0))):
        for piece, pic in zip("wce", pieces):
            save("%s/%s_%s.png" % (name, style, piece), pic)
        corner = pieces[0].shape[1]
    bar, away = max(3, int(round(6 * s))), int(round(14 * s))
    for piece, a in (("track", 0.16), ("thumb", 0.95)):
        col = np.zeros((1, bar, 4), np.uint8)
        col[..., :3] = np.rint(FOCUS * 255).astype(np.uint8)
        col[..., 3] = int(round(a * 255))
        save("%s/%s_c.png" % (name, piece), col)

    def put(out, key, value):
        # (of the menu: the pictures and the countdown have lines of the same name)
        i = out.index("+ boot_menu {")
        at = [k for k in range(i, out.index("}", i)) if out[k].startswith("  %s = " % key)]
        if len(at) != 1:
            raise SystemExit("systems: %d lines of %s in the theme" % (len(at), key))
        out[at[0]] = "  %s = %s" % (key, value)

    two = [head] + lines[1:]
    one = [head] + lines[1:]
    # (the writing starts where it does in the other menus, though the corners are smaller; the bar has a place of its
    # own at the right, which a list with nothing to scroll has as well)
    wide = iw + 2 * edge - 2 * corner - bar - away
    one[1] = one[1].replace(" pad=%d " % (start - edge), " pad=%d " % (start - corner))
    for key, value in (("height", LIST["rows"] * (row_h + gap)), ("icon_height", row_h), ("item_height", row_h),
                       ("item_spacing", gap), ("icon_width", wide), ("selected_item_pixmap_style", '"select-list_*.png"'),
                       ("selected_item_icon_pixmap_style", '"focus-list_*.png"'),
                       ("scrollbar", 'true\n  scrollbar_frame = "track_*.png"\n  scrollbar_thumb = "thumb_*.png"'
                                     '\n  scrollbar_width = %d\n  scrollbar_slice = "center"'
                                     '\n  scrollbar_left_pad = %d' % (bar, away))):
        put(one, key, value)
    text = list(one)
    size = min((abs(p - LIST["title_px"] * s), -p) for p in COUNT_SIZES)[1] * -1
    for key, value in (("item_color", '"#f7f6f2"'), ("selected_item_color", '"#0b0b0d"'),
                       ("item_font", '"Jost Regular %d"' % size), ("selected_item_font", '"Jost Regular %d"' % size),
                       ("icon_width", max(1, start - corner)),
                       ("selected_item_pixmap_style", '"focus-list_*.png"')):
        put(text, key, value)
    text = [head, "# (the names are written by GRUB, on the same plates)"] + \
        [l for l in text[1:] if not l.startswith(("  selected_item_icon_", "  # "))]
    for f, body in (("systems.txt", two), ("systems-list.txt", one), ("systems-text.txt", text)):
        with open(os.path.join(ARGS.out, name, f), "w") as fh:
            fh.write("\n".join(body) + "\n")


def write_words(names):
    """What has writing in it, in English, by the program that draws it (--writer): into a folder of its own first, so
    that a picture that is as it was stays as it is."""
    with tempfile.TemporaryDirectory() as tmp:
        for name in names:
            os.makedirs(os.path.join(tmp, "theme", name))
            shutil.copyfile(os.path.join(ARGS.out, name, "theme.txt"), os.path.join(tmp, "theme", name, "theme.txt"))
        said = subprocess.run([ARGS.writer, ARGS.kit, "menu", "en_gb", tmp + "/theme", tmp + "/theme"], check=True,
                              stdout=subprocess.PIPE, text=True).stdout
        if said != "drawn %d cut 0\n" % len(names):
            raise SystemExit("the words of the menu: " + said)
        for name in names:
            for sub in ("", "icons/"):
                for f in sorted(os.listdir(os.path.join(tmp, "theme", name, sub))):
                    if f.endswith(".png"):
                        save("%s/%s%s" % (name, sub, f), np.asarray(Image.open(os.path.join(tmp, "theme", name, sub, f))))


# The menu of syslinux on a BIOS computer: vesamenu.c32 at 1024x768, the mode that the VESA BIOS of every
# graphics card has. It writes with the font of the card (8 by 16 pixels: a cell of 8 pixels has no room for
# Jost, and there is one alphabet, so it is in English), the entries in the column of the GRUB menu, and under them the
# line of the chosen entry (TEXT HELP in syslinux.cfg). The heading is in the picture behind it. In vesamenu the row of
# the help is shifted by VSHIFT and its last row is not (menumain.c: HELPMSG_ROW, HELPMSGEND_ROW), so the last row is
# given as it is on the screen.
BIOS_VSHIFT = 14      # the first entry on row 4 + 14 = 18: 288 pixels, where the GRUB menu starts
BIOS_HSHIFT = 9       # its text in column 12: 96 pixels, under the heading
BIOS_HELP_ROW = 23    # on the screen; the menu has four rows, 18 to 21


def write_bios(d):
    W, H = 1024, 768
    look = dict(d)
    look["col_x"] = 8 * (BIOS_HSHIFT + 3) / geometry(W, H)[0]
    save("bios-1024x768.png", background(W, H, look, os.path.join(ARGS.out, "1024x768", "heading.png")), out=ARGS.bios_out)
    lines = [
        "# LibreELEC Hades: the look of the boot menu on a BIOS computer (vesamenu.c32; written by",
        "# packages/tools/grub/theme/src/make-boot-theme.py). syslinux.cfg includes it; without it, or",
        "# without a mode of 1024x768, the menu is the text that syslinux.cfg writes.",
        "PATH /hades/",
        "UI vesamenu.c32",
        "MENU RESOLUTION 1024 768",
        "MENU BACKGROUND /hades/bios-1024x768.png",
        "MENU TITLE",
        "MENU WIDTH 64",
        "MENU MARGIN 0",
        "MENU ROWS 4",
        "MENU VSHIFT %d" % BIOS_VSHIFT,
        "MENU HSHIFT %d" % BIOS_HSHIFT,
        "MENU HELPMSGROW %d" % (BIOS_HELP_ROW - BIOS_VSHIFT),
        "MENU HELPMSGENDROW %d" % BIOS_HELP_ROW,
        "MENU TIMEOUTROW %d" % (BIOS_HELP_ROW + 3 - BIOS_VSHIFT),
        "MENU TABMSGROW %d" % (BIOS_HELP_ROW + 6 - BIOS_VSHIFT),
        "MENU CMDLINEROW %d" % (BIOS_HELP_ROW + 6 - BIOS_VSHIFT),
        "MENU TABMSG Choose with the arrows and press Enter",
        "MENU AUTOBOOT Starts automatically in # s",
        "MENU COLOR screen 0 #00000000 #00000000 none",
        "MENU COLOR border 0 #00000000 #00000000 none",
        "MENU COLOR title 0 #00000000 #00000000 none",
        "MENU COLOR unsel 0 #fff7f6f2 #00000000 none",
        "MENU COLOR hotkey 0 #fff7f6f2 #00000000 none",
        "MENU COLOR sel 0 #ff0b0b0d #fff7f6f2 none",
        "MENU COLOR hotsel 0 #ff0b0b0d #fff7f6f2 none",
        "MENU COLOR help 0 #ffc3c7d1 #00000000 none",
        "MENU COLOR timeout_msg 0 #ffc3c7d1 #00000000 none",
        "MENU COLOR timeout 0 #ffffdeb3 #00000000 none",
        "MENU COLOR tabmsg 0 #ff7d818c #00000000 none",
    ]
    with open(os.path.join(ARGS.bios_out, "menu.cfg"), "w") as fh:
        fh.write("\n".join(lines) + "\n")


def write_cfg(made):
    """theme.cfg, which grub.cfg reads.

    First the terminal is taken in the mode that the firmware is in (gfxmode=auto keeps it: efi_gop.c),
    and if that mode has a theme, that is the menu: nothing switches. With one exception, gfxmode_auto
    (grub-9034): a firmware that stays in 1024x768 on a wide screen would have the menu and the picture of
    the start after it stretched, so there GRUB takes the best of INSTEAD that the firmware offers and
    that the EDID of the screen has room for; without an EDID it keeps the mode. Only where the mode has no theme are the
    three modes of FALLBACK asked for; and where the terminal did not get one of them either, it goes
    back to the console: the text menu, in the mode of the firmware, as before. The mode is the one that
    the terminal says it got (gfxterm_mode, grub-9000; a GRUB that does not say it gets the text menu).
    Every entry of grub.cfg starts with "terminal_output console", which gives the screen back to the
    mode that the firmware had where GRUB switched it to one of FALLBACK (grub_video_gop_fini), so that the
    kernel starts in the mode it started in before; the mode of gfxmode_auto stays, for the picture of the
    start; where nothing was switched it leaves the screen as it is
    (the console of the firmware writes nothing until it has text to write: term/efi/console.c), and an
    error of an entry is written there, on the picture, as before.

    Where a theme is used, the picture of the start is the background of its terminal (background_image),
    named in start_picture (and start_picture_mode), and quiet_start is set (grub-9001): when an entry starts, by a key or when the wait runs out, GRUB
    clears the terminal, which the theme makes the whole screen, and the screen is that picture. It is
    the user's own oemsplash where the boot partition has one, found as the init finds it (load_splash)
    and stretched over the screen as the init stretches it; or else boot.png of the set. Where it cannot
    be loaded, quiet_start is not set: the entries start as before. The editor of an entry and the command
    line take the picture off while they are shown and put it back when the menu returns (grub-9002), so
    that their text stands on black, written with Hades Mono (the terminal-font of the theme).

    The fonts are loaded from hades_fonts: with Secure Boot GRUB is locked down (lockdown=y) and refuses a
    font from a disk (the shim_lock verifier, grub-core/kern/efi/sb.c), so it takes them from the memdisk
    that packages/tools/grub puts into bootx64.efi, the same files; otherwise from the boot partition, as
    before. A GRUB without that memdisk, locked down, loads none: the text menu, as before.

    What has writing in it is in English in the theme. The system draws the same in the language of the person into
    EFI/BOOT/hades-lang (the init, hades_menu_lang), with the file ready as its last step, and a theme.txt of the same
    look that takes the other pictures from here: used where it is complete and has the mode of the screen. Its pictures
    are pictures: GRUB locked down lets them through as it does the ones of the theme.

    Nothing of this is done where the boot partition has the file hades-text, which the setting of the
    text-only menu puts there: the menu is then written by the console of the firmware, which writes on every screen
    of the computer, for one where the drawn menu is not seen."""
    lines = [
        "# LibreELEC Hades: the look of the boot menu (packages/tools/grub/theme, written by",
        "# make-boot-theme.py). A theme is used only in the mode it is drawn for, and the mode of the",
        "# firmware is kept where it has one.",
        "# An update on trial whose kernel has not got to its init yet (hades_trial_grub of the init): counted here,",
        "# before anything is drawn, and at the fourth start the version before comes back.",
        'if [ -f "${prefix}/hades-trial/trial.cfg" ]; then source "${prefix}/hades-trial/trial.cfg"; fi',
        "# The fonts: GRUB started with Secure Boot is locked down and loads a font only from inside its",
        "# own program (the memdisk of bootx64.efi, packages/tools/grub); otherwise the ones here.",
        'if [ "${lockdown}" = "y" ]; then',
        '  set hades_fonts="(memdisk)/fonts"',
        "else",
        '  set hades_fonts="${prefix}/hades/fonts"',
        "fi",
    ]
    fonts = []
    for _, _, _, (fname, _) in made:
        f = "jost-%s.pf2" % fname.split()[-1]
        if f not in fonts:
            fonts.append(f)
    for _, _, _, (_, mname) in made:
        f = "mono-%s.pf2" % mname.split()[-1]
        if f not in fonts:
            fonts.append(f)

    def pick(indent, sets):
        out = []
        for i, (name, W, H, _) in enumerate(sets):
            out.append('%s%s [ "${gfxterm_mode}" = "%dx%d" ]; then' % (indent, "if" if i == 0 else "elif", W, H))
            out.append('%s  set theme="${prefix}/hades/%s/theme.txt"' % (indent, name))
            out.append('%s  set hades_boot="${prefix}/hades/%s/boot.png"' % (indent, name))
            out.append('%s  set hades_lines="%d"' % (indent, H))
        return out

    start = len(lines)
    lines.append('if loadfont "${hades_fonts}/%s"; then' % fonts[0])
    lines += ['  loadfont "${hades_fonts}/%s"' % f for f in fonts[1:]]
    # (a GRUB of before that Secure Boot keeps has not this one in its memdisk: it draws the rows a little wider)
    lines += ['  if [ -f "${hades_fonts}/nothing.pf2" ]; then', '    loadfont "${hades_fonts}/nothing.pf2"', "  fi"]
    # (the terminal writes with the font that gfxterm_font names, or else with the last one loaded,
    # here the largest: with it the terminal does not start, "glyphs too large to fit on screen"
    # (gfxterm.c), measured in QEMU. The smallest one, which fits every mode of the list: of the terminal's own
    # font, Hades Mono, which the theme of each mode names as well (terminal-font).)
    smallest = min((int(m.split()[-1]), m) for _, _, _, (_, m) in made)[1]
    lines += ['  set gfxterm_font="%s"' % smallest,
              '  set gfxmode_auto="%s"' % ",".join("%dx%d" % m for m in INSTEAD),
              "  set gfxmode=auto", "  if terminal_output gfxterm; then"]
    lines += pick("    ", made)
    lines += ["    fi", "  fi", '  if [ -z "${theme}" ]; then', "    terminal_output console",
              "    set gfxmode=%s" % ",".join("%dx%d" % m for m in FALLBACK),
              "    if terminal_output gfxterm; then"]
    lines += pick("      ", [m for m in made if (m[1], m[2]) in FALLBACK])
    lines += ["      else", "        terminal_output console", "      fi", "    fi", "  fi", "fi"]
    lines[start:] = ["# (not where the text-only menu was asked for: hades-text, see make-boot-theme.py)",
                     'if [ ! -f "/hades-text" ]; then'] + ["  " + l for l in lines[start:]] + ["fi"]
    # (GRUB's script has no && in a condition: the ifs are nested. A test of a file without a device is a
    # test of the boot partition, the root that GRUB was started from.)
    lines += [
        "# The same in the language of the person, where the system has drawn it (the init, hades_menu_lang)",
        'if [ -n "${theme}" ]; then',
        '  if [ -f "${prefix}/hades-lang/ready" ]; then',
        '    if [ -f "${prefix}/hades-lang/${gfxterm_mode}/theme.txt" ]; then',
        '      set theme="${prefix}/hades-lang/${gfxterm_mode}/theme.txt"',
        "    fi",
        "  fi",
        "fi",
        "# The picture of the start, the background of the terminal (see make-boot-theme.py: write_cfg)",
        'if [ -n "${theme}" ]; then',
        '  if [ -f "/oemsplash-${hades_lines}.png" ]; then',
        '    set hades_start="/oemsplash-${hades_lines}.png"',
        '  elif [ -f "/oemsplash-1080.png" ]; then',
        '    set hades_start="/oemsplash-1080.png"',
        '  elif [ -f "/oemsplash.png" ]; then',
        '    set hades_start="/oemsplash.png"',
        "  fi",
        '  if [ -n "${hades_start}" ]; then',
        '    if background_image "${hades_start}"; then',
        "      set quiet_start=1",
        '      set start_picture="${hades_start}"',
        "    fi",
        "  fi",
        '  if [ "${quiet_start}" != "1" ]; then',
        '    if background_image -m normal "${hades_boot}"; then',
        "      set quiet_start=1",
        '      set start_picture="${hades_boot}"',
        "      set start_picture_mode=normal",
        "    fi",
        "  fi",
        "fi",
    ]
    with open(os.path.join(ARGS.out, "theme.cfg"), "w") as fh:
        fh.write("\n".join(lines) + "\n")


def main():
    global ARGS, B
    p = argparse.ArgumentParser()
    p.add_argument("--jost", required=True)
    p.add_argument("--brand", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--bios-out", help="the folder of the BIOS menu (syslinux)")
    p.add_argument("--splash",
                   help="the splash screens of the system (distributions/LibreELEC/splash), for boot.png")
    p.add_argument("--zopflipng", help="zopflipng, to make every picture smaller without changing a pixel")
    p.add_argument("--mono", required=True,
                   help="LiberationMono-Regular.ttf of liberation-fonts-ttf (packages/x11/font), for the terminal's font")
    p.add_argument("--mono-licence", required=True, help="the LICENSE of that package, which goes with the font")
    p.add_argument("--writer",
                   help="the program that draws what has writing in it, built for this computer: screens-test, of "
                        "packages/sysutils/hades-picture/src (tools/regress/boot, stage screens, builds it)")
    p.add_argument("--kit", help="its typefaces and texts (packages/sysutils/hades-picture)")
    p.add_argument("--only-fonts", action="store_true",
                   help="nothing but the folder fonts (tools/regress/boot, stage bootfonts): the other pictures are the "
                        "slow part")
    ARGS = p.parse_args()
    if not ARGS.only_fonts and not (ARGS.bios_out and ARGS.splash and ARGS.writer and ARGS.kit):
        p.error("--bios-out, --splash, --writer and --kit are needed for the whole theme")
    B = load_brand(ARGS.brand, ARGS.jost)
    d = LOOK
    COUNT_SIZES.extend(sorted({count_size(geometry(W, H)[0], d) for W, H in SETS}))
    made = []
    for W, H in SETS:
        name = "%dx%d" % (W, H)
        made.append((name, W, H, theme_fonts(geometry(W, H)[0], d) if ARGS.only_fonts else theme_set(name, W, H, d)))
    nothing_pf2(os.path.join(ARGS.out, "fonts", "nothing.pf2"))
    if not ARGS.only_fonts:
        write_words([name for name, _, _, _ in made])
        write_cfg(made)
        write_bios(d)
    shutil.copyfile(os.path.join(os.path.dirname(os.path.abspath(ARGS.jost)), "OFL.txt"),
                    os.path.join(ARGS.out, "fonts", "OFL.txt"))
    shutil.copyfile(ARGS.mono_licence, os.path.join(ARGS.out, "fonts", "mono-LICENSE.txt"))
    for root, _, files in sorted(os.walk(ARGS.out)):
        for f in sorted(files):
            path = os.path.join(root, f)
            print("%-40s %8d bytes" % (os.path.relpath(path, ARGS.out), os.path.getsize(path)))


if __name__ == "__main__":
    main()
