#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Changes of the code of Home and its search that home_pins, home_sources, home_rows, home_first and home_video_row must catch.

Each mutant is one edit of a copy. A mutant that no longer applies is out of date, and stops the run.
"""

from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import home_first  # noqa: E402
import home_pins  # noqa: E402
import home_rows  # noqa: E402
import home_sources  # noqa: E402
import home_video_row  # noqa: E402

TEXT = 'interfaces/generic/ScriptText.cpp'
NOTES = 'windows/HomeNotes.h'
SOURCES = 'windows/HomeSources.cpp'
HOME_WINDOW = 'windows/GUIWindowHome.h'
HOME_ACTIONS = 'windows/GUIWindowHome.cpp'
EDITOR = 'windows/HomeEditor.cpp'
PINS = 'windows/HomePins.h'
CATALOGUE = 'windows/HomeCatalogue.h'
SHELVES = 'windows/HomeShelves.cpp'
SHELVES_H = 'windows/HomeShelves.h'
CHOOSER = 'windows/GUIWindowHadesRows.cpp'
PAGE = 'windows/GUIWindowHadesSearch.cpp'
NEXT = 'windows/HomeNext.h'
FIRST_ROWS = 'windows/HomeRows.h'
FOLD = 'utils/FoldText.cpp'
PLUGIN = 'filesystem/PluginDirectory.cpp'
PROVIDER = 'guilib/listproviders/DirectoryProvider.cpp'
BUILTINS = 'interfaces/builtins/GUIBuiltins.cpp'

HOME = (
    ('the question for a shape that was there', HOME_ACTIONS, 'std::exchange(m_shapeSeen, shape) == shape || ', ''),
    ('the question for a shape that has no wide menus', HOME_ACTIONS, ' ||\n      SideOfScreen() == 0)', ')'),
    ('the question for menus that are wide', HOME_ACTIONS, '!CanFillScreen() || ScopeEnabled() ||', '!CanFillScreen() ||'),
    ('the question in another skin', HOME_ACTIONS, '!CanFillScreen() || ', ''),
    ('the question in any window', HOME_ACTIONS,
     '      CServiceBroker::GetGUI()->GetWindowManager().GetActiveWindow() != WINDOW_SETTINGS_SYSTEM ||\n', ''),
    ('wide menus for a no', HOME_ACTIONS, '!= DialogResponse::CHOICE_YES', '== DialogResponse::CHOICE_CANCELLED'),
    ('wide menus once the window is opened again', HOME_ACTIONS,
     '            CGUIMessage(GUI_MSG_NOTIFY_ALL, 0, 0, GUI_MSG_WINDOW_RESIZE)', '            CGUIMessage(GUI_MSG_NOTIFY_ALL, 0, 0, 0)'),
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
    ('asked again after a setting of the skin', HOME_WINDOW, '    if (!m_loadsAgain)\n      m_answers.clear();', '    m_answers.clear();'),
    ('answers kept without the skin', HOME_WINDOW, '    if (!m_loadsAgain)\n      m_answers.clear();', ''),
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
    ('the keyboard over the last searches', PAGE, 'm_ask = RecentSearches(profile).empty();', 'm_ask = true;'),
    ('a page that waits for a press to write', PAGE, 'm_ask = RecentSearches(profile).empty();', 'm_ask = false;'),
    ('nothing found while it is still looked for', PAGE, '!m_here && m_results.empty() ? "1"', 'm_results.empty() ? "1"'),
    ('looking, once there are rows', PAGE, 'm_here && m_results.empty() ? "1" : "");\n  SetProperty("Hades.Search.Nothing"',
     'm_here ? "1" : "");\n  SetProperty("Hades.Search.Nothing"'),
    ('late rows that bring the add-ons again', PAGE, 'late ? 0 : MAX_ADDONS', 'MAX_ADDONS'),
    ('late rows that take the focus', PAGE, '    if (m_results[i].late && i)\n      return;\n', ''),
    ('a row of the library that stays when it is empty', PAGE, 'return result.listed ? "none" : "loading";', 'return "loading";'),
    ('a row of the library that goes while it is read', PAGE, 'return result.listed ? "none" : "loading";', 'return "none";'),
    ('up from the first row that stays there', PAGE, '  if (by < 0)\n    SET_CONTROL_FOCUS(ID_WORDS, 0);\n', ''),
    ('down to what is not seen', PAGE, 'if (control && control->IsVisible())\n    {', 'if (control)\n    {'),
    ('an add-on more that forgets the words', PAGE, 'const std::string words = m_words; // the same', 'const std::string words; // the same'),
    ('the keyboard without the phone', PAGE, 'if (OpenPhone() && IsActive()', 'if (IsActive() && OpenPhone() && false'),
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
    ('nothing in a page that is opened by its name', PAGE, 'if (m_profile < 0 && (m_profile = ActiveProfile()) >= 0)', 'if (false)'),
    ('a keyboard over the last searches', PAGE, '    m_ask = RecentSearches(m_profile).empty();\n', '    m_ask = true;\n'),
    ('results of a locked profile', PAGE,
     'void CGUIWindowHadesSearch::FrameMove()\n{\n'
     '  if (m_profile >= 0 && ActiveProfile() != m_profile)\n    Clear();\n',
     'void CGUIWindowHadesSearch::FrameMove()\n{\n'),
    # Which folders of the user are offered, and by which name
    ('an add-on as a folder of videos', SOURCES, '"plugin", "script"', '"script", "script"'),
    ('a source on a server left out', SOURCES, 'return colon != std::string::npos && colon > 0 &&', 'return path.starts_with("smb://") &&'),
    ('a source named by its address with no name', SOURCES, 'name.erase(0, server + 3);', 'return name;'),
    ('a long address cut before its folder is found', SOURCES, 'FolderName(share.strName)', 'FolderName(PlainText(share.strName))'),
)

BACK = (
    ('results forgotten by opening one', PAGE, '(!m_back && OpensResult(nextWindowID))', '(!m_back && GoesToVideo(nextWindowID))'),
    ('results forgotten by the settings of the skin', PAGE, 'WINDOW_SETTINGS_MYGAMES, WINDOW_SKIN_SETTINGS,', 'WINDOW_SETTINGS_MYGAMES,'),
    ('results forgotten by the add-ons', PAGE, 'WINDOW_SKIN_SETTINGS,    WINDOW_ADDON_BROWSER,', 'WINDOW_SKIN_SETTINGS,'),
    ('results kept by going back', PAGE, '(!m_back && OpensResult(nextWindowID))', 'OpensResult(nextWindowID)'),
    ('back once, and no result is kept again', PAGE, '  m_back = false;\n  return done;\n', '  return done;\n'),
    ('results forgotten at the end of an animation', PAGE, 'nextWindow ? nextWindow == window\n', 'true ? nextWindow == window\n'),
    ('the last rows with the ids of others', PAGE, '(row < FIRST_ROWS ? 0 : MORE_ROWS)', '0'),
    ('one row more of the first hundred', PAGE, 'row < FIRST_ROWS ?', 'row <= FIRST_ROWS ?'),
)

WORDS = (
    ('a path that goes up', NOTES, 'path.find("/../") != std::string_view::npos || path.ends_with("/..")', 'false'),
    ('live TV as a folder', NOTES, '"newtag",     "pvr"}', '"newtag",     ""}'),
    ('the music of the library', NOTES, 'return path.substr(colon + 3).starts_with("video");', 'return true;'),
    ('a protocol in capitals', NOTES, 'TEXT::Lower(std::string(path.substr(0, colon)))', 'std::string(path.substr(0, colon))'),
    ('a line break in an address', NOTES, 'std::ranges::any_of(path, [](unsigned char c) { return c < 0x20 || c == 0x7f; }) ||', ''),
    ('an entry that is a folder of Kodi', NOTES, 'return kind != Kind::ACTION && parent.empty() && answer.empty() && IsOwnFolder(url);',
     'return IsOwnFolder(url);'),
    ('one answers for all the folders', NOTES, 'return id.empty() ? url : id;', 'return id;'),
    ('a folder of Kodi in the menu', SOURCES, 'if (where == Where::OWN && PluginId(url).empty())', 'if (false)'),
    ('a folder that is locked', SOURCES, '(!own && !IsFolderOf(target, path)) || !Unlocked(target)',
     '!own && (!IsFolderOf(target, path) || !Unlocked(target))'),
    ('one on Home that is locked', SOURCES, '(!own && !IsFolderOf(target, note.url)) ||\n          !Unlocked(target)',
     '(!own && (!IsFolderOf(target, note.url) ||\n          !Unlocked(target)))'),
    ('no playlists, and a row for them', SOURCES, ' &&\n      !playlists.IsEmpty())', ')'),
    ('a search in a folder of Kodi', EDITOR, 'source.kind == Source::Kind::FAVOURITE && !PluginId(source.url).empty() &&',
     'source.kind == Source::Kind::FAVOURITE &&'),
    ('a search among its folders', EDITOR, 'place == Place::SEARCH || VIDEO::IsFilmOfVersions(item)', 'VIDEO::IsFilmOfVersions(item)'),
    ('the versions of a film', EDITOR, 'place == Place::SEARCH || VIDEO::IsFilmOfVersions(item)', 'place == Place::SEARCH'),
    ('the words go with the file of the page', 'windows/GUIWindowHadesSearch.h',
     'OnWindowUnload() override { Release(); }', 'OnWindowUnload() override { Clear(); }'),
    ('the search closed by another shape', PAGE, 'nextWindowID == GetID() || (!m_back', '(!m_back'),
    ('rows that stay without their lists', 'windows/GUIWindowHadesSearch.h', 'OnWindowUnload() override { Release(); }',
     'OnWindowUnload() override {}'),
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
    ('a disk is an add-on', CATALOGUE, 'whole || (own && ', 'whole || (false && '),
    ('an add-on is a disk', CATALOGUE, 'whole || (own && ', 'whole || (true && '),
    ('the folders of a disk are titles', CATALOGUE, '(own && (entry.plays || TypeOf(entry) != Content::NOTHING))', 'own'),
    ('a series of a disk is a folder', CATALOGUE, '(own && (entry.plays || TypeOf(entry) != Content::NOTHING))', '(own && entry.plays)'),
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
    ('files read where there are no rows', SHELVES, 'pins && (pins->HasRows() || !ClassicHome() || HasSectionRows(profile))', 'pins'),
    ('an add-on asked by passing over a section', SHELVES, 'now - m_opened < SETTLE', 'false'),
    ('rows loaded while a film plays', SHELVES, 'now - m_opened < SETTLE || Playing() ||', 'now - m_opened < SETTLE ||'),
    ('more add-ons at a time', SHELVES, 'MAX_LOADING = 2', 'MAX_LOADING = 12'),
    ('rows that nobody is near', SHELVES, 'ROWS_AHEAD = 2', 'ROWS_AHEAD = 12'),
    ('an add-on asked for two rows at once', SHELVES, 'return other->asked && Owner(', 'return false && Owner('),
    ('an add-on that goes on once Home is left', SHELVES, '    shelf->asked.reset();\n    shelf->pressed = false;\n',
     '    shelf->pressed = false;\n'),
    ('a question over Home', TEXT, '  if (!item || !item->m_background)\n    return false;\n  if (asks)',
     '  if (true)\n    return false;\n  if (asks)'),
    # What is seen of it
    ('a failure taken for a question', SHELVES, '  else if (state == Asked::State::FAILED || (', '  else if ((' ),
    ('nothing believed at once', SHELVES, '(state == Asked::State::EMPTY && had && !shelf.failures)', 'false'),
    ('asked again without a pause', SHELVES, 'return now >= shelf.retry;', 'return true;'),
    ('a minute for each row of an add-on that does not answer', SHELVES, 'if (shelf.asked->TimedOut())', 'if (false)'),
    ('the others still waiting once it answers', SHELVES, 'if (other->failures && Owner(', 'if (false && Owner('),
    ('the same titles shown again', SHELVES, 'if (first || !had || packed.empty()', 'if (true'),
    ('the titles of a copy that stay without their menu', SHELVES, 'if (first || !had || ', 'if (!had || '),
    ('a question said to be a failure', SHELVES, 'shelf.calls = state != Asked::State::EMPTY;', 'shelf.calls = false;'),
    ('marks as they were before the film', SHELVES, '      shelf->renew = true;\n', '      ;\n'),
    ('asked again after any trip', SHELVES, 'GoesToVideo(nextWindow) ? ', 'true ? '),
    ('a row with nothing in it among others', SHELVES, 'return alone ? "empty" : "hidden";', 'return "empty";'),
    ('addresses that do not work any more', SHELVES, ' || packed.empty()', ''),
    ('rows after two with nothing in them', SHELVES, ' && !IsEmpty(*shelf) && ++ahead', ' && ++ahead'),
    ('the question answered in one section only', SHELVES, 'else if (left && shelf->library.empty() && shelf->titles.items.empty()',
     'else if (false && shelf->titles.items.empty()'),
    ('titles without the marks of Hades', SHELVES, 'database.GetPlayCounts(url, items);', ';'),
    ('genres that open the same folder', SHELVES, '(!tiles || heard->catalogue.shown.size() > limit)', 'true'),
    ('all the titles of an add-on', SHELVES, 'if (chosen.Size() < static_cast<int>(limit))', 'if (true)'),
    # Add-ons that go, places and focus
    ('an add-on that is back and nobody sees', SHELVES, '(m_away && m_away->Changed())', 'false'),
    ('a row without a place in the skin', SHELVES, '      m_needsPlaces = true;', '      ;'),
    ('the rows of a locked profile', SHELVES, '  if (ActiveProfile() != m_profile)\n', '  if (false)\n'),
    ('focus on a button that is not there', SHELVES, '!m_focus && IsOfRow(focused) &&', 'false &&'),
    ('focus lost with its row', SHELVES, 'if (m_shelves.empty() || !IsOfRow(control))', 'if (!Find(control))'),
    # Held on the main menu
    ('nothing when the menu is held', HOME_ACTIONS, 'action.GetID() == ACTION_CONTEXT_MENU && m_shelves.IsMenuOfRows()', 'false'),
    ('held where there are no rows', SHELVES, ' && !OpenSection().empty();', ';'),
    ('held on a card too', SHELVES, 'return m_window.GetFocusedControlID() == ID_MENU && ', 'return '),
    ('held on one section, on the row of another', SHELVES, 'return row->section == section && row->slot == 1;', 'return row->slot == 1;'),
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
     '  if (other.where != it->where &&\n      (!ClassicHome() || !(OnFirstPage(other.where) && OnFirstPage(it->where))))\n', '  if (false)\n'),
    ('back to the first line once one is taken off', CHOOSER, '      if (m_rows.size() > 1)\n        m_key', '      if (false)\n        m_key'),
    ('the focus on nothing when an add-on fails', CHOOSER, 'items.IsEmpty() && button ? 3 : 0', 'items.IsEmpty() && button ? 0 : 0'),
    ('one row past another add-on', CHOOSER, 'if (mine != its)', 'if (false)'),
    ('the page of another profile', CHOOSER, 'if (m_profile < 0 || m_profile != ActiveProfile())\n', 'if (m_profile < 0)\n'),
)

AGAIN = (
    ('the choice closed by another shape', CHOOSER, ' && nextWindowID != GetID()', ''),
    ('what somebody else was choosing', CHOOSER, '  if (m_profile != ActiveProfile())\n    Clear();\n', ''),
    ('a choice that stays with its profile gone', CHOOSER, 'message.GetParam1() == GUI_MSG_WINDOW_RESET && !IsActive()', 'false'),
    ('a new one first behind the one that was', SHELVES, '          selected = 0; // nobody chose', '          selected = -1; // nobody chose'),
    ('the card that was chosen lost without the focus', SHELVES, '        else if (list->GetSelectedItem() == 0)\n', '        else\n'),
    ('what goes on held by the old first card', SHELVES, '(gone || (!focused &&', '(gone || (false &&'),
    ('the chosen card of the library lost', SHELVES, '(!focused && PathOf(list->GetListItem(selected, INFOFLAG_LISTITEM_ABSOLUTE)) ==\n                                shelf.front)', '(!focused)'),
    ('the one with the focus lost', SHELVES, '(gone || (!focused &&', '(gone || (true &&'),
    ('what follows not looked for after a video', SHELVES, 'const bool gone = !m_played.empty()', 'const bool gone = false && !m_played.empty()'),
    ('the first card after any video', SHELVES, ' && !Has(*list, m_played);', ';'),
    ('the video told as gone each time', SHELVES_H, '    m_touched = true;\n    m_played.clear();\n', '    m_touched = true;\n'),
    ('an add-on that starts with Kodi', SHELVES, 'Playing() ||\n      (m_section == FIRST && !m_touched))', 'Playing())'),
    ('a next episode looked for as Kodi starts', SHELVES, 'm_section != FIRST || !m_touched || m_copies', 'm_section != FIRST || m_copies'),
    ('a section that waits for a key', SHELVES, '(m_section == FIRST && !m_touched)', '!m_touched'),
    ('Home that waits again after a window', SHELVES, '  m_next.reset();\n  m_touched = true;\n', '  m_next.reset();\n'),
)

FIRST = (
    ('the first episode of those marked together', NEXT, '(!last || it->played >= last->played))', '(!last || it->played > last->played))'),
    ('a special as the last one seen', NEXT, 'if (it->seen && it->season > 0 &&', 'if (it->seen &&'),
    ('an episode already seen as the next one', NEXT, ' && (!it->seen || it->partWay))\n', ')\n'),
    ('the next one before the one left half way', NEXT, '(!last || !next || part->played >= last->played || next->partWay)',
     '(!last || !next)'),
    ('a series put where a new episode arrived long ago', NEXT, 'next->added > last->played', 'true'),
    ('a finished series', NEXT, '    else if (next)\n', '    else if (last && (next = last))\n'),
    ('the oldest first', NEXT, 'std::ranges::stable_sort(all, std::ranges::greater{}, &Going::when);',
     'std::ranges::stable_sort(all, {}, &Going::when);'),
    ('a folder as the next episode', NEXT, 'if (list[i].plays && !list[i].other && list', 'if (!list[i].other && list'),
    ('any later episode as the next one', NEXT, '          (!best || place(list[i]) < place(list[*best])))\n', '          true)\n'),
    ('the next by its place, with numbers that say that there is none', NEXT,
     'if (best || std::ranges::any_of(list, [](const Listing& entry) { return entry.episode > 0; }))', 'if (best)'),
    ('the next of one that is there twice', NEXT, ' || std::ranges::count(list, true, &Listing::same) != 1)', ')'),
    ('trailers', NEXT, '(episode ? 60.0 : 600.0)', '60.0'),
    ('a mark that is taken for that of a video that its add-on plays', NEXT, '  if (known && partWay)', '  if (partWay)'),
    ('an episode that was seen, forgotten', NEXT, 'return episode ? Became::SEEN : Became::GONE;', 'return Became::GONE;'),
    ('the next episode, gone as it has no mark', NEXT, 'return left && known ? Became::GONE', 'return known ? Became::GONE'),
    ('a video that its add-on plays, gone as it has no mark', NEXT, 'return left && known ? Became::GONE', 'return left ? Became::GONE'),
    ('back in the row by itself', NEXT, 'all[i].touched > all[i].hidden', 'all[i].when > all[i].hidden'),
    ('a title twice', NEXT, 'return all[other].title == all[i].title;', 'return other == i;'),
    ('a year is old from today', NEXT, 'const auto newest = last == whens.end() ? std::nullopt : DayOf(*last);',
     'const auto newest = DayOf(now);'),
    ('the last one of a clock that was wrong', NEXT, 'return when <= now; });', 'return !when.empty(); });'),
    ('a week is long ago', NEXT, '*newest - *day > days', '*newest - *day > 7'),
    ('nothing is long ago', NEXT, '*newest - *day > days', '*newest - *day > 100000'),
    ('half a year to the day is old', NEXT, '*newest - *day > days', '*newest - *day >= days'),
    ('for ever is not for ever', NEXT, '  if (days <= 0)\n    return whens.size();\n', ''),
    ('a poster of an episode without its words', CATALOGUE, 'return usual == Look::LANDSCAPE ? Look::WORDED : usual;', 'return Look::POSTER;'),
    ('the words of an episode under a film', CATALOGUE, 'return usual == Look::LANDSCAPE ? Look::WORDED : usual;', 'return Look::WORDED;'),
    ('pictures for the names of folders', CATALOGUE, 'if (shape == Shape::USUAL || usual == Look::TILES)', 'if (shape == Shape::USUAL)'),
    ('the pictures of a row that there cannot be', FIRST_ROWS, '    if (!IsLibraryRow(id) && !IsKey(id))\n      return;\n', ''),
    ('pictures with two shapes', FIRST_ROWS, '    std::erase_if(m_rows, [id](const auto& row) { return row.first == id; });\n', ''),
    ('the shape that it has anyway, kept', FIRST_ROWS, 'if (shape != Shape::USUAL && ', 'if ('),
    ('shapes without an end', FIRST_ROWS, 'if (shape != Shape::USUAL && m_rows.size() < MAX)', 'if (shape != Shape::USUAL)'),
    ('the shape of a row of the library goes with it', FIRST_ROWS, 'return !IsLibraryRow(row.first) && !wanted(row.first);', 'return !wanted(row.first);'),
    ('one without a date is old', NEXT, 'return day && *newest', 'return !day || *newest'),
    ('the next one is of another series', NEXT, 'if (list[i].plays && !list[i].other && ', 'if (list[i].plays && '),
    ('and so by its place', NEXT, 'next == list.end() || next->other ?', 'next == list.end() ?'),
    ('no end of the row', NEXT, 'if (chosen.size() < limit && ', 'if (\n'),
    ('rows chosen that are the usual ones again', FIRST_ROWS, '    if (setting.starts_with(START) && setting.size() <= MAX_SETTING)\n',
     '    if (setting.size() > START.size() && setting.starts_with(START) && setting.size() <= MAX_SETTING)\n'),
    ('a row of an add-on that is not there', FIRST_ROWS, 'std::ranges::find(keys, id) != keys.end()', 'true'),
    ('a new row of an add-on at the end', FIRST_ROWS, '        if (!rows[i].library || rows[i].id == LIBRARY_ROWS.front().id)\n', ''),
    ('a row that would cut the setting', FIRST_ROWS, "c <= 0x20 || c == ',' || c >= 0x7f", 'c <= 0x20 || c >= 0x7f'),
    ('a row of the library twice', FIRST_ROWS, 'Count() >= MAX || Find(row.id) < Count() ||', 'Count() >= MAX ||'),
    ('what goes on in the second place', FIRST_ROWS, 'std::rotate(m_rows.begin(), m_rows.end() - 1, m_rows.end());', ';'),
    ('two spaces for two signs', FOLD, "if (!folded.empty() && folded.back() != L' ')", 'if (!folded.empty())'),
    ('an accent of its own', FOLD, '    if (IsMark(c))\n      continue;\n', ''),
    ('letters of the keyboard of Japan', FOLD, '  if (c >= 0xFF01 && c <= 0xFF5E)\n', '  if (false)\n'),
    ('words inside a word', FOLD, "if (at == 0 || name[at - 1] == L' ' || name[at] >= 0x0E00)", 'if (true)'),
    ('a title in Japanese only by its beginning', FOLD, ' || name[at] >= 0x0E00)', ')'),
    ('one word of two', FOLD, '      return Match::NONE;\n    rest', '      break;\n    rest'),
)

SECTIONS = (
    ('a setting of another version', FIRST_ROWS, 'if (!setting.starts_with(START) || setting.size() > MAX_SETTING)\n      return {};\n    setting.remove_prefix(START.size());\n    const auto start',
     'if (setting.size() < 4)\n      return {};\n    setting.remove_prefix(START.size());\n    const auto start'),
    ('a row of the user anywhere', FIRST_ROWS, '(rows.IsBuiltIn(token) || std::ranges::find(keys, token) != keys.end())', 'true'),
    ('a row of a section twice', FIRST_ROWS, 'if (rows.Find(token) == rows.Count() &&', 'if ('),
    ('the rows of a section that it does not know at the top', FIRST_ROWS, 'at = rows.PutAt(at, row.name) + 1;', 'at = rows.PutAt(at, row.name);'),
    ('a new row of the user before the last', FIRST_ROWS, '      if (!rows.IsBuiltIn(rows[i]))\n        at = i + 1;\n', ''),
    ('two new ones the other way round', FIRST_ROWS, '      if (rows.PutAt(at, key) == at)\n        ++at;\n', '      rows.PutAt(at, key);\n'),
    ('the usual order is written', FIRST_ROWS, 'if (m_rows != Read({}, m_section, keys).m_rows)', 'if (true)'),
    ('the order of the others is lost', FIRST_ROWS, 'std::string part(Part(setting, row.section));', 'std::string part;'),
    ('a section that ends the same', FIRST_ROWS, 'part.starts_with(start))\n        return part.substr(start.size());', 'part.find(start) != std::string_view::npos)\n        return part.substr(part.find(start) + start.size());'),
    ('the order of the sections over the one of somebody else', SOURCES, ' || current->sections != before.sections)', ')'),
    ('the order of the sections is not kept', SOURCES, '  if (after.sections != before.sections)\n', '  if (false)\n'),
    ('rows of a library that has nothing', SOURCES, '  if (where != Where::VIDEOS &&\n', '  if (false &&\n'),
    ('rows of a section that is not in the menu', SOURCES, '  if (skin->GetBool(skin->TranslateBool(NoEntry(where))))\n    return Shown::NOTHING;\n', ''),
    ('a row that was taken away', SOURCES, 'return !setting.empty() && skin->GetBool(skin->TranslateBool(setting)) ? Shown::TAKEN_AWAY', 'return false ? Shown::TAKEN_AWAY'),
    ('the rows of the videos can be taken away', SOURCES, '  return row.section == SectionOf(Where::VIDEOS)\n             ? std::string{}', '  return false\n             ? std::string{}'),
    ('the order of the sections only with rows of the user', SHELVES, '!ClassicHome() || HasSectionRows(profile))', '!ClassicHome())'),
    ('a place to spare at the end', SHELVES, '    at = at == rows.end() ? at : at + 1;\n', '    at = rows.end();\n'),
    ('no place to spare in the order', SHELVES, 'for (size_t place = count + 1; places != m_places.end() && place <= places->second; ++place)', 'for (size_t place = count + 1; false; ++place)'),
    ('a title over the categories that are first', SHELVES, 'top == m_tops.end() || top->second == section + ".categories" ? "" : "1"', '"1"'),
    ('no title over the others', SHELVES, 'top == m_tops.end() || top->second == section + ".categories" ? "" : "1"', '""'),
    ('a row that is not there is the first', SHELVES, 'if (row ? IsShown(*row) == Shown::YES : placed.slot > 0)', 'if (row || placed.slot > 0)'),
    ('the file is read again for the usual order', SHELVES, 'return entry.second == usual;', 'return false;'),
    ('the order of another profile', SHELVES, '  m_order.clear();\n  m_tops.clear();\n', ''),
    ('the page opens at its top', SHELVES, '      return top->second;\n', '      return {};\n'),
    ('the file is not read again', HOME_WINDOW, 'CGUIWindow::NeedLoad() || m_shelves.NeedsOrder()', 'CGUIWindow::NeedLoad()'),
    ('an order that changes on Home waits', SOURCES, 'if (m_shelves.NeedsPlaces() || m_shelves.NeedsOrder() || reflow)', 'if (m_shelves.NeedsPlaces() || reflow)'),
    ('rows that are not on Home are listed', CHOOSER, '  std::erase_if(m_rows, std::not_fn(IsListed));\n', ''),
    ('a row that was taken away is not offered', CHOOSER, 'if (IsShown(row) == Shown::TAKEN_AWAY)', 'if (false)'),
    ('a row that is there is offered', CHOOSER, 'if (IsShown(row) == Shown::TAKEN_AWAY)', 'if (IsShown(row) != Shown::NOTHING)'),
    ('the rows that are offered without their section', CHOOSER, '    if (place != offered)\n', '    if (items.IsEmpty())\n'),
    ('two of the user change places only there', CHOOSER, '    if (!it->IsBuiltIn() && !other.IsBuiltIn())\n      config.pins.Swap(it->pin, other.pin);\n', ''),
    ('a row of the videos with a key to take it away', CHOOSER, '  if (!setting.empty())\n    labels.push_back(Text(1210));\n', '  labels.push_back(Text(1210));\n'),
    ('the focus goes to the top', CHOOSER, '      m_key = NameOf(m_config, it + 1 != m_rows.end() ? *(it + 1) : *(it - 1));\n', '      m_key.clear();\n'),
    ('only with rows of the user', CHOOSER, '{ return !SettingOf(row).empty() && IsShown(row) == Shown::YES; }', '{ return false && IsShown(row) == Shown::YES; }'),
    ('the videos alone are reason enough', CHOOSER, '{ return !SettingOf(row).empty() && IsShown(row) == Shown::YES; }', '{ return IsShown(row) == Shown::YES; }'),
)

PAGE_ROWS = (
    ('a copy of a folder of Kodi', SHELVES, '  if (PluginId(url).empty())\n    return;\n  CServiceBroker', '  CServiceBroker'),
    ('a copy of one is read', SHELVES, 'if (PluginId(url).empty() || text.empty()', 'if (text.empty()'),
    ('one folder at a time', SHELVES,
     '[&addon](const auto& other)\n                            { return other->asked && Owner(other->source.url) == addon; }',
     '[&shelf](const auto& other)\n                            { return other->asked && PluginId(other->source.url) == PluginId(shelf->source.url); }'),
    ('a folder that is called an add-on', SHELVES, 'PluginId(shelf->source.url).empty() ? 1040 : 66009', '66009'),
    ('add-ons inside a folder', CHOOSER, '(folder.IsOwn() ? !IsOwnFolder(url) : PluginId(url).empty())',
     '(!IsOwnFolder(url) && PluginId(url).empty())'),
    ('folders beside a film are not offered', SHELVES, 'const bool title = own ? TypeOf(entries[i]) != Content::NOTHING', 'const bool title = false ? false'),
    ('a series is offered as a folder', SHELVES, 'const bool title = own ? TypeOf(entries[i]) != Content::NOTHING', 'const bool title = own ? false'),
    ('a folder of a disk does not open', 'windows/GUIWindowHadesRows.h', 'IsMenu() || (IsOwn() && !children.empty())', 'IsMenu()'),
    ('its folders are forgotten', CHOOSER, 'if (folder.IsMenu() || folder.IsOwn() || root)', 'if (folder.IsMenu() || root)'),
    ('a source twice', CHOOSER, 'std::ranges::find(m_addons, source.key, &Source::key) == m_addons.end()', 'true'),
    ('a folder that is only offered', CHOOSER, 'if (source.kind != Source::Kind::FAVOURITE)\n', 'if (source.kind == Source::Kind::ADDON)\n'),
    ('the first page before the library answers', SHELVES, 'm_shown ? "rows" : listed ? "nothing" : ""',
     'something ? "rows" : "nothing"'),
    ('an invitation while an add-on is asked', SHELVES, 'something = something || !IsEmpty(*shelf);',
     'something = something || shelf->filled;'),
    ('a card of another row for one without a title', SHELVES, '  if (row && !item && m_hero)\n    return;', '  if (false)\n    return;'),
    ('the first title that answers', SHELVES, 'if (m_section != FIRST || !m_shown)', 'if (m_section != FIRST)'),
    ('a list of the library that is not looked at again', SHELVES, '  list->UpdateListProvider();\n', ''),
    ('the picture behind each card that goes by', SHELVES, '(!m_scene || now - m_heroSince >= SCENE_DELAY)', '(true)'),
    ('logotypes of titles that are written', SHELVES, 'list && skin && !skin->GetBool(skin->TranslateBool("hades_text_titles"))',
     'list && skin'),
    ('no logotype ahead', SHELVES, 'for (const int beside : {1, -1, 2})', 'for (const int beside : {9})'),
    ('words that wait', SHELVES, '    bind(ID_HERO, item);\n', '    if (m_scene)\n      bind(ID_HERO, m_scene);\n'),
    ('the top on the button of the whole folder', SHELVES, 'file && !IsMore(*file) &&', 'file &&'),
    ('the top on a shortcut', SHELVES, ' && shelf->library != "shortcuts" ? item', ' ? item'),
    ('the first row each time that the focus is in the menu', SHELVES,
     '          (shelf->library.empty() ? shelf->source.key : shelf->library) == m_heroRow)\n        item',
     '          false)\n        item'),
    ('two series at a time', SHELVES, '  if (m_next)\n  {\n    if (m_next->Done())\n      m_next.reset();\n    return;\n  }\n', ''),
    ('the next episode while something plays', SHELVES, ' < SETTLE || Playing())\n    return;\n  auto finished',
     ' < SETTLE)\n    return;\n  auto finished'),
    ('a folder that could not be read is one without more', SHELVES, '  else\n    NotFoundNow(m_finished);\n',
     '  else\n    FoundNext(m_finished, nullptr);\n'),
    ('a folder read for nobody', SHELVES, 'NextEpisode::~NextEpisode()\n{\n  m_request->wanted = false;\n', 'NextEpisode::~NextEpisode()\n{\n'),
    ('the episodes of another series with the rest', SHELVES, ' ||\n                                    KODI::UTILS::Fold(tag.m_strShowTitle) == show))\n',
     ' ||\n                                    true))\n'),
    ('a folder of episodes as one of them', SHELVES, '      if (!item->IsFolder() && item->IsPlugin() && item->HasVideoInfoTag())',
     '      if (item->IsPlugin() && item->HasVideoInfoTag())'),
    ('an episode without its number', SHELVES, 'tag.m_iEpisode >= 0 && (tag', '(tag'),
    ('the folder of the episodes read for nobody', SHELVES, 'Episodes::~Episodes()\n{\n  m_request->wanted = false;\n', 'Episodes::~Episodes()\n{\n'),
    ('the titles behind a code', SHELVES, '    Set("Hades.Home.first.Shows", ClassicHome() ? "" : "off");\n', ''),
    ('no way to what was left long ago', SHELVES, 'LibraryRowPath(shelf.library), MAX_TITLES, true);',
     'LibraryRowPath(shelf.library), MAX_TITLES, shelf.library != CONTINUE);'),
    ('the rows of the library on the page of before', SOURCES, 'return !skin || skin->GetBool(skin->TranslateBool("hades_classic_home"));', 'return false;'),
    ('the order of the first page by that of the add-ons', CHOOSER, 'if (it->where == Where::ROW && !ClassicHome())', 'if (false)'),
    ('the shape of a row that Home never saw', CHOOSER, 'home                  ? home->UsualLook(name)', 'home                  ? std::make_optional(Look::POSTER)'),
    ('a choice that is the usual one is kept', CHOOSER, '(wide ? Look::LANDSCAPE : Look::POSTER) ? Shape::USUAL', '(wide ? Look::LANDSCAPE : Look::POSTER) && false ? Shape::USUAL'),
    ('the other shape than what is said', CHOOSER, 'add(look == Look::LANDSCAPE ? 66502 : 66503, Edit::SHAPE);', 'add(look == Look::LANDSCAPE ? 66503 : 66502, Edit::SHAPE);'),
    ('the days are not written', CHOOSER, '  settings->Save();\n', ''),
    ('the days of now are not shown', CHOOSER, 'if (options[i].value == setting->GetValue())', 'if (false)'),
    ('a shape that is left behind', SOURCES, '  shapes.Keep([&after](const std::string& key) { return after.pins.Find(key) < after.pins.Count(); });\n', ''),
    ('the shape over that of somebody else', SOURCES, ' ||\n      current->shapes != before.shapes ||', ' ||'),
    ('the shape is not written', SOURCES, 'if (const auto text = shapes.Save(); text != before.shapes)', 'if (const auto text = shapes.Save(); false)'),
    ('a shape that waits for the next visit', SHELVES, ' || shelf->shape != shape)\n', ')\n'),
    ('titles in the list of before', SHELVES, '  const int id = Id(shelf.section, shelf.slot, Part(shelf.Shown()));\n  if (shelf.list && shelf.list != id)', '  const int id = Id(shelf.section, shelf.slot, Part(shelf.titles.look));\n  if (shelf.list && shelf.list != id)'),
    ('the same for one of the library', SHELVES, '  const int id = Id(shelf.section, shelf.slot, Part(shelf.Shown()));\n  auto* list = List(id);', '  const int id = Id(shelf.section, shelf.slot, Part(shelf.titles.look));\n  auto* list = List(id);'),
    ('no way back to a list with words', SHELVES, 'constexpr std::array PARTS{1, WORDS + 1, 2, 3, PART_BUTTON};', 'constexpr std::array PARTS{1, 2, 3, PART_BUTTON};'),
    ('a list with words is of no row', SHELVES, '[control = Plain(control)](const auto& shelf)', '[control](const auto& shelf)'),
    ('what nobody listed yet, said to be posters', SHELVES, ' || ((*it)->library.empty() && (*it)->titles.items.empty()))', ')'),
    ('a row offered twice', CHOOSER, 'if (rows.Find(row.id) == rows.Count() &&\n', 'if (\n'),
    ('rows of films without films', CHOOSER, '(row.id == "episodes" ? series : films)', 'true'),
    ('one row more than fit', CHOOSER, 'if (rows.Count() >= MAX_FIRST)', 'if (false)'),
    ('the wrong add-on under those of the library', CHOOSER, '  index -= m_offers.size();\n', ''),
    ('what goes on at the end', CHOOSER, 'id == "continue" ? !rows.AddFirst({chosen, true}) : !rows', '!rows'),
    ('over the change of somebody else on the first page', SOURCES, ' || current->first != before.first ||\n', ' ||\n'),
)

ROW = (
    ('a folder asked of an add-on', PROVIDER, 'KODI::HOME::IsOwnFolder(m_url)', 'false'),
    ('a list whole in a row', PROVIDER, 'limit = std::min(limit, items.GetProperty("node.row").asInteger32());', ''),
    ('an add-on says how many', PROVIDER, 'if (!m_request && m_sort.sortBy == SortBy::NONE && items', 'if (m_sort.sortBy == SortBy::NONE && items'),
    ('so many of another order', PROVIDER, 'if (!m_request && m_sort.sortBy == SortBy::NONE && items', 'if (!m_request && items'),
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
    ('a suggestion that is opened as a folder', PROVIDER,
     '  if (KODI::HOME::IsToUse(*targetItem))\n    return KODI::HOME::Use(*targetItem);\n', ''),
    ('a series without its page', PROVIDER, 'if (KODI::HOME::OpenPage(*targetItem))', 'if (false)'),
    ('a click that nobody notes', PROVIDER,
     '      return false;\n  }\n  KODI::HOME::Launched(*targetItem, m_currentUrl);\n'
     '  if (KODI::HOME::IsContinue(*targetItem))\n    return GoOn(targetItem);\n\n  const CExecString',
     '      return false;\n  }\n'
     '  if (KODI::HOME::IsContinue(*targetItem))\n    return GoOn(targetItem);\n\n  const CExecString'),
    ('a play key that nobody notes', PROVIDER,
     '  KODI::HOME::Launched(*targetItem, m_currentUrl);\n'
     '  if (KODI::HOME::IsContinue(*targetItem))\n    return GoOn(targetItem);\n\n  // video play',
     '  if (KODI::HOME::IsContinue(*targetItem))\n    return GoOn(targetItem);\n\n  // video play'),
    ('a play key that asks again', PROVIDER,
     '  if (KODI::HOME::IsContinue(*targetItem))\n    return GoOn(targetItem);\n\n  // video play',
     '  // video play'),
    ('a click that asks again', PROVIDER,
     '  if (KODI::HOME::IsContinue(*targetItem))\n    return GoOn(targetItem);\n\n  const CExecString',
     '  const CExecString'),
    ('what goes on, from the beginning', PROVIDER,
     'CExecString{"PlayMedia", *item, "resume"}', 'CExecString{"PlayMedia", *item, ""}'),
    ('what plays, begun again', PROVIDER, 'if (player->IsPlayingVideo() && g_application',
     'if (false && g_application'),
    ('any film for the one that plays', PROVIDER,
     'player->IsPlayingVideo() && g_application.CurrentFileItem().IsSamePath(item.get())', 'player->IsPlayingVideo()'),
    ('an add-on that is played and not run', PROVIDER,
     'else if (item->IsPlugin() && item->GetProperty("Continue.Runs").asBoolean())', 'else if (false)'),
    ('a file that is run', PROVIDER,
     'else if (item->IsPlugin() && item->GetProperty("Continue.Runs").asBoolean())',
     'else if (item->GetProperty("Continue.Runs").asBoolean())'),
    ('a page that is not opened from another', BUILTINS, 'else if (activeWindow && iWindow == WINDOW_HADES_PAGE',
     'else if (false && iWindow == WINDOW_HADES_PAGE'),
    ('a page over any window', BUILTINS, ' && activeWindow->GetID() == iWindow &&\n', ' &&\n'),
    ('any window for a page', BUILTINS, 'activeWindow && iWindow == WINDOW_HADES_PAGE && activeWindow->GetID() == iWindow',
     'activeWindow && activeWindow->GetID() == WINDOW_HADES_PAGE'),
)


def caught(root, module, folder, mutant):
    name, file, old, new = mutant
    with tempfile.TemporaryDirectory() as directory:
        try:
            exe = module.build(root / folder, Path(directory), {file: ((old, new),)})
        except subprocess.CalledProcessError:
            return name, None  # (it does not compile: it shows nothing)
        try:
            result = subprocess.run([exe], capture_output=True, timeout=60)
        except subprocess.TimeoutExpired:
            return name, 'it does not end'
    failed = [line for line in result.stderr.decode(errors='replace').splitlines()
              if line.startswith(('Home pins ', 'Home: ', 'Home video row: ', 'Home, first page: '))]
    if result.returncode == 0:
        return name, None
    return name, failed[0] if failed else 'it stops with an error'


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve() / 'xbmc'
    plan = ([(tree, home_pins, 'windows', mutant) for mutant in ORDER] +
            [(tree, home_sources, 'windows', mutant) for mutant in HOME + BACK + WORDS] +
            [(tree, home_rows, 'windows', mutant) for mutant in RISE + SECTIONS + PAGE_ROWS + AGAIN] +
            [(tree, home_first, 'windows', mutant) for mutant in FIRST] +
            [(tree, home_video_row, '', mutant) for mutant in ROW])
    # A change of code that is not there any more is told now, and not when its turn comes.
    gone = [name for root, _, folder, (name, file, old, _) in plan if (root / file).read_text().count(old) != 1]
    if gone:
        sys.exit('Not in the code, or more than once: ' + ', '.join(gone))
    # Each one is told when it ends: what stops this half way does not lose the others.
    results = []
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        for done in as_completed(pool.submit(caught, *task) for task in plan):
            results.append(done.result())
            name, how = results[-1]
            if not how or '-v' in sys.argv:
                print(f'{name}: {how}' if how else f'Not caught: {name}', file=sys.stderr, flush=True)
    missed = [name for name, how in results if not how]
    print(f'Home source mutants caught: {len(results) - len(missed)}/{len(results)}')
    sys.exit(bool(missed))
