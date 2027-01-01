// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What shows with the subtitles set to "Forced only", with the predicates of the player as they are (player.inc, made by
// forcedonly_gen.py) and ForcedOnlySubtitles.h: the eight films of xbmc/xbmc#28117, films with more tracks, the audio
// settings, the variety of a language, a file beside the film, the audio changed by the viewer, and what must stay as
// it was. And the number of a disc's track chosen while the disc waited (disc.inc).

#include "ForcedOnlySubtitles.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace KODI::UTILS
{
class CLanguageTag
{
public:
  CLanguageTag() = default;
  CLanguageTag(const char* tag) : m_tag(tag) {}
  static CLanguageTag Parse(const std::string& text) { return CLanguageTag(text.c_str()); }
  bool IsEmpty() const { return m_tag.empty(); }
  bool IsUndetermined() const { return m_tag.empty() || m_tag == "und"; }
  bool Matches(const CLanguageTag& other) const { return Name() == other.Name(); }
  std::string Name() const
  {
    static const std::pair<const char*, const char*> names[] = {
        {"eng", "en"}, {"ita", "it"}, {"spa", "es"}, {"fre", "fr"}, {"ger", "de"}, {"jpn", "ja"}};
    const std::string primary = m_tag.substr(0, m_tag.find('-'));
    for (const auto& [three, two] : names)
      if (primary == three)
        return two;
    return primary;
  }
  std::string m_tag;
};
enum class LanguageVariety
{
  UNKNOWN,
  SPAIN,
  LATIN
};
struct CLanguageVariety
{
  static int Affinity(LanguageVariety wanted, LanguageVariety stream)
  {
    if (wanted == LanguageVariety::UNKNOWN || stream == LanguageVariety::UNKNOWN)
      return 0;
    return wanted == stream ? 1 : -1;
  }
  static LanguageVariety OfStream(const CLanguageTag&, const std::string& name)
  {
    return name == "Castellano" ? LanguageVariety::SPAIN
           : name == "Latino"   ? LanguageVariety::LATIN
                                : LanguageVariety::UNKNOWN;
  }
};
} // namespace KODI::UTILS
using KODI::UTILS::CLanguageTag;

enum StreamFlags
{
  FLAG_NONE = 0,
  FLAG_DEFAULT = 1,
  FLAG_ORIGINAL = 4,
  FLAG_FORCED = 0x40,
  FLAG_HEARING_IMPAIRED = 0x80
};
constexpr int STREAM_SOURCE_DEMUX = 0x100;
constexpr int STREAM_SOURCE_NAV = 0x200;
constexpr int STREAM_SOURCE_DEMUX_SUB = 0x300;
constexpr int STREAM_SOURCE_TEXT = 0x400;
constexpr int STREAM_SOURCE_VIDEOMUX = 0x500;
#define STREAM_SOURCE_MASK(a) ((a)&0xf00)

struct SelectionStream
{
  int type_index = 0;
  CLanguageTag language;
  std::string name;
  int flags = FLAG_NONE;
  int source = STREAM_SOURCE_DEMUX;
};

namespace LANGINFO
{
constexpr std::string_view audioLanguageDefault = "default";
constexpr std::string_view subLanguageNone = "none";
constexpr std::string_view subLanguageOriginal = "original";
constexpr std::string_view subLanguageForcedOnly = "forced_only";
} // namespace LANGINFO

static std::string g_audioSetting;
static std::string g_subtitleSetting;
static CLanguageTag g_ui;
static KODI::UTILS::LanguageVariety g_variety;
static bool g_hearing;
static bool g_hideSame;

struct CLangInfo
{
  static bool Names(const std::string& s)
  {
    return s != "default" && s != "original" && s != "mediadefault" && s != "none" && s != "forced_only";
  }
  const CLanguageTag& GetAudioLanguage(bool fallback) const
  {
    static CLanguageTag tag;
    tag = Names(g_audioSetting) ? CLanguageTag(g_audioSetting.c_str()) : fallback ? g_ui : CLanguageTag();
    return tag;
  }
  const CLanguageTag& GetSubtitleLanguage(bool fallback) const
  {
    static CLanguageTag tag;
    tag = Names(g_subtitleSetting) ? CLanguageTag(g_subtitleSetting.c_str()) : fallback ? g_ui : CLanguageTag();
    return tag;
  }
} g_langInfo;

