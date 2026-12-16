/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades (2.0): host test of when HDR goes out as RGB at 12 bits from Kodi's own buffers of 16-bit
 * components on amdgpu (xbmc/windowing/gbm/DeepRgb.h, Decide(); the setting
 * videoscreen.hadeshdrrgb12):
 *  - against the rule written the other way round (one condition that has to hold for "use", and
 *    a list of what has to hold, in order, for the reason of "no"), in every combination of its
 *    eight booleans, six drivers, five video depths, seven link formats and six link depths;
 *  - every reason reached, and said in words of its own;
 *  - named cases: the LG C5 at 3840x2160 and 24 Hz with RGB at 12 bits, and the fail-closed ones
 *    (a link not said, YCbCr, 10 bits, which amdgpu dithers, DCE, another driver, desktop GL,
 *    Dolby Vision, the tunnel, frame packing, a video of 8 bits, the setting off);
 *  - the 12-bit codes of the probe of those buffers (OwnScanout.cpp, PROBE_CODES12): each probe
 *    pixel has a component that a buffer of 10 bits and one that a buffer of 8 bits give back as
 *    another code, and every code comes back from 16 bits as it was written;
 *  - the callers in the tree (KODI_TREE): the setting (level, default, where it is shown, its
 *    place after the tunnel in every mode), its reset, its condition, the formats of the planes,
 *    the window that never takes them, the buffers made and checked as 12-bit codes, asked once
 *    the depth of the link is known, again for each video, given up where no HDR goes out, and
 *    the strings in English and Spanish.
 * Built with -I of the Kodi tree's xbmc folder; each check prints FAIL on its own line; the last
 * line says PASSED or FAILED.
 */
#include "windowing/gbm/DeepRgb.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace DR = KODI::WINDOWING::GBM::DEEP_RGB;
using W = DR::Why;

static int g_checks = 0;
static int g_failures = 0;

static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

// The LG C5 on the HDMI of a Raphael board, 3840x2160 at 23.976 Hz, a 10-bit HDR10 film: RGB at
// 12 bits on the link
static constexpr DR::Facts C5()
{
  DR::Facts f;
  f.setting = true;
  f.driver = "amdgpu";
  f.reviewedCore = true;
  f.dceRequested = false;
  f.gles = true;
  f.hdr = true;
  f.dv = false;
  f.tunnel = false;
  f.framePacked = false;
  f.videoBits = 10;
  f.linkFormat = "rgb";
  f.linkBpc = 12;
  return f;
}
static_assert(DR::Decide(DR::Facts{}) == W::SETTING, "a new Facts is off");
static_assert(DR::Use(C5()), "the LG C5 at 3840x2160 and 24 Hz with RGB at 12 bits takes them");

// The rule written the other way round: "use" is one condition
static bool UseSpec(const DR::Facts& f)
{
  return f.setting && f.driver == "amdgpu" && f.reviewedCore && !f.dceRequested && f.gles && f.hdr &&
         !f.dv && !f.tunnel && !f.framePacked && f.videoBits > 8 && f.linkFormat == "rgb" &&
         f.linkBpc >= 12;
}

// ... and the reason of "no" is the first of these that does not hold
static W ReasonSpec(const DR::Facts& f)
{
  struct Step
  {
    bool holds;
    W why;
  };
  const bool linkSaid = !f.linkFormat.empty() && f.linkBpc != 0;
  const std::vector<Step> steps = {{f.setting, W::SETTING},
                                   {f.driver == "amdgpu", W::DRIVER},
                                   {f.reviewedCore && !f.dceRequested, W::CORE},
                                   {f.gles, W::GL},
                                   {f.hdr, W::NOT_HDR},
                                   {!f.dv, W::DOLBY_VISION},
                                   {!f.tunnel, W::TUNNEL},
                                   {!f.framePacked, W::FRAME_PACKED},
                                   {f.videoBits > 8, W::VIDEO},
                                   {linkSaid, W::LINK_UNKNOWN},
                                   {f.linkFormat == "rgb", W::LINK_NOT_RGB},
                                   {f.linkBpc >= 12, W::LINK_SHALLOW}};
  for (const Step& step : steps)
    if (!step.holds)
      return step.why;
  return W::USE;
}

