# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Hades (3.1): the colours of the look that are written a second time, for who can't work them out, are the ones of
# guilib/HadesPalette.h: the twelve tones in the settings of the skin (Includes_HadesLook.xml) and in its window
# (Custom_1125_HadesColour.xml), and in the page of the phone (palette.js). The accent of each theme is what its file has
# (colors/*.xml), in HadesThemeAccentVar and, for the two that were chosen by hand, in the page. Then each of the four with
# one thing changed: it must be told.
# usage: tones_check.py <look_test, built> <overlay/xml of the skin> <palette.js>
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

LOOK, XML, PAGE = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
FILES = {name: XML / name for name in ('Includes_HadesLook.xml', 'Custom_1125_HadesColour.xml', 'Variables.xml')} | {'palette.js': PAGE}


def tones_of(texts):
    """{file: [('<hue> <vivid>', colour, number)]}, as each one has them; and {theme: colour}"""
    shelf = ET.fromstring(texts['Includes_HadesLook.xml'])
    items = [i for i in shelf.iter('item') if (i.findtext('onclick') or '').startswith('Skin.HadesLook(tone,')]
    said = {'Includes_HadesLook.xml': [
        (i.find("property[@name='look']").text, i.find("property[@name='tone']").text, int(re.search(r'\d+', i.findtext('onclick'))[0]))
        for i in items]}
    window = ET.fromstring(texts['Custom_1125_HadesColour.xml'])
    said['Custom_1125_HadesColour.xml'] = []
    for call in window.iter('include'):
        param = {p.get('name'): p.get('value') for p in call.findall('param')}
        if param.get('does', '').startswith('tone,'):
            said['Custom_1125_HadesColour.xml'].append(
                (re.search(r'hades_accent\),([\d ]+)\)', param['chosen'])[1], param['tone'].removeprefix('='), int(param['does'][5:])))
    page = re.search(r'export const TONES = (\[\[.*?\]\]);', texts['palette.js'], re.S)[1]
    said['palette.js'] = [(f'{hue} {vivid}', None, i) for i, (hue, vivid) in enumerate(re.findall(r'\[(\d+), (\d+)\]', page))]
    themes = {}
    for value in ET.fromstring(texts['Variables.xml']).find("variable[@name='HadesThemeAccentVar']"):
        name = re.fullmatch(r'String\.IsEqual\(Skin\.CurrentColourTheme,(\w+)\)', value.get('condition') or '')
        themes[name[1] if name else ''] = value.text
    # (what is lit in the two themes that were chosen by hand: the plate of the focus and the accent)
    lit = {name: ('FF' + focus, 'FF' + warm) for name, focus, warm in
           re.findall(r"\{id: '(\w+)'[^}]*lit: \['#(\w{6})', '#(\w{6})'\]", texts['palette.js'])}
    return said, themes, lit


def ways_of(texts):
    """What is wrong in how one moves in the window: into a row one arrives at what is chosen, and along it at its neighbour"""
    window, shelf = ET.fromstring(texts['Custom_1125_HadesColour.xml']), ET.fromstring(texts['Includes_HadesLook.xml'])
    calls = [{p.get('name'): p.get('value') for p in call.findall('param')} for call in window.iter('include')]
    tones = [c for c in calls if 'does' in c]
    themes = [c | {'does': 'theme,' + c['theme']} for c in calls if 'theme' in c]
    chosen = {c['chosen']: c['id'] for c in tones}
    if {n.get('condition'): re.sub(r'\D', '', n.text) for n in window.findall('onload') if n.get('condition')} != dict(list(chosen.items())[1:]):
        yield 'the tone at which it opens'
    for way in ('Up', 'Down'):
        rows = shelf.find(f"include[@name='HadesColour{way}ToTones']")
        if {n.get('condition'): n.text for n in rows} != chosen | {None: '1300'}:
            yield f'the tone at which one arrives, {way}'
    rows = {n.get('condition'): n.text for n in shelf.find("include[@name='HadesColourToThemes']")}
    if rows != {f"String.IsEqual(Skin.CurrentColourTheme,{c['theme']})" if n else None: c['id'] for n, c in enumerate(themes)}:
        yield 'the theme at which one arrives'
    for row in (themes, tones):
        for n, call in enumerate(row):
            for side, other in (('left', n - 1), ('right', n + 1)):
                want = (row[other]['id'], f"Skin.HadesLook({row[other]['does']})") if 0 <= other < len(row) else (None, None)
                if (call.get(side), call.get(side + '_does')) != want:
                    yield f"{call['id']}, to the {side}"


