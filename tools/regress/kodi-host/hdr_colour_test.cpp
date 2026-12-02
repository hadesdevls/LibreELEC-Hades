/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of the primaries and the matrix taken for a PQ or HLG picture whose stream leaves them
 * unspecified (utils/HdrColour.h, KODI::UTILS::InferHdrColour(), called by the demuxer and the decoders):
 *  - PQ or HLG without primaries: BT.2020; without a matrix, with BT.2020 primaries (given or taken): BT.2020 NCL, as
 *    ITU-R BT.2100 has them (Kodi took them as BT.709, by the size of the picture for the matrix);
 *  - a value that the stream gives is never changed (BT.709 primaries, a BT.709, constant luminance or ICtCp matrix);
 *  - nothing of another transfer (SDR, SDR of BT.2020, none).
 * With -DOLD_RULE the rule before (nothing taken): 4 of the 10 checks fail.
 *   g++ -std=c++20 -Wall -Wextra -Werror -I <kodi>/xbmc -o t hdr_colour_test.cpp && ./t
 */
#ifdef OLD_RULE
extern "C"
{
#include <libavutil/pixfmt.h>
}
namespace KODI::UTILS
{
inline bool InferHdrColour(AVColorTransferCharacteristic, AVColorPrimaries&, AVColorSpace&)
{
  return false;
}
} // namespace KODI::UTILS
#else
#include "utils/HdrColour.h"
#endif

#include <cstdio>
#include <string>

static int g_checks = 0, g_failures = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
  else
    std::printf("ok: %s\n", what.c_str());
}

static void Case(const char* what,
                 AVColorTransferCharacteristic trc,
                 AVColorPrimaries prim,
                 AVColorSpace space,
                 AVColorPrimaries wantPrim,
                 AVColorSpace wantSpace,
                 bool wantTaken)
{
  AVColorPrimaries p = prim;
  AVColorSpace s = space;
  const bool taken = KODI::UTILS::InferHdrColour(trc, p, s);
  Check(p == wantPrim && s == wantSpace && taken == wantTaken,
        std::string(what) + ": primaries " + std::to_string(p) + " (want " + std::to_string(wantPrim) +
            "), matrix " + std::to_string(s) + " (want " + std::to_string(wantSpace) + "), taken " +
            std::to_string(taken));
}

int main()
{
  Case("PQ without primaries or matrix", AVCOL_TRC_SMPTE2084, AVCOL_PRI_UNSPECIFIED, AVCOL_SPC_UNSPECIFIED,
       AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_NCL, true);
  Case("PQ of BT.2020 without a matrix", AVCOL_TRC_SMPTE2084, AVCOL_PRI_BT2020, AVCOL_SPC_UNSPECIFIED,
       AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_NCL, true);
  Case("HLG without primaries or matrix", AVCOL_TRC_ARIB_STD_B67, AVCOL_PRI_UNSPECIFIED, AVCOL_SPC_UNSPECIFIED,
       AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_NCL, true);
  Case("PQ with ICtCp and no primaries: the matrix kept", AVCOL_TRC_SMPTE2084, AVCOL_PRI_UNSPECIFIED,
       AVCOL_SPC_ICTCP, AVCOL_PRI_BT2020, AVCOL_SPC_ICTCP, true);
  Case("PQ with BT.709 primaries given, no matrix: nothing taken", AVCOL_TRC_SMPTE2084, AVCOL_PRI_BT709,
       AVCOL_SPC_UNSPECIFIED, AVCOL_PRI_BT709, AVCOL_SPC_UNSPECIFIED, false);
  Case("PQ of BT.2020 with a BT.709 matrix given: kept", AVCOL_TRC_SMPTE2084, AVCOL_PRI_BT2020, AVCOL_SPC_BT709,
       AVCOL_PRI_BT2020, AVCOL_SPC_BT709, false);
  Case("PQ of BT.2020, constant luminance: kept", AVCOL_TRC_SMPTE2084, AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_CL,
       AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_CL, false);
  Case("SDR (BT.709 transfer) without primaries or matrix: nothing", AVCOL_TRC_BT709, AVCOL_PRI_UNSPECIFIED,
       AVCOL_SPC_UNSPECIFIED, AVCOL_PRI_UNSPECIFIED, AVCOL_SPC_UNSPECIFIED, false);
  Case("SDR of BT.2020 (BT2020_10) without a matrix: nothing", AVCOL_TRC_BT2020_10, AVCOL_PRI_BT2020,
       AVCOL_SPC_UNSPECIFIED, AVCOL_PRI_BT2020, AVCOL_SPC_UNSPECIFIED, false);
  Case("no transfer: nothing", AVCOL_TRC_UNSPECIFIED, AVCOL_PRI_UNSPECIFIED, AVCOL_SPC_UNSPECIFIED,
       AVCOL_PRI_UNSPECIFIED, AVCOL_SPC_UNSPECIFIED, false);
  std::printf("%d checks, %d failed\n%s\n", g_checks, g_failures, g_failures ? "FAILED" : "PASSED");
  return g_failures != 0;
}
