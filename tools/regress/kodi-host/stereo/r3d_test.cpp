// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// r3d_test.cpp (1.2.3: the reports of NTM-3D and Ryudoadema on 1.2.2): what the tree under test decides, and where it
// decides it in the source, for
//  - the pixel aspect ratio that libass is given in a 3D output (SubtitlesStyle.h, LibassPixelAspect()): 1 / Kodi's
//    pixel ratio (its rendering with the libass of the build: libass_par_test.cpp);
//  - a bitmap subtitle kept to its shape on the screen (OverlayShape.h, FitShownScale()): fitted into each eye as the
//    display shows it, the shape of its canvas kept, for 2D, side by side and top and bottom, at 1080p and 2160p, and
//    where OverlayRenderer.cpp takes it;
//  - a 3D playback that stops: the change of resolution of the menus forced (GraphicContext.cpp): the same resolution
//    as the video's left the view at the size of an eye;
//  - a half 3D layout where the display takes it only at fewer lines (DRMStereo.h, Allowed::fewerLines): at Automatic
//    1080p told, at "Automatic, keep 2160p" 2160p untold; the display's own 2160p first; where WinSystemGbm.cpp reads
//    the setting, the setting and its strings;
//  - the 2160p output at 47.952 and 48 Hz, manual and automatic, down to the size of an eye;
//  - a 48 Hz mode made for the video ("Try 48 Hz on this display", either form) on a display with frame packing at
//    1080p24: at 48 side by side at 2160p, untold, never the rate of another mode; at 24 frame packing, as ever;
//  - whether a source is what a buffering waited for (SourceRate.h, SourceLimited()), the counts of the file cache
//    (FileCache.cpp) and where the player takes them (VideoPlayer.cpp).
// Prints a FAIL line for each failed check, then "<n> checks" and "<n> failed".
#include "cores/VideoPlayer/DVDSubtitles/SubtitlesStyle.h"
#include "cores/VideoPlayer/SourceRate.h"
#include "cores/VideoPlayer/VideoRenderers/OverlayShape.h"
#include "guilib/StereoOutputChoice.h"
#include "windowing/Mode48.h"
#include "windowing/gbm/drm/DRMStereo.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
int failures = 0;
int checks = 0;

void check(bool ok, const std::string& what, const std::string& detail = {})
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s%s%s\n", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
  }
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

bool Has(const std::string& text, const std::string& what)
{
  return text.find(what) != std::string::npos;
}

std::string Body(const std::string& text, const std::string& signature)
{
  const size_t at = text.find(signature);
  if (at == std::string::npos)
    return {};
  const size_t open = text.find('{', at);
  int depth = 0;
  for (size_t i = open; i < text.size(); ++i)
  {
    if (text[i] == '{')
      ++depth;
    else if (text[i] == '}' && --depth == 0)
      return text.substr(open, i - open + 1);
  }
  return {};
}

void Libass()
{
  using KODI::SUBTITLES::STYLE::LibassPixelAspect;
  check(LibassPixelAspect(2.0f) == 0.5, "side by side (Kodi's pixel ratio 2): libass is given 0.5");
  check(LibassPixelAspect(0.5f) == 2.0, "top and bottom (0.5): libass is given 2");
  check(LibassPixelAspect(1.0f) == 1.0, "2D on square pixels: 1");
  check(std::fabs(LibassPixelAspect(0.9375f) - 1.0 / 0.9375) < 1e-9, "4096x2160 on a 16:9 display: 1 / 0.9375");
  check(LibassPixelAspect(0.0f) == 1.0 && LibassPixelAspect(-1.0f) == 1.0, "a ratio not known: square");
  check(Has(Read("xbmc/cores/VideoPlayer/DVDSubtitles/DVDSubtitlesLibass.cpp"),
            "  ass_set_pixel_aspect(m_renderer, LibassPixelAspect(opts.m_par));"),
        "DVDSubtitlesLibass.cpp: libass is given LibassPixelAspect() of the pixel ratio of the eye");
}

