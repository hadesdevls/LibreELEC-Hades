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
        for signature in ('void CSkinInfo::DetachProfile()', 'bool CSkinInfo::SettingsLoaded(',
                          'void CSkinInfo::Unload()', 'bool CSkinInfo::HasSkinFile(',
                          'void CSkinInfo::SettingOptionsSkinThemesFiller(',
                          'void CSkinSettingUpdateHandler::Stop()',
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
        out.write(app[app.index('void CApplicationSkinHandling::AbortProfileLoad()'):
                      app.index('void CApplicationSkinHandling::ProcessSkin()')])


def profile(tree, directory):
    xbmc = tree / 'xbmc'
    profiles = (xbmc / 'profiles/ProfileManager.cpp').read_text(encoding='utf-8')
    app = (xbmc / 'application/Application.cpp').read_text(encoding='utf-8')
    lang = (xbmc / 'LangInfo.cpp').read_text(encoding='utf-8')
    with (directory / 'skin_profile.inc').open('w', encoding='utf-8') as out:
        print('''struct LangContext
{
  void SetAudioLanguage(const string&) {}
  void SetSubtitleLanguage(const string&) {}
  bool SetLanguage(const string&, bool reloadServices);
} g_langInfo;
bool LangContext::SetLanguage(const string&, bool reloadServices)
{
  if (!languageOk)
    return false;''', file=out)
        language = method(lang, 'bool CLangInfo::SetLanguage(')
        print(language[language.rindex('  if (reloadServices)'):], file=out)
        print(method(app, 'bool CApplication::LoadLanguage('), file=out)
        # The end of the start, which says whether the interface is ready.
        boot = method(app, 'bool CApplication::Initialize()')
        print('template<class T>\n'
              'bool CApplication::EndOfStart(bool guiCreated, bool uiInitializationFinished, T* profileManager)\n{',
              file=out)
        print(boot[boot.index('  // if the user interfaces has been fully initialized'):], file=out)
        windows = (xbmc / 'guilib/GUIWindowManager.cpp').read_text(encoding='utf-8')
        # Use the real add/remove and deferred-delete paths. A profile
        # switch happens after UI_READY has retired the initial splash.
        for signature in ('bool CGUIWindowManager::Add(CGUIWindow*',
                          'int CGUIWindowManager::GetTopmostDialog(bool modal, bool ignoreClosing)',
                          'int CGUIWindowManager::GetTopmostModalDialog(bool ignoreClosing',
                          'void CGUIWindowManager::Remove(int id)',
                          'void CGUIWindowManager::Delete(int id)',
                          'void CGUIWindowManager::BeginProfileSwitch()',
                          'void CGUIWindowManager::ResetProfileHistory()'):
            print(method(windows, signature), file=out)
        boot = method(windows, 'void CGUIWindowManager::CreateWindows()')
        splash, = [line for line in boot.splitlines() if 'new CGUIWindowSplash' in line]
        print('void CGUIWindowManager::CreateWindows()\n{\n' + splash + '\n}', file=out)
        messages = (xbmc / 'application/ApplicationMessageHandling.cpp').read_text(encoding='utf-8')
        ui = method(messages, 'bool CApplicationMessageHandling::OnMessage(const CGUIMessage&')
        first = ui.index('if (message.GetParam1() == GUI_MSG_UI_READY)')
        last = ui.index('else if (message.GetParam1() == GUI_MSG_WINDOW_RESIZE)', first)
        print('bool handleReady(CApplication& m_app, const CGUIMessage& message)\n{', file=out)
        print(ui[first:last] + '\n  return false;\n}', file=out)
        # Exercise the guards in front of window activation, Back and
        # global shortcuts. A modal can still process its own input.
        action = method(app, 'bool CApplication::OnAction(const CAction &action)')
        print(action[:action.index('  // special case for switching between GUI')] +
              '  (void)action;\n  return false;\n}', file=out)
        nav = method(windows, 'void CGUIWindowManager::PreviousWindow()')
        print(nav[:nav.index('  m_windowHistory.pop_back();')] +
              '  throw logic_error("unexpected previous window");\n}', file=out)
        activation = method(windows, 'void CGUIWindowManager::ActivateWindow_Internal(')
        print(activation[:activation.index('  // translate virtual windows')] +
              '  (void)params;\n  (void)force;\n  Open(iWindowID, swappingWindows);\n}', file=out)
        action = method(windows, 'bool CGUIWindowManager::HandleAction(')
        start = action.index('\n  }', action.index('if (topmost > m_activeDialogs.size())')) + 4
        print('''bool CGUIWindowManager::HandleAction(const CAction& action) const
{
  std::unique_lock lock(CServiceBroker::GetWinSystem()->GetGfxContext());
  if (GetTopmostModalDialog() != WINDOW_INVALID)
    return modalHandled;''' + action[start:], file=out)
        print(method(windows, 'bool CGUIWindowManager::OnAction('), file=out)
        print('#define g_application (*app)', file=out)
        start = profiles.index('namespace\n{', profiles.index('static CProfile EmptyProfile;'))
        print(profiles[start:profiles.index('} // namespace', start) + 1], file=out)
        for signature in ('void CProfileManager::SetCurrentProfileId(',
                          'bool CProfileManager::LoadProfileInternal(',
                          'bool CProfileManager::LoadLoginProfile()',
                          'void CProfileManager::LogOff()',
                          'bool CProfileManager::IsProfileWindowPending() const',
                          'void CProfileManager::PrepareLoadProfile(',
                          'const CProfile& CProfileManager::GetCurrentProfile() const',
                          'CProfile* CProfileManager::GetProfile(unsigned int index)\n',
                          'int CProfileManager::GetProfileIndexById(',
                          'std::string CProfileManager::GetDatabaseFolder() const',
                          'bool CProfileManager::DeleteProfile(',
                          'bool CProfileManager::LoadProfile(',
                          'void CProfileManager::AbortProfileLoad()',
                          'bool CProfileManager::FinalizeLoadProfile(',
                          'void CProfileManager::LoadMasterProfileForLogin()',
                          'void CProfileManager::FinishProfileWindow('):
            print(method(profiles, signature), file=out)
        msg = method(windows, 'void CGUIWindowManager::OnApplicationMessage(')
        start = msg.index('  case TMSG_GUI_ACTION:')
        end = msg.index('  case TMSG_GUI_MESSAGE:', start)
        print('void CGUIWindowManager::DispatchAction(ThreadMessage* pMsg)\n{\n'
              '  switch (pMsg->dwMessage)\n  {', file=out)
        print(msg[start:end] + '  }\n}', file=out)
        start = messages.index('    case TMSG_LOADPROFILE:')
        end = messages.index('    case TMSG_EVENT:', start)
        print("void deliverProfile(int id)\n{\n"
              "  ThreadMessage msg{TMSG_LOADPROFILE, id, nullptr};\n"
              "  ThreadMessage* pMsg = &msg;\n"
              "  switch (pMsg->dwMessage)\n  {\n" + messages[start:end] + "  }\n}", file=out)
        print('#undef g_application', file=out)


if __name__ == '__main__':
    generate(*map(Path, sys.argv[1:]))
    profile(*map(Path, sys.argv[1:]))
