#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Makes the fonts of the window of the installer (look/*.ttf) from Jost, the typeface of the build
# (packages/mediacenter/kodi/brand/src/Jost-VariableFont_wght.ttf, SIL Open Font License 1.1, look/OFL.txt).
#
#   make-fonts.py --jost <Jost variable .ttf> --out look
#
# Windows draws the text of a window with GDI, which knows a weight of a font by the name of its family: a
# variable font shows only one of its weights there. So each weight that the window uses is a font of its
# own, with a name of its own ("Hades Jost Medium"), which cannot be taken for a Jost that the PC has
# installed either. The drawing of the letters is that of Jost at that weight, unchanged. The tables that
# GDI does not read (layout features) are left out, and the light one, which only draws the percentage of
# the progress, has the digits alone. Needs fontTools. The result is the same bytes on every run.
import argparse
import hashlib
import os

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

FONTS = (("jost-digits.ttf", 300, "Hades Jost Light", "0123456789%., \u00a0\u202f"),
         ("jost-regular.ttf", 400, "Hades Jost", None),
         ("jost-medium.ttf", 500, "Hades Jost Medium", None),
         ("jost-semibold.ttf", 600, "Hades Jost SemiBold", None))
DROP = ("DSIG", "STAT", "GSUB", "GPOS", "GDEF", "HVAR", "avar")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--jost", required=True)
    p.add_argument("--out", required=True)
    a = p.parse_args()
    for name, weight, family, only in FONTS:
        font = TTFont(a.jost, recalcTimestamp=False)
        chars = sorted(font.getBestCmap()) if only is None else [ord(c) for c in only]
        font = instancer.instantiateVariableFont(font, {"wght": weight})
        options = subset.Options()
        options.drop_tables += list(DROP)
        options.layout_features = []
        options.name_IDs = ["*"]
        options.notdef_outline = True
        options.hinting = True
        cut = subset.Subsetter(options)
        cut.populate(unicodes=chars)
        cut.subset(font)
        names = font["name"]
        names.names = [r for r in names.names if r.nameID in (0, 13, 14)]
        for i, text in ((1, family), (2, "Regular"), (3, family + ", made for LibreELEC Hades from Jost"), (4, family),
                        (5, "Version 3.710"), (6, family.replace(" ", ""))):
            names.setName(text, i, 3, 1, 0x409)
        # each is the plain face of its own family: Windows is asked for the family, never to embolden it
        font["OS/2"].usWeightClass = 400
        font["OS/2"].fsSelection = (font["OS/2"].fsSelection & ~0x21) | 0x40
        font["head"].macStyle = 0
        path = os.path.join(a.out, name)
        font.save(path, reorderTables=True)
        data = open(path, "rb").read()
        print("%s %d bytes, %d characters, sha256 %s" % (path, len(data), len(font.getBestCmap()), hashlib.sha256(data).hexdigest()))


if __name__ == "__main__":
    main()
