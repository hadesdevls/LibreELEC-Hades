#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""film_page.py <Kodi source>: what the page of the film says of each output, and until when the picture is changing.

OutputDeniedBy() of DVPlaybackPolicy.h for every kind of video and of display, against the rule that decided which
outputs were offered before it said why one is not; and dialogs/HadesFilm.h, without the window. Each of the changes
listed below must make the same checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import subprocess
import sys
import tempfile

TESTS = r'''
#include "dialogs/HadesFilm.h"
#include <cstdio>
#include <set>
using namespace DVBRIDGE;
using namespace KODI::HADES::FILM;
using namespace std::chrono_literals;
int checks = 0, bad = 0;
void is(bool ok, const char* what) { ++checks; if (!ok) { ++bad; std::printf("FAILED %s\n", what); } }

// The rule of 3.0 (DVBRIDGE::OutputChoiceAvailable()), as it was
bool Before(OutputChoice choice, const OutputFacts& f)
{
  if (!ChoiceOffered(choice, f.source, f.profile, f.compatibility, f.dual))
    return false;
  if (choice == OutputChoice::SDR)
  {
    if (!f.sendsHdr)
      return false;
    return f.source != ChoiceSource::DOLBY_VISION || !BaseLayerIsNoPicture(f.profile, f.compatibility) ||
           f.conversionToSdr;
  }
  if (f.source == ChoiceSource::HDR10 || f.source == ChoiceSource::HDR10PLUS || f.source == ChoiceSource::HLG)
    return choice == OutputChoice::AUTOMATIC || (!f.stereo && f.native);
  if (f.stereo && (NativeChoice(choice) || choice == OutputChoice::HDR10PLUS))
    return false;
  if (choice == OutputChoice::MEASURED)
    return f.own && f.native;
  if (choice == OutputChoice::DOLBY_VISION || choice == OutputChoice::HDR10PLUS)
    return f.dualNative && f.dualHdr10Plus;
  if (choice != OutputChoice::HDR10 && choice != OutputChoice::REBUILT_HDR10 &&
      choice != OutputChoice::REBUILT_HDR10PLUS)
    return true;
  if (choice == OutputChoice::REBUILT_HDR10PLUS)
    return RebuiltHdr10PlusOffered(f.conversion, f.hdr10Plus, f.mapped);
  return f.conversion;
}

int main()
{
  constexpr OutputChoice ALL[] = {OutputChoice::AUTOMATIC, OutputChoice::HDR10, OutputChoice::KODI, OutputChoice::MEASURED,
    OutputChoice::DOLBY_VISION, OutputChoice::HDR10PLUS, OutputChoice::REBUILT_HDR10, OutputChoice::REBUILT_HDR10PLUS, OutputChoice::SDR};
  constexpr ChoiceSource SOURCES[] = {ChoiceSource::NONE, ChoiceSource::DOLBY_VISION, ChoiceSource::HDR10, ChoiceSource::HDR10PLUS, ChoiceSource::HLG};
  constexpr std::pair<int, int> LAYERS[] = {{5, 0}, {7, 6}, {8, 1}, {8, 4}, {10, 0}, {10, 1}, {0, 0}};
  long cases = 0;
  bool same = true, said = true, first = true;
  std::set<OutputDenied> why;
  for (const auto source : SOURCES)
    for (const auto& [profile, compatibility] : LAYERS)
      for (unsigned bits = 0; bits < (1u << 11); ++bits)
      {
        const auto on = [bits](int n) { return (bits >> n & 1) != 0; };
        const OutputFacts f{source, profile, compatibility, on(0), on(1), on(2), on(3), on(4), on(5), on(6), on(7), on(8), on(9), on(10)};
        for (const auto choice : ALL)
        {
          const auto denied = OutputDeniedBy(choice, f);
          same = same && (denied == OutputDenied::NONE) == Before(choice, f);
          why.insert(denied);
          // Each reason that is shown has its words, and they are true of what decided it.
          const bool shown = denied != OutputDenied::NONE && denied != OutputDenied::NOT_OFFERED && denied != OutputDenied::SAME;
          said = said && shown == (TextOf(denied) != 0) && TextOf(choice, source) != 0;
          const bool rebuilt = choice == OutputChoice::REBUILT_HDR10PLUS;
          said = said && (denied != OutputDenied::STEREO || f.stereo) && (denied != OutputDenied::ALREADY_SDR || !f.sendsHdr) &&
                 (denied != OutputDenied::MAPPED || (f.mapped && f.hdr10Plus && f.conversion)) &&
                 (denied != OutputDenied::NO_HDR10PLUS || (rebuilt ? !f.hdr10Plus : !f.dualHdr10Plus)) &&
                 (denied != OutputDenied::NO_NATIVE || (choice == OutputChoice::DOLBY_VISION && f.source == ChoiceSource::DOLBY_VISION ? !f.dualNative : !f.native)) &&
                 (denied != OutputDenied::NO_CONVERSION || (choice == OutputChoice::SDR ? !f.conversionToSdr : !f.conversion));
          ++cases;
        }
        first = first && OutputDeniedBy(OutputChoice::AUTOMATIC, f) == OutputDenied::NONE;
      }
  is(cases == 5L * 7 * 2048 * 9, "every case"); is(same, "the outputs offered are those of before");
  is(said, "each reason is the true one, with its words"); is(first, "as the settings say, always");
  is(why.size() == 9, "every reason comes up");
  is(TextOf(OutputChoice::KODI, ChoiceSource::DOLBY_VISION) == 67641 && TextOf(OutputChoice::KODI, ChoiceSource::HDR10) == 67642, "what is lost, only where it is");
  is(TextOf(OutputChoice::DOLBY_VISION, ChoiceSource::DOLBY_VISION) == 67644 && TextOf(OutputChoice::DOLBY_VISION, ChoiceSource::HLG) == 67643, "its own data, or made from others");

  const auto option = [](int value, const char* denied, bool on = false) { return Option{value, "", "", denied, on, false}; };
  const auto sorted = InOrder({option(1, ""), option(2, "no"), option(3, "", true), option(4, "no"), option(5, "")});
  std::string order; for (const auto& o : sorted) order += std::to_string(o.value);
  is(order == "13524", "what cannot be had is last"); is(PlaceOf(sorted) == 1, "the place of what is on");
  is(PlaceOf({}) == 0 && PlaceOf({option(1, "")}) == 0, "or the first one");

  using U = decltype(CChanging::Clock::now());
  const U t{};
  CChanging c;
  is(!c.On("dv", t), "nothing changes by itself");
  c.Begin("dv", t);
  is(c.On("dv", t + 100ms) && c.On("", t + 800ms) && c.On("", t + 2500ms), "while the video opens again");
  is(c.On("hdr10", t + 3s) && c.On("hdr10", t + 3800ms), "and until the new picture stays");
  is(!c.On("hdr10", t + 4s), "then it is there"); is(!c.On("dv", t + 5s), "and what comes later is not of this change");
  c.Begin("dv", t); is(c.On("dv", t + 3400ms) && !c.On("dv", t + 3600ms), "what goes out the same is not waited for long");
  c.Begin("dv", t);
  bool on = true;
  for (int ms = 100; ms < 12000; ms += 500)
    on = on && c.On(ms / 500 % 2 ? "a" : "b", t + std::chrono::milliseconds(ms));
  is(on && !c.On("a", t + 12s), "one that never stays still is not waited for for ever");
  c.Begin("dv", t); c.End(); is(!c.On("dv", t), "it was refused");
  is(TextOfUpscaler(0) == 67653 && TextOfUpscaler(-1) == 0 && TextOfUpscaler(6) == 67660 && TextOfUpscaler(7) == 67660 && TextOfUpscaler(5) == 67660, "the words of the upscalers");

  const auto track = [](const char* language, const char* name, size_t number) { return TrackName(language, "Unknown", name, "Audio", number); };
  is(track("English", "Commentary", 2) == "English" && track("English", "", 0) == "English", "a track is called by its language");
  is(track("Unknown", "Commentary", 2) == "Commentary" && track("", "Commentary", 0) == "Commentary", "or by its own name");
  is(track("Unknown", "", 2) == "Audio 2" && track("", "Unknown", 1) == "Audio 1", "or by its place, and never Unknown");
  is(track("Unknown", "Unknown", 0).empty() && track("", "", 0).empty(), "the only one needs no name");
  std::printf("%d %d\n", bad, checks);
  return bad != 0;
}
'''
POLICY = 'cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h'
FILM = 'dialogs/HadesFilm.h'
FILES = (POLICY, FILM, 'cores/VideoPlayer/VideoRenderers/UpscalerChoice.h')
CHANGES = (
    (POLICY, 'if (!f.sendsHdr)\n      return OutputDenied::ALREADY_SDR;', 'if (!f.sendsHdr)\n      return OutputDenied::NONE;'),
    (POLICY, 'if (choice == OutputChoice::AUTOMATIC || (!f.stereo && f.native))', 'if (choice == OutputChoice::AUTOMATIC || f.native)'),
    (POLICY, ': f.stereo                   ? OutputDenied::STEREO', ': false                      ? OutputDenied::STEREO'),
    (POLICY, 'return !f.own     ? OutputDenied::NOT_OFFERED\n           :', 'return'),
    (POLICY, 'if (f.dualNative && f.dualHdr10Plus)', 'if (f.dualNative || f.dualHdr10Plus)'),
    (POLICY, 'return f.dualHdr10Plus ? OutputDenied::SAME : OutputDenied::NO_HDR10PLUS;', 'return OutputDenied::NO_HDR10PLUS;'),
    (POLICY, 'if (!f.conversion)\n    return OutputDenied::NO_CONVERSION;', ''),
    (POLICY, 'return f.hdr10Plus ? OutputDenied::MAPPED : OutputDenied::NO_HDR10PLUS;', 'return OutputDenied::MAPPED;'),
    (FILM, 'return dv ? 67641 : 67642;', 'return 67642;'),
    (FILM, 'return o.denied.empty(); });', 'return !o.denied.empty(); });'),
    (FILM, 'now - m_moved >= STILL', 'true'),
    (FILM, '!m_last.empty() && m_last != m_before', 'm_last != m_before'),
    (FILM, 'const bool same = m_last == m_before && now - m_began >= SAME;', 'const bool same = false;'),
    (FILM, ' || now - m_began >= LONGEST', ''),
    (FILM, '!language.empty() && language != unknown', '!language.empty()'),
    (FILM, '!name.empty() && name != unknown', '!name.empty()'),
    (FILM, 'return number ? kind + " " + std::to_string(number) : std::string();', 'return kind + " " + std::to_string(number);'),
)


def run(tree, change=None):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name in FILES:
            text = (tree / 'xbmc' / name).read_text()
            if change and change[0] == name:
                if text.count(change[1]) != 1:
                    raise ValueError(f'{name}: expected once: {change[1]!r}')
                text = text.replace(change[1], change[2])
            (work / name).parent.mkdir(parents=True, exist_ok=True)
            (work / name).write_text(text)
        (work / 't.cpp').write_text(TESTS)
        subprocess.run(['g++', '-std=c++20', '-O1', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', work,
                        work / 't.cpp', '-o', work / 't'], check=True, cwd=work)
        return subprocess.run([work / 't'], capture_output=True, text=True, timeout=60)


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve()
    got = run(tree)
    if got.returncode:
        print(got.stdout + got.stderr, file=sys.stderr)
    bad, checks = got.stdout.split()[-2:]
    print(f'Film page failures: {bad}/{checks}')
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        caught = list(pool.map(lambda change: run(tree, change).returncode != 0, CHANGES))
    for change, how in zip(CHANGES, caught):
        if not how:
            print('Not caught:', change[1], file=sys.stderr)
    print(f'Changes caught: {sum(caught)}/{len(caught)}')
    sys.exit(bad != '0' or not all(caught))
