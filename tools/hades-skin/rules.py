# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What the skin of LibreELEC Hades says that only the Kodi of LibreELEC Hades understands, and what is said instead.

Each rule is about a word, wherever it is: a label that never has anything, a condition that is never true, an order that
does nothing. What hangs from them goes with them (make.py). A rule that no longer finds its word is an error of the
build: nothing here may stay behind when the skin changes.
"""
import re

NUMBER = r"[-\d.]+"

# Labels that are always empty: what the pages of Kodi in Hades tell the skin, and what its player knows
EMPTY = [re.compile(text, re.I) for text in (
    r"Window\(home\)\.Property\(hades\.(?!shelf\))[.\w$\[\]-]*\)",
    r"Window\(home\)\.Property\(HadesPanelTerm\)",
    r"(Container\(\d+\)\.)?ListItem\.Property\(Continue\.\w+\)",
    r"(Container\([\w$\[\]]*\)\.|Container\.)?ListItem\.Art\(hades\.logo\.wait\)",
    r"ListItem\.Property\((Addon\.(Creator|Summary|Description)|hades\.(oneline|now)|Person\.Others)\)",
    r"Window\.Property\(Hades\.Menu\.\w+\)",
    # (whether there is another group of channels: the arrows to it are there when nothing is said)
    r"Window\(pvrosdchannels\)\.Property\(Hades\.Groups\)",
    r"Window\(visualisation\)\.Property\(Hades\.Music\.\w+\)",
    # (Kodi has the lyrics of a song as they are written in it, with their times: the add-on of lyrics reads them better)
    r"MusicPlayer\.Lyrics",
    r"ListItem\.(DvProfile|VideoSource)",
    r"Player\.Process\((audio\.object\.count|audiobedlayout|audiodialnorm\w+|audiodialoguelevel|disccommentary\w*|"
    r"disctopmenu|videodvlayers|videodvoutput(choice)?|videooutputeotf)\)",
    r"System\.(RebootToOtherSystemLabel|SwitchDisplayLabel|SecondScreen|SecondScreenLabel)",
    r"Skin\.Hades(Code|Hue|Vivid)",
    r"System\.TurnsOff",
)]

# Conditions that are never true
FALSE = [re.compile(text, re.I) for text in (
    r"System\.(CanRebootToOtherSystem|CanRebootToWindows|CanSwitchDisplay|MenusOnSecondScreen|SecondScreen|"
    r"StereoEyesSwapped)",
    r"Window\.(IsActive|IsVisible|Is|Next|Previous|IsTopMost)\((hades\w+|10203)\)",
    r"Skin\.HasSetting\(hades_(scope_home|classic_home|continue_library_only|film_colour)\)",
    r"Player\.Process\((disccommentary|disctopmenu)\)",
    r"Skin\.HadesChanged\((look|general|pictures|menu|rows|player)\)",  # Hades names what goes back, and asks first
    r"Integer\.IsGreater\(Container\(511[1-4]\)\.NumItems,0\)",  # the rows of what goes with a title
    r"String\.(StartsWith|IsEqual)\(Container\(9000\)\.ListItem\.Property\(id\),(folder|own)\d?\)",
)]

# Conditions that are always true: a collection or an actor is seen in the lists of Kodi, not in the page that Hades has
TRUE = [re.compile(r"Skin\.HasSetting\(hades_plain_lists\)", re.I)]

# Expressions that are always the same here, whatever they ask in Hades
KNOWN = {"HadesOldHome": False, "HadesOnOldHome": False}

# Labels with another name, or that are said in another way
LABELS = [(re.compile(text, re.I), to) for text, to in (
    (r"System\.LanguageName\(((?:[^()]|\([^()]*\))*)\)", r"\1"),
    # (Kodi in Hades keeps in mind that the page of a title is down, where its information is; here the focus says it)
    (r"!String\.IsEmpty\(Window\(movieinformation\)\.Property\(Hades\.Info\.Below\)\)",
     "[ControlGroup(4000).HasFocus | Control.HasFocus(5102)]"),
    (r"String\.IsEmpty\(Window\(movieinformation\)\.Property\(Hades\.Info\.Below\)\)",
     "![ControlGroup(4000).HasFocus | Control.HasFocus(5102)]"),
    (r"VideoPlayer\.SubtitleLanguageEx", "VideoPlayer.SubtitlesLanguage"),
    (r"ListItem\.ContentRating", "ListItem.Mpaa"),
    (r"Skin\.CurrentColourTheme", "Skin.String(hades_theme)"),
    (r"Skin\.HadesChanged\(colour\)",
     "[!String.IsEmpty(Skin.String(hades_theme)) | !String.IsEmpty(Skin.String(hades_accent))]"),
    (r"Skin\.HadesChanged\(ground\)", "!String.IsEmpty(Skin.String(hades_ground))"),
    (r"Skin\.HadesChanged\(shape\)",
     "[!String.IsEmpty(Skin.String(hades_cards)) | !String.IsEmpty(Skin.String(hades_motion))]"),
    # (Hades looks for the logotype of a title in all the places that have one)
    (r"String\.IsEmpty\(((?:[^()]|\([^()]*\))*)\.Art\(hades\.logo\)\)",
     r"[String.IsEmpty(\1.Art(clearlogo)) + String.IsEmpty(\1.Art(tvshow.clearlogo))]"),
)]

HUES = {0: "250 0", 1: "25 62", 2: "48 70", 3: "75 72", 4: "110 60", 5: "145 58", 6: "172 62", 7: "205 62", 8: "245 62",
        9: "278 62", 10: "312 60", 11: "350 62"}

THEME, ACCENT, GROUND, CARDS, MOTION = "hades_theme", "hades_accent", "hades_ground", "hades_cards", "hades_motion"
HELD = [(THEME, "hades_held_theme"), (ACCENT, "hades_held_accent")]


def clear(*names):
    return [f"Skin.Reset({name})" for name in names]


def put(name, value):
    return [f"Skin.SetString({name},{value})"]


# Orders, and those that do the same with what every Kodi has. None: there is no such thing outside Hades
ORDERS = [(re.compile(text + r"\Z", re.I), to) for text, to in (
    (r"Skin\.HadesHome\(search\)", ["ActivateWindow(1107)"]),
    (r"Skin\.HadesLook\(theme,SKINDEFAULT\)", clear(THEME)),
    (r"Skin\.HadesLook\(theme,([^,()]+)\)", put(THEME, r"\1")),
    (r"Skin\.HadesLook\(tone,(\d+)\)", lambda match: put(ACCENT, HUES[int(match[1])])),
    (r"Skin\.HadesLook\(own,0\)", clear(ACCENT)),
    (r"Skin\.HadesLook\(ground,default\)", clear(GROUND)),
    (r"Skin\.HadesLook\(ground,(\w+)\)", put(GROUND, r"\1")),
    (r"Skin\.HadesLook\(cards,default\)", clear(CARDS) + ["ReloadSkin()"]),
    (r"Skin\.HadesLook\(cards,large\)", put(CARDS, "large") + ["ReloadSkin()"]),
    (r"Skin\.HadesLook\(motion,default\)", clear(MOTION) + ["ReloadSkin()"]),
    (r"Skin\.HadesLook\(motion,(soft|none)\)", put(MOTION, r"\1") + ["ReloadSkin()"]),
    (r"Skin\.HadesReset\(colour\)", clear(THEME, ACCENT)),
    (r"Skin\.HadesReset\(ground\)", clear(GROUND)),
    (r"Skin\.HadesReset\(shape\)", clear(CARDS, MOTION) + ["ReloadSkin()"]),
    (r"Skin\.HadesReset\(\w+\)", None),
    (r"Skin\.HadesLook\(hold\)", [f"Skin.SetString({held},$INFO[Skin.String({now})])" for now, held in HELD]),
    (r"Skin\.HadesLook\(undo\)", [f"Skin.SetString({now},$INFO[Skin.String({held})])" for now, held in HELD]),
    (r"Skin\.HadesLook\((shape,\w+|text,\w+|film|ask)\)", None),
    (r"Skin\.HadesHome\(\w+\)", None),
    (r"PlayerControl\(Hades\w+\)", None),
    (r"(RebootToOtherSystem|RebootToWindows|StereoPictureDepth|StereoSwapEyes)", None),
    (r"Action\((DiscCommentary|DiscTopMenu|secondscreen|switchdisplay)\)", None),
    (r"ActivateWindow\((10200|10203)\)", None),
    (r"ActivateWindow\(hadesviews\)", ["Container.NextViewMode"]),
    (r"TurnOffLater", ["AlarmClock(shutdowntimer,Shutdown())"]),
    (r"ActivateWindow\(hadesqueue\)", ["ActivateWindow(musicplaylist)"]),
    (r"(ActivateWindow|Dialog\.Close)\((hadeslyrics|hadesepisodes)\)", None),
    (r"Skin\.ToggleSetting\(hades_plain_lists\)", None),
)]

# Of the control factory of Hades: none is read by any other
TAGS = {"wholeonly", "fadepartial", "focusattop", "hadesscopehome", "hadesrow", "smaller", "reaches", "resetonload", "letters"}
ATTRIBUTES = {"hadeswide", "hadespointer", "hadesband", "hadesplayerinfo", "skipparent", "hideparent"}

# Windows that only Kodi in Hades opens
GONE = re.compile(r"DialogHades\w+\.xml|Hades(Page|Rows|Search)\.xml|DialogPlayerProcessInfo\.xml|"
                  r"Includes_Hades(PlayerInfo|Search|Page|Home)\.xml")
RENAMED = {"DialogPlayerProcessInfoKodi.xml": "DialogPlayerProcessInfo.xml"}
