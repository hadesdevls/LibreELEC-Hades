#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""bar_stays.py <Kodi source>: the playback bar opened with the mouse, which closes by itself, with and without a dialog
over it.

UpdateVisibility() of the bar and of every dialog, of the source, against doubles of the windows and of the clock. The
same with the list of dialogs that Kodi and Hades had before, with no rule at all, and with any window over the bar in
place of the dialogs that take the keys, must fail."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

BAR = 'xbmc/video/dialogs/GUIDialogVideoOSD.cpp'
DIALOG = 'xbmc/guilib/GUIDialog.cpp'
RULE = 'windows.GetTopmostModalDialog() != GetID()'
COPIES = (('a list of dialogs, without the search of subtitles and the windows of a skin',
           '(windows.GetTopmostModalDialog() != GetID() && windows.IsWindowActive(WINDOW_DIALOG_SELECT_AUDIO_STREAM))'),
          ('no dialog but those of Kodi', 'false'), ('any window over it', 'windows.GetTopmostDialog() != GetID()'))
DOUBLES = r'''
#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>
enum
{
  WINDOW_DIALOG_VIDEO_OSD = 1, WINDOW_DIALOG_AUDIO_OSD_SETTINGS, WINDOW_DIALOG_SUBTITLE_OSD_SETTINGS,
  WINDOW_DIALOG_VIDEO_OSD_SETTINGS, WINDOW_DIALOG_CMS_OSD_SETTINGS, WINDOW_DIALOG_VIDEO_BOOKMARKS,
  WINDOW_DIALOG_PVR_OSD_CHANNELS, WINDOW_DIALOG_PVR_CHANNEL_GUIDE, WINDOW_DIALOG_OSD_TELETEXT,
  WINDOW_DIALOG_SELECT_AUDIO_STREAM, WINDOW_DIALOG_SUBTITLES, WINDOW_DIALOG_HADES_PICTURE, SKINS_OWN, VOLUME_BAR
};
struct Open { int id; bool modal; };
struct Windows
{
  std::vector<Open> open;
  bool IsWindowActive(int id) const { return std::ranges::any_of(open, [&](const Open& o) { return o.id == id; }); }
  int GetTopmostDialog() const { return open.empty() ? 0 : open.back().id; }
  int GetTopmostModalDialog() const
  {
    for (auto it = open.rbegin(); it != open.rend(); ++it)
      if (it->modal)
        return it->id;
    return 0;
  }
} windows_;
bool mouse = false;
unsigned int now = 0;
struct Gui { Windows& GetWindowManager() { return windows_; } };
struct Input { bool IsMouseActive() const { return mouse; } };
struct CServiceBroker
{
  static Gui* GetGUI() { static Gui g; return &g; }
  static Input& GetInputManager() { static Input i; return i; }
};
struct CTimeUtils { static unsigned int GetFrameTime() { return now; } };
namespace INFO { constexpr int DEFAULT_CONTEXT = 0; struct Condition { bool Get(int) const { return true; } }; }
struct CGUIDialog
{
  virtual ~CGUIDialog() = default;
  virtual void UpdateVisibility();
  void SetAutoClose(unsigned int timeoutMs);
  void ResetAutoClose();
  void Open() { m_active = true; }
  void Close() { m_active = false; }
  bool HasProcessed() const { return true; }
  int GetID() const { return WINDOW_DIALOG_VIDEO_OSD; }
  std::shared_ptr<INFO::Condition> m_visibleCondition;
  bool m_autoClosing = false, m_active = false, m_closing = false, m_bAutoClosed = false;
  unsigned int m_showStartTime = 0, m_showDuration = 0;
};
struct CGUIDialogVideoOSD : CGUIDialog
{
  void UpdateVisibility() override;
};
'''
CASES = r'''
// whether the bar is there after so long, with a frame every 40 ms; what is over it leaves at a time
bool There(std::vector<Open> over, unsigned int until, unsigned int leaves = ~0U, bool moves = false, bool closes = true)
{
  windows_.open = {{WINDOW_DIALOG_VIDEO_OSD, true}};
  windows_.open.insert(windows_.open.end(), over.begin(), over.end());
  mouse = moves;
  now = 1000;
  CGUIDialogVideoOSD bar;
  bar.Open();
  if (closes)
    bar.SetAutoClose(3000);
  for (const unsigned int start = now; now < start + until && bar.m_active; now += 40)
  {
    if (now - start >= leaves)
      windows_.open = {{WINDOW_DIALOG_VIDEO_OSD, true}};
    bar.UpdateVisibility();
  }
  return bar.m_active;
}

int main()
{
  int bad = 0;
  const auto check = [&](bool ok, const char* what) { if (!ok) { ++bad; std::printf("FAIL: %s\n", what); } };
  check(There({}, 2900) && !There({}, 3200), "alone, it closes at its time");
  check(There({}, 60000, ~0U, true), "it stays while the mouse moves");
  check(There({}, 60000, ~0U, false, false), "opened with the keys, it does not close by itself");
  for (int id = WINDOW_DIALOG_AUDIO_OSD_SETTINGS; id <= SKINS_OWN; ++id)
  {
    check(There({{id, true}}, 60000), "it stays under a dialog, whichever it is");
    check(There({{id, true}}, 22800, 20000) && !There({{id, true}}, 23200, 20000), "... and has all its time again after it");
  }
  check(!There({{VOLUME_BAR, false}}, 3200), "what only shows something over it does not keep it");
  check(There({{WINDOW_DIALOG_SUBTITLES, true}, {VOLUME_BAR, false}}, 60000), "... nor hides that there is a dialog");
  std::printf("Playback bar failures: %d/27\n", bad);
  return bad != 0;
}
'''


def method(source, signature):
    assert source.count(signature + '\n{') == 1, signature
    start = source.index(signature + '\n{')
    return source[start:source.index('\n}\n', start) + 3]


def build(folder, name, body):
    source, program = folder / f'{name}.cpp', folder / name
    source.write_text(DOUBLES + body + CASES, encoding='utf-8')
    subprocess.run(['g++', '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    '-Wall', '-o', program, source], check=True)
    return subprocess.run([program], capture_output=True, text=True, timeout=60)


def main():
    root = Path(sys.argv[1])
    dialog = (root / DIALOG).read_text(encoding='utf-8')
    rest = ''.join(method(dialog, s) for s in ('void CGUIDialog::UpdateVisibility()', 'void CGUIDialog::SetAutoClose(unsigned int timeoutMs)',
                                               'void CGUIDialog::ResetAutoClose(void)'))
    bar = method((root / BAR).read_text(encoding='utf-8'), 'void CGUIDialogVideoOSD::UpdateVisibility()')
    bar = re.sub(r'\s+', ' ', re.sub(r'//[^\n]*', '', bar)) + '\n'
    if bar.count(RULE) != 1:
        sys.exit('the rule is not where this test looks for it')
    with tempfile.TemporaryDirectory(prefix='hades-bar-') as folder:
        now = build(Path(folder), 'now', rest + bar)
        for n, (name, other) in enumerate(COPIES):
            if build(Path(folder), f'copy{n}', rest + bar.replace(RULE, other)).returncode == 0:
                sys.exit('it does not notice: ' + name)
    print(now.stdout + now.stderr, end='')
    return now.returncode


if __name__ == '__main__':
    raise SystemExit(main())
