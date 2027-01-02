# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Exercise both host tools on staged inputs without modifying either input."""

import argparse
import copy
import hashlib
import itertools
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from xml.etree import ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_format  # noqa: E402
import check_home_player  # noqa: E402
import check_look  # noqa: E402
import check_pieces  # noqa: E402
import check_television  # noqa: E402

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
          "[Control.HasFocus(70046) | Control.HasFocus(70146)] + VideoPlayer.HasSubtitles + !Integer.IsGreater(VideoPlayer.AudioStreamCount,0)" and
          combined[0].text == "$LOCALIZE[287] $VAR[HadesOvSubtitlesVar]", "subtitle hint without audio")


def check_chapter_heading(xml, variables):
    """With no logo, a chapter uses the second line and the episode stays on the first."""
    head = ET.parse(xml / "Custom_1109_TopBarOverlay.xml")
    labels = [e for e in head.iter("control") if e.findtext("label") == "$VAR[NowPlayingBreadcrumbsVar]"]
    check(len(labels) == 1 and labels[0].findtext("scroll") == "true", "let long episode names scroll")
    rows = variables.findall("./variable[@name='NowPlayingBreadcrumbsVar']/value")
    episodes = [v for v in rows if "VideoPlayer.Content(episodes) +" in v.get("condition", "")
                and not v.get("condition").startswith("!")]
    check(len(episodes) == 2 and episodes[0].get("condition") == episodes[1].get("condition") +
          " + Player.ChapterCount + !String.IsEmpty(VideoPlayer.Title)" and
          episodes[1].get("condition") == "VideoPlayer.Content(episodes) + Window.IsActive(fullscreenvideo)",
          "only episodes with a title and chapters need the compact heading")
    check(episodes[0].text == "$INFO[VideoPlayer.Season,,×]$VAR[HadesPlayerEpisodeVar,,    ]"
          "$INFO[VideoPlayer.Title]$INFO[VideoPlayer.TVShowTitle,    ]$INFO[VideoPlayer.Year, (,)]" and
          episodes[1].text == "$INFO[VideoPlayer.TVShowTitle]$INFO[VideoPlayer.Year, (,)]",
          "episode, series and year on one line, without empty prefixes")


def exercise_chapter_heading(skin):
    xml = skin / "xml"
    variables = ET.parse(xml / "Variables.xml")
    check_chapter_heading(xml, variables)
    for missing in ("Player.ChapterCount", "$INFO[VideoPlayer.Title]"):
        cut = copy.deepcopy(variables)
        row = next(e for e in cut.findall("./variable[@name='NowPlayingBreadcrumbsVar']/value")
                   if "Player.ChapterCount" in e.get("condition", ""))
        row.set("condition", row.get("condition").replace(missing, ""))
        row.text = row.text.replace(missing, "")
        rejected(lambda: check_chapter_heading(xml, cut))


OWN_BUTTONS = ("70056", "70046", "70049", "70057")
# (as an icon, each has another number: see check_player_keys)
AS_ICON = {number: str(int(number) + 100) for number in OWN_BUTTONS}
LINE = "$EXP[HadesFilmLine]"


def with_own_buttons(osd, parts, icons):
    """The controls of the player as they are seen: those of Hades in the line under the title, or as icons among the others
    (None: both, as Kodi loads them)."""
    osd = copy.deepcopy(osd)
    includes = {i.get("name"): i for i in parts.findall("./include")}
    def pill(use):
        include = includes["HadesFilmPill"]
        given = {q.get("name"): q.get("value") or q.text or "" for q in include.findall("param") + use.findall("param")}
        fill = lambda text: re.sub(r"\$PARAM\[(\w+)\]", lambda m: given[m[1]], text) if text else text
        made = copy.deepcopy(include.find("definition"))
        for one in made.iter():
            one.text = fill(one.text)
            for name, value in one.attrib.items():
                one.set(name, fill(value))
        return list(made)
    def expand(node):
        for at, child in reversed(list(enumerate(list(node)))):
            name = (child.text or "").strip()
            if child.tag == "include" and child.get("content") == "HadesFilmPill":
                node.remove(child)
                for more, part in enumerate(pill(child)):
                    node.insert(at + more, part)
                    expand(part)
            elif child.tag == "include" and (name.startswith("HadesOwn") or name == "HadesFilmLine"):
                node.remove(child)
                check(child.get("condition") is None, f"{name}: always loaded")
                if name.startswith("HadesOwnClick") or icons is None or (name == "HadesFilmLine") != icons:
                    for more, part in enumerate(includes[name]):
                        node.insert(at + more, copy.deepcopy(part))
                        expand(node[at + more])
            else:
                expand(child)
    expand(osd.getroot())
    return osd


def check_own_buttons(xml, parts=None, source=None, head=None):
    """What the player has of Hades: one line under the title, or the same buttons as icons where that place is taken."""
    parts = parts or ET.parse(xml / "Includes_HadesPlayback.xml")
    source = source or ET.parse(xml / "VideoOSD.xml")
    head = head or ET.parse(xml / "Custom_1109_TopBarOverlay.xml")
    line, icons = (with_own_buttons(source, parts, way) for way in (False, True))
    row = line.find(".//control[@id='204']")
    buttons = [b for b in row.findall("control") if b.get("type") == "radiobutton"]
    check([b.get("id") for b in buttons] == list(OWN_BUTTONS) and icons.find(".//control[@id='204']") is None,
          "a line for what the player has of Hades")
    # Kodi goes from one control of a list to the next by their numbers, and passes over what cannot have the focus
    ids = [b.get("id") for b in row.findall("control")]
    check(all(ids) and len(set(ids)) == len(ids), "a number for each part of the line")
    check(row.findtext("defaultcontrol") == OWN_BUTTONS[0] and row.find("defaultcontrol").get("always") == "true" and
          [row.findtext(way) for way in ("onleft", "onright")] == ["204", "204"], "the line begins at its first and goes round")
    names = {v.get("condition"): v.text for v in ET.parse(xml / "Variables.xml").find("./variable[@name='OSDHelpTextVar']")}
    # each one is a pill, as wide as what it holds: its picture, which is that of the icon, what it says, and what matters less
    check([(b.findtext("label"), b.findtext("label2") or None) for b in buttons] ==
          [("$VAR[HadesLinePicture]", "$VAR[HadesLineDetail]"), ("$VAR[HadesLineSound]", "$VAR[HadesLineLanguage]"),
           ("$VAR[HadesLineRate]", None), (names["Control.HasFocus(70057) | Control.HasFocus(70157)"], None)], "what the line says")
    check(all(b.findtext("hadespill") == "true" and b.findtext("width") == "auto" and b.find("width").get("max") for b in buttons) and
          all(b.findtext(t) for b in buttons for t in ("texturefocus", "texturenofocus")), "each one is a pill")
    for button in buttons:
        number = button.get("id")
        icon = icons.find(f".//control[@id='{AS_ICON[number]}']")
        told = names[f"Control.HasFocus({number}) | Control.HasFocus({AS_ICON[number]})"]
        check(icon.find("include/param[@name='label']").get("value") == told, f"the name of {number}")
        drawing = icon.find("include/param[@name='texture']").get("value")
        check({button.findtext(f"textureradio{at}") for at in ("onfocus", "offfocus", "onnofocus", "offnofocus")} == {drawing},
              f"the picture of {number}")
        check([(c.get("condition"), c.text) for c in button.findall("onclick")] ==
              [(c.get("condition"), c.text) for c in icon.findall("onclick")] != [], f"what {number} does")
        check(button.findtext("visible") is None and icon.findtext("visible") == "!" + LINE, f"{number}: once")
    # its place: with the title, and never where the analyser or the technical details have it
    where = parts.find("./expression[@name='HadesFilmLine']").text
    check(where == "!Window.IsActive(hadesscopes) + !Window.IsVisible(playerprocessinfo)", "where the line is")
    group = next(g for g in source.findall("./controls/control[@type='group']")
                 if any(i.text == "HadesFilmLine" for i in g.findall("include")))
    check(LINE in [v.text for v in group.findall("visible")] and "HadesOsdInsetDown" in [i.text for i in group.findall("include")] and
          group.findtext("visible") == source.find("./controls/control[@type='group']/[height='180']").findtext("visible"),
          "the line goes with the controls and with the title")
    title = next(g for g in head.iter("control") if any("HadesOsdHeader" in a.get("condition", "") for a in g.findall("animation")))
    drop = max(int(a.get("end").split(",")[1]) for a in title.findall("animation"))
    foot = max(int(c.findtext("top") or 0) + max(int(e.findtext("top") or 0) + int(e.findtext("height") or 0)
               for e in [c] + c.findall("control")) for c in title.findall("control"))
    top, height = int(row.findtext("top")), int(row.findtext("height"))
    check(top >= drop + foot, f"the line at {top} under the title, which ends at {drop + foot}")
    said = [c for c in parts.findall("./include[@name='HadesFilmLine']/control[@type='label']")]
    called = [(v.get("condition"), v.text or "") for v in parts.find("./variable[@name='HadesLineName']")]
    # (the analyser says its own name in its pill, and what is sent does where there is no rate to tell)
    check(called[0] == ("Control.HasFocus(70057) | [Control.HasFocus(70049) + String.IsEmpty(Player.Process(videofps))]", "") and
          called[-1][0] is None and called[-1][1].startswith("$VAR[OSDHelpTextVar]"), "the name of a button, not twice")
    check(len(said) == 1 and said[0].findtext("label") == "$VAR[HadesLineName]" and int(said[0].findtext("top")) >= top + height and
          said[0].findtext("visible") == "ControlGroup(204).HasFocus" and
          [(v.get("condition"), v.text) for v in parts.find("./variable[@name='HadesOsdNameVar']")][0] ==
          ("ControlGroup(204).HasFocus", None), "the name of the one in focus, once")
    shade = [(i.findtext("visible"), int(i.findtext("height"))) for i in head.iter("control")
             if i.findtext("texture") == "hades/fade.png"]
    check(shade == [("!Window.IsVisible(videoosd) | !" + LINE, 400), ("Window.IsVisible(videoosd) + " + LINE, 640)],
          "the shade behind the line")
    # the keys go round: the controls, the track, the line
    for number in ("201", "202", "203", "602"):
        check([(d.get("condition"), d.text) for d in source.find(f".//control[@id='{number}']").findall("ondown")] ==
              [(LINE, "204"), (None, "noop")], f"down from {number}")
    track = source.find(".//control[@id='87']")
    check([(d.get("condition"), d.text) for d in track.findall("onup")] == [(LINE, "204"), (None, "200")] and
          track.findtext("ondown") == "200" and row.findtext("onup") == "200" and
          [(d.get("condition"), d.text) for d in row.findall("ondown")] ==
          [("Player.SeekEnabled", "87"), ("!Player.SeekEnabled", "200")], "the line, the track and the controls, round")
    # what is behind the controls goes down to the foot of the screen, that a bright picture does not show under it
    seek = ET.parse(xml / "DialogSeekBar.xml")
    place = {a.get("condition"): -int(a.get("end").split(",")[1])
             for a in parts.findall("./include[@name='HadesOsdPlace']/animation")}
    grounds = seek.findall(".//control[@id='74918']/control[@type='image']")
    top = 1080 - int(seek.findtext(".//control[@id='74918']/height"))
    check(len(grounds) == 4, "grounds of the controls")
    for ground in grounds:
        seen = " + ".join(v.text for v in ground.findall("visible"))
        lift = (place["$EXP[HadesOsdLive]"] if " + VideoPlayer.Content(LiveTV)" in seen else
                place["$EXP[HadesOsdFilm]"] if " + $EXP[HadesOsdFilm]" in seen else 0)
        foot = top + int(ground.findtext("top")) + int(ground.findtext("height")) - lift
        check(foot >= 1080, f"the ground of the controls ends at {foot}")


# what the buttons of the player ask to be there, and what answers it in check_player_keys
KEYS = {"Player.HasSceneMarkers": "never", "Player.ChapterCount": "chapters", "Integer.IsGreater(VideoPlayer.PlaylistLength,1)": "never",
        "Player.SeekEnabled": "seek", "VideoPlayer.Content(livetv)": "live", "Player.PauseEnabled": "pause",
        "Control.HasFocus(602)": "never", "VideoPlayer.HasEPG": "live", "PVR.IsTimeShift": "never",
        "PVR.CanRecordPlayingChannel": "live", "Integer.IsGreater(VideoPlayer.AudioStreamCount,1)": "sound",
        "VideoPlayer.HasSubtitles": "subtitles", "VideoPlayer.HasMenu": "menu", "Player.Process(disctopmenu)": "menu",
        "!String.IsEmpty(Player.Process(disccommentary))": "never", "String.IsEmpty(Player.Process(disccommentary))": "always",
        "!String.IsEmpty(Window(Home).Property(hades.episodes))": "chapters", "VideoPlayer.IsStereoscopic": "never",
        "VideoPlayer.HasTeletext": "live", LINE: "line"}


