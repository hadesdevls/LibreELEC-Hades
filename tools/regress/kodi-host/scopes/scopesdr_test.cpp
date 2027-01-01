/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "HadesScopesFrames.h"
#include "HadesScopesGL.h"
#include "HadesScopesService.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <semaphore>
#include <thread>
#include <utility>

#include <scopesdr_types.inc>
using KODI::UTILS::Colorimetry;
using KODI::UTILS::Eotf;
using namespace HADES_SCOPES;

// Stand in for the window, the texture and the display. The production code
// selects the capture metadata, the displayed target and the comparison.
enum { AVCOL_PRI_BT2020, AVCOL_PRI_BT709, AVCOL_RANGE_MPEG, AVCOL_RANGE_JPEG,
       AVCOL_TRC_ARIB_STD_B67, AVCOL_TRC_SMPTE2084, AVCOL_TRC_BT2020_10, AVCOL_TRC_IEC61966_2_1 };
struct ImageColorMetadata
{
  int primaries{}, transfer{}, range{}, rangeBits{8};
};
struct CWinSystemBase
{
  virtual ~CWinSystemBase() = default;
  Colorimetry color{Colorimetry::DEFAULT};
  Eotf eotf{Eotf::TRADITIONAL_SDR};
  bool capture{}, limited{};
  int codeBits{8};
  Eotf GetEotf() const { return eotf; }
  Colorimetry GetColorimetry() const { return color; }
  bool HasCaptureFramebuffer() const { return capture; }
  bool UseLimitedColor() const { return limited; }
  int GetOutputCodeBits() const { return codeBits; }
};
struct Bridge
{
  dvbridge_picture_info picture{};
  bool whole{true};
  mutable int reads{};
  const dvbridge_picture_info* DrawnPictureInfo() const
  {
    ++reads;
    return whole ? &picture : nullptr;
  }
};
namespace KODI::WINDOWING::GBM
{
struct CWinSystemGbm : CWinSystemBase
{
  const CWinSystemGbm* DeclaredDisplay() const { return this; }
  int DesiredContentMaxLuminance() const { return 670; }
};
struct CWinSystemGbmGLESContext : CWinSystemGbm
{
  bool m_dvSignalling{}, m_dvMenus{}, m_conversionCopied{};
  Bridge* m_dvConvertBridge{};
  struct
  {
    bool held{};
    bool HeldHdr10Tunnel() const { return held; }
  } m_outputHandover;
  std::optional<std::pair<float, float>> DrawnSdrTarget() const;
};
} // namespace KODI::WINDOWING::GBM
#define HAVE_DVBRIDGE 1
#include <scopesdr_signal.inc>

namespace
{
std::binary_semaphore idle{0}, drawn{0}, resumeDrawing{0};
std::atomic<bool> holdDrawing{false};
#include <scopedrawer.inc>
int failures=0;

void Check(bool ok, const char* text)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", text);
  if (!ok)
    ++failures;
}

bool Near(double a, double b)
{
  return std::abs(a-b) < 1e-7;
}

Stats Sample(Signal signal, int level)
{
  std::vector<uint32_t> counters(WORDS);
  const auto params = ParamsOf(signal,1,1,0);
  AccumulateSample(counters.data(),params,0,0,level,level,level);
  return StatsOf(counters.data(),signal);
}

