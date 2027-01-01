#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""text_lengths.py <Kodi source> [--list] [--all]: the texts of the skin of Hades that do not fit in their place.

Each button, switch and label of a fixed width whose text is one of the catalogues, and each entry of a list that has its own,
as the menu of Home, in every language that there is, with the
letters of its font: as it is written, one size smaller, or in two lines, which is what a label of Hades does by itself
(guilib/GUILabel.cpp, Fit()). What does not fit then is cut, and moves only while it has the focus: --list says which, and
--all the smaller ones and those in two lines too.

The skin is put together as its package does, over the Estuary of the build folder (REGRESS_LE_BUILD). The texts are its own
and those that this build adds to Kodi (system/language-overlay). Kodi's own ones come with the language, that the user
installs, and are not in the source: their English is taken with LONGER of its width, which is what a translation of a short
text can take, and listed as "in other languages"."""
from collections import defaultdict
from functools import lru_cache
from pathlib import Path
import importlib.util
import os
import re
import shutil
import sys
import tempfile
import xml.etree.ElementTree as ET

from PIL import ImageFont

ALONE = re.compile(r'\$LOCALIZE\[(\d+)\]|(\d{3,5})')
MARKS = re.compile(r'\[/?(?:B|I|LIGHT|UPPERCASE|LOWERCASE|CAPITALIZE|COLOR[^\]]*|ALIGN[^\]]*)\]')
# written without spaces, where a line can end at any letter
LONGER = 1.4
# Words of one piece that no line of their place can hold, and only move with the focus: (file, text): languages
KNOWN = {('DialogPVRChannelManager.xml', 14070): 'hy_am', ('DialogSelect.xml', 24133): 'hy_am', ('Home.xml', 20389): 'hy_am',
         ('Home.xml', 24001): 'hy_am', ('Home.xml', 33029): 'hy_am',
         ('SettingsProfile.xml', 31029): 'bs_ba cy_gb', ('SettingsSystemInfo.xml', 174): 'uz_uz',
         ('VideoOSDBookmarks.xml', 20406): 'ast_es hy_am'}
# The panel of the video has numbers that change while they are read, and keeps one size: its texts are only listed.
LISTED = {'DialogPlayerProcessInfo.xml'}
NO_SPACES = re.compile(r'[\u0e00-\u0e7f\u3040-\u30ff\u3400-\u9fff]')


class Skin:
    """What the files of the skin say, with its includes as Kodi resolves them (addons/SkinIncludes)."""

    def __init__(self, folder):
        self.folder = folder
        self.files = {p.name: ET.parse(p).getroot() for p in sorted((folder / 'xml').glob('*.xml'))}
        self.includes, self.defaults, self.constants = {}, {}, {}
        for root in self.files.values():
            if root.tag != 'includes':
                continue
            for node in root:
                if node.tag == 'include' and node.get('name'):
                    self.includes[node.get('name')] = node
                elif node.tag == 'default':
                    self.defaults[node.get('type')] = node
                elif node.tag == 'constant':
                    self.constants[node.get('name')] = node.text or ''

    @staticmethod
    def stands(condition):
        """Of what the user can choose, what is there from the start. None where it cannot be known."""
        if not condition:
            return True
        name = condition.strip()
        off = re.fullmatch(r'(!?)Skin\.HasSetting\(\w+\)', name)
        return off[1] == '!' if off else None

    def resolved(self, node, params=None):
        """A copy of what the node has, with its includes in their place."""
        def said(text):
            return re.sub(r'\$PARAM\[(\w+)\]', lambda m: (params or {}).get(m[1], ''), text) if text else text

        out = []
        for child in node:
            if child.tag == 'include' and not child.get('name'):
                name = said(child.get('content') or (child.text or '').strip())
                if self.stands(said(child.get('condition'))) is False or name not in self.includes:
                    continue
                source = self.includes[name]
                given = {p.get('name'): p.get('default') or p.text or p.get('value') or '' for p in source.findall('param')}
                given |= {p.get('name'): said(p.get('value') if p.get('value') is not None else p.text or '')
                          for p in child.findall('param')}
                body = source.find('definition')
                out += self.resolved(source if body is None else body, given)
            elif child.tag not in ('param', 'definition', 'nested'):
                new = ET.Element(child.tag, {k: said(v) for k, v in child.attrib.items()})
                new.text = said(child.text)
                new.extend(self.resolved(child, params))
                if new.tag == 'control' and new.get('type') in self.defaults:
                    new.extend(self.resolved(self.defaults[new.get('type')]))
                out.append(new)
        return out

    def number(self, text, whole):
        text = self.constants.get((text or '').strip(), text or '').strip()
        found = re.fullmatch(r'(-?\d+(?:\.\d+)?)(%?)', text)
        return None if not found else float(found[1]) * (whole / 100 if found[2] else 1)

    def width(self, control, whole):
        def at(*names):
            return next((v for n in names if (v := self.number(control.findtext(n), whole)) is not None), None)
        width, left, right = at('width'), at('left', 'posx'), at('right')
        if width is not None:
            return width
        node = control.find('width')
        if node is not None and node.get('max'):
            return self.number(node.get('max'), whole)
        return max(whole - (left or 0) - (right or 0), 0)

    def labels(self):
        """(file, id, kind, text, font, width, height, whether it can take another size) of each text"""
        for name, root in self.files.items():
            if root.tag != 'window':
                continue
            top = ET.Element('window')
            top.extend(self.resolved(root))
            yield from self.inside(name, top.find('controls'), 1920, True)

    def inside(self, name, parent, whole, fits, tall=0):
        for control in [] if parent is None else parent.findall('control'):
            kind, width = control.get('type'), self.width(control, whole)
            if kind in ('group', 'grouplist'):
                yield from self.inside(name, control, width, fits)
            names = [t for item in control.findall('content/item') if (t := (item.findtext('label') or '').strip())]
            for layout in ('itemlayout', 'focusedlayout'):
                for one in control.findall(layout):
                    room, tall = self.number(one.get('width'), whole) or width, self.number(one.get('height'), 1080) or 0
                    yield from self.inside(name, one, room, False, tall)
                    for part in one.findall('control'):
                        if (part.findtext('label') or '').strip() != '$INFO[ListItem.Label]':
                            continue
                        for text in names: # (each entry of a list that has its own, as those of a menu)
                            part.find('label').text = text
                            alone = ET.Element('layout')
                            alone.append(part)
                            yield from self.inside(name, alone, room, False, tall)
            if kind not in ('label', 'button', 'radiobutton', 'togglebutton', 'spincontrolex', 'sliderex', 'edit'):
                continue
            alone = ALONE.fullmatch((control.findtext('label') or '').strip())
            node = control.find('width')
            font = (control.findtext('font') or '').strip() # (none: a button with an icon, whose text is not drawn)
            if not alone or not font or (control.findtext('textcolor') or '').startswith('00') or (
                    node is not None and (node.text or '').startswith('auto') and not node.get('max')):
                continue
            offset = self.number(control.findtext('textoffsetx'), whole) or 0
            room = self.number(control.findtext('textwidth'), whole) or width - 2 * offset
            height = self.number(control.findtext('height'), 1080)
            if height is None: # (from one edge of the entry of a list to the other)
                height = max(tall - sum(self.number(control.findtext(n), tall) or 0 for n in ('top', 'bottom')), 0)
            yield (name, control.get('id') or '', kind, int(alone[1] or alone[2]), font,
                   room, height, 'wraps' if (control.findtext('wrapmultiline') or '') == 'true' else
                   fits or (control.findtext('fits') or '') == 'true')


class Letters:
    """The width of a text, with the letters that the font does not have from the next one that has them, as Kodi does."""

    def __init__(self, skin, media):
        self.fonts = {}
        sets = skin.files['Font.xml'].findall('fontset')
        for font in sets[0].findall('font'):
            self.fonts[font.findtext('name')] = (skin.folder / 'fonts' / font.findtext('filename'), int(font.findtext('size')),
                                                 int(font.findtext('weight') or 400), font.findtext('smaller'),
                                                 float(font.findtext('linespacing') or 1), font.findtext('style') or '')
        self.others = [skin.folder / 'fonts/NotoSans-Regular.ttf', media / 'Fonts/arial.ttf', media / 'Fonts/DejaVuSans.ttf']
        self.unknown = set()

    @lru_cache(None)
    def font(self, path, size, weight):
        font = ImageFont.truetype(str(path), size)
        try:
            axes = font.get_variation_axes()
            font.set_variation_by_axes([weight if (a.get('name') or b'').lower().startswith(b'w') else a['default'] for a in axes])
        except OSError:
            pass
        return font

    @lru_cache(None)
    def has(self, path, letter):
        font = self.font(path, 40, 400)
        return letter.isspace() or font.getmask(letter).getbbox() != self.empty(path) or font.getlength(letter) == 0

    @lru_cache(None)
    def empty(self, path):
        return self.font(path, 40, 400).getmask('\U0010fffd').getbbox()

    @lru_cache(None)
    def width(self, name, text):
        path, size, weight, *_, style = self.fonts[name]
        if 'uppercase' in style:
            text = text.upper()
        runs = []
        for letter in text:
            where = next((p for p in (path, *self.others) if self.has(p, letter)), None)
            if not where:
                raise LookupError(letter) # no font of the build has it: the user gives one, and its widths are not known
            if runs and (runs[-1][0] == where or letter == ' '):
                runs[-1][1] += letter
            else:
                runs.append([where, letter])
        return sum(self.font(p, size, weight).getlength(run) for p, run in runs)

    def lines(self, name, text, room):
        """Whether it fits in two lines"""
        breaks = range(1, len(text)) if NO_SPACES.search(text) else [m.start() for m in re.finditer(r'\s|(?<=-)(?=\w)', text)]
        return any(self.width(name, text[:i].strip()) <= room and self.width(name, text[i:].strip()) <= room for i in breaks)

    def height(self, name):
        """Of two lines (CGUIFontTTF: the line of the font is 1.2 of its size, or what the file says)"""
        path, size, weight, _, spacing, _ = self.fonts[name]
        ascent, descent = self.font(path, size, weight).getmetrics()
        return (ascent + descent) * spacing + (ascent + descent)

    def way(self, name, text, room, height, fits):
        """0 as it is, 1 one size smaller, 2 in two lines, 3 cut"""
        if self.width(name, text) <= room + 0.5:
            return 0
        if fits == 'wraps': # (in as many lines as it needs, of its own size)
            return 2 if self.height(name) <= height + 0.5 and self.lines(name, text, room) else 3
        smaller = self.fonts[name][3]
        if not fits or not smaller:
            return 3
        if self.width(smaller, text) <= room + 0.5:
            return 1
        return 2 if self.height(smaller) <= height + 0.5 and self.lines(smaller, text, room) else 3


def catalogue(path):
    texts, number = {}, None
    if not path.exists():
        return texts
    for line in re.sub(r'"\n"', '', path.read_text(encoding='utf-8')).split('\n'):
        if found := re.match(r'msgctxt "#(\d+)"', line):
            number = int(found[1])
        elif found := re.match(r'(msgid|msgstr) "(.*)"$', line):
            text = found[2].replace('\\"', '"').replace('\\n', '\n')
            if number is not None and (found[1] == 'msgstr' and text or number not in texts):
                texts[number] = text
    return texts


def languages(skin, kodi):
    """The texts of each language, and how much longer each one can be"""
    ours = kodi / 'system/language-overlay'
    english = catalogue(kodi / 'addons/resource.language.en_gb/resources/strings.po')
    english |= catalogue(skin.folder / 'language/resource.language.en_gb/strings.po')
    yield 'English', english, 1
    known = set()
    for folder in sorted(ours.glob('resource.language.*')):
        texts = catalogue(folder / 'strings.po')
        texts |= {k: v for k, v in catalogue(skin.folder / 'language' / folder.name / 'strings.po').items() if v}
        known |= texts.keys()
        yield folder.name.removeprefix('resource.language.'), texts, 1
    yield 'in other languages', {k: v for k, v in english.items() if k not in known}, LONGER


def main(arguments):
    everything = '--all' in arguments
    kodi = Path(next(a for a in arguments if not a.startswith('--')))
    with tempfile.TemporaryDirectory() as work:
        return measure(put_together(Path(work) / 'skin.hades', kodi), kodi, everything, everything or '--list' in arguments)


def put_together(folder, kodi):
    # Estuary as it is in the tree, and of the build only what is packed there: the build can be of another Kodi.
    theme = Path(__file__).resolve().parents[4] / 'packages/mediacenter/kodi-theme-Hades'
    built, = Path(os.environ['REGRESS_LE_BUILD']).glob('install_pkg/kodi-*/.noinstall/skin.estuary')
    estuary, tree = folder.with_name('skin.estuary'), kodi / 'addons/skin.estuary'
    for name in [path.relative_to(built) for path in built.rglob('*') if path.is_file()]:
        if (tree / name).is_file() or name.suffix == '.xbt':
            (estuary / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(tree / name if (tree / name).is_file() else built / name, estuary / name)
    for name in [path.relative_to(tree) for path in tree.rglob('*') if path.is_file()]:
        if name.parts[0] not in ('media', 'themes') and not (estuary / name).exists():
            (estuary / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(tree / name, estuary / name)
    # (what the inventories say of these files is for the package and its own checks)
    spec = importlib.util.spec_from_file_location('stage', theme / 'stage.py')
    stage = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(stage)
    stage.verify = lambda files, label: None
    stage.install(estuary, theme.parent / 'kodi/brand', folder)
    return folder


def measure(folder, kodi, everything, say):
    skin = Skin(folder)
    letters = Letters(skin, kodi / 'media')
    word = 'two words'
    whole = letters.width('HadesMeta', word)
    places = ((1, 40), (0.9, 40), (0.6, 80), (0.6, 40), (0.2, 80))
    if [letters.way('HadesMeta', word, whole * part, height, True) for part, height in places] != [0, 1, 2, 3, 3]:
        print('The fonts are not measured as they are drawn')
        return 1
    labels = sorted(set(skin.labels()), key=str)
    cut, count, without = defaultdict(list), defaultdict(int), defaultdict(int)
    for language, texts, longer in languages(skin, kodi):
        for label in labels:
            *_, number, font, room, height, fits = label
            text = MARKS.sub('', texts.get(number, ''))
            if not text or font not in letters.fonts:
                letters.unknown |= {font} - set(letters.fonts)
                continue
            try:
                how = max(letters.way(font, line, room / longer, height, fits) for line in text.split('\n'))
            except LookupError:
                without[language] += 1
                continue
            count[how] += 1
            if how == 3 or (everything and how):
                cut[label].append((language, how, round(letters.width(font, text)), text))
    for (file, control, kind, number, font, room, height, fits), where in sorted(cut.items(), key=lambda i: str(i[0])) if say else ():
        print(f'{file} {kind} {control or "-"}: {number}, {font}, {room:.0f} x {height:.0f}{"" if fits else ", in a list"}')
        for language, how, width, text in where:
            print(f'    {language} {("", "smaller", "two lines", "CUT")[how]} {width}: {text}')
    if say:
        print(f'Texts: {sum(count.values())} in {len(labels)} places; as they are {count[0]}, smaller {count[1]}, in two lines {count[2]}, '
              f'cut {count[3]}' + (f'; fonts that are not there: {sorted(letters.unknown)}' if letters.unknown else ''))
        if without:
            print('Not measured, as no font of the build has their letters:', ', '.join(f'{k} {v}' for k, v in sorted(without.items())))
    new = [f'{file} {number} {language}' for (file, _, _, number, *_), where in cut.items() for language, how, *_ in where
           if how == 3 and file not in LISTED and language not in KNOWN.get((file, number), '').split()]
    print(f'Texts that do not fit: {len(new)}' if count[0] else 'No texts', *new, sep='\n    ')
    return 1 if new or not count[0] else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
