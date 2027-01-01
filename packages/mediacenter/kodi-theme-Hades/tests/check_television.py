# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Television, the volume, music and when a title ends: what these windows have to say, each with its faults."""

import re
from xml.etree import ElementTree as ET


def check(ok, detail):
    if not ok:
        raise AssertionError(detail)


def tree(texts, name):
    return ET.fromstring(texts[name])


def values(texts, name, variable):
    return [(v.get("condition"), v.text) for v in tree(texts, name).findall(f"./variable[@name='{variable}']/value")]


def seen(node):
    return " + ".join(v.text for v in node.findall("visible") if v.text)


def check_volume(texts):
    """What goes to the receiver as it is has no volume to turn: no bar and no number, only why"""
    bar = tree(texts, "DialogVolumeBar.xml")
    for group in bar.findall("./controls/control[@type='group']"):
        shown = group.findtext("visible")
        if group.find(".//include[@content='HadesVolumeFixed']") is None:
            check("!Player.Passthrough" in shown, "the bar of the volume is shown for a sound that has none")
        else:
            check(" Player.Passthrough" in shown and group.find("./control[@type='progress']") is None, "why there is no volume is not told")
            check(group.find("./include[.='HadesOsdInsetDown']") is not None, "it is outside the picture of a scope film")
    slider = tree(texts, "Custom_1103_VolumeSlider.xml").find("./controls/control[@type='group']")
    for control in slider.findall("control"):
        if control.get("type") != "image":
            check(seen(control) == "!Player.Passthrough", f"a {control.get('type')} that turns nothing")
    fixed = tree(texts, "Includes_HadesPlayback.xml").find("./include[@name='HadesVolumeFixed']")
    check(fixed.findtext(".//control[@type='label']/label") == "$LOCALIZE[29802]", "why there is no volume")


def check_channel_on(texts):
    """The channel that is on, in every list of channels: its mark, and its name in the accent colour"""
    marks = [text for _, text in values(texts, "Variables.xml", "HadesTVMarkVar")]
    check(marks[:2] == ["hades/mark-record.png", "hades/mark-playing.png"], f"the marks of a channel: {marks}")
    opened, closed = (values(texts, "Variables.xml", f"HadesTVPlaying{end}Var") for end in ("", "End"))
    check(opened == [("ListItem.IsPlaying", "[COLOR warm]")] and closed == [("ListItem.IsPlaying", "[/COLOR]")], "Kodi only reads a colour that is closed")
    names = 0
    for name in ("Includes_PVR.xml", "MyPVRChannels.xml"):
        for label in tree(texts, name).iter("label"):
            if label.text and "HadesTVPlaying" in label.text:
                check(re.fullmatch(r"\$VAR\[HadesTVPlayingVar\][^\[]+\[[^\]]+\]\$VAR\[HadesTVPlayingEndVar\]", label.text), label.text)
                names += 1
    check(names == 10, f"the name of the channel that is on, in {names} places")


def check_live(texts):
    """Over the picture: the channel, and when the programme ends"""
    second = [text for condition, text in values(texts, "Variables.xml", "OSDSubLabelVar") if "Content(LiveTV) |" in (condition or "")]
    check(second and second[0].startswith("$INFO[VideoPlayer.ChannelNumberLabel,,    ]$INFO[VideoPlayer.ChannelName,,    ]"), f"the channel: {second}")
    head = tree(texts, "Custom_1109_TopBarOverlay.xml")
    ends = [seen(c) for c in head.iter("control") if "PVR.EpgEventFinishTime" in (c.findtext("label") or "")]
    check("Player.IsLive + VideoPlayer.HasEpg" in ends, f"when it ends: {ends}")
    episode = " ".join(text for _, text in values(texts, "Variables.xml", "VideoPlayerSeasonEpisodeAndNameLabel"))
    check("36906" not in episode and " - " not in episode, "the episode, as in the rest of Hades")