void Bitmaps()
{
  using OVERLAY::FitShownScale;
  struct Case
  {
    const char* what;
    float viewW, viewH, srcW, srcH, ratio;
    float w, h; // the scale expected
  };
  const Case cases[] = {
      {"2D 1080p, a canvas of 1920x1080", 1920, 1080, 1920, 1080, 1.0f, 1.0f, 1.0f},
      {"side by side 1080p (an eye of 960x1080), a canvas of 1920x1080", 960, 1080, 1920, 1080, 2.0f, 0.5f, 1.0f},
      {"top and bottom 1080p (an eye of 1920x540), a canvas of 1920x1080", 1920, 540, 1920, 1080, 0.5f, 1.0f, 0.5f},
      {"side by side 2160p (an eye of 1920x2160), a canvas of 1920x1080", 1920, 2160, 1920, 1080, 2.0f, 1.0f, 2.0f},
      {"top and bottom 2160p (an eye of 3840x1080), a canvas of 1920x1080", 3840, 1080, 1920, 1080, 0.5f, 2.0f, 1.0f},
      {"2D 1080p, a 4:3 canvas of 720x576", 1920, 1080, 720, 576, 1.0f, 1.875f, 1.875f},
      {"side by side 1080p, a 4:3 canvas of 720x576", 960, 1080, 720, 576, 2.0f, 0.9375f, 1.875f},
  };
  for (const Case& c : cases)
  {
    const OVERLAY::ScreenArScale s = FitShownScale(c.viewW, c.viewH, c.srcW, c.srcH, c.ratio);
    char d[160];
    std::snprintf(d, sizeof(d), "%.4f x %.4f, %.4f x %.4f expected", s.width, s.height, c.w, c.h);
    check(std::fabs(s.width - c.w) < 1e-5f && std::fabs(s.height - c.h) < 1e-5f, c.what, d);
    // as the display shows it: the shape of the canvas, and within the eye as shown
    const float shownW = c.srcW * s.width * c.ratio, shownH = c.srcH * s.height;
    check(std::fabs(shownW / shownH - c.srcW / c.srcH) < 1e-4f && shownW <= c.viewW * c.ratio + 0.01f &&
              shownH <= c.viewH + 0.01f,
          std::string(c.what) + ": shown in the shape of its canvas, within the eye");
  }
  const OVERLAY::ScreenArScale none = FitShownScale(960, 1080, 1920, 1080, 0.0f);
  check(none.width == 0.5f && none.height == 0.5f, "a ratio not known is square");
  const std::string ov = Body(Read("xbmc/cores/VideoPlayer/VideoRenderers/OverlayRenderer.cpp"),
                              "void CRenderer::GetRenderState(COverlay* o, SRenderState& state) const");
  check(Has(ov, "      const ScreenArScale fit = FitShownScale(\n          m_rv.Width(), m_rv.Height(), source_width, "
                "source_height,\n          CServiceBroker::GetWinSystem()->GetGfxContext().GetResInfo().fPixelRatio);") &&
            Has(ov, "      scale_w = fit.width;\n      scale_h = fit.height;"),
        "OverlayRenderer.cpp: a bitmap aligned to the screen with its aspect ratio is fitted as the eye is shown");
}

void Stop()
{
  const std::string gc = Read("xbmc/windowing/GraphicContext.cpp");
  check(Has(gc, "        m_stereoMode = menus;\n        m_nextStereoMode = menus;\n") &&
            Has(gc, "        SetVideoResolution(targetResolutionOnStop, true, abortEvent);\n        CServiceBroker::GetGUI()"),
        "GraphicContext.cpp: the menus' resolution after a 3D playback is set forced, in the menus' stereo mode");
  check(Has(Body(gc, "void CGraphicContext::SetVideoResolutionInternal(RESOLUTION res,"),
            "  if (!forceUpdate && res == lastRes && "),
        "GraphicContext.cpp: a change to the resolution it is in is skipped unless forced (why it must be forced)");
}

