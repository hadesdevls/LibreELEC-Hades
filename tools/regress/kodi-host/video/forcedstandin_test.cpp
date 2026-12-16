// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// forcedstandin_test.cpp (2.0): with the subtitles hidden, the forced objects shown are those of the picture subtitle
// stream in the language of the audio, as on a Blu-ray player (ForcedSubtitleStandIn.h). The streams of the cases
// are those of the files of a Blu-ray as they reach the player (a Matroska file of a disc: a PGS track per language,
// one the disc's own forced track, text tracks beside them, a DVD's VobSub) in the order the player tries them, with
// the predicates of CVideoPlayer::ReadForcedInAudioLanguage(): a picture stream of a source the player reads itself,
// and the language of the audio as CLanguageTag::Matches() compares it (two undeclared languages match). The stream
// read must be:
//  - the one chosen, where it is a picture stream in the language of the audio (Kodi's own rule: it stays);
//  - the audio changed to another language: the picture stream of that one (the stream chosen kept for later);
//  - a subtitle language the file does not have, or subtitles in another language turned off: the picture stream in
//    the language of the audio, the first in the player's order;
//  - a text stream chosen: the picture stream in the language of the audio (the text one draws nothing hidden);
//  - none where no picture stream is in the language of the audio, or none is a picture stream, or every one is a
//    DVD navigator's: Kodi's own rule then;
//  - nothing chosen (the stream closed before): the first that fits.
// Built with -DOLD_RULE, Kodi's rule alone (the one chosen where it fits, none otherwise), which must fail.
// Prints "ok:"/"FAIL:" lines, then "FORCEDSTANDIN PASSED|FAILED (<n> failed)".
#include "cores/VideoPlayer/ForcedSubtitleStandIn.h"

#include <cctype>
#include <cstdio>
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

enum class Codec
{
  PGS,
  VOBSUB,
  DVB,
  SRT,
  ASS
};
enum class Source
{
  DEMUX,
  DEMUX_SUB,
  NAV
};

struct Stream
{
  Codec codec;
  std::string language;
  Source source = Source::DEMUX;
};

std::string Lower(std::string s)
{
  for (char& c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// StreamUtils::IsCodecSupportForcedOverlay(): DVD subtitles, PGS, DVB; of a source the player reads itself
bool Marked(const Stream& s)
{
  return (s.codec == Codec::PGS || s.codec == Codec::VOBSUB || s.codec == Codec::DVB) &&
         s.source != Source::NAV;
}

int Read(const std::vector<Stream>& streams, int chosen, const std::string& audio)
{
  const auto inAudio = [&audio](const Stream& s) { return Lower(s.language) == Lower(audio); };
#ifdef OLD_RULE
  // Kodi's rule alone: the one chosen stays where it is a picture stream in the audio's language
  if (chosen >= 0 && Marked(streams[chosen]) && inAudio(streams[chosen]))
    return chosen;
  return -1;
#else
  return KODI::VIDEOPLAYER::FORCEDSUBTITLES::StandIn(streams, chosen, Marked, inAudio);
#endif
}

void Case(const std::vector<Stream>& streams, int chosen, const std::string& audio, int want,
          const std::string& what)
{
  const int got = Read(streams, chosen, audio);
  check(got == want, what + ": stream " + std::to_string(got) + ", wanted " + std::to_string(want));
}
} // namespace

int main()
{
  // each line out as it is printed: a sanitizer that stops the test at its end leaves them all in the log
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  // a Blu-ray in Matroska, the order of the disc: French, English, Spanish PGS (as mkv1.mkv of the QEMU pass)
  const std::vector<Stream> bd{{Codec::PGS, "fre"}, {Codec::PGS, "eng"}, {Codec::PGS, "spa"}};
  // in the order the player tries them with "forced only" and English audio: English first
  const std::vector<Stream> bdEng{{Codec::PGS, "eng"}, {Codec::PGS, "fre"}, {Codec::PGS, "spa"}};

  Case(bdEng, 0, "eng", 0, "forced only, English audio: the English track chosen stays (Kodi's own rule)");
  Case(bdEng, 0, "fre", 1, "the audio changed to French: the French track, for its forced lines");
  Case(bdEng, 0, "spa", 2, "the audio changed to Spanish: the Spanish track");
  Case(bdEng, 0, "ger", -1, "the audio changed to a language with no track: none (the one read stays)");
  Case(bd, 0, "eng", 1, "German subtitles asked for, the file has none, the French track tried first: the English one");
  Case(bd, 0, "fre", 0, "French subtitles turned off over French audio: the French track stays");
  Case(bd, 0, "eng", 1, "French subtitles turned off over English audio: the English track, for its forced lines");
  Case(bd, -1, "eng", 1, "nothing chosen (closed before): the English track");
  Case(bd, -1, "ger", -1, "nothing chosen, audio in a language with no track: none");

  // the disc's own forced track (MakeMKV) beside the full ones: the first in the player's order
  const std::vector<Stream> forced{{Codec::PGS, "eng"}, {Codec::PGS, "eng"}, {Codec::PGS, "fre"}};
  Case(forced, 2, "eng", 0, "two English tracks, the French one chosen: the first English one");
  Case(forced, 1, "eng", 1, "two English tracks, the second chosen: it stays");

  // text tracks beside the pictures
  const std::vector<Stream> mixed{{Codec::SRT, "fre"}, {Codec::ASS, "eng"}, {Codec::PGS, "eng"},
                                  {Codec::PGS, "fre"}};
  Case(mixed, 0, "eng", 2, "a French text track chosen, English audio: the English PGS track");
  Case(mixed, 1, "eng", 2, "an English text track chosen: the English PGS track (the text one draws nothing hidden)");
  Case(mixed, 3, "fre", 3, "the French PGS track chosen over French audio: it stays");
  const std::vector<Stream> text{{Codec::SRT, "eng"}, {Codec::ASS, "fre"}};
  Case(text, 0, "eng", -1, "text tracks only: none (Kodi's own rule)");

  // a DVD's VobSub in Matroska, DVB of a recording, a subtitle file of pictures
  const std::vector<Stream> vob{{Codec::VOBSUB, "fre"}, {Codec::VOBSUB, "eng"}};
  Case(vob, 0, "eng", 1, "VobSub: the English track for its forced pictures");
  const std::vector<Stream> dvb{{Codec::DVB, "ger"}, {Codec::DVB, "eng"}};
  Case(dvb, 0, "eng", 1, "DVB: the English track");
  const std::vector<Stream> file{{Codec::PGS, "", Source::DEMUX_SUB}, {Codec::PGS, "eng", Source::DEMUX_SUB}};
  Case(file, 0, "eng", 1, "subtitle files of pictures: the one in the audio's language");

  // a DVD's navigator chooses its streams itself
  const std::vector<Stream> nav{{Codec::VOBSUB, "fre", Source::NAV}, {Codec::VOBSUB, "eng", Source::NAV}};
  Case(nav, 0, "eng", -1, "a DVD's navigator: none");

  // an m2ts played as a file: no language declared
  const std::vector<Stream> bare{{Codec::PGS, ""}, {Codec::PGS, ""}};
  Case(bare, 0, "eng", -1, "an m2ts whose tracks declare no language, English audio: none");
  Case(bare, 1, "", 1, "no language on the audio either: the one chosen stays (two undeclared languages match)");

  Case({}, -1, "eng", -1, "no subtitle stream: none");

  std::printf("FORCEDSTANDIN %s (%d failed)\n", failures == 0 ? "PASSED" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
