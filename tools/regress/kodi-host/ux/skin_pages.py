# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""skin_pages.py <Kodi source>: "Reset to defaults" in each page of its settings.

The options that Kodi names and puts back (guilib/HadesSkinPages.h) are those that the page has: the same settings, with the
same texts and the same way round. What counts as changed, and what goes. And in each page, a line at the end that is off
while nothing changed. Each of the changes listed below must be seen."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

OVERLAY = Path(__file__).resolve().parents[4] / 'packages/mediacenter/kodi-theme-Hades/overlay'
PAGES, GLUE = 'xbmc/guilib/HadesSkinPages.h', 'xbmc/guilib/HadesSkinPages.cpp'
# Each page and the list of its controls in SkinSettings.xml. What in it changes no setting is not of the page: the windows
# that edit what the user made (the rows, the folders, the order of the menu)
LISTS = {'general': '700', 'menu': '610', 'pictures': '600', 'rows': '630', 'player': '622'}
LOOKS = ('colour', 'ground', 'shape', 'look')
SECTIONS = {'movies': '342', 'tvshows': '20343', 'music': '2', 'musicvideos': '20389', 'tv': '19020', 'radio': '19021'}
CHECKS = r'''
#include "guilib/HadesSkinPages.h"
#include <cstdio>
using namespace HADES_SKIN_PAGES;
int bad, total;
void Is(const char* what, bool ok) { ++total; if (!ok) ++bad, std::fprintf(stderr, "Pages of the skin: %s\n", what); }
int main(int argc, char**)
{
  if (argc > 1)
  {
    for (const Page& page : PAGES)
      for (const Option& option : page.options)
        std::printf("%s\t%s\t%u\t%d\t%u\t%d\n", std::string(page.name).c_str(), std::string(option.names).c_str(), option.label,
                    static_cast<int>(option.comes), option.of, page.first);
    return 0;
  }
  using Names = std::vector<std::string>;
  const Page& general = *PageOf("general");
  const Page& pictures = *PageOf("pictures");
  const auto labels = [](const Page& page, const Names& set) { std::vector<uint32_t> all; for (const Option* one : Changed(page, set)) all.push_back(one->label); return all; };
  using Labels = std::vector<uint32_t>;
  Is("there is a page that is not", !PageOf("nothing") && !PageOf("") && PageOf("menu"));
  Is("something changed where nothing is set", labels(general, {}).empty() && labels(general, {"no_fanart", "hades.home.first.0"}).empty());
  Is("what changed is not named, in the order of the page", labels(general, {"hades_side_menu", "autoscroll"}) == Labels({20189, 67463}));
  Is("the case of the letters counts", labels(general, {"originaltitleformat_1st"}) == Labels({31047}));
  Is("what is as it comes counts, once it was chosen", labels(general, {"circle_none", "OriginalTitleFormat_Default", "show_none"}).empty());
  Is("one of several is named twice", labels(general, {"circle_rating", "circle_userrating"}) == Labels({31024}));
  Is("a folder of pictures is not known by its beginning", labels(pictures, {"HomeFanart.path"}) == Labels({31131}) && labels(pictures, {"HomeFanartOther"}).empty());
  Is("what is as it comes stays chosen", Goes(general, {"circle_none", "hades.home.first.0", "no_fanart"}) == Names({"circle_none"}));
  Is("all that begins so does not go", Goes(pictures, {"HomeFanart.path", "HomeFanart.ext", "WeatherFanart.name"}) == Names({"HomeFanart.path", "HomeFanart.ext", "WeatherFanart.name"}));
  for (const Page& page : PAGES)
    for (const Option& option : page.options)
      EachName(option, [&](std::string_view name, bool as)
               {
                 const Names set{std::string(name.ends_with('*') ? name.substr(0, name.size() - 1) : name)};
                 Is("one goes and is not named, or is named and stays", Changed(page, set).empty() == as && Goes(page, set) == set);
               });
  std::printf("Pages of the skin failures: %d/%d\n", bad, total);
  return bad != 0;
}
'''
CHANGES = {
    'an option of the page is not known': (PAGES, '    {"hades_scope_home", 67694, Comes::OFF},\n', ''),
    'one that is of no page': (PAGES, '{"hades_dim_fanart", 67457, Comes::OFF},', '{"hades_dim_fanart", 67457, Comes::OFF}, {"hades_other", 67457, Comes::OFF},'),
    'the texts of the skin without their names': (GLUE, 'CGUIUtils::GetLocalizedString(id)',
                                                  'CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(id)'),
    'the other way round': (PAGES, '{"hades_hide_clock", 67459, Comes::ON}', '{"hades_hide_clock", 67459, Comes::OFF}'),
    'with the name of another': (PAGES, '{"touchmode", 31158,', '{"touchmode", 31093,'),
    'a row of another section': (PAGES, '{"home_no_radio_timers_widget", 19040, Comes::ON, 19021}', '{"home_no_radio_timers_widget", 19040, Comes::ON, 19020}'),
    'the wrong one is as it comes': (PAGES, 'circle_userrating|circle_rating|=circle_none', '=circle_userrating|circle_rating|circle_none'),
    'what is as it comes counts': (PAGES, 'is = is || (!as &&', 'is = is || (true ||'),
    'the case of the letters': (PAGES, 'return StringUtils::EqualsNoCase(setting, std::string(name));', 'return setting == name;'),
    'the focus goes to nothing': (PAGES, '{"rows", 6141, ROWS}', '{"rows", 6140, ROWS}'),
    'it does not ask': (GLUE, '      DialogResponse::CHOICE_YES)\n    return;', '      DialogResponse::CHOICE_YES)\n    {}'),
    'it opens with nothing to put back': (GLUE, '  if (names.empty())\n    return;\n', ''),
}


