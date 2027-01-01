# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""In the source, how the comparison of two picture profiles is wired (settings/HadesProfileCompare.h,
dialogs/GUIDialogHadesCompare.cpp): the row of the video settings that starts it, its two keys, the display that
sleeps or goes, an edit of the profiles, a paused picture drawn again, and its window: the words that the dialog sets
and no other, in the upper part of the screen, with files that are there.

Usage: compare_src.py <Kodi tree>
"""
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

tree = pathlib.Path(sys.argv[1])
failed = 0


def check(ok, what):
    global failed
    failed += not ok
    print(("ok   " if ok else "FAIL ") + what)


def read(path):
    return (tree / path).read_text(encoding="utf-8")


def body(text, head):
    at = text.index(head)
    return text[at:text.index("\n}\n", at)]


settings = read("xbmc/video/dialogs/GUIDialogVideoSettings.cpp")
add = body(settings, "void CGUIDialogVideoSettings::AddPictureProfile(")
check(re.search(r"  if \(CGUIDialogHadesCompare::Offered\(\)\)\n"
                r"    AddButton\(group, SETTING_VIDEO_HADES_COMPARE_PROFILES, 65930, SettingLevel::Basic\);\s*$", add)
      and add.index("m_pictureProfiles.empty()") < add.index("CGUIDialogHadesCompare::Offered()"),
      "it is a row below the picture profile of the video, where there are profiles")
check(re.search(r"if \(CGUIDialogHadesCompare::Ask\(\)\)\n\s*CServiceBroker::GetGUI\(\)->GetWindowManager\(\)\."
                r"CloseDialogs\(\);", body(settings, "void CGUIDialogVideoSettings::OnSettingAction(")),
      "started, the video is alone on the screen; cancelled, the person is back in the video settings")

app = read("xbmc/application/Application.cpp")
action = body(app, "bool CApplication::OnAction(")
check(action.index("CGUIDialogHadesCompare::OnPlayerAction(action)") < action.index("// The action PLAYPAUSE behaves as"),
      "its keys are taken before the player's")

window = read("xbmc/windowing/gbm/WinSystemGbm.cpp")
check('COMPARE::End("the display was put to sleep");' in body(window, "bool CWinSystemGbm::Hide()"),
      "a display put to sleep ends it")
gone = body(window, "bool CWinSystemGbm::CheckDisplayChange(")
at = gone.index("  if (disconnected)\n")
check('COMPARE::End("the display was disconnected");\n    return false;' in gone[at:gone.index("\n  }\n", at)],
      "so does one that is disconnected")

profiles = read("xbmc/settings/HadesProfilesKodi.cpp")
check("COMPARE::End(" in body(profiles, "void CProfilesSettings::OnSettingChanged(") and
      re.search(r"RegisterCallback\(\s*&KODI::SETTINGS::PROFILES::CProfilesSettings::GetInstance\(\),\s*"
                r"\{KODI::SETTINGS::PROFILES::SETTING_ON, KODI::SETTINGS::PROFILES::SETTING_EDIT,\s*"
                r"KODI::SETTINGS::PROFILES::SETTING_TEXT,\s*KODI::SETTINGS::PROFILES::SETTING_PEAK_COPY\}\);",
                read("xbmc/settings/Settings.cpp")),
      "and an edit of the profiles")

gles = read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp")
reread = body(gles, "void CWinSystemGbmGLESContext::DVProfileReread(")
check("  m_dvShown = {};\n" in reread, "native output draws the picture on the screen again")
hand = body(gles, "bool CWinSystemGbmGLESContext::SetVideoOutput(")
check(hand.count("m_dvProfileChanged = false;\n    DVProfileReread(true);\n") == 1,
      "a video that takes native output over reads its own profile")
for function in ("int CWinSystemGbmGLESContext::RenderDVConversion(", "int CWinSystemGbmGLESContext::RenderPlainMapping("):
    text = body(gles, function)
    check(0 <= text.find("if (KODI::UTILS::STEREO3D::TimerBegins(m_stereoRole))\n    ProfileMappingsReread();\n") <
          text.find("m_dvConvertBridge->SetConversionMapping(WithFilmBlack(m_dvConvertMapping, layer.video));"),
          "a mapping is read again before its picture, once for both views: " + function[33:-1])
begin = body(gles, "bool CWinSystemGbmGLESContext::BeginDVBridge(")
check(0 <= begin.find("DVProfileReread();\n    ProfileMappingsReread();\n") <
      begin.find("WithFilmBlack(m_dvLowLatencyMapping, ") < begin.find("LowLatencyMappingIs(lowLatencyMapping)") <
      begin.find("m_dvBridge->SetLowLatency(&lowLatencyMapping, "), "and that of Low-Latency before it is compared")

overlay = read("xbmc/dialogs/GUIDialogHadesOverlay.cpp")
over = re.search(r"\bOVER\[\] = \{([^}]*)\};", overlay)
over = re.findall(r"\w+", over[1]) if over else []
check("WINDOW_DIALOG_HADES_COMPARE" in over, "the badges of a video make way for it")
check("WINDOW_DIALOG_HADES_METER" in over, "and for the guide of the calibration")
manager = read("xbmc/guilib/GUIWindowManager.cpp")
check("Add(new CGUIDialogHadesCompare);" in manager and "DestroyWindow(WINDOW_DIALOG_HADES_COMPARE);" in manager,
      "its window is made and destroyed with the others")
check("bool OnAction(const CAction& /*action*/) override { return false; }" in
      read("xbmc/dialogs/GUIDialogHadesCompare.h"), "its window takes no key")

xml = tree / "system/hades/overlays/DialogHadesCompare.xml"
page = xml.read_text(encoding="utf-8")
used = set(re.findall(r"Window\.Property\((hades\.compare\.\w+)\)", page))
code = set(re.findall(r'"(hades\.compare\.\w+)"', read("xbmc/dialogs/GUIDialogHadesCompare.cpp")))
check(used == code == {"hades.compare.a", "hades.compare.b", "hades.compare.on"},
      "its window shows the words that the dialog sets")
root = ET.parse(xml).getroot()
rows = root.findall("controls/control")
check(all(int(r.findtext("top")) + int(r.findtext("height")) <= 200 for r in rows), "away from the subtitles")
files = {t.text for t in root.iter() if t.tag.startswith("texture")}
check(all((tree / f.replace("special://xbmc/", "")).is_file() for f in files), "its pictures are there")
shown = [(b.findtext("label"), b.findtext("visible"), b.findtext("texturefocus") and b.find("texturefocus").get("colordiffuse"))
         for b in rows[0].findall("control")]
filled = {label[0].lower(): seen for label, seen, colour in shown if colour == "FFF7F6F2"}
check(filled == {s: f"String.IsEqual(Window.Property(hades.compare.on),{s})" for s in "ab"},
      "the one that is on is the one that is filled")
print("COMPARE-SRC PASSED" if not failed else f"COMPARE-SRC FAILED: {failed}")
sys.exit(1 if failed else 0)
