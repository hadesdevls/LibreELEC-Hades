# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Exercise both host tools on staged inputs without modifying either input."""

import argparse
import copy
import hashlib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from xml.etree import ElementTree as ET

PACKAGE = Path(__file__).resolve().parents[1]
KODI = PACKAGE.parent / "kodi"
BRAND = KODI / "brand"
REGISTER = KODI / "scripts/optional-hades-skin.py"
STAGE = PACKAGE / "stage.py"
ENTRY = b'  <addon optional="true">skin.hades</addon>\n'
DISC_COMMENTARY = "string.isempty(player.process(disccommentary))"
BRAND_FILES = {
    "fonts/Jost-VariableFont_wght.ttf": "src/Jost-VariableFont_wght.ttf",
    "fonts/Jost-OFL.txt": "src/OFL.txt",
    "resources/hades.png": "icon256x256.png",
}


def check(ok, detail):
    if not ok:
        raise AssertionError(detail)


def rejected(test):
    try:
        test()
    except AssertionError:
        return
    raise AssertionError("a fault was not found")


def invoke(tool, *args, failure=None):
    result = subprocess.run([sys.executable, "-I", "-B", tool, *args],
                            stdin=subprocess.DEVNULL, capture_output=True, timeout=60)
    if failure is None:
        check(result.returncode == 0, result.stderr.decode())
    else:
        check(result.returncode != 0 and failure.encode() in result.stderr,
              (failure, result.returncode, result.stderr))
    return result.stdout


def hashes(root):
    paths = {}
    for path in root.rglob("*"):
        check(not path.is_symlink(), path)
        if path.is_file():
            paths[path.relative_to(root).as_posix()] = hashlib.sha256(path.read_bytes()).digest()
    return paths


def check_stream_navigation(xml, parts, choices):
    dialogs = ET.parse(xml / "Includes_DialogSelect.xml")

    def links(node, key):
        return [(event.get("condition"), event.text) for event in node.findall(key)]

    # Kodi skips hidden controls in the direction of travel. A fixed target
    # of 3 walks past the hidden simple list and misses the detailed list.
    active = [(f"Control.IsVisible({i})", str(i)) for i in (3, 6)]
    for kind in ("Audio", "Subtitle", "Video"):
        layout = dialogs.find(f"./include[@name='VideoDialogSelect{kind}Layout']")
        buttons = layout.find(".//control[@id='9001']")
        scroll = layout.find(".//control[@id='61']")
        check(links(buttons, "onright") == links(scroll, "onleft") == active,
              f"{kind} return to active list")
        check(links(buttons, "onleft") == [(None, "61")] and
              links(scroll, "onright") == [(None, "9001")], f"{kind} scrollbar")
        for i in (3, 6):
            listing = layout.find(f".//control[@id='{i}']")
            check(links(listing, "onleft") == [(None, "9001")] and
                  links(listing, "onright") == [(None, "61")], f"{kind} list {i}")
        check(not layout.findall(".//onback") and
              buttons.find("include/param[@name='id'][@value='7']") is not None,
              f"{kind} native Back and Cancel")

    # Keep the three status rows. Offer player information in place of
    # the disabled video picker only when none of the streams can change.
    rows = choices.findall("control")
    check(not choices.findall(".//onback") and
          [row.get("id") for row in rows] == ["22106", "22105", "22110", "22111"],
          "stream status rows")
    subs, audio, video, info = rows
    guards = [row.findtext("enable") for row in (subs, audio, video)]
    check(guards[2] == "Integer.IsGreater(VideoPlayer.VideoStreamCount,1)" and
          links(video, "onclick") == [(None, "DialogSelectVideo")], "video selector")
    check(parts.findtext("./expression[@name='HadesStreamChoice']") == " | ".join(guards) and
          video.findtext("visible") == "$EXP[HadesStreamChoice]" and
          info.findtext("visible") == "!$EXP[HadesStreamChoice]" and info.find("enable") is None and
          info.findtext("label") == "$LOCALIZE[31597]" and
          info.findtext("label2") == video.findtext("label2") == "$VAR[HadesStreamVideo]" and
          links(info, "onclick") == [(None, "Dialog.Close(1101)"),
                                      (None, "ActivateWindow(playerprocessinfo)")],
          "stream status without choices")
    summary = parts.find("./variable[@name='HadesStreamAudio']")
    check(audio.findtext("label2") == "$VAR[HadesStreamAudio]" and summary is not None and
          summary.find("value").get("condition") == "Integer.IsGreater(VideoPlayer.AudioStreamCount,0)" and
          summary.findtext("value[2]") == "[B]$LOCALIZE[36623][/B]", "silent audio row")
    hint = parts.find("./variable[@name='HadesTrackHint']")
    combined = [v for v in hint.findall("value") if "Control.HasFocus(70046)" in v.get("condition", "")]
    check(combined and combined[0].get("condition") ==
          "Control.HasFocus(70046) + VideoPlayer.HasSubtitles + !Integer.IsGreater(VideoPlayer.AudioStreamCount,0)" and
          combined[0].text == "$LOCALIZE[287] $VAR[HadesOvSubtitlesVar]", "subtitle hint without audio")