struct StreamUtils
{
  static KODI::UTILS::LanguageVariety WantedVariety(const CLanguageTag& tag)
  {
    return tag.Name() == "es" ? g_variety : KODI::UTILS::LanguageVariety::UNKNOWN;
  }
};
struct StringUtils
{
  static bool EqualsNoCase(const std::string& a, std::string_view b) { return a == b; }
};
struct CSettings
{
  static constexpr const char* SETTING_LOCALE_SUBTITLELANGUAGE = "subtitle";
  static constexpr const char* SETTING_LOCALE_AUDIOLANGUAGE = "audio";
  static constexpr const char* SETTING_ACCESSIBILITY_SUBHEARING = "hearing";
  static constexpr const char* SETTING_SUBTITLES_HIDESAMEAUDIOLANGUAGE = "hide";
  std::string GetString(const std::string& id) const { return id == "audio" ? g_audioSetting : g_subtitleSetting; }
  bool GetBool(const std::string& id) const { return id == "hearing" ? g_hearing : g_hideSame; }
};
struct Component
{
  std::shared_ptr<CSettings> GetSettings() const { return std::make_shared<CSettings>(); }
};
struct CServiceBroker
{
  static std::shared_ptr<Component> GetSettingsComponent() { return std::make_shared<Component>(); }
};

#include "player.inc"

struct BLURAY_STREAM_INFO
{
  uint8_t lang[4];
  uint16_t pid;
};
#include "disc.inc"

static int g_checks;
static int g_failed;
static void Check(bool ok, const char* what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what);
  }
}

static const int F = FLAG_FORCED;
static const int FD = FLAG_FORCED | FLAG_DEFAULT;
static const int IN = STREAM_SOURCE_DEMUX;
static const int OUT = STREAM_SOURCE_DEMUX_SUB;

static SelectionStream S(const char* language, int flags, int source = IN, const char* name = "")
{
  SelectionStream s;
  s.language = CLanguageTag(language);
  s.flags = flags;
  s.source = source;
  s.name = name;
  return s;
}

// The stream that shows, as OpenDefaultStreams() opens and shows it: its place in the film, or -1
static int Shown(const char* audio, std::vector<SelectionStream> film, bool audioChosen = false, int chosen = -1)
{
  for (size_t i = 0; i < film.size(); ++i)
    film[i].type_index = static_cast<int>(i);
  const PredicateSubtitlePriority psp(CLanguageTag(audio), chosen);
  std::stable_sort(film.begin(), film.end(), psp);
  const int forcedOnly = ForcedOnlyStream(film, psp, CLanguageTag(audio), audioChosen);
  if (forcedOnly >= 0)
    std::rotate(film.begin(), film.begin() + forcedOnly, film.begin() + forcedOnly + 1);
  if (film.empty() || (!psp.relevant(film.front()) && forcedOnly < 0))
    return -1;
  return film.front().type_index;
}

static void Viewer(const char* ui, const char* audioSetting, const char* subtitleSetting = "forced_only")
{
  g_ui = CLanguageTag(ui);
  g_audioSetting = audioSetting;
  g_subtitleSetting = subtitleSetting;
  g_variety = KODI::UTILS::LanguageVariety::UNKNOWN;
  g_hearing = false;
  g_hideSame = false;
}

