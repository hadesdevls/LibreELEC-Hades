#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# chosen_src.py <Kodi tree>: the picture profile chosen by hand for a film (settings/HadesProfilesKodi.cpp) in the
# source, what chosen_test.cpp cannot run: its entry in the video settings of the player (only while a video plays
# with the profiles used and some kept; automatic first, each profile by its name, none last), the film kept by the
# same key as the output chosen for it, the memory written aside and whole, under a lock of its own, the video that
# plays decided again (and a decision of the video thread made meanwhile made again with the choice), what native
# Dolby Vision output read of the profile when it started read again in its render thread by the same readers, the
# label translated, and its strings in English and Spanish.
# Prints FAIL lines and CHOSEN-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)
    else:
        print('ok: ' + text)


def read(rel):
    p = os.path.join(K, rel)
    return open(p, encoding='utf-8').read() if os.path.isfile(p) else ''


def body(text, head):
    # the body of a function whose definition starts with head (to its first closing brace at the start of a line)
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b] if b > 0 else ''


# ---- the entry in the video settings of the player
dlg = read('xbmc/video/dialogs/GUIDialogVideoSettings.cpp')
init = body(dlg, 'void CGUIDialogVideoSettings::InitializeSettings(')
add = body(dlg, 'void CGUIDialogVideoSettings::AddPictureProfile(')
need(re.search(r'#ifdef HAVE_DVBRIDGE\n(?:.*\n)*?  AddDVOutput\(groupVideoStream\);\n  AddPictureProfile\(groupVideoStream\);\n#endif',
               init) is not None and
     re.search(r'if \(!group \|\| !appPlayer \|\| !appPlayer->IsPlayingVideo\(\)\)\n\s*return;', add) is not None and
     'm_pictureProfiles = KODI::SETTINGS::PROFILES::ChoicesInUse(\n      m_pictureProfile, m_pictureProfileGeneration, m_folderProfile);\n  if (m_pictureProfiles.empty())\n    return;'
     in add and 'AddList(group, SETTING_VIDEO_HADES_PICTURE_PROFILE, 60800, SettingLevel::Basic, m_pictureProfile,' in add,
     'the entry is in the video settings of the player, after the output of the video, only while a video plays with '
     'the profiles used and some kept')
a = add.find('GetHadesString(automatic, automatic), PROFILE_AUTOMATIC')
n = add.find('list.emplace_back(label, static_cast<int>(i));')
z = add.find('GetHadesString(60802, 60802), PROFILE_NONE')
need(0 <= a < n < z and 'constexpr int PROFILE_AUTOMATIC = -1;' in dlg and 'constexpr int PROFILE_NONE = -2;' in dlg
     and 'for (size_t i = 0; i < m_pictureProfiles.size(); ++i)' in add and 'const auto& choice = m_pictureProfiles[i];' in add
     and 'return !item.variant.empty();' in add and 'number ? std::to_string(i + 1) + ". " + choice.name : choice.name;' in add
     and 'list, 60800);' in add and add.count('ChoicesInUse(') == 1,
     'one list for the labels and choices, numbered for namesakes, automatic first and none last')
need(0 <= add.find('const int automatic = m_folderProfile ? 60804 : 60801;') < a and
     0 <= add.find('list, 60800);') < add.find('if (m_folderProfile)') <
     add.find('list.front().label = CGUIUtils::GetHadesString(60801, 60801);') <
     add.find('AddList(group, SETTING_VIDEO_HADES_FOLDER_PROFILE, 60803, SettingLevel::Basic, *m_folderProfile,') <
     add.find('list, 60803);'),
     'only an eligible source offers a folder picker with a distinct automatic option')