def check_playback(skin):
    xml = skin / "xml"
    osd = ET.parse(xml / "VideoOSD.xml")
    seek = ET.parse(xml / "DialogSeekBar.xml")
    pause = ET.parse(xml / "Custom_1109_TopBarOverlay.xml")
    cues = ET.parse(xml / "VideoOSDBookmarks.xml")
    parts = ET.parse(xml / "Includes_HadesPlayback.xml")
    choices = ET.parse(xml / "Includes_SettingsDialog.xml").find(
        "./include[@name='SettingsDialogStreamSelectionContent']")

    def widget(tree, number):
        hits = tree.findall(f".//control[@id='{number}']")
        check(len(hits) == 1, f"one playback control {number}")
        return hits[0]

    def actions(node, event="onclick"):
        return [(n.get("condition"), n.text) for n in node.findall(event)]

    def part(name):
        result = parts.find(f"./include[@name='{name}']")
        check(result is not None, name)
        return result

    # Keep the complete stream selector. A shortcut is useful only where the
    # same choice is possible there, including turning subtitles off.
    check(widget(osd, 698).findtext("visible") == "Player.PauseEnabled | Control.HasFocus(602)" and
          widget(osd, 602).findtext("enable") == "Player.PauseEnabled", "release disabled pause")
    check(osd.findtext("defaultcontrol") == "70046" and
          osd.find("defaultcontrol").get("always") == "true" and
          not widget(osd, 70046).findall("visible") and not widget(osd, 70046).findall("enable") and
          actions(osd, "onload") == [("Player.PauseEnabled", "SetFocus(602)"),
                                    ("!Player.PauseEnabled", "SetFocus(603)")],
          "initial playback focus and fallback when tracks disappear")
    check(widget(osd, 70046).findtext("onclick") ==
          "SetProperty(settingsdialog_content,streamselection,home)" and
          actions(widget(osd, 70046))[-1] == (None, "ActivateWindow(1101)"), "stream selector")
    for button, original, action, available in (
            (70058, 22105, "DialogSelectAudio", "Integer.IsGreater(VideoPlayer.AudioStreamCount,1)"),
            (70059, 22106, "DialogSelectSubtitle", "VideoPlayer.HasSubtitles")):
        shortcut, menu = widget(osd, button), widget(choices, original)
        check(actions(shortcut) == actions(menu) == [(None, action)], f"direct {action}")
        check(shortcut.findtext("visible") == menu.findtext("enable") == available,
              f"availability of {action}")
        title = shortcut.find("include/param[@name='label']")
        check(title is not None and title.get("value") == menu.findtext("label"), f"name of {action}")
    for number, command, guard in (
            (70049, "ActivateWindow(playerprocessinfo)", None),
            (70056, "PlayerControl(HadesDVOutput)", "!String.IsEmpty(Player.Process(videodvoutputchoice))"),
            (70057, "PlayerControl(HadesScopes)", None)):
        node = widget(osd, number)
        check(actions(node) == [(None, "Dialog.Close(VideoOSD)"), (None, command)] and
              node.findtext("visible") == guard, command)
    node = widget(osd, 70060)
    check(actions(node) == [(None, "Action(DiscCommentary)")] and
          node.findtext("visible").lower() == "!" + DISC_COMMENTARY, "commentary of a disc")
    names = ET.parse(xml / "Variables.xml").find("./variable[@name='OSDHelpTextVar']")
    check([n.text for n in names if n.get("condition") == "Control.HasFocus(70060)"] ==
          [node.find("include/param[@name='label']").get("value")], "name of the commentary of a disc")
    check_stream_navigation(xml, parts, choices)
    check(actions(widget(osd, 87), "onright") == [
        ("!Player.Paused", "StepForward"), ("Player.Paused", "PlayerControl(FrameAdvance(1))")],
        "seek or advance one frame")
    # What stops or marks at the left, what moves in the middle, what is chosen
    # at the right. Each side has room for every button that can be there.
    left, middle, right = (widget(osd, n) for n in (201, 203, 202))
    boxes = []
    for group in (left, middle, right):
        check(group.get("type") == "grouplist" and group.findtext("orientation") == "horizontal",
              f"transport row {group.get('id')}")
        width = int(group.findtext("width"))
        start = group.findtext("left")
        start = int(start) if start else (1920 - width) // 2 if group.findtext("centerleft") == "50%" \
            else 1920 - width - int(group.findtext("right"))
        boxes.append((start, start + width))
    check(boxes[0][0] >= 96 and boxes[2][1] <= 1824 and
          all(end <= after for (_, end), (after, _) in zip(boxes, boxes[1:])), "transport overlap")
    icon = part("HadesVideoButton").find("param[@name='side']")
    for group in (left, middle, right):
        for live, commentary in ((True, False), (False, False), (False, True)):
            sizes = []
            for button in group.findall("control"):
                visible = [v.text.lower() for v in button.findall("visible")]
                if live and any("!videoplayer.content(livetv)" in v for v in visible):
                    continue
                if not live and any(v.startswith("videoplayer.content(livetv)") for v in visible):
                    continue
                # The commentary of a Blu-ray and teletext are never there together.
                if any(("!" + DISC_COMMENTARY in v) if not commentary else
                       (DISC_COMMENTARY in v and "!" + DISC_COMMENTARY not in v) for v in visible):
                    continue
                side = button.find("include/param[@name='side']")
                sizes.append(int(button.findtext("width") or (icon.text if side is None else side.get("value"))))
            occupied = sum(sizes) + (len(sizes) - 1) * int(group.findtext("itemgap"))
            check(occupied <= int(group.findtext("width")), f"transport capacity {group.get('id')}")
    # The controls and the track move together, and are always at the same side: neither the subtitles nor a pause
    # nor a jump takes them to the top.
    for tree in (osd, seek):
        check("HadesOsdPlace" in {i.get("content", i.text) for i in tree.iter("include")},
              "controls and track placed together")
    slides = [a.get("end") for a in part("HadesOsdPlace").iter("animation")]
    check(slides and all(a.get("effect") == "slide" for a in part("HadesOsdPlace").iter("animation")) and
          all(-190 <= int(end.split(",")[1]) <= 0 for end in slides), "controls in the lower part of the screen")
    tracks = [g for g in seek.findall("./controls/control[@type='group']")
              if any(i.text == "HadesVideoRail" for i in g.iter("include"))]
    check(len(tracks) == 2 and all(g.findtext("bottom") == "0" and g.findtext("height") == "190" for g in tracks),
          "track in the lower part of the screen")
    # Only the drawn track is transformed. Keep real touch coordinates for
    # both thumb states and the original full-width time-shift controls.
    scale = part("HadesVideoRail").find("animation")
    check((scale.get("center"), scale.get("end"), scale.get("condition")) ==
          ("auto", "90,100", "Window.IsActive(fullscreenvideo) + !VideoPlayer.Content(LiveTV)"),
          "video track span")
    sliders = widget(osd, 6000).findall("control[@type='slider']")
    check([(s.findtext("action"), s.findtext("info"), s.findtext("left"), s.findtext("width"))
           for s in sliders] == [("seek", "Player.Progress", "5%", "90%")] * 2 +
          [("pvr.seek", "PVR.TimeshiftProgressPlayPos", "0", "100%")] * 2, "seek hit areas")
    # Kodi sends positions to 401 and 403, including a pending seek.
    for number in (401, 403):
        check(widget(seek, number).get("type") == "slider", f"position target {number}")
    # (with the controls, and for a pause or a jump without them)
    for tree, count in ((seek, 2), (pause, 0)):
        check(sum(i.text == "HadesVideoRail" for i in tree.iter("include")) == count,
              "video track inset")
    for tree in (seek, cues):
        used = {i.get("content", i.text) for i in tree.iter("include")}
        check({"HadesFilmProgress", "HadesCueMarks"} <= used, "shared playback track")
    marks = {n.findtext("info"): (int(n.findtext("top")), int(n.findtext("height")))
             for n in part("HadesCueMarks").findall("control")}
    check(marks.keys() == {"Player.Bookmarks", "Player.Chapters", "Player.SceneMarkers",
                           "Player.Editlist", "Player.Cuts"}, "missing cue marks")
    lanes = [marks["Player." + name] for name in ("Bookmarks", "Chapters", "SceneMarkers")]
    check(all(y + h <= after for (y, h), (after, _) in zip(lanes, lanes[1:])), "cue overlap")
    # Chapters and user bookmarks share Kodi's item list and native actions.
    check(cues.findtext("defaultcontrol") == "2" and
          widget(cues, 4).findtext("visible") == "Control.IsEnabled(4)", "bookmark commands")
    for number, label in ((2, 294), (3, 296), (4, 20406)):
        button = widget(cues, number)
        check(button.findtext("label") == f"$LOCALIZE[{label}]" and not actions(button),
              f"native bookmark action {number}")
    panel = widget(cues, 11)
    check(panel.get("type") == "panel" and panel.findtext("orientation") == "horizontal" and
          panel.find("content") is None, "native chapter list")
    for number, dest in ((11, 9001), (9001, 11)):
        check(all(widget(cues, number).findtext(event) == str(dest) for event in ("onup", "ondown")),
              "chapter navigation")
    for kind in ("itemlayout", "focusedlayout"):
        layout = panel.find(kind)
        check(int(layout.get("width")) * 4 == int(panel.findtext("width")) and
              int(layout.get("height")) == int(panel.findtext("height")), "four chapter cards")
        check(layout.find("include").get("content", layout.findtext("include")) == "HadesCueTile",
              f"chapter content in {kind}")
    tile = part("HadesCueTile")
    check([label.text for label in tile.iter("label")] == [
        "$INFO[ListItem.Label]", "$INFO[ListItem.Label2]"], "chapter name and time")


def check_registration(tmp, system, before):
    setting = ET.parse(system / "settings/settings.xml").find(".//setting[@id='lookandfeel.skin']")
    check(setting.findtext("default") == "skin.estuary", "default skin")
    original = (system / "addon-manifest.xml").read_bytes()
    manifest = tmp / "addon-manifest.xml"
    pristine = original if before else original.replace(ENTRY, b"")
    manifest.write_bytes(pristine)
    invoke(REGISTER, manifest)
    installed = manifest.read_bytes()
    if not before:
        check(installed == original, "staged manifest differs from registered manifest")
    check(installed.count(ENTRY) == 1 and installed.replace(ENTRY, b"") == pristine,
          "registration must leave other add-ons intact")
    root = ET.fromstring(installed)
    skins = [(a.text, a.get("optional")) for a in root.findall("addon")
             if a.text in ("skin.estuary", "skin.hades")]
    check(skins == [("skin.estuary", None), ("skin.hades", "true")], skins)
    check(any(a.text == "service.libreelec.settings" and a.get("optional") != "true"
              for a in root.findall("addon")), "LibreELEC settings must remain required")
    for invalid, reason in [(installed, "duplicate Hades"),
                            (installed.replace(ENTRY, b"  <addon>skin.hades</addon>\n"),
                             "duplicate Hades"),
                            (pristine.replace(b"skin.estuary", b"missing"), "required Estuary"),
                            (pristine.replace(b"<addon>skin.estuary",
                                              b'<addon optional="true">skin.estuary'),
                             "required Estuary")]:
        manifest.write_bytes(invalid)
        invoke(REGISTER, manifest, failure=reason)
        check(manifest.read_bytes() == invalid, "manifest changed after rejection")
    print("OK optional registration, duplicate and required add-on checks, Estuary default")