def check_switch(texts):
    """To change channel: the arrows go through the groups, and the card says what is on and what comes"""
    window = tree(texts, "DialogPVRChannelsOSD.xml")
    channels = window.find(".//control[@id='11']")
    check((channels.findtext("onleft"), channels.findtext("onright")) == ("PreviousChannelGroup", "NextChannelGroup"), "the arrows do not change the group")
    heads = [seen(c) for c in window.iter("control") if "Property(Hades.Groups)" in (c.findtext("visible") or "")]
    check(sorted(heads) == ["!String.IsEmpty(Window(pvrosdchannels).Property(Hades.Groups))", "String.IsEmpty(Window(pvrosdchannels).Property(Hades.Groups))"],
          f"the arrows beside the name of the group are for more than one: {heads}")
    arrows = [i.find("param[@name='onclick']").get("value") for i in window.iter("include") if i.get("content") == "HadesGroupArrow"]
    check(arrows == ["PreviousChannelGroup", "NextChannelGroup"], arrows)
    cards = {name: tree(texts, name).find(".//include[@content='HadesProgrammeCard']") for name in ("DialogPVRChannelsOSD.xml", "DialogPVRChannelGuide.xml")}
    check(cards["DialogPVRChannelsOSD.xml"].find("param[@name='next']").get("value") == "$VAR[HadesCardNextVar]", "what comes next")
    parts = tree(texts, "Includes_PVR.xml")
    words = parts.find("./include[@name='HadesProgrammeWords']")
    check(words.findtext(".//control[@type='progress']/info") == "Container(11).ListItem.Progress", "how far the programme is")
    # a day only where it is not today, and then the row needs its second line
    second = values(texts, "Variables.xml", "HadesProgrammeSecondVar")
    for condition, text in second:
        check(("ListItem.StartDate" in text) == ("HadesProgrammeOtherDay" in (condition or "")), f"the day of a programme: {text}")
    check("$EXP[HadesProgrammeOtherDay]" in parts.findtext("./expression[@name='HadesProgrammeTwoLines']"), "a day without its line")
    guide = texts["DialogPVRChannelGuide.xml"]
    check(guide.count("$EXP[HadesProgrammeTwoLines]") == 9 and "ListItem.Duration]" not in guide, "the lines of the guide of a channel")


def check_empty(texts):
    """A television without channels says so, and does not show the hours of nothing"""
    for name in ("MyPVRChannels.xml", "MyPVRGuide.xml", "MyPVRRecordings.xml", "MyPVRTimers.xml", "MyPVRSearch.xml"):
        check(any(i.text == "HadesEmpty" for i in tree(texts, name).iter("include")), f"{name} is left blank")
    grids = next(c for c in tree(texts, "MyPVRGuide.xml").iter("control") if c.get("id") == "63")
    hide = grids.find("animation")
    check(hide is not None and hide.get("condition") == "$EXP[hades_empty]" and hide.get("end") == "0", "the hours of a guide without channels")
    icons = [text for condition, text in values(texts, "Variables.xml", "HadesEmptyIconVar") if condition and ("radioguide" in condition or "MyPVRGuide" in condition)]
    check(icons == ["hades/radio.png", "hades/livetv.png"], icons)


