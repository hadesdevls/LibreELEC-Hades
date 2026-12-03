// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// hdr10refused_test.cpp (point 8 of 1.3): a Dolby Vision picture rebuilt for HDR10 that the output does not take.
// Before, the reconstruction was given up for the rest of the video, and a stream whose base layer is no picture by
// itself (profiles 5 and 20) was drawn by Kodi's shaders in false colours; and a new choice of the output for the
// video could not bring it back. Now the stream is rebuilt for SDR from there on, where it can be, and a choice of the
// user tries again. What the decoder decides again is DVPlaybackPolicy.h's ConversionTargetOf() with the window
// system's answers after the refusal (SupportsDVConversion() false, SupportsDVConversionToSdr() true); built with
// -DOLD_RULE it takes the answers of before (both false: given up), which must fail.
// Then, in the source: the renderer, the window system, the decoder and the choice of the user.
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}
std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
bool Has(const std::string& t, const std::string& w)
{
  return t.find(w) != std::string::npos;
}
using DVBRIDGE::ConversionSetting;
using DVBRIDGE::ConversionTarget;
using DVBRIDGE::OutputChoice;

ConversionTarget After(int profile, int compat, bool reference, OutputChoice choice)
{
#ifdef OLD_RULE
  const bool hdr10 = false, sdr = false; // DisableDVConversion(): neither
#else
  const bool hdr10 = false, sdr = true; // RefuseDVConversionHdr10()
#endif
  return DVBRIDGE::ConversionTargetOf(hdr10, sdr, ConversionSetting::NEEDED, reference, choice, profile, compat,
                                      false, false, false, false, false);
}
} // namespace

int main()
{
  for (const OutputChoice c : {OutputChoice::AUTOMATIC, OutputChoice::REBUILT_HDR10, OutputChoice::REBUILT_HDR10PLUS,
                               OutputChoice::HDR10})
  {
    const std::string n = std::to_string(static_cast<int>(c));
    check(After(20, 0, false, c) == ConversionTarget::SDR, "profile 20, choice " + n + ": rebuilt for SDR");
    check(After(5, 0, false, c) == ConversionTarget::SDR, "profile 5, choice " + n + ": rebuilt for SDR");
    check(After(8, 1, true, c) == ConversionTarget::SDR,
          "profile 8.1 with the method of a reference display, choice " + n + ": rebuilt for SDR");
    check(After(8, 1, false, c) == ConversionTarget::NONE,
          "profile 8.1 with Kodi's own method, choice " + n + ": its base layer, as before");
  }

  const std::string r = Read("xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp");
  check(Has(r, "      DVBRIDGE::ConversionHdr10Refused(\"the output did not take HDR10\");") &&
            Has(r, "      DVBRIDGE::ConversionFailed(\"the output took HDR signalling for a picture mapped to SDR\",\n"
                   "                                 DVBRIDGE::ConversionGiveUpCause::OUTPUT);"),
        "the renderer: HDR10 not taken is refused for HDR10 only; SDR with HDR signalling still gives up (1.3.1: "
        "saying that the output is the cause)");
  const std::string h = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.h");
  check(Has(h, "return m_dvConvertDisplay && !m_dvConvertDisabled && !m_dvConvertHdr10Refused;") &&
            Has(h, "return (m_dvConvertSdr || m_dvConvertHdr10Refused) && !m_dvConvertDisabled;"),
        "the window system: after the refusal, no HDR10 and SDR");
  const std::string w = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  check(Has(w, "  m_dvConvertDisabled = false;\n  m_dvConvertWithheld = false;\n  m_dvConvertHdr10Refused = false;\n"),
        "a new video forgets the refusal (and, 1.3.1, that its reconstruction was given up where it stopped)");
  check(Has(w, "  const bool convert = m_dvConvertDisabled.exchange(false);\n"
               "  const bool hdr10 = m_dvConvertHdr10Refused.exchange(false);\n"
               "  const bool plain = m_plainDisabled.exchange(false);"),
        "a choice of the user tries again what failed");
  check(Has(w, "  if (m_renderableType != EGL_OPENGL_ES3_BIT || m_dvConvertDisabled)\n  {\n"
               "    DisableDVConversion(reason, DVBRIDGE::ConversionGiveUpCause::OUTPUT);"),
        "the refusal gives up where SDR cannot be rebuilt (no OpenGL ES 3; 1.3.1: saying that the output is the "
        "cause)");
  const std::string d = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp");
  check(Has(d, "  if (m_dvConvert && !m_dvConvertSdr && !m_dvHdr10RefusedSeen &&\n"
               "      DVBRIDGE::ConversionHdr10WasRefused())") &&
            Has(d, "  m_dvHdr10RefusedSeen = false;\n") &&
            d.find("DVBRIDGE::ConversionHdr10WasRefused()") < d.find("  pVideoPicture->doviConvertSdr = m_dvConvertSdr;"),
        "the decoder decides its stream's target again once, before the picture says it");

  std::printf("%s (%d failed)\n", failures ? "HDR10-REFUSED FAILED" : "HDR10-REFUSED PASSED", failures);
  return failures != 0;
}
