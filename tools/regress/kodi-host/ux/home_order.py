#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""home_order.py <Kodi source>: the rows of Movies, TV Shows and Videos in the order that the user chose.

Home.xml of the skin has a mark before each row, windows/HomeRows.h the names that Kodi knows them by, and
windows/HomeOrder.h puts them in another order: the three must agree. It runs with the TinyXML of the build
folder (REGRESS_LE_BUILD). Each of the changes listed below must make the same checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
SKIN = HERE.parents[3] / 'packages/mediacenter/kodi-theme-Hades/overlay/xml'
USR = Path(os.environ['REGRESS_LE_BUILD']) / 'toolchain/x86_64-libreelec-linux-gnu/sysroot/usr'
LISTS = {'5001': 'movies', '6001': 'tvshows', '11001': 'videos'}
CHANGES = (
    ('        if (section == order.end())\n', '        if (order.empty())\n'),
    ('      rows[marks.back()].emplace_back(child->Clone());\n', '      if (!element)\n        rows[marks.back()].emplace_back(child->Clone());\n'),
    ('  std::ranges::for_each(*wanted, put);\n', ''),
    ('  std::ranges::for_each(marks, put);\n', ''),
    ('    rows[name].clear();\n', ''),
    ('      marks.push_back(mark.substr(dot + 1));\n', '      marks.push_back(mark);\n'),
    ('    else if (element)\n      OrderRows(*element, order);\n', ''),
    ('      parent.RemoveChild(child);\n', ''),
)


def table(source):
    """The rows that Kodi knows: section, name and the number of their title."""
    rows = re.findall(r'BuiltInRow\{"(\w+)", "(\w+)", (\d+)\}', source)
    if len(rows) != 16:
        raise ValueError(f'{len(rows)} rows in HomeRows.h')
    return rows


def differences(home, rows):
    """What the marks of the skin and the rows that Kodi knows do not agree in."""
    wrong = []
    for control in home.iter('control'):
        section = LISTS.get(control.get('id', '')) if control.get('type') == 'grouplist' else None
        if not section:
            if control.find('hadesrow') is not None:
                wrong.append(f'a mark in {control.get("id")}')
            continue
        found, last = {}, None
        for child in control:
            if child.tag == 'hadesrow':
                last = child.text
                found[last] = []
            elif last:
                found[last].append(child)
            elif child.get('content'):
                wrong.append(f'{section}: a row without a mark')
        mine = [row for row in rows if row[0] == section]
        if list(found) != [f'{section}.{name}' for _, name, _ in mine]:
            wrong.append(f'{section}: the marks are {list(found)}')
            continue
        for _, name, label in mine:
            includes = [child for child in found[f'{section}.{name}'] if child.get('content') != 'HadesAddonRows']
            for include in includes:
                values = {param.get('name'): param.get('value') for param in include.iter('param')}
                condition = include.get('condition', '')
                if values.get('widget_header') != f'$LOCALIZE[{label}]':
                    wrong.append(f'{section}.{name}: its title is {values.get("widget_header")}')
                setting = f'home_no_{section}_{name}_widget'
                if section != 'videos' and f'!Skin.HasSetting({setting})' not in condition:
                    wrong.append(f'{section}.{name}: {setting} does not take it away')
                if section == 'videos' and 'Skin.HasSetting' in condition:
                    wrong.append(f'{section}.{name}: it can be taken away')
            headed = f'String.IsEmpty(Window(home).Property(Hades.Home.{section}.Headed))'
            if name == 'categories':
                named = [(include.find("param[@name='named']") is None, '!' + headed in include.get('condition', ''))
                         for include in includes]
                if named != [(False, False), (True, True)] or any(headed not in i.get('condition', '') for i in includes):
                    wrong.append(f'{section}: the title of the categories where they are not the first')
            elif len(includes) != 1:
                wrong.append(f'{section}.{name}: {len(includes)} rows')
        if found[f'{section}.{mine[-1][1]}'][-1].get('content') != 'HadesAddonRows':
            wrong.append(f'{section}: the rows of the user are not the last ones')
    return wrong


