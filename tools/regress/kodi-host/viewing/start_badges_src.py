# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""In the source, how the badges of a video that starts (utils/StartBadges.h) are wired: from what goes out, off by
default, with no key taken from the video, each kind of bitstream named, and their window: the words that the dialog
sets and no other, in the upper part of the screen, with files that are there.

Usage: start_badges_src.py <Kodi tree>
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


gles = read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp")
at = gles.index("void CWinSystemGbmGLESContext::PublishPlaybackSummary(")
publish = gles[at:gles.index("\n}\n", at)]
picture = re.search(r"PictureOf\((.*?)\);", publish, re.S)
check(bool(picture) and re.sub(r"\s+", " ", picture.group(1)).strip() ==
      'm_outputSent, value("hades.dv.state") == "native", value("hades.dv.layers"), value("hades.src.hdrtype")' and
      re.search(r'std::string output = info\["hades\.out\.hdrtype"\];.*?m_outputSent = std::move\(output\);.*?'
                r'PublishPlaybackSummary\(info, now\);', gles, re.S) is not None,
      "the picture is what the display is sent")
check("sound.ready && !sound.track.codecName.empty()" in publish and
      "BitstreamName(format.m_streamInfo.m_type)" in publish and "Decoded(" in publish and
      "format.m_channelLayout.Count()" in publish[publish.index("Decoded("):],
      "the sound is what the sink was opened with")
check(re.search(r"Decoded\(\s*static_cast<int>\(format\.m_channelLayout\.Count\(\)\),\s*"
                r"LayoutSaid\(static_cast<int>\(format\.m_channelLayout\.Count\(\)\),\s*"
                r"CAEUtil::GetAVChannelLayout\(format\.m_channelLayout\)\)\);", publish) is not None and
      re.search(r"std::string LayoutSaid\(int channels, uint64_t layout\)\n\{\n  return channels > 0 \? StreamUtils::GetLayout\(",
                gles) is not None,
      "... and the layout that it was opened with, not the usual one of its number (3.1)")
check("step.state == SUM::State::READY, badges)" in publish, "only once what goes out has settled")

at = gles.index("\nconst char* BitstreamName(CAEStreamInfo::DataType type)\n{")
kinds = set(re.findall(r'return "(\w+)";', gles[at:gles.index("\n}\n", at)]))
named = set(re.findall(r'sent == "(\w+)"', read("xbmc/utils/StartBadges.h")))
check(kinds == named and len(kinds) > 5, "each kind of bitstream has its name")

dialog = read("xbmc/dialogs/GUIDialogHadesBadges.h")
check("bool OnAction(const CAction& /*action*/) override { return false; }" in dialog, "no key is taken")
setting = next(s for s in ET.parse(tree / "system/settings/settings.xml").getroot().iter("setting")
               if s.get("id") == "videoscreen.hadesstartbadges")
check(setting.findtext("default") == "false", "off by default")

xml = tree / "system/hades/overlays/DialogHadesBadges.xml"
window = ET.parse(xml).getroot()
used = set(re.findall(r"Window\.Property\((hades\.badges\.\w+)\)", xml.read_text(encoding="utf-8")))
code = set(re.findall(r'"(hades\.badges\.\w+)"', read("xbmc/dialogs/GUIDialogHadesBadges.cpp")))
check(used == code and len(code) == 4, "its window shows the words that the dialog sets")
row = window.find("controls/control")
check(int(row.findtext("top")) + int(row.findtext("height")) <= 200, "away from the subtitles")
files = {t.text for t in window.iter() if t.tag.startswith("texture")}
check(all((tree / f.replace("special://xbmc/", "")).is_file() for f in files), "its pictures are there")
print("START-BADGES-SRC PASSED" if not failed else f"START-BADGES-SRC FAILED: {failed}")
sys.exit(1 if failed else 0)
