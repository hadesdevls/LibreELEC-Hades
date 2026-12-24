#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check the 3D prompt against the Kodi checkout given as the first argument."""

from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(sys.argv[1]) / "xbmc"
cache = (root / "cores/DataCacheCore.cpp").read_text()
header = (root / "cores/DataCacheCore.h").read_text()
manager = (root / "guilib/StereoscopicsManager.cpp").read_text()


def section(source, begin, end):
    pos = source.index(begin)
    return source[pos:source.index(end, pos)]


# Use the actual cached fields, setter, getter, consumer and video reset block.
# Only the lock type, where a source is and the other parts of the player are
# replaced here.
code = r"""
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
namespace KODI::UTILS::CONNECTION
{
enum class Origin
{
  UNKNOWN
};
} // namespace KODI::UTILS::CONNECTION
class CDataCacheCore
{
public:
  std::recursive_mutex m_videoPlayerSection;
"""
# Stop at the video state itself. Unrelated owner and audio fields can follow it.
end = "  } m_playerVideoInfo;"
# What the player knows of its source is a type of its own, which that state holds, and so is
# what it knows of the commentary of a disc.
code += section(header, "  struct SSourceRead", "  };") + "  };\n"
code += section(header, "  struct SDiscCommentary", "  };") + "  };\n"
code += section(header, "  struct SPlayerVideoInfo", end) + end + "\n"
code += section(header, "  void SetVideoStereoMode(", "  void SetVideoSecondView(")
code += "  void Reset()\n  {\n"
code += section(section(cache, "void CDataCacheCore::Reset()", "void CDataCacheCore::ResetAudioCache()"),
                "    std::unique_lock lock(m_videoPlayerSection);", "\n  }")
code += "\n  }\n};\n"
code += section(cache, "void CDataCacheCore::SetVideoStereoMode(", "void CDataCacheCore::SetVideoSecondView(")
code += r"""
int main()
{
  CDataCacheCore video{};
  int checks = 0;
  auto expect = [&](bool ok, const char* what)
  {
    ++checks;
    if (!ok)
    {
      std::cerr << "FAIL " << what << '\n';
      std::exit(1);
    }
  };
  const std::string first = "left_right", second = "top_bottom";
  auto ask = [&] { return video.ConsumeVideoStereoModeChange(video.GetVideoStereoMode()); };
  video.SetVideoStereoMode(first);
  expect(ask(), "first layout");
  expect(!ask(), "another AV notification after Back");
  video.SetVideoStereoMode(first);
  expect(!ask(), "the same layout written again");
  video.SetVideoStereoMode(second);
  expect(!video.ConsumeVideoStereoModeChange(first), "stale notification");
  expect(ask(), "a real change while the dialog was open");
  video.SetVideoStereoMode("bottom_top");
  expect(ask(), "other eye first");
  video.SetVideoStereoMode("mono");
  video.SetVideoStereoMode("bottom_top");
  expect(ask(), "a return to 3D after 2D");
  video.Reset();
  expect(!ask(), "a closed player");
  video.SetVideoStereoMode("bottom_top");
  expect(ask(), "another movie with the same layout");
  video.Reset();
  video.SetVideoStereoMode(first);
  std::atomic<int> prompts{0};
  std::vector<std::thread> workers;
  for (int i = 0; i < 8; ++i)
    workers.emplace_back([&]
    {
      for (int j = 0; j < 1024; ++j)
      {
        video.SetVideoStereoMode(first);
        if (ask())
          ++prompts;
      }
    });
  for (auto& worker : workers)
    worker.join();
  expect(prompts == 1, "exactly one prompt for concurrent notifications");
  std::cout << "STEREO PROMPT PASSED " << checks << " checks, 8192 notifications\n";
}
"""

# The automatic prompt is the only consumer. Manual selection, the other
# playback policies and explicit user choices must remain independent.
case = section(manager, "void CStereoscopicsManager::AskStereoMode()", "void CStereoscopicsManager::OnPlaybackStopped(")
guard = "if (!CServiceBroker::GetDataCacheCore().ConsumeVideoStereoModeChange(playerMode))"
pos = case.index(guard)
if (manager.count("ConsumeVideoStereoModeChange(") != 1 or
        not case[pos + len(guard):].lstrip().startswith("return;") or
        not pos < case.index("TMSG_MEDIA_PAUSE") < case.index("pDlgSelect->Open()") <
        case.index("TMSG_MEDIA_UNPAUSE")):
    raise SystemExit("The automatic prompt must check the layout before pausing")

# The player's end waits for the thread of its events, on which a change of the stream is told: the question waits for
# its answer on the GUI thread, and goes with the video that it is about.
def waits(source):
    event = section(source, "case STEREOSCOPIC_PLAYBACK_MODE_ASK:", "case STEREOSCOPIC_PLAYBACK_MODE_PREFERRED:")
    told = section(source, "bool CStereoscopicsManager::OnMessage(", "bool CStereoscopicsManager::OnAction(")
    asks = section(source, "void CStereoscopicsManager::AskStereoMode()", "void CStereoscopicsManager::OnPlaybackStopped(")
    if "CGUIMessage(GUI_MSG_HADES_STEREO, 0, 0, STEREO_STEP_ASK)" not in event or "Open()" in event or "AskStereoMode" in event:
        return "The automatic prompt must not be asked on the thread of the player's events"
    if "message.GetParam1() == STEREO_STEP_ASK)\n      AskStereoMode();" not in told:
        return "The automatic prompt must be asked on the GUI thread"
    places = [told.find(part) for part in ("if (m_asking)", "m_askedOfOver = true;", "dialog->Close(true);")]
    if -1 in places or places != sorted(places) or "if (!m_askedOfOver)\n      SetStereoModeByUser(mode);" not in asks:
        return "The automatic prompt must go with the video that it is about"
    return None


if waits(manager):
    raise SystemExit(waits(manager))
# ... and each of these, altered, is found
for old, new in (("    if (CGUIComponent* gui = CServiceBroker::GetGUI())\n      gui->GetWindowManager().SendThreadMessage(\n"
                  "          CGUIMessage(GUI_MSG_HADES_STEREO, 0, 0, STEREO_STEP_ASK));\n", "    AskStereoMode();\n"),
                 ("== STEREO_STEP_ASK)\n      AskStereoMode();", "== STEREO_STEP_ASK)\n      OnStreamChange();"),
                 ("          dialog->Close(true);\n", "          dialog->Reset();\n"),
                 ("    if (!m_askedOfOver)\n", "    if (true)\n")):
    if manager.count(old) != 1 or not waits(manager.replace(old, new)):
        raise SystemExit("An altered prompt is not found: " + new.strip())
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / "stereo_prompt"
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O2", "-pthread",
                    "-x", "c++", "-", "-o", exe], input=code, text=True, check=True)
    subprocess.run([exe], check=True, timeout=15)
