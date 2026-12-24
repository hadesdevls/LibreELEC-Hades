# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Extract the update path, without package downloads or user interface code.

With 'clients' as a third argument, the cache of the game clients and the list it is filled from."""

from pathlib import Path
import sys


def method(text, signature):
    if text.count(signature) != 1:
        raise ValueError(signature)
    start = text.index(signature)
    return text[start:text.index('\n}', start) + 2]


def clients(tree, output):
    base = tree / 'xbmc/addons'
    header = (base / 'BinaryAddonCache.h').read_text(encoding='utf-8')
    (output / 'cache_h.inc').write_text(header[header.index('namespace ADDON'):], encoding='utf-8')
    manager = (base / 'AddonManager.cpp').read_text(encoding='utf-8')
    cache = (base / 'BinaryAddonCache.cpp').read_text(encoding='utf-8')
    (output / 'cache.inc').write_text(
        cache[cache.index('namespace ADDON'):] + '\nnamespace ADDON\n{\n' +
        method(manager, 'bool CAddonMgr::GetAddonsInternal(') + '\n} // namespace ADDON\n',
        encoding='utf-8')


def main(tree, output):
    base = tree / 'xbmc/addons'
    manager = (base / 'AddonManager.cpp').read_text(encoding='utf-8')
    installer = (base / 'AddonInstaller.cpp').read_text(encoding='utf-8')
    folders = (base / 'FilesystemInstaller.cpp').read_text(encoding='utf-8')
    with (output / 'folders.inc').open('w', encoding='utf-8') as out:
        out.write(folders[folders.index('CFilesystemInstaller::CFilesystemInstaller()'):])
    with (output / 'replacement.inc').open('w', encoding='utf-8') as out:
        for signature in (
                'bool CAddonMgr::GetAddon(const std::string& str,\n',
                'bool CAddonMgr::GetAddon(const std::string& str, AddonPtr& addon, OnlyEnabled onlyEnabled)',
                'bool CAddonMgr::IsAddonDisabled(const std::string& ID) const',
                'bool CAddonMgr::GetAddonsInternal(',
                'bool CAddonMgr::IsAddonInstalled(const std::string& ID) const',
                'AddonInfoPtr CAddonMgr::GetAddonInfo(',
                'bool CAddonMgr::FindAddon(',
                'bool CAddonMgr::RegisterAddon(',
                'bool CAddonMgr::FindAddons()',
                'void CAddonMgr::FinishChange(',
                'void CAddonMgr::CancelAddonChange(',
                'bool CAddonMgr::UnloadAddon(',
                'void CAddonMgr::OnPostUnInstall(',
                'bool CAddonMgr::LoadAddon('):
            print(method(manager, signature), file=out)
        body = method(installer, 'bool CAddonInstallJob::DoWork()')
        start = body.index('  if (!InstallDependencies(m_repo))')
        end = body.index('  CServiceBroker::GetResourcesComponent().GetLocalizeStrings().LoadAddonStrings(', start)
        out.write('bool CAddonInstallJob::DoWork()\n{\n')
        out.write(body[start:end])
        out.write('  loaded = m_addon;\n  return true;\n}\n')
        # Leave profile data, favorites, repositories and UI notifications to Kodi.
        body = method(installer, 'bool CAddonUnInstallJob::DoWork()')
        start = body.index('  CServiceBroker::GetAddonMgr().OnPostUnInstall(')
        out.write(body[:body.index('  ClearFavourites();')])
        out.write(body[start:body.index('  CAddonDatabase database;', start)])
        out.write('  return true;\n}\n')


if __name__ == '__main__':
    (clients if sys.argv[3:] == ['clients'] else main)(*map(Path, sys.argv[1:3]))