def check_catalogs(estuary, skin):
    # Compare complete stanzas independently of the package's numeric-ID filter.
    paths = sorted(estuary.glob("language/*/strings.po"))
    english = "resource.language.en_gb"
    check(len(paths) == 75, "review changes to the installed language set")
    by_locale = {}
    for path in paths:
        local_file = skin / path.relative_to(estuary)
        source = path.read_bytes().split(b"\n\n")
        stanzas = local_file.read_bytes().rstrip(b"\n").split(b"\n\n")
        expected = [source[0]]
        local_ids = set()
        for chunk in source[1:]:
            for line in chunk.splitlines():
                match = re.fullmatch(rb'msgctxt "#([0-9]+)"', line)
                if match and 31000 <= int(match[1]) <= 31999:
                    local_ids.add(int(match[1]))
                    expected.append(chunk.rstrip(b"\n"))
        check(stanzas == expected, local_file)
        check(len(local_ids) == len(stanzas) - 1 and local_ids, path)
        by_locale[path.parent.name] = local_ids
    check(all(ids == by_locale[english] for ids in by_locale.values()), "missing translations")
    print(f"OK {len(paths)} languages, {sum(map(len, by_locale.values()))} local PO entries")
    return by_locale[english]


def check_assets(estuary, skin, system, local):
    addon = ET.parse(skin / "addon.xml").getroot()
    check(addon.get("id") == "skin.hades", "wrong add-on id")
    check(f'PKG_VERSION="{addon.get("version")}"' in (PACKAGE / "package.mk").read_text(),
          "skin and recipe versions differ")
    check([a.attrib for a in addon.findall("requires/import")] ==
          [{"addon": "xbmc.gui", "version": "5.18.0"}], "unexpected dependency")
    resolutions = addon.findall("extension[@point='xbmc.gui.skin']/res")
    check(len(resolutions) == 8 and [r.get("aspect") for r in resolutions
                                   if r.get("default") == "true"] == ["16:9"], "resolutions")
    check(addon.findtext("extension[@point='xbmc.addon.metadata']/assets/icon") ==
          "resources/hades.png", "skin icon")
    fonts = ET.parse(skin / "xml/Font.xml").findall("fontset")
    check({font.get("id") for font in fonts} == {"Default", "Arial"}, "font sets")
    for font in fonts:
        names = {entry.text for entry in font.findall("font/name")}
        check({"font10", "font12", "font13", "font13_title", "font16caps",
               "font23_title", "font24_title"} <= names, "settings font names")
        for file in font.findall("font/filename"):
            check((skin / "fonts" / file.text).is_file() or
                  (system.parent / "media/Fonts" / file.text).is_file(), file.text)
    for key in ("HadesOvAudioOutVar", "HadesAudioOutVar"):
        xpath = f".//variable[@name='{key}']"
        original = ET.parse(estuary / "xml/Variables.xml").find(xpath)
        current = ET.parse(skin / "xml/Variables.xml").find(xpath)
        check(original is not None and current is not None and
              [(v.get("condition"), v.text) for v in original] ==
              [(v.get("condition"), v.text) for v in current], key)
    settings = (skin / "xml/Settings.xml").read_text()
    check("RunAddon(service.libreelec.settings)" in settings and
          "System.AddonIsEnabled(service.libreelec.settings)" in settings, "settings entry")
    check((skin / "xml/Home.xml").is_file() and (skin / "xml/SkinSettings.xml").is_file(),
          "home and skin settings")
    for path in skin.rglob("*"):
        if path.suffix in {".xml", ".xsp"}:
            ET.parse(path)
    documents = "\n".join(path.read_text() for path in (skin / "xml").glob("*.xml"))
    for name in re.findall(r"special://skin/([\w./-]+\.(?:xsp|png|jpg))", documents):
        check((skin / name).is_file(), name)
    names = set(re.findall(r"hades/([\w.-]+\.png)", documents))
    numbered = {"ring-": 101, "stars-": 6}
    check(set(re.findall(r"hades/([\w-]+-),\.png\]", documents)) == set(numbered), "numbered Hades artwork")
    names |= {f"{name}{number}.png" for name, count in numbered.items() for number in range(count)}
    check(names and names == {p.name for p in (skin / "media/hades").glob("*.png")},
          "missing or unused Hades artwork")
    common = (estuary / "language/resource.language.en_gb/strings.po").read_text()
    common_ids = set(re.findall(r'^msgctxt "#(\d+)"', common, re.MULTILINE))
    references = set(re.findall(r"\$ADDON\[skin\.estuary (\d+)\]", documents))
    check(references and references <= common_ids, "shared strings")
    # The skin only carries its own range. Any other text of Estuary is blank here.
    kodi = (system.parent / "addons/resource.language.en_gb/resources/strings.po").read_text()
    known = set(re.findall(r'^msgctxt "#(\d+)"', kodi, re.MULTILINE))
    direct = set(re.findall(r"\$LOCALIZE\[(\d+)\]", documents))
    check({i for i in direct if not 31000 <= int(i) <= 31999} <= known, "strings of Kodi")
    local_refs = set(map(int, re.findall(r"\$LOCALIZE\[(31\d{3})\]", documents)))
    check(local_refs and local_refs <= local, "local skin strings")
    print(f"OK {len(names)} textures, {len(references)} shared and {len(local_refs)} local IDs")


def check_video_navigation(skin):
    # Kodi follows the outgoing actions of a nonfocusable control when
    # traversing a numeric link. Do not route through an empty cast panel.
    dialog = ET.parse(skin / "xml/DialogVideoInfo.xml")
    cast = "Integer.IsGreater(Container(50).NumItems,0)"

    def moves(control, direction):
        nodes = dialog.findall(f".//control[@id='{control}']")
        check(len(nodes) == 1, f"unique video control {control}")
        return [(n.get("condition"), n.text) for n in nodes[0].findall(direction)]

    check(dialog.findtext("onload") == "SetFocus(5001)", "play on entry")
    defaults = dialog.findall("defaultcontrol")
    check([(d.get("always"), d.text) for d in defaults] == [("true", "0")],
          "skip stale focus on entry without activating a background control")
    for origin in (5000, 5001):
        check(moves(origin, "onup") == [(None, "138")], f"plot from {origin}")
        check(moves(origin, "ondown") == [(cast, "50"), (f"!{cast}", "4000")],
              f"cast or information from {origin}")
    for direction in ("onleft", "onright"):
        check(moves(5001, direction) == [(None, "5000")], "play to the other actions")
        check(moves(5000, direction) == [(None, "5001")], "the other actions to play")
    check(moves(138, "ondown") == [(None, "5001")], "plot to actions")
    check(moves(50, "onup") == [(None, "5000")], "cast to actions")
    check(moves(50, "ondown") == [(None, "4000")], "cast to information")
    check(moves(4000, "onup") == [(cast, "50"), (f"!{cast}", "5001")], "information to cast or actions")
    check(moves(4000, "ondown") == [(None, "5001")], "information to actions")
    # What a move lands on may be faded, never hidden: Kodi does not focus a hidden control.
    parents = {child: parent for parent in dialog.iter() for child in parent}
    for control in (138, 5000, 5001, 50):
        node = dialog.find(f".//control[@id='{control}']")
        while node is not None:
            check(all("4000" not in (v.text or "") for v in node.findall("visible")),
                  f"{control} within reach of the information")
            node = parents.get(node)
    # The button of Kodi that plays, and nothing else, behind the visible one
    play = dialog.find(".//control[@id='5001']")
    check([c.text for c in play.findall("onclick")] == ["SendClick(8)"], "play")
    hidden = {int(c.get("id")) for c in dialog.findall("./controls/control") if c.get("id")}
    check(hidden >= {6, 7, 8, 10, 11, 13, 14, 15}, "buttons of Kodi")
    clicks = [c.text for c in dialog.findall(".//control[@id='5000']/content/item/onclick")]
    for button in (6, 7, 10, 11, 13, 14, 15):
        check(f"SendClick({button})" in clicks, f"an action for the button {button} of Kodi")
    enabled = "System.AddonIsEnabled(script.embuary.info)"
    installed = "System.HasAddon(script.embuary.info)"
    people = [i for i in dialog.findall(".//control[@id='5000']/content/item")
              if "Container(50)" in (i.findtext("label") or "")]
    check(len(people) == 1, "one action for the person")
    check([(c.get("condition"), c.text.partition("(")[0]) for c in people[0].findall("onclick")] == [
        (enabled, "RunScript"),
        (f"{installed} + !{enabled}", "EnableAddon"),
        (f"!{installed}", "InstallAddon"),
    ], "person actions")
    check(people[0].findtext("visible") == f"{cast} + !String.IsEqual(ListItem.DBType,set)",
          "person actions require a populated cast panel")


