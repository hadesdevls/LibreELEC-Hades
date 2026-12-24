// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the defaults of the mappings of Dolby Vision that
// were decided by measurement (2.0), and the choices around them, as Kodi takes them:
// - the curve of Dolby Vision mapped to an HDR display (videoscreen.hadesdvhdr10curve, dvbridge_hdr10_curve_of_setting()):
//   automatic by default, libplacebo's spline for Dolby Vision and BT.2390 for HDR10, HDR10+ and HLG, with SMPTE ST
//   2094-10 an option of its own;
// - the trim pass by output (dvbridge_hdr10_mapping_set_trims()): on by default for an HDR display
//   (videoscreen.hadesdvtrimpasshdr), off for SDR (videoscreen.hadesdvtrimpass), and why it is off where it is;
// - the curve of Dolby Vision mapped to SDR (videoscreen.hadesdvsdrcurve, dvbridge_sdr_curve_of_setting(),
//   dvbridge_sdr_auto_curve()): automatic by default, held to every display that was measured (its white, its gamma
//   and the curve that came closer to the studios' own SDR grades there), to the three named displays
//   (dvbridge_sdr_mapping_for()) and to custom ones of their values (dvbridge_sdr_mapping_custom()); the tone mapping
//   method of a video "BT.2390, libplacebo's knee" still decides, and HDR10, HDR10+ and HLG mapped to SDR keep their
//   curve.
// The defaults and the options are read from the settings.xml given and held to the bridge's constants. Nothing is
// drawn: this is which curve and which trims, not what they draw. Each check is named "<id>: ..." so that a mutant
// can be held to the check it must break.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED".
// Usage: dvdefaults_test <settings.xml>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_placebo.h"

static int g_failures;
static void Check(int ok, const char* id, const char* what)
{
  printf("%s %s: %s\n", ok ? "ok:  " : "FAIL:", id, what);
  if (!ok)
    ++g_failures;
}

// a setting of settings.xml: its default (an integer, or 1/0 for true/false) and the values of its options
struct Setting
{
  int found;
  int def;
  int values[16];
  int n;
};

static struct Setting Read(const char* xml, const char* id)
{
  struct Setting s = {0, -1, {0}, 0};
  char key[160];
  snprintf(key, sizeof key, "<setting id=\"%s\"", id);
  const char* start = strstr(xml, key);
  const char* end = start ? strstr(start, "</setting>") : NULL;
  if (!start || !end)
    return s;
  s.found = 1;
  const char* d = strstr(start, "<default>");
  if (d && d < end)
  {
    d += strlen("<default>");
    s.def = !strncmp(d, "true<", 5) ? 1 : !strncmp(d, "false<", 6) ? 0 : atoi(d);
  }
  for (const char* p = start; (p = strstr(p, "<option label=")) && p < end && s.n < 16; ++p)
  {
    const char* v = strchr(p, '>');
    if (v && v < end)
      s.values[s.n++] = atoi(v + 1);
  }
  return s;
}

static int Offers(const struct Setting* s, int value)
{
  for (int i = 0; i < s->n; ++i)
    if (s->values[i] == value)
      return 1;
  return 0;
}

// the options are exactly these values, each once
static int OffersExactly(const struct Setting* s, const int* values, int n)
{
  if (s->n != n)
    return 0;
  for (int i = 0; i < n; ++i)
  {
    int count = 0;
    for (int j = 0; j < s->n; ++j)
      count += s->values[j] == values[i];
    if (count != 1)
      return 0;
  }
  return 1;
}

static const char* Name(enum dvbridge_hdr10_curve c)
{
  return c == DVBRIDGE_HDR10_CURVE_BT2390               ? "BT.2390"
         : c == DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS    ? "spline with the shadows of BT.2390"
         : c == DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO ? "BT.2390 with libplacebo's knee"
         : c == DVBRIDGE_HDR10_CURVE_ST2094_10         ? "SMPTE ST 2094-10"
         : c == DVBRIDGE_HDR10_CURVE_SPLINE            ? "spline"
                                                        : "another";
}

