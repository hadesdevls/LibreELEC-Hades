#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Extract the controls along with the service's actual open, close and redraw
# rules. Exercise the actions that can leave full-screen playback, including
# the default actions for Escape and Backspace, with and without an overlay,
# the keys that the window takes from the video while it is open, and how it
# gives its place to another window that opens over the video.
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc'
out = Path(sys.argv[2])
dialog = (root / 'dialogs/GUIDialogHadesScopes.cpp').read_text()
sound = (root / 'dialogs/GUIDialogHadesScopesSound.cpp').read_text()
header = (root / 'dialogs/GUIDialogHadesScopes.h').read_text()
player = (root / 'interfaces/builtins/PlayerBuiltins.cpp').read_text()
panel = (root / 'dialogs/HadesPanelActions.cpp').read_text()
video = (root / 'video/windows/GUIWindowFullScreen.cpp').read_text()
window = (root / 'guilib/GUIWindow.cpp').read_text()
service = (root / 'cores/VideoPlayer/VideoRenderers/HadesScopesService.cpp').read_text()


def method(src, head):
    if src.count('\n' + head) != 1:
        raise ValueError(head)
    start = src.index('\n' + head) + 1
    return src[start:src.index('\n}', start) + 2] + '\n'


def between(src, a, b):
    start = src.index(a)
    return src[start:src.index(b, start)]


code = ['namespace HADES_SCOPES {', between(service, 'enum Holder', 'constexpr int64_t AFAR_EVERY_US')]
for signature in ('static void OpenFor(Holder who)', 'static void CloseFor(Holder who)', 'void OpenAfar()',
                  'void CloseAfar()', 'void OpenRoom()', 'void CloseRoom()', 'bool IsOpenAfar()', 'void Open()', 'void Close()',
                  'bool IsCurrentVideo(const Shown& shown)'):
    code.append(method(service, signature))
    if signature == 'void CloseAfar()':
        code.append('static int s_rooms = 0;')
code.append('}')
code.append(between(dialog, 'constexpr int TABS = ', ';') + ';')
code.append(between(dialog, 'constexpr unsigned int HINT_MS', '\n//! In milliseconds'))
code.append(between(dialog, 'constexpr std::array<const char*, 8> VIEW_NAMES', '\n} // namespace'))
for line in ('constexpr int PLATE = ', 'constexpr int CORNER = ', 'constexpr int PILL = ', 'constexpr float PLATE_LEFT = ',
             'constexpr float CORNER_WIDE = ', 'constexpr float MARGIN = ', 'constexpr float PLATE_COLOURS = '):
    code.append(between(dialog, '\n' + line, ';') + ';')
for signature in ('CRect CGUIDialogHadesScopes::PlateAt(', 'CRect CGUIDialogHadesScopes::CornerAt(',
                  'CRect CGUIDialogHadesScopes::SeenOf(', 'void CGUIDialogHadesScopes::MakeWay()'):
    code.append(method(dialog, signature))
code.append(between(dialog, 'bool CGUIDialogHadesScopes::Allowed()', 'bool CGUIDialogHadesScopes::LoadXML'))
code.append(between(dialog, '//! The setting that keeps how the window was', '// ---- the keys'))
code.append(between(dialog, '//! Another view, size, corner or paint', '// ---- what is shown'))
for name in ('Set(', 'SetMeasurement(', 'FrameMove('):
    code.append(method(dialog, 'void CGUIDialogHadesScopes::' + name))
# (3.1) the keys of the room of the speakers, and its readings
code.append(between(sound, 'constexpr std::array HEIGHTS{', ';') + ';')
code.append(between(sound, 'constexpr double WAITS =', ';') + ';')
for name in ('void CGUIDialogHadesScopes::SoundMove()', 'bool CGUIDialogHadesScopes::SoundHold()',
             'void CGUIDialogHadesScopes::SoundGoesOn()', 'bool CGUIDialogHadesScopes::SoundKey(',
             'void CGUIDialogHadesScopes::SoundRoom(bool in)', 'void CGUIDialogHadesScopes::SoundOk()',
             'std::string_view CGUIDialogHadesScopes::SoundNothing('):
    code.append(method(sound, name).replace('RoomAt(PLANS[1])', 'RoomAt(1)')
                .replace('  Shown shown = HADES_SOUND', '  HADES_SOUND::Shown shown = HADES_SOUND').replace('(const Shown& shown)', '(const HADES_SOUND::Shown& shown)')
                .replace('=\n      WhyNothing(', '= HADES_SOUND::WhyNothing(').replace('Clock() -', 'HADES_SOUND::Clock() -'))
words = method(dialog, 'void CGUIDialogHadesScopes::Words(')
code.append(words[:words.index('  constexpr std::array<uint32_t, 5> TITLES')] + '  WordsBelow();\n}')
code.append(method(panel, 'void CHadesPanelActions::Analyser()'))
code.append('void Command(const std::string& paramlow)\n{\n  if (false) {}')
code.append(between(player, '  else if (paramlow == "hadesscopes")', '\n#endif') + '\n}')
code.append(method(window, 'bool CGUIWindow::OnBack(').replace('(int actionID)', '(int)'))
code.append('bool CGUIWindow::OnAction(const CAction& action)\n{\n  switch (action.GetID())\n  {')
code.append(between(window, '    case ACTION_NAV_BACK:', '    case ACTION_SHOW_INFO:'))
code.append('    default: return false;\n  }\n}')
full = method(video, 'bool CGUIWindowFullScreen::OnAction(')
# Omit the unrelated time, metadata, aspect, playlist and subtitle dialogs.
code.append(full[:full.index('  case ACTION_SHOW_OSD_TIME:')] + full[full.rindex('  default:'):])
(out / 'scopeactions.inc').write_text('\n'.join(code))
(out / 'scopedecl.inc').write_text(between(header, '  static bool Allowed();', '  bool CanBeActivated()'))
(out / 'scopefields.inc').write_text(
    between(header, '  static CGUIDialogHadesScopes* Current();', '\n  //! A place of the window') +
    '\n' + between(header, '  void Remember() const;', '\n  void Arrange();') +
    '\n' + between(header, '  void MakeWay();', '\n  void ArrangeTabs();') +
    '\n' + between(header, '  bool Paints() const', '\n  void AskFor();') +
    '\n' + between(header, '  bool m_soundOpen = false;', '\n  std::shared_ptr<const HADES_SOUND::Shown> m_still;') +
    '\n' + between(header, '  static inline bool m_asked', '\n  std::vector<Place> m_places;') +
    '\n' + between(header, '  uint64_t m_generation = 0;', '\n};') + '\n')
