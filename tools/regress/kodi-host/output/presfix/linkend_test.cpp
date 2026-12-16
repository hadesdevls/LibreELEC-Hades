// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: native output on a link that the kernel marks Bad ends where the driver refuses the commit of
// the output as it is, and the ordinary output comes back (drm/LinkStatus.h: EndsNativeOutput(), as
// CWinSystemGbm::LookAtLinkStatus() and CWinSystemGbmGLESContext::PresentRender() use it).
//
// So it is on i915 where the LSPCON of the board, a MegaChips MCDP2800, carries Dolby Vision in its level-shifter
// mode and the chip did not settle in that mode: the driver puts it back in its protocol converter mode, marks the
// link Bad, and refuses the tunnel on the DisplayPort output that follows (linux-9835). Kept, the display would stay
// without a picture until the video ends.
//
// What is checked, with the model of linkbad_model.h: native output ends at the first refusal, once, and the
// ordinary output gets its link set Good by the commit that is due after the refused one, without giving up; the
// same refusal without native output is bounded as before and ends nothing; a commit that the driver took, or a
// link training that fails again after one, never ends native output; and the rule alone, for each kind of look.
//
// g++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined -I<kodi>/xbmc/windowing/gbm linkend_test.cpp
#include "linkbad_model.h"

namespace
{
// The driver refuses the output as it is while native output has it
void Ends()
{
  Sim s;
  s.native = true;
  s.k.refuseTunnel = true;
  s.k.MarkBad();
  s.RunTo(20000);
  Check(s.nativeEnds.size() == 1 && s.nativeEnds[0] == 0,
        "refused with native output: it ends at the first refusal, once (" + std::to_string(s.nativeEnds.size()) +
            ")");
  Check(s.k.Link() == GOOD && s.Count(Verdict::GOOD_AGAIN) == 1 && s.Count(Verdict::GIVE_UP) == 0 &&
            s.r.Attempts() == 2,
        "... and the link of the ordinary output is set Good by the next commit of the budget: " + s.Said());

  Sim o;
  o.k.refuseTunnel = true;
  o.k.MarkBad();
  o.RunTo(60000);
  Check(o.nativeEnds.empty() && o.k.commits == static_cast<int>(ATTEMPTS) && o.Count(Verdict::GIVE_UP) == 1 &&
            o.k.Link() == BAD,
        "the same refusal without native output: bounded as before, nothing ended: " + o.Said());

  Sim t;
  t.native = true;
  t.k.MarkBad();
  t.RunTo(20000);
  Check(t.nativeEnds.empty() && t.native && t.k.Link() == GOOD,
        "a commit that the driver took: native output stays: " + t.Said());

  Sim f;
  f.native = true;
  f.k.trainingFails = 1;
  f.k.MarkBad();
  f.RunTo(20000);
  Check(f.nativeEnds.empty() && f.native && f.k.Link() == GOOD && f.Count(Verdict::STILL_BAD) == 1,
        "a link training that fails again after a commit that was taken: native output stays: " + f.Said());
}

// The rule alone
void Rule()
{
  Check(EndsNativeOutput(Look{Verdict::COMMIT, EINVAL, 1}, true), "a refused commit with native output: it ends");
  Check(!EndsNativeOutput(Look{Verdict::COMMIT, EINVAL, 1}, false), "... not without native output");
  Check(!EndsNativeOutput(Look{Verdict::COMMIT, 0, 1}, true), "a commit that was taken: native output stays");
  for (const Verdict v : {Verdict::NOTHING, Verdict::ABSENT, Verdict::GONE, Verdict::OFF, Verdict::KODI_MODESET,
                          Verdict::WAIT, Verdict::STILL_BAD, Verdict::GOOD_AGAIN, Verdict::GIVE_UP, Verdict::STOPPED})
    Check(!EndsNativeOutput(Look{v, 0, 0}, true), std::string("no commit (") + Name(v) + "): native output stays");
}
} // namespace

int main()
{
  Ends();
  Rule();
  std::printf("LINKEND-TEST: %d checks, %d failed\n", g_checks, g_failures);
  if (g_failures == 0)
    std::printf("LINKEND-TEST PASSED\n");
  return g_failures == 0 ? 0 : 1;
}
