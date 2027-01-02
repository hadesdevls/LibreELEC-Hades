#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""label_fit.py <Kodi source>: the large letters where they fit, a smaller font or two lines for a text that is too long.

guilib/GUILabel.* and what a button does with its texts, of the source, with fonts of the test, which labels may, of
CGUIControlFactory, how far the name of a row goes on, CGUILabelControl::Reach(), the button that is as wide as its
picture and its texts, of CGUIRadioButtonControl, and the value of a setting that gets longer, of CGUISpinControlEx. Each of the changes listed
below must make the same checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile

LABEL, HEAD, BUTTON = 'guilib/GUILabel.cpp', 'guilib/GUILabel.h', 'guilib/GUIButtonControl.cpp'
FACTORY, CONTROL, BOX = 'guilib/GUIControlFactory.cpp', 'guilib/GUILabelControl.cpp', 'guilib/GUITextBox.cpp'
RADIO = 'guilib/GUIRadioButtonControl.cpp'
SPIN, SPIN_EX = 'guilib/GUISpinControl.cpp', 'guilib/GUISpinControlEx.cpp'
CHANGES = (
    (LABEL, 'm_label.fits && m_label.font && ', 'm_label.font && '),
    (LABEL, ' && m_overflowType == OVER_FLOW_TRUNCATE\n', '\n'),
    (LABEL, 'if (std::exchange(m_fitted, false))', 'if (false)'),
    (LABEL, 'if (smaller && room > 0 && !fits())', 'if (smaller && room > 0)'),
    (LABEL, '    m_fitted = fits();\n    // Without', '    m_fitted = false;\n    // Without'),
    (LABEL, 'if (!m_fitted && two <= height &&', 'if (!m_fitted &&'),
    (LABEL, '(m_label.align & XBFONT_CENTER_Y || height < two * 1.5f)', 'true'),
    (LABEL, '(m_label.align & XBFONT_CENTER_Y || height < two * 1.5f)', '(height < two * 1.5f)'),
    (LABEL, 'm_fitted = fits() && m_textLayout.GetTextHeight() <= two + 0.5f;', 'm_fitted = true;'),
    (LABEL, 'true, room, two * 2)', 'true, room, two)'),
    (LABEL, '    if (!m_fitted)\n      m_textLayout.LayOutAgain(m_label.font, false, m_maxRect.Width(), height);', ''),
    (LABEL, 'const float room = m_room > 0 ? m_room : GetMaxWidth();', 'const float room = GetMaxWidth();'),
    (LABEL, 'const float room = m_room > 0 ? m_room : GetMaxWidth();', 'const float room = m_room > 0 ? m_room : m_maxRect.Width();'),
    (LABEL, '  if (std::abs(std::exchange(m_room, room) - room) < 0.5f)\n    return false;\n', '  m_room = room;\n'),
    (LABEL, '  if (changed && m_fitted)\n    Unfit();\n', ''),
    (LABEL, '  if (m_fitted)\n    Unfit();\n  m_label.font = font;', '  m_label.font = font;'),
    (LABEL, '  if (m_fitted)\n    Unfit();\n  m_textLayout.UpdateStyled', '  m_textLayout.UpdateStyled'),
    (LABEL, 'if (std::abs(oldRect.Height() - h) > 0.5f ||\n      (m_room <= 0 && std::abs(oldRect.Width() - w) > 0.5f))', 'if (std::abs(oldRect.Height() - h) > 0.5f)'),
    (LABEL, 'if (std::abs(oldRect.Height() - h) > 0.5f ||\n      (m_room <= 0 && std::abs(oldRect.Width() - w) > 0.5f))', 'if (m_room <= 0 && std::abs(oldRect.Width() - w) > 0.5f)'),
    (LABEL, 'if (std::abs(oldRect.Height() - h) > 0.5f ||\n      (m_room <= 0 && std::abs(oldRect.Width() - w) > 0.5f))', 'if (true)'),
    (LABEL, 'std::max(m_label.font->GetTextHeight(1) - height, 0.0f) * 0.5f', '0'),
    (LABEL, 'std::max(m_label.font->GetTextHeight(1) - height, 0.0f) * 0.5f', '(m_label.font->GetTextHeight(1) - height) * 0.5f'),
    (LABEL, '    m_fitted(label.m_fitted)\n', '    m_fitted(false)\n'),
    (HEAD, 'return m_fitted || m_textLayout.IsLarge() ? m_naturalWidth : GetTextWidth();', 'return GetTextWidth();'),
    (HEAD, 'm_fitted || m_textLayout.IsLarge() ?', 'm_fitted ?'),
    (LABEL, ' && !m_textLayout.IsLarge())\n    return false;', ')\n    return false;'),
    (LABEL, '  m_textLayout.UseLargeFont(false, m_maxRect.Width());\n  m_naturalWidth', '  m_naturalWidth'),
    (LABEL, '(!fits() || m_textLayout.GetTextHeight() > most)', 'm_textLayout.GetTextHeight() > most'),
    (LABEL, '(!fits() || m_textLayout.GetTextHeight() > most)', '!fits()'),
    (LABEL, 'm_textLayout.GetTextHeight() * 1.2f', '0.0f'),
    (LABEL, '  if (m_textLayout.GetTextWidth() != widthBefore)\n    m_scrollInfo', '  m_scrollInfo'),
    (LABEL, '  large = large && CHadesLook::LargeText();', '  large = CHadesLook::LargeText();'),
    (BUTTON, '  if (width <= 0)\n    width = std::numeric_limits<float>::max();\n', ''),
    (BUTTON, 'width - 2 * m_label.GetLabelInfo().offsetX', 'width'),
    (BUTTON, 'inside - m_label2.GetNaturalWidth() - SPACE', '0.0f'),
    (BUTTON, 'inside - m_label.GetNaturalWidth() - SPACE', '0.0f'),
    (BUTTON, 'inside - m_label2.GetNaturalWidth() - SPACE', 'inside'),
    (BUTTON, 'm_label2.GetNaturalWidth()', 'm_label2.GetTextWidth()'),
    (BUTTON, '  if (m_label.GetLabelInfo().width > 0)\n    first = std::min(first, m_label.GetLabelInfo().width);\n', ''),
    (FACTORY, 'labelInfo.fits = !insideContainer;', 'labelInfo.fits = true;'),
    (FACTORY, 'labelInfo.fits = !insideContainer;', 'labelInfo.fits = false;'),
    (FACTORY, '  XMLUtils::GetBoolean(pControlNode, "fits", labelInfo.fits);\n', ''),
    (CONTROL, '  if (m_label.GetTextWidth() <= m_width)\n    return 0;\n', ''),
    (CONTROL, 'around < 2', 'around < 1'),
    (CONTROL, 'around < 2', 'around < 3'),
    (CONTROL, 'if (!group || !group->IsGroup())', 'if (!group)'),
    (CONTROL, '!beside->IsVisible() || ', ''),
    (CONTROL, ' || beside->GetXPosition() <= left', ''),
    (CONTROL, 'beside->GetControlType() == GUICONTROL_LABEL', 'false'),
    (CONTROL, 'beside->GetControlType() == GUICONTROL_TEXTBOX', 'false'),
    (CONTROL, 'end = std::min(end, static_cast<const CGUILabelControl*>(beside)->GetTextStart());',
     'end = static_cast<const CGUILabelControl*>(beside)->GetTextStart();'),
    (CONTROL, 'end = std::min(end, static_cast<const CGUITextBox*>(beside)->GetTextStart());',
     'end = static_cast<const CGUITextBox*>(beside)->GetTextStart();'),
    (CONTROL, 'end - SPACE - left, m_label.GetTextWidth()', 'end - left, m_label.GetTextWidth()'),
    (CONTROL, 'end - SPACE - left, m_label.GetTextWidth()', 'end - SPACE, m_label.GetTextWidth()'),
    (CONTROL, 'std::min(end - SPACE - left, m_label.GetTextWidth())', 'end - SPACE - left'),
    (CONTROL, 'left += group->GetXPosition();', ''),
    (CONTROL, 'inside = group;', ''),
    (BOX, 'std::max(m_width - GetTextWidth(), 0.0f)', 'm_width - GetTextWidth()'),
    (BOX, '  if (m_label.align & XBFONT_RIGHT)\n    return m_posX + left;\n', ''),
    (BOX, 'm_label.align & XBFONT_CENTER_X ? m_posX + left * 0.5f : m_posX', 'm_posX'),
    (BUTTON, '    txtWidth += BeforeText() + AfterText();\n', ''),
    (BUTTON, 'offsetX + BetweenTexts();', 'offsetX + 10;'),
    (BUTTON, '  width -= BeforeText() + AfterText();\n', ''),
    (BUTTON, 'textX = m_posX + BeforeText();', 'textX = m_posX;'),
    (BUTTON, 'textWidth = renderTextWidth - BeforeText() - AfterText();', 'textWidth = renderTextWidth - BeforeText();'),
    (BUTTON, 'm_posY + m_label2Lower, ', 'm_posY, '),
    (BUTTON, '  m_label2.SetLabelFont(look.font);\n', ''),
    (BUTTON, '  m_label2.GetLabelInfo() = look;\n', ''),
    (BUTTON, 'line(*first) - line(*look.font)', 'line(*look.font) - line(*first)'),
    (BUTTON, 'font.GetTextBaseLine() - font.GetTextHeight(1) / 2', 'font.GetTextBaseLine()'),
    (RADIO, 'm_radioPosX + m_imgRadioOnFocus->GetWidth() + m_pillSpace', 'm_radioPosX + m_imgRadioOnFocus->GetWidth()'),
    (RADIO, 'm_radioPosX + m_imgRadioOnFocus->GetWidth() + m_pillSpace : 0', 'm_radioPosX + m_imgRadioOnFocus->GetWidth() + m_pillSpace : 1'),
    (RADIO, 'return m_pill ? m_radioPosX : 0;', 'return m_radioPosX;'),
    (RADIO, 'return m_pill ? m_radioPosX : 0;', 'return 0;'),
    (RADIO, 'return m_pill ? m_pillSpace : CGUIButtonControl::BetweenTexts();', 'return CGUIButtonControl::BetweenTexts();'),
    (RADIO, 'return m_pill ? m_pillSpace : CGUIButtonControl::BetweenTexts();', 'return m_pillSpace;'),
    (RADIO, '  SetMinWidth(minWidth);\n', ''),
    (RADIO, '  if (m_pill) // (both', '  if (false) // (both'),
    (RADIO, 'second.empty() ? strLabel : strLabel + " " + second', 'strLabel + " " + second'),
    (SPIN, '  changed |= m_label.SetRoom(GetTextRoom());\n', ''),
    (SPIN, 'return std::numeric_limits<float>::max();', 'return 450.0f;'),
    (SPIN_EX, '(m_buttonControl.GetWidth() - GetSpinWidth() * 2) * 0.5f -', '(m_buttonControl.GetWidth() - GetSpinWidth() * 2) -'),
    (SPIN_EX, '* 0.5f -\n         2 * m_label.GetLabelInfo().offsetX;', '* 0.5f;'),
)