def check_video_details(skin):
    # A stream update can change the codec after the dialog is open.
    # Change the text of the focused row, never its focusability.
    viewer = ET.parse(skin / "xml/Includes_InfoViewer.xml")
    rows = viewer.findall(".//control[@id='2000']/include[@content='InfoViewerButton']")
    targets = [r for r in rows if r.find("param[@name='control_id'][@value='102']") is not None]
    check(len(targets) == 1, "media details entry")
    params = {n.get("name"): n.get("value") for n in targets[0].findall("param")}
    check(params.get("visible") == "true", "media details without a codec")
    for key, name, label in (
            ("label", "HadesDetailsCodec", "[COLOR silver]$LOCALIZE[31600]: [/COLOR]"),
            ("altlabel", "HadesDetailsCodecFocused", "$LOCALIZE[31600]: ")):
        check(params.get(key) == f"$VAR[{name}]", key)
        values = viewer.findall(f"./variable[@name='{name}']/value")
        check([(n.get("condition"), n.text) for n in values] == [
            ("String.IsEmpty(ListItem.VideoCodec)", "$LOCALIZE[195]"),
            (None, label + "$VAR[VideoCodecVar]"),
        ], name)
    dialog = ET.parse(skin / "xml/DialogVideoInfo.xml")
    clicks = dialog.findall(".//control[@id='5000']/content/item/onclick")
    check(sum(c.text == "SetFocus(102)" for c in clicks) == 1, "open media details")
    buttons = ET.parse(skin / "xml/Includes_Buttons.xml")
    back = buttons.findall("./include[@name='InfoViewerButton']/definition/control/onback")
    check([b.text for b in back] == ["ClearProperty(InfoViewer_Visible,Home)", "5000"],
          "return from media details")


def check_subtitle_rows(skin, system):
    # The summary and the audio page of the player information, which are
    # Kodi's for every skin, must describe the same track, including an
    # external subtitle without a language or codec.
    active = "VideoPlayer.HasSubtitles + VideoPlayer.SubtitlesEnabled"
    lang = "VideoPlayer.SubtitlesLanguage"
    known = f"{active} + !String.IsEmpty({lang}) + !String.IsEqual({lang},und)"
    codec = "$VAR[HadesSubtitleCodecVar, (,)]"
    variables = ET.parse(system / "hades/HadesIncludes.xml")
    choices = variables.findall("./variable[@name='HadesOvSubtitlesVar']/value")
    check([(v.get("condition"), v.text) for v in choices] == [
        (known, f"$INFO[{lang}Ex]" + codec),
        (active, "$LOCALIZE[305]" + codec),
        (None, "$ADDON[skin.estuary 52796]"),
    ], "subtitle status and language fallback")
    # What a window shows of a track is the name of its language, not the code.
    code = re.compile(r"\$INFO\[(?:VideoPlayer\.(?:Audio|Subtitles)Language|ListItem\.(?:First)?(?:Audio|Subtitle)"
                      r"Language|ListItem\.Property\((?:Audio|Subtitle)Language\.\d+\))[],]")
    for page in [*sorted((skin / "xml").glob("*.xml")), *sorted((system / "hades").glob("*.xml"))]:
        check(not code.search(page.read_text(encoding="utf-8")), f"the code of a language in {page.name}")
    dialog = ET.parse(system / "hades/DialogHadesPlayerInfo.xml")
    rows = [row for row in dialog.iter("control") if row.get("type") == "group" and
            any(label.findtext("label") == "$VAR[HadesOvSubtitlesVar]" for label in row.findall("control"))]
    check([row.findtext("visible") for row in rows] == ["true", active],
          "subtitle status in the summary and in the audio page")


def check_titles(home, fonts):
    # Measure the actual text in the active font. Character counts do not
    # predict wrapping across languages. Only long titles need a second line.
    check({f.get("id") for f in fonts.findall("./fontset")} >= {"Default", "Arial"}, "font sets")
    for family in fonts.findall("./fontset"):
        by_name = {c.findtext("name"): c for c in family.findall("font")}
        large, small = (by_name[key] for key in ("HadesTitle", "HadesLongTitle"))
        check(large.findtext("filename") == small.findtext("filename") and
              int(large.findtext("size")) > int(small.findtext("size")) > 0,
              f"title fonts in {family.get('id')}")
    for key, name in ((28108, "HadesHeroTitle"), (28109, "HadesRailTitle"),
                      (28114, "HadesHomeTitle")):
        entries = [c for c in home.iter("control") if c.findtext("label") == f"$VAR[{name}]"]
        check(len(entries) == 3, f"{name} title variants")
        probe, single, wrapped = entries
        test = f"Integer.IsGreater(Container({key}).NumPages,1)"
        check(probe.get("type") == "textbox" and probe.get("id") == str(key) and
              probe.findtext("visible") == "false" and probe.findtext("font") == "HadesTitle" and
              len({c.findtext("width") for c in entries}) == 1, f"{name} measure")
        check(single.get("type") == "label" and single.findtext("visible") == "!" + test and
              single.findtext("font") == probe.findtext("font") and
              single.findtext("scroll", "false") == "false", f"{name} single")
        scroll = wrapped.find("autoscroll")
        check(wrapped.get("type") == "textbox" and wrapped.findtext("visible") == test and
              wrapped.findtext("font") == "HadesLongTitle" and
              int(wrapped.findtext("height")) >= 120 and
              int(wrapped.findtext("top")) + int(wrapped.findtext("height")) <= 166 and
              scroll is not None and scroll.text == "true" and int(scroll.get("delay")) >= 6000,
              f"{name} wrapped")
    for measure, source in ((28110, 28101), (28111, 28104)):
        item = f"Container({source}).ListItem."
        title = f"$INFO[{item}Title]"
        prefix = f"$LOCALIZE[20373] $INFO[{item}Season]    $LOCALIZE[20359] $INFO[{item}Episode]"
        compact = f"$INFO[{item}Season,,×]$INFO[{item}Episode,,   ]"
        visible = f"String.IsEqual({item}DBType,episode) + "
        long = f"Integer.IsGreater(Container({measure}).NumPages,1)"
        labels = {c.get("id") or c.findtext("visible"): c for c in home.iter("control")
                  if c.findtext("label", "").endswith(title)}
        check(str(measure) in labels and visible + "!" + long in labels and visible + long in labels,
              f"episode title options {source}")
        probe, full, short = labels[str(measure)], labels[visible + "!" + long], labels[visible + long]
        check(probe.get("type") == "textbox" and probe.findtext("visible") == "false" and
              full.findtext("label") == probe.findtext("label") == prefix + "     " + title and
              short.findtext("label") == compact + title and short.findtext("scroll") == "true" and
              len({(c.findtext("font"), c.findtext("width")) for c in (probe, full, short)}) == 1,
              f"episode title contents {source}")


