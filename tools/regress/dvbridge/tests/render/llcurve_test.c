// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the tone curve that Kodi takes for Low-Latency
// Dolby Vision from the setting videoscreen.hadesdvllcurve (dvbridge_ll_curve_of_setting(), dvbridge_placebo.h, which
// CWinSystemGbmGLESContext::DVLowLatencyTarget() reads the setting with). The options and the default are read from
// the settings.xml of the Kodi tree: the default is libplacebo's spline (2.0: measured closest to a studio's grade,
// where it was SMPTE ST 2094-10 Annex B.2 before), the same as the bridge's DVBRIDGE_LL_CURVE_SETTING_DEFAULT, which
// Kodi reads where there is no setting; each option gives a curve of its own (0 libplacebo's spline, 3 SMPTE ST
// 2094-10, 1 BT.2390 with the report's knee), none of them another's; a value that the setting does not offer gives
// the default's curve. Nothing is drawn: each curve is drawn by the mapping that the stages llnits (SMPTE ST 2094-10,
// BT.2390) and dtm (the spline) check.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: llcurve_test <settings.xml>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_placebo.h"

static int g_failures;
static void Check(int ok, const char* what)
{
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  if (argc != 2)
    return 2;
  FILE* f = fopen(argv[1], "rb");
  if (!f)
    return 2;
  fseek(f, 0, SEEK_END);
  const long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  char* xml = malloc((size_t)size + 1);
  if (!xml || fread(xml, 1, (size_t)size, f) != (size_t)size)
    return 2;
  xml[size] = 0;
  fclose(f);

  // the setting's block in settings.xml: its default and the values of its options
  const char* start = strstr(xml, "<setting id=\"videoscreen.hadesdvllcurve\"");
  const char* end = start ? strstr(start, "</setting>") : NULL;
  Check(start && end, "settings.xml: the setting videoscreen.hadesdvllcurve");
  if (!start || !end)
  {
    printf("FAILED: %d failed\n", g_failures);
    return 1;
  }
  int def = -1, values[16], n = 0;
  const char* d = strstr(start, "<default>");
  if (d && d < end)
    def = atoi(d + strlen("<default>"));
  for (const char* p = start; (p = strstr(p, "<option label=")) && p < end && n < 16; ++p)
  {
    const char* v = strchr(p, '>');
    if (v && v < end)
      values[n++] = atoi(v + 1);
  }
  printf("settings.xml: default %d, %d options:", def, n);
  for (int i = 0; i < n; ++i)
    printf(" %d (%s)", values[i], dvbridge_hdr10_curve_name(dvbridge_ll_curve_of_setting(values[i])));
  printf("\n");

  char what[200];
  Check(dvbridge_ll_curve_of_setting(def) == DVBRIDGE_HDR10_CURVE_SPLINE,
        "the default of the setting: libplacebo's spline");
  snprintf(what, sizeof what, "no setting at all (DVBRIDGE_LL_CURVE_SETTING_DEFAULT, what Kodi reads then, %d): the "
           "setting's default (%d)", DVBRIDGE_LL_CURVE_SETTING_DEFAULT, def);
  Check(DVBRIDGE_LL_CURVE_SETTING_DEFAULT == def, what);
  Check(n == 3, "three options: libplacebo's spline, SMPTE ST 2094-10 and BT.2390");
  int st2094 = 0, bt2390 = 0, spline = 0;
  for (int i = 0; i < n; ++i)
  {
    const enum dvbridge_hdr10_curve c = dvbridge_ll_curve_of_setting(values[i]);
    st2094 += c == DVBRIDGE_HDR10_CURVE_ST2094_10;
    bt2390 += c == DVBRIDGE_HDR10_CURVE_BT2390;
    spline += c == DVBRIDGE_HDR10_CURVE_SPLINE;
  }
  snprintf(what, sizeof what, "each curve the choice of one option, none of another's: SMPTE ST 2094-10 %d, BT.2390 %d, "
           "spline %d", st2094, bt2390, spline);
  Check(st2094 == 1 && bt2390 == 1 && spline == 1, what);
  Check(dvbridge_ll_curve_of_setting(1) == DVBRIDGE_HDR10_CURVE_BT2390, "1: BT.2390 with the report's knee");
  Check(dvbridge_ll_curve_of_setting(0) == DVBRIDGE_HDR10_CURVE_SPLINE, "0: libplacebo's spline");
  Check(dvbridge_ll_curve_of_setting(3) == DVBRIDGE_HDR10_CURVE_ST2094_10, "3: SMPTE ST 2094-10 Annex B.2");
  const int other[] = {2, 4, -1, 255};
  for (size_t i = 0; i < sizeof(other) / sizeof(*other); ++i)
  {
    int offered = 0;
    for (int j = 0; j < n; ++j)
      offered |= values[j] == other[i];
    snprintf(what, sizeof what, "%d, a value the setting does not offer: the default's curve", other[i]);
    Check(offered || dvbridge_ll_curve_of_setting(other[i]) == DVBRIDGE_HDR10_CURVE_SPLINE, what);
  }
  free(xml);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