void StereoChoice()
{
  using namespace KODI::WINDOWING::GBM::STEREO;
  // the display of NTM-3D (1.2.2): 3D declared up to 1080p, side by side at 1080p60 told by the InfoFrame
  // (nvidia-drm lists no half layout); Kodi's mode 3840x2160 at 60 Hz
  std::vector<Offer> offers(2);
  offers[0].base = 0, offers[0].width = 3840, offers[0].height = 2160, offers[0].refresh = 60.0;
  offers[1].base = 1, offers[1].width = 1920, offers[1].height = 1080, offers[1].refresh = 60.0;
  offers[1].infoFrameSideBySide = true;
  offers[1].infoFrameTopAndBottom = true;
  Allowed automatic;
  automatic.pictureRate = 47.952;
  const KODI::WINDOWING::GBM::STEREO::Choice a = Choose(offers, 0, Arrangement::SIDE_BY_SIDE, automatic);
  check(a.layout == Layout::SIDE_BY_SIDE_HALF && a.base == 1 && a.mode == 1 && a.infoFrame,
        "Automatic, 3D at 1080p only: side by side at 1080p60, told by the InfoFrame");
  const KODI::WINDOWING::GBM::STEREO::Choice t = Choose(offers, 0, Arrangement::TOP_AND_BOTTOM, automatic);
  check(t.layout == Layout::TOP_AND_BOTTOM && t.base == 1 && t.infoFrame, "... top and bottom the same");
  Allowed keep = automatic;
  keep.fewerLines = false;
  check(Choose(offers, 0, Arrangement::SIDE_BY_SIDE, keep).layout == Layout::NONE,
        "Automatic, keep 2160p: 2160p, untold (the display switched by hand)");
  // where the display takes it at 2160p as well, 2160p at both
  offers[0].infoFrameSideBySide = true;
  const KODI::WINDOWING::GBM::STEREO::Choice u = Choose(offers, 0, Arrangement::SIDE_BY_SIDE, automatic);
  check(u.layout == Layout::SIDE_BY_SIDE_HALF && u.base == 0 && u.infoFrame,
        "Automatic, side by side declared at 2160p too: 2160p, told");
  check(Choose(offers, 0, Arrangement::SIDE_BY_SIDE, keep) == u, "Automatic, keep 2160p: the same there");
  check(OUTPUT_OFF == 0 && OUTPUT_AUTOMATIC == 1 && OUTPUT_AUTOMATIC_KEEP_LINES == 2,
        "the values of videoscreen.hades3doutput");

  const std::string ws = Read("xbmc/windowing/gbm/WinSystemGbm.cpp");
  check(Has(Body(ws, "bool CWinSystemGbm::GetStereoOffers("),
            "  allowed.fewerLines = settings->GetInt(CSettings::SETTING_VIDEOSCREEN_HADES3DOUTPUT) !=\n"
            "                       STEREO::OUTPUT_AUTOMATIC_KEEP_LINES;"),
        "WinSystemGbm.cpp: fewer lines by the setting");
  check(Has(ws, "the display takes this 3D layout only up to {} lines at this rate, so it ") &&
            Has(ws, R"(\"Automatic, keep 2160p\" (at )"),
        "WinSystemGbm.cpp: kodi.log says it, both ways");
  check(Has(Read("system/settings/settings.xml"),
            "              <option label=\"59875\">1</option> <!-- automatic -->\n"
            "              <option label=\"62873\">2</option>"),
        "settings.xml: the value Automatic, keep 2160p");
  check(Has(Read("xbmc/settings/dialogs/GUIDialogSettingsBase.cpp"),
            "  if (labelId == 62873)\n    return CGUIUtils::GetHadesString(62873, 54952);"),
        "GUIDialogSettingsBase.cpp: its label translated");
  check(Has(Read("addons/resource.language.en_gb/resources/strings.po"),
            "msgctxt \"#62873\"\nmsgid \"Automatic, keep 2160p\"\n"),
        "the string of the value");
  for (const char* lang : {"en_gb", "es_es", "es_ar", "es_mx"})
  {
    const std::string po =
        Read(std::string("addons/skin.estuary/language/resource.language.") + lang + "/strings.po");
    const bool en = std::string(lang) == "en_gb";
    check(Has(po, std::string("msgctxt \"#54952\"\nmsgid \"Automatic, keep 2160p\"\nmsgstr \"") +
                      (en ? "\"" : "Automático, mantener 2160p\"")) &&
              Has(po, en ? "Automatic, keep 2160p: they stay at 2160p there"
                         : "Automático, mantener 2160p: se quedan a 2160p"),
          std::string("Estuary ") + lang + ": the value and the help");
  }
}