SWITCH = re.compile(r'Skin\.ToggleSetting\((\w+)\)')


def option(control, words):
    """(names, text, which way round) of a control that changes a setting of the skin, or nothing."""
    label = re.match(r'\$LOCALIZE\[(\d+)\]', control.findtext('label') or '')
    for click in control.findall('onclick'):
        click = click.text or ''
        if m := SWITCH.fullmatch(click):
            selected = control.findtext('selected') or ''
            return m[1], label[1], 0 if not selected else 2 if selected.startswith('!') else 1
        if m := re.fullmatch(r'Skin\.SetNumeric\((\w+)\)', click):
            return m[1], label[1], 0
        if m := re.match(r'RunScript\(script\.image\.resource\.select,property=(\w+)&', click):
            return m[1] + '.*', label[1], 0
        if m := re.fullmatch(r'Skin\.SelectBool\(\d+, *(.*)\)', click):
            # (what the page says where none was chosen is what comes)
            variable = re.fullmatch(r'\$VAR\[(\w+)\]', control.findtext('label2'))[1]
            comes = re.search(r'<variable name="%s">.*?<value>\$LOCALIZE\[(\d+)\]</value>' % variable, words, re.S)[1]
            each = [part.strip().split('|') for part in m[1].split(',')]
            return '|'.join(('=' if text == comes else '') + name for text, name in each), label[1], 0
    return None


def found(skin):
    """The options of each page as the skin has them, and what is wrong with its lines."""
    read = lambda name: ET.parse(skin / 'xml' / name).getroot()
    window, dialogs, look = read('SkinSettings.xml'), read('Includes_SettingsDialog.xml'), read('Includes_HadesLook.xml')
    words = (skin / 'xml/Variables.xml').read_text(encoding='utf-8')
    rows = {}
    for control in dialogs.iter('control'):
        one = option(control, words) if 'home_no_' in ''.join(c.text or '' for c in control.findall('onclick')) else None
        if one:
            section = re.match(r'home_no_([a-z]+)_', one[0])[1]
            rows.setdefault(SECTIONS[section], []).append((*one, SECTIONS[section]))
    pages, wrong = {}, []
    for page, number in LISTS.items():
        top, = (c for c in window.iter('control') if c.get('id') == number)
        controls = top.findall('control')
        pages[page] = [], controls[0].get('id')
        for control in controls:
            if one := option(control, words):
                pages[page][0].append((*one, '0'))
                section = one[1]
            elif 'widgets,home' in ''.join(c.text or '' for c in control.findall('onclick')):
                pages[page][0].extend(rows.pop(section, []))
        if (controls[-1].findtext('onclick'), controls[-1].findtext('enable')) != (f'Skin.HadesReset({page})', f'Skin.HadesChanged({page})'):
            wrong.append(f'the page {page} does not end in the line that puts it back')
    for page, rest in rows.items():
        wrong.append(f'rows that no page has: {page} {rest}')
    for page in LOOKS:
        lines = [c for c in look.iter('control') if c.findtext('onclick') == f'Skin.HadesReset({page})']
        if len(lines) != 1 or lines[0].findtext('enable') != f'Skin.HadesChanged({page})':
            wrong.append(f'the page {page} has not one line that puts it back')
    return pages, wrong


