#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Changes of the code of Home and its search that home_pins, home_sources, home_rows and home_video_row must catch.

Each mutant is one edit of a copy. A mutant that no longer applies is out of date, and stops the run.
"""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import home_pins  # noqa: E402
import home_rows  # noqa: E402
import home_sources  # noqa: E402
import home_video_row  # noqa: E402

TEXT = 'interfaces/generic/ScriptText.cpp'
NOTES = 'windows/HomeNotes.h'
SOURCES = 'windows/HomeSources.cpp'
EDITOR = 'windows/HomeEditor.cpp'
PINS = 'windows/HomePins.h'
CATALOGUE = 'windows/HomeCatalogue.h'
SHELVES = 'windows/HomeShelves.cpp'
CHOOSER = 'windows/GUIWindowHadesRows.cpp'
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
    ('a folder of an add-on that is gone', EDITOR,
     'return FindSource(Sources(config.notes), note.url) != nullptr;', 'return true;'),
    ('a folder that asks not found', EDITOR, 'if (listing && listing->request->text->Asked())', 'if (false)'),
    ('a folder that asks offered as a row', EDITOR, 'list == (where == Where::SEARCH)', 'false'),
    ('the place that fits its titles not proposed', EDITOR, 'if (where == proposed)', 'if (false)'),
    ('an entry of the menu that stays hidden', SOURCES, 'skin->SetBool(setting, false);', ';'),
    ('titles that were seen and are not kept', EDITOR,
     '      if (state == Asked::State::READY)\n        KeepTitles(url, titles);\n', ''),
    ('the same name taken for a change', EDITOR, ' || name == shown)', ')'),
    ('titles offered as searches', EDITOR, 'item.GetVideoInfoTag()->m_type.empty()', 'true'),
    ('a question before there is no room', EDITOR,
     '    if ((place == Place::HOME || IsAction(item)) && !HasRoom(config, url, Where::SEARCH))\n', '    if (false)\n'),
    ('no room for what has a place', SOURCES, 'if (index == config.pins.Count() && index >= Pins::MAX_PINS)',
     'if (config.pins.Count() >= Pins::MAX_PINS)'),
    ('a section without end', SOURCES, 'return rows < MAX_ROWS && (', 'return ('),
    ('no room taken for a full disk', EDITOR, '      if (room)\n        Notify(', '      if (true)\n        Notify('),
    ('the lock of the settings', EDITOR,
     ' ||\n      !g_passwordManager.CheckMenuLock(WINDOW_SETTINGS_MENU))', ')'),
    ('the page of the rows behind no lock', SOURCES,
     '    if (g_passwordManager.CheckMenuLock(WINDOW_SETTINGS_MENU))\n      if (auto* page', '    if (true)\n      if (auto* page'),
    ('the page of the rows in a skin without it', CHOOSER, ' || !skin->HasSkinFile(SKIN_FILE) ||', ' ||'),
    ('what is on screen lost with a change of the order', SOURCES,
     '  if (!m_sourcePosition || !pins || position > pins->Count())', '  if (true)'),
    ('a row of a section on the first page', SOURCES, 'std::make_optional(pins->FirstPage())', 'pins'),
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

ORDER = (
    ('a letter that is no place', PINS, '"srqmtvo"', '"srqmtvoz"'),
    ('the same folder twice', PINS, ' ||\n        Find(pin.key) != Count())', ')'),
    ('more than there is room for', PINS, 'if (Count() >= MAX_PINS || ', 'if ('),
    ('in another place, before the others', PINS, 'm_items.push_back(std::move(pin));',
     'm_items.insert(m_items.begin(), std::move(pin));'),
    ('rows of a section on the first page', PINS, '[](const Pin& pin) { return OnFirstPage(pin.where); });',
     '[](const Pin&) { return true; });'),
    ('a folder that changes its place with itself', PINS, ' || b >= Count() || a == b)', ' || b >= Count())'),
    ('sections taken for empty', PINS, 'return !OnFirstPage(pin.where);', 'return false;'),
)

RISE = (
    # What a folder is
    ('what is kept on top taken for a title', CATALOGUE, '    if (entry.apart)\n      return false;\n', ''),
    ('a menu with a film taken for a list of films', CATALOGUE, 'if (titles == 0 || titles < folders.size())',
     'if (titles == 0)'),
    ('a list that one film changes', CATALOGUE, 'told > 0 && count * 10 >= told * 9', 'told > 0 && count == told'),
    ('episodes as posters', CATALOGUE, 'catalogue.content != Content::EPISODES &&', ''),
    ('what the list says of itself not heard', CATALOGUE, 'listed == "movies" ||', 'listed == "" ||'),
    ('what says nothing among titles that do', CATALOGUE, 'return typed * 2 <= looks && (', 'return ('),
    ('a poster shown lying down', SHELVES, 'IsUpright(*items[static_cast<int>(shown.front())])', 'false'),
    # The copy
    ('a copy that runs something else', SHELVES, 'path.size() > MAX_ADDRESS || PluginId(path) != addon', 'false'),
    ('a key of elsewhere in the copy', SHELVES,
     'item->GetPath().size() > MAX_ADDRESS || PluginId(item->GetPath()) != addon', 'false'),
    ('a copy larger than a row', SHELVES, ' || packed["items"].size() > MAX_TILES)', ')'),
    ('a copy of another version', SHELVES, 'packed["version"].asInteger32() != COPY_VERSION || ', ''),
    ('a letter cut in two', SHELVES, '(static_cast<unsigned char>(text[size]) & 0xC0) == 0x80', 'false'),
    ('copies that nobody deletes', SHELVES, ' && !keys.contains(name))', ' && false)'),
    ('a file of somebody else deleted', SHELVES, 'name.size() == Pins::KEY_SIZE &&\n', ''),
    ('a copy in the folder of another profile', SHELVES, '{ WriteCopy(folder, url, titles); }',
     '{ WriteCopy(CopiesFolder(), url, titles); }'),
    # When an add-on is asked
    ('files read where there are no rows', SHELVES, 'pins && pins->HasRows() ?', 'pins ?'),
    ('an add-on asked by passing over a section', SHELVES, 'now - m_opened < SETTLE', 'false'),
    ('rows loaded while a film plays', SHELVES, ' || Playing())', ')'),
    ('more add-ons at a time', SHELVES, 'MAX_LOADING = 2', 'MAX_LOADING = 12'),
    ('rows that nobody is near', SHELVES, 'ROWS_AHEAD = 2', 'ROWS_AHEAD = 12'),
    ('an add-on asked for two rows at once', SHELVES, 'return other->asked && PluginId(', 'return false && PluginId('),
    ('an add-on that goes on once Home is left', SHELVES, '    shelf->asked.reset();\n    shelf->pressed = false;\n',
     '    shelf->pressed = false;\n'),
    ('a question over Home', TEXT, '  if (!item || !item->m_background)\n    return false;\n  if (asks)',
     '  if (true)\n    return false;\n  if (asks)'),
    # What is seen of it
    ('a failure taken for a question', SHELVES, '  else if (state == Asked::State::FAILED || (', '  else if ((' ),
    ('nothing believed at once', SHELVES, '(state == Asked::State::EMPTY && had && !shelf.failures)', 'false'),
    ('asked again without a pause', SHELVES, 'return now >= shelf.retry;', 'return true;'),
    ('a minute for each row of an add-on that does not answer', SHELVES, 'if (shelf.asked->TimedOut())', 'if (false)'),
    ('the others still waiting once it answers', SHELVES, 'if (other->failures && PluginId(', 'if (false && PluginId('),
    ('the same titles shown again', SHELVES, 'if (first || !had || packed.empty()', 'if (true'),
    ('the titles of a copy that stay without their menu', SHELVES, 'if (first || !had || ', 'if (!had || '),
    ('a question said to be a failure', SHELVES, 'shelf.calls = state != Asked::State::EMPTY;', 'shelf.calls = false;'),
    ('marks as they were before the film', SHELVES, '      shelf->renew = true;\n', '      ;\n'),
    ('asked again after any trip', SHELVES, 'GoesToVideo(nextWindow) ? ', 'true ? '),
    ('a row with nothing in it among others', SHELVES, 'return alone ? "empty" : "hidden";', 'return "empty";'),
    ('addresses that do not work any more', SHELVES, ' || packed.empty()', ''),
    ('rows after two with nothing in them', SHELVES, ' && !IsEmpty(*shelf) && ++ahead', ' && ++ahead'),
    ('the question answered in one section only', SHELVES, 'else if (left && shelf->titles.items.empty()', 'else if (false && shelf->titles.items.empty()'),
    ('titles without the marks of Hades', SHELVES, 'database.GetPlayCounts(url, items);', ';'),
    ('genres that open the same folder', SHELVES, '(!tiles || heard->catalogue.shown.size() > limit)', 'true'),
    ('all the titles of an add-on', SHELVES, 'if (chosen.Size() < static_cast<int>(limit))', 'if (true)'),
    # Add-ons that go, places and focus
    ('an add-on that is back and nobody sees', SHELVES, '(m_away && m_away->Changed())', 'false'),
    ('a row without a place in the skin', SHELVES, '      m_needsPlaces = true;', '      ;'),
    ('the rows of a locked profile', SHELVES, '  if (ActiveProfile() != m_profile)\n', '  if (false)\n'),
    ('focus on a button that is not there', SHELVES, '!m_focus && IsOfRow(focused) &&', 'false &&'),
    ('focus lost with its row', SHELVES, 'if (m_shelves.empty() || !IsOfRow(control))', 'if (!Find(control))'),
    # The page where they are chosen
    ('two folders of an add-on at once', CHOOSER, 'if (busy || !next)', 'if (!next)'),
    ('half of what was chosen', CHOOSER, '    if (!where)\n      return false;\n', '    if (!where)\n      continue;\n'),
    ('genres away from their films', CHOOSER, 'if (place && same)', 'if (false)'),
    ('a place for all that is not of all', CHOOSER, 'same = same && (!place || *place == its);', ';'),
    ('a question for each list', CHOOSER, 'folder.parent && folder.parent != m_root.get() ? folder.parent : &folder;', '&folder;'),
    ('a single row without its place first', CHOOSER, 'Guess(*first).value_or(', 'std::optional<Where>{}.value_or('),
    ('a search among the rows', CHOOSER, 'folder->state == Asked::State::WORDS ? std::make_optional(Where::SEARCH)',
     'false ? std::make_optional(Where::SEARCH)'),
    ('a search told as a row', CHOOSER, 'searches ? 66022', 'false ? 66022'),
    ('changes lost on the way back', CHOOSER, '    if (!Changes().empty())\n    {\n', '    if (false)\n    {\n'),
    ('asked only to take it off', CHOOSER, 'if (folder.ticked && !folder.state)', 'if (false)'),
    ('titles seen there and not on Home', CHOOSER, 'KeepTitles(folder->url, folder->titles);', ';'),
    ('to another section by its order', CHOOSER,
     '  if (other.where != it->where && !(OnFirstPage(other.where) && OnFirstPage(it->where)))\n', '  if (false)\n'),
    ('back to the first line once one is taken off', CHOOSER, '      if (m_rows.size() > 1)\n        m_key', '      if (false)\n        m_key'),
    ('the focus on nothing when an add-on fails', CHOOSER, 'items.IsEmpty() && button ? 3 : 0', 'items.IsEmpty() && button ? 0 : 0'),
    ('one row past another add-on', CHOOSER, 'if (mine != its)', 'if (false)'),
    ('the page of another profile', CHOOSER, 'if (m_profile < 0 || m_profile != ActiveProfile())\n', 'if (m_profile < 0)\n'),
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
              if line.startswith(('Home pins ', 'Home: ', 'Home video row: '))]
    if result.returncode == 0:
        return name, None
    return name, failed[0] if failed else 'it stops with an error'


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve() / 'xbmc'
    plan = ([(tree, home_pins, 'windows', mutant) for mutant in ORDER] +
            [(tree, home_sources, 'windows', mutant) for mutant in HOME] +
            [(tree, home_rows, 'windows', mutant) for mutant in RISE] +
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
