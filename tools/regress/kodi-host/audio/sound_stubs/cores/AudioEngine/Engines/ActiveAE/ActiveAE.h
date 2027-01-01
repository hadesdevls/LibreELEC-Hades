// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// For sound_copy.cpp: what HadesSound.cpp calls of Kodi
#pragma once
#include "cores/AudioEngine/Utils/AESoundMeter.h"
namespace ActiveAE
{
class CActiveAE
{
public:
  virtual ~CActiveAE() = default;
  AE::SOUND::Tap& SoundTap() { return m_tap; }
  AE::SOUND::Tap& TrackTap() { return m_track; }
  bool IsBinauralActive() const { return binaural; }
  bool binaural{false};

private:
  AE::SOUND::Tap m_tap;
  AE::SOUND::Tap m_track;
};
} // namespace ActiveAE
inline ActiveAE::CActiveAE g_engine;