def check_no_guide(texts):
    """A channel without a guide: its name is the title, and the sheet of its programmes says that there are none"""
    title = dict(values(texts, "Variables.xml", "NowPlayingBreadcrumbsVar"))
    order = list(title)
    alone = "VideoPlayer.Content(livetv) + String.IsEmpty(VideoPlayer.Title)"
    check(title.get(alone) == "$INFO[VideoPlayer.ChannelName]" and order.index(alone) < order.index("VideoPlayer.Content(livetv)"), "the title over the picture")
    line = values(texts, "Variables.xml", "OSDSubLabelVar")
    first = next(text for condition, text in line if "Content(LiveTV)" in condition)
    check(first == "$INFO[VideoPlayer.ChannelNumberLabel,,    ]$LOCALIZE[19055]", f"the line below it: {first}")
    whose = values(texts, "Variables.xml", "HadesGuideOfVar")
    check([text for _, text in whose] == ["$INFO[ListItem.ChannelName]", "$INFO[Container.ListItem.ChannelName]", "$INFO[VideoPlayer.ChannelName]", "$INFO[MusicPlayer.ChannelName]"], whose)
    heads = values(texts, "Variables.xml", "BreadcrumbsPVRChannelGuideVar")
    check(len(heads) == 3 and all(text.endswith("$LOCALIZE[19069]$VAR[HadesGuideOfVar, / ]") for _, text in heads) and heads[-1][0] is None, heads)
    says = [c for c in tree(texts, "DialogPVRChannelGuide.xml").iter("control") if seen(c) == "Integer.IsEqual(Container(11).NumItems,0)"]
    check(len(says) == 1 and any(c.findtext("label") == "$LOCALIZE[19055]" for c in says[0].iter("control")), "the sheet is left blank")


def check_ends(texts):
    """When a title would end: where it is the title of the page, and only of what is played whole"""
    parts = tree(texts, "Includes_HadesTitle.xml")
    word = parts.find("./include[@name='HadesEndsAt']/definition/include")
    label, shown = (word.find(f"param[@name='{name}']").get("value") for name in ("label", "visible"))
    check("EndTimeResume" in label and "$LOCALIZE[31080]" in label, label)
    check("Integer.IsGreater($PARAM[item].Duration(mins),0)" in shown, "the end of what has no length")
    check(all(f"DBType,{kind})" in shown for kind in ("tvshow", "season", "set")) and "IsFolder" in shown, "the end of a whole series")
    check(parts.findtext("./include[@name='HadesTitleLine']/param[@name='ends']") == "false", "it is not of each title of a row")
    asked = {}
    for name in ("Home.xml", "Includes_HadesHome.xml", "HadesPage.xml"):
        for line in tree(texts, name).iter("include"):
            if line.get("content") == "HadesTitleLine":
                asked[line.find("param[@name='name']").get("value")] = line.find("param[@name='ends']") is not None
    check(asked == dict(HadesHero=True, HadesFirst=True, HadesPageEpisode=True, HadesRail=False, HadesHome=False, HadesPageWork=False), asked)
    for name in ("HadesPage.xml", "DialogVideoInfo.xml"):
        check(any(i.get("content") == "HadesEndsAt" for i in tree(texts, name).iter("include")), f"{name} does not say when it ends")


def check_sheet(texts):
    """Down from the controls of the music opens its queue, and each part of the sheet has its button, where it has something"""
    parts = tree(texts, "Includes_HadesPlayback.xml")
    osd = tree(texts, "MusicOSD.xml")
    check(sum(i.text == "HadesToSheet" for i in osd.iter("include")) == 5 and "noop" not in [d.text for d in osd.iter("ondown")], "down from the controls")
    check([d.text for d in parts.findall("./include[@name='HadesToSheet']/ondown")] ==
          ["Close", "ActivateWindow(hadesqueue)", "Close", "ActivateWindow(hadeslyrics)"], "where down goes")
    check("![Window.IsVisible(hadeslyrics)" in parts.findall("./include[@name='HadesToSheet']/ondown")[1].get("condition"), "the queue over the lyrics that are open")
    for name, window in (("DialogHadesQueue.xml", "hadesqueue"), ("DialogHadesLyrics.xml", "hadeslyrics")):
        row = tree(texts, name).find(".//include[@content='HadesSheetParts']")
        check(row.find("param[@name='window']").get("value") == window, f"the parts of {name}")
    buttons = {i.find("param[@name='id']").get("value"): i.find("param[@name='part']").get("value")
               for i in parts.findall("./include[@name='HadesSheetParts']//include")}
    check(buttons == {"71": "lyrics", "72": "queue", "73": "artist", "74": "about"}, f"the parts of the sheet, as in GUIDialogHadesQueue.cpp: {buttons}")
    check(parts.findtext("./include[@name='HadesSheetPart']//visible") == "!String.IsEmpty(Window(visualisation).Property(Hades.Music.$PARAM[part]))", "a part with nothing")
    check("!Window.IsVisible(hadesqueue)" in " ".join(v.text or "" for v in tree(texts, "MusicVisualisation.xml").iter("visible")), "the words of the song under its queue")
    line = next(c for c in tree(texts, "DialogHadesQueue.xml").iter("control") if c.findtext("label") == "$VAR[HadesSheetLineVar]")
    top = int(parts.findtext("./include[@name='HadesSheetList']//control[@type='list']/top"))
    check(int(line.findtext("top")) + int(line.findtext("height")) + 16 <= top, "the line over the list touches its first row")


