# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Build the appearance fixture from the checked-out application and add-on sources."""

from pathlib import Path
import sys


def method(src, signature):
    if src.count(signature) != 1:
        raise ValueError(signature)
    start = src.index(signature)
    return src[start:src.index('\n}', start) + 2]


def generate(tree, directory):
    xbmc = tree / 'xbmc'

    def read(relative):
        return (xbmc / relative).read_text(encoding='utf-8')

    addon = read('addons/Addon.cpp')
    skin = read('addons/Skin.cpp')
    app = read('application/ApplicationSkinHandling.cpp')
    with (directory / 'skin_choice.inc').open('w', encoding='utf-8') as out:
        print(method(read('dialogs/GUIDialogYesNo.cpp'),
                     'CGUIDialogYesNo::DialogResult CGUIDialogYesNo::GetResult() const'), file=out)
        helper = read('messaging/helpers/DialogHelper.cpp')
        print('namespace KODI::MESSAGING::HELPERS {', file=out)
        print(method(helper, 'DialogResponse ShowYesNoCustomDialog('), file=out)
        print(method(helper, 'DialogResponse ShowYesNoDialogText('), file=out)
        print('} // namespace KODI::MESSAGING::HELPERS', file=out)
        print('namespace ADDON {', file=out)
        for signature in ('bool CAddon::InitSettings(', 'bool CAddon::LoadUserSettings(',
                          'bool CAddon::SaveSettings('):
            print(method(addon, signature), file=out)
        # Resolution discovery precedes Start. The fixture supplies a memory directory.
        print(method(skin, 'struct CSkinInfo::PreparedHome') + ';', file=out)
        start = skin.index('\n};', skin.index('struct closestRes\n')) + 3
        out.write(skin[start:skin.index('bool CSkinInfo::IsResolutionChanged()', start)])
        for signature in ('void CSkinInfo::Unload()', 'bool CSkinInfo::HasSkinFile(',
                          'void CSkinInfo::SettingOptionsSkinThemesFiller(',
                          'void CSkinSettingUpdateHandler::TriggerSave()',
                          'void CSkinSettingUpdateHandler::OnTimeout()'):
            print(method(skin, signature), file=out)
        print('} // namespace ADDON', file=out)
        print(method(read('interfaces/builtins/SkinBuiltins.cpp'),
                     'static int ReloadSkin(const std::vector<std::string>& params)'), file=out)
        print(method(read('guilib/GUIControlGroup.cpp'),
                     'CGUIControl *CGUIControlGroup::GetFirstFocusableControl(int id)'), file=out)
        # Focus must stay usable when a control or custom window disappears.
        window = read('guilib/GUIWindow.cpp')
        print(method(window, 'bool CGUIWindow::LoadXML('), file=out)
        focus = window.index('  case GUI_MSG_SETFOCUS:', window.index('CGUIWindow::OnMessage('))
        end = window.index('  case GUI_MSG_EXCLUSIVE_MOUSE:', focus)
        print('bool CGUIWindow::OnMessage(CGUIMessage& message)\n{\n  switch (message.type)\n  {',
              file=out)
        print(window[focus:end], file=out)
        print('  }\n  return false;\n}', file=out)
        print(method(read('application/Application.cpp'), 'void CApplication::SetLoggingIn('),
              file=out)
        # Keep the exact player, unload, deferred-reload, dialog and callback paths.
        # Skip custom window enumeration and per-frame timers.
        start = app.index('using namespace KODI::MESSAGING;')
        out.write(app[start:app.index('bool CApplicationSkinHandling::LoadCustomWindows()', start)])
        out.write(app[app.index('void CApplicationSkinHandling::ReloadSkin(bool confirm)'):
                      app.index('void CApplicationSkinHandling::ProcessSkin()')])


if __name__ == '__main__':
    generate(*map(Path, sys.argv[1:]))