choose = body(dlg, 'void CGUIDialogVideoSettings::ChoosePictureProfile(')
c, t = choose.find('if (!KODI::SETTINGS::PROFILES::ChooseForFile(chosen, m_pictureProfileGeneration, scope))'), choose.find('DVBRIDGE::PictureProfileChanged();')
need(0 <= c < choose.find('Close();\n    return;', c) < choose.find('m_folderProfile = value;', c) <
     choose.find('m_pictureProfile = value;', c) < t and
     'chosen = Chosen{true, {}};' in choose and
     'chosen = m_pictureProfiles[static_cast<size_t>(value)];' in choose and
     'static_cast<size_t>(value) < m_pictureProfiles.size()' in choose and
     'else if (value != PROFILE_AUTOMATIC)\n    return;' in choose,
     'a choice is kept for the film, by the name of the profile, and native output is told')
need(re.search(r'else if \(settingId == SETTING_VIDEO_HADES_PICTURE_PROFILE\)\n\s*\{\n(?:.*\n){2}\s*ChoosePictureProfile\(value, KODI::SETTINGS::PROFILES::Scope::VIDEO\);',
               body(dlg, 'void CGUIDialogVideoSettings::OnSettingChanged(')) is not None,
     'the entry, changed, chooses')

need(re.search(r'else if \(settingId == SETTING_VIDEO_HADES_FOLDER_PROFILE && m_folderProfile\)\n\s*\{\n'
               r'.*\n\s*if \(value != \*m_folderProfile\)\n\s*'
               r'ChoosePictureProfile\(value, KODI::SETTINGS::PROFILES::Scope::FOLDER\);',
               body(dlg, 'void CGUIDialogVideoSettings::OnSettingChanged(')) is not None and
     re.search(r'if \(scope == KODI::SETTINGS::PROFILES::Scope::FOLDER\)\n\s*m_folderProfile = value;\n'
               r'\s*else\n\s*m_pictureProfile = value;', choose) is not None,
     'folder changes update only the folder selection')

# ---- the film: by the key of the output chosen for it
vp = read('xbmc/cores/VideoPlayer/VideoPlayer.cpp')
need(re.search(r'const std::string keptBy = m_film\.identity \? KODI::FILMMEMORY::OutputMemoryKey\(\*m_film\.identity\)\n'
               r'\s*: m_item\.GetPath\(\)\.empty\(\) \? m_item\.GetDynPath\(\)\n\s*: m_item\.GetPath\(\);\n'
               r'  const auto directory = CSpecialProtocol::ProfileDirectory\(\);\n'
               r'  DVBRIDGE::FileOpened\(keptBy, directory\);\n(?:  //.*\n)*'
               r'  const auto pictureFolder =\n(?:.*\n){4}'
               r'  KODI::SETTINGS::PROFILES::FileOpened\(keptBy, directory, pictureFolder\);\n', vp)
     is not None,
     'a film is kept by the same key as the output chosen for it (its path, or what it is)')

need(re.search(r'const auto pictureFolder =\n\s*m_film.identity \? std::string\{\}\n\s*'
               r': KODI::SETTINGS::PROFILES::PictureFolder\(\n\s*m_item.GetPath\(\), m_item.GetDynPath\(\),\n'
               r'\s*m_item.GetProperty\("original_listitem_url"\).asString\(\)\);', vp) is not None,
     'an add-on identity has no folder and the original item participates in eligibility')

# ---- the memory, the decision again
pk = read('xbmc/settings/HadesProfilesKodi.cpp')
options = body(pk, 'std::vector<Chosen> ChoicesInUse(')
need('!settings->GetSetting(SETTING_ON) || !settings->GetBool(SETTING_ON)' in options and
     0 <= options.find('const auto chosen = ChosenForFile(generation);') < options.find('SettingsNow()') and
     'ManualChoices(Saved(*settings, nullptr), chosen.video, VariantOf, current, chosen.folder,' in options and
     'folderRow ? &*folderRow : nullptr' in options and
     'CDigest::Calculate(KODI::UTILITY::CDigest::Type::SHA256, Serialize({profile}))' in
     body(pk, 'std::string VariantOf('),
     'the menu distinguishes rules with the same name using only the selected rule')