void Outputs()
{
  KODI::WINDOWING::GBM::CWinSystemGbmGLESContext ws;
  Bridge bridge;
  double peak = -1;
  const auto output = [&] { return OutputSignal(ws,peak); };
  Check(output() == Signal{} && peak == 0.0, "ordinary SDR retains the reference");
  CWinSystemBase plain;
  Check(OutputSignal(plain,peak) == Signal{}, "a window without the bridge retains its scale");
  ws.m_dvConvertBridge = &bridge;
  auto& p = bridge.picture;
  p.mapped = true;
  p.sdr_white = 300;
  p.sdr_gamma = 2.2f;
  Check(output() == Signal{} && bridge.reads == 0, "no copy has no target");
  ws.m_conversionCopied = true;
  const auto bright = output();
  Check(bright.sdrWhite == 300 && bright.sdrGamma == 2.2, "output uses the picture just drawn");
  ws.limited = true;
  ws.color = Colorimetry::DCI_P3_RGB_D65;
  const auto p3 = output();
  Check(p3.primaries == Primaries::P3D65 && p3.limited && p3.sdrGamma == 2.2 && p3.sdrWhite == 300,
        "P3-D65 is kept with the output range");
  ws.color = Colorimetry::BT2020_RGB;
  Check(output().primaries == Primaries::BT2020, "BT.2020 keeps its primaries");
  ws.color = Colorimetry::DEFAULT;
  // the codes that a limited output of 8, 10 and 12 bits has at black and white, in those of 0-1023
  bool ends = true;
  for (int bits : {8,10,12})
  {
    ws.codeBits = bits;
    const auto s = output();
    const double top = (1 << bits) - 1, step = 1 << (bits - 8);
    ends &= CodeOfNorm(s,0.0) == std::lround(16*step*1023/top) &&
            CodeOfNorm(s,1.0) == std::lround(235*step*1023/top) &&
            std::abs(NormOfCode(s,235*step*1023/top)-1.0) < 1e-12;
  }
  Check(ends, "a limited range is read at the depth of the output");
  const auto twelve = output();
  ws.codeBits = 8;
  Check(output() != twelve, "a limited range of another depth is another scale");
  ws.limited = false;
  const auto eight = output();
  ws.codeBits = 12;
  Check(output() == eight && eight == bright, "a full range is one scale at every depth");
  ws.codeBits = 8;
  p.mapped = false;
  Check(output() == Signal{}, "a plain frame forgets earlier conversion data");
  p.mapped = true;
  bridge.whole = false;
  Check(output() == Signal{}, "a discarded picture has no target");
  bridge.whole = true;
  ws.m_dvSignalling = true;
  Check(output() == Signal{}, "native output cannot inherit SDR conversion data");
  ws.m_dvSignalling = false;
  ws.m_outputHandover.held = true;
  Check(output() == Signal{}, "the HDR tunnel cannot inherit SDR conversion data");
  ws.m_outputHandover.held = false;
  p.sdr_white = 0;
  Check(output() == Signal{}, "a partial white leaves the reference intact");
  p.sdr_white = 203;
  p.sdr_gamma = 0;
  Check(output() == Signal{}, "a partial gamma leaves the reference intact");
  p.sdr_gamma = 2.4f;
  const auto reference = output();
  Check(reference.sdrWhite == 203 && reference.sdrGamma == 2.4, "reference white is 203");
  p.sdr_white = 100;
  Check(output() == Signal{}, "the projector preset is identical to the SDR reference scale");
  p.sdr_white = 300;
  p.sdr_gamma = 2.2f;
  const int reads = bridge.reads;
  ws.eotf = Eotf::PQ;
  ws.color = Colorimetry::BT2020_RGB;
  const auto pq = output();
  Check(pq.transfer == Transfer::PQ && pq.primaries == Primaries::BT2020 &&
            peak == 670 && Near(NitsOfCode(pq,1023),10000), "PQ scale and display peak stay absolute");
  ws.eotf = Eotf::HLG;
  const auto hlg = output();
  // The finite precision of A/B/C in the existing HLG function gives this value at full scale.
  Check(hlg.transfer == Transfer::HLG && peak == 0.0 && Near(NitsOfCode(hlg,1023),1000.0000292399304),
        "HLG retains its reference display");
  ws.capture = true;
  ws.eotf = Eotf::TRADITIONAL_SDR;
  Check(output() == pq && bridge.reads == reads, "capture tunnel and HDR do not ask for the last SDR texture");

  dvbridge_hdr10_mapping mapping{};
  mapping.enabled = true;
  mapping.target = DVBRIDGE_HDR10_TARGET_SDR;
  mapping.gamut = DVBRIDGE_HDR10_GAMUT_BT709;
  mapping.peak = 300;
  mapping.gamma22 = true;
  const auto aside = AsideSignalOf(mapping);
  Check(aside == bright, "profile comparison uses the bright-room transfer");
  mapping.gamut = DVBRIDGE_HDR10_GAMUT_P3_D65;
  mapping.gamma22 = false;
  mapping.peak = 150;
  mapping.gamma = 1.8f;
  const auto custom = AsideSignalOf(mapping);
  Check(custom.sdrWhite == 150 && custom.sdrGamma == 1.8 && custom.primaries == Primaries::P3D65,
        "profile comparison keeps custom gamma and P3");
  mapping.target = DVBRIDGE_HDR10_TARGET_HDR10;
  Check(AsideSignalOf(mapping) == pq, "the PQ profile comparison is unchanged");

  const auto with = Sample(bright,768);
  const auto without = Sample(aside,512);
  Check(Near(100.0*(with.peakNits/without.peakNits-1.0),100.0*(std::pow(1.5,2.2)-1.0)) &&
            Near(with.averageNits,with.peakNits) && Near(without.averageNits,without.peakNits),
        "relative profile brightness is measured in light");
}

