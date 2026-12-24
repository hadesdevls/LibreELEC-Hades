// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The display that the notice of a start with several displays names (packages/mediacenter/kodi/hades/which-display.h),
// against the rule of the Kodi that it is built with (DRMOutputChoice.h): on 20000 made-up computers, whenever it gives
// an answer, Kodi takes that same display whatever is found out later (which of the outputs that are off come on, which
// displays take Dolby Vision); and on the computers there are, what it says.
#include "which-display.h"

#include <cstdio>
#include <random>

using namespace HADES;

namespace
{
int passed = 0, failed = 0;

void Check(const char* what, bool ok)
{
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  ++(ok ? passed : failed);
}

DRMOutput Out(const char* name, bool on = true, const char* device = "i915")
{
  DRMOutput o;
  o.name = name;
  o.type = o.name.substr(0, o.name.rfind('-'));
  o.device = device;
  o.connected = true;
  o.usable = on;
  return o;
}

// Kodi, once everything is known
std::pair<int, int> Kodi(const std::vector<Card>& cards, const std::string& asked, unsigned on, unsigned dv)
{
  std::vector<std::vector<DRMOutput>> all;
  unsigned bit = 0;
  for (const Card& card : cards)
  {
    all.push_back(card.outputs);
    for (DRMOutput& o : all.back())
    {
      o.usable = o.connected && (o.usable || (on >> bit & 1));
      o.dolbyVision = dv >> bit++ & 1;
    }
  }
  const int device = BestDevice(all, asked);
  return {device, device < 0 ? -1 : BestOutput(all[device], asked)};
}

std::string Name(const std::vector<Card>& cards, const std::string& asked = "Default")
{
  const auto a = WhichDisplay(cards, asked);
  return a ? std::to_string(a->first) + " " + cards[a->first].outputs[a->second].name : "not sure";
}
} // namespace

int main()
{
  std::mt19937 rnd{20261222};
  const char* types[] = {"HDMI-A", "HDMI-A", "DP", "DP", "eDP", "DVI-D"};
  int answers = 0, wrong = 0;
  for (int n = 0; n < 20000; ++n)
  {
    std::vector<Card> cards(1 + rnd() % 3);
    std::vector<std::string> names{"Default", "Default", "HDMI-A-9"};
    unsigned outputs = 0;
    for (std::size_t c = 0; c < cards.size(); ++c)
      for (unsigned i = rnd() % 4; i > 0 && outputs < 6; --i, ++outputs)
      {
        DRMOutput o = Out((types[rnd() % 6] + std::string("-") + std::to_string(i)).c_str(), rnd() % 4 > 0,
                          c ? "nvidia-drm" : "i915");
        o.connected = rnd() % 4 > 0;
        o.usable = o.connected && o.usable;
        o.nonDesktop = rnd() % 16 == 0;
        cards[c].outputs.push_back(o);
        names.push_back(o.name);
        names.push_back(QualifiedOutputName(o));
      }
    const std::string asked = names[rnd() % names.size()];
    const auto said = WhichDisplay(cards, asked);
    if (!said)
      continue;
    ++answers;
    bool same = true;
    for (unsigned on = 0; on < 1u << outputs; ++on)
      for (unsigned dv = 0; dv < 1u << outputs; ++dv)
      {
        const auto took = Kodi(cards, asked, on, dv);
        same = same && (took.first < 0 || took == *said);
      }
    wrong += !same;
  }
  std::printf("%d answers on 20000 computers, %d of them not the display that Kodi can take\n", answers, wrong);
  Check("an answer is always the display that Kodi takes", wrong == 0);
  Check("and there are answers", answers > 5000);

  const Card tv{true, {Out("HDMI-A-1")}};
  Check("a TV and a monitor: the TV", Name({{true, {Out("DP-1"), Out("HDMI-A-1")}}}) == "0 HDMI-A-1");
  Check("a laptop with a TV on its other card: the TV", Name({{true, {Out("eDP-1")}}, tv}) == "1 HDMI-A-1");
  Check("two on HDMI: not sure, one may take Dolby Vision", Name({{true, {Out("HDMI-A-1"), Out("HDMI-A-2")}}}) == "not sure");
  Check("two on HDMI, one asked for in the settings: that one",
        Name({{true, {Out("HDMI-A-1"), Out("HDMI-A-2")}}}, "HDMI-A-2") == "0 HDMI-A-2");
  Check("one asked for that is not there: as without it",
        Name({{true, {Out("DP-1"), Out("HDMI-A-1")}}}, "HDMI-A-3") == "0 HDMI-A-1");
  Check("a TV that is off, and a monitor that is on: not sure", Name({{true, {Out("DP-1"), Out("HDMI-A-1", false)}}}) == "not sure");
  Check("a TV that is on, and a monitor that is off: the TV", Name({{true, {Out("DP-1", false), Out("HDMI-A-1")}}}) == "0 HDMI-A-1");
  Check("a display on a card that Kodi may not be able to use: not sure", Name({tv, {false, {Out("DP-1")}}}) == "not sure");
  Card bare{false, {Out("DP-1")}};
  bare.outputs[0].connected = bare.outputs[0].usable = false;
  Check("such a card with nothing connected does not matter", Name({bare, tv}) == "1 HDMI-A-1");
  Check("nothing connected: not sure", Name({{true, {}}}) == "not sure");
  Check("nothing on yet: not sure", Name({{true, {Out("DP-1", false), Out("HDMI-A-1", false)}}}) == "not sure");
  std::printf("WHICH-DISPLAY: %d checks passed, %d failed\n", passed, failed);
  return failed != 0;
}
