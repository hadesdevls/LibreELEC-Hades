# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The timing cases run in held_sound_test.cpp. Check the GUI wiring separately.
from pathlib import Path
import re
import sys

tree = Path(sys.argv[1]) / 'xbmc'
fails = []


def need(test, reason):
    if not test:
        fails.append(reason)
        print('FAIL: ' + reason)


def body(text, marker):
    start = text.find(marker)
    need(start >= 0, marker + ' is missing')
    return text[start:text.find('\n}\n', start)] if start >= 0 else ''


def ordered(text, *items):
    offset = 0
    for token in items:
        pos = text.find(token, offset)
        if pos < 0:
            return False
        offset = pos + len(token)
    return True


src = (tree / 'input/InputManager.cpp').read_text()
focus = body(src, 'CGUIControl* FocusedControl(')
need(ordered(focus, 'GetActiveWindowOrDialog()', 'GetWindow(id)', 'GetFocusedControl()'),
     'current window and focused control')
state = body(src, 'KODI::INPUT::GuiFocusState GuiFocus(')
need(ordered(state, 'FocusedControl(gui, state.window)', 'state.control = control;',
             'state.controlId = control->GetID();'), 'control identity')
need(re.search(r'list = dynamic_cast<CGUIBaseContainer\*>\(control\);\s*if \(list\)\s*'
               r'state.item = list->GetSelectedItem\(\);', state), 'list selection')
need('state.text = control->GetDescription();' in state, 'non-list control description')
execute = body(src, 'bool CInputManager::ExecuteInputAction(')
held, split, first = execute.partition('\n  else\n')
need(split and 'if (action.GetHoldTime())' in held, 'held branch')
lock = 'std::unique_lock<CCriticalSection> lock(winSystem->GetGfxContext());'
need(ordered(held, lock, 'before = GuiFocus(*gui, list);', 'origin = list->SoundPosition();',
             '\n    }', 'bResult = g_application.OnAction(action);', lock,
             'const auto after = GuiFocus(*gui, list);'), 'both observations under separate graphics locks')
need('play = KODI::INPUT::HeldActionPlaysSound(bResult, before, after);' in held,
     'only a handled change can click')
need(not re.search(r'play\s*=\s*bResult\s*;|if\s*\(bResult && gui\)\s*gui->GetAudioManager', held),
     'no unconditional click on handled repeats')
need(ordered(held, 'if (play && list && before.window == after.window && before.control == after.control',
             'before.controlId == after.controlId && before.item != after.item', 'list->HeldSound().Arm(',
             'play = false;', 'if (play)\n      gui->GetAudioManager().PlayActionSound(action);')
     and held.count('PlayActionSound(') == 1, 'changed selection defers its one click')
need(ordered(first, 'm_pendingListSound.store(0', 'PlayActionSound(action)',
             'bResult = g_application.OnAction(action);'), 'first press still clicks before the action')
present = body(src, 'void CInputManager::OnGuiPresented()')
need(ordered(present, 'if (!m_pendingListSound.load(', lock, 'FocusedControl(*gui, window)',
             'list->IsVisible() && list->HasFocus()', 'HeldSound().Presented(', '\n  }',
             'if (action)', 'PlayActionSound(CAction(action))'), 'sound after draw and outside the graphics lock')
for name in ('GUIBaseContainer', 'GUIPanelContainer'):
    source = (tree / ('guilib/' + name + '.cpp')).read_text()
    render = body(source, 'void C' + name + '::Render()')
    need(ordered(render, 'SetClipRegion(', 'RenderItem(', 'enderItems.empty())' if name == 'GUIBaseContainer' else
                 'renderitems.empty())', 'DrawHeldSound();', 'RestoreClipRegion()'), name + ' samples a drawn row')
    if name == 'GUIPanelContainer':
        need(ordered(render, 'm_heldSound.Pending() && !renderitems.empty()', 'DrawHeldSound();',
                     'focusedItem ? focusedItem->GetFocusedLayout() : nullptr;',
                     'bool rendered = layout != nullptr;',
                     'if (layout && !layout->GetRenderRegion().IsEmpty())',
                     'rendered = layout->GetRenderRegion().Intersects(gfx.GenerateAABB(gfx.GetClipRegion()));',
                     'm_heldSound.PanelFocus(rendered, begin,',
                     'begin + m_focusedLayout->Size(m_orientation)', 'vertical ? m_height : m_width',
                     'if (!m_scroller.IsScrolling())',
                     'm_heldSound.LimitFocusWait(CTimeUtils::GetFrameTime(), m_scroller.GetDuration());',
                     'RestoreClipRegion()'), 'only one focused tile inside the panel')
    if name == 'GUIBaseContainer':
        need(ordered(render, 'DrawHeldSound();',
                     'ControlType == GUICONTAINER_LIST && m_heldSound.MovesCursorAndOffset()',
                     'm_heldSound.PanelFocus(focusedItem && focusedItem->GetFocusedLayout(), begin,',
                     'begin + m_focusedLayout->Size(m_orientation)', 'vertical ? m_height : m_width',
                     'if (!m_scroller.IsScrolling())',
                     'm_heldSound.LimitFocusWait(CTimeUtils::GetFrameTime(), m_scroller.GetDuration());',
                     'RestoreClipRegion()'), 'combined cursor and offset changes in a normal list')
        # the row there will be when the click is heard, behind what the audio engine has queued
        need(ordered(body(source, 'void CGUIBaseContainer::DrawHeldSound()'), 'if (!m_heldSound.Pending())',
                     'ae->GetSoundDelay()', 'm_heldSound.Draw(SoundPosition(),', 'm_scroller.GetValueAhead(',
                     'heard * 1000.0', 'm_layout->Size(m_orientation)'), 'the row at the time the click is heard')
        for method in ('Reset', 'SetFocus'):
            need('m_heldSound.Cancel();' in body(source, 'void C' + name + '::' + method + '('),
                 'cancel on ' + method)
render = body((tree / 'application/Application.cpp').read_text(), 'void CApplication::Render()')
need(ordered(render, 'ForEachView(', 'GetGfxContext().Flip(', 'if (guiWillRender && hasRendered)',
             'GetInputManager().OnGuiPresented();') and render.count('OnGuiPresented()') == 1,
     'one decision per rendered GUI frame after presentation')
need(ordered(body((tree / 'guilib/GUIAudioManager.cpp').read_text(), 'void CGUIAudioManager::PlayActionSound('),
             'if (it->second && m_pace.Plays(it->second.get(), std::chrono::steady_clock::now()))', 'it->second->Play();'),
     'the sound of an action no faster than the output plays it')
print('HELD-SOUND-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
