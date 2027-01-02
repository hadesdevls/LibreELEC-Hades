/* SPDX-License-Identifier: GPL-2.0-or-later
 * Hades HDR10 to SDR. Exercise the decisions on the rendering side of the queue.
 */
#include "untagged_fixture.h"
namespace HAND = KODI::WINDOWING::GBM::BY_HAND;

namespace
{
int checks, failures;
void Check(bool ok, const char* name)
{
  ++checks;
  failures += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", name);
}
struct Player
{
  CWinSystemGbmGLESContext w;
  CVaapiRenderPicture va;
  VideoPicture p;
  CRendererVAAPIGLES render;
  PictureBuffer& b = render.m_buffers[0];
  Player() { p.videoBuffer = &va; }
  bool Wants() { return render.WantsPlainMapping(p); }
  void Next()
  {
    ++b.doviSerial;
    b.scenePts += b.doviDuration;
  }
  void Offer(unsigned code, float grid = 0.1f) { w.Offer(b.scenePts, code, grid); }
  bool Mapped(unsigned code)
  {
    const unsigned before = w.draws;
    return render.RenderPlainMapping(0) == 1 && w.draws == before + 1 && w.drawn.scene.present &&
        !w.drawn.scene.at_peak && w.drawn.scene.max_pq == float(code) / 4095.0f &&
        !w.drawn.max_luma && !w.drawn.max_cll;
  }
  bool Fallback()
  {
    const unsigned before = w.draws, discarded = w.discards;
    return render.RenderPlainMapping(0) == DVBRIDGE::CONVERSION_NOT_ASKED && before == w.draws &&
        w.discards == discarded + 1;
  }
};

void Route()
{
  Player a;
  Check(a.Wants(), "P010-PQ-2020-ncl");
  Check(!DVBRIDGE::WantsPlainMapping(&a.p, VS_TONEMAPMETHOD_BT2390), "no-renderer-no-samples");
  a.render.m_videoSettings.m_ToneMapMethod = VS_TONEMAPMETHOD_BT2390_LIBPLACEBO;
  Check(a.Wants(), "second-knee");
  for (int i = 0; i < VS_TONEMAPMETHOD_BT2390; ++i)
  {
    a.render.m_videoSettings.m_ToneMapMethod = i;
    Check(!a.Wants(), std::array{"off", "reinhard", "aces", "hable"}[i]);
  }
  a.render.m_videoSettings.m_ToneMapMethod = VS_TONEMAPMETHOD_BT2390;
  a.w.sdr = false;
  Check(!a.Wants() && HAND::reads == 0, "hdr-output-no-setting-read");
  a.w.forced = true;
  Check(a.Wants(), "hdr-display-sdr-chosen");
  a.w.sdr = true;
  a.w.forced = false;
  a.p.color_range = 1;
  Check(!a.Wants(), "no-full-range-measurement");
  a.p.color_range = 0;
  a.p.iFlags = DVP_FLAG_INTERLACED;
  Check(!a.Wants(), "no-fields");
  a.p.iFlags = 0;
  a.p.stereoMode = 1;
  a.w.takeStereo = true;
  Check(!a.Wants(), "no-stereo-even-when-split");
  a.p.stereoMode = 0;
  a.p.doviMetadata.has = true;
  Check(!a.Wants(), "no-rpu");
  a.p.doviMetadata.has = false;
  a.p.hdr10PlusDynamic = true;
  Check(!a.Wants(), "no-dynamic-hdr10plus");
  a.p.hdr10PlusDynamic = false;
  a.p.hdrType = StreamHdrType::HDR_TYPE_DOLBYVISION;
  a.p.doviBaseIsPicture = true;
  Check(!a.Wants(), "no-dovi-base-only");
  a.p.hdrType = StreamHdrType::HDR_TYPE_HDR10PLUS;
  Check(!a.Wants(), "no-hdr10plus-gap");
  a.p.hdrType = StreamHdrType::HDR_TYPE_HDR10;
  a.render.convert = true;
  Check(!a.Wants(), "no-reconstruction");
  a.render.convert = false;
  a.p.color_space = 0;
  Check(!a.Wants(), "no-other-matrix");
  a.p.color_space = AVCOL_SPC_BT2020_NCL;
  a.p.color_primaries = 0;
  Check(!a.Wants(), "no-other-primaries");
  a.p.color_primaries = AVCOL_PRI_BT2020;
  a.p.iWidth = 4097;
  Check(!a.Wants(), "no-oversize");
  a.p.iWidth = 3840;
  a.va.procPic.fourcc = VA_FOURCC_NV12;
  Check(!a.Wants(), "no-nv12");
  a.va.procPic.fourcc = VA_FOURCC_P012;
  Check(!a.Wants(), "no-p012");
  a.va.procPic.fourcc = VA_FOURCC_P016;
  Check(!a.Wants(), "no-p016");
  a.va.procPic.fourcc = VA_FOURCC_P010;
  a.va.procPic.videoSurface = VA_INVALID_ID;
  Check(!a.Wants(), "no-invalid-surface");
  a.va.procPic.videoSurface = 9;
  a.p.pts = DVD_NOPTS_VALUE;
  Check(!a.Wants(), "no-missing-pts");
  a.p.pts = NAN;
  Check(!a.Wants(), "no-nan-pts");
  a.p.pts = INFINITY;
  Check(!a.Wants(), "no-infinite-pts");
  a.p.pts = 0;
  a.p.hasDisplayMetadata = true;
  Check(a.Wants(), "primaries-without-luminance");
  a.p.hasLightMetadata = true;
  a.p.lightMetadata.MaxFALL = 300;
  Check(a.Wants(), "maxfall-without-maxcll");
  a.w.wanted = false;
  Check(!a.Wants(), "opt-in-only");
  HAND::peak = 600;
  Check(a.Wants(), "explicit-override");
  a.b.sceneMeasured = false;
  Check(a.render.RenderPlainMapping(0) == 1 && a.w.drawn.max_luma == 600 &&
            !a.w.drawn.scene.present && !a.w.asked, "use-declared-override");
  HAND::peak = 0;
  a.p.lightMetadata.MaxCLL = 800;
  Check(a.Wants(), "static-maxcll");
  a.p.lightMetadata.MaxCLL = 0;
  a.p.displayMetadata.has_luminance = true;
  a.p.displayMetadata.max_luminance = {1000, 1};
  Check(a.Wants(), "static-master");
  a.p.displayMetadata.max_luminance = {1000, 0};
  Check(!a.Wants(), "invalid-master");
  a.p.color_transfer = AVCOL_TRC_ARIB_STD_B67;
  a.p.hdrType = StreamHdrType::HDR_TYPE_HLG;
  Check(a.Wants(), "hlg-unchanged");
}
void Present()
{
  Player a;
  Check(a.Fallback() && a.w.m_sceneLate == 1, "unmeasured-at-start");
  a.Offer(4000);
  Check(a.Fallback() && a.w.asked == 1, "late-result-while-paused");
  a.Next();
  a.Offer(4095);
  Check(a.Mapped(4095), "full-pq-no-master");
  float old = a.w.drawn.scene.avg_pq;
  a.Offer(2100, 0.4f);
  Check(a.Mapped(4095) && a.w.drawn.scene.avg_pq == old && a.w.asked == 2,
        "reuse-peak-and-average-on-redraw");
  a.w.m_sceneMeasure->available = false;
  a.Next();
  // (issue 90: Kodi's curve for one picture in eight, and this one again after each, was seen as flicker)
  Check(a.Mapped(4095) && a.w.drawn.scene.avg_pq == old && a.w.m_sceneOwnLight < 0,
        "late-keeps-the-peak-of-before");
  bool stable = true;
  for (int i = 0; i < 24; ++i)
  {
    a.Next();
    if (!(i & 1)) a.Offer(3500);
    stable &= a.Mapped(4095);
  }
  Check(stable && a.w.m_sceneLate == 14, "no-switch-on-alternate-late-results");
  a.Next();
  a.Offer(2600, 0.4f);
  Check(a.Mapped(2600), "a-measured-cut-starts-its-scene");
  const unsigned asks = a.w.asked;
  ++a.b.doviSerial;
  Check(a.Mapped(2600) && a.w.asked == asks + 1, "new-serial-at-same-time-requires-sample");
  a.Next();
  const unsigned late = a.w.m_sceneLate;
  a.w.Offer(a.b.scenePts, 4095, 0.2f, false);
  Check(a.Mapped(2600) && a.w.m_sceneOwnLight < 0 && a.w.m_sceneLate == late + 1,
        "old-epoch-never-reused");
  a.w.restart = true;
  a.Next();
  Check(a.Fallback(), "restart-during-collection");
  const unsigned asked = a.w.asked;
  a.Offer(2300);
  Check(a.Fallback() && a.w.asked == asked, "restart-during-collection-no-retry-on-redraw");
  a.Next();
  a.Offer(2350);
  Check(a.Mapped(2350), "restart-recovers-on-new-picture");
  a.Next();
  a.b.scenePts += 25 * a.b.doviDuration;
  a.Offer(3800);
  Check(a.Fallback(), "gap-discards-preseek-data");
  const unsigned after = a.w.asked;
  a.Offer(2400);
  Check(a.Fallback() && a.w.asked == after, "same-pts-redraw-after-gap");
  a.Next();
  a.Offer(2500);
  Check(a.Mapped(2500), "seek-resumes");
  a.Next();
  a.b.scenePts = 2;
  Check(a.Fallback(), "backward-reset");
  a.Next();
  a.Offer(2750);
  Check(a.Mapped(2750), "no-old-highlights-after-backward-seek");
  a.w.restart = true;
  ++a.b.doviSerial;
  Check(a.Fallback(), "same-pts-new-epoch");
}
// The first picture after a seek has no earlier reading to go on with: without its own it was shown
// as the static metadata say, and the next one as its scene does.
void FirstAfterASeek()
{
  Player a;
  a.w.soon = 3900;
  Check(a.Mapped(3900) && a.w.waits == 1, "the-first-picture-waits-for-its-own-reading");
  a.Next();
  a.w.soon = 3000;
  Check(a.w.waits == 1 && !a.w.m_sceneMeasure->available, "one-wait-is-over");
  a.Fallback();
  Check(a.w.waits == 1, "an-ordinary-picture-is-never-waited-for");
  a.b.scenePts += 40 * a.b.doviDuration;
  ++a.b.doviSerial;
  a.w.soon = 2300;
  Check(a.Mapped(2300) && a.w.waits == 2, "the-first-picture-after-a-seek-waits");
  // Restarted behind the player's back (an output made again): its first picture too.
  a.w.restart = true;
  a.Next();
  a.w.soon = 2600;
  Check(a.Mapped(2600) && a.w.waits == 3, "the-first-picture-after-a-restart-waits");
  // The GPU at its limit: shown as before, and not waited for again.
  a.w.soon.reset();
  a.b.scenePts = 7;
  ++a.b.doviSerial;
  Check(a.Fallback() && a.w.waits == 4, "a-late-gpu-shows-the-static-metadata");
  a.Next();
  a.Offer(2450);
  Check(a.Mapped(2450) && a.w.waits == 4, "the-next-reading-is-taken-without-a-wait");
}
void OtherPaths()
{
  Player a;
  a.Offer(3000);
  const bool told = a.Mapped(3000) && a.w.m_handMeasured == a.b.doviVideo;
  a.Next();
  a.w.asked = 0;
  a.b.sceneMeasured = false;
  Check(told && a.Fallback() && !a.w.asked && !a.w.m_handMeasured, "not-queued");
  a.b.sceneMeasured = true;
  a.b.m_srcFullRange = true;
  Check(a.Fallback() && !a.w.asked, "full-range-at-render");
  a.b.m_srcFullRange = false;
  a.b.scenePts = NAN;
  Check(a.Fallback() && !a.w.asked, "nan-at-render");
  a.b.scenePts = 0;
  a.render.stereo = 1;
  Check(a.Fallback() && !a.w.asked, "stereo-at-render");
  a.render.stereo = 0;
  a.render.m_vaapiFourcc = VA_FOURCC_P012;
  Check(a.Fallback() && !a.w.asked, "p012-at-render");
  a.render.m_vaapiFourcc = VA_FOURCC_P010;
  a.b.hdr10PlusDynamic = true;
  Check(a.render.RenderPlainMapping(0) == 1 && a.w.drawn.hdr10plus.present && !a.w.asked,
        "hdr10plus-guides-own-picture");
  a.b.hdr10PlusDynamic = false;
  a.b.hasLightMetadata = true;
  a.b.lightMetadata.MaxCLL = 1000;
  a.b.sceneMeasured = false;
  Check(a.render.RenderPlainMapping(0) == 1 && a.w.drawn.max_cll == 1000 && !a.w.asked,
        "cll-preserved");
  a.b.hasLightMetadata = false;
  a.render.m_plainAdapt = true;
  Check(a.render.RenderPlainMapping(0) == 1 && !a.w.asked, "hdr-adaptation-unchanged");
  a.render.m_plainMap = false;
  a.render.m_plainAdapt = false;
  Check(a.render.RenderPlainMapping(0) == 1 && !a.w.asked, "reconstruction-fallback-unchanged");
  a.render.m_plainMap = true;
  a.b.m_srcColTransfer = AVCOL_TRC_ARIB_STD_B67;
  Check(a.render.RenderPlainMapping(0) == 1 && a.w.drawn.hlg && !a.w.asked, "hlg-no-pq-sampling");
  a.b.m_srcColTransfer = AVCOL_TRC_SMPTE2084;
  a.b.sceneMeasured = true;
  a.w.ready = false;
  Check(a.Fallback() && !a.w.asked, "collection-unavailable");
}
void FlashAndRedraw()
{
  Player a;
  a.Offer(4095, 0.30f);
  Check(a.Mapped(4095), "highlight-before-black");
  a.Next();
  a.Offer(0, 0);
  Check(a.Mapped(4095) && a.w.m_handMeasured == 0 && a.w.m_sceneOwnLight < 0,
        "black-stays-on-the-curve-and-reports-no-light");
  a.Next();
  a.Offer(2200, 0.03f);
  Check(a.Mapped(2200), "first-dark-picture-after-black");
  bool stable = true;
  for (int i = 0; i < 12; ++i)
  {
    a.Next();
    a.Offer(2200, 0.03f);
    stable &= a.Mapped(2200);
  }
  Check(stable, "keep-new-scene-peak-after-black");
  a.Next();
  Check(a.Mapped(2200), "missing-result-within-a-scene");
  // A cut whose reading comes late: that picture goes by the scene before, and the next one by its own,
  // also where it is darker.
  a.Next();
  Check(a.Mapped(2200), "the-picture-of-a-late-cut");
  a.Offer(3500, 0.4f);
  a.w.SceneCollectMeasurements();
  a.Next();
  Check(a.Mapped(3500) && a.w.m_sceneOwnLight < 0, "a-late-cut-starts-its-scene-on-the-next-picture");
  stable = true;
  for (int i = 0; i < 14; ++i)
  {
    a.Next();
    a.Offer(3500, 0.4f);
    stable &= a.Mapped(3500);
  }
  a.Next();
  stable &= a.Mapped(3500);
  a.Offer(2400, 0.05f);
  a.w.SceneCollectMeasurements();
  a.Next();
  a.Offer(2390, 0.05f);
  Check(stable && a.Mapped(2400) && a.w.m_handMeasured == a.b.doviVideo, "a-late-cut-to-a-darker-scene");
  a.Next();
  a.w.result = -1;
  a.Offer(3500, 0.4f);
  Check(a.render.RenderPlainMapping(0) == -1 && a.w.drawn.scene.present &&
            a.w.drawn.scene.max_pq == 3500.0f / 4095.0f,
        "failed-draw-used-accepted-sample");
  a.w.result = 1;
  const unsigned asked = a.w.asked;
  a.Offer(2100, 0.1f);
  Check(a.Mapped(3500) && a.w.asked == asked, "redraw-retries-same-accepted-sample");
}
// Kodi's curve only until there is a first reading (issue 90): never again in the video after it.
void OneCurve()
{
  for (const int every : {2, 3, 8, 30})
  {
    Player a;
    bool started = false;
    int back = 0;
    for (int i = 0; i < 600; ++i)
    {
      a.Next();
      // (one reading in every few comes late or never, scenes of 40 pictures, black between some)
      const unsigned code = i / 40 % 5 == 4 ? 0 : 1500 + 500 * (i / 40 % 5);
      if (i % every)
        a.Offer(code, code ? 0.05f + 0.1f * (i / 40 % 5) : 0.0f);
      const bool mapped = a.render.RenderPlainMapping(0) == 1;
      back += started && !mapped;
      started |= mapped;
    }
    Check(started && !back, "one-curve-from-the-first-reading");
  }
}
void DifferentConsumers()
{
  Player a;
  auto& w = a.w;
  auto* m = w.m_sceneMeasured.get();
  dvbridge_measured_l1 l{};
  auto add = [&](double pts, unsigned code, float grid)
  {
    w.Offer(pts, code, grid);
    w.SceneCollectMeasurements();
  };
  add(1, 4095, 0.30f);
  add(2, 0, 0);
  Check(dvbridge_measured_take(m, 1, &l) && l.max_pq == 4095 &&
            dvbridge_measured_take(m, 2, &l) && l.measured && l.max_pq == 4095,
        "existing-consumers-keep-their-black-cut-policy");
  dvbridge_measured_reset(m, false);
  add(1, 4095, 0.30f);
  bool first = dvbridge_measured_take_scene(m, 1, &l);
  add(2, 0, 0);
  Check(first && dvbridge_measured_take_scene(m, 2, &l) && !l.measured && l.refresh,
        "found-black-is-a-cut-not-a-late-sample");
  add(3, 2200, 0.03f);
  Check(dvbridge_measured_take_scene(m, 3, &l) && l.measured && l.max_pq == 2200,
        "take-scene-reset-on-black");
  dvbridge_measured_reset(m, false);
  add(1, 4095, 0.30f);
  first = dvbridge_measured_take_scene(m, 1, &l);
  add(2, 0, 0);
  add(3, 2200, 0.03f);
  Check(first && dvbridge_measured_take_scene(m, 2, &l) && l.measured && l.max_pq == 2200 &&
            l.own_max_pq == 0 && l.refresh, "black-cut-with-usable-lookahead");
  dvbridge_measured_reset(m, false);
  add(1, 4095, 0.30f);
  first = dvbridge_measured_take_scene(m, 1, &l);
  add(2, 0, 0);
  Check(first && !dvbridge_measured_take_scene(m, 3, &l) && !l.measured,
        "missed-black-cut-retires-old-peak");
  add(4, 2200, 0.03f);
  Check(dvbridge_measured_take_scene(m, 4, &l) && l.max_pq == 2200 && l.refresh,
        "late-black-cut-reported-on-next-usable-measurement");
}
void Counts()
{
  Player a;
  const auto& draws = a.render.m_peakWindow;
  const auto& samples = a.w.m_sceneTiming;
  a.Offer(3000);
  Check(a.Mapped(3000) && a.Mapped(3000) && a.w.m_sceneFrames == 1 && samples.reduced == 1 &&
            draws.decisions == 2 && draws.reused == 1 && !draws.returned,
        "reused-peak-counted-only-on-renderer");
  a.Next();
  Check(a.Mapped(3000) && a.Mapped(3000) && a.w.m_sceneFrames == 2 && a.w.m_sceneLate == 1 &&
            draws.decisions == 4 && draws.reused == 2 && !draws.returned,
        "a-late-picture-is-not-returned-to-kodi");
  bool unchanged = true;
  for (int i = 0; i < 236; ++i)
    unchanged &= a.Mapped(3000);
  Check(unchanged && !draws.decisions && !draws.reused && !draws.returned && a.w.asked == 2 &&
            samples.reduced == 1, "decision-window-does-not-reset-queue");
  a.Next();
  a.Offer(0, 0);
  Check(a.Mapped(3000) && samples.reduced == 2 && a.w.m_sceneLate == 1,
        "measured-black-not-late");
  for (int i = 0; i < 237; ++i)
  {
    a.Next();
    unchanged &= a.Mapped(3000);
  }
  Check(unchanged && a.w.m_sceneFrames == 240 && !a.w.m_sceneLate && !samples.reduced &&
            draws.decisions == 238 && !draws.returned,
        "sample-window-does-not-reset-decisions");
  ++a.b.doviVideo;
  a.Next();
  a.Offer(2300, 0.1f);
  Check(a.Mapped(2300) && draws.video == a.b.doviVideo && draws.decisions == 1 &&
            !draws.returned && !draws.reused, "video-starts-a-new-decision-window");
}
void Invalid()
{
  using M = DVBRIDGE::MeasuredFilmPeak;
  using C = M::Choice;
  M peak;
  bool valid = true;
  unsigned i = 0;
  for (auto x : {0.0f, -0.1f, NAN, INFINITY, 1.01f})
  {
    valid &= peak.Begin(1, 8, ++i, 40) == C::SAMPLE;
    valid &= !peak.Accept(1, true, x, 0);
    valid &= peak.Begin(1, 8, i, 40) == C::FALLBACK;
  }
  Check(valid, "reject-invalid-maximum");
  valid = true;
  for (auto x : {-0.1f, NAN, INFINITY, 1.01f})
  {
    valid &= peak.Begin(1, 8, ++i, 40) == C::SAMPLE;
    valid &= !peak.Accept(1, true, 1, x);
  }
  Check(valid, "reject-invalid-average");
  Check(peak.Begin(1, 8, ++i, 40) == C::SAMPLE && peak.Accept(1, true, 1, 0) &&
        peak.Begin(1, 8, i, 40) == C::REUSE && peak.Begin(1, 8, i, 41) == C::SAMPLE &&
        peak.Accept(1, true, 1, 0) && peak.Begin(1, 9, i, 41) == C::SAMPLE,
        "nonzero-peak-zero-average-redraw-new-pts-new-video");
}
}
int main()
{
  Route();
  Present();
  FirstAfterASeek();
  OtherPaths();
  FlashAndRedraw();
  OneCurve();
  DifferentConsumers();
  Counts();
  Invalid();
  std::printf("UNTAGGED: %d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
