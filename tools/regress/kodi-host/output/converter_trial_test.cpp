// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Host test. Pass xbmc/windowing/gbm/drm as the include directory.
#include "DVConverter.h"

#include <cassert>
#include <iostream>

namespace C = KODI::WINDOWING::GBM::DV_CONVERTER;

int main()
{
  const C::TestLink link{115, 9, 12, "chip-A", "display-A"};
  assert(link.Matches(115, 9, 12, "chip-A", "display-A"));
  assert(!link.Matches(116, 9, 12, "chip-A", "display-A"));
  assert(!link.Matches(115, 9, 12, "chip-B", "display-A"));
  assert(!link.Matches(115, 9, 12, "chip-A", "display-B"));
  assert(!link.Matches(115, 9, 12, "chip-A", ""));
  assert(!link.Matches(115, 11, 12, "chip-A", "display-A"));
  assert(!link.Matches(115, 9, 14, "chip-A", "display-A"));
  std::cout << "ok: same output, different port, chip, EDID, disconnect, reconnect, loss of DV\n";
  assert(!C::TestAnswer(true, 499, true, false, false));
  assert(C::TestAnswer(true, 500, true, false, false));
  std::cout << "ok: button guard on either side of 500 ms\n";
  assert(C::TestAnswer(true, 3000, false, true, false));
  assert(C::TestAnswer(true, 15000, false, false, true));
  assert(!C::TestAnswer(true, 15000, true, false, true));
  assert(!C::TestAnswer(true, 1000, false, false, false));
  assert(!C::TestAnswer(false, 1000, true, false, false));
  assert(!C::TestAnswer(true, 1000, true, true, false));
  std::cout << "ok: explicit No, timeout, conflicting Yes, Esc, replacement, conflicting buttons\n";
  assert(C::TestUnavailable(false, {}, false, false));
  assert(C::TestUnavailable(true, {}, false, false));
  assert(C::TestUnavailable(true, 0, true, false));
  assert(C::TestUnavailable(true, 1, false, false));
  assert(C::TestUnavailable(true, 1, true, false));
  assert(C::TestUnavailable(true, 4, true, true));
  for (const int v : {1, 2, 3})
    assert(!C::TestUnavailable(true, v, true, true));
  std::cout << "ok: missing property, unknown, absent, missing identity, eligible statuses 1-3\n";
}
