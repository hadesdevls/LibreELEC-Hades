# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""In the source, how the wait for a slow display (DisplayWait.h) is wired: every place that tells of a loss of the
display starts it, nothing reads Kodi's own delay past it, the setting is off by default and bounded as the header is,
it is kept for all profiles and shown again with each, and the only keys that end it are OK and Play, never those of a
question.

Usage: display_wait_src.py <Kodi tree>
"""
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

tree = pathlib.Path(sys.argv[1])
gbm = tree / "xbmc/windowing/gbm"
failed = 0


def check(ok, what):
    global failed
    failed += not ok
    print(("ok   " if ok else "FAIL ") + what)


def body(text, start):
    at = text.index(start)
    return text[at:text.index("\n}\n", at)]


code = {f.name: re.sub(r"//[^\n]*", "", f.read_text(encoding="utf-8")) for f in sorted(gbm.glob("*.cpp"))}
win = code["WinSystemGbm.cpp"]
gles = code["WinSystemGbmGLESContext.cpp"]
reads = sum(text.count('"videoscreen.delayrefreshchange"') for text in code.values())
check(reads == 1 and '"videoscreen.delayrefreshchange"' in body(win, "void CWinSystemGbm::StartDisplayReset()"),
      "Kodi's own delay is read in one place, with the wait")
starts = {name: body(win, f"CWinSystemGbm::{name}(") for name in
          ("SetFullScreen", "AnnounceModesetGivenUp", "AnnounceHeldModeChange", "DisplayResetDue")}
starts["FlipStalled"] = body(gles, "bool CWinSystemGbmGLESContext::FlipStalled()")
missing = [name for name, text in starts.items() if text.count("StartDisplayReset();") != 1]
check(not missing, "each change that is told of starts it" + (": not " + ", ".join(missing) if missing else ""))
due = body(gles, "void CWinSystemGbmGLESContext::SendDisplayReset()")
check(due.count("DisplayResetDue(DVBRIDGE::VideoNumber())") == 1 and "IsTimePast" not in due and
      "DisplayResetDue(0)" in code["WinSystemGbmGLContext.cpp"], "the return of the display is told by it")

waits = re.findall(r"special://\w+/hades-display-waits\.txt",
                   "".join((gbm / name).read_text(encoding="utf-8") for name in ("WinSystemGbm.cpp", "DisplayWait.h")))
check(waits == ["special://masterprofile/hades-display-waits.txt"] * 2, "the wait of a display is one for all profiles")
loaded = win[win.index("void CWinSystemGbm::OnSettingsLoaded()"):] if "::OnSettingsLoaded()" in win else ""
loaded = loaded[:loaded.find("\n}\n")]
check("m_displayWaitShown.clear();" in loaded and "DisplayWaitFollow();" in loaded and
      win.count("->RegisterSettingsHandler(") == win.count("->UnregisterSettingsHandler(this)") == 1,
      "the settings of another profile show it again")

root = ET.parse(tree / "system/settings/settings.xml").getroot()
setting = next(s for s in root.iter("setting") if s.get("id") == "videoscreen.hadesdisplaywait")
header = (gbm / "DisplayWait.h").read_text(encoding="utf-8")
longest = re.search(r"MAX_SECONDS = (\d+);", header).group(1)
check(setting.findtext("default") == "0" and setting.findtext("constraints/minimum") == "0" and
      setting.findtext("constraints/maximum") == longest, "off by default, and no more than the header takes")
signal = (gbm / "DVStartSignal.h").read_text(encoding="utf-8")
margin = int(re.search(r"DISPLAY_WAIT_MS = (\d+);", signal).group(1))
check(int(longest) * 1000 < margin, "shorter than what native Dolby Vision waits for the display")

app = (tree / "xbmc/application/Application.cpp").read_text(encoding="utf-8")
hook = re.search(r"  if \(\((action\.GetID\(\)[^{]*?)EndDisplayWait\(\)\)\n    return true;\n", app)
keys = set(re.findall(r"ACTION_\w+", hook.group(1))) if hook else set()
check(keys == {"ACTION_SHOW_OSD", "ACTION_SELECT_ITEM", "ACTION_PLAYER_PLAY", "ACTION_PLAYER_PLAYPAUSE"} and
      "!CServiceBroker::GetGUI()->GetWindowManager().HasModalDialog(true)" in hook.group(1),
      "OK and Play end it, and a question on the screen keeps its OK")
print("DISPLAY-WAIT-SRC PASSED" if not failed else f"DISPLAY-WAIT-SRC FAILED: {failed}")
sys.exit(1 if failed else 0)