def with_rows(home):
    """Home.xml as Kodi has it when it puts it in order: three rows of the user in each section."""
    for control in home.iter('control'):
        section = LISTS.get(control.get('id', '')) if control.get('type') == 'grouplist' else None
        for child in list(control) if section else ():
            if child.get('content') == 'HadesAddonRows':
                control.remove(child)
                for place in '123':
                    ET.SubElement(control, 'hadesrow').text = f'{section}.{place}'
                    for kind in ('group', 'panel'):
                        ET.SubElement(control, 'control', type=kind, id=f'{section}{place}{kind}').text = place
    return home


def run(header, home):
    """The result of the checks with that code, and what they say."""
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        (work / 'HomeOrder.h').write_text(
            '#include <functional>\n#include <map>\n#include <string>\n#include <tinyxml.h>\n#include <vector>\n'
            'struct CXBMCTinyXML : TiXmlDocument {};\n'
            'namespace KODI::HOME { using Order = std::map<std::string, std::vector<std::string>, std::less<>>; }\n'
            + re.sub(r'^#(?:include "|pragma once).*$', '', header, flags=re.M))
        ET.ElementTree(home).write(work / 'home.xml', encoding='utf-8')
        built = subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-DTIXML_USE_STL', '-I', work,
                                '-idirafter', USR / 'include', '-fsanitize=address,undefined',
                                '-fno-sanitize-recover=all', HERE / 'home_order.cpp', '-o', work / 'order',
                                *(str(path) for path in tinyxml())], capture_output=True, text=True)
        if built.returncode:
            return None, built.stderr
        done = subprocess.run([work / 'order', work / 'home.xml'], capture_output=True, text=True, timeout=50)
        return done.returncode, done.stdout + done.stderr


def tinyxml():
    """The library that Kodi is linked with."""
    found = [USR / 'lib' / name for name in ('libtinyxml.a', 'libtinyxml.so') if (USR / 'lib' / name).exists()]
    if not found:
        raise ValueError('No TinyXML in the build folder')
    return [found[0]] if found[0].suffix == '.a' else [found[0], f'-Wl,-rpath,{USR / "lib"}']


def main():
    windows = Path(sys.argv[1]).resolve() / 'xbmc/windows'
    rows = table((windows / 'HomeRows.h').read_text())
    header = (windows / 'HomeOrder.h').read_text()
    home = ET.parse(SKIN / 'Home.xml').getroot()
    wrong = differences(home, rows)
    row = ET.parse(SKIN / 'Includes_HadesRows.xml').getroot().find("include[@name='HadesAddonRow']/definition")
    if row[0].tag != 'hadesrow' or row[0].text != '$PARAM[section].$PARAM[n]':
        wrong.append('a row of the user has no mark before it')
    for line in wrong:
        print('Home order: ' + line, file=sys.stderr)
    print(f'Marks of the skin that are wrong: {len(wrong)}')

    # Each mistake in the skin is seen
    def mistake(change):
        other = ET.parse(SKIN / 'Home.xml').getroot()
        change(other.find(".//control[@type='grouplist'][@id='5001']"))
        return bool(differences(other, rows))
    mistakes = (
        lambda g: g.remove(g.find('hadesrow')),
        lambda g: setattr(g.findall('hadesrow')[2], 'text', 'movies.random'),
        lambda g: g.insert(2, g[-1]),
        lambda g: g.findall('include[@condition]')[3].set('condition', 'true'),
        lambda g: g.findall('include[@condition]')[3].find("param[@name='widget_header']").set('value', '$LOCALIZE[135]'),
        lambda g: g.remove(g.findall("include[@content='WidgetListCategories']")[1]),
    )
    seen = sum(mistake(change) for change in mistakes)
    print(f'Mistakes in the skin seen: {seen}/{len(mistakes)}')

    code, said = run(header, with_rows(home))
    print(said.strip())
    for old, _ in CHANGES:
        if header.count(old) != 1:
            sys.exit(f'Not in the code, or more than once: {old!r}')
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        results = list(pool.map(lambda change: run(header.replace(*change), home), CHANGES))
    caught = 0
    for (old, _), (result, text) in zip(CHANGES, results):
        if result:
            caught += 1
        else:
            print(f'Not caught: {old!r}' + (f'\n{text[:400]}' if result is None else ''), file=sys.stderr)
    print(f'Changes caught: {caught}/{len(CHANGES)}')
    sys.exit(bool(wrong) or seen != len(mistakes) or code != 0 or caught != len(CHANGES))


if __name__ == '__main__':
    main()
