# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# bdpglang_src.py <Kodi tree> (2.0): in the source, the subtitle language given to libbluray with the subtitles set to
# "None" or "Forced only" (BlurayPgLanguage.h, as bdpglang_test.cpp tests it), and libbluray told that only the forced
# lines are wanted: only with those two (the others keep the language given before, the DVD subtitle language of
# SetupPlayerSettings()); the audio language the same as the one
# given to the disc; the audio of the main title with the menus, of the playlist without them; given after the title
# is known and before the disc plays (bd_play(), bd_select_playlist()); told in the log. And the header in the build.
# Prints FAIL lines and BDPGLANG-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(p):
    try:
        return open(os.path.join(K, p), encoding='utf-8').read()
    except OSError:
        need(False, 'cannot read ' + p)
        return ''


def body(src, signature):
    at = src.find(signature)
    return src[at:src.find('\n}\n', at) + 3] if at >= 0 else ''


def ordered(text, *parts):
    at = 0
    for p in parts:
        at = text.find(p, at)
        if at < 0:
            return False
        at += len(p)
    return True


X = 'xbmc/cores/VideoPlayer/DVDInputStreams/'
c = read(X + 'DVDInputStreamBluray.cpp')
h = read(X + 'DVDInputStreamBluray.h')
need('#include "BlurayPgLanguage.h"' in c and 'void ForcedSubtitlesOnly();' in h,
     'DVDInputStreamBluray includes BlurayPgLanguage.h and declares ForcedSubtitlesOnly()')
need(re.search(r'\n                      BlurayPgLanguage\.h\n', read(X + 'CMakeLists.txt')) is not None,
     'the header is in the build (CMakeLists.txt)')

f = body(c, 'void CDVDInputStreamBluray::ForcedSubtitlesOnly()')
need(ordered(f, 'const std::string wanted{', 'CSettings::SETTING_LOCALE_SUBTITLELANGUAGE)};',
             'if (!m_bd || !KODI::BLURAYSUBTITLES::ForcedLinesOnly(wanted))\n    return;'),
     'only with the subtitles set to "None" or "Forced only"')
info = read('xbmc/LangInfo.h')
need('subLanguageNone = "none";' in info and 'subLanguageForcedOnly = "forced_only";' in info,
     'those two settings have the values that ForcedLinesOnly() looks for')
need(ordered(f, '#if defined(BD_HAVE_PG_FORCED_ONLY)', 'bd_set_player_setting(m_bd, BLURAY_PLAYER_SETTING_PG_FORCED_ONLY, 1);',
             '#endif'), 'libbluray is told that only the forced lines are wanted')
setup = body(c, 'void CDVDInputStreamBluray::SetupPlayerSettings()')
need('const std::string audioLang{g_langInfo.GetDVDAudioLanguage().AsIso6392T()};' in f and
     'const std::string audioLang{g_langInfo.GetDVDAudioLanguage().AsIso6392T()};' in setup and
     'bd_set_player_setting_str(m_bd, BLURAY_PLAYER_SETTING_AUDIO_LANG, audioLang.c_str());' in setup,
     'the audio language: the one SetupPlayerSettings() gives the disc')
need(ordered(setup, 'const std::string subtitleLang{g_langInfo.GetDVDSubtitleLanguage().AsIso6392T()};',
             'bd_set_player_setting_str(m_bd, BLURAY_PLAYER_SETTING_PG_LANG, subtitleLang.c_str());'),
     'the other settings: the DVD subtitle language, as before')
need(ordered(f, 'm_navmode ? KODI::BLURAYSUBTITLES::MainTitleAudioLanguages(m_bd)',
             ': KODI::BLURAYSUBTITLES::TitleAudioLanguages(m_titleInfo)',
             'KODI::BLURAYSUBTITLES::LanguageForNone(audioLang, titleAudio)',
             'bd_set_player_setting_str(m_bd, BLURAY_PLAYER_SETTING_PG_LANG, language.c_str());', 'CLog::Log(LOGINFO,'),
     'the main title with the menus, the playlist without them; the language given and told')
op = body(c, 'bool CDVDInputStreamBluray::Open()')
need(op.count('ForcedSubtitlesOnly();') == 1 and c.count('ForcedSubtitlesOnly();') == 1 and
     ordered(op, 'SetupPlayerSettings();', 'm_titleInfo = GetTitleLongest();', 'ForcedSubtitlesOnly();',
             'if (m_navmode)\n  {', 'if(bd_play(m_bd) <= 0)', 'if(!bd_select_playlist(m_bd, m_titleInfo->playlist))'),
     'given once in Open(), after the settings and the title, before the disc plays with or without its menus')

print('BDPGLANG-SRC %s' % ('PASSED' if not fails else 'FAILED (%d)' % len(fails)))
sys.exit(1 if fails else 0)
