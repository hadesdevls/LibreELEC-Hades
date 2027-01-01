/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The language of a track with its region or its script, from what FFmpeg says of it (ffmpeg-9964) to who looks for it:
 *  what the demuxer takes, whether it is found by the language that the user wants, its variety, the names that the
 *  interface and the page look for, and the subtitles in files whose name has such a tag. With Kodi's own CLanguageTag,
 *  its registry of subtags and CLanguageVariety, and the pieces that lang/tags_gen.py takes out of the tree.
 *  usage: t <system/language-subtag-registry.txt>
 */
#include "ServiceBroker.h"
#include "URL.h"
#include "Util.h"
#include "cores/VideoPlayer/Interface/StreamInfo.h"
#include "utils/LangCodeExpander.h"
#include "utils/LanguageTag.h"
#include "utils/LanguageVariety.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "utils/log.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <unistd.h>

std::string g_registry;

using KODI::UTILS::CLanguageTag;
using KODI::UTILS::CLanguageVariety;
using KODI::UTILS::LanguageVariety;

// ---- xbmc/Util.cpp
std::vector<std::string> CUtil::GetVersionFileNames(const std::string&, const CVideoInfoTag*)
{
  return {};
}
#include "util.inc"

namespace
{
int g_checks = 0;
int g_failed = 0;

void Same(const std::string& got, const std::string& want, const std::string& what)
{
  g_checks++;
  if (got == want)
    return;
  g_failed++;
  std::cout << "FAIL: " << what << ": \"" << got << "\", not \"" << want << "\"\n";
}

// ---- the names of the subtitles in files
struct TestExternalStreamData
{
  std::string videoPath;
  std::string associatedFile;
  std::string language;
  unsigned int flag;
};
#include "names.inc"

// ---- the demuxer
struct AVDictionaryEntry
{
  const char* key;
  const char* value;
};
struct Stream
{
  AVDictionaryEntry* metadata;
};
AVDictionaryEntry* av_dict_get(AVDictionaryEntry* all, const char* key, const void*, int)
{
  for (; all->key; ++all)
  {
    if (std::string(all->key) == key)
      return all->value ? all : nullptr;
  }
  return nullptr;
}
struct Demuxed
{
  CLanguageTag language;
};
CLanguageTag Taken(const char* language, const char* bcp47, const char* titleOfTrack)
{
  AVDictionaryEntry all[] = {
      {"language", language}, {"language_bcp47", bcp47}, {"title", titleOfTrack}, {nullptr, nullptr}};
  Stream of{all};
  Stream* pStream = &of;
  Demuxed track;
  Demuxed* stream = &track;
  AVDictionaryEntry* langTag = av_dict_get(pStream->metadata, "language", nullptr, 0);
#include "track.inc"
  return track.language;
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
    return 2;
  g_registry = argv[1];
  if (access(argv[1], R_OK) != 0)
  {
    std::printf("no registry of the subtags: %s\n", argv[1]);
    return 2;
  }

  struct Track
  {
    const char* language;
    const char* bcp47;
    const char* title;
    std::string taken; // the tag of the track, which the skins, JSON-RPC and the choice see
    std::string narrow; // ISO 639-2, as it is kept and compared
    std::string named; // what the interface looks a name for
    std::string found; // by who wants this language
    LanguageVariety variety;
  };
  using enum LanguageVariety;
  const std::vector<Track> tracks = {
      // files without the element: nothing changes
      {"spa", nullptr, nullptr, "es", "spa", "es", "Spanish", UNKNOWN},
      {"deu,eng", nullptr, nullptr, "de", "ger", "de", "German", UNKNOWN},
      {"chi", nullptr, nullptr, "zh", "chi", "zh", "Chinese", UNKNOWN},
      {"spa", nullptr, "Latino", "es", "spa", "es", "Spanish", SPANISH_LATIN_AMERICA},
      {"spa", nullptr, "Audio {es-419}", "es-419", "spa", "es-419", "Spanish", SPANISH_LATIN_AMERICA},
      {nullptr, nullptr, "Audio {es-419}", "", "", "", "", UNKNOWN},
      {nullptr, nullptr, nullptr, "", "", "", "", UNKNOWN},
      // with it
      {"spa", "es-419", nullptr, "es-419", "spa", "es-419", "Spanish", SPANISH_LATIN_AMERICA},
      {"spa", "es-019", nullptr, "es-019", "spa", "es-019", "Spanish", SPANISH_LATIN_AMERICA},
      {"spa", "es-MX", nullptr, "es-MX", "spa", "es-MX", "Spanish", SPANISH_LATIN_AMERICA},
      {"spa", "es-ES", nullptr, "es-ES", "spa", "es-ES", "Spanish", SPANISH_SPAIN},
      {"por", "pt-BR", nullptr, "pt-BR", "por", "pt-BR", "Portuguese", PORTUGUESE_BRAZIL},
      {"por", "pt-PT", nullptr, "pt-PT", "por", "pt-PT", "Portuguese", PORTUGUESE_PORTUGAL},
      {"fre", "fr-CA", nullptr, "fr-CA", "fre", "fr-CA", "French", FRENCH_CANADA},
      {"chi", "zh-Hant", nullptr, "zh-Hant", "chi", "zh-Hant", "Chinese", CHINESE_TRADITIONAL},
      {"chi", "zh-hans-cn", nullptr, "zh-Hans-CN", "chi", "zh-Hans-CN", "Chinese", CHINESE_SIMPLIFIED},
      {"spa", "es", nullptr, "es", "spa", "es", "Spanish", UNKNOWN},
      {nullptr, "es-419", nullptr, "es-419", "spa", "es-419", "Spanish", SPANISH_LATIN_AMERICA},
      // a language that is a kind of another is found by who asks for that other
      {"chi", "yue", nullptr, "zh-yue", "chi", "yue", "Chinese", UNKNOWN},
      {"chi", "yue-Hant-HK", nullptr, "zh-yue-Hant-HK", "chi", "yue-Hant-HK", "Chinese", CHINESE_TRADITIONAL},
      {"chi", "cmn-Hans", nullptr, "zh-cmn-Hans", "chi", "cmn-Hans", "Chinese", CHINESE_SIMPLIFIED},
      {"ara", "arz", nullptr, "ar-arz", "ara", "arz", "Arabic", UNKNOWN},
      {nullptr, "yue", nullptr, "zh-yue", "chi", "yue", "Chinese", UNKNOWN},
      // the title goes first, as it did, and what is no tag is left aside
      {"spa", "es-ES", "Audio {es-419}", "es-419", "spa", "es-419", "Spanish", SPANISH_LATIN_AMERICA},
      {"spa", "es-ES", "Latino", "es-ES", "spa", "es-ES", "Spanish", SPANISH_SPAIN},
      {"spa", "no tag at all", nullptr, "es", "spa", "es", "Spanish", UNKNOWN},
  };
  for (const Track& track : tracks)
  {
    const auto word = [](const char* text) { return text ? std::string(text) : std::string("none"); };
    const std::string what = word(track.language) + ", " + word(track.bcp47) + ", " + word(track.title);
    const CLanguageTag tag = Taken(track.language, track.bcp47, track.title);
    Same(tag.AsBcp47(), track.taken, what + ": the tag");
    Same(tag.AsIso6392B(), track.narrow, what + ": its code");
    Same(tag.WithoutExtlangPrefix(), track.named, what + ": what is looked for by name");
    if (!track.found.empty())
      Same(tag.Matches(CLanguageTag::Parse(track.found)) ? "found" : "not found", "found", what + ": by " + track.found);
    Same(tag.Matches(CLanguageTag::Parse("English")) ? "found" : "not found", "not found", what + ": by English");
    Same(std::to_string(static_cast<int>(CLanguageVariety::OfStream(tag, track.title ? track.title : ""))),
         std::to_string(static_cast<int>(track.variety)), what + ": its variety");
  }
  // (one that has no name of its own keeps what it says)
  Same(CLanguageTag::Parse("English Dub").ExtlangForm().AsBcp47(), "English Dub", "a text that is no tag");
  Same(CLanguageTag::Parse("English Dub").WithoutExtlangPrefix(), "English Dub", "a text that is no tag, by name");
  Same(CLanguageTag::Parse("zh-yue").ExtlangForm().AsBcp47(), "zh-yue", "one that has that form");
  Same(CLanguageTag::Parse("zyg").ExtlangForm().AsBcp47(), "zyg", "one whose registry says no prefix");

  for (const TestExternalStreamData& file : ExternalStreams)
  {
    const ExternalStreamInfo info = CUtil::GetExternalStreamDetailsFromFilename(file.videoPath, file.associatedFile);
    Same(info.language.AsBcp47(), file.language, file.associatedFile);
    Same(std::to_string(info.flag), std::to_string(file.flag), file.associatedFile + ": its flags");
  }
  // what is not the language stays in the name, as it did
  const auto name = [](const std::string& file)
  { return CUtil::GetExternalStreamDetailsFromFilename("/f/Film.mkv", "/f/" + file).name; };
  Same(name("Film.pt-BR.srt"), "External", "the name of one whose language says it all");
  Same(name("Film.Director-pt-BR.srt"), "Director External", "what goes before the language");
  Same(name("Film.English-es-419.srt"), "English External", "another language before it");
  Same(name("Film.en-es.srt"), "en External", "two languages");
  Same(name("Film.WEB-DL.es-419.forced.srt"), "WEB DL External", "words of a release");
  Same(name("Film.en.sdh.srt"), "External", "one for the hard of hearing");
  Same(name("Film.Director.en.hi.srt"), "Director External", "the same, written otherwise");

  std::cout << (g_failed ? "NOT ALL PASSED: " + std::to_string(g_failed) + " of " + std::to_string(g_checks) + " failed"
                         : "ALL PASSED: " + std::to_string(g_checks) + " of " + std::to_string(g_checks))
            << "\n";
  return g_failed ? 1 : 0;
}
