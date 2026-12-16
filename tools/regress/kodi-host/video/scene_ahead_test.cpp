// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// scene_ahead_test.cpp: HDR10 mapped by its own scene, measured further ahead (videoscreen.hadeshdr10lookahead,
// xbmc/cores/VideoPlayer/VideoRenderers/SceneAhead.h of the Kodi tree). The render queue: as Kodi sizes it wherever
// the setting is off or the video is not mapped by its scene (every decoder's allowance against every renderer's
// buffers, the same queue as the formula of RenderManager.cpp before), and 2 pictures more with VA-API where it is
// mapped, never above the renderer's buffers; the surfaces of a VA-API decoder: 2 more only for a PQ stream with the
// setting on, none for dual-layer Dolby Vision, never above the 32 made at a time, for the pool of each codec that
// VAAPI.cpp gives. And in the source: the renderer's buffers (NUM_BUFFERS), the allowance of VA-API and the 32
// surfaces that the queue and the pool are checked against; the render manager, the player, the decoder and the
// renderer taking it as written. Prints a line per failed check and PASSED or FAILED (n) last.
#include "cores/VideoPlayer/VideoRenderers/SceneAhead.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using namespace KODI::RENDERQUEUE::SCENEAHEAD;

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
  std::ifstream f(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

static bool Has(const std::string& text, const std::string& what)
{
  return text.find(what) != std::string::npos;
}

// the number written right after the first what of text, or -1 (no <regex>: GCC 16 warns of its std::function as
// maybe uninitialized, and the check is built with -Werror)
static int NumberAfter(const std::string& text, const std::string& what)
{
  const size_t at = text.find(what);
  if (at == std::string::npos)
    return -1;
  size_t i = at + what.size(), digits = 0;
  int value = 0;
  for (; i < text.size() && text[i] >= '0' && text[i] <= '9'; ++i, ++digits)
    value = value * 10 + (text[i] - '0');
  return digits ? value : -1;
}

// the queue as RenderManager.cpp sized it before the setting
static int Before(int allowed, int renderBuffers)
{
  int queue = renderBuffers;
  if (allowed > 0)
    queue = std::min(allowed, renderBuffers);
  return queue;
}

int main()
{
  // --- the source: the numbers that the rule is checked against
  const std::string base = Read("xbmc/cores/VideoPlayer/VideoRenderers/BaseRenderer.h");
  const int numBuffers = NumberAfter(base, "#define NUM_BUFFERS ");
  expect(numBuffers == 6, "the renderers' buffers, NUM_BUFFERS of BaseRenderer.h, are 6 (" +
                              std::to_string(numBuffers) + ")");
  const std::string vaapiH = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/VAAPI.h");
  const int allowed = NumberAfter(vaapiH, "unsigned GetAllowedReferences() override { return ");
  expect(allowed == 4, "VA-API allows the renderer 4 pictures (" + std::to_string(allowed) + ")");
  expect(allowed + static_cast<int>(MORE) <= numBuffers,
         "VA-API's queue with the look-ahead fits in the renderers' buffers");
  const std::string vaapi = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/VAAPI.cpp");
  expect(Has(vaapi, "  VASurfaceID surfaces[" + std::to_string(SURFACES_MAX) + "];\n  int nb_surfaces = "
                    "m_vaapiConfig.maxReferences;"),
         "the decoder makes its surfaces into an array of SURFACES_MAX (" + std::to_string(SURFACES_MAX) + ")");

  // --- the queue: off, or not mapped by scene, as before, for every allowance and every renderer
  int same = 0, cases = 0;
  for (int a = 0; a <= 8; ++a)
    for (int r = 1; r <= 8; ++r)
      for (int l = 0; l <= 4; ++l)
        for (int mapped = 0; mapped < 2; ++mapped)
        {
          if (mapped && l > 0)
            continue;
          ++cases;
          same += Queue(a, r, l, mapped) == Before(a, r);
        }
  expect(same == cases, "off or not mapped by scene, the queue as before (" + std::to_string(same) + " of " +
                            std::to_string(cases) + ")");
  int asBefore = 0;
  for (int a = 1; a <= 8; ++a)
    for (int r = 1; r <= 8; ++r)
      asBefore += Queue(a, r, 0, true) == Before(a, r);
  expect(asBefore == 64, "mapped by scene without a look-ahead, the queue as before (" + std::to_string(asBefore) +
                             " of 64)");
  // VA-API with the look-ahead
  expect(Queue(4, 6, MORE, true) == 6, "VA-API mapped by scene with the look-ahead: a queue of 6");
  expect(Queue(4, 6, MORE, false) == 4, "VA-API with the look-ahead, not mapped by scene: 4, as before");
  expect(Queue(4, 6, 0, true) == 4, "VA-API mapped by scene, the setting off: 4, as before");
  // software decoding allows no number: every buffer, as before, with or without it
  expect(Queue(0, 6, MORE, true) == 6 && Queue(0, 6, 0, false) == 6, "software decoding: every buffer, as before");
  // DRM PRIME allows its own number, and its decoder keeps nothing ahead (no GetLookAheadReferences() of its own,
  // CDVDVideoCodec's 0): its queue as before
  const std::string drmH = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecDRMPRIME.h");
  const std::string drm = drmH + Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecDRMPRIME.cpp");
  const int drmAllowed = NumberAfter(drmH, "unsigned GetAllowedReferences() override { return ");
  expect(drmAllowed > 0 && !Has(drm, "GetLookAheadReferences") &&
             Queue(drmAllowed, numBuffers, 0, true) == Before(drmAllowed, numBuffers),
         "DRM PRIME: nothing kept ahead, its queue as before (it allows " + std::to_string(drmAllowed) + ")");
  // never above the renderer's buffers
  expect(Queue(4, 5, MORE, true) == 5, "never above the renderer's buffers (5)");
  expect(Queue(5, 6, MORE, true) == 6, "never above the renderer's buffers (6)");
  int above = 0;
  for (int a = 1; a <= 8; ++a)
    for (int r = 1; r <= 8; ++r)
      for (int l = 0; l <= 8; ++l)
        above += Queue(a, r, l, true) > r;
  expect(above == 0, "never above the renderer's buffers, for any allowance and look-ahead (" +
                         std::to_string(above) + " above)");

  // --- the surfaces of a VA-API decoder, for the pool of each codec (VAAPI.cpp, Open(): its references and 6 for
  // the player)
  struct
  {
    const char* codec;
    unsigned refs;
  } const codecs[] = {{"AV1", 21}, {"HEVC", 16}, {"H.264", 16}, {"VP9", 8}, {"other", 2}};
  for (const auto& c : codecs)
  {
    const unsigned pool = c.refs + 6;
    expect(DecoderMore(true, true, false, pool) == MORE,
           std::string(c.codec) + ": 2 more surfaces for a PQ stream with the setting on");
    expect(pool + DecoderMore(true, true, false, pool) <= SURFACES_MAX,
           std::string(c.codec) + ": within the 32 surfaces");
    expect(DecoderMore(false, true, false, pool) == 0, std::string(c.codec) + ": none with the setting off");
    expect(DecoderMore(true, false, false, pool) == 0, std::string(c.codec) + ": none for a stream not PQ");
    expect(DecoderMore(true, true, true, pool) == 0, std::string(c.codec) + ": none for dual-layer Dolby Vision");
  }
  expect(DecoderMore(true, true, false, SURFACES_MAX - MORE) == MORE, "2 more up to 32 surfaces");
  expect(DecoderMore(true, true, false, SURFACES_MAX - MORE + 1) == 0, "none where they would go above 32");
  expect(DecoderMore(true, true, false, 40) == 0, "none for a pool already above 32");
  // what more would need: 8 pictures ahead (6 more) for AV1 would ask for 33 surfaces
  expect(21 + 6 + 6 > SURFACES_MAX && allowed + 6 > numBuffers,
         "6 more (8 pictures ahead) would go above the 32 surfaces for AV1 and above the renderers' buffers");

  // --- the source takes it as written
  const std::string rm = Read("xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp");
  expect(Has(rm, "m_QueueSize = KODI::RENDERQUEUE::SCENEAHEAD::Queue(m_NumberBuffers, renderbuffers, m_lookAhead,\n"
                 "                                                       info.scene_mapped);"),
         "the render manager sizes its queue by Queue(), with the renderer's word on the scene");
  expect(Has(rm, "m_NumberBuffers == buffers && m_lookAhead == lookAhead &&"),
         "a change of the look-ahead sets the renderer up again");
  expect(Has(rm, "    m_lookAhead = lookAhead;\n"), "the render manager keeps the look-ahead it is given");
  const std::string vpv = Read("xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp");
  expect(Has(vpv, "                                 m_pVideoCodec->GetLookAheadReferences()))"),
         "the player gives the render manager the decoder's look-ahead");
  expect(Has(vaapi, "m_sceneAheadMore = KODI::RENDERQUEUE::SCENEAHEAD::DecoderMore(") &&
             Has(vaapi, "      m_vaapiConfig.maxReferences += m_sceneAheadMore;\n"
                        "      m_vaapiOutput.ReserveRenderPictures(NUM_RENDER_PICS + m_sceneAheadMore);"),
         "the decoder keeps the surfaces and the render pictures for it");
  expect(Has(vaapi, "boolOf(CSettings::SETTING_VIDEOSCREEN_HADESHDR10SCENES) &&\n"
                    "            boolOf(CSettings::SETTING_VIDEOSCREEN_HADESHDR10LOOKAHEAD),\n"
                    "        avctx->color_trc == AVCOL_TRC_SMPTE2084, owner && owner->NeedsDVEnhancement(),"),
         "the decoder asks for both settings, the PQ transfer and dual-layer Dolby Vision");
  expect(Has(vaapiH, "unsigned GetLookAheadReferences() override { return m_sceneAheadMore; }"),
         "the decoder tells what it keeps");
  const std::string ffh = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp");
  expect(Has(ffh, "return m_pHardware ? m_pHardware->GetLookAheadReferences() : 0;"),
         "FFmpeg's decoder passes on what its hardware decoder keeps");
  const std::string gles = Read("xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp");
  expect(Has(gles, "m_sceneMapped = plain && dvWindow->SceneMappingWanted() &&\n"
                   "                  picture.color_transfer == AVCOL_TRC_SMPTE2084 && !picture.hdr10PlusDynamic;") &&
             Has(gles, "  info.scene_mapped = m_sceneMapped;\n"),
         "the renderer says it maps the video by its scene, as it measures the pictures of it");
  const std::string settings = Read("system/settings/settings.xml");
  const size_t at = settings.find("<setting id=\"videoscreen.hadeshdr10lookahead\" type=\"boolean\"");
  const size_t end = at == std::string::npos ? at : settings.find("</setting>", at);
  const bool setting = end != std::string::npos;
  const std::string block = setting ? settings.substr(at, end - at) : std::string();
  expect(setting && Has(block, "<default>false</default>") && Has(block, "<level>3</level>") &&
             Has(block, "<dependency type=\"enable\" setting=\"videoscreen.hadeshdr10scenes\">true</dependency>"),
         "the setting is off by default, for experts, with HDR10 mapped scene by scene");
  expect(Has(Read("xbmc/settings/DisplaySettings.cpp"), "    \"videoscreen.hadeshdr10lookahead\",\n"),
         "the reset of the settings of Hades puts it back");

  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
