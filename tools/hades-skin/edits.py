# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What a rule about a word cannot say: the places of the skin that are otherwise in the add-on.

Each edit names what it looks for and how many times it is there. If the skin changes so that it is no longer so, the
build stops: an edit never finds less than it was written for.
"""
import re
from xml.etree import ElementTree as ET

import rules

LANDSCAPE = ("hades/meridian.png", "special://skin/media/hades/meridian.png")


class Edits:
    def __init__(self, files):
        self.files = files

    # to find

    def find(self, where, times, tag, test=None, **given):
        """The nodes with this tag and these attributes, and that which each is in"""
        found = [(parent, node) for parent in self.files[where].iter() for node in parent
                 if node.tag == tag and all(node.get(key) == value for key, value in given.items()) and
                 (not test or test(node))]
        if len(found) != times:
            raise ValueError(f"{where}: {len(found)} of {tag} {given}, and not {times}")
        return found

    def one(self, where, tag, test=None, **given):
        return self.find(where, 1, tag, test, **given)[0]

    def drop(self, where, times, tag, test=None, **given):
        for parent, node in self.find(where, times, tag, test, **given):
            parent.remove(node)

    def named(self, tag, name):
        """The include, the variable or the expression with this name, and the file it is in"""
        found = [(root, node) for root in self.files.values() for node in root.findall(tag) if node.get("name") == name]
        if len(found) != 1:
            raise ValueError(f"{len(found)} of {tag} {name}, and not one")
        return found[0]

    @staticmethod
    def given(call, **values):
        for name, value in values.items():
            old = [one for one in call.findall("param") if one.get("name") == name]
            if len(old) > 1:
                raise ValueError(f"{name} is given {len(old)} times")
            if value is None:
                if not old:
                    raise ValueError(f"nothing gives {name}")
                call.remove(old[0])
            elif old:
                old[0].text = None
                old[0].set("value", value)
            else:
                call.insert(0, ET.Element("param", name=name, value=value))

    @staticmethod
    def text(node, old, new):
        if (node.text or "").strip() != old:
            raise ValueError(f"{node.tag} says {node.text}, and not {old}")
        node.text = new

    # before the rules

    def first(self):
        """The logotype of a title, that Hades finds by itself: that of the film, or that of the series"""
        _, include = self.named("include", "HadesTitleLogo")
        parent = include.find("definition")
        image = parent.find("control")
        other = ET.fromstring(ET.tostring(image))
        for node, art, test in ((image, "clearlogo", "!String.IsEmpty($PARAM[item].Art(clearlogo))"),
                                (other, "tvshow.clearlogo", "String.IsEmpty($PARAM[item].Art(clearlogo))")):
            self.text(node.find("texture"), "$INFO[$PARAM[item].Art(hades.logo)]", f"$INFO[$PARAM[item].Art({art})]")
            ET.SubElement(node, "visible").text = test
        parent.append(other)
        # and that of what plays
        _, playing = self.named("variable", "PlayerClearLogoVar")
        value = playing.find("value")
        self.text(value, "$INFO[Player.Art(hades.logo)]", "$INFO[Player.Art(tvshow.clearlogo)]")
        value.set("condition", "!String.IsEmpty(Player.Art(tvshow.clearlogo))")
        ET.SubElement(playing, "value", condition="!String.IsEmpty(Player.Art(clearlogo))").text = \
            "$INFO[Player.Art(clearlogo)]"
        # the logotypes of the channels, as they come
        channels = {"Player.Art(hades.icon)": "Player.Icon", "ListItem.Art(hades.icon)": "ListItem.Icon",
                    "ListItem.Art(hades.channel)": "ListItem.ChannelLogo"}
        for root in self.files.values():
            for node in root.iter():
                for ours, theirs in channels.items():
                    if ours in (node.text or ""):
                        node.text = node.text.replace(ours, theirs)
        # the icon of a recording when it is a picture of it: Kodi gives it that of its channel where there is none
        none = "[String.IsEmpty(ListItem.Icon) | String.StartsWith(ListItem.Icon,Default) | " \
               "String.IsEqual(ListItem.Icon,ListItem.ChannelLogo)]"
        variables = self.files["Variables.xml"]
        still = ET.SubElement(variables, "variable", name="HadesStillVar")
        ET.SubElement(still, "value", condition=f"!{none}").text = "$INFO[ListItem.Icon]"
        for root in self.files.values():
            for node in root.iter():
                node.text = (node.text or "").replace("$INFO[ListItem.Art(hades.still)]", "$VAR[HadesStillVar]") \
                    .replace("String.IsEmpty(ListItem.Art(hades.still))", none) or None
        # the timer of Kodi, with its own name, that is there while it is not set
        _, timer = self.one("DialogButtonMenu.xml", "item", lambda node: any(
            one.text == "TurnOffLater" for one in node.findall("onclick")))
        self.text(timer.find("label"), "$LOCALIZE[66125]$INFO[System.TurnsOff,    ]", "$LOCALIZE[20150]")
        ET.SubElement(timer, "visible").text = "!System.HasAlarm(shutdowntimer)"
        for root in self.files.values():  # files that are not here
            for node in root.findall("include"):
                if node.get("file") and rules.GONE.fullmatch(node.get("file")):
                    root.remove(node)

    def codecs(self, source):
        """The names of the codecs, that Kodi in Hades has (xbmc/utils/CodecNames.h), written in the map that asks for them"""
        known = re.findall(r'^    \{"([^"]+)", "([^"]+)"\},$', source, re.M)
        known += [(f"pcm_{name}", "PCM") for name in ("s16le", "s16be", "s24le", "s24be", "s32le", "f32le", "bluray", "dvd")]
        known += [(f"dsd_{name}", "DSD") for name in ("lsbf", "msbf", "lsbf_planar", "msbf_planar")] + [("lpcm", "PCM"), ("s302m", "PCM")]
        # (one that is not in that table is written in capitals there; a map shows what it does not know as it is)
        known += [(name, name.upper()) for name in ("aac", "aiff", "alac", "ape", "ass", "av1", "cdda", "dsd", "dst", "dts", "flac", "flv", "mlp", "mp1", "mp2",
                                                    "mp3", "mpl2", "pcm", "sami", "ssa", "tak", "tta", "ttml", "vc-1", "vp3", "vp6", "vp7", "vp8", "vp9",
                                                    "wav", "wma", "wmv", "xsub")]
        if len({key for key, _ in known}) != len(known):
            raise ValueError("a codec with two names")
        asking = [node for root in self.files.values() for node in root.findall("map") if node.attrib.pop("names", None) == "codecs"]
        if len(known) < 150 or len(asking) != 1:
            raise ValueError(f"{len(known)} names of codecs, for {len(asking)} maps")
        for key, name in known:
            ET.SubElement(asking[0], "entry", key=key).text = name

    # after them

    def run(self):
        self.home()
        self.search()
        self.settings()
        self.colour_page()
        self.player()
        self.film_page()
        self.versions()
        self.system()
        self.menu()
        self.chips()
        self.lists()
        self.grounds()

    def home(self):
        # the names of the sections have the place of their mark, less a hair: "Music videos" took it all, and a screen that
        # rounds its letters otherwise cut it
        across = self.named("include", "HadesAcrossMenu")[1]
        names = [node for node in across.iter("control") if node.get("type") == "label"]
        if len(names) != 3:
            raise ValueError(f"the menu of Home has {len(names)} names, and not 3")
        for node in names:
            self.text(node.find("left"), "12", "6")
            self.text(node.find("width"), "172", "184")
        # the buttons under the menu at the side: Kodi alone counts from the edge of the button to its text, with its picture
        _, tool = self.named("include", "HadesSideTool")
        tool.remove(tool.find("hadespill"))
        tool.find("textoffsetx").text = str(sum(int(tool.findtext(tag)) for tag in ("radioposx", "radiowidth", "textoffsetx")))
        _, item = self.one("Home.xml", "property", lambda node: node.text == "$NUMBER[28100]", name="menu_id")
        item.text = "$NUMBER[28200]"
        for section, times, files in (("movies", "31104", "ActivateWindow(videos,files,return)"),
                                      ("tvshows", "31104", "ActivateWindow(videos,files,return)"),
                                      ("videos", "31105", "ActivateWindow(videos,root)")):
            hide = {"movies": "HomeMenuNoMovieButton", "tvshows": "HomeMenuNoTVShowButton", "videos": "HomeMenuNoVideosButton"}
            _, call = self.one("Home.xml", "include", lambda node: any(
                one.get("value") == f"Skin.SetBool({hide[section]})" and one.get("name") == "button3_onclick"
                for one in node.findall("param")), content="HadesSection")
            # the sources of the user, and nothing else to choose: rows of add-ons are put from their own folders
            self.given(call, text_label=f"$LOCALIZE[{times}]", button_label="$LOCALIZE[31110]", button_onclick=files,
                       button2_label="$LOCALIZE[31116]", button2_onclick=f"Skin.SetBool({hide[section]})", button2_then=None,
                       button3_label=None, button3_onclick=None, visible_3=None, buttons_height="178")

        # a list asks for its titles when Home opens, and one that got none does not ask again: a library that fills up while
        # Home is on the screen comes in this way, and only once
        films, series = ("[" + " + ".join(f"Skin.HasSetting(hades_first_no_{one})" for one in names) + "]"
                         for names in (("films", "unseen", "random"), ("series", "episodes")))
        done = "String.IsEmpty(Window(home).Property(HadesFilled))"
        timer = ET.SubElement(self.files["Timers.xml"], "timer")
        for tag, text in (
                ("name", "home_filled"),
                ("description", "Brings the titles of a library that was filled while Home was open"),
                ("start", "Window.IsActive(home) + !System.HasActiveModalDialog + Control.IsVisible(28205) + "
                          f"!Library.IsScanningVideo + {done} + [Library.HasContent(movies) + !{films} | "
                          f"Library.HasContent(tvshows) + !{series}]"),
                ("stop", f"!Window.IsActive(home) | !{done}"),
                ("onstart", "SetProperty(HadesFilled,1,home)"),
                ("onstart", "ReloadSkin()")):
            ET.SubElement(timer, tag).text = text

    def search(self):
        where = "Custom_1107_SearchDialog.xml"
        _, item = self.one(where, "item", lambda node: node.findtext("label") == "$LOCALIZE[137]")
        # the search of Kodi in the library: films, series, episodes, people and music
        for order in ("ActivateWindow(Videos,library://video/,return)", "SendClick(10025,8)"):
            ET.SubElement(item, "onclick").text = order

    def settings(self):
        where, look = "SkinSettings.xml", "Includes_HadesLook.xml"
        # colours: the themes and the tones that are ready
        for slider in ("813", "814"):
            parent, node = self.one(look, "control", id=slider)
            head = list(parent)[list(parent).index(node) - 1]
            if head.get("content") != "HadesLookHead":
                raise ValueError(f"{look}: what is before {slider} is not its head")
            parent.remove(head)
            parent.remove(node)
        for name, times in (("$LOCALIZE[67918]", 1), ("$LOCALIZE[67925]", 1)):  # corners, and text
            for parent, head in self.find(look, times, "include", lambda node: any(
                    one.get("value") == name for one in node.findall("param")), content="HadesLookHead"):
                after = list(parent)[list(parent).index(head) + 1]
                if after.get("content") != "HadesLookOptions" or after.find("content") is not None:
                    raise ValueError(f"{look}: {name} still has something to choose")
                parent.remove(head)
                parent.remove(after)
        self.text(self.one(look, "property", lambda node: node.text == "SKINDEFAULT")[1], "SKINDEFAULT", None)
        self.named("include", "HadesLookShare")[0].remove(self.named("include", "HadesLookShare")[1])
        # cards and movement, each on a page
        _, shapes = self.named("include", "HadesLookShapes")
        group = shapes.find("control")
        parts = {}
        for one in group.findall("include"):
            given = {param.get("name"): param.get("value") for param in one.findall("param")}
            parts[given.get("label") or given.get("id")] = one
        motion = [parts["$LOCALIZE[67926]"], parts["834"]]
        page = ET.fromstring(ET.tostring(group))
        for node in list(page):
            if node.tag in ("include", "control"):
                page.remove(node)
        page.set("id", "840")
        for node in page:
            node.text = {"830": "840", "Container(9000).HasFocus(8)": "Container(9000).HasFocus(9)"}.get(node.text, node.text)
        for node in motion:
            group.remove(node)
            page.append(node)
        shapes.append(page)
        _, reset = self.one(look, "control", id="835")
        group.remove(reset)
        self.drop(where, 1, "include", lambda node: node.text == "HadesLookShare")
        names = {"8": ("$LOCALIZE[67902]", "$LOCALIZE[67922]"), "9": ("$LOCALIZE[67903]", "$LOCALIZE[67926]")}
        for at, (old, new) in names.items():
            _, item = self.one(where, "item", id=at)
            self.text(item.find("label"), old, new)
        # what Kodi in Hades says of a film while it waits
        self.drop(where, 1, "control", type="radiobutton", id="628")
        # the rows of Home
        _, rows = self.one(where, "control", type="grouplist", id="630")
        for node in rows.findall("control"):
            rows.remove(node)
        ET.SubElement(rows, "include").text = "HadesRowSettings"
        _, help_text = self.named("variable", "SkinSettingsHelpTextVar")
        gone = {"6151", "6152", "813", "814", "815", "831", "833", "841", "842", "6141", "6142", "6143", "714"}
        for value in list(help_text):
            asked = set(re.findall(r"Control\.HasFocus\((\d+)\)", value.get("condition") or ""))
            if asked and asked <= gone or value.get("condition") == "Container(9000).HasFocus(5)":
                help_text.remove(value)
        for value in help_text:
            if value.get("condition") == "Container(9000).HasFocus(8)":
                value.text = "$LOCALIZE[67941]"
            if value.get("condition") == "Container(9000).HasFocus(9)":
                value.text = "$LOCALIZE[67943]"

    def colour_page(self):
        where = "Custom_1125_HadesColour.xml"
        self.drop(where, 1, "include", lambda node: any(
            one.get("value") == "1403" for one in node.findall("param")), content="HadesColourButton")
        _, first = self.one(where, "include", lambda node: any(
            one.get("value") == "SKINDEFAULT" for one in node.findall("param")), content="HadesColourTheme")
        self.given(first, theme="")
        self.text(self.one(where, "label", lambda node: node.text == "LibreELEC Hades")[1], "LibreELEC Hades", "Hades")
        _, line = self.one(where, "label", lambda node: "Dolby" in (node.text or ""))
        line.text = "$LOCALIZE[342]    $LOCALIZE[20343]    $LOCALIZE[2]"
        for _, call in self.find(where, 13, "include", content="HadesColourTone"):
            does = next(one for one in call.findall("param") if one.get("name") == "does")
            kind, at = does.get("value").split(",")
            does.set("value", f"Skin.SetString({rules.ACCENT},{rules.HUES[int(at)]})" if kind == "tone"
                     else f"Skin.Reset({rules.ACCENT})")
        _, order = self.one("Includes_HadesLook.xml", "onclick", lambda node: node.text == "Skin.HadesLook($PARAM[does])")
        order.text = "$PARAM[does]"

    def player(self):
        """The scopes and the page of the film, that Kodi draws in Hades. The line under the title has three buttons here: the
        picture, that opens Kodi's settings of it, the sound and the technical details"""
        where = "Includes_HadesPlayback.xml"
        for name in ("HadesOwnIcon70057", "HadesOwnClick70057"):
            root, node = self.named("include", name)
            root.remove(node)
        self.drop("VideoOSD.xml", 1, "include", lambda node: node.text == "HadesOwnIcon70057")
        # (left from the middle goes to the last button that is seen at the left: without that icon, on from the one before it)
        _, left = self.one("VideoOSD.xml", "control", type="grouplist", id="201")
        _, back = self.one("VideoOSD.xml", "onleft", lambda node: node.text == "70157")
        back.text = left.findall("control")[-1].get("id")
        _, click = self.named("include", "HadesOwnClick70056")
        self.text(click.find("onclick"), "Dialog.Close(VideoOSD)", "ActivateWindow(osdvideosettings)")
        _, name = self.named("variable", "HadesFilmNameVar")
        name[:] = [ET.fromstring("<value>$LOCALIZE[13395]</value>")]
        self.pills(where)
        gone = {"Control.HasFocus(70057) | Control.HasFocus(70157)": 0, "Control.HasFocus(70062)": 0}
        for root in self.files.values():  # their names and what they say
            for variable in root.findall("variable"):
                for value in list(variable):
                    if value.get("condition") in gone:
                        variable.remove(value)
                        gone[value.get("condition")] += 1
        if not all(gone.values()):
            raise ValueError(f"nothing says the names of what the player has no more: {gone}")
        self.one_dot()

    def pills(self, where):
        """The buttons of that line hold a picture and two facts, and are as wide as what they hold: the Kodi of Hades draws
        that. Here each is a button that is as wide as its words, which it does not show, and over the row goes another one,
        without focus, with the pictures and the words in the same places"""
        _, line = self.named("include", "HadesFilmLine")
        row = next(one for one in line.findall("control") if one.get("id") == "204")
        calls = row.findall("include")
        if [one.get("content") for one in calls] != ["HadesFilmPill"] * 4:
            raise ValueError("the line of the film is not four pills")
        _, pill = self.named("include", "HadesFilmPill")
        drawn = pill.find("definition/control")
        side = int(drawn.findtext("radioposx"))
        icon, gap = int(drawn.findtext("radiowidth")), int(drawn.findtext("textoffsetx"))
        height, between = int(drawn.findtext("height")), int(row.findtext("itemgap"))
        most, font = int(next(one for one in pill.findall("param") if one.get("name") == "most").text), drawn.findtext("font")
        over = ET.fromstring(
            f"<control type='grouplist'><left>{row.findtext('left')}</left><right>{row.findtext('right')}</right>"
            f"<top>{row.findtext('top')}</top><height>{height}</height><itemgap>0</itemgap>"
            "<orientation>horizontal</orientation><usecontrolcoords>true</usecontrolcoords></control>")
        for call in calls:
            at = list(row).index(call)
            row.remove(call)
            has = {one.get("name"): one.get("value") for one in call.findall("param")}
            if has["id"] == "70057":
                continue
            say, more = has["label"], has.get("label2", "")
            if more and not re.fullmatch(r"\$VAR\[\w+\]", more):
                raise ValueError(f"the second fact of {has['id']} is not a variable")
            fact = more[:-1] + ",  ]" if more else ""
            row.insert(at, ET.fromstring(
                f"<control type='button' id='{has['id']}'><width max='{most}'>auto</width><height>{height}</height>"
                f"<aligny>center</aligny><font>{font}</font><textoffsetx>{(2 * side + icon + gap) // 2}</textoffsetx>"
                f"<textcolor>00FFFFFF</textcolor><focusedcolor>00FFFFFF</focusedcolor><label>{say}{fact}</label>"
                + "".join(ET.tostring(drawn.find(one), encoding="unicode") for one in ("texturefocus", "texturenofocus"))
                + f"<include>HadesOwnClick{has['id']}</include></control>"))
            on = f"Control.HasFocus({has['id']})"
            left = side + (between + side if len(over.findall("control")) else 0)
            over.append(ET.fromstring(
                f"<control type='group'><left>{left}</left><top>{(height - icon) // 2}</top><width>{icon}</width>"
                f"<height>{icon}</height>" + "".join(
                    f"<control type='image'><width>{icon}</width><height>{icon}</height>"
                    f"<texture colordiffuse='{colour}'>{has['texture']}</texture><visible>{when}</visible></control>"
                    for colour, when in (("on_focus", on), ("white", "!" + on))) + "</control>"))
            for colour, soft, when in (("on_focus", "on_focus_soft", on), ("white", "silver", "!" + on)):
                over.append(ET.fromstring(
                    f"<control type='label'><left>{gap}</left><width max='{most - 2 * side - icon - gap}'>auto</width>"
                    f"<height>{height}</height><aligny>center</aligny><font>{font}</font><textcolor>{colour}</textcolor>"
                    f"<label>{say}{'[COLOR ' + soft + ']' + fact + '[/COLOR]' if fact else ''}</label>"
                    f"<visible>{when}</visible></control>"))
        line.insert(list(line).index(row) + 1, over)
        root, _ = self.named("include", "HadesFilmPill")
        root.remove(pill)

    def one_dot(self):
        """The progress of a film is drawn by two windows, the controls and the bar. In Hades both know the same place, to a
        fraction; here each has a whole number of its own, and for a moment there are two dots. That of the bar is the one
        that stays, until the arrows of the controls are in its place and nobody is seeking"""
        controls, bar, given = "VideoOSD.xml", "DialogSeekBar.xml", "Window(videoosd).Property(hades_arrows)"
        for _, slider in self.find(controls, 2, "control", lambda node: node.findtext("textureslidernib") == "hades/dot.png",
                                   type="slider"):
            slider.find("textureslidernib").set("colordiffuse", "00FFFFFF")
        _, arrows = self.one(controls, "control", type="button", id="87")
        for tag, order in (("onfocus", "SetProperty(hades_arrows,1,videoosd)"), ("onunfocus", "ClearProperty(hades_arrows,videoosd)")):
            ET.SubElement(arrows, tag).text = order
        window = self.files[controls]
        load = ET.Element("onload")
        load.text = "ClearProperty(hades_arrows,videoosd)"  # (the controls can go with the focus there)
        window.insert(0, load)
        _, dot = self.one(bar, "control", type="slider", id="401")
        ET.SubElement(dot, "visible").text = f"!Window.IsActive(videoosd) | String.IsEmpty({given}) | Player.Seeking"

    def film_page(self):
        """Under the cast, what is known of a title. In Hades there are before it rows of what the library has that goes with
        it: Kodi fills them there"""
        where = "DialogVideoInfo.xml"
        self.drop(where, 4, "include", content="HadesMoreRow")
        root, row = self.named("include", "HadesMoreRow")
        root.remove(row)
        _, below = self.one(where, "control", type="grouplist", id="5100")
        below.set("type", "group")
        for tag in ("orientation", "itemgap", "scrolltime"):
            below.remove(below.find(tag))
        # nor does the menu of a title say of which it is: Kodi moves its buttons down for that
        self.drop("DialogContextMenu.xml", 1, "animation", condition="Control.IsVisible(997)")

    def versions(self):
        """What each version of a film is, as Kodi tells it of a title: only Hades compares them"""
        labels = self.named("include", "HadesVersionFacts")[1].findall("definition/control/label")
        for label, say in zip(labels, ("$VAR[HadesLengthVar]", "$VAR[MediaVideoPropVar]", "$VAR[MediaAudioPropVar]"), strict=True):
            if "ListItem.Property(version." not in label.text:
                raise ValueError(f"a version of a film says {label.text}")
            label.text = say

    def system(self):
        """What the pages of the system say of LibreELEC Hades"""
        where = "Settings.xml"
        parent, item = self.one(where, "item", lambda node: node.findtext("label") == "LibreELEC Hades")
        at = list(parent).index(item)
        for name, addon in (("CoreELEC", "service.coreelec.settings"), ("LibreELEC", "service.libreelec.settings")):
            other = ET.fromstring(ET.tostring(item))
            other.find("label").text = name
            other.find("onclick").text = f"RunAddon({addon})"
            other.find("icon").text = "hades/tune.png"
            other.find("visible").text = f"System.AddonIsEnabled({addon})"
            parent.insert(at, other)
        parent.remove(item)
        self.text(self.one(where, "label2", lambda node: "$LOCALIZE[14220]" in (node.text or ""))[1],
                  "$LOCALIZE[14220], $LOCALIZE[63700], $LOCALIZE[63702], $LOCALIZE[14221]",
                  "$LOCALIZE[14220], $LOCALIZE[14221], $LOCALIZE[14125], $LOCALIZE[14092]")
        for order in ("RunScript(service.libreelec.settings,check)", "ActivateWindow(ServiceSettings,services.hadesweb)"):
            self.drop(where, 1, "item", lambda node, order=order: node.findtext("onclick") == order)
        self.drop("DialogVideoInfo.xml", 1, "control", type="button", id="16")  # who wrote it: only Kodi in Hades looks for it
        self.drop("DialogVideoInfo.xml", 1, "include", lambda node: any(
            (one.get("value") or one.text) == "SendClick(16)" for one in node.findall("param")))
        # only Kodi in Hades turns the picture off by itself and leaves the sound on
        self.drop("DialogButtonMenu.xml", 1, "item", lambda node: any(
            one.text == "Action(screenoff)" for one in node.findall("onclick")))
        # how a system starts again is a word of Kodi, and that Kodi starts again needs a system that starts it
        self.text(self.one("DialogButtonMenu.xml", "label", lambda node: node.text == "$ADDON[skin.estuary 54304]")[1],
                  "$ADDON[skin.estuary 54304]", "$LOCALIZE[13013]")
        restart = self.one("DialogButtonMenu.xml", "item", lambda node: node.findtext("onclick") == "RestartApp()")[1]
        self.text(restart.find("visible"), "System.Platform.Linux",
                  "System.AddonIsEnabled(service.libreelec.settings) | System.AddonIsEnabled(service.coreelec.settings)")
        # Kodi says each line of the system whole, and not its name apart
        line = self.named("include", "HadesInfoLine")[1].find("definition")
        name, value = line.findall("control")
        line.remove(value)
        name.remove(name.find("visible"))
        self.text(name.find("width"), "380", "1168")
        self.text(name.find("textcolor"), "grey", "white")
        for call in self.files["SettingsSystemInfo.xml"].iter("include"):
            for one in call.findall("param[@name='value_id']"):
                call.remove(one)
        self.text(self.one("SettingsSystemInfo.xml", "control", type="button", id="101")[1].find("label"),
                  "$ADDON[skin.estuary 51719]", "$LOCALIZE[12396]")
        # the page that Kodi has for its donations, which in Hades says what that build is
        page = self.one("SettingsSystemInfo.xml", "control", type="group", id="102")[1]
        text, pictures = page.find("control[@type='textbox']"), page.find("control[@type='multiimage']")
        page.find("description").text = "System Info page with a QR code that leads to the donations of Kodi"
        self.text(text.find("label"), "$ADDON[skin.estuary 51720]", "$LOCALIZE[12397][CR][CR]$LOCALIZE[12398]")
        self.text(pictures.find("imagepath"), "special://xbmc/media/about/", "special://xbmc/media/qr/kodilove/")
        for node, place in ((text, (460, 36, 732, 420)), (pictures, (40, 36, 380, 420))):
            for name, value in zip(("left", "top", "width", "height"), place):
                (node.find(name) if node.find(name) is not None else ET.SubElement(node, name)).text = str(value)
        # the mark and the name are the own of the add-on
        times = {"special://xbmc/media/vendor_icon.png": 0, "special://xbmc/media/vendor_logo.png": 0}
        for root in self.files.values():
            for node in root.iter():
                if (node.text or "").strip() in times:
                    times[node.text.strip()] += 1
                    node.text = "hades/mark.png" if "icon" in node.text else "hades/logo.png"
        if not all(times.values()):
            raise ValueError(f"the mark and the name: {times}")
        self.drop("Includes_DialogSelect.xml", 1, "onclick", condition="!String.IsEmpty($PARAM[action])")  # never true

    def lists(self):
        """The letters beside the bar of a list are a control of Hades: the bar goes by pages, and the big letter tells"""
        self.drop("Includes.xml", 1, "control", lambda node: [one.get("type") for one in node.findall("control")] == ["hadesletters"])
        for where, bars, big in (("Includes.xml", 2, 1), ("View_50_List.xml", 1, 0)):
            self.drop(where, 1, "control", type="hadesletters")
            # (the bar is not seen under them)
            self.drop(where, bars, "animation", lambda node: "$EXP[HadesByName]" in node.get("condition", ""))
            self.drop(where, big, "visible", lambda node: (node.text or "").startswith("![Control.HasFocus(531) | "))

    def chips(self):
        """Kodi in Hades leaves out what does not fit whole in a line; here the line has room for all, or says it in words"""
        root, chips = self.named("include", "HadesBadges")
        few = ET.fromstring(ET.tostring(chips))
        few.set("name", "HadesFewBadges")
        sound = list(few)[-1]
        label = next(one.get("value") for one in sound.findall("param") if one.get("name") == "label")
        if "AudioCodecFlagVar" not in label:
            raise ValueError(f"the last chip says {label}, and not the sound")
        few.remove(sound)
        root.insert(list(root).index(chips) + 1, few)
        words = ET.SubElement(self.files["Variables.xml"], "variable", name="HadesPaneTechVar")
        ET.SubElement(words, "value", condition="!String.IsEmpty(ListItem.AudioCodec) + !Window.IsActive(music) + "
                                                "!Window.IsActive(musicplaylist)").text = label + "    $VAR[HadesTechVar]"
        ET.SubElement(words, "value").text = "$VAR[HadesTechVar]"
        pane = self.named("include", "HadesPane")[1]
        narrow = ET.Element("param", name="narrow")
        narrow.text = "false"
        pane.insert(0, narrow)
        found = [(parent, node) for parent in pane.iter() for node in parent if node.text == "HadesBadges"]
        lines = [(parent, node) for parent in pane.iter("control") for node in parent if node.text == "$VAR[HadesTechVar]"]
        if (len(found), len(lines)) != (1, 1):
            raise ValueError(f"the pane has {len(found)} lines of chips and {len(lines)} of words, and not one of each")
        parent, node = found[0]
        node.set("condition", "!$PARAM[narrow]")
        ET.SubElement(parent, "include", condition="$PARAM[narrow]").text = "HadesFewBadges"
        line = lines[0][0]
        parent = next(one for one in pane.iter() if line in list(one))
        other = ET.fromstring(ET.tostring(line))
        self.text(other.find("label"), "$VAR[HadesTechVar]", "$VAR[HadesPaneTechVar]")
        ET.SubElement(line, "visible").text = "!$PARAM[narrow]"
        ET.SubElement(other, "visible").text = "$PARAM[narrow]"
        parent.insert(list(parent).index(line) + 1, other)
        self.given(self.named("include", "ListThumbInfoPanel")[1].find("definition/include"), narrow="true")
        # under the walls
        _, line = self.one("Includes_HadesViews.xml", "control", lambda node: node.findtext("top") == "941" and
                           node.findtext("align") == "right", type="grouplist")
        self.text(line.find("width"), "524", "620")
        _, line = self.one("Includes_HadesViews.xml", "control", lambda node: node.findtext("top") == "938", type="grouplist")
        self.text(line.find("width"), "1180", "1092")
        width = line.findall("control")[1].find("width")
        if width.get("max") != "520":
            raise ValueError(f"what is said of a title under a wall has {width.get('max')}, and not 520")
        width.set("max", "432")

    def menu(self):
        parent, search = self.one("Includes_MediaMenu.xml", "include", lambda node: node.text == "MediaMenuSearchButton")
        keep = ET.Element("include", condition=search.get("condition"))
        keep.text = "HadesKeepButtons"
        parent.insert(list(parent).index(search) + 1, keep)

    def grounds(self):
        """Where the landscape is written, the background of the look"""
        times = 0
        for root in self.files.values():
            for control in root.iter("control"):
                texture = control.find("texture")
                if control.get("type") != "image" or texture is None or (texture.text or "").strip() not in LANDSCAPE:
                    continue
                if control.find("visible") is None and texture.get("colordiffuse", "").startswith("$PARAM"):
                    continue
                times += 1
                control.set("type", "group")
                control.remove(texture)
                for node in control.findall("aspectratio"):
                    control.remove(node)
                alpha = texture.get("colordiffuse", "FFFFFFFF")
                if not re.fullmatch(r"[0-9A-F]{2}FFFFFF", alpha):
                    raise ValueError(f"a landscape in another colour: {alpha}")
                if alpha[:2] != "FF":
                    part = str(round(int(alpha[:2], 16) / 2.55))
                    fade = ET.Element("animation", effect="fade", start=part, end=part, time="0", condition="true")
                    fade.text = "Conditional"
                    control.insert(0, fade)
                call = ET.SubElement(control, "include", content="HadesGroundPicture")
                if texture.get("diffuse"):
                    ET.SubElement(call, "param", name="mask", value=texture.get("diffuse"))
            for value in (value for one in root.iter("variable") if one.get("name") != "HadesGroundCardVar" for value in one):
                if (value.text or "").strip() in LANDSCAPE:
                    value.text = "$VAR[HadesGroundCardVar]"
        if times != 7:
            raise ValueError(f"the landscape is written {times} times, and not 7")
