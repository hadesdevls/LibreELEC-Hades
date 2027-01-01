# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Compile the actual callbacks and pending renderer settings with a
# controllable player and render thread. No graphics or input are needed.
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc'
dest = Path(sys.argv[2])


def between(text, start, end):
    assert text.count(start) == 1, start
    a = text.index(start)
    return text[a:text.index(end, a + len(start))]


def function(text, start):
    return between(text, start, '\n}') + '\n}\n'


app = root / 'application/ApplicationPlayer'
player = root / 'cores/VideoPlayer'
manager = player / 'VideoRenderers/RenderManager'
head = app.with_suffix('.h').read_text()
a = app.with_suffix('.cpp').read_text()
r = manager.with_suffix('.cpp').read_text()
video = (player / 'VideoPlayer.cpp').read_text()

# Cover where the extracted code runs, too.
assert a.count('    InvalidateStreams();') == 1
assert 'InvalidateStreams();' in function(a, 'std::shared_ptr<IPlayer> CApplicationPlayer::LetGoOfPlayer()')
assert 'InvalidateStreams();' in function(a, 'bool CApplicationPlayer::OpenFile(')
for body in ('void CRenderManager::FrameMove()', 'void CRenderManager::Render(bool clear,'):
    part = function(r, body)
    assert part.index('lock(m_statelock)') < part.index('ApplyPendingSettings();')

out = ['struct CApplicationPlayer\n{\n  std::mutex m_playerLock;\n  std::shared_ptr<IPlayer> m_pPlayer;\n',
       '  std::vector<std::shared_ptr<IPlayer>> m_retiredPlayers;\n',
       '  void ResetPlayer(bool explicitClose);\n  void DestroyRetiredPlayers();\n',
       '  std::shared_ptr<IPlayer> GetInternal();\n  std::shared_ptr<IPlayer> LetGoOfPlayer();\n',
       between(head, '  struct StreamCache\n', '  struct SNextItem\n')]
methods = ['int GetAudioStream()', 'int GetVideoStream()', 'int GetSubtitle()',
           'void SetAudioStream(int iStream)', 'void SetVideoStream(int iStream)',
           'void SetSubtitle(int iStream)', 'void SetSubtitleVisible(bool bVisible)']
for decl in methods:
    assert decl + ';' in head
    out.append('  ' + decl + ';\n')
out += ['};\n', between(a, 'void CApplicationPlayer::InvalidateStreams()', 'int CApplicationPlayer::GetAudioStream()')]
for decl in methods:
    out.append(function(a, decl.replace(' ', ' CApplicationPlayer::', 1)))
for method in ('SetVideoSettings(', 'ApplyPendingSettings()', 'SetViewMode(', 'DeleteRenderer()'):
    out.append(function(r, 'void CRenderManager::' + method))
out += ['bool StopResult(bool initial, bool menu, bool later)\n{\n',
        '  std::atomic<bool> m_bCloseRequest{initial};\n  int fileItem{};\n',
        '  auto UpdateClosingItem = [&](int, bool& request)\n  {\n',
        '    if (later) m_bCloseRequest = true;\n    if (menu) request = false;\n    return true;\n  };\n',
        between(video, '  bool closed{m_bCloseRequest.exchange(false)};', '\n  CloseStream('),
        '  return played && m_bCloseRequest;\n}\n']
# A reader can defer destruction until a different video is already on screen.
# Use the actual release and close operations with an observable display.
opening = function(video, 'bool CVideoPlayer::OpenFile(')
assert '  m_needsClose = true;\n  m_renderManager.PreInit();' in opening
assert '  CloseFile();' in function(video, 'CVideoPlayer::~CVideoPlayer()')
assert '  bool m_needsClose{false};' in (player / 'VideoPlayer.h').read_text()
assert '  ResetPlayer(true);' in function(a, 'void CApplicationPlayer::ClosePlayer()')
stop = function((root / 'application/Application.cpp').read_text(), 'bool CApplication::Stop(')
assert stop.index('StopRunningScripts();') < stop.index('DestroyRetiredPlayers();') < stop.index('UnregisterAE();')
out += [function(a, 'void CApplicationPlayer::ResetPlayer('),
        function(a, 'std::shared_ptr<IPlayer> CApplicationPlayer::GetInternal()'),
        function(a, 'std::shared_ptr<IPlayer> CApplicationPlayer::LetGoOfPlayer()'),
        function(a, 'void CApplicationPlayer::DestroyRetiredPlayers()'),
        function(video, 'bool CVideoPlayer::CloseFile(')]
dest.write_text(''.join(out))
