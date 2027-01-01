#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades

"""Feed real decoder decisions to the presenter, skipping selected decoded pictures."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
codec = root / 'xbmc/cores/VideoPlayer/DVDCodecs/Video'
header = (codec / 'DVDVideoCodecFFmpeg.h').read_text()
decoder = (codec / 'DVDVideoCodecFFmpeg.cpp').read_text()
flags = (root / 'tools/dvbridge/dvbridge_hdr10plus.h').read_text().splitlines()
begin = decoder.index('void CDVDVideoCodecFFmpeg::MakeHdr10PlusMetadata(')
tag = decoder.index('  const bool own =', begin)
end = decoder.index('  const bool fillOn =', tag)
store = decoder.index('    picture->doviHdr10Plus = of;', end)
assert store < decoder.index('\n}', end)
print(r'''
#include <cstdio>
#include "windowing/gbm/DVHdr10PlusFill.h"
using Fill = KODI::WINDOWING::GBM::CDVHdr10PlusFill;
''')
for key in ('OWN', 'INCOMPLETE', 'NONE', 'KIND', 'CUT'):
    definition, = [s for s in flags if s.startswith('#define DVBRIDGE_HDR10PLUS_' + key + ' ')]
    print(definition)
    print(f'static_assert(Fill::{key} == DVBRIDGE_HDR10PLUS_{key});')
print('struct Decoder\n{')
for name in ('m_dvHdr10PlusSequence', 'm_dvHdr10PlusCut'):
    line, = [s for s in header.splitlines() if 'unsigned int ' + name in s]
    print(line)
print('  unsigned Tag(unsigned of)\n  {')
print(decoder[tag:end])
print(r'''
    return of;
  }
};
int main()
{
  unsigned checks = 0, failed = 0;
  auto check = [&](bool ok, const char* name) {
    ++checks;
    if (!ok)
    {
      ++failed;
      std::printf("FAIL: %s\n", name);
    }
  };
  Decoder decoder;
  Fill screen;
  constexpr auto own = Fill::OWN, missing = Fill::INCOMPLETE, cut = Fill::CUT;
  unsigned a[] = {0, 3079, 1228};
  Fill::Measured b{true, true, false, 4, 2457, 900};
  auto show = [&](unsigned k, Fill::Measured measurement = {}) {
    screen.Before(k);
    return screen.After(k, a, true, measurement);
  };
  auto first = show(decoder.Tag(own | cut));
  check(first.source == Fill::Source::HDR10PLUS, "complete scene");
  auto same = show(decoder.Tag(missing), b);
  check(!same.apply && same.source == Fill::Source::HDR10PLUS, "same scene without mastering");
  show(decoder.Tag(own));
  decoder.Tag(missing | cut); // the player discarded this picture
  auto visible = decoder.Tag(missing);
  const auto take = screen.Before(visible);
  auto out = screen.After(visible, a, true, b);
  check(take == Fill::Take::CUT, "measure from the first visible picture");
  check(out.apply && out.max == b.max && out.refresh && out.measuredSceneStarts,
        "do not retain the previous scene after dropping the cut");
  for (int i = 0; i < 14; ++i)
  {
    visible = decoder.Tag(missing);
    const auto next = screen.Before(visible);
    out = screen.After(visible, a, true, b);
    check(next == Fill::Take::DETECT && out.apply && out.max == b.max &&
          !out.measuredSceneStarts && !out.refresh, "one refresh per scene");
  }
  decoder.Tag(missing | cut);
  decoder.Tag(missing);
  const auto again = decoder.Tag(missing);
  auto wait = show(again);
  check(wait.measuredSceneStarts && wait.apply && wait.max == b.max,
        "second cut with a late measurement holds the last picture levels");
  b.max = 2222;
  b.refresh = true;
  out = show(decoder.Tag(missing), b);
  check(out.apply && out.max == 2222 && !out.measuredSceneStarts, "late measurement recovered");
  auto back = show(decoder.Tag(own));
  check(back.refresh && back.apply && back.max == a[1], "statistics recovered");
  check(decoder.Tag(missing) == missing, "no stale tag after own");
  check(decoder.Tag(Fill::NONE) == Fill::NONE, "missing metadata stays untagged");
  decoder.m_dvHdr10PlusSequence = ~(Fill::KIND | Fill::CUT);
  decoder.Tag(missing | cut);
  check(decoder.Tag(missing) > (Fill::KIND | Fill::CUT), "skip zero after rollover");
  std::printf("HDR10+ scene: %u checks, %u failed\n", checks, failed);
  return failed || checks != 24 ? 1 : 0;
}
''')
