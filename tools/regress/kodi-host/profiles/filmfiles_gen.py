#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Exercise the player and window system's actual film choices with in-memory files."""
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc'
src = Path(__file__).with_name('filmfiles_test.cpp').read_text(encoding='utf-8')


def extract(text, start, stop):
    assert text.count(start) == 1 and text.count(stop) == 1, (start, stop)
    return text[text.index(start):text.index(stop)].rstrip()


def insert(label, text):
    global src
    marker = '// ' + label
    assert src.count(marker) == 1
    src = src.replace(marker, text)


sp = (root / 'filesystem/SpecialProtocol.cpp').read_text(encoding='utf-8')
pk = (root / 'settings/HadesProfilesKodi.cpp').read_text(encoding='utf-8')
kh = (root / 'settings/HadesProfilesKodi.h').read_text(encoding='utf-8')
ws = (root / 'windowing/gbm/WinSystemGbmGLESContext.cpp').read_text(encoding='utf-8')
directory = extract(sp, 'std::atomic<std::shared_ptr<const std::string>> g_profileDirectory;',
                    'void CSpecialProtocol::SetXBMCPath(')
insert('PROFILE_DIRECTORY', 'namespace\n{\n' + directory)
store = (root / 'cores/VideoPlayer/FilmChoiceFile.h').read_text(encoding='utf-8')
insert('FILE_STORE', store[store.index('namespace KODI::FILMMEMORY'):].rstrip())
insert('PICTURE_STORE', extract(kh, 'void FileOpened(', 'void DecideFor(')
       + '\n' + extract(pk, 'std::mutex g_lock;', 'std::shared_ptr<CSettings> SettingsNow(')
       + '\n' + extract(pk, 'static void DecideProfile(', 'std::optional<PICTURE::Value> EffectiveValueOf('))
output = extract(ws, 'std::mutex g_dvMemoryLock;', '// Hades: the demuxer found HDR10+ metadata')
output += '\n' + extract(ws, 'void DVBRIDGE::FileOpened(', 'DVBRIDGE::ChoiceSource DVBRIDGE::ChoiceSourceNow(')
insert('OUTPUT_STORE', output.replace('void DVBRIDGE::', 'void '))
insert('OPEN_STORES', 'const auto directory = CSpecialProtocol::ProfileDirectory();\n'
       '  D::FileOpened(key, directory);\n  P::FileOpened(key, directory, parent);')
