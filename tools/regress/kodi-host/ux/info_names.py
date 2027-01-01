#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""info_names.py <kodi>: every info that our skins ask for is one that Kodi knows.

A name that Kodi does not know is no error in it: the label stays empty and the condition false, in silence. The language of
the subtitles was empty in the player of 3.0 for that, asked as SubtitlesLanguageEx where Kodi has SubtitleLanguageEx.

The names are read from Kodi itself (GUIInfoManager.cpp: its tables, and what TranslateSingleString() takes for each
category), so that an update of Kodi that takes one away is seen here. The skins are Estuary, what Hades gives to the other
skins (system/hades) and the skin of Hades (the overlay of its package)."""
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

# where a skin writes a condition: these elements, and these attributes of any element
CONDITIONS = {'visible', 'enable', 'selected', 'usealttexture', 'autoscroll', 'expression'}
ATTRIBUTES = {'condition', 'default', 'allowhiddenfocus'}
# what a parameter of an include carries when it is something to do, and not something to know
ACTIONS = re.compile(r'(?:^|_)(?:on\w*(?:click|focus|up|down|left|right|back|load|info|next|prev\w*)|action|does)\d*(?:$|_)', re.I)
# and the item of a list, that the include asks its things of
ITEM = re.compile(r'(?:Container(?:\((?:\d+|\$PARAM\[\w+\])\))?\.)?ListItem\w*(?:\([-\d]+\))?$', re.I)


class Names:
    """What CGUIInfoManager::TranslateSingleString() gives an info for"""

    def __init__(self, source, coreelec):
        self.tables = {}
        for count, name, rows in re.findall(r'constexpr std::array<InfoMap, (\d+)> (\w+) = \{\{(.*?)\n\}\};', source, re.S):
            self.tables[name] = set(re.findall(r'^\s*\{\s*"([^"]+)",', rows, re.M))
            if len(self.tables[name]) != int(count):
                raise SystemExit(f'FAIL: {name} has {count} names and {len(self.tables[name])} were read')
        self.bodies = dict(re.findall(r'^int CGUIInfoManager::(Translate\w+)\((?:std::string_view info|const Property& cat,.*?)\)'
                                      r'(?: const)?\n\{(.*?)\n\}\n', source, re.S | re.M))
        body, = re.findall(r'^int CGUIInfoManager::TranslateSingleString\(const std::string& strCondition, bool& \w+\)\n'
                           r'\{(.*?)\n\}\n', source, re.S | re.M)
        two, more = body.split('  else if (info.size() == 2)\n')[1].split('  else if (info.size() == 3 || info.size() == 4)\n')
        self.two = {}
        for block in re.split(r'\n    (?:else )?if \((?=cat\.Name\(\))', two)[1:]:
            head = block.split('\n    {', 1)[0]
            names = self.asked(block, 'prop')
            for category in re.findall(r'cat\.Name\(\) == "(\w+)"', head):
                self.two.setdefault(category, set()).update(names)
        self.more = {}
        for block in re.split(r'\n    (?:else )?if \((?=info\[0\]\.Name\(\))', more)[1:]:
            category, = re.findall(r'^info\[0\]\.Name\(\) == "(\w+)"', block)
            kinds = set(re.findall(r'info\[1\]\.Name\(\) == "(\w+)"', block)) or self.asked(block, 'prop')
            self.more.setdefault(category, {}).update(dict.fromkeys(kinds, self.asked(block, r'info\[2\]') | set(
                re.findall(r'platform == "(\w+)"', block))))
        self.process = self.tables['player_process'] | set(re.findall(r'^\s*\{"([^"]+)", Label::', coreelec, re.M))
        for table, name in (('videoplayer', 'videocodec'), ('listitem_labels', 'property'), ('player_process', 'videodecoder')):
            if name not in self.tables[table]:
                raise SystemExit(f'FAIL: {name} is not in {table}')

    def asked(self, block, prop):
        """The names that a piece of it compares with, its tables among them"""
        names = set(re.findall(prop + r'\.Name\(\) == "(\w+)"', block))
        for table in re.findall(r'for \(const auto& \w+\s*:\s*(\w+)\)', block):
            names |= self.tables[table]
        for function in re.findall(r'(Translate\w+)\(', block):
            for table in re.findall(r'for \(const auto& \w+\s*:\s*(\w+)\)', self.bodies.get(function, '')):
                names |= self.tables[table]
        return names

    def unknown(self, info):
        """What of this info is not known: nothing when all of it is"""
        info = info.strip()
        # "$PARAM[container]ListItem.Title" is of the list that the include is given, or of the one in focus
        parts = split(re.sub(r'^\$PARAM\[\w+\](?=\w)', '', info))
        if len(parts) > 1 and re.fullmatch(r'\$param\[\w+\]', parts[0][0]) and '$' not in parts[-1][0]:
            # "$PARAM[item].Title": what the include is given is not known here, and what is asked of it is
            if not any(parts[-1][0] in names for names in (*self.two.values(), {'index'})):
                yield info
            return
        if not parts or '$param' in ''.join(name for name, _ in parts):
            return
        (category, _), *rest = parts
        if not rest:
            # one name alone: true, false, or an expression that another file has
            if category not in ('true', 'false', 'yes', 'no') and not category.startswith('$'):
                yield info
            return
        name, given = rest[0]
        if len(rest) == 1:
            known = name in self.two.get(category, ())
        else:
            known = rest[1][0] in self.more.get(category, {}).get(name, ()) or (
                category == 'control' and name in self.more[category])
        if not known:
            yield info
            return
        if category == 'string':
            yield from self.unknown(given[0])
        elif category == 'integer':
            for value in given:
                if not re.match(r'\s*(?:-?\d|\$PARAM|\$INFO)', value):
                    yield from self.unknown(value)
        elif category == 'player' and name == 'process' and given[0].lower() not in self.process and '$PARAM' not in given[0]:
            yield info
        elif category == 'system' and name in ('languagename', 'addontitle', 'addonicon', 'addonversion'):
            if split(given[0])[0][0] in self.two and '.' in given[0]:
                yield from self.unknown(given[0])


def split(info):
    """CGUIInfoManager::SplitInfoString(): the names of an info, small, each with what it is given"""
    parts, name, given, depth, square = [], '', '', 0, 0
    for c in info + '.':
        if c == '(' and not depth and not square:
            depth = 1
            continue
        square += {'[': 1, ']': -1}.get(c, 0)
        depth += {'(': 1, ')': -1}.get(c, 0) if depth else 0
        if c == ')' and not depth:
            continue
        if c == '.' and not depth and not square:
            if name:
                parts.append((name.strip().lower(), comma(given)))
            name = given = ''
        elif depth:
            given += c
        else:
            name += c
    return parts


def comma(text):
    """CUtil::SplitParams(): cut at the commas that are not inside of something"""
    found, depth = [''], 0
    for c in text:
        depth += {'(': 1, '[': 1, ')': -1, ']': -1}.get(c, 0)
        if c == ',' and not depth:
            found.append('')
        else:
            found[-1] += c
    return [x.strip() for x in found]


def condition(text):
    """The infos of a condition, without its + | ! [ ]"""
    info, depth, inside = '', 0, 0
    for at, c in enumerate(text):
        if c == '[' and re.search(r'\$[A-Z]+$', text[:at]) or c == '[' and inside:
            inside += 1
        elif c == ']' and inside:
            inside -= 1
        elif not inside:
            depth += {'(': 1, ')': -1}.get(c, 0)
            if not depth and c in '+|![]':
                if info.strip():
                    yield info
                info = ''
                continue
        info += c
    if info.strip():
        yield info


def shown(text):
    """The infos that a text shows: $INFO[...] and $ESCINFO[...]"""
    for start in re.finditer(r'\$(?:ESC)?INFO\[', text):
        info, depth = '', 0
        for c in text[start.end():]:
            if not depth and c in ',]':
                break
            depth += {'(': 1, '[': 1, ')': -1, ']': -1}.get(c, 0)
            info += c
        yield info


def asked(root, names):
    """Everything that a file of a skin asks for"""
    for node in root.iter():
        text = (node.text or '').strip()
        if node.tag in CONDITIONS and text:
            yield from condition(text)
        elif node.tag == 'info' and text:
            yield text
        for key, value in node.attrib.items():
            if key in ATTRIBUTES and (key != 'default' or node.tag == 'viewtype'):
                yield from condition(value)
        if node.tag == 'param' and not ACTIONS.search(node.get('name', '')):
            for value in (node.get('value') or text, node.get('default') or ''):
                # an info or a condition handed to an include; anything else is a text or a number
                if not ITEM.match(value) and re.match(r'[\s!\[(]*(?:%s)(?:\([^()]*\))?\.\w' % '|'.join(names.two), value, re.I):
                    yield from condition(value)
        for value in [node.text or '', *node.attrib.values()]:
            yield from shown(value)


def look(names, skins):
    found, count = [], 0
    for label, files in skins:
        for file in files:
            root = ET.parse(file).getroot() if isinstance(file, Path) else file[1]
            title = file.name if isinstance(file, Path) else file[0]
            told = set()
            for info in asked(root, names):
                count += 1
                for wrong in names.unknown(info):
                    if wrong not in told:
                        told.add(wrong)
                        found.append(f'{label} {title}: {wrong}')
    return found, count


# Each is what a file of a skin could say, and has to be seen
WRONG = [
    '<window><visible>Player.HasVideo + [VideoPlayer.HasSubtitles | !VideoPlayer.SubtitlesLanguageEx]</visible></window>',
    '<window><label>$INFO[System.Time] $INFO[MusicPlayer.ChannelNumber,,   ]</label></window>',
    '<window><value condition="Player.HasAudio + !String.IsEmpty(MusicPlayer.BMP)">x</value></window>',
    '<window><param name="value" value="ListItem.PictureComments"/></window>',
    '<window><visible>Integer.IsGreater(Container(50).NumPage,1)</visible></window>',
    '<window><label>$INFO[Container(50).ListItemNoWrap(1).BMP]</label></window>',
    '<window><label>$INFO[Player.Process(videodecoders)]</label></window>',
    '<window><label>$INFO[System.LanguageName(VideoPlayer.SubtitleLanguage),(,)]</label></window>',
    '<window><expression name="x">String.IsEqual(Window(home).Properties(a),1)</expression></window>',
    '<window><label>$INFO[$PARAM[item].Tittle]</label></window>',
    '<window><visible>!String.IsEmpty($PARAM[container]ListItem.Studios)</visible></window>',
    '<window><views><viewtype default="Containers.Content(movies)"/></views></window>',
]


def main(kodi):
    overlay = Path(__file__).resolve().parents[4] / 'packages/mediacenter/kodi-theme-Hades/overlay/xml'
    read = lambda path: (kodi / path).read_text(encoding='utf-8')
    names = Names(read('xbmc/GUIInfoManager.cpp'), read('xbmc/guilib/guiinfo/CoreELECLabels.h'))
    skins = [('Estuary', sorted((kodi / 'addons/skin.estuary/xml').glob('*.xml'))),
             ('system/hades', sorted((kodi / 'system/hades').rglob('*.xml'))),
             ('Hades', sorted(overlay.glob('*.xml')))]
    if not all(files for _, files in skins):
        raise SystemExit('FAIL: a skin without files')
    found, count = look(names, skins)
    if count < 10000:
        found.append(f'only {count} infos were read')
    noticed = sum(bool(look(names, [('', [('', ET.fromstring(x))])])[0]) for x in WRONG)
    for line in found:
        print('  ' + line)
    print('Infos that Kodi does not know: %d' % len(found))
    print('Changes noticed: %d/%d' % (noticed, len(WRONG)))
    return bool(found) or noticed != len(WRONG)


if __name__ == '__main__':
    sys.exit(main(Path(sys.argv[1]).resolve()))