static void Exhaustive()
{
  const std::vector<std::string_view> drivers = {"amdgpu", "i915", "xe", "nvidia-drm", "", "AMDGPU"};
  const std::vector<int> videos = {0, 8, 10, 12, 16};
  const std::vector<std::string_view> formats = {"",         "rgb",      "ycbcr444", "ycbcr422",
                                                 "ycbcr420", "RGB",      "rgb "};
  const std::vector<unsigned int> depths = {0, 6, 8, 10, 12, 16};
  long cases = 0, wrongUse = 0, wrongWhy = 0;
  std::set<int> reached;
  for (unsigned int bits = 0; bits < (1u << 8); ++bits)
    for (std::string_view driver : drivers)
      for (int video : videos)
        for (std::string_view format : formats)
          for (unsigned int depth : depths)
          {
            DR::Facts f;
            f.setting = bits & 1;
            f.reviewedCore = bits & 2;
            f.dceRequested = bits & 4;
            f.gles = bits & 8;
            f.hdr = bits & 16;
            f.dv = bits & 32;
            f.tunnel = bits & 64;
            f.framePacked = bits & 128;
            f.driver = driver;
            f.videoBits = video;
            f.linkFormat = format;
            f.linkBpc = depth;
            ++cases;
            const W why = DR::Decide(f);
            reached.insert(static_cast<int>(why));
            if (DR::Use(f) != UseSpec(f) || (why == W::USE) != UseSpec(f))
              ++wrongUse;
            if (why != ReasonSpec(f))
              ++wrongWhy;
          }
  Check(wrongUse == 0, "use: the rule written the other way round, in every combination (" +
                           std::to_string(wrongUse) + " of " + std::to_string(cases) + " differ)");
  Check(wrongWhy == 0, "the reason: the first that does not hold, in its order, in every combination (" +
                           std::to_string(wrongWhy) + " of " + std::to_string(cases) + " differ)");
  Check(reached.size() == 13, "every answer is reached (" + std::to_string(reached.size()) + " of 13)");
  std::set<std::string> texts;
  bool empty = false;
  for (int w = 0; w <= static_cast<int>(W::LINK_SHALLOW); ++w)
  {
    const std::string text = DR::WhyText(static_cast<W>(w));
    empty = empty || text.empty();
    texts.insert(text);
  }
  Check(!empty && texts.size() == 13, "each answer is said in words of its own");
}

static void Named()
{
  DR::Facts f = C5();
  Check(DR::Decide(f) == W::USE, "the LG C5, 3840x2160 at 24 Hz, RGB at 12 bits: buffers of 16 bits");
  f.linkBpc = 16;
  Check(DR::Decide(f) == W::USE, "RGB at 16 bits on the link: buffers of 16 bits");
  f = C5();
  f.linkBpc = 10;
  Check(DR::Decide(f) == W::LINK_SHALLOW, "RGB at 10 bits (amdgpu dithers to 10): the window's buffer");
  f.linkBpc = 8;
  Check(DR::Decide(f) == W::LINK_SHALLOW, "RGB at 8 bits: the window's buffer");
  f = C5();
  f.linkFormat = "ycbcr444";
  Check(DR::Decide(f) == W::LINK_NOT_RGB, "YCbCr 4:4:4 at 12 bits: the window's buffer");
  f.linkFormat = "ycbcr420";
  Check(DR::Decide(f) == W::LINK_NOT_RGB, "YCbCr 4:2:0 (3840x2160 at 60 Hz on HDMI 2.0): the window's buffer");
  f = C5();
  f.linkFormat = "";
  Check(DR::Decide(f) == W::LINK_UNKNOWN, "a link the kernel did not say: the window's buffer");
  f = C5();
  f.linkBpc = 0;
  Check(DR::Decide(f) == W::LINK_UNKNOWN, "RGB without its depth: the window's buffer");
  f = C5();
  f.videoBits = 8;
  Check(DR::Decide(f) == W::VIDEO, "a video of 8 bits: the window's buffer");
  f = C5();
  f.driver = "i915";
  Check(DR::Decide(f) == W::DRIVER, "i915: no such path");
  f.driver = "nvidia-drm";
  Check(DR::Decide(f) == W::DRIVER, "nvidia-drm: its own half floats, not these");
  f = C5();
  f.dceRequested = true;
  Check(DR::Decide(f) == W::CORE, "amdgpu.dvbridge_dce: a display core not reviewed for it");
  f = C5();
  f.reviewedCore = false;
  Check(DR::Decide(f) == W::CORE, "a display core without the tunnel's properties: not reviewed");
  f = C5();
  f.gles = false;
  Check(DR::Decide(f) == W::GL, "desktop OpenGL: Kodi's own buffers are GLES only");
  f = C5();
  f.hdr = false;
  Check(DR::Decide(f) == W::NOT_HDR, "SDR: the window's buffer");
  f = C5();
  f.dv = true;
  Check(DR::Decide(f) == W::DOLBY_VISION, "native Dolby Vision keeps its transport");
  f = C5();
  f.tunnel = true;
  Check(DR::Decide(f) == W::TUNNEL, "HDR over the tunnel keeps it");
  f = C5();
  f.framePacked = true;
  Check(DR::Decide(f) == W::FRAME_PACKED, "a frame-packed mode keeps its own buffers");
  f = C5();
  f.setting = false;
  Check(DR::Decide(f) == W::SETTING, "the setting off, all else as the C5: the window's buffer");
}