int main()
{
  // the eight films of the report, with every setting of the audio that names no language
  for (const char* setting : {"mediadefault", "original", "default"})
  {
    Viewer("en", setting);
    Check(Shown("eng", {S("eng", F)}) == 0, "1: English audio, English forced");
    Check(Shown("eng", {S("", F)}) == 0, "2: English audio, forced that says no language");
    Check(Shown("ita", {S("eng", F)}) == 0, "3: Italian audio, English forced");
    Check(Shown("ita", {S("und", F)}) == 0, "4: Italian audio, forced that says no language");
    Check(Shown("eng", {S("eng", F, OUT)}) == 0, "5: the same, in a file");
    Check(Shown("eng", {S("", F, OUT)}) == 0, "6: the same, in a file");
    Check(Shown("ita", {S("eng", F, OUT)}) == 0, "7: the same, in a file");
    Check(Shown("ita", {S("", F, OUT)}) == 0, "8: the same, in a file");
  }

  Viewer("en", "mediadefault");
  Check(Shown("ita", {S("ita", 0), S("eng", 0), S("fre", F), S("eng", F)}) == 3, "among full and other forced ones");
  Check(Shown("ita", {S("ita", 0), S("eng", 0)}) == -1, "no forced one: nothing shows");
  Check(Shown("ita", {S("fre", F), S("ger", F)}) == -1, "forced for others only: nothing shows");
  Check(Shown("ita", {S("eng", F), S("ita", F)}) == 1, "media default: the companion of the audio that plays, as before");
  Check(Shown("eng", {S("", F), S("", F)}) == -1, "two that say no language: neither");
  Check(Shown("eng", {S("", F), S("", FD)}) == 1, "two that say no language, one marked: that one");
  Check(Shown("eng", {S("", FD), S("", FD)}) == -1, "two marked: neither");
  Check(Shown("eng", {S("", F), S("eng", F)}) == 1, "a language known goes before");
  Check(Shown("eng", {S("eng", F), S("eng", FD)}) == 1, "the one marked goes first");
  Check(Shown("ita", {S("eng", F), S("eng", FD)}) == 1, "the same in the language of the interface");
  Check(Shown("", {S("eng", F)}) == 0, "an audio that says no language");
  Check(Shown("", {S("", F)}) == 0, "neither says one");
  Check(Shown("", {S("fre", F)}) == -1, "an audio that says no language is nobody's companion");

  // a file beside the film
  Check(Shown("eng", {S("eng", F), S("eng", 0, OUT)}) == 0, "a full file no longer hides the forced track inside");
  Check(Shown("eng", {S("eng", F), S("", 0, OUT)}) == 1, "a file that says no language shows, as before");
  Check(Shown("eng", {S("eng", F), S("eng", F, OUT)}) == 1, "a forced file before the track, as before");
  Check(Shown("eng", {S("eng", 0), S("eng", 0, OUT)}) == -1, "full ones only: nothing shows");

  // the interface language asked for the audio
  Viewer("en", "default");
  Check(Shown("ita", {S("ita", F), S("eng", F)}) == 1, "the interface before an audio that was not asked for");
  Check(Shown("ita", {S("ita", F)}) == 0, "where there is no other, the companion of the audio, as before");
  Check(Shown("ita", {S("eng", F), S("eng", F, OUT)}) == 1, "a file and a track in it: the file, first in the order");

  // a language asked for the audio
  Viewer("en", "ger");
  Check(Shown("jpn", {S("eng", F), S("ger", F)}) == 1, "the one asked for");
  Check(Shown("jpn", {S("jpn", F), S("eng", F)}) == 0, "then the one that plays");
  Check(Shown("jpn", {S("fre", F), S("eng", F)}) == 1, "then the interface");
  Viewer("es", "spa");
  Check(Shown("eng", {S("eng", F)}) == 0, "a film with no Spanish at all: its own");

  // the variety wanted
  Viewer("es", "mediadefault");
  g_variety = KODI::UTILS::LanguageVariety::LATIN;
  Check(Shown("eng", {S("spa", FD, IN, "Castellano"), S("spa", F, IN, "Latino")}) == 1, "latino before castellano");
  g_variety = KODI::UTILS::LanguageVariety::SPAIN;
  Check(Shown("eng", {S("spa", F, IN, "Latino"), S("spa", F, IN, "Castellano")}) == 1, "castellano before latino");
  Check(Shown("eng", {S("spa", F, IN, "Latino"), S("spa", F, IN, "")}) == 1, "one that says none before the other");
  Check(Shown("eng", {S("spa", F, IN, "Latino")}) == 0, "the other where it is all there is");

  // the audio changed by the viewer
  Viewer("es", "spa");
  Check(Shown("eng", {S("spa", F), S("eng", F)}, true) == 1, "the companion of the audio chosen");
  Check(Shown("eng", {S("spa", F), S("eng", F)}, false) == 0, "not chosen: the language asked for");
  Check(Shown("eng", {S("spa", F), S("fre", F)}, true) == 0, "no companion: the language asked for");

  // what does not change
  Check(Shown("eng", {S("spa", F), S("eng", F), S("eng", 0)}, false, 2) == 2, "a stream chosen shows");
  Viewer("en", "mediadefault");
  g_hearing = true;
  Check(Shown("ita", {S("eng", F)}) == -1, "for the hard of hearing: Kodi's own rule");
  for (const char* setting : {"none", "original", "default", "eng", "ita"})
  {
    Viewer("en", "mediadefault", setting);
    for (const auto& film : std::vector<std::vector<SelectionStream>>{
             {S("eng", F)}, {S("", F)}, {S("ita", F), S("eng", F)}, {S("eng", F, OUT)}, {S("eng", 0), S("eng", F)}})
    {
      std::vector<SelectionStream> sorted = film;
      const PredicateSubtitlePriority psp(CLanguageTag("ita"), -1);
      std::stable_sort(sorted.begin(), sorted.end(), psp);
      Check(ForcedOnlyStream(sorted, psp, CLanguageTag("ita"), false) == -1, "another setting is left alone");
    }
  }
  Check(Shown("eng", {}) == -1, "no subtitles");

  // a file for the hard of hearing beside the film, with a language asked for the subtitles
  constexpr int H = FLAG_HEARING_IMPAIRED;
  Viewer("en", "mediadefault", "eng");
  Check(Shown("jpn", {S("eng", H, OUT)}) == 0, "the only file in the language");
  Check(Shown("jpn", {S("eng", H, OUT), S("eng", 0, OUT)}) == 1, "with another one: the other one");
  Check(Shown("jpn", {S("fre", 0, OUT), S("eng", H, OUT)}) == 1, "before one in another language");
  Check(Shown("jpn", {S("eng", H, OUT), S("", 0, OUT)}) == 1, "after one that says no language, as before");
  Check(Shown("jpn", {S("fre", H, OUT)}) == -1, "one in another language: nothing shows");
  Check(Shown("jpn", {S("eng", H | F, OUT)}) == -1, "a forced one: nothing shows");
  Check(Shown("jpn", {S("eng", H)}) == -1, "a track of the film: Kodi's own rule");
  Check(Shown("jpn", {S("eng", 0), S("eng", H, OUT)}) == 1, "a file goes before a track of the film");
  Viewer("es", "mediadefault", "spa");
  g_variety = KODI::UTILS::LanguageVariety::SPAIN;
  Check(Shown("jpn", {S("spa", H, OUT, "Latino"), S("spa", H, OUT, "Castellano")}) == 1, "two of them: the variety wanted");
  Viewer("en", "mediadefault", "eng");
  g_hearing = true;
  Check(Shown("jpn", {S("eng", 0, OUT), S("eng", H, OUT)}) == 1, "wanted for the hard of hearing: that one first");
  g_hideSame = true;
  Check(Shown("eng", {S("eng", H, OUT)}) == -1, "in the language of the audio, hidden: nothing shows");
  Viewer("en", "mediadefault", "none");
  Check(Shown("jpn", {S("eng", H, OUT)}) == -1, "no subtitles wanted: nothing shows");

  // a disc's track chosen while the disc waited in its menu
  const BLURAY_STREAM_INFO film[] = {
      {{'e', 'n', 'g', 0}, 0x1100}, {{'f', 'r', 'e', 0}, 0x1101}, {{'g', 'e', 'r', 0}, 0x1102}, {{0, 0, 0, 0}, 0x1103}};
  Check(ChosenNumber(0x1102, "de", film, 4) == 3, "the same track");
  Check(ChosenNumber(0x1101, "de", film, 4) == 3, "its PID is another language here: the language chosen");
  Check(ChosenNumber(0x1101, "es", film, 4) == 0, "no track in the language chosen: the disc is not told");
  Check(ChosenNumber(0x1105, "fre", film, 4) == 2, "its PID is not here: the language chosen");
  Check(ChosenNumber(0x1105, "", film, 4) == 0, "nor a language: none");
  Check(ChosenNumber(0x1101, "", film, 4) == 2, "a track that said no language goes by its PID");
  Check(ChosenNumber(0x1101, "und", film, 4) == 2, "the same, undetermined");
  Check(ChosenNumber(0x1103, "de", film, 4) == 4, "the disc does not say its language: by its PID");
  Check(ChosenNumber(0x1100, "de", nullptr, 0) == 0, "a play item without streams");

  std::printf("FORCED ONLY %s: %d checks, %d failed\n", g_failed ? "FAILED" : "PASSED", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