// the displays measured: the white (cd/m2) and the gamma of a custom SDR display, and the curve of Dolby Vision that
// came closer to the studios' own SDR grades of two open films seen on it (Delta E ITP; the rule: closer on average in
// each film, no band of brightness of the master further by 1 or more; else the curve of before, BT.2390). At 100 cd/m2
// and gamma 2.4 (3.0), the spline with the shadows of BT.2390: closer than libplacebo's knee in each film and to a
// licensed decoder, and further in no band of brightness; at 203 it was further
static const struct
{
  float white, gamma;
  enum dvbridge_hdr10_curve curve;
} kMeasured[] = {
    {50.0f, 1.8f, DVBRIDGE_HDR10_CURVE_BT2390},
    {100.0f, 1.8f, DVBRIDGE_HDR10_CURVE_BT2390},
    {150.0f, 1.8f, DVBRIDGE_HDR10_CURVE_BT2390},
    {203.0f, 1.8f, DVBRIDGE_HDR10_CURVE_BT2390},
    {250.0f, 1.8f, DVBRIDGE_HDR10_CURVE_BT2390},
    {300.0f, 1.8f, DVBRIDGE_HDR10_CURVE_BT2390},
    {50.0f, 2.0f, DVBRIDGE_HDR10_CURVE_BT2390},
    {100.0f, 2.0f, DVBRIDGE_HDR10_CURVE_BT2390},
    {125.0f, 2.0f, DVBRIDGE_HDR10_CURVE_BT2390},
    {150.0f, 2.0f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {175.0f, 2.0f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {203.0f, 2.0f, DVBRIDGE_HDR10_CURVE_BT2390},
    {250.0f, 2.0f, DVBRIDGE_HDR10_CURVE_BT2390},
    {300.0f, 2.0f, DVBRIDGE_HDR10_CURVE_BT2390},
    {50.0f, 2.2f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {100.0f, 2.2f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {150.0f, 2.2f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {203.0f, 2.2f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {225.0f, 2.2f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {250.0f, 2.2f, DVBRIDGE_HDR10_CURVE_BT2390},
    {300.0f, 2.2f, DVBRIDGE_HDR10_CURVE_BT2390},
    {400.0f, 2.2f, DVBRIDGE_HDR10_CURVE_BT2390},
    {500.0f, 2.2f, DVBRIDGE_HDR10_CURVE_BT2390},
    {50.0f, 2.4f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {100.0f, 2.4f, DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS},
    {150.0f, 2.4f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {203.0f, 2.4f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {250.0f, 2.4f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {300.0f, 2.4f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {350.0f, 2.4f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {400.0f, 2.4f, DVBRIDGE_HDR10_CURVE_BT2390},
    {500.0f, 2.4f, DVBRIDGE_HDR10_CURVE_BT2390},
    {50.0f, 2.6f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {100.0f, 2.6f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {203.0f, 2.6f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {300.0f, 2.6f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {350.0f, 2.6f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {400.0f, 2.6f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {450.0f, 2.6f, DVBRIDGE_HDR10_CURVE_BT2390},
    {500.0f, 2.6f, DVBRIDGE_HDR10_CURVE_BT2390},
    {50.0f, 2.8f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {100.0f, 2.8f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {203.0f, 2.8f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {300.0f, 2.8f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {350.0f, 2.8f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {400.0f, 2.8f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {450.0f, 2.8f, DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO},
    {500.0f, 2.8f, DVBRIDGE_HDR10_CURVE_BT2390},
};

#define LPKNEE DVBRIDGE_HDR10_CURVE_BT2390_LIBPLACEBO
#define REPORT DVBRIDGE_HDR10_CURVE_BT2390

// the curve of Dolby Vision (or not) mapped to SDR with the mapping m, the setting at value
static enum dvbridge_hdr10_curve Sdr(int value, struct dvbridge_hdr10_mapping m, int knee, int dolby_vision)
{
  return dvbridge_sdr_curve_of_setting(value, &m, knee, dolby_vision);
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
  char what[400];

  // ------------------------------------------------------------ Dolby Vision mapped to an HDR display: the curve
  const struct Setting hdr = Read(xml, "videoscreen.hadesdvhdr10curve");
  printf("settings.xml: videoscreen.hadesdvhdr10curve default %d, %d options\n", hdr.def, hdr.n);
  Check(hdr.found, "hdr-setting", "settings.xml has videoscreen.hadesdvhdr10curve");
  snprintf(what, sizeof what, "its default is the automatic curve (DVBRIDGE_HDR10_CURVE_SETTING_AUTO, %d): %d",
           DVBRIDGE_HDR10_CURVE_SETTING_AUTO, hdr.def);
  Check(hdr.def == DVBRIDGE_HDR10_CURVE_SETTING_AUTO, "hdr-default", what);
  snprintf(what, sizeof what, "by default, Dolby Vision is mapped with libplacebo's spline (measured closest to the "
           "studio's HDR10 grade): %s", Name(dvbridge_hdr10_curve_of_setting(hdr.def, true)));
  Check(dvbridge_hdr10_curve_of_setting(hdr.def, true) == DVBRIDGE_HDR10_CURVE_SPLINE, "hdr-auto-dv", what);
  snprintf(what, sizeof what, "by default, HDR10, HDR10+ and HLG keep BT.2390, as before: %s",
           Name(dvbridge_hdr10_curve_of_setting(hdr.def, false)));
  Check(dvbridge_hdr10_curve_of_setting(hdr.def, false) == REPORT, "hdr-auto-other", what);
  const int hdrValues[] = {DVBRIDGE_HDR10_CURVE_SETTING_AUTO, DVBRIDGE_HDR10_CURVE_SETTING_ST2094, 1, 2, 0};
  Check(OffersExactly(&hdr, hdrValues, 5), "hdr-options",
        "five options, each once: automatic, SMPTE ST 2094-10, BT.2390, BT.2390 with libplacebo's knee, spline");
  Check(Offers(&hdr, DVBRIDGE_HDR10_CURVE_SETTING_ST2094) &&
            dvbridge_hdr10_curve_of_setting(DVBRIDGE_HDR10_CURVE_SETTING_ST2094, true) == DVBRIDGE_HDR10_CURVE_ST2094_10 &&
            dvbridge_hdr10_curve_of_setting(DVBRIDGE_HDR10_CURVE_SETTING_ST2094, false) == REPORT,
        "hdr-st2094", "SMPTE ST 2094-10, the curve of before for Dolby Vision, is still an option (BT.2390 for the others)");
  Check(dvbridge_hdr10_curve_of_setting(1, true) == REPORT && dvbridge_hdr10_curve_of_setting(1, false) == REPORT &&
            dvbridge_hdr10_curve_of_setting(2, true) == LPKNEE && dvbridge_hdr10_curve_of_setting(2, false) == LPKNEE &&
            dvbridge_hdr10_curve_of_setting(0, true) == DVBRIDGE_HDR10_CURVE_SPLINE &&
            dvbridge_hdr10_curve_of_setting(0, false) == DVBRIDGE_HDR10_CURVE_SPLINE,
        "hdr-values", "1 BT.2390, 2 BT.2390 with libplacebo's knee, 0 the spline, for every picture, as before");
  {
    int seen[4] = {0, 0, 0, 0};
    for (int i = 0; i < hdr.n; ++i)
    {
      const enum dvbridge_hdr10_curve c = dvbridge_hdr10_curve_of_setting(hdr.values[i], true);
      seen[0] |= c == DVBRIDGE_HDR10_CURVE_SPLINE;
      seen[1] |= c == REPORT;
      seen[2] |= c == LPKNEE;
      seen[3] |= c == DVBRIDGE_HDR10_CURVE_ST2094_10;
    }
    Check(seen[0] && seen[1] && seen[2] && seen[3], "hdr-dv-each",
          "for Dolby Vision, each of the four curves is the choice of an option");
  }

  // ------------------------------------------------------------ the trim pass by output
  const struct Setting trimHdr = Read(xml, "videoscreen.hadesdvtrimpasshdr");
  const struct Setting trimSdr = Read(xml, "videoscreen.hadesdvtrimpass");
  printf("settings.xml: videoscreen.hadesdvtrimpasshdr default %d, videoscreen.hadesdvtrimpass default %d\n",
         trimHdr.def, trimSdr.def);
  snprintf(what, sizeof what, "videoscreen.hadesdvtrimpasshdr (an HDR display) is there, its default "
           "DVBRIDGE_TRIM_PASS_HDR_DEFAULT (%d): %d", (int)DVBRIDGE_TRIM_PASS_HDR_DEFAULT, trimHdr.def);
  Check(trimHdr.found && trimHdr.def == (int)DVBRIDGE_TRIM_PASS_HDR_DEFAULT, "trim-hdr-default", what);
  snprintf(what, sizeof what, "videoscreen.hadesdvtrimpass (SDR) is there, its default DVBRIDGE_TRIM_PASS_SDR_DEFAULT "
           "(%d): %d", (int)DVBRIDGE_TRIM_PASS_SDR_DEFAULT, trimSdr.def);
  Check(trimSdr.found && trimSdr.def == (int)DVBRIDGE_TRIM_PASS_SDR_DEFAULT, "trim-sdr-default", what);
  Check(DVBRIDGE_TRIM_PASS_HDR_DEFAULT && !DVBRIDGE_TRIM_PASS_SDR_DEFAULT, "trim-measured",
        "as measured: on for an HDR display (closer to the grade at 1000 and 600 cd/m2), off for SDR (further from it)");
  {
    static const struct
    {
      bool asked, left_out, on_by_default, trims;
      int why; // DVBRIDGE_TRIMS_OFF_*
      const char* what;
    } cases[] = {
        {true, false, true, true, DVBRIDGE_TRIMS_OFF_UNSAID, "asked for, on by default (HDR): on"},
        {true, false, false, true, DVBRIDGE_TRIMS_OFF_UNSAID, "asked for, off by default (SDR): on"},
        {false, false, true, false, DVBRIDGE_TRIMS_OFF_ASKED, "turned off where it is on by default: off, asked"},
        {false, false, false, false, DVBRIDGE_TRIMS_OFF_DEFAULT, "not asked for where it is off by default: off, the default"},
        {true, true, true, false, DVBRIDGE_TRIMS_OFF_LEFT_OUT, "asked for, the trims left out: off, left out"},
        {false, true, false, false, DVBRIDGE_TRIMS_OFF_LEFT_OUT, "not asked for, the trims left out: off, left out"},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i)
    {
      struct dvbridge_hdr10_mapping m;
      memset(&m, 0, sizeof m);
      dvbridge_hdr10_mapping_set_trims(&m, cases[i].asked, cases[i].left_out, cases[i].on_by_default);
      snprintf(what, sizeof what, "%s (trims %d, why %d)", cases[i].what, (int)m.trims, (int)m.trims_off);
      Check(m.trims == cases[i].trims && m.trims_off == cases[i].why, "trim-reasons", what);
    }
  }

  // ------------------------------------------------------------ Dolby Vision mapped to SDR: the curve
  const struct Setting sdr = Read(xml, "videoscreen.hadesdvsdrcurve");
  printf("settings.xml: videoscreen.hadesdvsdrcurve default %d, %d options\n", sdr.def, sdr.n);
  snprintf(what, sizeof what, "videoscreen.hadesdvsdrcurve is there, its default the automatic curve "
           "(DVBRIDGE_SDR_CURVE_SETTING_AUTO, %d): %d", DVBRIDGE_SDR_CURVE_SETTING_AUTO, sdr.def);
  Check(sdr.found && sdr.def == DVBRIDGE_SDR_CURVE_SETTING_AUTO, "sdr-default", what);
  const int sdrValues[] = {DVBRIDGE_SDR_CURVE_SETTING_AUTO, 1, 2, 0, DVBRIDGE_SDR_CURVE_SETTING_ST2094,
                           DVBRIDGE_SDR_CURVE_SETTING_SPLINE_SHADOWS};
  Check(OffersExactly(&sdr, sdrValues, 6), "sdr-options",
        "six options, each once: automatic, BT.2390, BT.2390 with libplacebo's knee, spline, SMPTE ST 2094-10, spline "
        "with the shadows of BT.2390");
  const struct dvbridge_hdr10_mapping reference = dvbridge_sdr_mapping_for(DVBRIDGE_SDR_TARGET_REFERENCE, NULL);
  const struct dvbridge_hdr10_mapping bright = dvbridge_sdr_mapping_for(DVBRIDGE_SDR_TARGET_BRIGHT_ROOM, NULL);
  const struct dvbridge_hdr10_mapping projector = dvbridge_sdr_mapping_for(DVBRIDGE_SDR_TARGET_PROJECTOR, NULL);
  const struct dvbridge_hdr10_mapping named[3] = {reference, bright, projector};
  const char* names[3] = {"Reference", "Bright room", "Projector"};
  for (int t = 0; t < 3; ++t)
  {
    snprintf(what, sizeof what, "%s: 1 BT.2390, 2 libplacebo's knee, 0 the spline, 4 SMPTE ST 2094-10, 5 the spline with "
             "the shadows of BT.2390", names[t]);
    Check(Sdr(1, named[t], 0, 1) == REPORT && Sdr(2, named[t], 0, 1) == LPKNEE &&
              Sdr(0, named[t], 0, 1) == DVBRIDGE_HDR10_CURVE_SPLINE &&
              Sdr(DVBRIDGE_SDR_CURVE_SETTING_ST2094, named[t], 0, 1) == DVBRIDGE_HDR10_CURVE_ST2094_10 &&
              Sdr(DVBRIDGE_SDR_CURVE_SETTING_SPLINE_SHADOWS, named[t], 0, 1) == DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS,
          "sdr-values", what);
    const int other[] = {6, -1, 255};
    for (size_t i = 0; i < sizeof(other) / sizeof(*other); ++i)
    {
      snprintf(what, sizeof what, "%s: %d, a value the setting does not offer, is the automatic curve", names[t],
               other[i]);
      Check(Offers(&sdr, other[i]) ||
                Sdr(other[i], named[t], 0, 1) == Sdr(DVBRIDGE_SDR_CURVE_SETTING_AUTO, named[t], 0, 1),
            "sdr-other", what);
    }
  }
  {
    const enum dvbridge_hdr10_curve r = Sdr(sdr.def, reference, 0, 1), b = Sdr(sdr.def, bright, 0, 1),
                                     p = Sdr(sdr.def, projector, 0, 1);
    snprintf(what, sizeof what, "by default, Reference (203, 2.4) libplacebo's knee: %s", Name(r));
    Check(r == LPKNEE, "sdr-presets", what);
    snprintf(what, sizeof what, "by default, Bright room (300, 2.2) the report's knee, as before: %s", Name(b));
    Check(b == REPORT, "sdr-presets", what);
    snprintf(what, sizeof what, "by default, Projector (100, 2.4) the spline with the shadows of BT.2390: %s", Name(p));
    Check(p == DVBRIDGE_HDR10_CURVE_SPLINE_SHADOWS, "sdr-presets", what);
    const struct dvbridge_hdr10_mapping unknown = dvbridge_sdr_mapping_for(7, NULL);
    Check(Sdr(sdr.def, unknown, 0, 1) == r, "sdr-presets", "a display the bridge does not know (7) is the Reference's");
    // the same displays set as custom ones: the same curve
    snprintf(what, sizeof what, "Custom 203, 2.4 is Reference's curve: %s",
             Name(Sdr(sdr.def, dvbridge_sdr_mapping_custom(203.0f, 2.4f, NULL), 0, 1)));
    Check(Sdr(sdr.def, dvbridge_sdr_mapping_custom(203.0f, 2.4f, NULL), 0, 1) == r, "sdr-custom-presets", what);
    snprintf(what, sizeof what, "Custom 300, 2.2 is Bright room's curve: %s",
             Name(Sdr(sdr.def, dvbridge_sdr_mapping_custom(300.0f, 2.2f, NULL), 0, 1)));
    Check(Sdr(sdr.def, dvbridge_sdr_mapping_custom(300.0f, 2.2f, NULL), 0, 1) == b, "sdr-custom-presets", what);
    snprintf(what, sizeof what, "Custom 100, 2.4 is Projector's curve: %s",
             Name(Sdr(sdr.def, dvbridge_sdr_mapping_custom(100.0f, 2.4f, NULL), 0, 1)));
    Check(Sdr(sdr.def, dvbridge_sdr_mapping_custom(100.0f, 2.4f, NULL), 0, 1) == p, "sdr-custom-presets", what);
    // Bright room's gamma is its flag gamma22, not a gamma of a custom display: taken as 2.2
    struct dvbridge_hdr10_mapping at24 = bright;
    at24.gamma22 = false;
    snprintf(what, sizeof what, "Bright room's white with gamma 2.2 (its flag) and with 2.4 take the curves measured "
             "for each: %s, %s", Name(Sdr(sdr.def, bright, 0, 1)), Name(Sdr(sdr.def, at24, 0, 1)));
    Check(Sdr(sdr.def, bright, 0, 1) == Sdr(sdr.def, dvbridge_sdr_mapping_custom(300.0f, 2.2f, NULL), 0, 1) &&
              Sdr(sdr.def, at24, 0, 1) == Sdr(sdr.def, dvbridge_sdr_mapping_custom(300.0f, 2.4f, NULL), 0, 1),
          "sdr-gamma", what);
  }
  // every display measured, by default (the automatic curve); a white between two measured at one gamma: libplacebo's
  // knee only where both were closer with it (at 100 cd/m2 and gamma 2.4 it was, and the curve taken there is for that
  // white alone); below the dimmest and above the brightest measured at a gamma, the curve
  // of that one
  const size_t measured = sizeof(kMeasured) / sizeof(*kMeasured);
  for (size_t i = 0; i < measured; ++i)
  {
    const float g = kMeasured[i].gamma;
    const enum dvbridge_hdr10_curve c = Sdr(sdr.def, dvbridge_sdr_mapping_custom(kMeasured[i].white, g, NULL), 0, 1);
    snprintf(what, sizeof what, "white %.0f, gamma %.1f: %s, as measured (%s)", kMeasured[i].white, g, Name(c),
             Name(kMeasured[i].curve));
    Check(c == kMeasured[i].curve, "sdr-measured", what);
    int above = -1, below = -1;
    for (size_t j = 0; j < measured; ++j)
      if (kMeasured[j].gamma == g)
      {
        if (kMeasured[j].white > kMeasured[i].white && (above < 0 || kMeasured[j].white < kMeasured[above].white))
          above = (int)j;
        if (kMeasured[j].white < kMeasured[i].white && (below < 0 || kMeasured[j].white > kMeasured[below].white))
          below = (int)j;
      }
    if (above >= 0)
    {
      const float between = kMeasured[i].white + (kMeasured[above].white - kMeasured[i].white) / 2.0f;
      const enum dvbridge_hdr10_curve want = kMeasured[i].curve != REPORT && kMeasured[above].curve != REPORT
                                                 ? LPKNEE
                                                 : REPORT;
      const enum dvbridge_hdr10_curve cb = Sdr(sdr.def, dvbridge_sdr_mapping_custom(between, g, NULL), 0, 1);
      snprintf(what, sizeof what, "white %.1f, gamma %.1f, between %.0f (%s) and %.0f (%s): %s", between, g,
               kMeasured[i].white, Name(kMeasured[i].curve), kMeasured[above].white,
               Name(kMeasured[above].curve), Name(cb));
      Check(cb == want, "sdr-between", what);
    }
    else if (kMeasured[i].white < DVBRIDGE_SDR_WHITE_MAX)
    {
      const enum dvbridge_hdr10_curve co = Sdr(sdr.def, dvbridge_sdr_mapping_custom(DVBRIDGE_SDR_WHITE_MAX, g, NULL), 0, 1);
      snprintf(what, sizeof what, "white %.0f, gamma %.1f, above the brightest measured (%.0f): its curve, %s",
               DVBRIDGE_SDR_WHITE_MAX, g, kMeasured[i].white, Name(co));
      Check(co == kMeasured[i].curve, "sdr-outside", what);
    }
    if (below < 0 && kMeasured[i].white > DVBRIDGE_SDR_WHITE_MIN)
    {
      const enum dvbridge_hdr10_curve co = Sdr(sdr.def, dvbridge_sdr_mapping_custom(DVBRIDGE_SDR_WHITE_MIN, g, NULL), 0, 1);
      snprintf(what, sizeof what, "white %.0f, gamma %.1f, below the dimmest measured (%.0f): its curve, %s",
               DVBRIDGE_SDR_WHITE_MIN, g, kMeasured[i].white, Name(co));
      Check(co == kMeasured[i].curve, "sdr-outside", what);
    }
  }
  {
    // a white outside what the setting takes is held to its limits (dvbridge_sdr_mapping_custom())
    const enum dvbridge_hdr10_curve lo = Sdr(sdr.def, dvbridge_sdr_mapping_custom(5.0f, 2.4f, NULL), 0, 1),
                                     lo20 = Sdr(sdr.def, dvbridge_sdr_mapping_custom(DVBRIDGE_SDR_WHITE_MIN, 2.4f, NULL), 0, 1),
                                     hi = Sdr(sdr.def, dvbridge_sdr_mapping_custom(2000.0f, 1.8f, NULL), 0, 1),
                                     hi1500 = Sdr(sdr.def, dvbridge_sdr_mapping_custom(DVBRIDGE_SDR_WHITE_MAX, 1.8f, NULL), 0, 1);
    Check(lo == lo20 && hi == hi1500 && DVBRIDGE_SDR_WHITE_MAX == 1500.0f, "sdr-limits",
          "a white below 20 or above 1500 cd/m2 takes the curve of the limit");
  }
  // the tone mapping method of the video "BT.2390, libplacebo's knee" decides first, as before
  for (int t = 0; t < 3; ++t)
    for (int v = -1; v <= 6; ++v)
    {
      snprintf(what, sizeof what, "%s, setting %d, the method of the video libplacebo's knee: libplacebo's knee, for "
               "Dolby Vision and for the others", names[t], v);
      Check(Sdr(v, named[t], 1, 1) == LPKNEE && Sdr(v, named[t], 1, 0) == LPKNEE, "sdr-knee", what);
    }
  // HDR10, HDR10+ and HLG mapped to SDR keep the curve of the mapping (BT.2390), whatever the setting says
  for (int t = 0; t < 3; ++t)
    for (int v = -1; v <= 6; ++v)
    {
      snprintf(what, sizeof what, "%s, setting %d, a picture that is not Dolby Vision: BT.2390, the mapping's own: %s",
               names[t], v, Name(Sdr(v, named[t], 0, 0)));
      Check(Sdr(v, named[t], 0, 0) == named[t].curve && named[t].curve == REPORT, "sdr-plain", what);
    }
  for (size_t i = 0; i < measured; ++i)
  {
    const struct dvbridge_hdr10_mapping m = dvbridge_sdr_mapping_custom(kMeasured[i].white, kMeasured[i].gamma, NULL);
    snprintf(what, sizeof what, "white %.0f, gamma %.1f, a picture that is not Dolby Vision: BT.2390",
             kMeasured[i].white, kMeasured[i].gamma);
    Check(Sdr(sdr.def, m, 0, 0) == REPORT, "sdr-plain", what);
  }

  free(xml);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
