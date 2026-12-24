#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Extract the controls along with the service's actual open, close and redraw
# rules. Exercise the actions that can leave full-screen playback, including
# the default actions for Escape and Backspace, with and without an overlay.
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc'
out = Path(sys.argv[2])
dialog = (root / 'dialogs/GUIDialogHadesScopes.cpp').read_text()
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
for signature in ('static void OpenFor(Holder who, WaveMode mode)', 'static void CloseFor(Holder who)', 'void OpenAfar()',
                  'void CloseAfar()', 'bool IsOpenAfar()',
                  'void Open(WaveMode mode)', 'void Close()', 'void SetMode(WaveMode mode)', 'WaveMode Mode()'):
    code.append(method(service, signature))
code.append('}')
code.append(between(dialog, 'bool CGUIDialogHadesScopes::Allowed()', 'bool CGUIDialogHadesScopes::LoadXML'))
for name in ('OnInitWindow', 'OnDeinitWindow', 'FrameMove'):
    code.append(method(dialog, 'void CGUIDialogHadesScopes::' + name + '('))
words = method(dialog, 'void CGUIDialogHadesScopes::Words(')
code.append(words[:words.index('  // the numbers:')] + '}')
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
(out / 'scopefields.inc').write_text(between(header, '  static CGUIDialogHadesScopes* Current();', '  struct Graph'))