def wrong(texts, tones, accents):
    yield from (f'Custom_1125_HadesColour.xml: {what}' for what in ways_of(texts))
    said, themes, lit = tones_of(texts)
    if lit != {name: (FOCUS[name], accents[name]) for name in ('Lunar', 'Solar')}:
        yield f'palette.js: what is lit in Lunar and Solar: {lit}'
    for file, found in said.items():
        want = [(look, None if file == 'palette.js' else colour, i) for i, (look, colour) in enumerate(tones)]
        if found != want:
            yield f'{file}: {[f for f, w in zip(found, want) if f != w] or len(found)}'
    for name, colour in accents.items():
        # (with = : that of the theme, also with another one chosen)
        if (got := themes[''] if name == 'defaults' else themes.get(name, themes[''])) != '=' + colour:
            yield f'HadesThemeAccentVar: {name}: {got} and not ={colour}'
    if themes.keys() - accents.keys() - {''}:
        yield 'HadesThemeAccentVar: a theme that there is not'


lines = subprocess.run([LOOK, '--tones'], capture_output=True, text=True, check=True, timeout=20).stdout.split('\n')
tones = [tuple(line.split(':')) for line in lines if re.match(r'\d', line)]
COLORS = {path.stem: dict(re.findall(r'<color name="(\w+)">(\w+)<', path.read_text(encoding='utf-8')))
          for path in (XML.parent / 'colors').glob('*.xml')}
accents, FOCUS = ({name: file.get(what, COLORS['defaults'][what]) for name, file in COLORS.items()} for what in ('warm', 'focus'))
texts = {name: path.read_text(encoding='utf-8') for name, path in FILES.items()}
fails = list(wrong(texts, tones, accents))
if len(tones) != 12 or len(accents) != 5:
    fails.append(f'{len(tones)} tones and {len(accents)} themes')
for file, old, new in (('Includes_HadesLook.xml', tones[4][1], 'FFDCDF94'), ('Custom_1125_HadesColour.xml', tones[7][0], '206 62'),
                       ('Custom_1125_HadesColour.xml', '=FF80ECF8"', '=FF80ECF9"'), ('Custom_1125_HadesColour.xml', 'Look(tone,4)', 'Look(tone,5)'),
                       ('Includes_HadesLook.xml', '>1307<', '>1308<'), ('Includes_HadesLook.xml', 'Eclipse)">1204<', 'Eclipse)">1205<'),
                       ('Variables.xml', accents['Solar'], 'FFFFC16D'), ('Variables.xml', '>=FFFFDEB3<', '>FFFFDEB3<'),
                       ('palette.js', '[278, 62]', '[278, 63]'),
                       ('palette.js', '#A7E4FF', '#A7E4FE')):
    if texts[file].count(old) < 1:
        fails.append(f'{file}: {old} is not there')
    elif not list(wrong(texts | {file: texts[file].replace(old, new, 1)}, tones, accents)):
        fails.append(f'{file}: {new} in place of {old} was not seen')
for fail in fails:
    print('FAIL: the tones: ' + fail)
print(f'the tones: {"as the palette has them" if not fails else "not as the palette has them"} ({len(tones)} in three places, {len(accents)} themes)')
sys.exit(1 if fails else 0)
