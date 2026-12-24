// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once

#include "engine.h"

#include "cores/VideoPlayer/DVDCodecs/Audio/AudioPcmSource.h"

// A receiver that accepts both 176.4 and 192 kHz. The two decoders
// deliver PCM of the same rate, sample type and channel layout.
template<class Base>
struct SourceOutput : Base
{
  void SetUp() override
  {
    this->m_hdmi = true;
    DeviceExtra() = [](CAEDeviceInfo& info)
    {
      info.m_display = CAEDeviceInfo::Display::PRESENT;
      info.m_maxPcmChannels = 2;
      info.m_maxPcmBits = 24;
      info.m_maxPcmRates = 0x7f;
      info.m_eld.assign(24, 0);
      info.m_eld[0] = 2 << 3;
      info.m_eld[2] = 5;
      info.m_eld[5] = 1 << 4;
      info.m_eld[20] = 0x09;
      info.m_eld[21] = 0x7f;
      info.m_eld[22] = 0x07;
    };
    const auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, true);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_HADESPCMDIVIDE, 1);
    Base::SetUp();
  }

  void TearDown() override
  {
    Base::TearDown();
    DeviceExtra() = nullptr;
    const auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_HADESPCMDIVIDE, 0);
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, false);
  }

  void RequireSound(unsigned int rate)
  {
    ASSERT_TRUE(this->WaitFor([&] {
      auto& d = Device::Get();
      std::lock_guard<std::mutex> guard(d.lock);
      if (!d.open || d.format.m_sampleRate != rate || d.format.m_channelLayout.Count() != 2)
        return false;
      for (const auto& piece : d.pieces)
        if (!piece.raw && piece.rate == rate && piece.frameSize == 8 && Sounds(piece) &&
            piece.playsAt + piece.ms <= NowMs())
          return true;
      return false;
    }, 4000));
  }
};
