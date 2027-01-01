# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Measure the shipped outlines independently of their generator."""

import math
import unittest
from pathlib import Path
from xml.etree import ElementTree as ET

from PIL import Image, ImageChops


OVERLAY = Path(__file__).resolve().parents[1] / "overlay"


class Outlines(unittest.TestCase):
    def check_outline(self, name, side, radius, thickness, border):
        # The center of the circular arc is the same for the inner and outer contours.
        # Distance from that center also describes the straight stroke beyond the corner.
        with Image.open(OVERLAY / "media" / "hades" / name) as image:
            self.assertEqual(image.mode, "RGBA")
            self.assertEqual(image.size, (side, side))
            self.assertLess(2 * border, side)
            self.assertGreaterEqual(border, radius)
            for y in range(side):
                for x in range(side):
                    dx = max(0, radius - min(x + 0.5, side - x - 0.5))
                    dy = max(0, radius - min(y + 0.5, side - y - 0.5))
                    distance = math.hypot(dx, dy)
                    # One pixel of coverage falls off on either side of the band.
                    coverage = min(1.0, radius + 0.5 - distance, distance + 0.5 - (radius - thickness))
                    expected = round(255 * max(0.0, coverage))
                    red, green, blue, alpha = image.getpixel((x, y))
                    self.assertEqual((red, green, blue), (255, 255, 255))
                    self.assertLessEqual(abs(expected - alpha), 1, (name, x, y, expected, alpha))

        refs = [tag for xml in (OVERLAY / "xml").glob("*.xml")
                for tag in ET.parse(xml).iter() if tag.text == "hades/" + name]
        self.assertTrue(refs)
        self.assertEqual({tag.get("border") for tag in refs}, {str(border)})

    def test_panel_edge(self):
        with Image.open(OVERLAY / "media/hades/sheet.png") as image:
            self.assertEqual(image.mode, "RGBA")
            self.assertEqual(image.size, (80, 80))
            for y in range(80):
                for x in range(80):
                    dx = max(0, abs(x - 39.5) - 6)
                    dy = max(0, abs(y - 39.5) - 6)
                    depth = 34 - math.hypot(dx, dy)
                    mix = 0.09 * min(1.0, max(0.0, 2 - depth))
                    expected = [round(base + (255 - base) * mix) for base in (21, 23, 28)]
                    expected.append(round(255 * min(1.0, max(0.0, depth + 0.5))))
                    self.assertEqual(image.getpixel((x, y)), tuple(expected), (x, y))

    def test_panel_margin(self):
        with Image.open(OVERLAY / "media/hades/sheet-inset.png") as inset, \
                Image.open(OVERLAY / "media/hades/sheet.png") as panel:
            self.assertEqual(inset.size, (160, 160))
            self.assertEqual(inset.mode, "RGBA")
            self.assertEqual(inset.getchannel("A").getbbox(), (40, 40, 120, 120))
            self.assertEqual(inset.crop((40, 40, 120, 120)).tobytes(), panel.tobytes())

    def test_slider_handles(self):
        for name, center in (("knob", (255, 255, 255)), ("knob-held", (255, 222, 179))):
            with self.subTest(name=name), Image.open(OVERLAY / f"media/hades/{name}.png") as image:
                self.assertEqual(image.mode, "RGBA")
                self.assertEqual(image.size, (28, 28))
                for y in range(28):
                    for x in range(28):
                        radius = math.hypot(x - 13.5, y - 13.5)
                        mix = min(1.0, max(0.0, 10.5 - radius))
                        expected = [round(a + (b - a) * mix) for a, b in zip((11, 11, 13), center)]
                        expected.append(round(255 * min(1.0, max(0.0, 14.5 - radius))))
                        self.assertEqual(image.getpixel((x, y)), tuple(expected), (x, y))

    def check_plot_inputs(self, home, xml):
        # Match the measured pixels to the visible text and the lighter veil over video.
        self.assertEqual(xml.findtext("./include[@name='HadesWidePlotWidth']/width"), "940")
        self.assertEqual(xml.findtext("./include[@name='HadesUpperHero']/top"), "20%")
        self.assertEqual(xml.findtext("./include[@name='HadesLowerHero']/top"), "80")
        section = home.find(".//control[@id='28100']")
        veils = [node for node in section.findall("control") if node.findtext("visible") == "Player.HasMedia"
                 and node.findtext("texture") == "hades/veil.png"]
        self.assertEqual(len(veils), 1)
        self.assertEqual(veils[0].get("type"), "image")
        self.assertEqual(veils[0].find("texture").get("colordiffuse"), "BEFFFFFF")
        self.assertEqual([veils[0].findtext(t) for t in ("left", "top", "width", "height")],
                         ["0", "0", "100%", "100%"])
        shade = xml.find("./include[@name='HadesPlotShade']/definition/control/texture")
        self.assertEqual(shade.get("colordiffuse", "FFFFFFFF"), "FFFFFFFF")
        plots = [n for n in section.iter("control") if ".ListItem.Plot]" in n.findtext("label", "")]
        self.assertEqual(len(plots), 3)
        parents = {child: node for node in section.iter("control") for child in node.findall("control")}
        for plot in plots:
            group = parents[plot]
            if group.findtext("left") == "0":
                self.assertEqual(group.findtext("top"), "0")
                group = parents[group]
            self.assertEqual(group.findtext("left"), "96")
            self.assertEqual([(n.text, n.get("condition")) for n in group.findall("include")
                              if n.text in ("HadesUpperHero", "HadesLowerHero")],
                             [("HadesUpperHero", "!Skin.HasSetting(hades_lower_menu)"),
                              ("HadesLowerHero", "Skin.HasSetting(hades_lower_menu)")])
            self.assertEqual([plot.findtext(t) for t in ("left", "top")], ["3", "225"])
            self.assertIn(plot.findtext("height"), ("86", "158"))
            self.assertEqual([n.get("condition") for n in plot.findall("include") if n.text == "HadesWidePlotWidth"],
                             ["Skin.HasSetting(hades_wide_plot)"])

    def test_wide_plot(self):
        xml = ET.parse(OVERLAY / "xml/Includes_Home.xml")
        shade = xml.find("./include[@name='HadesPlotShade']/definition/control")
        self.assertEqual(shade.findtext("texture"), "hades/plot-veil.png")
        self.assertEqual([shade.findtext(t) for t in ("left", "top", "width", "height")],
                         ["-96", "0", "1600", "496"])
        self.assertEqual(shade.findtext("visible"), "!Skin.HasSetting(hades_hide_home_plot) + "
                         "$PARAM[ready] + !String.IsEmpty(Container($PARAM[list_id]).ListItem.Plot)")
        home = ET.parse(OVERLAY / "xml/Home.xml")
        self.check_plot_inputs(home, xml)
        self.assertEqual([node.findtext("textcolor") for node in home.iter("control")
                          if ".ListItem.Plot]" in node.findtext("label", "")], ["FFE4E3E2"] * 3)
        with Image.open(OVERLAY / "media/hades/veil.png") as base, \
                Image.open(OVERLAY / "media/hades/plot-veil.png") as extra:
            self.assertEqual(extra.getextrema()[:3], ((0, 0),) * 3)
            resize = Image.Resampling.BILINEAR
            backdrop = base.getchannel("A").resize((1920, 1080), resize)
            layer = extra.getchannel("A").resize((1600, 496), resize)
        self.assertEqual(layer.getpixel((1039, 495)), 0)
        self.assertEqual(layer.getpixel((1599, 305)), 0)
        self.assertEqual(layer.getpixel((1039, 2)), 0)

        def linear(level):
            return ((level / 255 + 0.055) / 1.055) ** 2.4

        # An all-white frame under the lighter video veil is the worst case.
        text = sum(c * linear(v) for c, v in zip((0.2126, 0.7152, 0.0722), (228, 227, 226)))
        for top in (80, 216):
            region = (99, top + 225, 1039, top + 383)
            mask = backdrop.crop(region).point(lambda a: 255 - a * 190 // 255)
            light = layer.crop((99, 225, 1039, 383)).point(lambda a: 255 - a)
            brightest = ImageChops.multiply(mask, light).getextrema()[1]
            self.assertGreaterEqual((text + 0.05) / (linear(brightest) + 0.05), 4.5)
            self.assertLess((text + 0.05) / (linear(mask.getextrema()[1]) + 0.05), 4.5)

    def test_badge(self):
        self.check_outline("badge.png", 28, 10, 1.7, 12)

    def test_leaderboard(self):
        self.check_outline("ring25.png", 58, 25, 4, 25)
        games = ET.parse(OVERLAY / "xml/Includes_Games.xml")
        layout = games.find("./include[@name='GameDialogLeaderboardEntries']//focusedlayout")
        self.assertEqual(layout.attrib, {"width": "1120", "height": "52"})
        images = layout.findall("control[@type='image']")
        self.assertEqual(len(images), 2)
        for control, name in zip(images, ("r25", "ring25")):
            self.assertEqual(control.findtext("texture"), f"hades/{name}.png")
            self.assertEqual(control.find("texture").get("border"), "25")
            self.assertEqual((control.findtext("width"), control.findtext("height"),
                              control.findtext("top")), ("1120", "50", "1"))

    def test_pills(self):
        dialogs = ET.parse(OVERLAY / "xml/Includes_DialogSelect.xml")
        button = dialogs.find("./include[@name='HadesPickAction']/definition/control")
        self.assertEqual(button.findtext("height"), "64")
        for tag in ("texturefocus", "texturenofocus"):
            self.assertEqual(button.findtext(tag), "hades/r32.png")
            self.assertEqual(button.find(tag).get("border"), "32")
        for radius in (25, 32):
            with self.subTest(radius=radius), Image.open(OVERLAY / f"media/hades/r{radius}.png") as image:
                self.assertEqual(image.size, (2 * radius + 8,) * 2)
                # Each center strip stretches freely without smearing a corner.
                alpha = image.getchannel("A")
                self.assertEqual(alpha.crop((radius, 0, radius + 8, image.height)).getextrema(), (255, 255))
                self.assertEqual(alpha.crop((0, radius, image.width, radius + 8)).getextrema(), (255, 255))
                self.assertEqual(alpha.getpixel((0, 0)), 0)
                self.assertLess(alpha.getpixel((radius - 7, 0)), 255)

    def test_focus(self):
        self.check_outline("ring.png", 72, 28, 4, 28)


if __name__ == "__main__":
    unittest.main()