// The two 2160p timings from zombie10k (AVS Forum #1912). Thanks to ht2tweak for testing on projectors.
// These are plain detailed timings. The 1080p modes and all the 3D flags below are synthetic.
void ProjectorRates()
{
  using namespace KODI::WINDOWING::GBM::STEREO;
  namespace output = KODI::GUILIB::STEREO_OUTPUT;
  constexpr uint32_t sync = (1u << 0) | (1u << 2); // positive H and V sync
  constexpr RenderStereoMode sbs = RenderStereoMode::SPLIT_VERTICAL;
  constexpr RenderStereoMode tb = RenderStereoMode::SPLIT_HORIZONTAL;
  constexpr unsigned int flagTB = 16, flagSBS = 8; // GraphicContext.h
  const auto eye = [](const Mode& mode, RenderStereoMode drawn, unsigned int flags, float ratio)
  {
    // The fields of RESOLUTION_INFO that EyeOf() uses, with no GUI size limit or overscan.
    struct View
    {
      int iWidth, iHeight, iScreenWidth, iScreenHeight, iBlanking, iSubtitles;
      unsigned int dwFlags;
      float fPixelRatio;
      struct { int left, top, right, bottom; } Overscan;
    };
    const int height = ScanoutHeight(mode);
    View view{mode.hdisplay, height, mode.hdisplay, mode.vdisplay, ActiveSpace(mode), height,
              flags, ratio, {0, 0, mode.hdisplay, height}};
    output::EyeOf(view, drawn, false, flagTB, flagSBS);
    return view;
  };

  for (const bool fractional : {true, false})
  {
    const Mode own{fractional ? 474730u : 475200u, 3840, 4016, 4104, 4400, 0, 2160, 2168, 2178, 2250, 0, sync};
    Mode other = own;
    other.clock = fractional ? 475200u : 474730u;
    const Mode hd{fractional ? 118683u : 118800u, 1920, 2008, 2052, 2200, 0, 1080, 1084, 1089, 1125, 0, sync};
    Allowed automatic;
    automatic.pictureRate = fractional ? 48000.0 / 1001 : 48.0;
    Allowed keep = automatic;
    keep.fewerLines = false;
    check(std::fabs(RefreshRate(own) - automatic.pictureRate) < 0.0005 && !SameTiming(own, other),
          "the two projector timings stay distinct", std::to_string(own.clock));

    for (const bool reversed : {false, true})
    {
      const std::string which = std::to_string(own.clock) + (reversed ? " kHz, reversed" : " kHz, forward");
      std::vector<Mode> modes;
      const auto add = [&](Mode plain, uint32_t layout)
      {
        plain.flags |= layout;
        modes.insert(reversed ? modes.begin() : modes.end(), plain);
      };
      // Choices refer to connector indices, including the 3D entries, in either order.
      const auto slot = [&](int i) { return reversed ? static_cast<int>(modes.size()) - 1 - i : i; };

      add(own, 0);
      add(other, 0);
      const output::FrameSize size[] = {{own.hdisplay, own.vdisplay}};
      const bool twoPictures = output::ShowsTwoPictures(size, TakesStereo(modes, {}));
      check(!twoPictures && !TakesStereo(modes, {}) && Offers(modes).size() == 2,
            "the two detailed timings alone do not advertise 3D", which);

      add(other, FLAG_3D_SIDE_BY_SIDE_HALF);
      add(other, FLAG_3D_FRAME_PACKING);
      auto offers = Offers(modes);
      const auto untold = Choose(offers, slot(0), Arrangement::SIDE_BY_SIDE, automatic);
      check(untold == Choice{} && !PrefersTopAndBottom(offers, slot(0), automatic),
            "neither half SBS nor frame packing may borrow the other rate", which);
      check(ShownOf(LayoutOf(own.flags), Layout::NONE, true, false) == Shown::SIDE_BY_SIDE_UNTOLD,
            "side by side without signaling at the chosen rate", which);
      const auto split = eye(own, sbs, 0, 1.0f);
      check(split.iWidth == 1920 && split.iHeight == 2160 && split.fPixelRatio == 2.0f,
            "the two halves of plain 2160p are each 1920x2160", which);

      add(hd, 0);
      add(hd, FLAG_3D_SIDE_BY_SIDE_HALF);
      offers = Offers(modes);
      const auto half = Choose(offers, slot(0), Arrangement::SIDE_BY_SIDE, automatic);
      check(half == Choice{Layout::SIDE_BY_SIDE_HALF, slot(4), slot(5), false} &&
                ShownOf(LayoutOf(modes[half.mode].flags), Layout::NONE, true, false) == Shown::SIDE_BY_SIDE_HALF,
            "Automatic can signal SBS at 1080p at the same rate", which);
      const auto lower = eye(modes[slot(5)], sbs, flagSBS, 2.0f);
      check(lower.iWidth == 960 && lower.iHeight == 1080 && lower.fPixelRatio == 2.0f,
            "a flagged 1080p mode gives 960x1080 per eye with the pixel ratio applied once", which);
      check(Choose(offers, slot(0), Arrangement::SIDE_BY_SIDE, keep) == Choice{},
            "keep 2160p leaves the projector to switch by hand", which);
      Allowed listed = automatic;
      listed.otherSize = false;
      check(Choose(offers, slot(0), Arrangement::SIDE_BY_SIDE, listed) == Choice{},
            "the 2160p whitelist excludes the 1080p mode", which);

      add(own, FLAG_3D_SIDE_BY_SIDE_HALF);
      add(own, FLAG_3D_FRAME_PACKING);
      offers = Offers(modes);
      const bool prefer = PrefersTopAndBottom(offers, slot(0), automatic);
      const bool manualPacked = output::MayDrawForFramePacking(sbs, false) && prefer;
      const auto chosen =
          Choose(offers, slot(0), ArrangementToChoose(manualPacked, manualPacked, false), automatic);
      check(!manualPacked && chosen == Choice{Layout::SIDE_BY_SIDE_HALF, slot(0), slot(6), false} &&
                Choose(offers, slot(0), Arrangement::SIDE_BY_SIDE, keep) == chosen,
            "manual SBS keeps 2160p even with frame packing available", which);
      const bool pack = output::MayDrawForFramePacking(sbs, true) && prefer;
      const auto packed = Choose(offers, slot(0), ArrangementToChoose(pack, pack, false), automatic);
      check(pack && packed == Choice{Layout::FRAME_PACKING, slot(0), slot(7), false} &&
                ShownOf(LayoutOf(modes[packed.mode].flags), Layout::NONE, true, true) == Shown::FRAME_PACKING,
            "Same as movie can use frame packing at this rate", which);
      const auto full = eye(modes[slot(7)], tb, flagTB, 1.0f);
      check(full.iWidth == 3840 && full.iHeight == 2160 && full.iBlanking == 90 && full.fPixelRatio == 1.0f,
            "frame packing keeps each eye whole and excludes the gap", which);
      Allowed refused = automatic;
      refused.framePacking = false;
      check(!PrefersTopAndBottom(offers, slot(0), refused) &&
                Choose(offers, slot(0), ArrangementToChoose(pack, pack, true), refused) == chosen,
            "after a refusal, use SBS at the same rate", which);

      const auto menus = output::MenusAfterStop(twoPictures);
      const auto whole = eye(own, menus, 0, 1.0f);
      check(menus == RenderStereoMode::OFF && whole.iWidth == 3840 && whole.iHeight == 2160 &&
                whole.fPixelRatio == 1.0f &&
                ShownOf(LayoutOf(own.flags), Layout::NONE, menus == sbs || menus == tb, menus == tb) == Shown::NONE,
            "with 3D off at stop the 2D menus use the full frame", which);
    }
  }
}