void Signals()
{
  bool power = true, roundTrip = true, ire = true, scale = true;
  for (bool limited : {false,true})
  {
    Signal reference;
    reference.limited = limited;
    const auto original = MarksOf(reference);
    for (int next : {18,20,22,24,26,28})
    {
      Signal s = reference;
      const double gamma = next / 10.0;
      const int white = next == 18 ? 20 : next == 28 ? 1500 : 203;
      s.SetSdrTarget(static_cast<float>(white), static_cast<float>(gamma));
      const auto labels = MarksOf(s);
      scale &= labels.size() == original.size();
      for (size_t i=0; i<std::min(labels.size(),original.size()); ++i)
        scale &= labels[i].text == original[i].text && labels[i].code == original[i].code;
      const int black = limited ? 64 : 0, peak = limited ? 940 : 1023;
      for (int i=0; i<=1023; ++i)
      {
        const double normalized = static_cast<double>(i-black)/(peak-black);
        const double light = std::pow(std::clamp(normalized,0.0,1.0),gamma)*white;
        power &= Near(NitsOfCode(s,i),light);
        roundTrip &= CodeOfNits(s,light) == std::clamp(i,black,peak);
        ire &= Near(IreOfCode(s,i),100.0*normalized);
      }
      const auto middle=Sample(s,512);
      const double expected=100.0*(512-black)/(peak-black);
      ire &= Near(middle.peakIre,expected) && Near(middle.averageIre,expected) &&
             Near(middle.p95,expected) && Near(middle.p99,expected);
    }
  }
  Check(power,"12288 SDR codes follow the display power");
  Check(roundTrip,"the inverse recovers every SDR code within range");
  Check(ire,"the peaks, means and percentiles stay in IRE including footroom");
  Check(scale,"the IRE scale and marks do not change");
  Signal s;
  s.SetSdrTarget(150.0f,std::numeric_limits<float>::quiet_NaN());
  s.SetSdrTarget(std::numeric_limits<float>::infinity(),1.8f);
  s.SetSdrTarget(-100.0f,2.6f);
  s.SetSdrTarget(147.0f,0.0f);
  Check(s == Signal{},"a malformed target cannot supply either component");
  s.transfer = Transfer::PQ;
  const auto pq=s;
  s.SetSdrTarget(200.0f,1.8f);
  Check(s == pq,"an SDR target has no effect on PQ");

  // Independent BT.709 to XYZ, for mixed colors whose chromaticity depends on the power.
  s = Signal{};
  s.SetSdrTarget(150.0f,1.8f);
  const auto params=ParamsOf(s,1,1,0.0);
  std::vector<uint32_t> bins(WORDS);
  AccumulateSample(bins.data(),params,0,0,800,280,32);
  const double r=std::pow(800./1023,1.8), g=std::pow(280./1023,1.8), b=std::pow(32./1023,1.8);
  const double x=.41239080*r+.35758434*g+.18048079*b;
  const double y=.21263901*r+.71516868*g+.07219232*b;
  const double z=.01933082*r+.11919478*g+.95053215*b;
  const int bx=static_cast<int>(x/(x+y+z)*128.0/.8);
  const int by=static_cast<int>(y/(x+y+z)*128.0/.9);
  Check(bins[W_CIE_TOTAL]==1 && bins[OFF_CIE+by*CIE_BINS+bx]==1,
        "the chart uses the mapped gamma for a mixed color");
  const int code=static_cast<int>(std::lround(1023*std::pow(y,1./1.8)));
  Check(bins[OFF_HIST_Y+code]==1 && bins[W_MAX_CODE]==800,
        "luminance is computed in light while MaxRGB is unchanged");
}