if len(sys.argv) == 4:
    assert sys.argv[3] in ('preview', 'frame', 'owner', 'consent')
    assert src.count('int main()') == 1
    src = src.replace('int main()', 'int FileChecks()')
    src += Path(__file__).with_name('preview_test.cpp').read_text(encoding='utf-8')
    insert('SETTING_CHANGED', extract(pk, 'void CProfilesSettings::OnSettingChanged(',
                                      'void CProfilesSettings::OnSettingAction('))
    assert ws.count('  m_dvPublishTime = now;') == 1
    clock = ws[ws.index('  m_dvPublishTime = now;'):].partition('  auto* gui =')[0]
    assert '  m_dvPublishTime = now;' in clock
    insert('OUTPUT_CLOCK', clock.rstrip())
    for name, head in (('NEW_MOVIE', 'void DVBRIDGE::NewVideo()'),
                       ('OUTPUT_CHOICE', 'void DVBRIDGE::SetOutputChoice(OutputChoice choice)'),
                       ('END_OUTPUT', 'bool CWinSystemGbmGLESContext::EndDVBridge(')):
        assert ws.count(head) == 1
        cue = ws.partition(head)[2].partition('{')[2].partition('  //')[0]
        insert(name, cue.rstrip())

    if sys.argv[3] in ('frame', 'owner', 'consent'):
        assert src.count('int main()') == 1
        src = src.replace('int main()', 'int PreviewChecks()')
        src += Path(__file__).with_name('frame_test.cpp').read_text(encoding='utf-8')

        def section(method, start, end):
            key = 'CWinSystemGbmGLESContext::' + method + '('
            # A comment can mention a method. Select the complete definition.
            block = ws[ws.index('void ' + key) if 'void ' + key in ws else ws.index('bool ' + key):]
            body = block.partition('\n}\n')[0]
            assert body.count(start) == 1, (method, start)
            rest = body.split(start, 1)[1]
            if end is not None:
                assert end in rest, (method, end)
                rest = rest.split(end, 1)[0]
            return rest.strip()

        insert('PROFILE_LOAD', section('DVEngineRead', '\n{',
                                       '// The expert settings of native output'))
        insert('PROFILE_RELOAD', section('DVProfileReread', 'CDVEngineSettings::Read read;',
                                         'DVProfileEngineRead(SettingsNow(), read);'))
        insert('PROFILE_HANDOVER', section('SetVideoOutput', 'm_dvHandOver = false;',
                                           '// (the GUI is composed into the picture again'))
        insert('PROFILE_PREPARE', section('RenderDVBridge', 'm_dvPrepared = frame;', '\n  }'))
        insert('PROFILE_COMMIT', section('PresentRender', 'm_dvShown = presented ? m_dvPrepared : DVPicture{};',
                                         '// ... and whether what the screen shows'))
        insert('PROFILE_FLIP', section('DVAheadFlipped', '\n{', '// Hades: that frame'))
        insert('PROFILE_TIMEOUT', section('DVPresentStalled', 'if (verdict == CDVPresentStall::Verdict::NONE)\n    return false;',
                                          'if (verdict == CDVPresentStall::Verdict::STALLED)'))
        insert('PROFILE_WAIT', section('WaitDVBridgeFlip', '  if (!m_dvAheadPending)\n    return;', None))
        insert('PROFILE_OBSERVE', section('PublishPlayerInfo', 'modeHz, decision.get());', '\n#endif'))
        if sys.argv[3] in ('owner', 'consent'):
            assert src.count('int main()') == 1
            src = src.replace('int main()', 'int FrameChecks()')
            owner = Path(__file__).with_name('owner_test.cpp').read_text(encoding='utf-8')
            if sys.argv[3] == 'owner':
                src += owner
            else:
                # Share the simulated living room, not the owner's direct unit-test entry.
                src += extract(owner, '// An in-process viewer', 'void Permission()') + '\n}\n'
                src += Path(__file__).with_name('consent_test.cpp').read_text(encoding='utf-8')
                key = (root / 'settings/HadesProfileKey.h').read_text(encoding='utf-8')
                assert key.count('steady_clock::now()') == 1
                insert('PROFILE_KEY', key.split('#pragma once', 1)[1]
                       .replace('steady_clock::now()', 'InputTime()'))
                handler = (root / 'platform/linux/input/LibInputHandler.cpp').read_text(encoding='utf-8')
                event = handler.split('void CLibInputHandler::ProcessEvent(', 1)[1].split('\n}', 1)[0]
                insert('KEY_INPUT', extract(event, 'libinput_event_type type =', '  switch (type)'))
                h = (root / 'dialogs/GUIDialogYesNo.h').read_text(encoding='utf-8')
                c = (root / 'dialogs/GUIDialogYesNo.cpp').read_text(encoding='utf-8')
                # Exercise the ordinary add-on entry, both questions and their actual
                # modal loops. Keep graphics, time and the delivery of UI messages local.
                def method(text, name):
                    start = text.index(name)
                    return text[start:text.index('\n}', start) + 2]

                manager = (root / 'guilib/GUIWindowManager.cpp').read_text(encoding='utf-8')
                header = (root / 'guilib/GUIWindowManager.h').read_text(encoding='utf-8')
                dialog = (root / 'guilib/GUIDialog.cpp').read_text(encoding='utf-8')
                box = (root / 'dialogs/GUIDialogBoxBase.cpp').read_text(encoding='utf-8')
                win = (root / 'guilib/GUIWindow.cpp').read_text(encoding='utf-8')
                addon = (root / 'interfaces/legacy/Dialog.cpp').read_text(encoding='utf-8')
                api = addon.split('int Dialog::yesNoCustomInternal(', 1)[1].split('\n    }', 1)[0]
                assert 'WINDOW_DIALOG_YES_NO' in api and 'return pDialog->ShowAndGetInput(' in api
                insert('ADDON_CALL', api[api.index('CGUIDialogYesNo* pDialog'):].replace(
                    'throw WindowException("Error: Window is null");', 'return -1;'))
                insert('PRIVATE_API', h.split('\nprivate:\n', 1)[1].split('\n};', 1)[0])
                insert('PICTURE_API', extract(h, '  //! Called locally on the TV thread', '  void Render() override;')
                       + '\n  void Render();')
                insert('PICTURE_DIALOG', extract(c, 'struct CGUIDialogYesNo::PictureQuestion',
                                                 'bool CGUIDialogYesNo::OnMessage('))
                insert('PICTURE_CLICK', method(c, 'bool CGUIDialogYesNo::OnMessage(') + '\n'
                       + method(c, 'bool CGUIDialogYesNo::OnBack(') + '\n'
                       + method(c, 'void CGUIDialogYesNo::OnInitWindow('))
                insert('PICTURE_RESET', extract(c, 'void CGUIDialogYesNo::Reset()',
                                                '    const KODI::MESSAGING::HELPERS::DialogYesNoMessage& options)')
                       .rsplit('CGUIDialogYesNo::DialogResult CGUIDialogYesNo::ShowAndGetInput(', 1)[0])
                insert('ADD_DIALOGS', '\n'.join(line for line in manager.splitlines()
                                                if 'Add(new CGUIDialogYesNo' in line))
                insert('DESTROY_DIALOGS', '\n'.join(line for line in manager.splitlines()
                                                    if 'DestroyWindow(WINDOW_DIALOG_YES_NO)' in line
                                                    or 'DestroyWindow(WINDOW_DIALOG_HADES_PROFILE_CONFIRM)' in line))
                insert('SNAPSHOT', extract(method(box, 'void CGUIDialogBoxBase::OnDeinitWindow('),
                                           '  {\n    std::unique_lock lock', '  CGUIDialog::OnDeinitWindow('))
                insert('UNREGISTER', extract(method(dialog, 'void CGUIDialog::OnDeinitWindow('),
                                             '  if (m_active)', '  CGUIWindow::OnDeinitWindow('))
                close = method(win, 'void CGUIWindow::Close_Internal(')
                insert('CLOSE_ANIMATION', extract(close, '  if (!m_active)', '  forceClose |=')
                       + '\n' + close[close.index('  if (!forceClose'):close.index('      if (enableSound')]
                       + close[close.index('      QueueAnimation'):].rsplit('\n}', 1)[0]
                       .replace('0, 0, nextWindowID', '0, 0, 0'))
                insert('WINDOW_LIFETIME', '\n'.join([
                    '#define WINDOW_ID_MASK' + header.split('#define WINDOW_ID_MASK', 1)[1].splitlines()[0],
                    method(box, 'unsigned int CGUIDialogBoxBase::GetClosed('),
                    method(dialog, 'void CGUIDialog::Open_Internal(').replace('CGUIDialog::', 'CGUIDialogBoxBase::'),
                    method(manager, 'void CGUIWindowManager::RegisterDialog('),
                    method(manager, 'void CGUIWindowManager::RemoveDialog('),
                    method(manager, 'int CGUIWindowManager::GetTopmostDialog(bool modal,'),
                    method(manager, 'bool CGUIWindowManager::IsWindowActive(int id,'),
                    method(manager, 'void CGUIWindowManager::DeInitialize(').split('  UnloadNotOnDemandWindows();')[0] + '}']))
            insert('OWNER_INTERRUPT', section('PublishDVInfo', '      published = value;\n    }\n  }',
                                              '// Details use the source and output just published.'))
            opening = section('PublishPlayerInfo',
                              '// when the last reader has left or while the video is changing.\n',
                              '  if (detailsEpoch != m_detailsHomeEpoch)')
            insert('OWNER_PUBLISH', opening)
            insert('OWNER_RECEIVE', section('PublishPlayerInfo',
                                            'const bool settled = m_playSummary.GetState() == KODI::UTILS::PLAYBACK_SUMMARY::State::READY;',
                                            '\n  }'))
Path(sys.argv[2]).write_text(src, encoding='utf-8')