def check_card(xml):
    """The card of every shelf. Its caller only says what goes in it."""
    parts = ET.parse(xml / "Includes_Home.xml")
    variables = ET.parse(xml / "Variables.xml")
    scene = "special://skin/media/hades/meridian.png"
    card = parts.find("./include[@name='HadesCard']/definition/control")
    pictures = [c for c in card.findall("control[@type='image']")
                if c.findtext("texture") == "$PARAM[art]"]
    check(len(pictures) == 1 and pictures[0].find("texture").attrib ==
          {"background": "true", "diffuse": "$PARAM[mask]", "fallback": "$PARAM[fallback]"},
          "card picture")
    # The words are never on the picture itself: a shade is drawn between them.
    text = [g for g in card.findall("control[@type='group']")
            if g.findtext("visible") == "$PARAM[name_visible]"]
    check(len(text) == 1, "card text")
    shade, kicker, name = text[0].findall("control")
    check(shade.findtext("texture") == "hades/cardfade.png" and
          shade.find("texture").get("diffuse") == "$PARAM[mask]" and
          kicker.findtext("label") == "$PARAM[kicker]" and kicker.find("scroll") is None,
          "card caption over a shade")
    check(name.findtext("label") == "$PARAM[name]" and
          name.findtext("scroll") == "focus", "stable card titles")
    outline = card.findall("control[@type='image']")[-1]
    check(outline.findtext("texture") == "hades/ring.png" and outline.findtext("visible") ==
          "$PARAM[ring] + $PARAM[focused] + Control.HasFocus($PARAM[list_id])", "card focus")
    home_card = ET.parse(xml / "Includes.xml").find("./include[@name='HadesHomeCard']/definition/include")
    given = {p.get("name"): p.get("value") for p in home_card.findall("param")}
    check(home_card.get("content") == "HadesCard" and given["name_visible"] == "true" and
          given["fallback"] == scene and
          all(given[key] == f"$PARAM[{key}]" for key in
              ("list_id", "focused", "art", "whole", "kicker", "name", "shown")),
          "home card passes everything on and has a picture of its own")
    # Without a wide picture the whole poster is shown, and without any the scene.
    wide = variables.findall("./variable[@name='HadesLandscapeVar']/value")
    whole = variables.findall("./variable[@name='HadesWholeArtVar']/value")
    check(wide[-1].text == scene and
          wide[-1].get("condition") ==
          "String.IsEmpty(ListItem.Art(poster)) + String.IsEmpty(ListItem.Art(thumb))" and
          "fanart" in wide[-2].text and "!String.IsEmpty" in wide[-2].get("condition"),
          "wide picture of a card")
    check([v.text for v in whole] == ["$INFO[ListItem.Art(poster)]", "$INFO[ListItem.Art(thumb)]",
                                     "$INFO[ListItem.Icon]"] and
          [v.get("condition") for v in whole] == [
              "!String.IsEmpty(ListItem.Art(poster))", "!String.IsEmpty(ListItem.Art(thumb))",
              "!String.StartsWith(ListItem.Icon,Default)"], "whole picture of a card")
    row = ET.parse(xml / "Includes.xml").findall("./variable[@name='HadesHomeLandscape']/value")
    check(row[-1].get("condition") is None and row[-1].text == scene and
          "!Skin.HasSetting(no_fanart)" in row[-2].get("condition"), "picture of a chosen row")
    title = variables.findall("./variable[@name='HadesCardTitleVar']/value")
    check([(v.get("condition"), v.text) for v in title] == [
        ("String.IsEqual(ListItem.DBType,episode)",
         "$INFO[ListItem.Season,,×]$INFO[ListItem.Episode,,   ]$INFO[ListItem.Title]"),
        (None, "$INFO[ListItem.Label]")], "card title")


def shelf_cards(shelf, wanted):
    """Both layouts of a shelf are the same card, and its first one starts at the margin."""
    layouts = [shelf.find(kind) for kind in ("itemlayout", "focusedlayout")]
    sizes = {(layer.get("width"), layer.get("height")) for layer in layouts}
    check(len(sizes) == 1 and int(shelf.findtext("left")) + 14 == 96 and
          shelf.findtext("right") == "0" and all(h == shelf.findtext("height") for _, h in sizes),
          f"cards along the shelf {shelf.get('id')}")
    for layer, focused in zip(layouts, (None, "true")):
        calls = layer.findall("include")
        given = {p.get("name"): p.get("value") for p in calls[0].findall("param")}
        check(len(calls) == 1 and len(layer) == 1 and calls[0].get("content") == "HadesHomeCard" and
              given.pop("focused", None) == focused and
              given == {"list_id": shelf.get("id"), **wanted}, f"card in {layer.tag}")


def check_home(home, includes):
    # A second PlayMedia can seek to the old bookmark even if Kodi already
    # has this title open. The action, caption and glyph must change together.
    resume = home.findall(".//control[@id='28101']")
    check(len(resume) == 1, "resume control")
    item = "Container(28101).ListItem."
    playing = f"Player.HasVideo + {item}IsPlaying"
    commands = [(a.get("condition"), a.text) for a in resume[0].findall("onclick")]
    shared = f"![{playing}] + "
    valid_id = f"Integer.IsGreater({item}DBID,0) + "
    series = f"Integer.IsGreater({item}TVShowDBID,0) + !String.IsEmpty({item}Season) + "
    check(commands == [
        (playing, "Fullscreen"),
        (shared + valid_id + f"String.IsEqual({item}DBType,movie)",
         f"PlayMedia(videodb://movies/titles/$INFO[{item}DBID],resume)"),
        (shared + series + valid_id + f"String.IsEqual({item}DBType,episode)",
         f"PlayMedia(videodb://tvshows/titles/$INFO[{item}TVShowDBID]/"
         f"$INFO[{item}Season]/$INFO[{item}DBID],resume)"),
    ], "resume actions")
    for name, current, other in (
            ("HadesResumeLabel", "$LOCALIZE[244]", "$LOCALIZE[13404]"),
            ("HadesResumeIcon", "hades/fullscreen.png", "hades/play.png")):
        values = includes.findall(f"./variable[@name='{name}']/value")
        check([(v.get("condition"), v.text) for v in values] == [(playing, current), (None, other)],
              name)
    # Missing art and a stale URL are distinct. Keep the title and year for
    # the first case, and a local image if asynchronous loading fails.
    scene = "special://skin/media/hades/meridian.png"
    pictures = [x for x in home.iter("control") if x.findtext("texture") == "$VAR[HadesBackdrop]"]
    check(len(pictures) == 1 and pictures[0].findtext("aspectratio") == "scale" and
          pictures[0].find("texture").get("fallback") == scene and
          pictures[0].find("texture").get("background") == "true", "backdrop texture")
    paths = includes.findall("./variable[@name='HadesBackdrop']/value")
    check(len(paths) == 3 and paths[-1].get("condition") is None and paths[-1].text == scene and
          all("!Skin.HasSetting(no_fanart)" in v.get("condition", "") for v in paths[:-1]),
          "backdrop selection")
    cards = home.findall(".//control[@id='28104']")
    check(len(cards) == 1, "movie and episode shelf")
    for state in ("itemlayout", "focusedlayout"):
        labels = [c for c in resume[0].findall(f"./{state}//control")
                  if c.findtext("label") == "$VAR[HadesResumeLabel]"]
        check(len(labels) == 2 and all(c.findtext("textcolor") and
              c.findtext("textcolor") == c.findtext("selectedcolor") for c in labels),
              f"{state} resume contrast")
    shelf_cards(cards[0], {
        "art": "$VAR[HadesLandscapeVar]", "shown": "$EXP[HadesCardBelongs]", "whole": "true",
        "kicker": "$VAR[HadesCardKickerVar]", "name": "$VAR[HadesCardTitleVar]"})