static std::string Read(const std::string& relative)
{
  std::ifstream file(std::string(KODI_TREE) + "/" + relative, std::ios::binary);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

// The text from `from` to the next `until` (both in), or nothing
static std::string Between(const std::string& text, const std::string& from, const std::string& until)
{
  const size_t start = text.find(from);
  if (start == std::string::npos)
    return "";
  const size_t end = text.find(until, start);
  return end == std::string::npos ? "" : text.substr(start, end - start + until.size());
}

// The body of a function, from its signature to the first line that is "}" alone
static std::string Body(const std::string& text, const std::string& signature)
{
  return Between(text, signature, "\n}\n");
}

// The msgid and msgstr lines of the entry of `context` ("#60493"), or nothing
static std::pair<std::string, std::string> Entry(const std::string& po, const std::string& context)
{
  const size_t at = po.find("msgctxt \"" + context + "\"\n");
  if (at == std::string::npos)
    return {};
  const size_t id = po.find("\nmsgid \"", at);
  const size_t str = po.find("\nmsgstr \"", at);
  if (id == std::string::npos || str == std::string::npos || str < id)
    return {};
  const size_t strEnd = po.find('\n', str + 1);
  return {po.substr(id + 1, str - id - 1),
          po.substr(str + 1, strEnd == std::string::npos ? std::string::npos : strEnd - str - 1)};
}

static bool Has(const std::string& text, const std::string& what)
{
  return text.find(what) != std::string::npos;
}

static bool Before(const std::string& text, const std::string& a, const std::string& b)
{
  const size_t i = text.find(a), j = text.find(b);
  return i != std::string::npos && j != std::string::npos && i < j;
}

static void Codes()
{
  const std::string own = Read("xbmc/windowing/gbm/OwnScanout.cpp");
  const std::string table = Between(own, "constexpr unsigned int PROBE_CODES12[4][3] = {", "};");
  std::vector<unsigned int> codes;
  const std::string values = table.empty() ? std::string() : table.substr(table.find('{') + 1);
  for (size_t i = 0; i < values.size();)
  {
    if (values[i] < '0' || values[i] > '9')
    {
      ++i;
      continue;
    }
    unsigned int code = 0;
    for (; i < values.size() && values[i] >= '0' && values[i] <= '9'; ++i)
      code = code * 10 + static_cast<unsigned int>(values[i] - '0');
    codes.push_back(code);
  }
  Check(codes.size() == 12, "OwnScanout.cpp: PROBE_CODES12, four pixels of three codes (" +
                                std::to_string(codes.size()) + " read)");
  if (codes.size() != 12)
    return;
  const auto back = [](unsigned int code, double levels)
  {
    const double stored = std::round(code * levels / 4095.0);
    return static_cast<unsigned int>(std::lround(stored * 4095.0 / levels));
  };
  bool each10 = true, each8 = true, all16 = true, inRange = true;
  for (int pixel = 0; pixel < 4; ++pixel)
  {
    bool lost10 = false, lost8 = false;
    for (int c = 0; c < 3; ++c)
    {
      const unsigned int code = codes[pixel * 3 + c];
      inRange = inRange && code <= 4095;
      lost10 = lost10 || back(code, 1023.0) != code;
      lost8 = lost8 || back(code, 255.0) != code;
      all16 = all16 && back(code, 65535.0) == code;
    }
    each10 = each10 && lost10;
    each8 = each8 && lost8;
  }
  Check(inRange, "PROBE_CODES12: codes of 12 bits");
  Check(each10, "PROBE_CODES12: each pixel has a code that a buffer of 10 bits gives back as another");
  Check(each8, "PROBE_CODES12: each pixel has a code that a buffer of 8 bits gives back as another");
  Check(all16, "PROBE_CODES12: every code comes back from 16 bits as it was written");
}

static void Tree()
{
  const std::string xml = Read("system/settings/settings.xml");
  const std::string block = Between(xml, "<setting id=\"videoscreen.hadeshdrrgb12\"", "</setting>");
  Check(!block.empty(), "settings.xml: videoscreen.hadeshdrrgb12 is there");
  Check(Has(block, "type=\"boolean\" label=\"60492\" help=\"60493\">"),
        "settings.xml: a boolean, strings 60492 and 60493");
  Check(Has(block, "<condition>HAVE_GBM</condition>") && Has(block, "<condition>HAS_GLES</condition>"),
        "settings.xml: GBM and GLES");
  Check(Has(block, "<dependency type=\"visible\" on=\"property\" name=\"supportsdeeprgb\"/>"),
        "settings.xml: shown where the output can take it");
  Check(Has(block, "<level>3</level>"), "settings.xml: expert level");
  Check(Has(block, "<default>false</default>") && !Has(block, "<default>true</default>"),
        "settings.xml: off by default");
  Check(Before(xml, "<setting id=\"videoscreen.hadeshdr10tunnelall\"", "<setting id=\"videoscreen.hadeshdrrgb12\"") &&
            Before(xml, "<setting id=\"videoscreen.hadeshdrrgb12\"", "<setting id=\"videoscreen.hadeshdr420\""),
        "settings.xml: after HDR over the tunnel in every mode, before 4:2:0 for HDR");
  Check(Has(Read("xbmc/settings/Settings.h"),
            "SETTING_VIDEOSCREEN_HADESHDRRGB12 = \"videoscreen.hadeshdrrgb12\";"),
        "Settings.h: the name of the setting");
  Check(Has(Read("xbmc/settings/DisplaySettings.cpp"),
            "    \"videoscreen.hadeshdr10tunnelall\",\n    \"videoscreen.hadeshdrrgb12\",\n"),
        "DisplaySettings.cpp: in the list that \"Reset the settings of LibreELEC Hades\" resets");
  const std::string conditions = Read("xbmc/settings/SettingConditions.cpp");
  Check(Has(conditions, "m_complexConditions.try_emplace(\"supportsdeeprgb\", SupportsDeepRgbChoice);") &&
            Has(conditions, "return winSystem && winSystem->SupportsDeepRgbChoice();"),
        "SettingConditions.cpp: supportsdeeprgb asks the window system");
  Check(Has(Read("xbmc/windowing/WinSystem.h"), "virtual bool SupportsDeepRgbChoice() const { return false; }"),
        "WinSystem.h: no output takes it unless it says so");
  Check(Has(Read("xbmc/windowing/gbm/WinSystemGbm.h"),
            "    return m_hdr10TunnelProperty && m_DRM && m_DRM->DriverName() == \"amdgpu\";"),
        "WinSystemGbm.h: shown on amdgpu outputs with the tunnel's properties (the reviewed display cores)");
  Check(Has(Read("xbmc/settings/dialogs/GUIDialogSettingsBase.cpp"), "labelId >= 60490 && labelId <= 60493"),
        "GUIDialogSettingsBase.cpp: its strings read from Hades' own");

  const std::string drm = Read("xbmc/windowing/gbm/drm/DRMUtils.h");
  Check(Has(drm, "{DRM_FORMAT_XBGR16161616, 16, 0, false, {}}") &&
            Has(drm, "{DRM_FORMAT_ABGR16161616, 16, 16, false, {}}"),
        "DRMUtils.h: the planes are asked for XB48 and AB48");

  const std::string own = Read("xbmc/windowing/gbm/OwnScanout.cpp");
  Check(Has(own, "  return format == DRM_FORMAT_ABGR16161616F || format == DRM_FORMAT_XBGR16161616F;"),
        "OwnScanout.cpp: IsFloat() names the half floats (not every format of 16 bits)");
  Check(Has(own, "  return format == DRM_FORMAT_ABGR16161616 || format == DRM_FORMAT_XBGR16161616;"),
        "OwnScanout.cpp: IsUnorm16() names XB48 and AB48");
  const std::string create = Body(own, "std::shared_ptr<COwnScanout> COwnScanout::Create(");
  Check(Has(create, "  const int probeBits = IsUnorm16(format) ? 12 : bits;"),
        "Create(): buffers of 16-bit components checked with 12-bit codes");
  Check(Has(create, "  if (IsUnorm16(format) && !HasGLExtension(\"GL_EXT_texture_norm16\"))"),
        "Create(): only where GL draws into them (EXT_texture_norm16)");
  Check(!Has(create, "Probe(buffer.framebuffer, bits,") && !Has(create, "height, bits,") &&
            Has(create, "!Probe(buffer.framebuffer, probeBits, drawFailed))") &&
            Has(create, "Probe(buffer.framebuffer, probeBits, drawFailed);") &&
            Has(create, "width, height, probeBits, layout)") && Has(create, "width, height, probeBits, failed))"),
        "Create(): every probe of the buffers with the depth they are checked at");
  Check(Has(create, "IsUnorm16(format) ? GL_RGBA16_EXT"),
        "Create(): the frame flipped by the GPU drawn in 16-bit components for them");
  const std::string probe = Body(own, "bool COwnScanout::Probe(");
  Check(Has(probe, "glReadPixels(0, 0, 4, 1, GL_RGBA, GL_UNSIGNED_SHORT, values);") &&
            Has(probe, "std::lround(values[pixel * 4 + c] * 4095.0 / 65535.0)") &&
            Has(probe, "        if (code != PROBE_CODES12[pixel][c])"),
        "Probe(): read back as 16-bit values, and the 12-bit code of each compared");
  const std::string flip = Body(own, "bool COwnScanout::FlipProbe(");
  Check(Has(flip, "glReadPixels(pixel, row, 1, 1, GL_RGBA, GL_UNSIGNED_SHORT, values);") &&
            Has(flip, "expected[c] = pass == 0 ? PROBE_CODES12[pixel][c] : 0.0;"),
        "FlipProbe(): the same codes, read back as 16-bit values");

  const std::string egl = Read("xbmc/windowing/gbm/WinSystemGbmEGLContext.cpp");
  Check(Has(Body(egl, "bool CWinSystemGbmEGLContext::ChooseEGLConfig("), "!COwnScanout::IsUnorm16(format.drm)"),
        "ChooseEGLConfig(): the window never takes a format of 16-bit components");
  const std::string start = Body(egl, "bool CWinSystemGbmEGLContext::OwnScanoutStart(");
  const std::string deep = Between(start, "  if (deepRgb)\n  {", "\n  }\n  else\n");
  const std::string other = Between(start, "\n  }\n  else\n", "\n  if (candidates.empty())");
  Check(Has(deep, "if (format.active && COwnScanout::IsUnorm16(format.drm))") && !Has(deep, "IsFloat") &&
            !Has(deep, "== 10"),
        "OwnScanoutStart(): for RGB at 12 bits, buffers of 16-bit components alone");
  Check(Has(other, "COwnScanout::Bits(format.drm) == 10") && Has(other, "COwnScanout::IsFloat(format.drm)") &&
            !Has(other, "IsUnorm16"),
        "OwnScanoutStart(): otherwise 10 bits and half floats, as before");
  Check(Has(start, "    m_ownDeepRgb = deepRgb;"), "OwnScanoutStart(): which buffers are in use is kept");
  const std::string window = Body(egl, "bool CWinSystemGbmEGLContext::CreateNewWindow(");
  Check(Has(window, "  const int ownDepth = OwnScanoutOn() && !m_ownDeepRgb ? m_ownDepth : 0;") &&
            Has(window, "  else if (OwnScanoutOn() && m_ownDeepRgb)\n    OwnScanoutStop("),
        "CreateNewWindow(): a new window takes them away, to be asked again for its link");
  const std::string video = Body(egl, "bool CWinSystemGbmEGLContext::SetVideoOutput(");
  Check(Before(video, "  const int bitDepth = VideoOutputBitDepth(videoPicture);", "  m_videoBits = bitDepth;") &&
            Before(video, "  m_videoBits = bitDepth;", "return "),
        "SetVideoOutput(): the depth of each video kept for DeepRgbAsk(), before any way out of it");
  Check(Before(video, "  m_deepRgbAsked = false;\n  if (OwnScanoutOn() && m_ownDeepRgb && bitDepth > 8)\n"
                      "    return CWinSystemGbm::SetVideoOutput(videoPicture);",
               "OwnScanoutWanted(bitDepth)"),
        "SetVideoOutput(): asked again for each video, kept meanwhile for a video of more than 8 bits");
  Check(Has(Body(egl, "void CWinSystemGbmEGLContext::OwnScanoutStop("), "  m_ownDeepRgb = false;") &&
            Has(Body(egl, "bool CWinSystemGbmEGLContext::DestroyWindowSystem("), "  m_ownDeepRgb = false;"),
        "OwnScanoutStop(), DestroyWindowSystem(): forgotten with the buffers");
  const std::string follow = Body(egl, "void CWinSystemGbmEGLContext::DeepRgbFollow(");
  Check(Before(follow, "    if (OwnScanoutOn() && m_ownDeepRgb)\n      OwnScanoutStop(", "    return;") &&
            Has(follow, "  if (!OwnScanoutOn() && m_DRM && m_DRM->GetCrtc())\n    OwnScanoutStart(m_videoBits, true);"),
        "DeepRgbFollow(): given up where not wanted; made only where no buffers of Kodi's own are in use");

  const std::string gles = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  const std::string present = Body(gles, "void CWinSystemGbmGLESContext::PresentRender(");
  Check(Has(present, "        ProbeOutputDepth();\n      // Hades (2.0)") &&
            Has(present, "      else if (!m_deepRgbAsked)\n        DeepRgbAsk();"),
        "PresentRender(): asked once the depth of the link has its answer");
  Check(Has(present, "    if (!hdrOut)\n      DeepRgbFollow(false, \"no HDR goes out\");"),
        "PresentRender(): given up where no HDR goes out");
  const std::string ask = Body(gles, "void CWinSystemGbmGLESContext::DeepRgbAsk(");
  Check(Has(ask, "settings->GetBool(CSettings::SETTING_VIDEOSCREEN_HADESHDRRGB12)"), "DeepRgbAsk(): the setting");
  Check(Has(ask, "  facts.reviewedCore = SupportsHdr10TunnelChoice();") &&
            Has(ask, "  facts.dceRequested = !dce || (*dce != \"N\" && *dce != \"0\");") &&
            Has(ask, "  facts.dv = NativeDVOutputInUse() || m_dvSignalling;") &&
            Has(ask, "  facts.tunnel = Hdr10TunnelOwnsOutput();") && Has(ask, "  facts.videoBits = m_videoBits;") &&
            Has(ask, "    linkFormat = m_outLink.format;\n    facts.linkBpc = m_outLink.bpc;"),
        "DeepRgbAsk(): the facts from the kernel and the output (a parameter not read counts as DCE asked for)");
  Check(Has(ask, "  const DR::Why why = DR::Decide(facts);\n  if (why == DR::Why::USE)\n  {\n    DeepRgbFollow(true, \"\");") &&
            Has(ask, "  DeepRgbFollow(false, DR::WhyText(why));"),
        "DeepRgbAsk(): the buffers only where Decide() says so, and the log says why not");
  Check(Has(Body(gles, "void CWinSystemGbmGLESContext::ResetOutputDepth("), "  m_deepRgbAsked = false;"),
        "ResetOutputDepth(): asked again with the next answer");

  const std::string label = "msgid \"HDR as RGB at 12 bits\"\n";
  const std::string core = Read("addons/resource.language.en_gb/resources/strings.po");
  Check(Has(core, "msgctxt \"#60492\"\n" + label) && Has(core, "msgctxt \"#60493\"\nmsgid \"For experts, AMD graphics. "),
        "the strings in English (core)");
  for (const char* language : {"en_gb", "es_es", "es_ar", "es_mx"})
  {
    const std::string po = Read(std::string("addons/skin.estuary/language/resource.language.") + language +
                                "/strings.po");
    const bool spanish = std::string(language) != "en_gb";
    const std::string labelTr = spanish ? "msgstr \"HDR en RGB a 12 bits\"\n" : "msgstr \"\"\n";
    const auto [help, helpTr] = Entry(po, "#60493");
    const bool latin = std::string(language) == "es_ar" || std::string(language) == "es_mx";
    Check(Has(po, "msgctxt \"#60492\"\n" + label + labelTr) &&
              Has(help, "msgid \"For experts, AMD graphics. ") &&
              (!spanish || Has(helpTr, "msgstr \"Para expertos, gráficas AMD. ")) &&
              (!latin || !Has(helpTr, "vídeo")),
          std::string("the strings in Estuary, ") + language);
  }
}

int main()
{
  Exhaustive();
  Named();
  Codes();
  Tree();
  std::printf("%d checks, %d failed\n", g_checks, g_failures);
  std::printf("DEEPRGB-TEST %s\n", g_failures ? "FAILED" : "PASSED");
  return g_failures ? 1 : 0;
}