def check_player_keys(xml, parts=None, source=None):
    """Left and right go along the buttons of the player that are seen, each once, whatever is hidden between them, and
    never up to the line under the title. As CGUIWindow::OnMove() goes: by the numbers, on from a control that is hidden in
    the same direction, and to the first one with that number that can have the focus."""
    parts = parts or ET.parse(xml / "Includes_HadesPlayback.xml")
    osd = with_own_buttons(source or ET.parse(xml / "VideoOSD.xml"), parts, None)
    above = {child: parent for parent in osd.iter() for child in parent}
    controls = [c for c in osd.iter("control") if c.get("id")]
    rows = [osd.find(f".//control[@id='{n}']") for n in ("201", "203", "202")]
    for known in itertools.product((False, True), repeat=8):
        facts = dict(zip(("chapters", "sound", "subtitles", "menu", "seek", "live", "pause", "line"), known))
        if facts["live"] and facts["menu"]:
            continue
        facts |= {"never": False, "always": True}
        now = {name: facts[key] for name, key in KEYS.items()}

        def seen(node):
            while node is not None:
                # (both parts go away together for the windows over the film, which is not what is asked here)
                if not all(holds(v.text, now) for v in node.findall("visible") if "SliderDialog" not in v.text):
                    return False
                node = above.get(node)
            return True

        def going(node, way):
            """Where a control sends the focus: a row gives its buttons the one before and the one after."""
            row = above[node]
            if row.get("type") == "grouplist":
                among = row.findall("control")
                at = among.index(node) + (1 if way == "onright" else -1)
                if 0 <= at < len(among):
                    return among[at].get("id")
                node = row
            return next((t.text for t in node.findall(way) if t.get("condition") is None or holds(t.get("condition"), now)), None)

        def move(number, way):
            before, node = [], next(c for c in controls if c.get("id") == number and seen(c))
            while True:
                before.append(number)
                number = going(node, way)
                check(number is not None and number not in before, f"{way} from {before[0]} goes nowhere: {facts}")
                same = [c for c in controls if c.get("id") == number]
                check(same, f"{way} from {before[0]}: no control {number}")
                node = next((c for c in same if seen(c)), None)
                if node is not None:
                    return number
                node = same[0]

        visible = [b.get("id") for row in rows for b in row.findall("control") if seen(b)]
        # (the button that plays is inside a group, which is the one in the row)
        for way, wanted in (("onright", visible[1:] + visible[:1]), ("onleft", visible[-1:] + visible[:-1])):
            for button, after in zip(visible, wanted):
                check(move("602" if button == "698" else button, way) == after, f"{way} from {button} is {after}: {facts}")


def exercise_own_buttons(xml):
    check_own_buttons(xml)
    check_player_keys(xml)
    # (the numbers that the icons had, which were those of the line: issue #105)
    same = ET.parse(xml / "Includes_HadesPlayback.xml")
    same.find("./include[@name='HadesOwnIcon70049']/control").set("id", "70049")
    rejected(lambda: check_player_keys(xml, parts=same))
    closed = ET.parse(xml / "VideoOSD.xml")
    closed.find(".//control[@id='203']/onleft").text = "70057"
    rejected(lambda: check_player_keys(xml, source=closed))
    loaded = {"parts": "Includes_HadesPlayback.xml", "source": "VideoOSD.xml", "head": "Custom_1109_TopBarOverlay.xml"}
    def broken(which, change):
        tree = ET.parse(xml / loaded[which])
        change(tree)
        rejected(lambda: check_own_buttons(xml, **{which: tree}))
    line = "./include[@name='HadesFilmLine']/control[@id='204']"
    pill = line + "/include[{}]/param[@name='{}']"
    broken("parts", lambda t: t.find(pill.format(2, "id")).set("value", "70056"))
    broken("parts", lambda t: t.find(pill.format(3, "texture")).set("value", "hades/sound.png"))
    broken("parts", lambda t: t.find(pill.format(2, "label2")).set("value", "$VAR[HadesLineSound]"))
    broken("parts", lambda t: t.find(line).remove(t.find(line + "/include[4]")))
    broken("parts", lambda t: setattr(t.find("./include[@name='HadesFilmPill']/definition/control/hadespill"), "text", "false"))
    broken("parts", lambda t: t.find("./variable[@name='HadesLineName']").remove(t.find("./variable[@name='HadesLineName']/value")))
    broken("parts", lambda t: setattr(t.find(line + "/top"), "text", "150"))
    broken("parts", lambda t: setattr(t.find(line + "/defaultcontrol"), "text", "70057"))
    broken("parts", lambda t: setattr(t.find("./expression[@name='HadesFilmLine']"), "text", "!Window.IsActive(hadesscopes)"))
    broken("parts", lambda t: setattr(t.find("./include[@name='HadesOwnIcon70049']/control/visible"), "text", "true"))
    broken("parts", lambda t: t.find("./variable[@name='HadesOsdNameVar']").remove(t.find("./variable[@name='HadesOsdNameVar']/value")))
    broken("source", lambda t: setattr(t.find(".//control[@id='87']/onup"), "text", "200"))
    broken("source", lambda t: setattr(t.find(".//control[@id='602']/ondown"), "text", "noop"))
    broken("head", lambda t: [setattr(i.find("height"), "text", "400") for i in t.iter("control")
                              if i.findtext("texture") == "hades/fade.png"])


def check_playback(skin):
    exercise_chapter_heading(skin)
    exercise_own_buttons(skin / "xml")
    for icons in (False, True):
        check_player(skin, icons)


