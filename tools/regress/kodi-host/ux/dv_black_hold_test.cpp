// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// dv_black_hold_test.cpp (issue #37, the black adjustment of standard Dolby Vision, videoscreen.hadesdvblackstep):
// when the adjustment is on but most likely cannot act on a video, kodi.log says why, once a video
// (xbmc/cores/VideoPlayer/VideoRenderers/DVBlackStep.h of the Kodi tree, WhyNotActing()): the video is mastered no
// brighter than the peak that the TV declares for Dolby Vision (a TV maps, and applies trims to, only a video mastered
// brighter than its own target), or no level 5 block is sent (some TVs apply the trim offset only with one). Checked:
//  - the rule, on the case of the issue (a Hisense that declares 1200 cd/m2: a demo mastered for 4000 moved, the films
//    of 1000 did not), at its edges (mastered at the declared peak, one level above it), and where nothing is said (the
//    adjustment off, no peak declared, no mastering display read);
//  - in the source: the line of kodi.log said with the levels sent, once a video, with the peak the TV declares (not a
//    peak set by hand for the content mapping); the help of the setting (English, and the Spanish of Estuary) says
//    where the adjustment acts and no longer that a negative value lowers a lifted black; the test patterns "Dolby
//    Vision black" (mastered for 4000 cd/m2) offered with the others.
// Prints a line per failed check and PASSED or FAILED (n) last.
#include "cores/VideoPlayer/VideoRenderers/DVBlackStep.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace BLACK = KODI::DVBRIDGE::BLACK;

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

static std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
static bool Has(const std::string& text, const std::string& what)
{
  return text.find(what) != std::string::npos;
}
// the msgid (en_gb) or msgstr (the others) of an id of a strings.po
static std::string Entry(const std::string& po, int id, const char* field)
{
  const std::string ctx = "msgctxt \"#" + std::to_string(id) + "\"\n";
  size_t at = po.find(ctx);
  if (at == std::string::npos)
    return {};
  at = po.find(std::string("\n") + field + " \"", at);
  if (at == std::string::npos)
    return {};
  at += 3 + std::string(field).size();
  return po.substr(at, po.find("\"\n", at) - at);
}

// a 12-bit PQ level of cd/m2 (SMPTE ST 2084)
static unsigned int Pq(double nits)
{
  const double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128, c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32,
               c3 = 2392.0 / 4096 * 32;
  const double y = std::pow(nits / 10000.0, m1);
  return static_cast<unsigned int>(std::lround(std::pow((c1 + c2 * y) / (1 + c3 * y), m2) * 4095));
}