opened = body(pk, 'void FileOpened(')
need(re.search(r'KODI::UTILITY::CDigest::Calculate\(\s*KODI::UTILITY::CDigest::Type::SHA256, path\)', opened)
     is not None and 'g_chosenMemory{"hades-picture-profile.txt"};' in pk and
     re.search(r'std::unique_lock memoryLock\(g_memoryLock\);\n\s*g_chosenMemory\.Open\(directory\);\n'
               r'\s*if \(!key.empty\(\) && g_chosenMemory\.Current\(\)\)\n'
               r'\s*chosen = g_chosenMemory\.Find\(key\);', opened)
     is not None and 'g_fileDecided = false;' in opened,
     'the choice is read under its own lock using the film key and the directory selected at open')
storage = read('xbmc/cores/VideoPlayer/FilmChoiceFile.h')
write = storage.partition('  bool Keep(')[2].partition('\n  }\n')[0]
need('const std::string temporary = m_path + ".new";' in write and
     0 <= write.find('file.OpenForWrite(temporary, true)') < write.find('file.Close();')
     < write.find('XFILE::CFile::Rename(temporary, m_path)'),
     'both names stay in the selected folder and the temporary file is closed before replacing the list')
need('g_folderMemory{"hades-picture-folder.txt"};' in pk and
     0 <= opened.find('CDigest::Type::SHA256, folder)') <
     opened.find('std::unique_lock memoryLock(g_memoryLock);') < opened.find('g_folderMemory.Open(directory);') <
     opened.find('folderChoice = g_folderMemory.Find(folderKey);') <
     opened.find('std::unique_lock lock(g_lock);') < opened.find('g_folderKey = std::move(folderKey);'),
     'the separate list uses the whole folder digest, outside the picture lock')
ch = body(pk, 'bool ChooseForFile(')
need('std::unique_lock memoryLock(g_memoryLock);\n    if (!g_chosenMemory.Current())' in ch and
     'if (g_fileDecided && g_kept[0].decision)' in ch and
     re.search(r'    }\n    if \(forFolder\)\n      g_folderMemory\.Keep\(key, chosen\);\n'
               r'    else\n      g_chosenMemory\.Keep\(key, chosen\);\n  }', ch) is not None and
     'if (again)\n    DecideProfile(video, facts, generation);' in ch and
     ch.rstrip().endswith('return generation == g_chosenGeneration && g_fileDirectory == CSpecialProtocol::ProfileDirectory();'),
     'save under the storage lock after releasing the picture lock and reconsider the active video')
dec = body(pk, 'static void DecideProfile(')
need('const int forced = on ? ForcedOf(chosen, profiles, &gone, VariantOf) : -1;' in dec and
     re.search(r'if \(generation != g_chosenGeneration\)\n\s*continue;', dec) is not None and
     re.search(r'if \(g_kept\[1\]\.decision && g_kept\[1\]\.video == video\)\n\s*g_kept\[1\] = \{video, decision, facts\};',
               dec) is not None and
     re.search(r'if \(!g_kept\[0\]\.decision \|\| g_kept\[0\]\.video != video\)\n\s*g_kept\[1\] = std::move\(g_kept\[0\]\);',
               dec) is not None,
     'a video is decided with the profile chosen (only with the profiles used), again where a choice came meanwhile, '
     'and in its place where it is decided again')

# ---- native Dolby Vision output: what it read when it started, read again
ws = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
need(re.search(r'if \(m_outputHandover\.HoldsOutput\(\)\)\n\s*\{\n'
               r'\s*if \(raster\.width != m_dvRaster\.width\)\n\s*return DVBridgeBeginRejected\("[\w-]+"\);\n'
               r'\s*if \(!m_dvBridge \|\| !m_guiCompositing \|\| !m_compositeShader\)\n'
               r'\s*return DVBridgeBeginRejected\("gui-compositing"\);\n(?:\s*//.*\n)*'
               r'\s*if \(m_dvProfileChanged\.exchange\(false\)\)\n\s*DVProfileReread\(\);\n', ws) is not None and
     re.search(r'm_dvProfileChanged = false;\n  DVEngineRead\(\);',
               body(ws, 'void CWinSystemGbmGLESContext::DVNativeOutputBegins(')) is not None,
     'native output reads the profile again in its render thread, with its next frame (and not for a choice made '
     'before it started)')