void MadeRates()
{
  using namespace KODI::WINDOWING::GBM::STEREO;
  namespace output = KODI::GUILIB::STEREO_OUTPUT;
  namespace mode48 = KODI::WINDOWING::MODE48;
  constexpr uint32_t sync = mode48::FLAG_PHSYNC | mode48::FLAG_PVSYNC;
  constexpr RenderStereoMode sbs = RenderStereoMode::SPLIT_VERTICAL;
  const Mode uhd60{594000, 3840, 4016, 4104, 4400, 0, 2160, 2168, 2178, 2250, 0, sync};
  const Mode uhd24{297000, 3840, 5116, 5204, 5500, 0, 2160, 2168, 2178, 2250, 0, sync};
  const Mode hd24{74250, 1920, 2558, 2602, 2750, 0, 1080, 1084, 1089, 1125, 0, sync};
  for (const Mode& from : {uhd60, uhd24})
    for (const bool fractional : {true, false})
    {
      const auto rated = [&](Mode mode, uint32_t layout)
      {
        if (fractional)
          mode.clock = static_cast<uint32_t>(std::lround(mode.clock / 1.001));
        mode.flags |= layout;
        return mode;
      };
      mode48::Timing base;
      base.clock = static_cast<int>(from.clock), base.flags = sync;
      base.hdisplay = from.hdisplay, base.hsyncStart = from.hsyncStart, base.hsyncEnd = from.hsyncEnd;
      base.htotal = from.htotal, base.vdisplay = from.vdisplay, base.vsyncStart = from.vsyncStart;
      base.vsyncEnd = from.vsyncEnd, base.vtotal = from.vtotal;
      const std::optional<mode48::Timing> timing = mode48::Made(base, fractional);
      const std::string which = std::string(from.htotal == 4400 ? "of the 60 Hz mode" : "of the 24 Hz mode") +
                                (fractional ? ", 47.952 Hz" : ", 48 Hz");
      check(timing.has_value(), "a 48 Hz mode is made", which);
      if (!timing)
        continue;
      Mode made = from;
      made.clock = static_cast<uint32_t>(timing->clock);
      // (as if it were in the list of the connector: it is not, and Kodi asks for no 3D mode of it, below)
      const std::vector<Mode> modes = {uhd60,
                                       rated(uhd24, 0),
                                       rated(hd24, 0),
                                       rated(hd24, FLAG_3D_FRAME_PACKING),
                                       rated(hd24, FLAG_3D_TOP_AND_BOTTOM),
                                       made};
      const std::vector<Offer> offers = Offers(modes);
      Allowed film;
      film.pictureRate = fractional ? 48000.0 / 1001 : 48.0;
      check(std::fabs(RefreshRate(made) - film.pictureRate) < 0.001 && TakesStereo(modes, {}),
            "... at the rate of the video, on a display with 3D", which);
      const bool prefer = PrefersTopAndBottom(offers, 5, film);
      const bool pack = output::MayDrawForFramePacking(sbs, true) && prefer;
      check(!prefer && Choose(offers, 5, Arrangement::SIDE_BY_SIDE, film) == Choice{} &&
                Choose(offers, 5, ArrangementToChoose(pack, pack, false), film) == Choice{} &&
                Choose(offers, 5, Arrangement::TOP_AND_BOTTOM, film) == Choice{},
            "at 48 the frame packing of 24 Hz is not taken: side by side at 2160p", which);
      check(ShownOf(LayoutOf(made.flags), Layout::NONE, true, false) == Shown::SIDE_BY_SIDE_UNTOLD,
            "... shown untold", which);
      film.pictureRate /= 2;
      const bool prefer24 = PrefersTopAndBottom(offers, 1, film);
      const bool pack24 = output::MayDrawForFramePacking(sbs, true) && prefer24;
      check(pack24 && Choose(offers, 1, ArrangementToChoose(pack24, pack24, false), film) ==
                          Choice{Layout::FRAME_PACKING, 2, 3, false},
            "a film at 24 on the same display: frame packing", which);
    }
  const std::string get = Body(Read("xbmc/windowing/gbm/WinSystemGbm.cpp"), "bool CWinSystemGbm::GetStereoOutputMode(");
  const size_t said = get.find("if (!entry.strDoubledFrom.empty())"), asked = get.find("STEREO::Choose(");
  const size_t left = get.find("if (entry.strId.empty())\n    return false;");
  check(said < left && left < asked && asked != std::string::npos,
        "WinSystemGbm.cpp: of a made mode, which has no place in the list, no 3D mode is asked for: it stays");
}

