# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Extract the update path, without package downloads or user interface code.

With 'clients' as a third argument, the cache of the game clients and the list it is filled from.
With 'install', the installation of an add-on with all that it needs, for install_test.cpp."""

from pathlib import Path
import re
import sys


def method(text, signature):
    if text.count(signature) != 1:
        raise ValueError(signature)
    start = text.index(signature)
    return text[start:text.index('\n}', start) + 2]


REPLACEMENT = (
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
    'void CAddonMgr::RejectAddon(',
    'void CAddonMgr::FinishAddonChange(',
    'std::optional<AddonDisabledReason> CAddonMgr::GetDisabledReason(',
    'bool CAddonMgr::UnloadAddon(',
    'void CAddonMgr::OnPostUnInstall(',
    'bool CAddonMgr::LoadAddon(')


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
        # What the next start does with these folders is in install_test.cpp
        start, undo = folders.index('CFilesystemInstaller::CFilesystemInstaller()'), folders.index('bool CFilesystemInstaller::Undo(')
        out.write(folders[start:undo] + folders[folders.index('bool CFilesystemInstaller::UnInstallFromFilesystem('):])
    with (output / 'replacement.inc').open('w', encoding='utf-8') as out:
        for signature in REPLACEMENT:
            print(method(manager, signature), file=out)
        # Its namespace, without the declarations: the test has its own add-on in place of IAddon
        transaction = (base / 'AddonInstallTransaction.h').read_text(encoding='utf-8')
        out.write('namespace ADDON\n{\n' + transaction[transaction.index('class CAddonInstallTransaction\n{'):])
        transaction = (base / 'AddonInstallTransaction.cpp').read_text(encoding='utf-8')
        out.write(transaction[transaction.index('namespace ADDON\n'):])
        # Leave profile data, favorites, repositories and UI notifications to Kodi.
        body = method(installer, 'bool CAddonUnInstallJob::DoWork()')
        start = body.index('  CServiceBroker::GetAddonMgr().OnPostUnInstall(')
        out.write(body[:body.index('  ClearFavourites();')])
        out.write(body[start:body.index('  CAddonDatabase database;', start)])
        out.write('  return true;\n}\n')
        print(method(installer, 'std::vector<std::string> CAddonInstaller::RemoveOrphanedDepsRecursively()'), file=out)


def install(tree, output):
    """The installer with real folders: headers for install_world.h, and the functions of the job and the manager"""
    base = tree / 'xbmc/addons'
    own = ('AddonDependencies', 'AddonInstallTransaction', 'AddonInstallJournal', 'FilesystemInstaller')
    includes = set()
    for name in own:
        for kind in ('.h', '.cpp'):
            includes |= set(re.findall(r'^#include "(.+)"$', (base / (name + kind)).read_text(encoding='utf-8'), re.M))
    for name in includes:
        path = output / 'stubs' / name
        path.parent.mkdir(parents=True, exist_ok=True)
        real = base / Path(name).name
        path.write_text('#include "{}"\n'.format(real if real.stem in own else 'install_world.h'), encoding='utf-8')
    manager = (base / 'AddonManager.cpp').read_text(encoding='utf-8')
    installer = (base / 'AddonInstaller.cpp').read_text(encoding='utf-8')
    repos = (base / 'AddonRepos.cpp').read_text(encoding='utf-8')
    with (output / 'install.inc').open('w', encoding='utf-8') as out:
        start = installer.index('class CReservation\n')
        print(installer[start:installer.index('\n};', start) + 3], file=out)
        for signature in (
                'CAddonInstaller::Reservation CAddonInstaller::ReserveDependencies(',
                'void CAddonInstaller::ReleaseDependencies(',
                'bool CAddonInstaller::TakeBack(',
                'void CAddonInstaller::RemoveJob(',
                'bool CAddonInstallJob::DoWork()',
                'bool CAddonInstallJob::IsInstalled() const',
                'bool CAddonInstallJob::FindDependencies(',
                'void CAddonInstallJob::ReportPackageError(',
                'std::string CAddonInstallJob::GetParentRepoId()'):
            print(method(installer, signature), file=out)
        for signature in (
                'bool CAddonRepos::GetLatestVersionByMap(',
                'bool CAddonRepos::FindDependency(',
                'bool CAddonRepos::FindDependencyByParentRepo('):
            print(method(repos, signature), file=out)
        for signature in REPLACEMENT + (
                'static void ResolveDependencies(',
                'bool CAddonMgr::EnableAddon(',
                'bool CAddonMgr::EnableSingle(',
                'bool CAddonMgr::DisableAddon(',
                'bool CAddonMgr::UpdateDisabledReason(',
                'bool CAddonMgr::CanAddonBeDisabled(',
                'bool CAddonMgr::IsSystemAddon(',
                'bool CAddonMgr::IsRequiredSystemAddon(',
                'bool CAddonMgr::IsOptionalSystemAddon(',
                'bool CAddonMgr::IsCompatible(const std::shared_ptr<const IAddon>& addon)',
                'void CAddonMgr::SortByDependencies('):
            if 'GetAddonsInternal' not in signature and 'OnPostUnInstall' not in signature \
                    and 'FindAddon(' not in signature:
                print(method(manager, signature), file=out)


if __name__ == '__main__':
    {'': main, 'clients': clients, 'install': install}[''.join(sys.argv[3:])](*map(Path, sys.argv[1:3]))