def check_letters(texts):
    """The bar of a list by name goes by its letters, which are drawn over it while it has the focus"""
    named = "$EXP[HadesByName]"
    roots = [tree(texts, name) for name in ("Includes.xml", "View_50_List.xml")]
    bars = {bar.get("id"): bar for root in roots for bar in root.iter("control") if bar.find("letters") is not None}
    letters = {one.findtext("pagecontrol"): one for root in roots for one in root.iter("control") if one.get("type") == "hadesletters"}
    check(set(bars) == set(letters) == {"531", "5199", "$PARAM[list_id]600"}, f"bars {sorted(bars)}, letters {sorted(letters)}")
    for number, bar in bars.items():
        shown = f"Control.HasFocus({number}) + [{named}]"
        check(bar.findtext("letters") == named and seen(letters[number]) == shown and letters[number].get("id"), f"the letters of {number}")
        check(any(a.get("condition") == shown and a.get("end") == "0" for a in bar.findall("animation")), f"the bar {number} under its letters")
    large = next(v.text for v in roots[0].iter("visible") if (v.text or "").startswith("![Control.HasFocus(531)"))
    check(all(f"Control.HasFocus({number})" in large for number in ("531", "5199", "50600", "502600")), f"the letter in large as well: {large}")


def check_song(texts):
    """Which song a music video is: eight seconds at each end, over the subtitles, with nothing to press"""
    when = tree(texts, "Includes_HadesPlayback.xml").findtext("./expression[@name='HadesSongSeen']")
    check(when.startswith("VideoPlayer.Content(musicvideos) + ") and "Integer.IsLess(Player.Time(secs),9)" in when, when)
    check("Integer.IsGreater(Player.Duration(secs),40) + Integer.IsLess(Player.TimeRemaining(secs),9)" in when, "the end of what has no length")
    check(all(f"!{one}" in when for one in ("System.HasActiveModalDialog", "Window.IsVisible(seekbar)", "Window.IsVisible(playerprocessinfo)")), "over another window")
    group = next(c for c in tree(texts, "VideoFullScreen.xml").iter("control") if c.findtext("visible") == "$EXP[HadesSongSeen]")
    check({c.get("type") for c in group.iter("control")} == {"group", "grouplist", "label"}, "it is only told")
    check(group.find("./include[.='HadesOsdInsetUp']") is not None, "it is outside the picture of a scope film")
    check(any("SubtitlesEnabled" in a.get("condition", "") and a.get("end") == "0,-170" for a in group.findall("animation")), "it is over the subtitles")


# What an action gets from outside goes in quotes: a comma in a path would end it
LOOSE = re.compile(r"(?:ActivateWindow|ReplaceWindow|PlayMedia|QueueMedia)\([^<]*?\$INFO\[[^\]]*(?:Path|FilenameAndPath|FolderPath|Artist|Label|Title)\)?[\],]")


def check_paths(texts):
    loose = [(name, found) for name, text in texts.items() for found in LOOSE.findall(text)]
    check(not loose, f"without quotes, a comma ends them: {loose}")