void Source()
{
  using SOURCE_RATE::SourceLimited;
  check(SourceLimited(10000, 8000) && !SourceLimited(10000, 7999),
        "the source is what a buffering waited for: the cache waited for it 80 % of the time or more");
  check(SourceLimited(10000, -1), "where that is not known, as before (the source)");
  const std::string fc = Read("xbmc/filesystem/FileCache.cpp");
  check(Has(fc, "  m_sourceWait.Reset();") &&
            Has(fc, "      const auto readStart = m_sourceWait.Begin();\n"
                    "      iRead = m_source->Read(buffer.get(), maxSourceRead);\n"
                    "      m_sourceWait.Finish();") &&
            Has(fc, "    m_sourceWait.Begin();\n"
                    "    const int64_t result = m_source->Seek(position, SEEK_SET);\n"
                    "    m_fillSeeks.fetch_add(1);\n"
                    "    const DWORD error = GetLastError();\n"
                    "    m_sourceWait.Finish();") &&
            Has(fc, "        m_sourceWait.Begin();\n"
                    "        const int64_t sourceSeekResult = m_source->Seek(cacheMaxPos, SEEK_SET);\n"
                    "        m_sourceSeeks.fetch_add(1);\n"
                    "        const DWORD sourceSeekError = GetLastError();\n"
                    "        m_sourceWait.Finish();") &&
            Has(fc, "    status->sourceWaitMs = m_sourceWait.Milliseconds();") &&
            Has(fc, "        m_sourceBytes.fetch_add(static_cast<uint64_t>(iRead));") &&
            Has(fc, "        m_sourceSeeks.fetch_add(1);") && Has(fc, "    status->sourceCounted = true;"),
        "FileCache.cpp: what the source sent, how long the cache waited for it, its seeks");
  const std::string vp = Body(Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp"), "void CVideoPlayer::WatchBuffering(bool ends)");
  check(Has(vp, "  const int64_t bytes = counted ? static_cast<int64_t>(status.sourceBytes)\n"),
        "VideoPlayer.cpp: a buffering measured by what the cache took from the source");
  check(Has(vp, "  if (m_buffering.told || !limited || !SOURCE_RATE::Slower(ms, sent, m_buffering.fileRate))\n    return;"),
        "VideoPlayer.cpp: the user told only where the source is what the player waited for");
  check(Has(Read("xbmc/filesystem/IFileTypes.h"), "  uint64_t maxforward{0};"),
        "IFileTypes.h: every field of SCacheStatus initialised");
}
} // namespace

int main()
{
  Libass();
  Bitmaps();
  Stop();
  StereoChoice();
  ProjectorRates();
  MadeRates();
  Source();
  std::printf("%d checks\n%d failed\n", checks, failures);
  return failures ? 1 : 0;
}