def failures(tree, pages, edit=None):
    texts = {name: (tree / name).read_text(encoding='utf-8') for name in (PAGES, GLUE)}
    if edit:
        name, old, new = edit
        if texts[name].count(old) != 1:
            raise ValueError(f'expected once in {name}: {old!r}')
        texts[name] = texts[name].replace(old, new)
    glue = texts[GLUE]
    asks = [glue.find(word) for word in ('  if (names.empty())\n    return;\n', 'ShowYesNoDialogText(\n', 'DialogResponse::CHOICE_YES)\n    return;\n',
                                         'CSkinSettings::GetInstance().Reset(setting);', 'CHadesLook::Get().Do({"reset",', 'GUI_MSG_SETFOCUS')]
    wrong = [] if -1 not in asks and asks == sorted(asks) else ['it is not asked, or what changed is not named first']
    # (the texts of the skin are not among those of Kodi: a name of them would be empty)
    if 'return CGUIUtils::GetLocalizedString(id);' not in glue:
        wrong.append('the names of the skin are not looked for')
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        (work / 'guilib').mkdir(), (work / 'utils').mkdir()
        (work / 'guilib/HadesSkinPages.h').write_text(texts[PAGES], encoding='utf-8')
        (work / 'utils/StringUtils.h').write_text("""#pragma once
#include <string>
#include <strings.h>
struct StringUtils { static bool EqualsNoCase(const std::string& a, const std::string& b) { return !strcasecmp(a.c_str(), b.c_str()); }
  static bool StartsWithNoCase(const std::string& a, const std::string& b) { return !strncasecmp(a.c_str(), b.c_str(), b.size()); } };
""")
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-w' if edit else '-Werror', '-I', work, '-x', 'c++', '-', '-o', work / 'pages'],
                       input=CHECKS, text=True, check=True)
        listed = subprocess.run([work / 'pages', 'list'], capture_output=True, text=True, check=True).stdout
        kodi = {}
        for line in listed.splitlines():
            page, names, label, comes, of, first = line.split('\t')
            kodi.setdefault(page, ([], first))[0].append((names, label, int(comes), of))
        for page in pages.keys() | kodi.keys():
            if pages.get(page) != kodi.get(page):
                here, there = pages.get(page, ([], '')), kodi.get(page, ([], ''))
                wrong.append(f'the page {page} is another one: ' + str([o for o in here[0] + there[0] if (o in here[0]) != (o in there[0])] or
                                                                       ('its order', here[1], there[1])))
        for line in wrong if edit is None else ():
            print('Pages of the skin:', line)
        return subprocess.run([work / 'pages'], capture_output=edit is not None).returncode or bool(wrong)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve()
    skin_pages, lines = found(OVERLAY)
    for line in lines:
        print('Pages of the skin:', line)
    code = failures(root, skin_pages) or bool(lines)
    if code or '--quick' in sys.argv:
        sys.exit(code)
    print('Options in the pages:', sum(len(page[0]) for page in skin_pages.values()))
    missed = [name for name, edit in CHANGES.items() if not failures(root, skin_pages, edit)]
    for name in missed:
        print('NOT SEEN: ' + name)
    print(f'Changes caught: {len(CHANGES) - len(missed)}/{len(CHANGES)}')
    sys.exit(1 if missed else 0)