def check_home_cards(texts):
    """Television on the first screen: logotypes that can be seen, whole titles, and when below them"""
    card = tree(texts, "Includes_Home.xml").find("./include[@name='HadesChannelCard']")
    pictures = [t.text for t in card.iter("texture")]
    check("$INFO[ListItem.Art(hades.icon)]" in pictures and not [t for t in pictures if "ListItem.Icon]" in (t or "")], "the logotype of a channel, that may be black")
    check("$INFO[ListItem.Art(hades.still)]" in pictures, "a recording that has a picture of its own")
    rows = [i for i in tree(texts, "Home.xml").iter("include") if i.get("content") == "WidgetListPVR"]
    whole = [r for r in rows if r.find("./param[@name='label']") is not None]
    check(len(whole) == 4, f"the recordings and the timers, of television and of radio: {len(whole)}")
    for row in whole:
        param = {q.get("name"): q.get("value") for q in row.findall("param")}
        check(param["label"] == "$INFO[ListItem.Title]", "the title is cut by what follows it")
        recording = "pvr://recordings/" in param["content_path"]
        check(param["label2"].startswith("$VAR[HadesRecordingLineVar]" if recording else "$INFO[ListItem.Date]"), "when it was, or will be")
        check((param.get("still") == "true") == recording, "only a recording has a picture of its own")
    check(all("ListItem.Date" in text for _, text in values(texts, "Variables.xml", "HadesRecordingLineVar")), "a recording without its date")


BEHIND = ("Home.xml", "Includes_HadesHome.xml", "Settings.xml", "SettingsCategory.xml", "SettingsProfile.xml", "SettingsSystemInfo.xml",
          "SkinSettings.xml", "MyWeather.xml", "Custom_1100_AddonLauncher.xml")


def check_behind(texts):
    """Music without a visualization has nothing to show behind the windows: their pictures stay. And what plays is
    told in one line where a section begins right below it"""
    rule = tree(texts, "Includes_HadesLook.xml").findtext("./expression[@name='HadesPlaysBehind']")
    check(rule.startswith("Player.HasMedia + ![Player.HasAudio + !Player.HasVideo + ") and "!Visualisation.Enabled" in rule, rule)
    for name in BEHIND:
        for control in tree(texts, name).iter("control"):
            if control.get("type") in ("image", "multiimage"):
                check("Player.HasMedia" not in seen(control), f"{name}: a background that goes with music alone")
    ground = tree(texts, "Includes.xml").find("./include[@name='ColoredBackgroundImages']")
    check("![$EXP[HadesPlaysBehind]]" in [v.text for v in ground.iter("visible")], "the background goes with music alone")
    lines = [g for g in tree(texts, "Home.xml").iter("control") if g.get("type") == "grouplist" and "$INFO[Player.Title]" in [t.text for t in g.findall("./control/label")]]
    check(len(lines) == 2, f"what plays, in {len(lines)} ways")
    section = "!String.IsEqual(Container(9000).ListItem.Property(id),hades)"
    check(sorted(seen(g) for g in lines) == [section, section[1:]], "one way at a time")
    one = lines[0] if seen(lines[0]) == section else lines[1]
    check(int(one.findtext("top")) + int(one.findtext("height")) <= 41 and "$VAR[NowPlayingSublabelVar]" in [t.text for t in one.findall("./control/label")], "it is over the buttons of the section")


