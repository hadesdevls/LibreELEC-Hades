// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// Which display Kodi is going to show itself on, before it starts: kodi-display-notice says it on the others. The rule is
// Kodi's own (windowing/gbm/drm/DRMOutputChoice.h, which this is built with), not a copy that could part from it. Kodi
// then knows two things that are not known yet, or that only it can tell: whether an output that is connected and off is
// on once every card was looked at, and whether the display of an HDMI output takes Dolby Vision Standard, which is
// ahead of one that does not. So the rule is asked for every case that those two can make, and an answer counts only
// where it is the same in all of them: a notice that names the wrong screen would be worse than one that names none.
#pragma once

#include "windowing/gbm/drm/DRMOutputChoice.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace HADES
{
using KODI::WINDOWING::GBM::BestDevice;
using KODI::WINDOWING::GBM::BestOutput;
using KODI::WINDOWING::GBM::DRMOutput;

// One card: its outputs, each with whether something drives it now (usable); fit: Kodi can show itself with it
struct Card
{
  bool fit{true};
  std::vector<DRMOutput> outputs;
};

// The card and the output that Kodi takes whatever is not known, or nothing. asked: the monitor of its settings
inline std::optional<std::pair<int, int>> WhichDisplay(const std::vector<Card>& cards, const std::string& asked)
{
  std::vector<std::vector<DRMOutput>> now;
  std::vector<std::pair<int, int>> hdmi{{-1, -1}}; // (the display that takes Dolby Vision: none, or each of them)
  for (const Card& card : cards)
  {
    now.push_back(card.outputs);
    for (std::size_t i = 0; i < card.outputs.size(); ++i)
    {
      // (what Kodi makes of a card that it may not be able to use is not known here)
      if (card.outputs[i].connected && !card.fit)
        return std::nullopt;
      if (card.outputs[i].connected && card.outputs[i].type == "HDMI-A")
        hdmi.emplace_back(static_cast<int>(now.size() - 1), static_cast<int>(i));
    }
  }

  std::optional<std::pair<int, int>> answer;
  for (const bool on : {false, true})
    for (const auto& [card, output] : hdmi)
    {
      auto devices = now;
      for (std::size_t i = 0; i < devices.size(); ++i)
        for (std::size_t j = 0; j < devices[i].size(); ++j)
        {
          DRMOutput& one = devices[i][j];
          one.usable = one.connected && (on || one.usable);
          one.dolbyVision = static_cast<int>(i) == card && static_cast<int>(j) == output;
        }
      const int device = BestDevice(devices, asked);
      if (device < 0)
        return std::nullopt; // (nothing is on yet: what comes on first is not known)
      const std::pair<int, int> best{device, BestOutput(devices[device], asked)};
      if (answer && *answer != best)
        return std::nullopt;
      answer = best;
    }
  return answer;
}
} // namespace HADES
