// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// speakers_test.cpp: the plane of the speakers on the Audio page of the player information (hades.audio.spk, from
// KODI::UTILS::PLAYERINFO::Speakers() and SpeakersOrUsual() of utils/HadesPlayerInfo.h), on the way that its value
// takes in Kodi: the layout that CVideoPlayerAudio tells, as CAEChannelInfo writes it, into Kodi's own data cache
// (cores/DataCacheCore.cpp, built here as it is); the audio engine's clear of that cache when its format changes
// (CDataCacheCore::ResetAudioCache(), which ActiveAE::Configure() calls), which left the plane at "not known" for the
// rest of a video; the player telling it again (StreamInfoCleared(), as CVideoPlayerAudio::KeepStreamInfo() asks it);
// and the usual layout of the stream's number of channels where nothing is said, against Kodi's own standard layouts
// (AEChannelInfo.cpp). One line FAIL: per check that fails; the last line says the count.
#include "ServiceBroker.h"
#include "cores/AudioEngine/Utils/AEChannelInfo.h"
#include "cores/DataCacheCore.h"
#include "utils/HadesPlayerInfo.h"

#include <cstdio>
#include <string>

// The cache compares identities only. It never calls a player.
class IPlayer
{
};

CDataCacheCore& CServiceBroker::GetDataCacheCore()
{
  static CDataCacheCore cache;
  return cache;
}

namespace
{
int checks = 0;
int failed = 0;

void Check(bool ok, const std::string& what, const std::string& got = "")
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::printf("FAIL: %s%s%s\n", what.c_str(), got.empty() ? "" : ": got ", got.c_str());
  }
}

// a layout as CAEChannelInfo writes it ("FL, FR, FC"), as UsualLayout() writes it ("FL,FR,FC")
std::string Plain(const std::string& names)
{
  std::string out;
  for (const char c : names)
    if (c != ' ')
      out += c;
  return out;
}
} // namespace