def run(tree, change=None):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name in (LABEL, HEAD, BUTTON, FACTORY, CONTROL, BOX, RADIO, SPIN, SPIN_EX):
            text = (tree / 'xbmc' / name).read_text()
            if change and change[0] == name:
                if text.count(change[1]) != 1:
                    raise ValueError(f'{name}: expected once: {change[1]!r}')
                text = text.replace(change[1], change[2])
            if name == BUTTON:
                parts = [re.findall(rf'^[\w ]+ CGUIButtonControl::{one}\(.*?^}}$', text, re.S | re.M)
                         for one in ('ShareRoom', 'GetWidth', 'SetLabel2Look', 'ProcessText')]
                if any(len(one) != 1 for one in parts):
                    raise ValueError(f'{name}: not what this test builds')
                (work / 'button.inc').write_text(
                    re.search(r'^#define CLAMP.*\n', text, re.M).group() + '\n'.join(one[0] for one in parts))
                continue
            if name == RADIO:
                parts = [re.findall(rf'^[\w: ]+ CGUIRadioButtonControl::{one}\(.*?^}}$', text, re.S | re.M)
                         for one in ('SetPill', 'BeforeText', 'AfterText', 'BetweenTexts', 'GetDescription')]
                if any(len(one) != 1 for one in parts):
                    raise ValueError(f'{name}: not what this test builds')
                (work / 'radio.inc').write_text('\n'.join(one[0] for one in parts))
                continue
            if name in (SPIN, SPIN_EX):
                of = Path(name).stem
                parts = [re.findall(rf'^[\w ]+ C{of}::{one}\(.*?^}}$', text, re.S | re.M) for one in ('GetTextRoom', 'RenderText')]
                if any(len(one) != 1 for one in parts):
                    raise ValueError(f'{name}: not what this test builds')
                with open(work / 'spin.inc', 'a') as out:
                    out.write('\n'.join(one[0] for one in parts) + '\n')
                    if name == SPIN:
                        # (what it does with its text in Process(), which is otherwise about its arrows)
                        says, = re.findall(r'^(?:  changed \|= m_label\.SetRoom\(GetTextRoom\(\)\);\n)?  changed \|= m_label\.SetText\(text\);$', text, re.M)
                        out.write('bool CGUISpinControl::Say(const std::string& text)\n{\n  bool changed = false;\n' + says + '\n  return changed;\n}\n')
                continue
            if name == FACTORY:
                text, = re.findall(r'^  labelInfo\.fits = .*?\n(?:  XMLUtils::GetBoolean\(pControlNode, "fits", .*\n)?', text, re.M)
                (work / 'factory.inc').write_text(text)
                continue
            if name in (CONTROL, BOX):
                text, = re.findall(r'^float CGUI(?:LabelControl::Reach|TextBox::GetTextStart)\(\) const$.*?^}$', text, re.S | re.M)
                (work / ('reach.inc' if name == CONTROL else 'start.inc')).write_text(text)
                continue
            text = re.sub(r'^#include ".*"$', '', text, flags=re.M)
            (work / Path(name).name).write_text(re.sub(r'^(private|protected):', 'public:', text, flags=re.M))
        shutil.copy(Path(__file__).with_name('label_fit.cpp'), work)
        subprocess.run(['g++', '-std=c++20', '-O1', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I.', 'label_fit.cpp', '-o', 'fit'], check=True, cwd=work)
        return subprocess.run([work / 'fit'], capture_output=True, text=True, timeout=60)


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve()
    got = run(tree)
    print(got.stdout + got.stderr, end='')
    if got.returncode or '--quick' in sys.argv:
        sys.exit(got.returncode)
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        caught = list(pool.map(lambda change: run(tree, change).returncode != 0, CHANGES))
    for change, how in zip(CHANGES, caught):
        if not how:
            print('NOT SEEN:', change)
    print(f'Changes caught: {sum(caught)}/{len(CHANGES)}')
    sys.exit(0 if all(caught) else 1)
