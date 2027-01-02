# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""buildlang_gen.py <kodi tree> <folder>: what buildlang_test.cpp compiles of the tree: BuildLanguages.h as it is, over
headers that are all buildlang_world.h, and the functions of the manager, the installer and CLangInfo that use it."""

from pathlib import Path
import re
import sys


def method(text, signature):
    if text.count(signature) != 1:
        raise ValueError(signature)
    start = text.index(signature)
    return text[start:text.index('\n}', start) + 2]


def main(tree, output):
    xbmc = tree / 'xbmc'
    header = (xbmc / 'addons/BuildLanguages.h').read_text(encoding='utf-8')
    for name in re.findall(r'^#include "(.+)"$', header, re.M):
        path = output / 'stubs' / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('#include "buildlang_world.h"\n', encoding='utf-8')
    manager = (xbmc / 'addons/AddonManager.cpp').read_text(encoding='utf-8')
    installer = (xbmc / 'addons/AddonInstaller.cpp').read_text(encoding='utf-8')
    lang = (xbmc / 'LangInfo.cpp').read_text(encoding='utf-8')
    with (output / 'buildlang.inc').open('w', encoding='utf-8') as out:
        for signature in ('bool CAddonMgr::GetInstallableAddons(VECADDONS& addons, AddonType type)',
                          'bool CAddonMgr::UseBuildLanguage(',
                          'bool CAddonMgr::RegisterAddon(const std::string& addonId,',
                          'bool CAddonMgr::FindAddons()',
                          'void CAddonMgr::FinishChange(',
                          'bool CAddonMgr::IsBundledAddon('):
            print(method(manager, signature), file=out)
        # (what follows is the repository, the question and the download)
        modal = method(installer, 'bool CAddonInstaller::InstallModal(')
        print(modal[:modal.index('  // check we have it available')] + '  return AskRepository();\n}', file=out)
        print(method(lang, 'std::string LanguageOfFile('), file=out)
        load = method(lang, 'bool CLangInfo::Load(')
        start = load.index('  std::string strFileName = ')
        print('std::string LangInfoFile(const std::string& strLanguage)\n{\n' +
              load[start:load.index('  CXBMCTinyXML2 xmlDoc;')] + '  return strFileName;\n}', file=out)


if __name__ == '__main__':
    main(*map(Path, sys.argv[1:3]))
