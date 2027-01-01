// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// bdpglang_test.cpp (2.0): with the subtitles set to "None" (3.1: or "Forced only"), the subtitle language given to libbluray is the language
// of the audio it will play, so that the subtitle stream it chooses is hidden and only its forced lines show
// (BlurayPgLanguage.h). The disc's title information comes from libbluray's own calls (bd_get_titles(),
// bd_get_main_title(), bd_get_title_info(), bd_free_title_info()), given here by a disc of each case; what libbluray
// then chooses is its rule of bluray.c (_update_stream_psr_by_lang(), 1.5.2: lines 413-461), modelled below: the
// first audio stream in the audio language, else the first; the first subtitle stream in the subtitle language,
// else the first, hidden; a subtitle stream in the language of that audio, hidden. Each case must end with:
//  - the corner case: Kodi in Spanish, a disc with English audio only and English and Spanish subtitles: the English
//    stream, hidden (only its forced lines);
//  - the same with Kodi in English over a French disc (the disc of the QEMU pass): the French stream, hidden;
//  - the normal case, audio in Kodi's language (first, or not first): the stream of that language, hidden;
//  - the fallback, the title's first audio stream saying no language ("und", empty) or the title not known: the
//    audio language given (the subtitles of Kodi's language, which this rule of languages alone would show; what
//    hides them there is BLURAY_PLAYER_SETTING_PG_FORCED_ONLY, held to the library itself by bdj/pgforced_test.c);
//  - the main title, not the first title of the disc; the title list read before the main title is asked for; each
//    title information freed;
//  - without the menus, the audio of the playlist that plays.
// Built with -DOLD_RULE, the language given before (the DVD subtitle language of Kodi's own language), which must
// fail. Prints "ok:"/"FAIL:" lines, then "BDPGLANG PASSED|FAILED (<n> failed)".
#include "cores/VideoPlayer/DVDInputStreams/BlurayPgLanguage.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}

// a disc: its titles (the audio and subtitle languages of each one's first play item) and its main title
struct Title
{
  std::vector<std::string> audio;
  std::vector<std::string> pg;
};
struct Disc
{
  std::vector<Title> titles;
  int main = 0;
  bool listRead = false;
  int infos = 0;
} disc;

void SetLang(BLURAY_STREAM_INFO& s, const std::string& lang)
{
  std::memset(s.lang, 0, sizeof(s.lang));
  std::memcpy(s.lang, lang.data(), std::min<size_t>(lang.size(), 3));
}
} // namespace

extern "C"
{
uint32_t bd_get_titles(BLURAY*, uint8_t, uint32_t)
{
  disc.listRead = true;
  return static_cast<uint32_t>(disc.titles.size());
}
int bd_get_main_title(BLURAY*)
{
  // libbluray: "Title list not yet read!"
  return disc.listRead ? disc.main : -1;
}
BLURAY_TITLE_INFO* bd_get_title_info(BLURAY*, uint32_t index, unsigned)
{
  if (index >= disc.titles.size())
    return nullptr;
  const Title& t = disc.titles[index];
  auto* info = new BLURAY_TITLE_INFO{};
  info->idx = index;
  info->clip_count = 1;
  info->clips = new BLURAY_CLIP_INFO[1]{};
  info->clips[0].audio_stream_count = static_cast<uint8_t>(t.audio.size());
  info->clips[0].audio_streams = new BLURAY_STREAM_INFO[t.audio.size() + 1]{};
  for (size_t i = 0; i < t.audio.size(); ++i)
    SetLang(info->clips[0].audio_streams[i], t.audio[i]);
  ++disc.infos;
  return info;
}
void bd_free_title_info(BLURAY_TITLE_INFO* info)
{
  delete[] info->clips[0].audio_streams;
  delete[] info->clips;
  delete info;
  --disc.infos;
}
}

