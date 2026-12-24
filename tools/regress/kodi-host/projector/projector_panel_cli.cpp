// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// projector_panel_cli: what somebody who looks at a projector sees of it and asks of it (xbmc/network/ProjectorPanel.cpp
// and ProjectorLink.cpp, built as they are), driven as CProjectorControl::Talk() drives it, against the projectors of
// projector_sims.py.
// usage: projector_panel_cli <jvc|adcp|sdcp|epson> <port> [op]...
//   look=1|0        somebody looks from now on, or nobody does
//   run=S           the thread of the control for S seconds at most, or until there is nothing left to ask
//   for=S           ... for S seconds, whatever is left
//   skip=S          the clock S seconds ahead (the panel's: the projector does not know)
//   set=item:value  memory=N  lens=step  power=0|1  unlock=0|1: asked, and what is said of it at once
//   told            all that is told of it
// What there is to write in the log (Diary()) is printed as "DIARY <line>" as it comes.
// The seconds between two talks, and before trying again, are fewer than the control's, to be quick.
#include "ProjectorPanel.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>

using namespace PROJECTOR;

namespace
{
double g_ahead = 0.0;
double Now()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() + g_ahead;
}

const char* Name(Outcome outcome)
{
  static const char* const NAMES[] = {"done", "waits", "not that", "locked", "off", "changing", "busy", "refused", "silent"};
  return NAMES[static_cast<int>(outcome)];
}

void Tell(const CPanel::Told& told)
{
  std::printf("TOLD power=%s\nTOLD problem=%s\nTOLD model=%s\nTOLD reading=%d\nTOLD lens=%d\n", PowerName(told.power),
              FailureName(told.problem), told.model.c_str(), told.reading, told.lensSeconds > 0.0);
  for (size_t i = 0; i < ITEMS; ++i)
    if (told.items[i].known)
      std::printf("ITEM %s %s\n", ITEM_IDS[i], told.items[i].value.c_str());
  for (const auto& [item, value] : told.refused)
    std::printf("REFUSED %s %s\n", IdOf(item), value.c_str());
  for (const auto& [item, value] : told.wanted)
    std::printf("WANTED %s %s\n", IdOf(item), value.c_str());
  for (const CPanel::Done& done : told.lately)
    std::printf("LATELY %u %s %s\n", done.number, done.ask.what == Ask::What::SET ? IdOf(done.ask.item) : "-", Name(done.outcome));
  // (what the rows of the TV show)
  for (const Item item : {Item::GAMMA, Item::PROFILE, Item::LASER})
    std::printf("SHOWN %s %s\n", IdOf(item), told.ValueOf(item).c_str());
  if (told.number)
    std::printf("LAST %u %s\n", told.number, Name(told.outcome));
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 3)
    return 2;
  const std::string kind = argv[1];
  const Brand brand = kind == "jvc"    ? Brand::JVC
                      : kind == "adcp" ? Brand::SONY_ADCP
                      : kind == "sdcp" ? Brand::SONY_SDCP
                                       : Brand::EPSON;
  const auto port = static_cast<uint16_t>(std::atoi(argv[2]));
  std::atomic<bool> stop{false};
  CPanel panel;
  panel.Reset(brand);
  std::unique_ptr<CSession> talk;
  bool looks = false;
  double after = 0.0;
  int turnedTo = -1;
  const auto end = [&]
  {
    if (!talk)
      return;
    talk->Close();
    talk.reset();
    after = Now() + 0.2;
  };
  // (as CProjectorControl::Talk())
  const auto turn = [&]
  {
    const double now = Now();
    if (!panel.Wants(now))
    {
      if (talk && panel.WaitMs(now) < 0)
        end();
      return;
    }
    const bool first = !talk;
    if (first)
    {
      if (now < after)
        return;
      talk = std::make_unique<CSession>(
          brand, "127.0.0.1", port, "", [](const std::string&) { return std::string(); },
          [](Line, const std::string& line) { std::printf("LOG %s\n", line.c_str()); }, &stop,
          Timeouts{1000, 1500, 3000, 3000, 20});
      const Result result = talk->Open();
      if (!result.Ok())
      {
        end();
        after += 0.3;
        panel.Unreachable(result, Now());
        return;
      }
    }
    const double until = now + 0.5;
    const CPanel::Turned turned = panel.Turn(*talk, first, Now, [until] { return Now() >= until; });
    if (turned.power >= 0)
      turnedTo = turned.power;
    if (turned.result.Ok())
    {
      if (!talk->IsOpen())
        end();
      return;
    }
    end();
    if (first)
      panel.Unreachable(turned.result, Now());
  };
  const auto diary = [&panel](bool all)
  {
    for (const std::string& line : panel.Diary(Now(), all))
      std::printf("DIARY %s\n", line.c_str());
  };
  const auto run = [&](double seconds, bool whole)
  {
    const double from = Now();
    while (Now() - from < seconds)
    {
      if (looks)
        panel.Watch(Now());
      turn();
      diary(false);
      if (!whole && !panel.Wants(Now()) && !panel.Now(Now()).reading)
        break;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::printf("RAN %.1f\n", Now() - from);
  };
  for (int i = 3; i < argc; ++i)
  {
    const std::string op = argv[i];
    const size_t is = op.find('=');
    const std::string name = op.substr(0, is);
    const std::string value = is == std::string::npos ? "" : op.substr(is + 1);
    const auto put = [&](const Ask& ask) { std::printf("PUT %s %s\n", op.c_str(), Name(panel.Put(ask, Now()))); };
    if (name == "look")
      looks = value == "1";
    else if (name == "run")
      run(std::atof(value.c_str()), false);
    else if (name == "for")
      run(std::atof(value.c_str()), true);
    else if (name == "skip")
      g_ahead += std::atof(value.c_str());
    else if (name == "told")
      Tell(panel.Now(Now()));
    else if (name == "unlock")
      panel.Unlock(value == "1", Now());
    else if (name == "memory")
      put({Ask::What::MEMORY, Item::MODE, "", std::atoi(value.c_str())});
    else if (name == "power")
      put({Ask::What::POWER, Item::MODE, "", std::atoi(value.c_str())});
    else if (name == "lens")
      put({Ask::What::LENS, Item::MODE, "", static_cast<int>(*LensMoveOf(value))});
    else if (name == "set")
      put({Ask::What::SET, *ItemOf(value.substr(0, value.find(':'))), value.substr(value.find(':') + 1), 0});
    std::fflush(stdout);
  }
  end();
  diary(true);
  std::printf("TURNED %d\n", turnedTo);
  return 0;
}
