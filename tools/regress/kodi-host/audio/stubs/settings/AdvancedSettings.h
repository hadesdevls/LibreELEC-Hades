// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
class CAdvancedSettings
{
public:
  float m_audioApplyDrc = -1.0f, m_limiterHold = 0.025f, m_limiterRelease = 0.1f;
  bool m_audioPcmChannelsFromEld = true;
  unsigned int m_maxPassthroughOffSyncDuration = 50; // (as AdvancedSettings.h)
  bool CanLogComponent(unsigned int) const { return false; }
};
