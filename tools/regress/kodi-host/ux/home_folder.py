#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""home_folder.py <Kodi source>: a folder of Kodi itself as a row of Home (windows/HomeFolder.cpp), with Kodi in memory.

Each of the changes listed below must be seen."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile

SOURCE = 'xbmc/windows/HomeFolder.cpp'
CHANGES = {
    'what was there before': ('XFILE::DIR_FLAG_BYPASS_CACHE', 'XFILE::DIR_FLAG_DEFAULTS'),
    'a folder that is not there is an empty one': ('    return false;\n\n  const auto component', '    return true;\n\n  const auto component'),
    'the way up is a title': ('items[i]->IsParentFolder() || ', ''),
    'what is hidden is shown': (' || CUtil::ExcludeFileOrFolder(items[i]->GetPath(), hidden, nullptr)', ''),
    'a list of the library is asked again': ('items.GetContent().empty() && database.Open()', 'database.Open()'),
    'episodes are parts of one another': ('!scraper || scraper->Content() != ADDON::ContentType::TVSHOWS', 'true'),
    'parts are films': ('        items.Stack();', '        ;'),
    'stacked although it is off': ('component->GetSettings()->GetBool(CSettings::SETTING_MYVIDEOS_STACKVIDEOS) &&', 'true &&'),
    'the library is not asked': ('    CGUIWindowVideoBase::LoadVideoInfo(items, database);\n', ''),
    'the order of the disk': ('    items.Sort(sort.sortBy, state->GetSortOrder(), sort.sortAttributes);\n', ''),
    'the names of files for folders': ('(item->IsFolder() ? folders : files)', 'files'),
    'names that were ready are changed': ('if (!item->IsLabelPreformatted())', 'if (true)'),
    'a film is one more folder': ('tag.m_type == MediaTypeMovie && ', 'false && '),
    'a film without its file': (' && !tag.m_strFileNameAndPath.empty()', ''),
    'a season is a film': ('else if (tag.m_type == MediaTypeMovie &&', 'else if ('),
    'a series is one more folder': ('if (tag.m_type == MediaTypeTvShow)', 'if (false)'),
    'a title that the library does not have': ('      if (tag.m_iDbId <= 0)\n        continue;\n', ''),
}


def run(tree, edit=None):
    source = (tree / SOURCE).read_text(encoding='utf-8')
    if edit:
        if source.count(edit[0]) != 1:
            raise ValueError(f'expected once: {edit[0]!r}')
        source = source.replace(*edit)
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        (work / 'folder.inc').write_text(re.sub(r'^#include ".*"$', '', source, flags=re.M), encoding='utf-8')
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-w' if edit else '-Werror', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-I', work, Path(__file__).resolve().with_name('home_folder.cpp'), '-o', work / 'folder'],
                       check=True)
        return subprocess.run([work / 'folder'], capture_output=edit is not None).returncode


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve()
    code = run(root)
    if code or '--quick' in sys.argv:
        sys.exit(code)
    missed = [name for name, edit in CHANGES.items() if not run(root, edit)]
    for name in missed:
        print('NOT SEEN: ' + name)
    print(f'Changes caught: {len(CHANGES) - len(missed)}/{len(CHANGES)}')
    sys.exit(1 if missed else 0)
