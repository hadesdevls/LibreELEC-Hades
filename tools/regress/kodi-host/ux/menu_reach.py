#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""menu_reach.py <kodi>: the arrows of the remote control get to every button of the skin, and out of it again.

The skin is put together as its package does (text_lengths.py, with REGRESS_LE_BUILD).

Kodi joins the children of a list by their numbers when it loads the window (CGUIControlGroupList::AddControl()), and an arrow
follows the numbers (CGUIWindow::OnMove()). A child without one ends the way, and a button inside a group of the list is given
none, so that it keeps the focus. With a mouse neither is seen. This wires the controls of each window as Kodi does, and walks
from where the focus can be put (the control the window opens with, the views, what an action gives it to). What a condition
can hide counts both as shown and as hidden, but for what the conditions of two controls say of each other: what is not
reached here is not reached in any state of the window."""
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import importlib.util
import os
import re
import shutil
import sys
import tempfile

BUTTONS = {'button', 'togglebutton', 'radiobutton', 'colorbutton', 'spincontrol', 'spincontrolex', 'slider', 'sliderex', 'edit',
           'list', 'fixedlist', 'wraplist', 'panel', 'epggrid', 'gamecontrollerlist'}
WAYS = ('onup', 'ondown', 'onleft', 'onright')
FOCUS = re.compile(r'(?:Control\.)?SetFocus\((\d+)', re.I)

# What the arrows are not for: (windows, numbers, why). One that is not needed any more is said too.
OTHERWISE = [(re.compile(windows), set(numbers.split()), why) for windows, numbers, why in (
    (r'.*', '22002', 'the button over the ground of a dialog, for a click that is not on it'),
    (r'.*', '799', 'the way back of the top of the window, for the pointer: the remote control has a key for it'),
    (r'(?!SkinSettings).*', '6130 6131', 'the edge of the screen that opens the side menu for the pointer'),
    (r'.*', '6160', 'the wheel at the foot, for the pointer: it opens the side menu'),
    (r'My.*|AddonBrowser.*', '5000 42000 43000', 'what a collection, an artist or an album holds, beside the list: only shown'),
    (r'Dialog(Select|Keyboard|GameControllers).*|FileBrowser.*', '4 7 10 312 451 10811 10813 108321 1083903 1083904 1083905 1083907',
     'given the focus by Kodi: DialogGameDefines.h, GUIDialogKeyboardGeneric.cpp, GUIControllerDefines.h, GUIDialogFileBrowser.cpp'),
    (r'Home.*', '819', 'all of the card of what plays, for the pointer: it gives the focus to the keys of the card'),
    (r'DialogSlider.*', '13 14', 'less and more, for the pointer: they press the arrows'),
    (r'DialogPictureInfo.*', '5588 5589', 'the picture before and the one after, for the pointer: the arrows do it'),
    (r'DialogHadesEpisodes.*', '11', 'given the focus by GUIDialogHadesEpisodes.cpp when the episodes are there'),
    (r'DialogHades(Lyrics|Queue).*', '53', 'the whole screen, for a click'),
    (r'DialogHades(Lyrics|Queue).*', '71 72 73 74', 'the parts of the sheet, for the pointer: left and right go from one to the next'),
    (r'DialogHadesQueue.*', '50 51', 'given the focus by GUIDialogHadesQueue.cpp in the part that is seen'),
    (r'DialogVideoInfo.*', '5101 5102', 'the arrows at the foot of the page, for the pointer'),
    (r'DialogPlayerProcessInfo.*', r'\d+', 'walked state by state in playerinfo/focus_check.py'),
    (r'HadesPage.*', '28300 28301', 'what the page is of: never shown'),
    (r'HadesSearch.*', r'28[23]\d\d', 'GUIWindowHadesSearch.cpp moves between the rows that there are: home_find.py walks it'),
    (r'Home.*', '28112 28113 28115 28116 28117', 'HomeSources.cpp gives the focus to a row of the user: home_sources.py walks it'),
    (r'Home.*', '28210 28211', 'what is lit in the rows: never shown'),
    (r'EventLog.*|MyPVR.*|MyPlaylist.*', '9700 9701', 'the ways to fill a library, which those windows do not show'),
    (r'MyWeather.*', '30', 'alone in the window that has no weather yet'))]


def parts(condition):
    """What a condition asks for, all of it: "a + [b | c]" is a, and [b | c]"""
    depth, found, word = 0, [], ''
    for letter in condition:
        depth += (letter in '([') - (letter in ')]')
        if letter == '|' and not depth:
            return {' '.join(condition.split())}
        if letter == '+' and not depth:
            found.append(word)
            word = ''
        else:
            word += letter
    return {' '.join(part.split()) for part in found + [word] if part.strip() and part.strip() != 'true'}


def together(a, b):
    """Whether two controls can be on the screen at once, by what they ask for"""
    said = {}
    for part in a | b:
        if '!' + part in a | b:
            return False
        equal = re.fullmatch(r'String\.IsEqual\((.*),([^,()]*)\)', part)
        if equal and said.setdefault(equal[1], equal[2].strip()) != equal[2].strip():
            return False
    return True


class Control:
    def __init__(self, node, parent, window):
        self.node, self.parent, self.kind = node, parent, node.get('type')
        self.id = node.get('id') if (node.get('id') or '0') != '0' else None
        own = {part for tag in ('visible', 'enable') for each in node.findall(tag) for part in parts(each.text or '')}
        self.hides, self.needs = bool(own), own | (parent.needs if parent is not None else set())
        self.ways = {way: [''.join(a.itertext()).strip() for a in node.findall(way)] for way in WAYS}
        self.children = []
        if parent is not None:
            parent.add(self)
        window.all.append(self)
        if self.group():
            for child in node.findall('control'):
                Control(child, self, window)

    def away(self):
        left = (self.node.findtext('left') or '').strip()
        return left in ('-3000', '-10000') or bool(self.parent and self.parent.away())

    def group(self):
        return self.kind in ('group', 'grouplist')

    def add(self, child):
        if self.kind == 'grouplist':
            across = (self.node.findtext('orientation') or '').strip() == 'horizontal'
            back, on = ('onleft', 'onright') if across else ('onup', 'ondown')
            before, after = self.ways[back], self.ways[on]
            if self.children:
                first, last = self.children[0], self.children[-1]
                last.ways[on] = [child.id or '0']
                if not before or before == [self.id]:
                    first.ways[back] = [child.id or '0']
                if not after or after == [self.id]:
                    after = [first.id or '0']
                before = [last.id or '0']
            child.ways[back], child.ways[on] = before, after
            for way in WAYS:
                if way not in (back, on) and not child.ways[way]:
                    child.ways[way] = self.ways[way]
        self.children.append(child)

    def first(self):
        """What can take the focus when it is given to this: (the buttons, whether none of them may be there)"""
        if not self.group():
            return ([self] if self.kind in BUTTONS else []), self.hides or self.kind not in BUTTONS
        found, none = [], True
        for child in self.children:
            some, may = child.first()
            # (one that is only there with another before it is not the first)
            found += [c for c in some if not any(c.parent is not b and b.needs <= c.needs for b in found)]
            if not may:
                none = False
                break
        start = self.node.findtext('defaultcontrol')
        found += [c for c in self.under() if start and c.id == start.strip() and c not in found]
        return found, none or self.hides

    def under(self):
        for child in self.children:
            yield child
            yield from child.under()


class Window:
    def __init__(self, root):
        self.all, self.numbers = [], defaultdict(list)
        for node in root.find('controls').findall('control'):
            Control(node, None, self)
        for control in self.all:
            self.numbers[control.id].append(control)
        said = ' '.join(e.text or '' for e in root.iter() if e.tag != 'visible')
        views = [v for text in root.findall('views') for v in (text.text or '').split(',')]
        self.opens = {v.strip() for v in views + [root.findtext('defaultcontrol') or '']}
        self.starts = self.opens | set(FOCUS.findall(said))

    def given(self, number):
        """The controls that can have the focus where it is given to this number"""
        found, none = [], True
        for control in self.numbers.get(number, []):
            some, may = control.first()
            found += some
            none &= may
        return found, none

    def move(self, control, way):
        found, todo, seen = [], [(n, ()) for n in control.ways[way]], set()
        while todo:
            number, passed = todo.pop()
            for given in FOCUS.findall(number):
                found += self.given(given)[0]
            if not number.isdigit() or number == '0' or number in seen:
                continue
            seen.add(number)
            some, none = self.given(number)
            # (both there at once, and what is between them not there)
            found += [c for c in some if together(c.needs, control.needs)
                      and not any(p.needs <= c.needs | control.needs for p in passed)]
            if none:
                passed += tuple(c for c in self.numbers.get(number, []) if c.kind in BUTTONS)
                todo += [(n, passed) for c in self.numbers.get(number, []) for n in c.ways[way]]
        return found

    def steps(self):
        """Where each button leads"""
        return {c: {to for way in WAYS for to in self.move(c, way)} for c in self.all if c.kind in BUTTONS}


def walk(steps, start):
    reached, todo = set(), list(start)
    while todo:
        control = todo.pop()
        if control not in reached:
            reached.add(control)
            todo += steps[control]
    return reached


def cut(window):
    """The buttons of a list from which the arrow does not go on to the next one, or back to the one before"""
    for group in window.all:
        if group.kind != 'grouplist':
            continue
        across = (group.node.findtext('orientation') or '').strip() == 'horizontal'
        buttons = [[c for c in [child, *child.under()] if c.kind in BUTTONS] for child in group.children]
        buttons = [some for some in buttons if some]
        for ways, order in (('onleft', 'onright') if across else ('onup', 'ondown'), -1), (
                ('onright', 'onleft') if across else ('ondown', 'onup'), 1):
            row = buttons[::order]
            for n, (control, *more) in enumerate(row[:-1]):
                # (several of them go their own way)
                if not more and not window.move(control, ways[0]) and 'noop' not in control.ways[ways[0]] and any(
                        together(control.needs, c.needs) for after in row[n + 1:] for c in after):
                    yield control, 'stops: ' + ways[0]


def faults(root):
    if root.find('controls') is None:
        return
    window = Window(root)
    steps = window.steps()
    back = defaultdict(set)
    for control, leads in steps.items():
        for to in leads:
            back[to].add(control)
    start = {c for number in window.starts for c in window.given(number)[0]}
    reached, leaves = walk(steps, start), walk(
        back, {c for number in window.opens for c in window.given(number)[0]})
    for control in steps:
        # (for the pointer, or for the program: without a number, or out of the picture: HiddenObject)
        if not control.id or control.away():
            continue
        if start and control not in reached:
            yield control, 'is not reached'
        elif leaves and control not in leaves:
            yield control, 'has no way out'
    yield from ((c, what) for c, what in cut(window) if c.id and not c.away())


# What must be noticed: (file, text, replacement, what is said of it)
CHANGES = (
    ('Includes_MediaMenu.xml', '<control type="group" id="141000">\n\t\t\t<width>512</width>\n\t\t\t<height>58</height>',
     '<control type="group">\n\t\t\t<width>512</width>\n\t\t\t<height>58</height>', 'MyVideoNav.xml: button 624 stops: ondown'),
    ('MyPrograms.xml', '\t\t\t\t\t<include>MediaMenuNowPlaying</include>\n\t\t\t\t</control>',
     '\t\t\t\t</control>\n\t\t\t\t<include>MediaMenuNowPlaying</include>', 'MyPrograms.xml: radiobutton 14102 is not reached'),
    ('Includes_HadesLook.xml', '<control type="label" id="$PARAM[id]">', '<control type="label">',
     'SkinSettings.xml: list 812 is not reached'),
    ('DialogPVRInfo.xml', '<control type="group" id="5001">', '<control type="group">', 'DialogPVRInfo.xml: button 5 stops: onright'),
    ('HadesPage.xml', '<control type="group" id="28377">', '<control type="group">', 'HadesPage.xml: button 28313 stops: ondown'),
    ('DialogPVRGroupManager.xml', '<onup>9010</onup>\n\t\t\t\t\t<ondown>9010</ondown>', '<onup>29</onup>\n\t\t\t\t\t<ondown>29</ondown>',
     'DialogPVRGroupManager.xml: button 26 is not reached'),
    ('DialogPVRGroupManager.xml', '<control type="grouplist" id="9010">', '<control type="group" id="9010">',
     'DialogPVRGroupManager.xml: button 27 is not reached'),
    ('MyWeather.xml', '<param name="id" value="30" />', '<param name="id" value="33" />', 'not needed: alone in the window that has no weather yet'),
)


def look(skin):
    """What is wrong in the skin, and the exceptions that nothing needs"""
    found, used = [], set()
    for name, root in skin.files.items():
        if root.tag != 'window':
            continue
        root[:] = skin.resolved(root)
        for c, what in faults(root):
            known = {n for n, (windows, numbers, _) in enumerate(OTHERWISE)
                     if windows.fullmatch(name) and any(re.fullmatch(number, c.id) for number in numbers)}
            used |= known
            if not known:
                found.append('%s: %s %s %s' % (name, c.kind, c.id, what))
    return found + ['not needed: ' + why for n, (_, _, why) in enumerate(OTHERWISE) if n not in used]


def texts():
    spec = importlib.util.spec_from_file_location('text_lengths', Path(__file__).with_name('text_lengths.py'))
    reader = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(reader)
    return reader


def changed(folder, copy, change):
    """What is not noticed of a change of the skin"""
    name, text, instead, said = change
    shutil.copytree(folder / 'xml', copy / 'xml')
    before = (copy / 'xml' / name).read_text(encoding='utf-8')
    if before.count(text) != 1:
        return '%s has %d times: %s' % (name, before.count(text), text)
    (copy / 'xml' / name).write_text(before.replace(text, instead), encoding='utf-8')
    found = look(texts().Skin(copy))
    return None if said in found else 'not noticed: %s (%s)' % (said, found[:3])


def main(kodi):
    reader = texts()
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work) / 'skin.hades'
        reader.put_together(folder, kodi)
        found = look(reader.Skin(folder))
        with ProcessPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
            copies = [Path(work) / str(n) / 'skin.hades' for n in range(len(CHANGES))]
            missed = [m for m in pool.map(changed, [folder] * len(CHANGES), copies, CHANGES) if m]
    for line in found + missed:
        print('  ' + line)
    print('Buttons that the arrows do not reach or leave: %d' % len(found))
    print('Changes noticed: %d/%d' % (len(CHANGES) - len(missed), len(CHANGES)))
    return bool(found or missed)


if __name__ == '__main__':
    sys.exit(main(Path(sys.argv[1]).resolve()))