void TheFilm()
{
  CDrawer drawer;
  Shown shown;
  const auto wait=[] {
    if (!idle.try_acquire_for(std::chrono::seconds(10)))
      std::abort();
  };
  drawer.m_for = DIALOG;
  drawer.Start();
  wait();
  constexpr int HEIGHT=400;
  Want want;
  want.length=10.0;
  want.Of(Graph::FILM)={10,HEIGHT};
  want.Of(Graph::WAVE)={200,100};
  want.Of(Graph::LIGHT)={200,100};
  drawer.Show(want);
  wait();
  const auto draw=[&](int level, int white, float gamma, double second, bool mixed=false, unsigned int video=1) {
    auto job=std::make_unique<std::pair<Pass,Context>>();
    auto& [p,c]=*job;
    c.video=video;
    c.seconds=second;
    c.output.SetSdrTarget(static_cast<float>(white),gamma);
    p.output=ParamsOf(c.output,1,1,0.0);
    p.outputCounts.resize(WORDS);
    AccumulateSample(p.outputCounts.data(),p.output,0,0,level,level,level);
    if (mixed)
    {
      p.hasInput=true;
      c.input.transfer=Transfer::PQ;
      p.inputCounts.resize(WORDS);
      AccumulateSample(p.inputCounts.data(),ParamsOf(c.input,1,1,0.0),0,0,760,760,760);
    }
    drawer.Post(std::move(job));
    wait();
    if (!drawer.Take(shown,shown.generation) || shown.state!=State::MEASURED)
      std::abort();
  };
  // how tall a second is
  const auto tall=[&](const Mask& mask, int second) {
    int n=0;
    for (int y=0; y<mask.height; ++y)
      n+=mask.At(second,y)>127;
    return n;
  };
  const auto at=[&](int second, double part) {
    return std::abs(tall(shown.drawn->whole->displayPeak,second)-part*HEIGHT)<=1.0;
  };
  draw(512,100,2.4f,1.0);
  const auto waveform=shown.drawn->wave.pixels;
  const auto light=shown.drawn->display.cover;
  Check(at(1,512./1023) && tall(shown.drawn->whole->displayPeak,2)==0 &&
            shown.plotSeconds == 10.0 && shown.FilmSpan(10.975) == 10.0,
        "SDR: the film in percent of its white");
  draw(300,100,2.4f,2.0);
  Check(at(1,512./1023) && at(2,300./1023),"the film grows by the second");
  draw(512,100,1.8f,3.0);
  Check(at(1,512./1023) && at(2,300./1023) && at(3,512./1023),"a gamma change leaves the past where it was");
  Check(shown.drawn->display.cover==light && shown.drawn->wave.pixels==waveform,
        "the light of a gray and its waveform do not move");
  draw(512,300,1.8f,4.0);
  Check(at(1,512./1023) && at(2,300./1023) && at(3,512./1023) && at(4,512./1023),
        "a change of white leaves the past where it was");
  draw(512,300,2.2f,1.0,true,2);
  const double mapped=300*std::pow(512./1023,2.2);
  Check(shown.hasInput && !shown.filmScale.percent && at(1,NitsToPq(mapped)/NitsToPq(shown.filmScale.topNits)) &&
            Near(shown.outStats.peakNits,mapped) && Near(shown.outStats.averageNits,mapped),
        "an HDR film shown in SDR: the light that goes out on the scale of the film");
  const double source=760./1023/NitsToPq(shown.filmScale.topNits);
  Check(std::abs(tall(shown.drawn->whole->filmPeak,1)-source*HEIGHT)<=1.0,"the light of the HDR film stays where it is");
  draw(512,600,2.2f,2.0,true,2);
  Check(at(1,NitsToPq(mapped)/NitsToPq(shown.filmScale.topNits)) && at(2,NitsToPq(2*mapped)/NitsToPq(shown.filmScale.topNits)),
        "in light, what went out before a change of white is what it was");
  draw(512,100,2.4f,1.0,false,3);
  Check(shown.filmScale.percent && at(1,512./1023),"returning to SDR drops the scale in light");
  drawer.Stop();
}
} // namespace

int main()
{
  Outputs();
  Signals();
  TheFilm();
  std::printf("SCOPESDR %s (%d failed)\n",failures ? "FAILED" : "PASSED",failures);
  return failures ? 1 : 0;
}
