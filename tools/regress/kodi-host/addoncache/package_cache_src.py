#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""package_cache_src.py <kodi tree>: where CAddonInstallJob::DoWork() (addons/AddonInstaller.cpp) takes
addons/PackageCacheMark.h, checked in the source (package_cache_test.cpp checks the header itself). A package of the
cache that its repository gave no digest for is installed as it is only when the mark kept for it is the one of this
add-on, version, repository and address and of the file there now; otherwise its row and its file are removed and it
is fetched again, also when the file could not be removed. The package fetched must hold the add-on and version asked
for, before the add-on installed is unloaded, and only then is its mark kept, after the row of whatever was kept under
that file name before. Where the repository gives a digest, nothing changes, and the versions to go back to are still
only the packages whose digest is that of the file. One line per check, "ok: <check>" or "FAIL: <check>: <why>", then
ADDONCACHE-SRC PASSED or ADDONCACHE-SRC FAILED (n). Each mutant of mutants.py that names this check takes one rule out,
and the check of that rule must fail."""
import re
import sys

K = sys.argv[1]
fails = 0


def check(name, ok, why):
    global fails
    if ok:
        print('ok: %s' % name)
    else:
        fails += 1
        print('FAIL: %s: %s' % (name, why))


def read(rel):
    return open('%s/%s' % (K, rel), encoding='utf-8').read()


def body(text, head):
    """the body of the function or block whose head is head: from its { to the } that closes it ('' if none)"""
    i = text.find(head)
    if i < 0:
        return ''
    i = text.index('{', i + len(head))
    depth = 0
    for j in range(i, len(text)):
        if text[j] == '{':
            depth += 1
        elif text[j] == '}':
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
    return ''


def flat(text):
    """the text with each run of white space as one space"""
    return re.sub(r'\s+', ' ', text)


def in_order(text, *parts):
    """each part there once, each after the one before"""
    at = -1
    for part in parts:
        if text.count(part) != 1 or text.find(part) < at:
            return False
        at = text.find(part)
    return True


inst = read('xbmc/addons/AddonInstaller.cpp')
work = body(inst, 'bool CAddonInstallJob::DoWork()')
fwork = flat(work)
DIGEST = 'CUtil::GetFileDigest(package, KODI::UTILITY::CDigest::Type::SHA256)'

check('header-included', '#include "addons/PackageCacheMark.h"\n' in inst,
      'AddonInstaller.cpp does not include addons/PackageCacheMark.h')

# ---- where the repository gives a digest, as Kodi does it
check('digest-path-as-kodi',
      flat('''if (!hash.Empty())
      {
        std::string hashExisting;
        if (db.GetPackageHash(m_addon->ID(), package, hashExisting) && hash.value != hashExisting)
        {
          db.RemovePackage(package);
        }
        if (CFile::Exists(package))
        {
          CFile::Delete(package);
        }
      }''') in fwork and fwork.count('db.AddPackage(m_addon->ID(), package, hash.value);') == 1,
      'the package of a repository that gives a digest is no longer fetched again and checked as Kodi does it')

# ---- what the package is fetched for
check('source-of-the-package',
      'const PACKAGE_CACHE::Source source{m_addon->ID(), m_addon->Version().asString(), '
      'm_repo ? m_repo->ID() : std::string{}, path};' in fwork,
      'the mark is not made of the add-on, its version, its repository and the address it is fetched from')
check('source-is-the-cache', 'const bool sourceIsCache = path == package;' in fwork,
      'a package whose address is the file of the cache itself is not told from a copy in the cache')

# ---- a package of the cache without a digest: its mark, or it is fetched again
reuse = flat(body(work, '      if (hash.Empty() && !sourceIsCache && CFile::Exists(package))\n'))
check('cache-checked-before-use',
      in_order(reuse, 'std::string kept;', 'db.GetPackageHash(m_addon->ID(), package, kept);',
               'if (!PACKAGE_CACHE::MayReuse( kept, source, ' + DIGEST + '))',
               'db.RemovePackage(package);', 'CFile::Delete(package);', 'fetchAgain = true;'),
      'a package of the cache without a digest is installed without its mark compared, or is not fetched again')
check('fetched-again',
      'if ((fetchAgain || !CFile::Exists(package)) && !DownloadPackage(path, packagePath))' in fwork and
      in_order(fwork, 'if (hash.Empty() && !sourceIsCache && CFile::Exists(package))',
               'if ((fetchAgain || !CFile::Exists(package)) && !DownloadPackage(path, packagePath))'),
      'a package whose mark does not match is not fetched again (or is compared after the download)')

# ---- the package fetched is the add-on and version asked for, before the one installed is touched
ident = 'if (temp->ID() != m_addon->ID() || temp->Version() != m_addon->Version())'
check('identity-checked',
      all(fwork.count(op) == 1 for op in ('.Prepare(', '.UnloadAddon(', '.Replace(')) and
      in_order(fwork, 'LoadAddonDescription(archivedFiles[0]->GetPath(), temp))', ident,
               'installFrom = package;', 'if (!InstallDependencies(m_repo))',
               'if (!files.Prepare(installFrom, m_addon->ID()))',
               'auto& manager = CServiceBroker::GetAddonMgr();',
               'const std::string id = m_addon->ID();', 'ADDON::OnPreInstall(m_addon);',
               'if (!manager.UnloadAddon(id))', 'if (!files.Replace() ||',
               '!manager.LoadAddon(id, m_addon->Origin(), m_addon->Version(), &installed))',
               'files.Commit();') and
      in_order(flat(body(work, '      ' + ident + '\n')), 'db.RemovePackage(package);', 'CFile::Delete(package);',
               'ReportInstallError(m_addon->ID(), URIUtils::GetFileName(package));', 'return false;'),
      'a package of another add-on or version is not refused before the add-on installed is unloaded')

# ---- the mark kept, after the check of what the package holds
mark = flat(body(work, '      if (hash.Empty() && !sourceIsCache)\n'))
check('mark-kept',
      in_order(mark, 'db.RemovePackage(package);', 'const std::string mark = PACKAGE_CACHE::Mark( source, ' + DIGEST + ');',
               'if (!mark.empty())', 'db.AddPackage(m_addon->ID(), package, mark);') and
      in_order(fwork, 'if (temp->ID() != m_addon->ID()', 'if (hash.Empty() && !sourceIsCache) {', 'installFrom = package;'),
      'the mark of a package fetched without a digest is not kept, kept before what it holds is checked, or kept '
      'beside the row of what was there before')

# ---- the versions to go back to: still only the packages whose digest is that of the file
info = read('xbmc/addons/gui/GUIDialogAddonInfo.cpp')
check('rollback-by-digest-only', 'if (StringUtils::EqualsNoCase(sha256, hash) && !version.empty())' in info,
      'the versions to go back to are no longer only the packages whose digest is that of the file')

check('cmake-lists', re.search(r'^\s+PackageCacheMark\.h$', read('xbmc/addons/CMakeLists.txt'), re.M) is not None,
      'PackageCacheMark.h is not in the headers of its folder')

print('ADDONCACHE-SRC PASSED' if fails == 0 else 'ADDONCACHE-SRC FAILED (%d)' % fails)
sys.exit(0 if fails == 0 else 1)