namespace
{
std::string Three(const std::string& s)
{
  return s.substr(0, std::min<size_t>(s.find('\0'), 3));
}

// libbluray's choice (bluray.c, _update_stream_psr_by_lang()): the subtitle stream (1 on) and whether it shows
struct Choice
{
  int pg;
  bool shown;
};
Choice Libbluray(const Title& t, const std::string& audioLang, const std::string& pgLang)
{
  size_t audio = 0;
  for (size_t i = 0; i < t.audio.size(); ++i)
  {
    if (Three(t.audio[i]) == Three(audioLang))
    {
      audio = i;
      break;
    }
  }
  int pg = -1;
  for (size_t i = 0; i < t.pg.size(); ++i)
  {
    if (Three(t.pg[i]) == Three(pgLang))
    {
      pg = static_cast<int>(i);
      break;
    }
  }
  bool shown = pg >= 0;
  if (pg < 0)
    pg = 0;
  if (!t.audio.empty() && Three(t.pg[pg]) == Three(t.audio[audio]))
    shown = false;
  return {pg + 1, shown};
}

// the subtitle language Kodi gives libbluray for "None"; uiSubtitle: the one it gave before
std::string Given(BLURAY* bd, bool menus, const BLURAY_TITLE_INFO* playlist, const std::string& audioLang,
                  const std::string& uiSubtitle)
{
#ifdef OLD_RULE
  (void)bd;
  (void)menus;
  (void)playlist;
  (void)audioLang;
  return uiSubtitle;
#else
  (void)uiSubtitle;
  const std::vector<std::string> audio{menus ? KODI::BLURAYSUBTITLES::MainTitleAudioLanguages(bd)
                                             : KODI::BLURAYSUBTITLES::TitleAudioLanguages(playlist)};
  return KODI::BLURAYSUBTITLES::LanguageForNone(audioLang, audio);
#endif
}

void Case(const std::vector<Title>& titles, int main, const std::string& audioLang, const std::string& uiSubtitle,
          Choice want, const std::string& what)
{
  disc = Disc{titles, main};
  int fake = 0;
  BLURAY* bd = reinterpret_cast<BLURAY*>(&fake);
  const std::string given = Given(bd, true, nullptr, audioLang, uiSubtitle);
  const Choice got = Libbluray(titles[main < 0 ? 0 : main], audioLang, given);
  check(got.pg == want.pg && got.shown == want.shown && disc.infos == 0,
        what + ": \"" + given + "\" given, subtitle stream " + std::to_string(got.pg) +
            (got.shown ? " shown" : " hidden") + ", wanted " + std::to_string(want.pg) +
            (want.shown ? " shown" : " hidden") + (disc.infos ? ", a title information not freed" : ""));
}
} // namespace

int main()
{
  // each line out as it is printed: a sanitizer that stops the test at its end leaves them all in the log
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  // Kodi's DVD languages: the audio and subtitle languages it gives libbluray (CLangInfo, ISO 639-2/T)
  const Title english{{"eng"}, {"eng", "spa"}};
  Case({english}, 0, "spa", "spa", {1, false},
       "the corner case: Kodi in Spanish, English audio only, English and Spanish subtitles: the English stream, "
       "hidden");
  const Title french{{"fra"}, {"fra", "eng"}};
  Case({french}, 0, "eng", "eng", {1, false},
       "Kodi in English, French audio only, French and English subtitles: the French stream, hidden");
  const Title both{{"eng", "fra"}, {"fra", "eng", "spa"}};
  Case({both}, 0, "eng", "eng", {2, false}, "the normal case, English audio first: the English stream, hidden");
  const Title second{{"fra", "eng"}, {"fra", "eng"}};
  Case({second}, 0, "eng", "eng", {2, false},
       "the normal case, English audio second: libbluray plays it, the English stream, hidden");
  const Title undetermined{{"und"}, {"fra", "eng"}};
  Case({undetermined}, 0, "eng", "eng", {2, true},
       "the fallback, the first audio stream \"und\": the audio language given, as before");
  const Title empty{{""}, {"fra", "eng"}};
  Case({empty}, 0, "eng", "eng", {2, true}, "the fallback, the first audio stream with no language: as before");
  Case({french}, -1, "eng", "eng", {2, true}, "the fallback, no main title: as before");
  const Title trailer{{"eng"}, {}};
  Case({trailer, french}, 1, "eng", "eng", {1, false},
       "the main title is the second title (English trailer first): the French stream of the film, hidden");
  const Title noAudio{{}, {"fra", "eng"}};
  Case({noAudio}, 0, "eng", "eng", {2, true}, "a title with no audio: as before");

  // without the menus: the playlist that plays, not the main title
  {
    disc = Disc{{both, french}, 0};
    BLURAY_TITLE_INFO* playlist = bd_get_title_info(nullptr, 1, 0);
    const std::string given = Given(nullptr, false, playlist, "eng", "eng");
    bd_free_title_info(playlist);
    const Choice got = Libbluray(french, "eng", given);
    check(got.pg == 1 && !got.shown && !disc.listRead,
          "without the menus, the French playlist played: \"" + given + "\" given, the French stream, hidden, the "
          "title list not read");
  }

  // the codes as libbluray compares them
  check(KODI::BLURAYSUBTITLES::Code(std::string("fra\0", 4)) == "fra" &&
            KODI::BLURAYSUBTITLES::Code("engx") == "eng" && KODI::BLURAYSUBTITLES::Undetermined("") &&
            KODI::BLURAYSUBTITLES::Undetermined("   ") && KODI::BLURAYSUBTITLES::Undetermined("und") &&
            !KODI::BLURAYSUBTITLES::Undetermined("zxx"),
        "the codes: three bytes; empty, blank and \"und\" say no language");

  // the settings that ask for it (locale.subtitlelanguage)
  using KODI::BLURAYSUBTITLES::ForcedLinesOnly;
  check(ForcedLinesOnly("none") && ForcedLinesOnly("None") && ForcedLinesOnly("forced_only"),
        "\"None\" and \"Forced only\" ask for the forced lines alone");
  check(!ForcedLinesOnly("default") && !ForcedLinesOnly("original") && !ForcedLinesOnly("English") &&
            !ForcedLinesOnly(""),
        "a language, the original one and that of the interface do not");

  std::printf("BDPGLANG %s (%d failed)\n", failures == 0 ? "PASSED" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