def check_home_search(dialog, includes):
    items = dialog.findall(".//control[@id='9000']/content/item")
    check([i.findtext("label") for i in items] == [
        "$LOCALIZE[137] / $LOCALIZE[1037]", "$LOCALIZE[66006]", "$LOCALIZE[31113]", "$LOCALIZE[31145]",
        "$LOCALIZE[31114]"], "source search keeps the existing search options")
    chosen = "!String.IsEmpty(Window(Home).Property(Hades.Home.Search))"
    check([i.findtext("visible") for i in items[:2]] == [chosen, chosen[1:]] and
          all(i.find("visible") is None for i in items[2:]), "search in add-ons, or the way to choose one")
    check([(v.get("condition"), v.text) for v in items[0].findall("onclick")] ==
          [(None, "Dialog.Close(all)"), (None, "Skin.HadesHome(search)")] and
          [v.text for v in items[1].findall("onclick")] ==
          ["Dialog.Close(all)", "Skin.HadesHome(edit)"], "native search action without a URL")
    group = dialog.find("./controls/control[@type='group']")
    panel = group.find("./control[@id='9000']")
    check(dialog.findtext("defaultcontrol") == "9000" and
          all(panel.findtext(direction) == "9000" for direction in ("onup", "ondown", "onleft", "onright")),
          "keep remote navigation in the search list")
    check(group.find("height") is None and group.findtext("centertop") == "50%" and
          panel.find("height") is None and panel.findtext("orientation") == "vertical",
          "size the search list inside its centered frame")
    frame = includes.find("include[@name='HadesSearchFrame']")
    sheet = frame.find("include[@content='DialogBackgroundCommons']")
    check(frame.findtext("height") == "$PARAM[height]" and
          sheet.findtext("param[@name='height']") == "$PARAM[height]" and
          sheet.findtext("param[@name='width']") == group.findtext("width") and
          sheet.findtext("param[@name='header_label']") == "$LOCALIZE[137]",
          "search sheet follows the frame")
    layouts = [panel.find(widget) for widget in ("itemlayout", "focusedlayout")]
    check(all(item.get("width") == panel.findtext("width") and item.get("height") == "83"
              for item in layouts), "consistent search rows")
    frames = group.findall("include[@content='HadesSearchFrame']")
    check(len(frames) == 1 and frames[0].get("condition") is None, "one search frame")
    height = int(frames[0].find("param[@name='height']").get("value"))
    space = height - int(panel.findtext("top")) - int(panel.findtext("bottom"))
    # one of the first two is there
    check(height <= 1080 and space == (len(items) - 1) * int(layouts[0].get("height")) + 9,
              "show every available search action without scrolling")


def check_variables(roots):
    """Every $VAR, $ESCVAR and $EXP names something that is there, also where a parameter makes a part of the name."""
    defined = {kind: {e.get("name") for root in roots for e in root.iter(kind)} for kind in ("variable", "expression")}
    calls = {}
    for root in roots:
        for call in root.iter("include"):
            for param in call.findall("param"):
                calls.setdefault((call.get("content") or call.get("name"), param.get("name")), set()).add(
                    param.get("value") or param.text or "")
    for root in roots:
        scopes = [(None, root)] + [(i.get("name"), i) for i in root.iter("include") if i.get("name")]
        for scope, tree in scopes:
            texts = [t for node in tree.iter() for t in (node.text or "", *node.attrib.values())]
            for kind, name in re.findall(r"\$(?:ESC)?(VAR|EXP)\[((?:\$PARAM\[\w+\]|[\w.-])+)", "\n".join(texts)):
                part = re.search(r"\$PARAM\[(\w+)\]", name)
                if part and not scope:
                    continue
                names = {name.replace(part[0], v) for v in calls.get((scope, part[1]), ())} if part else {name}
                missing = names - defined["variable" if kind == "VAR" else "expression"]
                check(not missing, f"undefined in {scope or 'a window'}: {sorted(missing)}")


def check_includes(roots):
    """Every include that is called is there, also when a parameter gives its name: Kodi draws a list without one empty."""
    named = {i.get("name") for root in roots for i in root.iter("include") if i.get("name")}
    for root in roots:
        used = {i.get("content") or (i.text or "").strip() for i in root.iter("include")
                if not i.get("name") and not i.get("file")}
        used |= {p.get("value") or p.text or "" for p in root.iter("param") if (p.get("name") or "").endswith("_include")}
        missing = {name for name in used - named if name and "$" not in name}
        check(not missing, f"an include that is not there: {sorted(missing)}")


def check_layouts(roots):
    """A list takes these in its cards and no others: a button there says what the chosen card says, not its own."""
    takes = {"image", "multiimage", "borderedimage", "label", "textbox", "progress", "group", "gamewindow", "gamecontroller",
             "gamecontrollerlist"}
    includes = {i.get("name"): i for root in roots for i in root.iter("include") if i.get("name")}

    def walk(node, seen):
        for child in node:
            if child.tag == "control":
                check(child.get("type") in takes, f"a {child.get('type')} in the cards of a list, by way of {sorted(seen)}")
            name = child.get("content") or (child.text or "").strip() if child.tag == "include" else ""
            if name in includes and name not in seen:
                walk(includes[name], seen | {name})
            walk(child, seen)

    for root in roots:
        for layout in root.iter():
            if layout.tag in ("itemlayout", "focusedlayout"):
                walk(layout, frozenset())


def check_scrolling(roots):
    """A list draws its focused layout for the chosen item without the focus too. A title that always scrolls there keeps
    the whole screen being drawn: "focus" leaves Kodi's own way, to scroll only while the list has the focus."""
    includes = {i.get("name"): i for root in roots for i in root.findall("include") if i.get("name")}
    for root in roots:
        for layout in root.iter("focusedlayout"):
            check("true" not in [e.text for e in layout.iter("scroll")], "a title that scrolls without the focus")
            for call in layout.iter("include"):
                own = includes.get(call.get("content") or (call.text or "").strip())
                values = {p.get("name"): p.get("value") or p.text for p in call.findall("param")}
                check(values.get("scroll") != "true", f"{call.get('content')} scrolls without the focus")
                check(own is None or "$PARAM[focused]" not in [e.text for e in own.iter("scroll")],
                      f"{call.get('content')} scrolls without the focus")


def check_partial_rows(roots):
    """The settings have rows and headings of different heights: a list of them must not end through the text of a row."""
    lists = [c for root in roots for c in root.iter("control") if c.get("type") == "grouplist" and c.get("id") == "5"
             and c.findtext("orientation") != "horizontal"]
    check(len(lists) >= 4 and all(c.findtext("fadepartial") == "true" for c in lists), "a list of settings that cuts a row")


def check_sliders(roots, media, system):
    """Kodi draws the knob of a slider as much higher than the slider as its picture is than the one of the line."""
    shared = "special://xbmc/system/"  # the pictures of the windows of Hades, which are the same in every skin
    picture = lambda name: system / name[len(shared):] if name.startswith(shared) else media / name
    height = lambda name: int.from_bytes(picture(name).read_bytes()[20:24], "big")
    defaults = {d.get("type"): d for root in roots for d in root.findall("default")}
    found = 0
    for root in roots:
        for control in root.iter("control"):
            kind = control.get("type")
            if kind not in ("slider", "sliderex"):
                continue
            texture = lambda name: next(e.text for e in (control.find(name), defaults[kind].find(name)) if e is not None)
            line = texture("texturesliderbar")
            for knob in ("textureslidernib", "textureslidernibfocus", "textureslidernibdisabled"):
                if line and texture(knob):
                    found += 1
                    check(height(texture(knob)) <= height(line), f"{texture(knob)} on a slider with {line}")
    check(found > 40, "sliders with their pictures")


def check_conditions(folder):
    """Kodi takes a condition that it no longer has as false, and says nothing."""
    gone = re.compile(r"System\.HasModalDialog|Player\.(DisplayAfterSeek|ShowCodec|Cutlist)|ListItem\.(ChannelNumber|StarRating)\b|"
                      r"(?<![.\w])(StringCompare|SubString|IntegerGreaterThan|IsEmpty)\(|Network\.(DHCP|Subnet)Address")
    for path in sorted(folder.glob("*.xml")):
        found = gone.search(path.read_text(encoding="utf-8"))
        check(found is None, f"{path.name}: {found and found[0]} is no longer in Kodi")