int main()
{
  using namespace KODI::UTILS::PLAYERINFO;
  const CAEChannelInfo l71(AE_CH_LAYOUT_7_1);
  const std::string told = l71; // what the player tells of a 7.1 stream
  const std::string lit71 = ";BL;BR;FC;FL;FR;LFE;SL;SR;";
  const std::string lit712 = ";BL;BR;FC;FL;FR;LFE;SL;SR;TFL;TFR;";

  // 1. what the player tells, and a bed of Dolby Atmos
  Check(Speakers(told, "") == lit71, "a 7.1 layout lights its eight speakers", Speakers(told, ""));
  Check(Speakers(told, "7.1.2") == lit712, "a bed of 7.1.2 lights its own", Speakers(told, "7.1.2"));
  Check(Speakers(told, "LFE") == lit71, "a bed of the LFE alone leaves it to the layout", Speakers(told, "LFE"));
  for (const char* none : {"unknown", "RAW, RAW, RAW, RAW, RAW, RAW, RAW, RAW", "NULL", ""})
    Check(Speakers(none, "").empty(), std::string("\"") + none + "\" names no speaker", Speakers(none, ""));

  // 2. the usual layout of a number of channels is Kodi's standard one
  const AEStdChLayout standard[] = {AE_CH_LAYOUT_1_0, AE_CH_LAYOUT_2_0, AE_CH_LAYOUT_3_0,
                                    AE_CH_LAYOUT_4_0, AE_CH_LAYOUT_5_0, AE_CH_LAYOUT_5_1,
                                    AE_CH_LAYOUT_7_0, AE_CH_LAYOUT_7_1};
  for (int n = 1; n <= 8; ++n)
  {
    const std::string kodi = Plain(CAEChannelInfo(standard[n - 1]));
    Check(UsualLayout(n) == kodi, "the usual layout of " + std::to_string(n) + " channel(s) is Kodi's " + kodi,
          UsualLayout(n));
  }
  Check(UsualLayout(0).empty() && UsualLayout(9).empty() && UsualLayout(-1).empty(),
        "no usual layout for 0, 9 or -1 channels");

  // 3. the plane: what the player told first; where it names nothing, the usual layout, marked as such
  {
    const SpeakersShown s = SpeakersOrUsual(told, "", 6);
    Check(s.lit == lit71 && !s.fromCount, "what the player told wins over the stream's count", s.lit);
  }
  {
    const SpeakersShown s = SpeakersOrUsual("unknown", "", 8);
    Check(s.lit == lit71 && s.fromCount, "\"unknown\" with 8 channels: the usual 7.1, said as such", s.lit);
  }
  {
    const SpeakersShown s = SpeakersOrUsual("RAW, RAW, RAW, RAW, RAW, RAW", "", 6);
    Check(s.lit == ";BL;BR;FC;FL;FR;LFE;" && s.fromCount, "a passthrough carrier with 6 channels: the usual 5.1", s.lit);
  }
  {
    const SpeakersShown s = SpeakersOrUsual("unknown", "7.1.2", 8);
    Check(s.lit == lit712 && !s.fromCount, "a bed is what the stream says, not a guess", s.lit);
  }
  {
    const SpeakersShown s = SpeakersOrUsual("", "", 0);
    Check(s.lit.empty() && !s.fromCount, "nothing told and no count: not known", s.lit);
  }

  // 4. Kodi's data cache: the engine's clear, and the layout told again
  CDataCacheCore& cache = CServiceBroker::GetDataCacheCore();
  cache.SetAudioChannels(told);
  CDataCacheCore::SAudioPresentation presentation;
  presentation.objects = true;
  presentation.bedName = "7.1.2";
  cache.SetAudioPresentation(presentation);
  Check(Speakers(cache.GetAudioChannels(), cache.GetAudioPresentation().bedName) == lit712,
        "the cache gives the plane what the player told");
  Check(!StreamInfoCleared(true, cache.GetAudioChannels()), "a layout in the cache is not told again");
  cache.ResetAudioCache(); // ActiveAE::Configure(), where the engine's own format changes
  Check(cache.GetAudioChannels().empty() && !cache.GetAudioPresentation().objects,
        "the engine's clear leaves no layout and no bed (Kodi's own behaviour, what made the plane \"not known\")");
  Check(Speakers(cache.GetAudioChannels(), "").empty(), "after the clear, the layout names no speaker");
  Check(!StreamInfoCleared(false, cache.GetAudioChannels()), "nothing told for this stream: nothing to tell again");
  Check(StreamInfoCleared(true, cache.GetAudioChannels()), "a layout told and cleared is told again");
  // as CVideoPlayerAudio::KeepStreamInfo() does: its own copies, told again
  if (StreamInfoCleared(true, cache.GetAudioChannels()))
  {
    cache.SetAudioChannels(told);
    cache.SetAudioPresentation(presentation);
  }
  Check(Speakers(cache.GetAudioChannels(), cache.GetAudioPresentation().bedName) == lit712,
        "told again, the plane lights the stream's speakers",
        Speakers(cache.GetAudioChannels(), cache.GetAudioPresentation().bedName));

  // 5. The sink can be open and the source can have a rate with no frames accepted.
  const auto first = cache.BeginPlayerAudio();
  cache.SetAudioSampleRate(48000);
  Check(!cache.StartedPlayerAudio(), "source metadata alone does not own the output");
  cache.SetPlayerAudioStarted(first, true);
  Check(cache.StartedPlayerAudio() == first && first, "the first payload identifies the active stream");
  cache.ResetAudioCache();
  Check(cache.StartedPlayerAudio() == first, "a cleared format while paused preserves the active stream");
  const auto second = cache.BeginPlayerAudio();
  const auto third = cache.BeginPlayerAudio();
  cache.SetPlayerAudioStarted(first, true);
  cache.SetPlayerAudioStarted(second, true);
  Check(!cache.StartedPlayerAudio(), "delayed payloads from two earlier streams are ignored");
  cache.SetPlayerAudioStarted(third, true);
  cache.SetPlayerAudioStarted(second, false);
  Check(cache.StartedPlayerAudio() == third && third != first, "the old close cannot retire the new stream");
  cache.SetPlayerAudioStarted(third, false);
  Check(!cache.StartedPlayerAudio(), "a closed output says nothing");
  cache.SetPlayerAudioStarted(third, true);
  Check(cache.StartedPlayerAudio() == third, "the output has accepted audio again");
  cache.Reset();
  cache.SetPlayerAudioStarted(third, true);
  Check(!cache.StartedPlayerAudio(), "video reset retires the ticket even with a late payload");

  // 6. Another thread can keep a player alive until its successor already plays.
  IPlayer oldPlayer, nextPlayer;
  cache.SetPlayerOwner(&oldPlayer);
  const auto movie = cache.BeginPlayerAudio(true);
  cache.SetPlayerAudioStarted(movie, true);
  bool sync = false;
  Check(cache.StartedPlayerAudio(&sync) == movie && sync, "the current movie explains decoding");
  cache.SetPlayerOwner(nullptr);
  cache.Reset();
  cache.SetPlayerOwner(&nextPlayer);
  const auto song = cache.BeginPlayerAudio();
  cache.SetAudioSampleRate(44100);
  cache.SetPlayerAudioStarted(song, true);
  Check(cache.StartedPlayerAudio(&sync) == song && !sync, "music has no display sync reason");
  Check(!cache.ResetForPlayer(&oldPlayer) && cache.StartedPlayerAudio() == song &&
            cache.GetAudioSampleRate() == 44100,
        "closing the old player again preserves its successor");
  Check(cache.ResetForPlayer(&nextPlayer) && !cache.StartedPlayerAudio() &&
            !cache.GetAudioSampleRate(),
        "the owner can clear both the output and the source");
  cache.SetPlayerOwner(nullptr);
  const auto last = cache.BeginPlayerAudio();
  cache.SetPlayerAudioStarted(last, true);
  Check(cache.ResetForPlayer(&nextPlayer) && !cache.StartedPlayerAudio(),
        "closing without a successor still clears the output");

  class WrappingCache : public CDataCacheCore
  {
  public:
    WrappingCache() { m_audioTicket = UINT64_MAX; }
  } wrapping;
  Check(wrapping.BeginPlayerAudio() == 1, "zero remains reserved across wraparound");

  const auto active = cache.BeginPlayerAudio();
  const KODI::AE::DialnormChange dolby{-27, -31}, dts{-6, 0};
  cache.SetAudioDialnormSent(active, dolby);
  Check(!cache.GetAudioDialnormSent(), "an idle stream cannot publish a change");
  cache.SetPlayerAudioStarted(active, true);
  cache.SetAudioDialnormSent(active, dolby);
  CDataCacheCore::SAudioPresentation upcoming;
  upcoming.dialogueLevel = -24;
  cache.SetAudioPresentation(upcoming);
  auto current = cache.GetAudioPresentation();
  Check(current.dialogueLevel == -27 && current.dialnormSent == -31 && !current.dialnormGain,
        "the accepted packet carries its own original level despite parser lookahead");
  cache.SetAudioDialnormSent(active, std::nullopt);
  current = cache.GetAudioPresentation();
  Check(current.dialogueLevel == -24 && !current.dialnormSent, "an unchanged packet restores the source");
  cache.SetAudioDialnormSent(active, dolby);
  const auto replacement = cache.BeginPlayerAudio();
  Check(!cache.GetAudioDialnormSent(), "a track switch clears the change before any new audio");
  cache.SetPlayerAudioStarted(replacement, true);
  cache.SetAudioDialnormSent(replacement, dts);
  cache.SetAudioDialnormSent(active, dolby);
  current = cache.GetAudioPresentation();
  Check(current.dialnormGain == -6 && current.dialnormSent == 0 && !current.dialogueLevel,
        "old Dolby packets cannot overwrite the new DTS gain");
  cache.SetPlayerAudioStarted(replacement, false);
  Check(!cache.GetAudioDialnormSent(), "closing the output clears the last change");

  std::printf("SPEAKERS-TEST: %d checks, %d failed\n", checks, failed);
  std::printf("%s\n", failed ? "SPEAKERS-TEST FAILED" : "SPEAKERS-TEST PASSED");
  return failed ? 1 : 0;
}
