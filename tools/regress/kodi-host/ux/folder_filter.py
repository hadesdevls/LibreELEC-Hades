#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise media filtering, selection and Back on literal, in-memory folder URLs."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile


def unique(source, pattern, count=1):
    matches = re.findall(pattern, source, flags=re.M | re.S)
    if len(matches) != count:
        raise ValueError(f'Expected {count} matches for {pattern}, found {len(matches)}')
    return '\n'.join(matches) + '\n'


def methods(source, owner, names):
    result = ''
    for name in names.split():
        count = 2 if name == 'GetOption' else 1
        result += unique(source, r'^[\w:&* ]*' + owner + '::' + name + r'\([^{;]*?\n\{.*?^}$',
                         count)
    return result


def prepare(root, work):
    def read(name):
        return (root / name).read_text()

    # Keep the actual URL and history types. Replace their external services only.
    for name in ('URL.h', 'utils/UrlOptions.h', 'filesystem/DirectoryHistory.h'):
        dest = work / name
        dest.parent.mkdir(exist_ok=True)
        dest.write_text(read(name).replace('#include "utils/Variant.h"', ''))

    uri = read('utils/URIUtils.cpp')
    text = read('utils/StringUtils.h')
    strings = unique(text, r'^  template<typename OutputIt>\n  static OutputIt SplitTo\('
                     r'[^{}]*?std::string_view delimiter,[^{}]*?\n  \{.*?^  }$')
    strings += unique(text, r'^  \[\[nodiscard\]\] constexpr static bool isasciidigit\('
                      r'.*?static char ToLowerAscii\(.*?^  }$')
    (work / 'strings.inc').write_text(strings)
    (work / 'encoding.inc').write_text(unique(read('utils/URIUtils.h'),
                                               r'^  static constexpr [^\n]*? RFC1738\{[^\n]+$'))
    url = unique(read('utils/StringUtils.cpp'), r'^std::vector<std::string> StringUtils::Split\('
                 r'[^{}]*?std::string_view delimiter,[^{}]*?\n\{.*?^}$')
    url += methods(read('utils/StringUtils.cpp'), 'StringUtils', 'IsNaturalNumber FindWords')
    url += unique(uri, r'^namespace\n\{\n\nconstexpr std::string_view DecodeURLSpecialChars'
                  r'.*?^} // Unnamed namespace$')
    url += methods(uri, 'URIUtils', 'URLDecode URLEncode IsURL IsDOSPath IsAbsolutePOSIXPath '
                   'HasSlashAtEnd RemoveSlashAtEnd IsProtocol IsVideoDb IsPlugin PathEquals')
    url += methods(read('Util.cpp'), 'CUtil', 'ValidatePath')
    url += re.sub(r'^#include ".*"$', '', read('utils/UrlOptions.cpp'), flags=re.M)
    url += unique(read('URL.cpp'), r'^inline void protectIPv6\(.*?^}$')
    url += methods(read('URL.cpp'), 'CURL', 'CURL Reset Parse SetFileName SetProtocol SetOptions '
                   'SetProtocolOptions GetTranslatedProtocol GetDirectorySeparator Get '
                   'GetWithoutOptions GetWithoutFilename Decode Encode IsProtocolEqual HasOption '
                   'GetOption SetOption RemoveOption IsPlugin HasParentInHostname HasEncodedHostname')
    url += methods(read('filesystem/DirectoryHistory.cpp'), 'CDirectoryHistory',
                   'CPathHistoryItem::GetPath ~CDirectoryHistory AddPath GetParentPath RemoveParentPath')
    (work / 'url.inc').write_text(url)

    media = methods(read('FileItem.cpp'), 'CFileItem', 'GetURL GetCachedURL SetPath IsPlugin')
    media += unique(read('view/GUIViewControl.cpp'),
                    r'^void CGUIViewControl::SetSelectedItem\(const std::string .*?^}$')
    source = read('windows/GUIMediaWindow.cpp')
    if 'bool SameNavigationPath(' in source:
        media += unique(source, r'^bool SameNavigationPath\(.*?^}$')
    media += methods(source, 'CGUIMediaWindow',
                     'UpdateFilterPath GetFilteredItems OnFilterItems GoParentFolder Refresh '
                     'GetStartFolder OnBack OnInitWindow')
    # Only a window initialization can reach OnInitWindow. Deliver the real
    # deferred message through its own case and verify that it is consumed.
    deferred = unique(source, r'^  case GUI_MSG_LIST_MEDIA_DIRECTORY:\n  \{.*?^  }$')
    init = unique(source, r'^  case GUI_MSG_WINDOW_INIT:\n    \{.*?^    }\n    break;$')
    media += ('bool CGUIMediaWindow::Init(const CGUIMessage& message)\n'
              '{\n  switch (message.GetMessage())\n  {\n' + deferred + init +
              '  }\n  OnInitWindow();\n  return true;\n}\n')
    for kind in ('Video', 'Music'):
        owner = 'CGUIWindow' + kind + 'Base'
        media += methods(read(f'{kind.lower()}/windows/{owner[1:]}.cpp'), owner, 'CanContainFilter')
    (work / 'media.inc').write_text(media)
    (work / 'opening.inc').write_text(unique(
        read('windows/GUIMediaWindow.h'), r'^  int64_t m_mediaOpening[^;]+;\n  bool m_listingPending[^;]+;$'))


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        prepare(Path(sys.argv[1]).resolve() / 'xbmc', tmp)
        exe = tmp / 'folder_filter'
        subprocess.run(['g++', '-std=c++20', '-DTARGET_POSIX', '-O1', '-pthread',
                        '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-I', tmp,
                        Path(__file__).resolve().with_suffix('.cpp'), '-o', exe],
                       cwd=tmp, check=True)
        subprocess.run([exe], check=True, timeout=15)