def check_search_page(page, rows):
    """The controls that CGUIWindowHadesSearch fills: the words, and a list and a button for each add-on."""
    check(page.findtext("defaultcontrol") == "28200", "the words come first on the search page")
    calls = [{p.get("name"): p.get("value") for p in call.findall("param")}
             for call in page.findall(".//include[@content='HadesSearchRow']")]
    check([(c["n"], c["list"], c["button"]) for c in calls] ==
          [(str(n), str(28200 + n), str(28220 + n)) for n in range(1, 13)], "rows of the search page")
    row = rows.find("./include[@name='HadesSearchRow']/definition")
    lists = row.findall(".//control[@id='$PARAM[list]']")
    check(len(lists) == 1 and lists[0].find("content") is None, "Kodi fills the lists of the search page")
    buttons = row.findall(".//control[@id='$PARAM[button]']")
    check(len(buttons) == 2 and not any(b.findall("onclick") for b in buttons) and
          not page.find(".//control[@id='28200']").findall("onclick"), "Kodi answers those buttons")
    # A list has no titles until it is shown, and the focus needs a button also while an add-on answers.
    check("NumItems" not in lists[0].findtext("visible"), "a list of the search page is shown before its titles")
    check(buttons[0].find("visible") is None and buttons[0].find("label").get("fallback") == "194",
          "the button of a row that is asked")


def check_home_rows(home, rows, settings):
    """The places for the rows of add-ons: Kodi finds them by their number (windows/HomeShelves.cpp)."""
    sections = ["movies", "tvshows", "videos", "own1", "own2", "own3"]
    found = {}
    for call in [*home.iter("include"), *rows.iter("include")]:
        if call.get("content") in ("HadesAddonRows", "HadesAddonSection"):
            values = {param.get("name"): param.get("value") for param in call.findall("param")}
            if "$" not in values["section"]:
                check(values["section"] not in found, "one place for each section")
                found[values["section"]] = values["number"]
    check(found == {name: str(number) for number, name in enumerate(sections, 1)}, f"sections of rows {found}")
    places = rows.findall("./include[@name='HadesAddonRows']/definition/include")
    for slot, place in enumerate(places, 1):
        values = {param.get("name"): param.get("value") for param in place.findall("param")}
        check(values["n"] == str(slot) and values["id"] == f"3$PARAM[number]{slot:02}" and
              place.get("condition") == "Integer.IsGreater(Window(home).Property(Hades.Home.$PARAM[section].Slots),"
              f"{slot - 1})", f"place {slot} of a section")
    check(len(places) == 12, "twelve rows in a section")
    row = rows.find("./include[@name='HadesAddonRow']/definition")
    kinds = {node.get("id"): node.get("type") for node in row.iter("control") if node.get("id")}
    check([kinds.get(f"$PARAM[id]{part}") for part in range(1, 5)] == ["panel", "panel", "panel", "button"],
          "posters, landscape, tiles and the button of a row")
    check(all(node.get("id") for node in row.findall("control")),
          "an id for each part of a row, or the arrows of the remote stop there")
    name = next(node for node in row.find("control") if node.tag == "control")
    check(name.get("type") == "label" and name.findtext("visible") == "false" and
          name.findtext("label").startswith("$PARAM[title] · $INFO["), "the name of a row for the page of the phone")
    # What is new is found in the settings of the skin, and not on the Home of who does not use it.
    offers = [node.text for node in home.iter("onclick") if node.text and "Skin.HadesHome(" in node.text and
              node.text not in ("Skin.HadesHome(search)", "Skin.HadesHome(open)", "Skin.HadesHome(retry)",
                                "Skin.HadesHome(back)", "Skin.HadesHome(next)", "Skin.HadesHome(previous)")]
    group = next(node for node in home.iter("control") if any(child.get("id") == "28117" for child in node))
    check(offers == ["Skin.HadesHome(edit)"] and group.findtext("visible") == "$EXP[HadesHomeActive]" and
          [node.text for node in settings.iter("onclick") if node.text and "HadesHome" in node.text] ==
          ["Skin.HadesHome(edit)"], f"where the rows are offered {offers}")


def check_home_sections(home, includes, settings):
    def control(key, root=home):
        matches = root.findall(f".//control[@id='{key}']")
        check(len(matches) == 1, f"unique Home control {key}")
        return matches[0]

    def actions(key, event):
        return [(e.get("condition"), e.text) for e in control(key).findall(event)]

    choices = "$EXP[HadesHomeChoices]"
    active = "$EXP[HadesHomeActive]"
    populated = "$EXP[HadesHomeItems]"
    expressions = {node.get("name"): node.text for node in includes.findall("expression")}
    check(expressions["HadesHomeChoices"] == "!String.IsEmpty(Window(Home).Property(Hades.Home.Count))"
          and expressions["HadesHomeActive"] ==
          choices + " + !String.IsEmpty(Window(Home).Property(Hades.Home.Index))"
          and expressions["HadesHomeSection"] ==
          active + " + String.IsEqual(Window(Home).Property(Hades.Home.Type),row)"
          and expressions["HadesHomeItems"] ==
          "$EXP[HadesHomeSection] + Integer.IsGreater(Container(28113).NumItems,0)",
          "profile choices and populated section")
    for key in (28104, 28105):
        check(actions(key, "ondown") == [(choices, "Skin.HadesHome(next)"),
                                           (f"![{choices}]", "9000")] and
              control(key).findtext("visible").startswith(f"![{active}] + "),
              f"original shelf with and without choices {key}")
    check(control(28115).findtext("visible") == choices and
          control(28116).findtext("visible") == active and
          (active, "Skin.HadesHome(clear)") in actions(9000, "onfocus"),
          "page arrows and leaving Home with a pointer")
    missing = "String.IsEmpty(Window(Home).Property(Hades.Home.Type))"
    failed = "String.IsEqual(Window(Home).Property(Hades.Home.State),failed)"
    first = includes.find("./variable[@name='HadesHomeOpen']/value")
    check((first.get("condition"), first.text) == (missing, "$LOCALIZE[10000]"),
          "unavailable sources keep a route to Home and the editor")
    check(control(6141, settings).findtext("onclick") == "Skin.HadesHome(edit)" and
          actions(28117, "onclick") == [(None, "Skin.HadesHome(edit)")] and
          actions(28112, "onclick") == [
              (failed, "Skin.HadesHome(retry)"),
              ("!" + missing + " + !" + failed + " + ![$EXP[HadesHomeBusy]]",
               "Skin.HadesHome(open)"),
              (missing, "Skin.HadesHome(back)")],
          "fixed Home and settings commands")
    for key in (28112, 28113, 28116, 28117):
        check(actions(key, "onup") == [(None, "Skin.HadesHome(previous)")] and
              actions(key, "ondown") == [(None, "Skin.HadesHome(next)")],
              f"vertical navigation {key}")
    check(actions(28112, "onright") == [(populated, "28113"), (f"![{populated}]", "28117")] and
          actions(28117, "onleft") == [(populated, "28113"), (f"![{populated}]", "28112")] and
          actions(28113, "onleft") == [(None, "28112")] and
          actions(28113, "onright") == [(None, "28117")],
          "skip the list while loading, empty or showing a shortcut")

    # Kodi binds the selected directory. A second provider in the skin would
    # let hidden sections load, or make a stale directory selectable.
    shelf = control(28113)
    groups = [c for c in control(28100).findall("control[@type='group']")
              if c.findtext("visible") == active]
    check(len(groups) == 1 and groups[0].findall(".//control[@type='list']") == [shelf] and
          groups[0].find(".//content") is None and not actions(28113, "onclick") and
          all("Hades.Home.Path" not in ET.tostring(doc.getroot(), encoding="unicode")
              for doc in (home, includes, settings)), "only the native provider can supply a row")
    check(shelf.findtext("visible") == "$EXP[HadesHomeSection]" and
          shelf.findtext("enable") == populated and shelf.findtext("orientation") == "horizontal",
          "active section can load before items can receive focus")
    shelf_cards(shelf, {"art": "$VAR[HadesHomeLandscape]"})
    check("!Skin.HasSetting(no_fanart)" in expressions["HadesHomeFanart"] and
          includes.findtext("./variable[@name='HadesHomeScene']/value[last()]") ==
          "special://skin/media/hades/meridian.png", "local background without fanart")

