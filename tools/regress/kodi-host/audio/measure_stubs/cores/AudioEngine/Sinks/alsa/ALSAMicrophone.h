// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
#include "engine.h"
#include "cores/AudioEngine/Utils/AEMicrophone.h"

#include <map>
#include <memory>
#include <random>
#include <thread>
#include <vector>

// What hears the device: each speaker as far as it is, and the noise of a room (instead of Sinks/alsa/ALSAMicrophone.h)
namespace AE::MEASURE
{
struct FakeRoom
{
  std::map<AEChannel, double> metres;
  double noise{2e-5};
  std::atomic<double> goneAfterMs{0}; //!< somebody pulls the microphone out
  static FakeRoom& Get()
  {
    static FakeRoom room;
    return room;
  }
};

class Listener
{
public:
  enum class Trouble
  {
    NONE,
    BUSY,
    GONE,
    STRANGE,
  };
  static std::unique_ptr<Listener> Open(const Microphone& microphone, Trouble& why)
  {
    why = Trouble::BUSY;
    return microphone.device == "busy" ? nullptr : std::make_unique<Listener>();
  }
  unsigned int Rate() const { return 48000; }
  unsigned int Channels() const { return 2; } // (it is in the second one)
  Trouble Start()
  {
    m_from = NowMs();
    m_given = 0;
    m_mix.clear();
    m_after = m_from - 1000;
    return Trouble::NONE;
  }
  void Stop() {}
  Trouble Read(std::vector<float>& to)
  {
    std::this_thread::sleep_for(20ms);
    to.clear();
    FakeRoom& room = FakeRoom::Get();
    if (room.goneAfterMs > 0 && NowMs() - m_from > room.goneAfterMs)
      return Trouble::GONE;
    const double until = NowMs() - 120; // (what is still being given to the device may change)
    Device& d = Device::Get();
    {
      std::lock_guard<std::mutex> l(d.lock);
      for (Piece& p : d.pieces)
      {
        if (p.raw || p.data.empty() || p.playsAt <= m_after || p.playsAt >= until)
          continue;
        m_after = p.playsAt;
        // (one piece goes on where the other ended: its time is only to know which one it is)
        auto first = std::llround((p.playsAt - m_from) * 48);
        if (std::llabs(first - m_next) <= 96)
          first = m_next;
        m_next = first + static_cast<long long>(p.data.size() / p.frameSize);
        const auto channels = d.format.m_channelLayout.Count();
        for (unsigned int c = 0; c < channels; ++c)
        {
          const auto at = room.metres.find(d.format.m_channelLayout[c]);
          if (at == room.metres.end())
            continue;
          const auto late = std::llround(at->second / 343. * 48000);
          const auto level = static_cast<float>(1 / at->second);
          for (size_t i = 0; i < p.data.size() / p.frameSize; ++i)
          {
            float value;
            memcpy(&value, &p.data[i * p.frameSize + c * 4], 4);
            const long long n = first + static_cast<long long>(i) + late - static_cast<long long>(m_given);
            if (n < 0)
              continue;
            if (m_mix.size() <= static_cast<size_t>(n))
              m_mix.resize(n + 4800);
            m_mix[n] += value * level;
          }
        }
        // (a measurement is long, and nobody looks at it again)
        std::vector<uint8_t>().swap(p.data);
      }
    }
    const auto have = static_cast<long long>((until - m_from) * 48) - static_cast<long long>(m_given);
    if (have <= 0)
      return Trouble::NONE;
    if (m_mix.size() < static_cast<size_t>(have))
      m_mix.resize(have);
    std::normal_distribution<float> noise(0, static_cast<float>(room.noise));
    for (long long i = 0; i < have; ++i)
    {
      to.push_back(noise(m_random) * 0.01f);
      to.push_back(m_mix[i] + noise(m_random));
    }
    m_mix.erase(m_mix.begin(), m_mix.begin() + have);
    m_given += have;
    return Trouble::NONE;
  }

private:
  double m_from{0};
  double m_after{0};
  long long m_next{0};
  size_t m_given{0};
  std::vector<float> m_mix;
  std::mt19937 m_random{7};
};
} // namespace AE::MEASURE