def check_player(skin, icons):
    xml = skin / "xml"
    osd = with_own_buttons(ET.parse(xml / "VideoOSD.xml"), ET.parse(xml / "Includes_HadesPlayback.xml"), icons)
    seek = ET.parse(xml / "DialogSeekBar.xml")
    pause = ET.parse(xml / "Custom_1109_TopBarOverlay.xml")
    cues = ET.parse(xml / "VideoOSDBookmarks.xml")
    parts = ET.parse(xml / "Includes_HadesPlayback.xml")
    choices = ET.parse(xml / "Includes_SettingsDialog.xml").find(
        "./include[@name='SettingsDialogStreamSelectionContent']")

    def widget(tree, number):
        # (the icons of Hades have numbers of their own: issue #105)
        number += 100 if icons and str(number) in OWN_BUTTONS else 0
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
    check(osd.findtext("defaultcontrol") == "70048" and
          osd.find("defaultcontrol").get("always") == "true" and
          not widget(osd, 70048).findall("visible") and not widget(osd, 70048).findall("enable") and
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
    for number, command in ((70049, "ActivateWindow(playerprocessinfo)"), (70056, "PlayerControl(HadesFilm)"),
                            (70057, "PlayerControl(HadesScopes)")):
        check(actions(widget(osd, number)) == [(None, "Dialog.Close(VideoOSD)"), (None, command)], command)
    node = widget(osd, 70061)
    check(actions(node) == [(None, "Dialog.Close(VideoOSD)"), (None, "Action(DiscTopMenu)")] and
          node.findtext("visible") == "Player.Process(disctopmenu)", "main menu of a disc")
    names = ET.parse(xml / "Variables.xml").find("./variable[@name='OSDHelpTextVar']")
    check([n.text for n in names if n.get("condition") == "Control.HasFocus(70061)"] ==
          [node.find("include/param[@name='label']").get("value")], "name of the main menu of a disc")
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
        # (live television; a disc, with its two menus; its commentary: never with live television nor without a disc)
        for live, disc, commentary in ((True, False, False), (False, False, False), (False, True, False),
                                       (False, True, True)):
            sizes = []
            for button in group.findall("control"):
                visible = [v.text.lower() for v in button.findall("visible")]
                if live and any("!videoplayer.content(livetv)" in v for v in visible):
                    continue
                if not live and any(v.startswith("videoplayer.content(livetv)") for v in visible):
                    continue
                # The commentary of a Blu-ray is never there with 3D, nor a disc with teletext.
                if any(("!videoplayer.hasmenu" in v) if disc else
                       ("videoplayer.hasmenu" in v and "!videoplayer.hasmenu" not in v) or
                       "player.process(disctopmenu)" in v for v in visible):
                    continue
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
    focused = panel.find("focusedlayout/include/param[@name='focused']")
    check(focused is not None and focused.get("value") == "true", "the ring of the focused chapter")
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
    called = [{entry.text for entry in font.findall("font/name")} for font in fonts]
    check(called[0] == called[1], f"fonts that are in one set only: {sorted(called[0] ^ called[1])}")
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
    check(names, "Hades artwork")
    check_look.check_artwork(names, {p.name for p in (skin / "media/hades").glob("*.png")})
    check_look.check_large({p.name for p in (skin / "media/hades/large").glob("*.png")})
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
    # (Kodi takes the first one whose condition is true: the first row that has something)
    rows = [(f"Integer.IsGreater(Container({row}).NumItems,0)", row) for row in check_pieces.ROWS]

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
        check(moves(origin, "ondown") == [(cast, "50"), *rows, (None, "4000")],
              f"cast, other titles or information from {origin}")
    for direction in ("onleft", "onright"):
        check(moves(5001, direction) == [(None, "5000")], "play to the other actions")
        check(moves(5000, direction) == [(None, "5001")], "the other actions to play")
    check(moves(138, "ondown") == [(None, "5001")], "plot to actions")
    check(moves(50, "onup") == [(None, "5000")], "cast to actions")
    check(moves(50, "ondown") == [*rows, (None, "4000")], "cast to other titles or information")
    check(moves(4000, "onup") == [*reversed(rows), (cast, "50"), (None, "5001")], "information to other titles, cast or actions")
    check(moves(4000, "ondown") == [(None, "5001")], "information to actions")
    # What a move lands on may be faded, never hidden: Kodi does not focus a hidden control.
    parents = {child: parent for parent in dialog.iter() for child in parent}
    for control in (138, 5000, 5001, 50):
        node = dialog.find(f".//control[@id='{control}']")
        while node is not None:
            check(all("4000" not in (v.text or "") and "Info.Below" not in (v.text or "") for v in node.findall("visible")),
                  f"{control} within reach of the information")
            node = parents.get(node)
    # The button of Kodi that plays, and nothing else, behind the visible one
    play = dialog.find(".//control[@id='5001']")
    check([c.text for c in play.findall("onclick")] == ["SendClick(8)"], "play")
    hidden = {int(c.get("id")) for c in dialog.findall("./controls/control") if c.get("id")}
    check(hidden >= {6, 7, 8, 10, 11, 13, 14, 15, 16}, "buttons of Kodi")
    clicks = [c.text for c in dialog.findall(".//control[@id='5000']/content/item/onclick")]
    for button in (6, 7, 10, 11, 13, 14, 15):
        check(f"SendClick({button})" in clicks, f"an action for the button {button} of Kodi")
    # Who takes part in it has a page here (CGUIWindowHadesPage): nothing is installed to see it, nor enabled.
    check(not any(word in (c.text or "") for c in dialog.iter("onclick") for word in ("InstallAddon", "EnableAddon")),
          "the information installs nothing")
    check(not any("call=person" in (p.get("value") or p.text or "") for p in dialog.iter()), "people of an add-on")
    for control, button in (("147", 13), ("148", 16)):
        call = next(i for i in dialog.iter("include")
                    if any(p.get("name") == "control_id" and p.get("value") == control for p in i.findall("param")))
        said = {p.get("name"): p.get("value") for p in call.findall("param")}
        check([said[k] for k in ("onclick_condition", "onclick", "altclick_condition", "altclick")] ==
              ["true", f"SendClick({button})"] * 2, "who directed and who wrote it")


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


def check_info_strip(parts, top, seek, panel, classic):
    # Only the built-in information plate uses the band. Keep the original
    # real-time seek controls and make the top overlay yield to one heading.
    guard = "$EXP[HadesInfoStrip]"
    check(parts.findtext("./expression[@name='HadesInfoStrip']") ==
          "String.Contains(Window(Home).Property(hades.osd.insetsteps),_128_) + "
          "Window.IsVisible(DialogPlayerProcessInfo.xml)", "projected plate only")
    check(all(e.get("hadesband") == "true" for e in (panel, seek)) and
          classic.get("hadesband") is None, "only the two windows sharing the band")
    group = seek.find("./controls/control[@id='74918']")
    check(group is not None and group.findtext("bottom") == "0" and group.findtext("height") == "190" and
          group.find("./include[@content='HadesInfoHeading']") is not None and
          "HadesOsdInsetUp" in [tag.text for tag in group.findall("include")], "seek row and anchor")
    heads = [g for g in top.findall("./controls/control")
             if any(n.text == "$VAR[NowPlayingBreadcrumbsVar]" for n in g.iter("label"))]
    check(len(heads) == 1 and "!" + guard in [v.text for v in heads[0].findall("visible")],
          "one visible title")
    for child in group.findall("control"):
        if child.get("type") in ("image", "label") or any(n.text == "MediaFlags" for n in child.iter("include")):
            check("!" + guard in [v.text for v in child.findall("visible")], "normal seek labels hidden")
    for number in (401, 403):
        items = seek.findall(f".//control[@id='{number}']")
        check(len(items) == 1 and items[0].get("type") == "slider" and items[0] in group.iter(),
              "same progress marker")
        y = int(items[0].findtext("top"))
        check(61 <= y and y + int(items[0].findtext("height")) <= 97, "progress below heading")
    for move in group.findall("animation"):
        if move.get("end") == "0,44" or move.text == "VisibleChange":
            check("!" + guard in move.get("condition", ""), "no slide across the plate")
    row = parts.find("./include[@name='HadesInfoHeading']/definition/control")
    check(row is not None and row.findtext("visible") == guard and row.findtext("top") == "25" and
          row.findtext("height") == "72", "heading starts at the projected edge")
    labels = row.findall("./control[@type='label']")
    check(len(labels) == 5 and all(e.findtext("height") == "36" and e.findtext("scroll") == "true"
                                  and e.findtext("font") in ("HadesPanel", "HadesPanelHead")
                                  for e in labels), "scroll long titles and chapters at normal size")
    for title in labels[:2]:
        right = 0
        for item in [title, *labels[2:]]:
            left = int(item.findtext("left"))
            check(left >= right + 12, "separate reading columns")
            right = left + int(item.findtext("width"))
        check(right <= 1828, "reserve the mute indicator")
    check([e.findtext("label") for e in labels] == ["$VAR[HadesStripTitle]"] * 2 +
          ["$VAR[HadesStripDetail]$VAR[HadesStripFlags,    ]", "$VAR[HadesStripTime]",
           "$INFO[System.Time]$VAR[HadesStripEnd,    ]"], "heading, chapter, position and clock")
    fields = parts.findtext("./variable[@name='HadesStripDetail']/value")
    check(fields and all(f"$INFO[Player.{name}," in fields for name in ("Chapter", "ChapterCount", "ChapterName")),
          "chapter and name")


def exercise_info_strip(skin):
    xml = skin / "xml"
    files = ("Includes_Animations.xml", "Custom_1109_TopBarOverlay.xml", "DialogSeekBar.xml",
             "DialogPlayerProcessInfo.xml", "DialogPlayerProcessInfoKodi.xml")
    roots = [ET.parse(xml / f).getroot() for f in files]
    check_info_strip(*roots)
    for index, path, value in (
            (0, "./expression[@name='HadesInfoStrip']", "Window.IsVisible(playerprocessinfo)"),
            (0, "./include[@name='HadesInfoHeading']/definition/control/control[@type='label']/width", "880"),
            (0, "./include[@name='HadesInfoHeading']/definition/control/control[@type='label']/scroll", "false"),
            (0, "./variable[@name='HadesStripDetail']/value", "$INFO[Player.Chapter]"),
            (2, ".//control[@id='401']/top", "60"),
            (2, ".//control[@id='403']/height", "70")):
        altered = list(roots)
        altered[index] = copy.deepcopy(roots[index])
        item = altered[index].find(path)
        check(item is not None and item.text != value, "distinct projected layout fault")
        item.text = value
        rejected(lambda: check_info_strip(*altered))


def check_subtitle_rows(skin, system):
    # The summary and the audio page of the player information, which are
    # Kodi's for every skin, must describe the same track, including an
    # external subtitle without a language or codec.
    active = "VideoPlayer.HasSubtitles + VideoPlayer.SubtitlesEnabled"
    lang = "VideoPlayer.SubtitlesLanguage"
    # (Kodi says the language in words as SubtitleLanguageEx, without the "s" of the code)
    words = "VideoPlayer.SubtitleLanguageEx"
    known = f"{active} + !String.IsEmpty({words}) + !String.IsEqual({lang},und)"
    codec = "$VAR[HadesFilmSubtitleCodecVar, (,)]"
    variables = ET.parse(system / "hades/HadesIncludes.xml")
    choices = variables.findall("./variable[@name='HadesOvSubtitlesVar']/value")
    check([(v.get("condition"), v.text) for v in choices] == [
        (known, f"$INFO[{words}]" + codec),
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
        written = f"[$EXP[{name[:-len('Title')]}Written]] + "
        entries = [c for c in home.iter("control") if c.findtext("label") == f"$VAR[{name}]"]
        check(len(entries) == 3, f"{name} title variants")
        probe, single, wrapped = entries
        test = f"Integer.IsGreater(Container({key}).NumPages,1)"
        check(probe.get("type") == "textbox" and probe.get("id") == str(key) and
              probe.findtext("visible") == "false" and probe.findtext("font") == "HadesTitle" and
              len({c.findtext("width") for c in entries}) == 1, f"{name} measure")
        check(single.get("type") == "label" and single.findtext("visible") == written + "!" + test and
              single.findtext("font") == probe.findtext("font") and
              single.findtext("scroll", "false") == "false", f"{name} single")
        scroll = wrapped.find("autoscroll")
        check(wrapped.get("type") == "textbox" and wrapped.findtext("visible") == written + test and
              wrapped.findtext("font") == "HadesLongTitle" and
              int(wrapped.findtext("height")) >= 120 and
              int(wrapped.findtext("top")) + int(wrapped.findtext("height")) <= 166 and
              scroll is not None and scroll.text == "true" and int(scroll.get("delay")) >= 6000,
              f"{name} wrapped")


def check_title_line(home, titles, first):
    """What every page of Home says of a title: its logotype, or its name, and one line below, for a film and for an episode."""
    pages = {"HadesFirst": 28210, "HadesHero": 28101, "HadesRail": 28104, "HadesHome": 28113}
    uses = {}
    for page in (home, first):
        for use in page.iter("include"):
            if use.get("content") in ("HadesTitleLine", "HadesTitleLogo"):
                given = {p.get("name"): p.get("value") for p in use.findall("param")}
                name = given.get("name") or given["visible"][len("$EXP["):-len("Logo]")]
                uses[use.get("content"), name] = given
    check(sorted(uses) == sorted((kind, name) for kind in ("HadesTitleLine", "HadesTitleLogo") for name in pages),
          "a title is told of in the same way in the four pages")
    of = {e.get("name"): "".join(e.itertext()) for e in titles.iter() if e.tag in ("expression", "variable")}
    for name, source in pages.items():
        item = f"Container({source}).ListItem"
        check(uses["HadesTitleLine", name]["list_id"] == str(source) and
              uses["HadesTitleLogo", name]["item"] == item, f"the title of the list {source}")
        check(of[name + "Logo"].endswith(f"!Skin.HasSetting(hades_text_titles) + !String.IsEmpty({item}.Art(hades.logo))") and
              of[name + "Written"] == f"Skin.HasSetting(hades_text_titles) | [String.IsEmpty({item}.Art(hades.logo)) + "
              f"String.IsEmpty({item}.Art(hades.logo.wait))]", f"a title is a logotype or is written {source}")
        episode = next(v for v in titles.iter("variable") if v.get("name") == name + "FactsVar").find("value")
        check(episode.get("condition") == f"[$EXP[{name}Episode]] + !String.IsEmpty({item}.Episode)" and
              all(part in episode.text for part in (f"$INFO[{item}.Season,", f"$VAR[{name}NumberVar]",
                                                    f"$INFO[{item}.Premiered,", f"$VAR[{name}LengthVar,")),
              f"number, date and length of an episode {source}")
        check("".join(of[name + "NumberVar"].split()) == f"$INFO[{item}.Episode,0]$INFO[{item}.Episode]",
              f"the number of an episode in two digits {source}")
        check(all(part in of[name + "FactsVar"] for part in (f"$INFO[{item}.Year]", f"$INFO[{item}.Genre,")) and
              f"{item}.Duration(mins)" in of[name + "LengthVar"], f"year, length and genre of a film {source}")
    check([name for name in pages if uses["HadesTitleLine", name].get("named") == "false"] == ["HadesFirst"],
          "the name of an episode in the line, but for the first page, that has it below")
    line = titles.find("include[@name='HadesTitleLine']/definition/control")
    shown = ET.tostring(line, encoding="unicode")
    check(line.get("type") == "grouplist" and int(line.findtext("height")) == 44 and
          all(part in shown for part in (".ListItem.Rating]", "FactsVar]", ".ListItem.Title]", "SizeVar]", "Hdr1Var]",
                                         "Hdr2Var]", "SoundVar]")) and
          shown.count("!Skin.HasSetting(hide_mediaflags)") == 4, "note, facts, name and badges in the line")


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
    shade, tall = text[0].findall("control")
    lines = parts.find("./include[@name='HadesCardLines']")
    kicker, name = lines.findall("definition/control")
    check([c.tag for c in text[0]][1:] == ["control", "include", "include", "control"] and
          shade.findtext("texture") == "hades/cardfade.png" and
          shade.find("texture").get("diffuse") == "$PARAM[mask]" and
          kicker.findtext("label") == "$PARAM[kicker]" and kicker.find("scroll") is None,
          "card caption over a shade")
    check(name.findtext("label") == "$PARAM[name]" and
          name.findtext("scroll") == "focus" and name.findtext("visible") == "!$PARAM[tall]", "stable card titles")
    # Two lines that touch go back to the letters of the skin: with large ones they are further apart.
    usual = {p.get("name"): p.text for p in lines.findall("param")}
    uses = {}
    for use in text[0].findall("include"):
        given = {p.get("name"): p.get("value") for p in use.findall("param")}
        check(use.get("content") == "HadesCardLines" and
              all(given.get(key) == f"$PARAM[{key}]" for key in ("kicker", "name", "tall")), "the lines of a card")
        uses[use.get("condition")] = {**usual, **given}
    large = "Skin.String(hades_text,large)"
    check(set(uses) == {large, "!" + large}, "the lines of a card, once in each size of the text")
    apart = {key: int(given["kicker_bottom"]) - int(given["name_bottom"]) for key, given in uses.items()}
    check(apart[large] >= 50 and apart[large] > apart["!" + large], f"large lines of a card are apart {apart}")
    # A poster is narrow: its name goes on in a second line instead of being cut. Two lines of it are 86 high.
    font = next(f for f in ET.parse(xml / "Font.xml").iter("font") if f.findtext("name") == "HadesMeta")
    glyph = ET.parse(xml / "Includes_HadesViews.xml").find("./include[@name='HadesCardGlyph']/definition/control/control[@type='textbox']")
    check(tall.get("type") == "textbox" and tall.findtext("visible") == "$PARAM[tall]" and tall.findtext("label") == "$PARAM[name]" and
          all(box.findtext("font") == "HadesMeta" and box.findtext("wholelines") == "true" and
              int(box.findtext("height")) >= 2 * 1.45 * int(font.findtext("size")) for box in (tall, glyph)), "two lines for the name of a poster")
    given = [i.get("name") for file in sorted(xml.glob("*.xml")) for i in ET.parse(file).findall("./include")
             if any(p.get("name") == "mask" and p.get("value") == "hades/mask-poster.png" for p in i.iter("param")) and
             any(p.get("name") == "name_visible" for p in i.iter("param")) and
             not any(p.get("name") == "tall" and p.get("value") == "true" for p in i.iter("param"))]
    check(not given, f"every poster that says its name has both lines: {given}")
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
         "$INFO[ListItem.Season,,×]$VAR[HadesEpisodeVar,,    ]$INFO[ListItem.Title]"),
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
    for path, row, name in zip(paths[:2], ("28101", "28104"), ("Resume", "Latest")):
        var = "Hades" + name + "Backdrop"
        source = "Container(" + row + ").ListItem"
        active = "$EXP[" + var + "Available]"
        check(active in path.get("condition") and path.text == "$VAR[" + var + "]" and
              any(active in (control.findtext("visible") or "") and
                  control.findtext("texture") == "hades/veil.png" for control in home.iter("control")),
              "backdrop and veil follow the same row " + row)
        sequence = includes.findall("./variable[@name='" + var + "']/value")
        check([item.text for item in sequence] == ["$INFO[" + source + ".Art(fanart)]",
              "$INFO[" + source + ".Art(landscape)]", scene] and
              "String.IsEqual(" + source + ".DBType,movie)" in sequence[1].get("condition") and
              sequence[-1].get("condition") is None, "wide movie art before the default " + row)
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


def holds(condition, facts):
    """Whether a condition of the skin is true, where each of its names is known."""
    for name in sorted(facts, key=len, reverse=True):
        condition = condition.replace(name, str(facts[name]))
    text = condition.replace("[", "(").replace("]", ")").replace("|", " or ").replace("+", " and ").replace("!", " not ")
    check(re.fullmatch(r"(?:\s|\(|\)|or|and|not|True|False)+", text) is not None, f"only what is known: {condition}")
    return eval(text, {"__builtins__": {}})


def check_home_search(dialog, includes):
    items = dialog.findall(".//control[@id='9000']/content/item")
    others = ["System.AddonIsEnabled(script.globalsearch)", "System.AddonIsEnabled(plugin.video.youtube)"]
    check([(i.findtext("label"), i.findtext("visible")) for i in items] == [
        ("$LOCALIZE[137]", None), ("$LOCALIZE[31113]", others[0]), ("$LOCALIZE[31145]", None),
        ("$LOCALIZE[31114]", others[1])], "the search of Hades, and those of add-ons that the user has")
    check([(v.get("condition"), v.text) for v in items[0].findall("onclick")] ==
          [(None, "Dialog.Close(all)"), (None, "Skin.HadesHome(search)")], "native search action without a URL")
    check(not any("InstallAddon" in (v.text or "") or "EnableAddon" in (v.text or "") for v in dialog.iter("onclick")),
          "a search installs nothing")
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
    # one frame for each number of searches, and always one of them
    for there in itertools.product((True, False), repeat=2):
        fits = [f for f in frames if holds(f.get("condition"), dict(zip(others, there)))]
        check(len(fits) == 1, "one search frame")
        height = int(fits[0].find("param[@name='height']").get("value"))
        space = height - int(panel.findtext("top")) - int(panel.findtext("bottom"))
        check(height <= 1080 and space == (2 + sum(there)) * int(layouts[0].get("height")) + 9,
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
    # Of two with one name Kodi keeps the first and says nothing: whoever wanted the other draws something else.
    for kind in ("include", "variable", "expression"):
        names = [e.get("name") for root in roots for e in root.iter(kind) if e.get("name")]
        twice = sorted({name for name in names if names.count(name) > 1})
        check(not twice, f"{kind} with a name that another one has: {twice}")


def exercise_includes(roots):
    check_includes(roots)
    for kind in ("include", "variable", "expression"):
        extra = ET.Element("includes")
        extra.append(copy.deepcopy(next(e for root in roots for e in root.iter(kind) if e.get("name"))))
        rejected(lambda: check_includes([*roots, extra]))


def exercise_home_pointer(sheets):
    """Keep the two rows that show partial cards on the drawn-position path in CGUIBaseContainer."""
    def verify(files):
        home = files["Home.xml"]
        rows = [row for row in home.iter("control") if row.get("id") in ("28104", "28113")]
        check(len(rows) == 2 and rows[0].get("id") != rows[1].get("id"), "missing or duplicate Home row")
        marked = {node for root in files.values() for node in root.iter() if "hadespointer" in node.attrib}
        check(marked == set(rows), "unexpected pointer handling on a Home row or another control")
        for row in rows:
            key = row.get("id")
            check(row.get("hadespointer") == "drawn" and row.get("type") == "list" and
                  row.findtext("orientation") == "horizontal", f"pointer selection disabled on row {key}")
            check(all(node.text == "0" for axis in ("offsetx", "offsety") for node in row.findall(axis)),
                  f"offset changes pointer selection on row {key}")
            for tag in ("itemlayout", "focusedlayout"):
                layouts = row.findall(tag)
                check(len(layouts) == 1 and "condition" not in layouts[0].attrib, f"{tag} on row {key}")
            for axis in ("width", "height"):
                size = row.find("itemlayout").get(axis, "")
                check(re.fullmatch(r"[1-9][0-9]*", size) and row.find("focusedlayout").get(axis) == size,
                      f"card {axis} changes pointer selection on row {key}")

    verify(sheets)
    home = sheets["Home.xml"]
    for key in ("28104", "28113"):
        cut = copy.deepcopy(home)
        del cut.find(f".//control[@id='{key}']").attrib["hadespointer"]
        rejected(lambda: verify({"Home.xml": cut}))
    extra = ET.Element("control", hadespointer="drawn")
    rejected(lambda: verify({"Home.xml": home, "Other.xml": extra}))
    for axis in ("width", "height"):
        cut = copy.deepcopy(home)
        card = cut.find(".//control[@id='28104']/focusedlayout")
        card.set(axis, str(int(card.get(axis)) + 1))
        rejected(lambda: verify({"Home.xml": cut}))
    cut = copy.deepcopy(home)
    ET.SubElement(cut.find(".//control[@id='28113']"), "offsetx").text = "1"
    rejected(lambda: verify({"Home.xml": cut}))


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


def check_scroll_bars(roots):
    """The arrows reach the scroll bars, and one that only changes its colour looks like a focus that got lost: all grow."""
    for root in roots:
        for bar in root.iter("control"):
            looks = bar.find("texturesliderbarfocus")
            if bar.get("type") != "scrollbar" or (looks is not None and looks.get("colordiffuse") == "rest"):
                continue
            own = [i.text for i in bar.findall("include")]
            flat = bar.findtext("orientation") == "horizontal"
            check("HiddenObject" in own or ("HadesScrollBarFlat" if flat else "HadesScrollBar") in own,
                  f"scroll bar {bar.get('id')} that does not grow with the focus")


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
    """The controls that CGUIWindowHadesSearch fills: the words, and a list and a button for each row."""
    check(page.findtext("defaultcontrol") == "28200", "the words come first on the search page")
    calls = [{p.get("name"): p.get("value") for p in call.findall("param")}
             for call in page.findall(".//include[@content='HadesSearchRow']")]
    check([(c["n"], c["list"], c["button"]) for c in calls] ==
          [(str(n), str(28200 + n + 100 * (n > 18)), str(28220 + n + 100 * (n > 18))) for n in range(1, 26)],
          "rows of the search page")
    check(len({c["group"] for c in calls}) == len(calls), "a group of its own for each row of the search page")
    # Any row can be one of the thirteen kinds of thing that are here (FIND_GROUPS), each with its icon and its cards.
    kinds = ["films", "series", "channels", "recordings", "genres", "sets", "people", "episodes", "artists", "albums", "songs",
             "musicvideos", "settings"]
    group = "String.IsEqual(Window.Property(Hades.Search.$PARAM[n].Group),%s)"
    icons = [v.text for v in rows.find("./include[@name='HadesSearchIcons']").iter("visible")]
    check(icons == [group % kind for kind in kinds], "an icon for each kind of thing")
    cards = rows.find("./include[@name='HadesSearchCards']/definition")
    for tag in ("itemlayout", "focusedlayout"):
        said = [one for c in cards.findall(tag) for one in c.get("condition").split(" | ")]
        check(sorted(said) == sorted(group % kind for kind in kinds), "cards for each kind of thing")
    row = rows.find("./include[@name='HadesSearchRow']/definition")
    lists = row.findall(".//control[@id='$PARAM[list]']")
    check(len(lists) == 1 and lists[0].find("content") is None, "Kodi fills the lists of the search page")
    buttons = row.findall(".//control[@id='$PARAM[button]']")
    check(len(buttons) == 2 and not any(b.findall("onclick") for b in buttons) and
          not any(page.find(f".//control[@id='{n}']").findall("onclick") for n in (28200, 28271, 28272)),
          "Kodi answers those buttons")
    check(not list(row.iter("onup")) and not list(row.iter("ondown")),
          "the window goes from one row to another")
    check(not any("InstallAddon" in (v.text or "") for v in page.iter("onclick")), "a search installs nothing")
    # (3.1) The words that found nothing here go along to the add-ons, quoted: they can carry commas.
    words = "Window.Property(Hades.Search.Text)"
    check([(c.get("condition"), c.text) for c in page.find(".//control[@id='28273']").findall("onclick")] ==
          [(f"String.IsEmpty({words})", "ActivateWindow(addonbrowser,addons://search/,return)"),
           (f"!String.IsEmpty({words})",
            f"ActivateWindow(addonbrowser,$ESCINFO[{words},addons://search/],return)")],
          "the add-ons are searched for the words that were typed")
    # A list has no titles until it is shown, and the focus needs a button also while an add-on answers.
    check("NumItems" not in lists[0].findtext("visible"), "a list of the search page is shown before its titles")
    check(buttons[0].findtext("visible") == "String.IsEmpty(Window.Property(Hades.Search.$PARAM[n].Group))" and
          buttons[0].find("label").get("fallback") == "194",
          "the button of a row that is asked")


def check_home_rows(home, first, rows, settings):
    """The places for the rows of add-ons and of the library: Kodi finds them by their number (windows/HomeShelves.cpp)."""
    sections = ["movies", "tvshows", "videos", "own1", "own2", "own3", "first"]
    found = {}
    for call in [*home.iter("include"), *first.iter("include"), *rows.iter("include")]:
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
    check(len(places) == 20, "twenty rows on the first page, and up to twelve in a section")
    row = rows.find("./include[@name='HadesAddonRow']/definition")
    kinds = {node.get("id"): node.get("type") for node in row.iter("control") if node.get("id")}
    check([kinds.get(f"$PARAM[id]{part}") for part in range(1, 5)] == ["panel", "panel", "panel", "button"],
          "posters, landscape, tiles and the button of a row")
    check(all(node.get("id") for node in row.findall("control")),
          "an id for each part of a row, or the arrows of the remote stop there")
    name = next(node for node in row.find("control") if node.tag == "control")
    check(name.get("type") == "label" and name.findtext("visible") == "false" and
          name.findtext("label").startswith("$PARAM[title] / $INFO["), "the name of a row for the page of the phone")
    # What is new is found in the settings of the skin, and not on the Home of who does not use it.
    offers = [node.text for node in home.iter("onclick") if node.text and "Skin.HadesHome(" in node.text and
              node.text not in ("Skin.HadesHome(search)", "Skin.HadesHome(open)", "Skin.HadesHome(retry)",
                                "Skin.HadesHome(back)", "Skin.HadesHome(next)", "Skin.HadesHome(previous)")]
    group = next(node for node in home.iter("control") if any(child.get("id") == "28117" for child in node))
    folders = [f"Skin.HadesHome(folder{n})" for n in range(1, 5)]
    check(offers == folders + ["Skin.HadesHome(edit)"] + folders and
          group.findtext("visible") == "$EXP[HadesHomeActive]" and
          [node.text for node in settings.iter("onclick") if node.text and "HadesHome" in node.text] ==
          ["Skin.HadesHome(folders)", "Skin.HadesHome(order)", "Skin.HadesHome(edit)"], f"where the rows are offered {offers}")


def home_bar(home, parts, lower, lateral=False, wide=False):
    """Expand just the static alternatives resolved when Kodi opens Home."""
    home, parts = copy.deepcopy((home, parts))
    # The direction chooses the layout before its position is resolved.
    # The plot width is independent of both.
    for setting, enabled, off, on in (
            ("hades_side_menu", lateral, {"HadesAcrossMenu", "HadesAcrossPaging", "HadesAcrossTools", "HadesAcrossTool"},
             {"HadesSideMenu", "HadesSidePanel", "HadesSideReturn", "HadesMenuInset", "HadesSideTools", "HadesSideTool"}),
            ("hades_wide_plot", wide, {"HadesPlotWidth", "HadesPlotHeading"},
             {"HadesWidePlotWidth", "HadesWidePlotHeading"})):
        for parent in home.iter():
            for i, ref in reversed(list(enumerate(parent))):
                if ref.tag != "include" or ref.text not in off | on:
                    continue
                positive = ref.text in on
                condition = ("" if positive else "!") + f"Skin.HasSetting({setting})"
                template = parts.find(f"./include[@name='{ref.text}']")
                check(ref.attrib == {"condition": condition} and template is not None, ref.text)
                parent[i:i + 1] = copy.deepcopy(list(template)) if enabled == positive else []

    flag = "Skin.HasSetting(hades_lower_menu)"
    versions = {"HadesUpper": "!" + flag, "HadesLower": flag}
    # the way from the menu and its tools to what the chosen entry shows, the same for the three that have it
    way = parts.find("./include[@name='HadesSideContent']")
    for parent in home.iter():
        for i, ref in reversed(list(enumerate(parent))):
            if ref.tag == "include" and ref.text == "HadesSideContent":
                check(not ref.attrib and way is not None, "the way to the content")
                parent[i:i + 1] = copy.deepcopy(list(way))
    layout = {node.get("name"): node for node in parts.findall("./include[@name]")
              if node.get("name").startswith(tuple(versions))}
    for tree in (home, parts):
        for parent in tree.iter():
            for i, ref in reversed(list(enumerate(parent))):
                if ref.tag != "include" or not (ref.text or "").startswith(tuple(versions)):
                    continue
                name = ref.text
                side = next(key for key in versions if name.startswith(key))
                # (one that is in another of its own side has been chosen with it)
                within = not ref.attrib and (parent.get("name") or "").startswith(side)
                check((within or ref.attrib == {"condition": versions[side]}) and name in layout,
                      f"resolve Home layout {name}")
                selected = within or (side == "HadesLower") == lower
                parent[i:i + 1] = copy.deepcopy(list(layout[name])) if selected else []
    return home, parts


OPEN = "$EXP[HadesMenuOpen]"
TOOLS = ("803", "805", "801", "802", "804")  # the player, its remote, the search, the settings and the power button


def check_home_tools(home, parts, lower, lateral):
    """The buttons beside the menu. One that goes down has them after its last entry, in its own column and in the drawer that
    stays open for them, so the arrow that goes through the entries gets to them, and out of them again, in both directions"""
    def control(cid):
        return home.find(f".//control[@id='{cid}']")

    def read(owner, *tags):
        return [[e.text for e in owner.findall(tag)] for tag in tags]

    menu, tools = control(9000), control(700)
    buttons = tools.findall("control")
    check(tuple(b.get("id") for b in buttons) == TOOLS and {b.get("type") for b in buttons} == {"radiobutton"} and
          all(len(b.findall("onclick")) == 1 and b.findtext("label") and b.findtext("textureradioonfocus") for b in buttons),
          "the five buttons, with their names and pictures")
    spoken = [b.findtext("label") for b in buttons]
    check(spoken == [f"$LOCALIZE[{number}]" for number in (31000, 31000, 137, 21417, 33060)], f"names {spoken}")
    opened = parts.find("./expression[@name='HadesMenuOpen']")
    check(opened is not None and opened.text ==
          "Control.HasFocus(9000) | ControlGroup(700).HasFocus | ControlGroup(809).HasFocus", "when the drawer is open")
    if not lateral:
        check(read(tools, "orientation", "top", "right", "width", "height", "itemgap") ==
              [["horizontal"], ["30"], ["221"], ["306"], ["76"], ["2"]] and not tools.findall("animation") and
              all(read(tools, way) == [["9000"]] for way in ("onleft", "onright", "onup", "ondown")) and
              all(read(b, "width", "height", "textcolor", "focusedcolor") ==
                  [["74"], ["74"], ["00FFFFFF"], ["00FFFFFF"]] for b in buttons), "beside the entries, only their pictures")
        return
    check(read(tools, "orientation", "align", "left", "top", "width", "height", "itemgap") ==
          [["vertical"], ["bottom"], ["28"], ["-239" if lower else "754"], ["324"], ["256"], ["0"]] and
          all(read(b, "width", "height", "font", "textoffsetx", "textcolor", "focusedcolor") ==
              [["324"], ["64"], ["HadesMenu"], ["18"], ["silver"], ["on_focus"]] and
              read(b, "hadespill", "radioposx", "radiowidth") == [["true"], ["26"], ["34"]] for b in buttons),
          "in the column of the entries, with their names")
    # the two that are only there while something plays are never there together, so there is room for the four
    shown = [b.findtext("visible") for b in buttons]
    check(shown[2:] == [None] * 3 and "Player.HasMedia" in shown[0] and "Player.IsRemote" in shown[1], "what is always there")
    # no entry, arrow or button over another: entries, "there are more", buttons, and the end of the panel
    first, end = int(menu.findtext("top")), int(menu.findtext("top")) + int(menu.findtext("height"))
    panel = [g for g in home.iter("control") if g.get("type") == "group" and g.findtext("visible") == OPEN]
    check(len(panel) == 1, "one drawer")
    floor = int(panel[0].findtext("top"))
    marks = {h.findtext("visible"): floor + int(h.findtext("top")) for h in panel[0].findall("control[@type='image']")
             if h.findtext("visible")}
    above, below = marks["Container(9000).HasPrevious"], marks["Container(9000).HasNext"]
    start = int(tools.findtext("top"))
    empty = 6  # what the picture of an arrow, 28 high, has with nothing in it over and under the arrow
    check(above + 28 - empty <= first and end <= below + empty and below + 28 - empty <= start and
          start + int(tools.findtext("height")) <= floor + 1010,
          f"room for each {above, first, end, below, start}")
    check(read(tools, "onup", "ondown", "onleft") ==
          [["SetFocus(9000,999,absolute)"], ["SetFocus(9000,0,absolute)"], ["9000"]] and
          [(e.get("condition"), e.text) for e in tools.findall("onright")] ==
          [(e.get("condition"), e.text) for e in menu.findall("onright")] and len(tools.findall("onright")) == 5,
          "up to the last entry, down to the first one and right to what it shows")
    check(read(menu, "onup") == [["804"]] and [(e.get("condition"), e.text) for e in menu.findall("ondown")] ==
          [("Player.HasMedia + [!Player.IsRemote | Player.HasAudio]", "803"),
           ("Player.HasMedia + Player.IsRemote + !Player.HasAudio", "805"), ("!Player.HasMedia", "801")] and
          shown[:2] == ["Player.HasMedia + [!Player.IsRemote | Player.HasAudio]", "Player.HasMedia + Player.IsRemote + !Player.HasAudio"],
          "down from the last entry to the first button there is, and up from the first entry to the last button")
    slide = {"effect": "slide", "time": "0", "end": "-400,0", "condition": f"![{OPEN}]"}
    check(all([(a.text, a.attrib) for a in one.findall("animation")] == [("Conditional", slide)] for one in (menu, tools)),
          "the closed menu and its buttons, and where they are pressed, fully off screen")


def check_home_bar(home, parts, lower, lateral=False, wide=False):
    def control(cid):
        items = home.findall(f".//control[@id='{cid}']")
        check(len(items) == 1, f"one Home control {cid}")
        return items[0]

    def bounds(owner, tag, value):
        check([e.text for e in owner.findall(tag)] == [str(value)], f"{tag} {value}")

    header = home.find(".//control[@id='9000']/..")
    bounds(header, "top", 908 if lower else 0)
    menu = control(9000)
    bounds(menu, "orientation", "vertical" if lateral else "horizontal")
    bounds(menu, "left", 28 if lateral else 380)
    bounds(menu, "top", (-873 if lower else 120) if lateral else 18)
    bounds(menu, "height", 612 if lateral else 96)
    bounds(menu, "width", 324 if lateral else 980)
    check(len(menu.findall("content")) == 1 and not menu.findall("visible"), "one focusable list")
    for row in ("itemlayout", "focusedlayout"):
        layout = menu.findall(row)
        expected = (324, 68) if lateral else (196, 96)
        check(len(layout) == 1 and layout[0].attrib ==
              dict(zip(("width", "height"), map(str, expected))), row)
    plots = [c for c in home.iter("control") if ".ListItem.Plot]" in c.findtext("label", "")]
    headings = [c for c in home.iter("control") if c.findtext("label") in
                ("$LOCALIZE[13362]", "$VAR[HadesHomeKicker]")]
    check(len(plots) == 3 and len(headings) == 2, "Home text groups")
    for plot in plots:
        bounds(plot, "width", 940 if wide else 805)
        bounds(plot, "font", "HadesMeta")
        bounds(plot, "wholelines", "true")
    for heading in headings:
        bounds(heading, "font", "HadesPanelHead" if wide else "HadesTab")
    toggles = header.findall("control[@id='8999']")
    panel = [g for g in header.findall("control[@type='group']")
             if g.findtext("visible") == OPEN]
    check(len(toggles) == len(panel) == int(lateral), "no drawer in the horizontal menu")
    for cid in (2000, 28100):
        inset = [a for a in control(cid).findall("animation") if a.get("condition") == OPEN]
        check(len(inset) == int(lateral) and all(a.text == "Conditional" and
              a.attrib == {"effect": "slide", "time": "0", "end": "320,0", "condition": OPEN}
              for a in inset), "keep the original inset outside the menu")
    if lateral:
        bounds(panel[0], "top", -908 if lower else 0)
        bounds(panel[0], "width", 380)
        bounds(panel[0], "height", 1080)
        # all of the height of the screen, in one flat colour: what plays is bright in whatever it leaves out
        sheet = panel[0].findall("control[@type='image']")[0]
        check(int(header.findtext("top")) + int(panel[0].findtext("top")) == 0 and not panel[0].findall("left") and
              [[e.text for e in sheet.findall(tag)] for tag in ("left", "top", "width", "height", "visible")] ==
              [[], [], ["380"], ["1080"], []] and [(e.text, e.attrib) for e in sheet.findall("texture")] ==
              [("colors/white.png", {"colordiffuse": "primary_background"})], "a drawer from edge to edge")
        bounds(menu, "onleft", "700")
        check([(e.get("condition"), e.text) for e in control(8999).findall("onright")] ==
              [(e.get("condition"), e.text) for e in menu.findall("onright")], "from the closed menu to what it shows")
        for tag, value in (("visible", f"![{OPEN}]"), ("onclick", "SetFocus(9000)"),
                           ("onleft", 9000), ("onup", 9000), ("ondown", 9000),
                           ("onback", 9000), ("left", 380), ("top", 34), ("width", 410), ("height", 64)):
            bounds(control(8999), tag, value)
    else:
        check(not menu.findall("animation"), "original horizontal menu")
    paging = panel[0] if lateral else header
    hints = [c for c in paging.findall("control[@type='image']")
             if c.findtext("visible", "").startswith("Container(9000).Has")]
    check(len(hints) == 2, "one hint for each direction")
    for marker, axis, offset in (("HasPrevious", "top" if lateral else "left", (11 if lower else 96) if lateral else 356),
                                 ("HasNext", "top" if lateral else "left", (641 if lower else 726) if lateral else 1360)):
        hint = [h for h in hints if h.findtext("visible") == "Container(9000)." + marker]
        check(len(hint) == 1, marker)
        bounds(hint[0], axis, offset)
    check_home_tools(home, parts, lower, lateral)
    indicator = [c for c in header.findall("control[@type='grouplist']") if not c.get("id")]
    check(len(indicator) == 2, "profile and indicators")
    bounds(indicator[0], "top", -908 if lower else 107)
    bounds(indicator[1], "top", -892 if lower else 119)
    rows = parts.find("./include[@name='WidgetGroupListCommon']")
    scroll = parts.find("./include[@name='WidgetScrollbar']/control")
    track = scroll.find("control[@type='scrollbar']")
    bounds(track, "top", 0)
    bounds(track, "bottom", 0)
    hit = track.findall("hitrect")
    check(len(hit) == 1 and hit[0].attrib == {"x": "0", "y": "0", "w": scroll.findtext("width")},
          "the whole track accepts a drag")
    empty = parts.find("./include[@name='HadesSection']/definition/control/control")
    for owner, top, bottom in ((rows, 140, 0), (control(14100), 124, 0), (scroll, 80, 80)):
        bounds(owner, "top", 94 if lower else top)
        bounds(owner, "bottom", 172 if lower else bottom)
    bounds(empty, "top", 100 if lower else 174)
    bounds(empty, "bottom", 172 if lower else 98)
    bounds(rows, "onup", 20000 if lower else 9000)
    bounds(rows, "ondown", 9000 if lower else 20001)
    bounds(control(14100), "onup", 14100 if lower else 9000)
    bounds(control(14100), "ondown", 9000 if lower else 14100)
    for cid in (28104, 28113):
        bounds(control(cid), "bottom", 172 if lower else 0)
    for cid in (28112, 28117, 28115, 28116):
        bottom = 321 if cid in (28112, 28117) else 327
        bounds(control(cid), "bottom", bottom + 188 if lower else bottom)
    bounds(control(28105), "bottom", 267 if lower else 95)
    for cid in (28101, 28114):
        bounds(home.find(f".//control[@id='{cid}']/.."), "top", 80 if lower else "20%")


def exercise_home_bar(home, xml):
    parts = ET.parse(xml / "Includes_Home.xml")
    info = ET.parse(xml / "Includes.xml")
    settings = ET.parse(xml / "SkinSettings.xml")
    option = settings.find(".//control[@id='700']/control[@id='711']")
    check(option is not None and option.findtext("label") == "$LOCALIZE[67462]" and
          [e.text for e in option.findall("include")] == ["HadesPreference", "HadesSwitch"] and
          not option.findall("visible") and not option.findall("enable"), "general menu position switch")
    for lower in (True, False):
        for lateral in (True, False):
            for wide in (True, False):
                resolved, sections = home_bar(home, parts, lower, lateral, wide)
                check_home_bar(resolved, sections, lower, lateral, wide)
                check_home_sections(resolved, info, settings, lower, lateral)
    faults = (("SideContent", "onright[3]", "700"), ("SideMenu", "onup", "9000"), ("SideMenu", "ondown[3]", "9000"),
                             ("SideMenu", "ondown[1]", "801"), ("SideTools", "onup", "9000"), ("SideTools", "ondown", "9000"),
                             ("SideTools", "height", "320"), ("SideTools", "left", "1400"), ("SideTool", "textcolor", "00FFFFFF"),
                             ("SideTool", "width", "74"), ("LowerToolsTop", "top", "754"), ("LowerMoreBelow", "top", "726"),
                             ("SideMenu", "height", "760"), ("SideMenu", "onleft", "9000"),
                             ("SideReturn", "control/onclick", "SetFocus(700)"),
                             ("LowerListTop", "top", "148"), ("LowerPanelTop", "top", "0"),
                             ("WidePlotWidth", "width", "1024"), ("WidePlotHeading", "font", "HadesTab"))
    for name, tag, value in faults:
        cut = copy.deepcopy(parts)
        cut.find(f"./include[@name='Hades{name}']/{tag}").text = value
        view, groups = home_bar(home, cut, True, True, True)
        rejected(lambda: (check_home_bar(view, groups, True, True, True),
                          check_home_sections(view, info, settings, True, True)))
    # a drawer that does not get to the edges of the screen, in both places of the menu
    short = (("control/height", "1030"), ("control/control[1]/height", "1030"), ("control/control[1]/texture", "hades/r28.png"))
    for lower in (True, False):
        for tag, value in short:
            cut = copy.deepcopy(parts)
            cut.find(f"./include[@name='HadesSidePanel']/{tag}").text = value
            view, groups = home_bar(home, cut, lower, True, False)
            rejected(lambda: check_home_bar(view, groups, lower, True, False))
        cut = copy.deepcopy(parts)
        cut.find(f"./include[@name='Hades{'Lower' if lower else 'Upper'}PanelTop']/top").text = "-858" if lower else "50"
        view, groups = home_bar(home, cut, lower, True, False)
        rejected(lambda: check_home_bar(view, groups, lower, True, False))
    # a drawer that closes when the focus gets to its buttons, and one of them that left the menu
    cut = copy.deepcopy(parts)
    cut.find("./expression[@name='HadesMenuOpen']").text = "Control.HasFocus(9000)"
    view, groups = home_bar(home, cut, False, True, False)
    rejected(lambda: check_home_bar(view, groups, False, True, False))
    cut = copy.deepcopy(home)
    tools = cut.find(".//control[@id='700']")
    tools.remove(tools.find("control[@id='802']"))
    for lateral in (True, False):
        view, groups = home_bar(cut, parts, False, lateral, False)
        rejected(lambda: check_home_bar(view, groups, False, lateral, False))
    print(f"OK eight combinations of menu direction, position and plot width, {len(faults) + 2 * (len(short) + 1) + 3} negative controls")
    for name, tag, value in (("UpperMenuTools", "onup", "9000"), ("LowerMenuOrigin", "top", "0"),
                             ("LowerRail", "bottom", "0"), ("LowerScrollBounds", "bottom", "80"),
                             ("LowerMenuContent", "onup[3]", "28104"),
                             ("LowerSectionFocus", "ondown", "20001"),
                             ("LowerSourceDown", "ondown[2]", "9000")):
        cut = copy.deepcopy(parts)
        cut.find(f"./include[@name='Hades{name}']/{tag}").text = value
        lower = name.startswith("Lower")
        view, groups = home_bar(home, cut, lower)
        rejected(lambda: (check_home_bar(view, groups, lower), check_home_sections(view, info, settings, lower)))
    cut = copy.deepcopy(parts)
    cut.find("./include[@name='WidgetScrollbar']/control/control/hitrect").set("h", "100%")
    view, groups = home_bar(home, cut, True)
    rejected(lambda: check_home_bar(view, groups, True))
    return resolved


def check_home_sections(home, includes, settings, lower=False, lateral=False):
    def control(key, root=home):
        matches = root.findall(f".//control[@id='{key}']")
        check(len(matches) == 1, f"unique Home control {key}")
        return matches[0]

    def actions(key, event):
        return [(e.get("condition"), e.text) for e in control(key).findall(event)]

    order, back = control(6142, settings), control(6149, settings)
    check(control(610, settings).findall("control")[-1] is back and
          [back.findtext(tag) for tag in ("onclick", "enable")] == ["Skin.HadesReset(menu)", "Skin.HadesChanged(menu)"],
          "the menu preferences end with their way back")
    check(control(610, settings).findall("control")[-2] is order and
          order.get("type") == "button" and order.findtext("label") == "$LOCALIZE[66023]" and
          order.findtext("include") == "HadesPreference" and
          [e.text for e in order.findall("onclick")] == ["Skin.HadesHome(order)"],
          "the order is optional and set only from the last button of the menu preferences, before their way back")
    ids = ("hades movies tvshows own1 own2 own3 music disc musicvideos livetv radio games "
           "addons pictures video favorites weather").split()
    targets = (28100, 5000, 6000, 34000, 35000, 36000, 7000, 21000, 16000, 12000, 13000,
               17000, 8000, 4000, 11000, 14000, 15000)
    folders = [f"folder{n}" for n in range(1, 5)]
    editor = control(6143, settings)
    check(control(610, settings).findall("control")[-3] is editor and
          editor.get("type") == "button" and editor.findtext("label") == "$LOCALIZE[66030]" and
          editor.findtext("include") == "HadesPreference" and
          [e.text for e in editor.findall("onclick")] == ["Skin.HadesHome(folders)"],
          "manage video folders in skin preferences only")
    entries = control(9000).findall("content/item")
    button = control(28120)
    group = home.find(".//control[@id='28120']/..")
    check(group.findtext("visible") == "String.StartsWith(Container(9000).ListItem.Property(id),folder)" and
          button.findtext("label") == "$LOCALIZE[66034]" and
          all(actions(28120, d) == [(None, "9000")] for d in
              ("onleft", "onright", "onup", "ondown", "onback")) and
          actions(28120, "onclick") == [
              (f"String.IsEqual(Container(9000).ListItem.Property(id),{key})",
               f"Skin.HadesHome({key})") for key in folders], "return from the selected folder")
    for key, item in zip(folders, entries[len(ids):], strict=True):
        prop = f"Window(home).Property(Hades.Home.{key}.Label)"
        check(item.findtext("label") == f"$INFO[{prop}]" and
              [e.text for e in item.findall("visible")] == [f"!String.IsEmpty({prop})"] and
              [(e.attrib, e.text) for e in item.findall("onclick")] == [({}, f"Skin.HadesHome({key})")],
              "an empty slot is hidden and a folder is opened by ID only")
    ids.extend(folders)
    targets += (28120,) * len(folders)
    check([item.findtext("property[@name='id']") for item in entries] == ids and
          [item.findtext("property[@name='menu_id']") for item in entries] ==
          [f"$NUMBER[{target}]" for target in targets] and all(item.findall("onclick") for item in entries),
          "the original menu order, actions and widget targets")
    content, tools = ("onup", "ondown") if lower else ("ondown", "onup")
    routes = ("onleft",) if lateral else ("onleft", "onright", tools)  # down and up at the side: check_home_tools
    if lateral:
        content = "onright"
    # The page of before, and the one with the rows of the user, which has something to focus only when it shows it
    before, first = "[$EXP[HadesOnOldHome]]", "[$EXP[HadesOnFirstPage]]"
    local = "String.IsEqual(Container(9000).ListItem.Property(id),hades)"
    check(home.findtext("defaultcontrol") == "9000" and
          all(actions(9000, key) == [(None, "700")] for key in routes) and
          actions(9000, content) == [
              ("!" + local, "SetFocus($INFO[Container(9000).ListItem.Property(menu_id)])"),
              (before + " + [$EXP[HadesCanResume]]", "28101"), (before + " + ![$EXP[HadesCanResume]]", "28102"),
              (first + " + [$EXP[HadesFirstRows]]", "28201"), (first + " + [$EXP[HadesFirstNothing]]", "28206")] and
          actions(801, "onclick") == [(None, "Skin.HadesHome(search)")],
          "the main menu keeps its focus, keyboard, content and search routes")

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
    end = ("[$EXP[HadesHomeActive]] + String.IsEqual(Window(Home).Property(Hades.Home.Index),"
           "Window(Home).Property(Hades.Home.Count))")
    down = [(f"![{end}]", "Skin.HadesHome(next)"), (end, "SetFocus(9000)")] if lower else [
        (None, "Skin.HadesHome(next)")]
    for key in (28112, 28113, 28116, 28117):
        check(actions(key, "onup") == [(None, "Skin.HadesHome(previous)")] and
              actions(key, "ondown") == down, f"vertical navigation {key}")
    check(actions(28115, "ondown") == down, "down from the next button")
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


def check_labels(settings):
    """A label is one text of its language: words of other places put together say nothing in many of them."""
    joined = [c.get("id") for c in settings.iter("control") if len(re.findall(r"\$LOCALIZE", c.findtext("label") or "")) > 1]
    check(not joined, "labels made of several texts: " + " ".join(map(str, joined)))


def check_facts(name, text):
    """What is said of a title is told apart by space, and how long it is is said in one way: HadesLengthVar."""
    text = re.sub(r"<!--.*?-->|<scrollsuffix>.*?</scrollsuffix>", "", text, flags=re.DOTALL)
    check(not re.search("[\u00b7\u2022]|&#(?:183|8226);", text), f"{name}: a dot between the facts of a line")
    check(not re.search(r", \| [\],]|(?:Genre|ItemLabelVar), - \]", text), f"{name}: a bar or a dash between the facts of a line")
    check("ListItem.Duration(h:mm:ss)" not in text, f"{name}: a length that is not said as the others")


def check_home_plot(settings, home, includes):
    key = "hades_hide_home_plot"
    hidden = f"Skin.HasSetting({key})"
    items = "$EXP[HadesHomeItems]"
    option = settings.find(".//control[@id='700']/control[@id='710']")
    check(option is not None and option.findtext("label") == "$LOCALIZE[67460]" and
          [i.text for i in option.findall("include")] == ["HadesPreference", "HadesSwitch"] and
          not option.findall("visible") and not option.findall("enable"), "Home plot switch")
    for cid, label in (("712", "$LOCALIZE[67463]"), ("713", "$LOCALIZE[67461]"),
                       ("714", "$LOCALIZE[67694] ($INFO[Window(home).Property(Hades.Home.Scope)])")):
        button = settings.find(f".//control[@id='700']/control[@id='{cid}']")
        check(button is not None and button.findtext("label") == label and
              [i.text for i in button.findall("include")] == ["HadesPreference", "HadesSwitch"] and
              [e.text for e in button.findall("visible")] ==
              (["!String.IsEmpty(Window(home).Property(Hades.Home.Scope))"] if cid == "714" else []) and
              [e.text for e in button.findall("enable")] ==
              (["!" + hidden] if cid == "713" else []), f"Home option {cid}")
    check(ET.tostring(settings).count(key.encode()) == 3 and ET.tostring(home).count(key.encode()) == 6,
          "only the two switches, the three plots and their text groups")
    parents = {child: parent for parent in home.iter() for child in parent}
    plots = [c for c in home.iter("control") if ".ListItem.Plot]" in c.findtext("label", "")]
    check(len(plots) == 3, "three Home plots")
    for box, (source, title, height) in zip(plots, ((28101, "HadesHeroTitle", 86),
                                                   (28104, "HadesRailTitle", 158),
                                                   (28113, "HadesHomeTitle", 158))):
        group = parents[box]
        guard = items + " + " if source == 28113 else ""
        shade = group.findall("include[@content='HadesPlotShade']")
        expected = {"list_id": str(source)}
        if source == 28113:
            expected["ready"] = items
        check(len(shade) == 1 and shade[0].get("condition") == "Skin.HasSetting(hades_wide_plot)" and
              {n.get("name"): n.get("value") for n in shade[0]} == expected and
              list(group).index(shade[0]) < list(group).index(box), f"optional wide plot shading {source}")
        check(box.get("type") == "textbox" and box.findtext("label") == f"$INFO[Container({source}).ListItem.Plot]"
              and [v.text for v in box.findall("visible")] == [guard + "!" + hidden] and
              (box.findtext("top"), box.findtext("height")) == ("225", str(height)),
              f"original plot area and scope {source}")
        moves = [a for a in group.findall("animation") if hidden in a.get("condition", "")]
        check(group.get("type") == "group" and len(moves) == 1 and moves[0].text == "Conditional" and
              moves[0].attrib == {"effect": "slide", "start": "0,0", "end": "0,84", "time": "0",
                                  "condition": guard + hidden}, f"instant text offset {source}")
        labels = [c.findtext("label") for c in group.findall("control")]
        check(labels.count(f"$VAR[{title}]") == 3 and
              all(c.get("type") in ("textbox", "label", "image") for c in group.iter("control")
                  if c is not group), f"move the complete title without the actions {source}")
        if source == 28113:
            check({"$INFO[Window(Home).Property(Hades.Home.Message)]", "$VAR[HadesHomeKicker]"} <= set(labels) and
                  group.findtext("control[@type='image']/texture") == "$VAR[HadesHomeIcon]",
                  "keep the source icon and name together")
        line = {p.get("name"): p.get("value") for p in group.findall("include[@content='HadesTitleLine']/param")}
        check(line.get("list_id") == str(source) and int(line["top"]) + 44 + 84 <= 297,
              f"duration and badges above the plot and the progress row {source}")
    resume = parents[plots[0]]
    bars = [c for c in home.iter("control") if c.findtext("info") == "Container(28101).ListItem.PercentPlayed"]
    check(len(bars) == 1, "resume progress")
    progress = parents[bars[0]]
    check(parents[progress] is parents[resume] and progress.findtext("visible") == resume.findtext("visible")
          and not progress.findall("animation") and bars[0].findtext("top") == "326" and
          any(c.findtext("label") == "$INFO[Container(28101).ListItem.PercentPlayed,,%]" and
              c.findtext("top") == "309" for c in progress.findall("control")), "fixed progress bar and percentage")


def check_home_scope(home, parts, rows):
    # The player and visualizer have their own rectangle inside DefaultBackground.
    canvas = home.findall("./controls/control[@hadeswide='canvas']")
    check(not home.findall("./hitrect") and
          [n.get("type") for n in canvas] == ["image", "multiimage", "image", "group"] and
          all(n.get("type") not in ("videowindow", "visualisation") and
              n.text != "DefaultBackground" for top in canvas for n in top.iter()),
          "Home scope excludes media")
    check([e.text for e in home.findall("hadesscopehome")] == ["1"], "Home scope marker")
    # The page where the rows are chosen is a window of its own: the name of a line goes on beside its picture.
    names = [c for line in ("HadesRowsRow", "HadesRowsAddon", "HadesRowsFolder")
             for c in rows.find(f"include[@name='{line}']").iter("control") if c.get("hadeswide")]
    check([(c.get("type"), c.get("hadeswide"), c.findtext("label")) for c in names] ==
          [("label", "grow", "$INFO[ListItem.Label]")] * 3, "names of the lines beside their pictures")
    for section, expected in ((home, 12), (parts, 5), (rows, 9)):
        tags = [t for t in section.findall(".//*[@hadeswide]") if t not in names]
        check(len(tags) == expected, "Home scope geometry")
        for element in tags:
            role = element.get("hadeswide")
            if role == "canvas":
                check(element in canvas, "Home scope root")
            elif role in ("posters", "landscape", "tiles"):
                start = int(element.findtext("left", "-1"))
                width = int(element.findtext("width", "-1"))
                positions = {"posters": [(1888, 200)], "tiles": [(1848, 276)],
                             "landscape": [(1616 if section is home else 1712, 380)]}
                check(element.get("type") == "image" and not element.get("id") and
                      not any(element.findall(tag) for tag in ("control", "content", "onclick")) and
                      (start, width) in positions[role], "Home scope placeholders")
            else:
                check((element.tag, role) in (("width", "grow"), ("left", "grow"),
                                              ("width", "1568"), ("width", "2328"), ("left", "1948"))
                      and (element.text or "").isdigit() and 0 <= int(element.text) <= 1920,
                      "Home scope size")


def check_versions(parts, top, pause, info, dialog):
    """Which version of a film is watched, beside its title and when it is paused, and what tells those of the library apart"""
    standard = "String.IsEqual(VideoPlayer.VideoVersionName,$LOCALIZE[40400])"
    said = parts.findall("./variable[@name='HadesFilmVersionVar']/value")
    check([(v.get("condition"), v.text) for v in said] == [("!" + standard, "$INFO[VideoPlayer.VideoVersionName]")],
          "a version that is not the standard one is said")
    for line in ("HadesFilmLineVar", "OSDSubLabelVar"):
        check([e.text for e in top.iter("label") if f"$VAR[{line}]" in (e.text or "")] ==
              [f"$VAR[HadesFilmVersionVar,,    ]$VAR[{line}]"], f"the version before {line}")
    own = [c for c in pause.iter("control") if c.findtext("label") == "$VAR[HadesFilmVersionVar]"]
    check(len(own) == 1 and own[0].findtext("visible") == f"!String.IsEmpty(VideoPlayer.VideoVersionName) + !{standard}",
          "a line of the paused film for its version, only where it is said")
    facts = {"length", "size", "source", "picture", "hdr", "codec", "aspect", "sound", "languages"}
    labels = "".join(e.text or "" for e in info.find("./include[@name='HadesVersionFacts']").iter("label"))
    for fact in facts:
        ask = f"ListItem.Property(version.{fact}"
        check(labels.count(ask) == 3 and f"$INFO[{ask})," in labels and
              re.search(re.escape(f"$INFO[{ask}.own),") + r"[^$]*\[COLOR \$PARAM\[own\]\]", labels) and
              re.search(re.escape(f"$INFO[{ask}.same),") + r"[^$]*\[COLOR \$PARAM\[same\]\]", labels), f"{fact} of a version")
    rows = [{p.get("name"): p.get("value") for p in i.findall("param")} for i in dialog.iter("include")
            if i.get("content") == "HadesVersionFacts"]
    check(len(rows) == 3 and all(r["own"] != r["same"] for r in rows), "what the versions share is dimmed in every row")


def exercise_versions(skin):
    names = ("Includes_HadesPlayback", "Custom_1109_TopBarOverlay", "DialogHadesPause", "Includes_HadesInfo", "DialogVideoManager")
    texts = [(skin / f"xml/{name}.xml").read_text(encoding="utf-8") for name in names]
    check_versions(*map(ET.fromstring, texts))
    for at, old, new in ((0, "!String.IsEqual(VideoPlayer.VideoVersionName", "String.IsEqual(VideoPlayer.VideoVersionName"),
                         (1, "$VAR[HadesFilmVersionVar,,    ]$VAR[OSDSubLabelVar]", "$VAR[OSDSubLabelVar]"),
                         (2, "$VAR[HadesFilmVersionVar]", "$INFO[VideoPlayer.Title]"),
                         (3, "ListItem.Property(version.sound.same)", "ListItem.Property(version.sound.own)"),
                         (3, "[COLOR $PARAM[same]]", "[COLOR $PARAM[own]]"),
                         (4, 'name="same" value="grey"', 'name="same" value="white"')):
        check(old in texts[at], f"{names[at]} has {old}")
        rejected(lambda: check_versions(*map(ET.fromstring, [t.replace(old, new) if i == at else t for i, t in enumerate(texts)])))


def check_player_menu_leaves(timers, settings, variables):
    """The menu of the player closes by itself while the film plays, unless the switch of the skin says otherwise."""
    timer = next(node for node in timers.iter("timer") if node.findtext("name") == "autoclosevideoosd")
    plays = "Window.IsModalDialogTopmost(videoosd) + !Player.Paused + !Player.Forwarding + !Player.Rewinding"
    check(timer.findtext("start") == f"Window.IsActive(videoosd) + !Skin.HasSetting(hades_osd_stays) + {plays}" and
          timer.find("start").get("reset") == "true", "the menu waits only while the film plays")
    check(timer.findtext("reset").startswith(f"Window.IsActive(videoosd) + [![{plays}] | !System.IdleTime(1) + "),
          "a key, a pause or a dialog over the menu begins the wait again")
    check([n.text for n in timer.findall("onstop")] == ["Dialog.Close(videoosd)"], "what the wait ends in")
    seconds = [v for v in variables.find(".//variable[@name='SkinSettingOSDAutoCloseTime']")
               if v.get("condition") == "String.IsEmpty(Skin.String(OSDAutoCloseTime))"][0].text
    check(f"String.IsEmpty(Skin.String(OSDAutoCloseTime)) + Integer.IsGreaterOrEqual("
          f"Skin.TimerElapsedSecs(autoclosevideoosd), {seconds}) |" in timer.findtext("stop"),
          "the seconds that the settings show are those of the wait")
    switch, time = (settings.find(f".//control[@id='{cid}']") for cid in ("623", "624"))
    check(switch.findtext("selected") == "!Skin.HasSetting(hades_osd_stays)" == time.findtext("enable") and
          [n.text for n in switch.findall("onclick")] == ["Skin.ToggleSetting(hades_osd_stays)"],
          "one switch turns it off")


def exercise_player_menu_leaves(skin):
    trees = [ET.parse(skin / "xml" / name).getroot() for name in ("Timers.xml", "SkinSettings.xml", "Variables.xml")]
    check_player_menu_leaves(*trees)
    for tag, old, new in (("start", " + !Player.Paused", ""), ("start", "!Skin", "Skin"), ("stop", ", 5) |", ", 4) |"),
                          ("reset", "![Window", "[Window")):
        cut = copy.deepcopy(trees[0])
        node = cut.find(f"./timer/{tag}")
        check(old in node.text, "what is changed is there")
        node.text = node.text.replace(old, new)
        rejected(lambda: check_player_menu_leaves(cut, *trees[1:]))


def check_wall_caption(views):
    # What a title is, at the left; its badges, in a place of their own; and what its file is, on the line under both.
    caption = views.find("include[@name='HadesWallCaption']/definition")
    words, badges, tech = caption.findall("control")
    check(int(words.findtext("left")) + int(words.findtext("width")) + 20 <=
          1920 - int(badges.findtext("right")) - int(badges.findtext("width")), "room for the badges")
    check(badges.findtext("wholeonly") == "true" and [e.text for e in badges.findall("include")] == ["HadesBadges"] and
          not words.findall("include"), "whole badges, and only there")
    foot = max(int(c.findtext("top")) + int(c.findtext("height")) for c in (words, badges))
    check(tech.findtext("label") == "$VAR[HadesTechVar]" and int(tech.findtext("top")) >= foot and
          int(tech.findtext("top")) + int(tech.findtext("height")) <= 1080, "a line of its own for what the file is")


def check_browsing_options(settings, home, includes):
    check([e.text for e in settings.findall("onload") if "HadesHome" in (e.text or "")] ==
          ["Skin.HadesHome(scope)"], "Home scope availability")
    clock = "Skin.HasSetting(hades_hide_clock)"
    dim = "Skin.HasSetting(hades_dim_fanart)"
    for group, cid, key, selected in (("700", "709", "hades_hide_clock", "!" + clock),
                                      ("700", "715", "hades_text_titles", "!Skin.HasSetting(hades_text_titles)"),
                                      ("700", "710", "hades_hide_home_plot", "!Skin.HasSetting(hades_hide_home_plot)"),
                                      ("700", "711", "hades_lower_menu", "Skin.HasSetting(hades_lower_menu)"),
                                      ("700", "712", "hades_side_menu", "Skin.HasSetting(hades_side_menu)"),
                                      ("700", "713", "hades_wide_plot", "Skin.HasSetting(hades_wide_plot)"),
                                      ("700", "714", "hades_scope_home", "Skin.HasSetting(hades_scope_home)"),
                                      ("600", "604", "hades_dim_fanart", dim)):
        matches = settings.findall(f".//control[@id='{cid}']")
        option = settings.find(f".//control[@id='{group}']/control[@id='{cid}']")
        check(len(matches) == 1 and option is matches[0] and option.get("type") == "radiobutton",
              f"single switch {cid}")
        check([i.text for i in option.findall("onclick")] == [f"Skin.ToggleSetting({key})"] and
              option.findtext("selected") == selected, f"reversible switch {cid}")
        check(not any(key in (i.text or "") for i in settings.findall("onload")), "keep user choice")
    check(settings.findtext(".//control[@id='604']/enable") == "!Skin.HasSetting(no_fanart)",
          "respect disabled fanart")
    active = "Window.IsActive(videos) | Window.IsActive(music) | Window.IsActive(pictures)"
    for tree, var, visible, fade in ((home, "HadesHomeScene", "!" + clock, dim + " + $EXP[HadesHomeFanart]"),
                                     (includes, "MediaFanartVar", "!" + clock + " | ![" + active + "]", dim)):
        clocks = [c for c in tree.iter("control") if c.findtext("label") == "$INFO[System.Time]"]
        check(len(clocks) == 1 and clocks[0].findtext("visible") == visible, "browsing clock scope")
        fades = [(c, a) for c in tree.iter("control") for a in c.findall("animation")
                 if dim in a.get("condition", "")]
        check(len(fades) == 1, "exactly one backdrop fade")
        image, effect = fades[0]
        check(image.get("type") == "image" and image.findtext("texture") == f"$VAR[{var}]" and
              effect.text == "Conditional" and effect.attrib ==
              {"effect": "fade", "start": "100", "end": "50", "time": "0", "condition": fade},
              "only fade the existing art")


def exercise_browsing_options(skin):
    settings, home, includes = [ET.parse(skin / "xml" / name).getroot()
                                 for name in ("SkinSettings.xml", "Home.xml", "Includes.xml")]
    check_browsing_options(settings, home, includes)
    parts, rows = [ET.parse(skin / "xml" / name).getroot()
                   for name in ("Includes_Home.xml", "Includes_HadesRows.xml")]
    check_home_scope(home, parts, rows)
    cut = copy.deepcopy(home)
    cut.remove(cut.find("hadesscopehome"))
    rejected(lambda: check_home_scope(cut, parts, rows))
    cut = copy.deepcopy(home)
    cut.find("./controls/control[@hadeswide='canvas']").set("type", "videowindow")
    rejected(lambda: check_home_scope(cut, parts, rows))
    cut = copy.deepcopy(rows)
    cut.find(".//control[@hadeswide='tiles']").set("id", "123")
    rejected(lambda: check_home_scope(home, parts, cut))
    views = ET.parse(skin / "xml/Includes_HadesViews.xml").getroot()
    check_wall_caption(views)
    for index, name, value in ((0, "width", "1300"), (1, "width", "600"), (1, "wholeonly", "false"), (2, "top", "970")):
        cut = copy.deepcopy(views)
        cut.findall("include[@name='HadesWallCaption']/definition/control")[index].find(name).text = value
        rejected(lambda: check_wall_caption(cut))
    for cid in ("604", "709", "710", "711", "712", "713", "714", "715"):
        cut = copy.deepcopy(settings)
        cut.find(f".//control[@id='{cid}']/selected").text = "true"
        rejected(lambda: check_browsing_options(cut, home, includes))
    for index in (0, 1):
        views = [copy.deepcopy(home), copy.deepcopy(includes)]
        control = next(c for c in views[index].iter("control")
                       if c.findtext("label") == "$INFO[System.Time]")
        control.find("visible").text = "false"
        rejected(lambda: check_browsing_options(settings, *views))
        views = [copy.deepcopy(home), copy.deepcopy(includes)]
        next(a for a in views[index].iter("animation")
             if "hades_dim_fanart" in a.get("condition", "")).set("end", "0")
        rejected(lambda: check_browsing_options(settings, *views))
    check_home_plot(settings, home, includes)
    cut = copy.deepcopy(home)
    cut.find(".//include[@content='HadesPlotShade']/param").set("value", "28104")
    rejected(lambda: check_home_plot(settings, cut, includes))
    for index in range(3):
        cut = copy.deepcopy(home)
        plots = [c for c in cut.iter("control") if ".ListItem.Plot]" in c.findtext("label", "")]
        plots[index].find("visible").text = "true"
        rejected(lambda: check_home_plot(settings, cut, includes))
    for field, value in (("time", "200"), ("end", "0,110"), ("condition", "Skin.HasSetting(hades_hide_home_plot)")):
        cut = copy.deepcopy(home)
        last = [a for a in cut.iter("animation") if "hades_hide_home_plot" in a.get("condition", "")][-1]
        last.set(field, value)
        rejected(lambda: check_home_plot(settings, cut, includes))
    cut = copy.deepcopy(home)
    next(c for c in cut.iter("control") if c.findtext("info") ==
         "Container(28101).ListItem.PercentPlayed").find("top").text = "300"
    rejected(lambda: check_home_plot(settings, cut, includes))
    cut = copy.deepcopy(settings)
    cut.find(".//control[@id='713']/enable").text = "true"
    rejected(lambda: check_home_plot(cut, home, includes))
    cut = copy.deepcopy(settings)
    cut.find(".//control[@id='714']/visible").text = "true"
    rejected(lambda: check_home_plot(cut, home, includes))
    cut = copy.deepcopy(settings)
    cut.remove(cut.find("./onload[.='Skin.HadesHome(scope)']"))
    rejected(lambda: check_browsing_options(cut, home, includes))
    print("OK clock, fanart, Home plots, menu position and scope, twenty-five negative controls")


def check_fanart(view, settings, variables):
    option = "Skin.HasSetting(hades_fanart_small)"
    buttons = settings.findall(".//control[@id='606']")
    check(len(buttons) == 1 and buttons[0].get("type") == "button" and
          buttons[0].findtext("onclick") == "Skin.ToggleSetting(hades_fanart_small)" and
          buttons[0].findtext("label2") == "$VAR[HadesFanartPreviewSize]", "Fanart size control")
    size = variables.findall("variable[@name='HadesFanartPreviewSize']/value")
    check([(v.get("condition"), v.text) for v in size] ==
          [(option, "$LOCALIZE[1438]"), (None, "$LOCALIZE[571]")], "Fanart size label")
    variants = view.findall("include[@name='View_502_FanArt']//include[@content='HadesFanartPane']")
    check([v.get("condition") for v in variants] == ["!" + option, option], "one active Fanart pane")
    for variant, expected in zip(variants, [(1048, 590, 808, 88), (640, 360, 584, 222)]):
        keys = ("artwidth", "artheight", "texttop", "plotheight")
        check({p.get("name"): p.get("value") for p in variant} ==
              dict(zip(keys, map(str, expected))), "Fanart preview and plot bounds")
    pane = view.find("include[@name='HadesFanartPane']/definition")
    art = pane.find("control")
    check(art.findtext("width") == "$PARAM[artwidth]" and art.findtext("height") == "$PARAM[artheight]" and
          art.findtext("top") == "210" and art.findtext("visible") == "!ListItem.IsParentFolder" and
          len(view.findall(".//control[@type='image']")) == 1 and
          art.findtext("control/texture") == "$VAR[HadesWideArtVar]", "single Fanart image")
    params = pane.findall("include[@content='HadesShowcase']/param")
    check({p.get("name"): p.get("value") for p in params} ==
          {"top": "$PARAM[texttop]", "left": "776", "width": "1048", "align": "left",
           "plotgap": "8", "lines": "$PARAM[plotheight]"}, "Fanart details still span the pane")
    layout = variables.find("include[@name='HadesShowcase']")
    body = layout.find("definition/control")
    box = body.find("control[@type='textbox']")
    check(layout.findtext("param[@name='plotgap']") == "14" and box.findtext("top") == "$PARAM[plotgap]" and
          box.findtext("height") == "$PARAM[lines]" and box.findtext("wholelines") == "true" and
          box.findtext("font") == "HadesMeta", "Fanart uses complete lines and keeps the other views' spacing")
    # The longest stack includes the title, metadata and badges. Reserve the tallest
    # cell plus each subsequent line advance measured at 29 px from 720p to 2160p.
    before = 8 + sum(int(c.findtext("top", "0")) + int(c.findtext("height"))
                     for c in body.findall("control") if c != box)
    for v, jost, arial, bottom in zip(variants, (2, 5), (2, 6), (1060, 970)):
        size = {p.get("name"): int(p.get("value")) for p in v}
        height = size["plotheight"]
        check(height >= max(43.5 + (jost - 1) * 42, 48 + (arial - 1) * 34.5) and
              before + height <= int(body.findtext("height")) and size["texttop"] + before + height == bottom and
              size["texttop"] >= int(art.findtext("top")) + size["artheight"] + 8,
              "Fanart has room for whole lines above the original bottom edge")
    plot = variables.findall("variable[@name='HadesShowPlotVar']/value")
    check(plot[0].get("condition") == "Window.IsActive(videos) + Control.IsVisible(502) + " + option +
          " + !String.IsEmpty(ListItem.Plot)" and plot[0].text == "$INFO[ListItem.Plot]" and
          plot[-1].text == "$VAR[PlotTextBoxVar]" and plot[-1].get("condition") is None,
          "only the small Fanart preview prefers Kodi's plot over the outline")


def exercise_fanart(skin):
    view, settings, variables = [ET.parse(skin / "xml" / name).getroot()
                                 for name in ("View_502_FanArt.xml", "SkinSettings.xml", "Includes_HadesViews.xml")]
    check_fanart(view, settings, variables)
    for i, previous in enumerate(("76", "216")):
        cut = copy.deepcopy(view)
        cut.findall(".//include[@content='HadesFanartPane']/param[@name='plotheight']")[i].set("value", previous)
        rejected(lambda: check_fanart(cut, settings, variables))
    for field in ("top", "wholelines"):
        cut = copy.deepcopy(variables)
        cut.find(f"include[@name='HadesShowcase']//control[@type='textbox']/{field}").text = "0"
        rejected(lambda: check_fanart(view, settings, cut))
    cut = copy.deepcopy(variables)
    cut.find("include[@name='HadesShowcase']/definition/control/control/height").text = "68"
    rejected(lambda: check_fanart(view, settings, cut))
    for index, field in ((0, "artheight"), (1, "plotheight")):
        cut = copy.deepcopy(view)
        cut.findall(f".//include[@content='HadesFanartPane']/param[@name='{field}']")[index].set("value", "900")
        rejected(lambda: check_fanart(cut, settings, variables))
    cut = copy.deepcopy(view)
    cut.find(".//include[@content='HadesFanartPane']").set("condition", "true")
    rejected(lambda: check_fanart(cut, settings, variables))
    cut = copy.deepcopy(variables)
    cut.find("variable[@name='HadesShowPlotVar']/value").set("condition", "true")
    rejected(lambda: check_fanart(view, settings, cut))
    cut = copy.deepcopy(settings)
    cut.find(".//control[@id='606']/onclick").text = "Skin.SetBool(hades_fanart_small)"
    rejected(lambda: check_fanart(view, cut, variables))
    print("OK default and compact Fanart previews, size control and plot selection")


def check_palette(colors, defaults):
    keys = {"primary_background", "secondary_background", "dialog_tint", "dialog_header_tint",
            "silver", "grey", "blue", "focus", "on_focus", "on_focus_soft", "rest", "rest_strong",
            "group", "warm", "button_focus", "button_alt_focus", "selected"}
    check(colors.keys() == keys and keys <= defaults.keys(), "palette scope")
    check(all(re.fullmatch("[A-F0-9]{8}", value) and value[:2] == defaults[key][:2]
              for key, value in colors.items()), "palette alpha")
    check(colors["focus"] == colors["blue"] == colors["button_focus"] and
          colors["focus"][2:] == colors["button_alt_focus"][2:] and colors["warm"] == colors["selected"],
          "consistent palette accents")

    def luminance(name):
        rgb = bytes.fromhex(colors.get(name, defaults[name])[2:])
        linear = [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in (v / 255 for v in rgb)]
        return sum(c * weight for c, weight in zip(linear, (0.2126, 0.7152, 0.0722)))

    def contrast(light, dark):
        check((luminance(light) + 0.05) / (luminance(dark) + 0.05) >= 4.5, (light, dark))

    for label in ("on_focus", "on_focus_soft"):
        contrast("focus", label)
    for surface in ("primary_background", "dialog_tint", "dialog_header_tint"):
        for label in ("white", "silver", "grey", "warm"):
            contrast(label, surface)


def check_subtitle_contrast(dialog):
    # Selected rows use selectedcolor even when they also have keyboard focus.
    for item, wanted in (("150", ["on_focus"]), ("120", ["on_focus_soft"])):
        labels = dialog.findall(f".//control[@id='{item}']/focusedlayout/control[@type='label']")
        focused = [row for row in labels if row.findtext("visible") == f"Control.HasFocus({item})"]
        check([row.findtext("textcolor") for row in focused] == wanted and
              [row.findtext("selectedcolor") for row in focused] == wanted, "selected subtitle contrast " + item)


def exercise_subtitle_contrast(skin):
    dialog = ET.parse(skin / "xml/DialogSubtitles.xml").getroot()
    check_subtitle_contrast(dialog)
    # The multiline title is a textbox. Kodi applies selection color only to list labels.
    titles = dialog.findall(".//control[@id='120']/focusedlayout/control[@type='textbox']")
    check([t.findtext("textcolor") for t in titles if t.findtext("visible") == "Control.HasFocus(120)"] ==
          ["on_focus"], "focused subtitle title")
    for row in dialog.findall(".//focusedlayout/control[@type='label']"):
        selected = row.find("selectedcolor")
        if selected is not None and (row.findtext("visible") or "").startswith("Control.HasFocus("):
            color = selected.text
            selected.text = "selected"
            rejected(lambda: check_subtitle_contrast(dialog))
            selected.text = color
    print("OK selected subtitle provider, language and title on a focused row")


def exercise_palettes(skin):
    def read(name):
        data = ET.parse(skin / "colors" / (name + ".xml")).getroot()
        colors = {node.get("name"): node.text for node in data}
        check(data.tag == "colors" and len(data.findall("color")) == len(data) == len(colors), name)
        return colors

    defaults = read("defaults")
    lunar, solar = read("Lunar"), read("Solar")
    check(len({p["focus"] for p in (defaults, lunar, solar)}) == 3, "distinct focus colors")
    for colors in (lunar, solar):
        check_palette(colors, defaults)
        rejected(lambda: check_palette(dict(colors, on_focus_soft=colors["focus"]), defaults))
        rejected(lambda: check_palette(dict(colors, grey=colors["dialog_tint"]), defaults))
        rejected(lambda: check_palette(dict(colors, invalid=colors["warm"]), defaults))
    print("OK optional palettes, inherited status colors and contrast on solid surfaces")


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
    # (made from the windows: check_pieces.py checks what it says)
    expected["extras/settings.xml"] = actual.get("extras/settings.xml")
    check(actual.keys() == expected.keys(), "incomplete or unexpected files")
    for name, sha in expected.items():
        if not name.startswith("language/"):
            check(actual[name] == sha, name)
        check((skin / name).stat().st_mode & 0o777 == 0o644, name)
    print(f"OK {len(actual)} staged files including themes, playlists, fonts and notices")
    local = check_catalogs(estuary, skin)
    check_assets(estuary, skin, system, local)
    exercise_palettes(skin)
    kodi = (system.parent / "addons/resource.language.en_gb/resources/strings.po").read_text(encoding="utf-8")
    check_look.exercise_look(skin, set(re.findall(r'^msgctxt "#(\d+)"', kodi, re.MULTILINE)), check_palette, tmp)
    exercise_subtitle_contrast(skin)
    exercise_fanart(skin)
    exercise_browsing_options(skin)
    for theme in (estuary, skin):
        check_subtitle_rows(theme, system)
        exercise_info_strip(theme)
    print("OK subtitle status in the player information")
    check_playback(skin)
    print("OK video controls, stream choices, seek positions and chapter cards")
    home = ET.parse(skin / "xml/Home.xml")
    check_titles(home, ET.parse(skin / "xml/Font.xml"))
    check_title_line(home, ET.parse(skin / "xml/Includes_HadesTitle.xml"), ET.parse(skin / "xml/Includes_HadesHome.xml"))
    check_home(home, ET.parse(skin / "xml/Includes.xml"))
    check_card(skin / "xml")
    print("OK Home title layout, playback actions, contrast and missing artwork")
    sheets = {path.name: ET.parse(path).getroot() for path in sorted((skin / "xml").glob("*.xml"))}
    exercise_home_pointer(sheets)
    roots = list(sheets.values())
    check_variables(roots)
    for variable in ("HadesRailSoundVar", "HadesSearchWords"):
        cut = copy.deepcopy(roots)
        for root in cut:
            for node in root.findall(f"variable[@name='{variable}']"):
                root.remove(node)
        rejected(lambda: check_variables(cut))
    exercise_includes(roots)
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
    check_scroll_bars(roots)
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
    for bar, other in (("HadesScrollBar", "HadesScrollBarFlat"), ("HadesScrollBarFlat", "HadesScrollBar")):
        cut = copy.deepcopy(roots)
        next(i for root in cut for c in root.iter("control") for i in c.findall("include") if i.text == bar).text = other
        rejected(lambda: check_scroll_bars(cut))
    check_search_page(ET.parse(skin / "xml/HadesSearch.xml").getroot(),
                      ET.parse(skin / "xml/Includes_HadesSearch.xml").getroot())
    home = exercise_home_bar(home, skin / "xml")
    print("OK top and bottom menus, section bounds and last-row navigation")
    rows = ET.parse(skin / "xml/Includes_HadesRows.xml").getroot()
    settings = ET.parse(skin / "xml/SkinSettings.xml").getroot()
    first = ET.parse(skin / "xml/Includes_HadesHome.xml").getroot()
    check_home_rows(home, first, rows, settings)
    check_labels(settings)
    for path in sorted((skin / "xml").glob("*.xml")):
        check_facts(path.name, path.read_text(encoding="utf-8"))
    for fault in ("2015  \u00b7  Fantasy", "4K &#8226; HDR", "$INFO[ListItem.Duration(h:mm:ss)]"):
        rejected(lambda: check_facts("a window", f"<label>{fault}</label>"))
    cut = copy.deepcopy(settings)
    cut.find(".//control[@id='712']/label").text = "$LOCALIZE[33061] ($LOCALIZE[39162])"
    rejected(lambda: check_labels(cut))
    cut = copy.deepcopy(settings)
    cut.find(".//control[@id='6142']/onclick").text = "Skin.HadesHome(edit)"
    rejected(lambda: check_home_sections(home, ET.parse(skin / "xml/Includes.xml"), cut))
    cut = copy.deepcopy(home)
    cut.find(".//control[@id='9000']/content/item[2]/property[@name='id']").text = "tvshows"
    rejected(lambda: check_home_sections(cut, ET.parse(skin / "xml/Includes.xml"), settings))
    for path, name, value in (("./include[@name='HadesAddonRows']/definition/include[12]/param[@name='id']", "value",
                               "3$PARAM[number]11"),
                              ("./include[@name='HadesAddonRow']/definition//control[@id='$PARAM[id]4']", "id",
                               "$PARAM[id]9")):
        cut = copy.deepcopy(rows)
        cut.find(path).set(name, value)
        rejected(lambda: check_home_rows(home, first, cut, settings))
    for path, value in (("9000']/content/item[last()]/onclick", "ActivateWindow(Videos)"),
                        ("9000']/content/item[last()]/visible", "true"),
                        ("28120']/onback", "700"),
                        ("28120']/onclick", "Skin.HadesHome(folder3)")):
        cut = copy.deepcopy(home)
        cut.find(".//control[@id='" + path).text = value
        rejected(lambda: check_home_sections(cut, ET.parse(skin / "xml/Includes.xml"), settings))
    cut = copy.deepcopy(rows)
    del cut.find("./include[@name='HadesAddonRow']/definition/control[@id='$PARAM[id]9']").attrib["id"]
    rejected(lambda: check_home_rows(home, first, cut, settings))
    cut = copy.deepcopy(home)
    next(node for node in cut.iter("param") if node.get("value") == "tvshows" and
         node.get("name") == "section").set("value", "movies")
    rejected(lambda: check_home_rows(cut, first, rows, settings))
    cut = copy.deepcopy(home)
    next(node for node in cut.iter("control") if any(child.get("id") == "28117" for child in node)
         ).find("visible").text = "true"
    rejected(lambda: check_home_rows(cut, first, rows, settings))
    print("OK places for the rows of add-ons, and nothing of them on Home by default")
    check_home_search(ET.parse(skin / "xml/Custom_1107_SearchDialog.xml"),
                      ET.parse(skin / "xml/Includes.xml"))
    print("OK Home section navigation, labels, optional search and native list binding")
    exercise_player_menu_leaves(skin)
    exercise_versions(skin)
    print("OK the menu of the player leaves by itself while the film plays, and stays if asked to")
    check_video_navigation(skin)
    print("OK video actions, plot and metadata with or without a cast")
    check_video_details(skin)
    print("OK media details entry and return with a missing or updated codec")
    check_pieces.exercise_pieces(skin)
    check_format.exercise_format(skin)
    check_home_player.exercise_home_player(skin)
    check_television.exercise_television(skin)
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