RULES = (
    (check_volume, "the volume of a sound that goes out as it is", (
        ("DialogVolumeBar.xml", "Window.IsActive(GameVolume) + !Player.Passthrough", "Window.IsActive(GameVolume)"),
        ("Custom_1103_VolumeSlider.xml", "<action>Volume</action>\n\t\t\t\t<visible>!Player.Passthrough</visible>", "<action>Volume</action>"),
        ("Includes_HadesPlayback.xml", "$LOCALIZE[29802]", "$INFO[Player.Volume]"))),
    (check_channel_on, "the channel that is on, in the lists and in the guide", (
        ("Variables.xml", '<value condition="ListItem.IsPlaying">hades/mark-playing.png</value>', ""),
        ("Variables.xml", '<value condition="ListItem.IsPlaying">[/COLOR]</value>', ""),
        ("MyPVRChannels.xml", "$VAR[HadesTVPlayingEndVar]", ""),
        ("Includes_PVR.xml", "$VAR[HadesTVPlayingVar]$INFO[ListItem.ChannelName]$VAR[HadesTVPlayingEndVar]", "$INFO[ListItem.ChannelName]"))),
    (check_live, "the channel and the end of the programme, over the picture", (
        ("Variables.xml", "$INFO[VideoPlayer.ChannelNumberLabel,,    ]$INFO[VideoPlayer.ChannelName,,    ]", ""),
        ("Custom_1109_TopBarOverlay.xml", "<visible>Player.IsLive + VideoPlayer.HasEpg</visible>", "<visible>Player.IsLive</visible>"))),
    (check_switch, "the groups with the arrows, and what comes next", (
        ("DialogPVRChannelsOSD.xml", "<onright>NextChannelGroup</onright>", "<onright>60</onright>"),
        ("DialogPVRChannelsOSD.xml", "<visible>!String.IsEmpty(Window(pvrosdchannels).Property(Hades.Groups))</visible>", ""),
        ("DialogPVRChannelsOSD.xml", "$VAR[HadesCardNextVar]", ""),
        ("Variables.xml", "$INFO[ListItem.StartDate]$INFO[ListItem.Genre,    ]", "$INFO[ListItem.Genre]"),
        ("DialogPVRChannelGuide.xml", "$EXP[HadesProgrammeTwoLines]", "!String.IsEmpty(ListItem.Genre)"))),
    (check_empty, "a television without channels", (
        ("MyPVRGuide.xml", "<include>HadesEmpty</include>", ""),
        ("MyPVRGuide.xml", 'condition="$EXP[hades_empty]"', 'condition="false"'),
        ("MyPVRChannels.xml", "<include>HadesEmpty</include>", ""))),
    (check_no_guide, "a channel without a guide", (
        ("Variables.xml", '<value condition="VideoPlayer.Content(livetv) + String.IsEmpty(VideoPlayer.Title)">$INFO[VideoPlayer.ChannelName]</value>', ""),
        ("Variables.xml", "$INFO[VideoPlayer.ChannelNumberLabel,,    ]$LOCALIZE[19055]", "$INFO[VideoPlayer.ChannelNumberLabel]"),
        ("Variables.xml", '<value condition="Window.IsActive(fullscreenvideo)">$INFO[VideoPlayer.ChannelName]</value>', ""),
        ("DialogPVRChannelGuide.xml", "<visible>Integer.IsEqual(Container(11).NumItems,0)</visible>", "<visible>false</visible>"))),
    (check_home_cards, "television on the first screen", (
        ("Includes_Home.xml", '<texture background="true">$INFO[ListItem.Art(hades.icon)]</texture>', '<texture background="true">$INFO[ListItem.Icon]</texture>'),
        ("Home.xml", '<param name="label" value="$INFO[ListItem.Title]" />', '<param name="label" value="$INFO[ListItem.Title]$INFO[ListItem.Date, (,)]" />'),
        ("Home.xml", '<param name="still" value="true" />', ""),
        ("Variables.xml", "$VAR[SeasonEpisodeAndNameLabel]$INFO[ListItem.Date,    ]", "$VAR[SeasonEpisodeAndNameLabel]"))),
    (check_behind, "the windows while music plays", (
        ("Home.xml", "<visible>![$EXP[HadesPlaysBehind]] + !String", "<visible>!Player.HasMedia + !String"),
        ("Settings.xml", "![$EXP[HadesPlaysBehind]]", "!Player.HasMedia"),
        ("Includes.xml", "<visible>![$EXP[HadesPlaysBehind]]</visible>", "<visible>!Player.HasMedia</visible>"),
        ("Includes_HadesLook.xml", "[!Visualisation.Enabled | ", "["),
        ("Home.xml", "\t<top>-3</top>", "\t<top>14</top>"))),
    (check_ends, "when a title would end, if it began now", (
        ("Includes_HadesTitle.xml", "Integer.IsGreater($PARAM[item].Duration(mins),0) + ", ""),
        ("Includes_HadesTitle.xml", " | String.IsEqual($PARAM[item].DBType,season)", ""),
        ("Includes_HadesTitle.xml", '<param name="ends">false</param>', '<param name="ends">true</param>'),
        ("Includes_HadesHome.xml", '<param name="ends" value="true" />', ""))),
    (check_sheet, "the queue, the artist and the lyrics beside the cover", (
        ("MusicOSD.xml", "<include>HadesToSheet</include>", "<ondown>noop</ondown>"),
        ("Includes_HadesPlayback.xml", " + ![Window.IsVisible(hadeslyrics) + !String.IsEmpty(Window(hadeslyrics).Property(Hades.Lyrics.Any))]", ""),
        ("DialogHadesLyrics.xml", '<param name="window" value="hadeslyrics" />', '<param name="window" value="hadesqueue" />'),
        ("Includes_HadesPlayback.xml", '<param name="id" value="73" />', '<param name="id" value="74" />'),
        ("Includes_HadesPlayback.xml", "<visible>!String.IsEmpty(Window(visualisation).Property(Hades.Music.$PARAM[part]))</visible>", ""),
        ("MusicVisualisation.xml", " + !Window.IsVisible(hadesqueue)", ""),
        ("DialogHadesQueue.xml", "<top>50</top>", "<top>56</top>"))),
    (check_letters, "a list by its letters, from its bar", (
        ("Includes.xml", "<letters>$EXP[HadesByName]</letters>", ""),
        ("Includes.xml", "<visible>Control.HasFocus(531) + [$EXP[HadesByName]]</visible>", ""),
        ("View_50_List.xml", '<control type="hadesletters" id="$PARAM[list_id]601">', '<control type="hadesletters">'),
        ("View_50_List.xml", 'condition="Control.HasFocus($PARAM[list_id]600) + [$EXP[HadesByName]]"', 'condition="false"'),
        ("Includes.xml", " | Control.HasFocus(502600)", ""))),
    (check_song, "which song a music video is", (
        ("Includes_HadesPlayback.xml", "VideoPlayer.Content(musicvideos) + ", ""),
        ("Includes_HadesPlayback.xml", "Integer.IsGreater(Player.Duration(secs),40) + ", ""),
        ("Includes_HadesPlayback.xml", "!System.HasActiveModalDialog + !Window.IsVisible(seekbar) + ", "!Window.IsVisible(seekbar) + "),
        ("VideoFullScreen.xml", "<include>HadesOsdInsetUp</include>", ""),
        ("VideoFullScreen.xml", 'end="0,-170"', 'end="0,0"'))),
    (check_paths, "paths and names with a comma", (
        ("Variables.xml", "ActivateWindow(music,$ESCINFO[ListItem.FilenameAndPath],return)", "ActivateWindow(music,$INFO[ListItem.FilenameAndPath],return)"),
        ("Home.xml", "$ESCINFO[Window(home).Property(Hades.Home.own2.Path)]", "$INFO[Window(home).Property(Hades.Home.own2.Path)]"),
        ("DialogVideoInfo.xml", "$ESCINFO[ListItem.Artist,musicdb://albums/?artist=,", "musicdb://albums/?artist=$INFO[ListItem.Artist,,"))),
)


def exercise_television(skin):
    texts = {p.name: p.read_text(encoding="utf-8") for p in (skin / "xml").glob("*.xml")}
    for rule, what, faults in RULES:
        rule(texts)
        for name, old, new in faults:
            check(old in texts[name], f"the fault is not there to make: {name}: {old}")
            try:
                rule({**texts, name: texts[name].replace(old, new, 1)})
            except AssertionError:
                continue
            raise AssertionError(f"a fault was not found: {name}: {old}")
        print(f"OK {what}")