reread = body(ws, 'void CWinSystemGbmGLESContext::DVProfileReread(')
need('DVProfileEngineRead(SettingsNow(), read);' in reread and
     'CDVEngineSettings::Resolve(read, CDVEngineSettings::Advanced{})' in reread and
     'm_dvBridge->SendTrims(m_dvEngine.trims);' in reread and 'm_dvBridge->SetBlackLift(m_dvEngine.blackLift, m_dvEngine.blackLiftEven);' in reread and
     'm_dvEngine.blackLiftEven = resolved.blackLiftEven;' in reread and
     'm_dvEngine.brighter = resolved.brighter;' in reread and 'm_dvBridge->SetBrighter(m_dvEngine.brighter);' in reread and
     'DVContentMappingRead();' in reread and
     'DVProfileEngineRead(settings, read);' in body(ws, 'void CWinSystemGbmGLESContext::DVEngineRead(') and
     'DVContentMappingRead();' in body(ws, 'void CWinSystemGbmGLESContext::DVNativeOutputBegins('),
     'it reads the trims, the black lifted, brighter than mastered (2.0) and the content mapping v4.0 by the readers '
     'of its start, resolved alike')
# (3.0) the mappings that Hades makes with the video (their curves, trim pass, brighter than mastered and the trades of
# HDR10) are read again too (compare/reread_test.cpp), and kodi.log no longer says that they wait for the next video
choose = body(read('xbmc/settings/HadesProfilesKodi.cpp'), 'bool ChooseForFile(')
need('"Picture profiles: the user chose for this {}: {}; when applicable, each picture takes it "' in choose and
     re.search(r'"from the next one: native Dolby Vision output, and a mapping that Hades set up with the "\s*'
               r'"video \(Dolby Vision as HDR10 or SDR, Low-Latency, HDR10 adapted to the display\), read it "\s*'
               r'"again"', choose) is not None and 'next video' not in choose and 'next video' not in reread,
     'kodi.log says that a mapping set up with the video reads a profile chosen by hand again')
need(body(ws, 'void CWinSystemGbmGLESContext::DVProfileChanged(').split('{', 1)[-1].split() ==
     ['m_dvProfileChanged', '=', 'true;', 'm_profileMappingsChanged', '=', 'true;',
      'm_handChanges.fetch_add(1,', 'std::memory_order_relaxed);'] and
     'window->DVProfileChanged();' in body(ws, 'void DVBRIDGE::PictureProfileChanged('),
     'the GUI only tells it (no work of the render thread in another thread)')

# ---- the label, the strings
need(re.search(r'if \(labelId >= 60800 && labelId <= 60869\)\n\s*return CGUIUtils::GetHadesString\(labelId, labelId\);',
               read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')) is not None,
     'the label is translated in Estuary (the same id)')


def entries(rel):
    return dict((int(a), (b, c)) for a, b, c in re.findall(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$',
                                                       read(rel), re.M))


core = entries('addons/resource.language.en_gb/resources/strings.po')
est = {l: entries(f'addons/skin.estuary/language/resource.language.{l}/strings.po') for l in ('en_gb', 'es_es', 'es_ar', 'es_mx')}
bad = []
for i in (60800, 60801, 60802, 60803, 60804):
    if i not in core or str(i) not in dlg:
        bad.append(f'#{i} core')
    for l, e in est.items():
        if i not in e or e[i][0] != core.get(i, ('',))[0] or (l != 'en_gb' and not e[i][1]):
            bad.append(f'#{i} {l}')
need(not bad, f'its five strings are used, in the core and in Estuary, translated{": " + ", ".join(bad) if bad else ""}')

print('CHOSEN-SRC', 'PASSED' if not fails else f'FAILED ({len(fails)})')
sys.exit(1 if fails else 0)
