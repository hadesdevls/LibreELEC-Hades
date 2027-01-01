#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Run the Home row and the regular directory path against a synthetic script host."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile


def extract(source, start, end='}'):
    blocks = re.findall('^' + re.escape(start) + '.*?^' + re.escape(end) + '$',
                        source, re.M | re.S)
    if len(blocks) != 1:
        raise ValueError(f'Expected one definition of {start}, found {len(blocks)}')
    return blocks[0] + '\n'


def declarations(path):
    # Keep the real fields, constructors, and inline cancellation check. The
    # stubs only supply the parts of the GUI interfaces that these methods use.
    return re.sub(r'^#(?:include |pragma once).*$', '', path.read_text(),
                  flags=re.M).replace(' override', '')


def build(root, work, edits={}):
    # Edits are the changes of a mutant (home_sources_mutants.py).
    def read(path):
        text = path.read_text()
        for old, new in edits.get(path.relative_to(root).as_posix(), ()):
            if text.count(old) != 1:
                raise ValueError(f'{path}: expected once: {old!r}')
            text = text.replace(old, new)
        return text

    plugin = root / 'filesystem/PluginDirectory.cpp'
    source = read(plugin)
    methods = (
        'CPluginDirectory::CPluginDirectory()',
        'CPluginDirectory::CPluginDirectory(std::shared_ptr',
        'CPluginDirectory::~CPluginDirectory(',
        'bool CPluginDirectory::IsCancelled(',
        'void CPluginDirectory::OnScriptStarted(',
        'std::chrono::seconds CPluginDirectory::GetExitTime(',
        'bool CPluginDirectory::StartScript(',
        'bool CPluginDirectory::GetDirectory(',
        'bool CPluginDirectory::AddItem(',
        'bool CPluginDirectory::AddItems(',
        'void CPluginDirectory::CancelDirectory(',
        'void CPluginDirectory::SetProperty(',
    )
    for name in ('filesystem/PluginRequest.h', 'interfaces/generic/ScriptText.h',
                 'interfaces/generic/ScriptText.cpp'):
        (work / Path(name).name).write_text(read(root / name))
    (work / 'plugin.inc').write_text(
        declarations(plugin.with_suffix('.h')) + '\nusing namespace XFILE;\n' +
        ''.join(extract(source, name) for name in methods))

    # Use the actual folder constructor and quoting rules on the route to
    # ActivateWindow, including the literal part of the skin label evaluator.
    strings = (root / 'utils/StringUtils.cpp').read_text()
    expression = (root / 'utils/ExecString.cpp').read_text()
    labels = (root / 'guilib/guiinfo/GUIInfoLabel.cpp').read_text()
    (work / 'actions.inc').write_text(
        extract((root / 'utils/URIUtils.cpp').read_text(), 'void URIUtils::AddSlashAtEnd(') +
        extract((root / 'utils/URIUtils.cpp').read_text(), 'bool URIUtils::IsLibraryContent(') +
        extract((root / 'FileItem.cpp').read_text(), 'CFileItem::CFileItem(std::string_view strPath,') +
        extract(strings, 'int StringUtils::Replace(std::string& str, std::string_view') +
        extract(strings, 'std::string StringUtils::Paramify(') +
        extract((root / 'Util.cpp').read_text(), 'void CUtil::SplitParams(') +
        extract(labels, 'CGUIInfoLabel::CInfoPortion::CInfoPortion(') +
        extract(labels, 'std::string CGUIInfoLabel::CInfoPortion::Get(') +
        declarations(root / 'utils/ExecString.h') +
        expression[expression.index('CExecString::CExecString('):] +
        'template<bool Replace>\n' +
        extract(read(root / 'interfaces/builtins/GUIBuiltins.cpp'),
                'static int ActivateWindow('))

    provider = root / 'guilib/listproviders/DirectoryProvider.cpp'
    source = read(provider)
    methods = (
        'CDirectoryProvider::CDirectoryProvider(const TiXmlElement',
        'CDirectoryProvider::CDirectoryProvider(std::string',
        'CDirectoryProvider::CDirectoryProvider(const CDirectoryProvider& other)',
        'CDirectoryProvider::CDirectoryProvider(const CDirectoryProvider& other,',
        'CDirectoryProvider::~CDirectoryProvider(',
        'std::unique_ptr<IListProvider> CDirectoryProvider::Clone(',
        'void CDirectoryProvider::StartDirectoryJob(',
        'bool CDirectoryProvider::Update(',
        'void CDirectoryProvider::Fetch(',
        'void CDirectoryProvider::Reset(',
        'void CDirectoryProvider::OnJobComplete(',
        'void CDirectoryProvider::OnTimeout(',
        'bool CDirectoryProvider::OnEventPublished(',
        'bool CDirectoryProvider::IsUpdating(',
        'bool CDirectoryProvider::UpdateURL(',
        'bool CDirectoryProvider::UpdateSort(',
        'bool CDirectoryProvider::UpdateLimit(',
        'bool CDirectoryProvider::UpdateBrowse(',
        'void CDirectoryProvider::UpdateTarget(',
        'std::string CDirectoryProvider::GetTarget(',
        'bool CDirectoryProvider::OnClick(',
        'bool CDirectoryProvider::OnPlay(',
    )
    (work / 'provider.h').write_text(declarations(provider.with_suffix('.h')))
    (work / 'provider.inc').write_text(
        extract(source, 'class CDirectoryJob : public CJob', '};') +
        (extract(source, 'bool ExecuteVideoRowAction(')
         if 'bool ExecuteVideoRowAction(' in source else '') +
        extract(source, 'bool GoOn(') +
        ''.join(extract(source, name) for name in methods))
    binary = work / 'home_video_row'
    subprocess.run(['g++', '-std=c++20', '-O0' if edits else '-O1', '-pthread', '-Wall', '-Wextra',
                    '-w' if edits else '-Werror',
                    '-Wno-unused-parameter', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', '-I', work,
                    Path(__file__).resolve().with_suffix('.cpp'), '-o', binary],
                   cwd=work, check=True)
    return binary


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as directory:
        exe = build(Path(sys.argv[1]).resolve() / 'xbmc', Path(directory))
        subprocess.run([exe], check=True, timeout=15)
