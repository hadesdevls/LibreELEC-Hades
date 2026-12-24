#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Changes of the code of Home and its search that home_sources and home_video_row must catch.

Each mutant is one edit of a copy. A mutant that no longer applies is out of date, and stops the run.
"""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import home_sources  # noqa: E402
import home_video_row  # noqa: E402

TEXT = 'interfaces/generic/ScriptText.cpp'
NOTES = 'windows/HomeNotes.h'
SOURCES = 'windows/HomeSources.cpp'
EDITOR = 'windows/HomeEditor.cpp'
PAGE = 'windows/GUIWindowHadesSearch.cpp'
PLUGIN = 'filesystem/PluginDirectory.cpp'
PROVIDER = 'guilib/listproviders/DirectoryProvider.cpp'

HOME = (
    ('words for any script of the add-on', TEXT, 'if (other->m_scriptId == scriptId)', 'if (other->m_scriptId)'),
    ('words for the script of another add-on', TEXT, 'if (other->m_addonId != addonId)\n                         continue;',
     ';'),
    ('words in a hidden field', TEXT, 'if (hidden || !first)', 'if (!first)'),
    ('words in a hidden field, behind the user', TEXT, '  if (hidden)\n    return Reply::DECLINED;\n', ''),
    ('words after their time', TEXT, ' && !item->Expired();\n', ';\n'),
    ('words more than once', TEXT, '!std::exchange(item->m_used, true)', 'true'),
    ('words for a later run', TEXT, 'return same || item->Expired();', 'return item->Expired();'),
    ('a keyboard behind the user', TEXT, 'm_background(run == Run::BACKGROUND)', 'm_background(false)'),
    ('a keyboard once the folder is done', TEXT, 'if (m_background && !m_followed)', 'if (false)'),
    ('a finished run that is never forgotten', TEXT, 'if (!item->m_background || item->m_over)',
     'if (!item->m_background)'),
    ('a run that ends for another of its add-on', TEXT, 'if (!item->m_background || item->m_over)', 'if (true)'),
    ('a keyboard for nobody', TEXT, '  m_background = m_used = true;\n', ''),
    ('an offer that nobody withdrew', TEXT, '  if (offered.second.get() == this)\n    offered = {};\n', ''),
    ('a second keyboard to find out', TEXT, '    if (item->m_text)\n      Drop(item.get());\n    else\n',
     '    Drop(item.get());\n    if (false)\n'),
    ('words offered to another address', TEXT, '  if (offered.first != url)\n    return {};\n', ''),
    ('address with options of the protocol', NOTES,
     "url.find('|') != std::string_view::npos ||\n      ", ''),
    ('answer of another add-on', NOTES, 'id.empty() || PluginId(results) != id ||', 'id.empty() ||'),
    ('answer inside a word', NOTES, '(at > 0 && isWord(value[at - 1])) ||', ''),
    ('words that become options', NOTES, 'url += TEXT::EncodeUrl(words);', 'url += words;'),
    ('notes of folders that are gone', NOTES,
     'std::erase_if(m_items, [&wanted](const Note& note) { return !wanted(note.url); });',
     '(void)wanted;'),
    ('an entry without its folder', NOTES,
     "(kind != Kind::ACTION || PluginId(parent) == id) &&", ''),
    ('an add-on started with Home', SOURCES, 'ShowSource(0, false, restore ? &*back : nullptr);',
     'ShowSource(1, false, restore ? &*back : nullptr);'),
    ('no time limit', SOURCES, '  if (ask)\n  {\n    m_request = std::make_shared<CPluginRequest>();\n'
     '    m_request->deadline = m_start + LIMIT;',
     '  if (ask)\n  {\n    m_request = std::make_shared<CPluginRequest>();'),
    ('an add-on that goes on alone', SOURCES, '    m_request->wanted = false;\n', ''),
    ('answers of another profile', SOURCES,
     '  if (m_sourceProfile < 0 || m_sourceProfile != m_answersProfile)\n    m_answers.clear();\n', ''),
    ('an old answer taken for new', SOURCES, ' && Row::Clock::now() - answer->second.time < FRESH',
     ''),
    ('asked every time', SOURCES, 'constexpr auto FRESH = 10min;', 'constexpr auto FRESH = 0min;'),
    ('an empty answer kept', SOURCES, '    m_answers.erase(m_sourceKey);\n  if (state == m_rowState)',
     '    ;\n  if (state == m_rowState)'),
    ('an entry run from another folder', SOURCES,
     '    if (path != source.parent)\n      return;\n', ''),
    ('learned without the words', SOURCES,
     '  else if (!opened->text->Asked())\n    return;\n', ''),
    ('words that were lost taken for none asked', SOURCES, 'opened->text->NeverAsked()', '!opened->text->Asked()'),
    ('a row that asks said to be empty', SOURCES, 'return asks ? State::ASKS : State::EMPTY;', 'return State::EMPTY;'),
    ('a row that asks said to fail', SOURCES, '(asks ? State::ASKS : State::FAILED)', 'State::FAILED'),
    ('a search that finds nothing said to ask', SOURCES, 'text.Asked() && !text.HasText()', 'text.Asked()'),
    ('a large file read whole', 'utils/SmallFile.h', 'length > static_cast<int64_t>(limit)', 'false'),
    ('half of a file', 'utils/SmallFile.h', '    done += static_cast<size_t>(read);', '    break;'),
    ('learned too late', SOURCES, 'Row::Clock::now() >= opened->end || ', ''),
    ('a search that was taken off', SOURCES,
     '  if (!config || !std::ranges::any_of(SearchSources(*config), [&source](const Source& current)\n'
     '                                      { return current.key == source.key; }))',
     '  if (!config)'),
    ('a change over another', SOURCES, 'current->pins.Save() != before.pins.Save() ||', ''),
    ('a file that was not written', SOURCES, '  if (written && XFILE::CFile::Rename(part, path))',
     '  if (XFILE::CFile::Rename(part, path))'),
    ('the last searches of a skin without the page', PAGE, '  if (!skin || !skin->HasSkinFile(SKIN_FILE))\n    return false;\n',
     '  (void)skin;\n'),
    ('a page with nothing to offer', PAGE, 'return !RecentSearches(profile).empty() && Open', 'return Open'),
    ('a search that is not kept', SOURCES, '  KeepSearch(profile, words);\n', ''),
    ('the same search twice', SOURCES,
     '  std::erase_if(searches, [&words](const std::string& other) { return SameWords(other, words); });\n', ''),
    ('another case, another search', SOURCES, '  return wideA == wideB;', '  return a == b;'),
    ('searches without end', SOURCES, '  if (searches.size() > MAX_SEARCHES)\n    searches.resize(MAX_SEARCHES);\n', ''),
    ('words that a list shows in another way', SOURCES, 'profile != ActiveProfile() || PlainText(words) != words)',
     'profile != ActiveProfile())'),
    ('the last searches of a locked profile', SOURCES,
     '  std::vector<std::string> searches;\n  if (profile < 0 || profile != ActiveProfile())\n    return searches;\n',
     '  std::vector<std::string> searches;\n  (void)profile;\n'),
    ('anything that the file says', SOURCES, 'searches.size() < MAX_SEARCHES && PlainText(words) == words &&',
     'searches.size() < MAX_SEARCHES &&'),
    ('focus on a button that went', PAGE, '      SET_CONTROL_FOCUS(ID_WORDS, 0);\n      ForgetSearches', '      ForgetSearches'),
    ('buttons of searches that were forgotten', PAGE, '      ForgetSearches(m_profile);\n      FillSearches();\n',
     '      ForgetSearches(m_profile);\n'),
    ('last searches under the results', PAGE, '    SetProperty("Hades.Search.Start", "");\n', ''),
    ('last searches as they were before the add-on', PAGE, '    if (m_words.empty())\n      Refresh();\n    Fill();\n',
     '    if (!m_words.empty())\n      Fill();\n'),
    ('labels with tags', SOURCES, '  CGUITextLayout::Filter(text);\n', ''),
    ('a name of the skin that is not found', 'windows/HomeSources.cpp', 'CGUIUtils::GetLocalizedString(id)',
     'CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(id)'),
    ('a folder that asks taken for a row', EDITOR, '    if (asks)\n      Select(', '    if (false)\n      Select('),
    ('a folder that asks not found', EDITOR, 'if (asks && search)', 'if (asks && !search)'),
    ('a favourite that asks made a row', EDITOR, '!CanBeRow(profile, source.url, source.label)', 'false'),
    ('a shortcut that asks made a row', EDITOR, 'edit == Pins::Edit::ROW && ', 'false && '),
    ('a folder that asks made a row from its menu', EDITOR, '(row == 0 && !CanBeRow(profile, url, title))', 'false'),
    ('a folder that fails now refused', EDITOR, 'if (!listing->request->text->Asked())',
     'if (!listing->request->text->Asked() && listing->listed)'),
    ('a folder of an add-on that is gone', EDITOR,
     'return FindSource(Sources(config.notes), note.url) != nullptr;', 'return true;'),
    ('titles offered as searches', EDITOR, 'item.GetVideoInfoTag()->m_type.empty()', 'true'),
    ('no way to add once it is full', EDITOR, '  if (!sources.empty())\n    entries.push_back(Text(15019));',
     '  if (pins.Count() < Pins::MAX_PINS && !sources.empty())\n    entries.push_back(Text(15019));'),
    ('a question before there is no room', EDITOR,
     '    if ((place == Place::HOME || IsAction(item)) && !HasRoom(config.pins, url))\n', '    if (false)\n'),
    ('no room for what has a place', EDITOR, ' || pins.Find(Key(url)) < pins.Count();', ';'),
    ('no room taken for a full disk', EDITOR, 'room ? Text(66020) : NoRoom()', 'Text(66020)'),
    ('the lock of the settings', EDITOR,
     ' ||\n      !g_passwordManager.CheckMenuLock(WINDOW_SETTINGS_MENU))', ')'),
    ('no room not said from Home', EDITOR,
     'return Full(profile, saved) ? std::nullopt : AddFolder(', 'return AddFolder('),
    ('what is added from Home not shown', SOURCES, 'ShowSource(add && edited->next', 'ShowSource(false'),
    ('Home asks for another one', SOURCES, 'if (add || !edited->next)', 'if (!edited->next)'),
    ('a search asked for from Home', EDITOR, 'AddFolder(profile, saved, false)', 'AddFolder(profile, saved, true)'),
    ('every row at once', PAGE, 'MAX_LOADING = 2', 'MAX_LOADING = 12'),
    ('rows far from the user', PAGE, 'ROWS_AHEAD = 2', 'ROWS_AHEAD = 12'),
    ('an add-on asked twice at once', PAGE, 'return other.row.Loading() &&', 'return false &&'),
    ('a row that nobody knows how to fill', PAGE, "return !source.answer.empty() && ", "return "),
    ('focus taken from the user', PAGE, 'if (m_moved || ', 'if ('),
    ('a visit taken for a change', SOURCES,
     'typeid(event) == typeid(ADDON::AddonEvents::UnInstalled)))',
     'typeid(event) == typeid(ADDON::AddonEvents::MetadataChanged) ||\n'
     '         typeid(event) == typeid(ADDON::AddonEvents::UnInstalled)))'),
    ('an updated add-on that is not asked again', PAGE, 'result.gone = it == sources.end();', 'result.gone = true;'),
    ('an add-on that never comes back', PAGE, '      if (m_results[i].gone)\n        Renew(i);\n', '      ;\n'),
    ('focus on what is hidden', PAGE, '    KeepFocus();\n', ''),
    ('focus in a hidden group', PAGE, '  while (control && control->IsVisible())\n    control = control->GetParentControl();\n  if (!control)\n',
     '  if (!control || control->IsVisible())\n'),
    ('results left behind', PAGE, '  if (!stays)\n', '  if (false)\n'),
    ('results of a locked profile', PAGE,
     'void CGUIWindowHadesSearch::FrameMove()\n{\n'
     '  if (m_profile >= 0 && ActiveProfile() != m_profile)\n    Clear();\n',
     'void CGUIWindowHadesSearch::FrameMove()\n{\n'),
)

ROW = (
    ('a late answer', PROVIDER, ' &&\n                        m_request->Wanted()\n', '\n'),
    ('a failure that empties the row', PROVIDER,
     '      m_request->state = CPluginRequest::State::FAILED;\n      return false;\n',
     '      m_request->state = CPluginRequest::State::FAILED;\n      return true;\n'),
    ('a full list without its words', PROVIDER,
     '    if (m_request && m_request->text && m_request->text->HasText())\n'
     '      m_currentBrowse = BrowseMode::NEVER;\n', ''),
    ('a row of Home without its full list', PROVIDER, ' && m_request->text->HasText()', ''),
    ('a keyboard over Home', PLUGIN, 'if (m_request && !m_text)', 'if (false)'),
    ('a known answer that asks', PROVIDER, '    if (m_ask && !m_request)\n', '    if (!m_request)\n'),
    ('a row that takes the words of a window', PLUGIN,
     'm_text = m_request ? m_request->text : CScriptText::Take(path);',
     'm_text = CScriptText::Take(path);'),
    ('a disabled add-on', PLUGIN, 'IsCancelled() const\n{\n  return m_cancelled ||',
     'IsCancelled() const\n{\n  return false && m_cancelled &&'),
    ('half a minute for each row', PLUGIN, 'return m_request ? 3s :', 'return m_request ? 30s :'),
)


def caught(root, module, folder, mutant):
    name, file, old, new = mutant
    with tempfile.TemporaryDirectory() as directory:
        exe = module.build(root / folder, Path(directory), {file: ((old, new),)})
        try:
            result = subprocess.run([exe], capture_output=True, timeout=60)
        except subprocess.TimeoutExpired:
            return name, 'it does not end'
    failed = [line for line in result.stderr.decode(errors='replace').splitlines()
              if line.startswith(('Home sources: ', 'Home video row: '))]
    if result.returncode == 0:
        return name, None
    return name, failed[0] if failed else 'it stops with an error'


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve() / 'xbmc'
    plan = ([(tree, home_sources, 'windows', mutant) for mutant in HOME] +
            [(tree, home_video_row, '', mutant) for mutant in ROW])
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        results = list(pool.map(lambda task: caught(*task), plan))
    missed = [name for name, how in results if not how]
    for name in missed:
        print('Not caught:', name, file=sys.stderr)
    if '-v' in sys.argv:
        for name, how in results:
            print(f'{name}: {how}', file=sys.stderr)
    print(f'Home source mutants caught: {len(results) - len(missed)}/{len(results)}')
    sys.exit(bool(missed))
