// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: the data cache, with what the engine and PAPlayer set of it; the speed and the
// play times are the test's (engine_paplayer.cpp)
#include "cores/AudioEngine/Utils/DialnormChange.h"
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
class CDataCacheCore
{
public:
  struct SAudioPresentation
  {
  };
  static CDataCacheCore& GetInstance();
  void ResetAudioCache() {}
  void Reset() {}
  bool ResetForPlayer(const void*) { return true; }
  uint64_t BeginPlayerAudio(bool = false) { return 1; }
  void SetPlayerAudioStarted(uint64_t, bool) {}
  void SignalAudioInfoChange() {}
  void SetAudioDecoderName(std::string) {}
  void SetAudioChannels(std::string) {}
  void SetAudioSampleRate(int) {}
  void SetAudioBitsPerSample(int) {}
  void SetAudioLiveBitRate(int) {}
  void SetAudioQueueLevel(int) {}
  void SetAudioQueueDataLevel(int) {}
  void SetAudioPresentation(SAudioPresentation) {}
  void SetAudioDialnormSent(uint64_t, std::optional<KODI::AE::DialnormChange>) {}
  void SetSpeed(float tempo, float speed);
  void SetPlayTimes(time_t start, int64_t current, int64_t min, int64_t max);
};
