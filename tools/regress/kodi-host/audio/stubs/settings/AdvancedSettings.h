// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
class CAdvancedSettings
{
public:
  float m_audioApplyDrc = -1.0f, m_limiterHold = 0.025f, m_limiterRelease = 0.1f;
  bool m_audioPcmChannelsFromEld = true;
  unsigned int m_maxPassthroughOffSyncDuration = 50; // (as AdvancedSettings.h)
  // the seek steps of the music player (as AdvancedSettings.cpp)
  bool m_musicUseTimeSeeking = true;
  int m_musicTimeSeekForward = 10, m_musicTimeSeekBackward = -10, m_musicTimeSeekForwardBig = 60,
      m_musicTimeSeekBackwardBig = -60;
  int m_musicPercentSeekForward = 1, m_musicPercentSeekBackward = -1, m_musicPercentSeekForwardBig = 10,
      m_musicPercentSeekBackwardBig = -10;
  bool CanLogComponent(unsigned int) const { return false; }
};