def check_failures(tmp, estuary, skin):
    sentinel = hashes(skin)
    invoke(STAGE, "install", estuary, BRAND, skin, failure="expected a fresh")
    check(hashes(skin) == sentinel, "existing output modified")
    missing = tmp / "absent/skin.hades"
    invoke(STAGE, "install", tmp / "missing", BRAND, missing, failure="missing or linked")
    check(not missing.exists(), "output survived a missing source")
    # Even a change masked by the overlay must stop the build.
    copy = tmp / "skin.estuary"
    shutil.copytree(estuary, copy)
    home = copy / "xml/Home.xml"
    home.write_bytes(home.read_bytes() + b"\n")
    invoke(STAGE, "install", copy, BRAND, missing, failure="estuary changed")
    home.unlink()
    home.symlink_to(estuary / "xml/Home.xml")
    invoke(STAGE, "install", copy, BRAND, missing, failure="unexpected entry")
    for name in ("icon256x256.png", "src/Jost-VariableFont_wght.ttf", "src/OFL.txt"):
        source = tmp / "brand" / name
        source.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(BRAND / name, source)
    license_file = tmp / "brand/src/OFL.txt"
    license_file.write_bytes(license_file.read_bytes() + b"\n")
    invoke(STAGE, "install", estuary, tmp / "brand", missing, failure="overlay changed")
    check(not missing.exists(), "output survived a rejected input")
    print("OK stale output, missing base, masked change, link and altered font license rejected")


def exercise(tmp, estuary, system, before):
    check_registration(tmp, system, before)
    original = hashes(estuary)
    addon_dir = tmp / "addons"
    skin = addon_dir / "skin.hades"
    check(not skin.exists(), "unexpected preexisting installation")
    for family, path in (("estuary", estuary), ("overlay", BRAND)):
        inventory = invoke(STAGE, "inventory", family, path)
        check(inventory == (PACKAGE / f"{family}.sha256").read_bytes(), family)
    invoke(STAGE, "install", estuary, BRAND, skin)
    check(list(addon_dir.iterdir()) == [skin], "another add-on was installed")
    actual = hashes(skin)
    expected = original.copy()
    expected.update(hashes(PACKAGE / "overlay"))
    for path, brand in BRAND_FILES.items():
        expected[path] = hashlib.sha256((BRAND / brand).read_bytes()).digest()
    notice = "HADES-LICENSE.txt"
    expected[notice] = hashlib.sha256((PACKAGE / notice).read_bytes()).digest()
    check(actual.keys() == expected.keys(), "incomplete or unexpected files")
    for name, sha in expected.items():
        if not name.startswith("language/"):
            check(actual[name] == sha, name)
        check((skin / name).stat().st_mode & 0o777 == 0o644, name)
    print(f"OK {len(actual)} staged files including themes, playlists, fonts and notices")
    local = check_catalogs(estuary, skin)
    check_assets(estuary, skin, system, local)
    for theme in (estuary, skin):
        check_subtitle_rows(theme, system)
    print("OK subtitle status in the player information")
    check_playback(skin)
    print("OK video controls, stream choices, seek positions and chapter cards")
    home = ET.parse(skin / "xml/Home.xml")
    check_titles(home, ET.parse(skin / "xml/Font.xml"))
    check_home(home, ET.parse(skin / "xml/Includes.xml"))
    check_card(skin / "xml")
    print("OK Home title layout, playback actions, contrast and missing artwork")
    roots = [ET.parse(path).getroot() for path in sorted((skin / "xml").glob("*.xml"))]
    check_variables(roots)
    for variable in ("HadesRailSoundVar", "HadesSearchWords"):
        cut = copy.deepcopy(roots)
        for root in cut:
            for node in root.findall(f"variable[@name='{variable}']"):
                root.remove(node)
        rejected(lambda: check_variables(cut))
    check_includes(roots)
    for include in ("HourlyItems", "HadesWeatherNow"):
        cut = copy.deepcopy(roots)
        for root in cut:
            for node in root.findall(f"./include[@name='{include}']"):
                root.remove(node)
        rejected(lambda: check_includes(cut))
    check_layouts(roots)
    cut = copy.deepcopy(roots)
    marks = next(i for root in cut for i in root.iter("include") if i.get("name") == "HadesCardMarks")
    marks.find(".//control[@type='group']").set("type", "button")
    rejected(lambda: check_layouts(cut))
    check_sliders(roots, skin / "media", system)
    for kind in ("slider", "sliderex"):
        cut = copy.deepcopy(roots)
        for root in cut:
            for node in root.findall(f"default[@type='{kind}']/textureslidernib"):
                node.text = "hades/dot.png"
        rejected(lambda: check_sliders(cut, skin / "media", system))
    check_partial_rows(roots)
    cut = copy.deepcopy(roots)
    next(e for root in cut for e in root.iter("fadepartial")).text = "false"
    rejected(lambda: check_partial_rows(cut))
    check_scrolling(roots)
    check_conditions(skin / "xml")
    dead = tmp / "dead-condition"
    dead.mkdir()
    (dead / "Home.xml").write_text("<visible>!System.HasModalDialog</visible>", encoding="utf-8")
    rejected(lambda: check_conditions(dead))
    for value in ("true", "$PARAM[focused]"):
        cut = copy.deepcopy(roots)
        node = next(e for root in cut for i in root.findall("include[@name='HadesSquareCard']") for e in i.iter("scroll")
                    ) if value != "true" else next(e for root in cut for f in root.iter("focusedlayout") for e in f.iter("scroll"))
        node.text = value
        rejected(lambda: check_scrolling(cut))
    check_search_page(ET.parse(skin / "xml/HadesSearch.xml").getroot(),
                      ET.parse(skin / "xml/Includes_HadesSearch.xml").getroot())
    check_home_sections(home, ET.parse(skin / "xml/Includes.xml"),
                        ET.parse(skin / "xml/SkinSettings.xml"))
    rows = ET.parse(skin / "xml/Includes_HadesRows.xml").getroot()
    settings = ET.parse(skin / "xml/SkinSettings.xml").getroot()
    check_home_rows(home, rows, settings)
    for path, name, value in (("./include[@name='HadesAddonRows']/definition/include[12]/param[@name='id']", "value",
                               "3$PARAM[number]11"),
                              ("./include[@name='HadesAddonRow']/definition//control[@id='$PARAM[id]4']", "id",
                               "$PARAM[id]9")):
        cut = copy.deepcopy(rows)
        cut.find(path).set(name, value)
        rejected(lambda: check_home_rows(home, cut, settings))
    cut = copy.deepcopy(rows)
    del cut.find("./include[@name='HadesAddonRow']/definition/control[@id='$PARAM[id]9']").attrib["id"]
    rejected(lambda: check_home_rows(home, cut, settings))
    cut = copy.deepcopy(home)
    next(node for node in cut.iter("param") if node.get("value") == "tvshows" and
         node.get("name") == "section").set("value", "movies")
    rejected(lambda: check_home_rows(cut, rows, settings))
    cut = copy.deepcopy(home)
    next(node for node in cut.iter("control") if any(child.get("id") == "28117" for child in node)
         ).find("visible").text = "true"
    rejected(lambda: check_home_rows(cut, rows, settings))
    print("OK places for the rows of add-ons, and nothing of them on Home by default")
    check_home_search(ET.parse(skin / "xml/Custom_1107_SearchDialog.xml"),
                      ET.parse(skin / "xml/Includes.xml"))
    print("OK Home section navigation, labels, optional search and native list binding")
    check_video_navigation(skin)
    print("OK video actions, plot and metadata with or without a cast")
    check_video_details(skin)
    print("OK media details entry and return with a missing or updated codec")
    check_failures(tmp, estuary, skin)
    check(hashes(estuary) == original, "Estuary changed")
    print("OK Estuary unchanged")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("estuary", type=Path)
    parser.add_argument("system", type=Path)
    parser.add_argument("--before-registration", action="store_true",
                        help="the supplied system predates registration of the Hades skin")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        exercise(Path(work), args.estuary.absolute(), args.system.absolute(),
                 args.before_registration)