int main()
{
  // ---- the rule
  const unsigned int declared = Pq(1200), film = Pq(1000), demo = Pq(4000);
  const int f = static_cast<int>(film), d = static_cast<int>(demo), at = static_cast<int>(declared);
  expect(BLACK::WhyNotActing(0, declared, f, false) == BLACK::NONE, "the adjustment off: nothing said");
  expect(BLACK::WhyNotActing(-16, declared, f, true) == BLACK::MASTER_NOT_ABOVE,
         "a film of 1000 cd/m2 on a TV that declares 1200: mastered no brighter than its peak");
  expect(BLACK::WhyNotActing(-16, declared, d, true) == BLACK::NONE,
         "a demo of 4000 cd/m2 on that TV, a level 5 block sent: nothing said (it acts)");
  expect(BLACK::WhyNotActing(16, declared, d, false) == BLACK::NO_L5, "the demo with no level 5 block sent");
  expect(BLACK::WhyNotActing(8, declared, f, false) == (BLACK::MASTER_NOT_ABOVE | BLACK::NO_L5),
         "the film with no level 5 block: both said");
  expect(BLACK::WhyNotActing(8, declared, at, true) == BLACK::MASTER_NOT_ABOVE,
         "mastered at the peak the TV declares: said");
  expect(BLACK::WhyNotActing(8, declared, at + 1, true) == BLACK::NONE, "mastered a level above it: nothing said");
  expect(BLACK::WhyNotActing(8, 0, f, true) == BLACK::NONE, "no peak declared: nothing said of the master");
  expect(BLACK::WhyNotActing(8, declared, -1, true) == BLACK::NONE,
         "no mastering display read: nothing said of the master");
  expect(declared > film && demo > declared, "the PQ levels of 1000, 1200 and 4000 cd/m2 in order");

  // ---- the source: the line of kodi.log, once a video, with the levels sent and the peak the TV declares
  const std::string br = Read("xbmc/cores/VideoPlayer/VideoRenderers/DVBridgeGLES.cpp");
  const size_t levels = br.find("\"DVBridge: the display is sent the metadata blocks of levels {}{}\"");
  const size_t why = br.find("BLACK::WhyNotActing(reading.black_step, m_declaredPeakPq,\n"
                             "                                                     m_pendingDetail.source[1], l5Sent);");
  const size_t once = br.find("      m_reportedFrame = true;", levels == std::string::npos ? 0 : levels);
  expect(levels != std::string::npos && why != std::string::npos && once != std::string::npos && levels < why &&
             why < once,
         "DVBridgeGLES.cpp: WhyNotActing() after the levels sent are said, once a video");
  expect(Has(br, "    m_pendingDetail.source[1] = source->source_max_pq;\n") &&
             Has(br, "          l5Sent = l5Sent || m_pendingDetail.sent[i] == 5;\n"),
         "DVBridgeGLES.cpp: source_max_pq of the RPU, and a level 5 block among the blocks sent");
  expect(Has(br, "most likely does not act on this video") &&
             Has(br, "and the TV declares a peak of {:.0f} cd/m2 for Dolby Vision") &&
             Has(br, "which may be even higher than it declares") && Has(br, "  m_declaredPeakPq = declaredPeakPq;\n"),
         "DVBridgeGLES.cpp: the line says the peak the TV declares, not the peak of its panel");
  const std::string ws = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  const size_t kept = ws.find("    const unsigned int declaredPeak = peak;\n");
  const size_t manual =
      ws.find("CSettings::SETTING_VIDEOSCREEN_HADESDVCM40MANUAL, false))", kept == std::string::npos ? 0 : kept);
  const size_t used = ws.find("    m_dvBridge->UseContentMapping(mode, peak, declaredPeak);\n");
  expect(kept != std::string::npos && manual != std::string::npos && used != std::string::npos && kept < manual &&
             manual < used,
         "WinSystemGbmGLESContext.cpp: the peak the TV declares, taken before a peak set by hand");

  // ---- the help of the setting: where it acts, and not that a negative value lowers a lifted black
  const std::string core = Entry(Read("addons/resource.language.en_gb/resources/strings.po"), 63833, "msgid");
  const std::string est = Entry(
      Read("addons/skin.estuary/language/resource.language.en_gb/strings.po"), 55833, "msgid");
  expect(!core.empty() && core == est, "the help in English, the same in Estuary");
  expect(Has(core, "It usually acts only on videos mastered brighter than the peak your TV declares for Dolby Vision") &&
             Has(core, "Some TVs apply it only when the metadata carry a level 5 block") &&
             Has(core, "The same value does not move every film the same way") &&
             Has(core, "kodi.log says when it most likely cannot act on a video") &&
             !Has(core, "a negative value lowers it"),
         "the help in English: where it acts, level 5, not every film alike, kodi.log; no lifted black lowered");
  for (const char* l : {"es_es", "es_ar", "es_mx"})
  {
    const std::string es = Entry(
        Read(std::string("addons/skin.estuary/language/resource.language.") + l + "/strings.po"), 55833, "msgstr");
    const std::string video = std::string(l) == "es_es" ? "vídeos" : "videos";
    expect(Has(es, "Normalmente solo actúa en " + video + " masterizados con más brillo que el pico que tu tele declara") &&
               Has(es, "Algunas teles solo lo aplican cuando los metadatos llevan un bloque de nivel 5") &&
               Has(es, "El mismo valor no mueve igual todas las películas") &&
               Has(es, "«Negro de Dolby Vision»") && !Has(es, "un valor negativo lo baja"),
           std::string("the help in ") + l + ": the same");
  }

  // ---- the test patterns "Dolby Vision black", mastered for 4000 cd/m2, with the others
  expect(Has(Read("xbmc/settings/DisplaySettings.cpp"), "{\"hades-patterns-dv81-black.mkv\", 63844, 63845},"),
         "DisplaySettings.cpp: the patterns Dolby Vision black offered with the others");
  const std::string po = Read("addons/resource.language.en_gb/resources/strings.po");
  expect(Entry(po, 63844, "msgid") == "Dolby Vision black (mastered for 4000 cd/m²)" &&
             Has(Entry(po, 63845, "msgid"), "black adjustment"),
         "the name and the description of the patterns Dolby Vision black");

  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
