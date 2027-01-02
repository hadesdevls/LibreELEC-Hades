// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Real panel methods, picture metadata, geometry thresholds, curve IDs and shader names.
#include "cores/VideoPlayer/VideoRenderers/UpscalerChoice.h"
#include "settings/HadesProfiles.h"
#include "utils/HadesPlayerInfo.h"
#include "utils/PlaybackSummary.h"
#include "utils/PlayerInfoPicture.h"
#include <limits>
#include <memory>
#include <cassert>
#include <map>
#include <cstdio>
#include <string>
#include <utility>
#include "processing_types.inc"
using KODI::UTILS::PLAYERINFO::PictureProcessing;
using KODI::UTILS::PLAYERINFO::PictureDetails;
namespace Profiles = KODI::SETTINGS::PROFILES;
using Info = std::map<std::string, std::string>;
struct StringUtils {
  static std::string Format(std::string_view format, float v) {
    assert(format == "{:.0f}" || format == "{:.1f}");
    char text[32];
    std::snprintf(text, sizeof(text), format == "{:.0f}" ? "%.0f" : "%.1f", v);
    return text;
  }
};
struct Mapping { bool enabled{}; int curve{}; };
struct Saved { bool profiled{}; Mapping mapping; };
struct Bridge {
  struct Detail { bool valid{},hdr10PlusCurve{},hdr10PlusFits{}; int transport{}; } data;
  const Detail& GetPresentedDetail() const { return data; }
  dvbridge_picture_info picture{};
  bool whole{true};
  mutable unsigned int reads{};
  const dvbridge_picture_info* DrawnPictureInfo() const { ++reads; return whole ? &picture : nullptr; }
};
struct CWinSystemGbmGLESContext {
  struct Output { bool tunnel{}; bool HeldHdr10Tunnel() const { return tunnel; } } m_outputHandover;
  bool m_tunnelWindow{};
  bool m_dvSignalling{},m_dvMenus{},m_conversionCopied{},m_upscaleRequested{},m_upscaleSmall{},failed{};
  bool m_dvLowLatencyMappingSet{},m_curveFromPlayer{};
  Bridge* m_dvConvertBridge{};
  Bridge* m_dvBridge{};
  struct Shown { bool valid{}; int upscaler{}; bool tooSmall{}; } m_dvShown;
  Mapping m_dvLowLatencyMapping;
  Saved m_dvLowLatencyWithout,m_dvConvertWithout;
  bool UpscalerUsable() const { return !failed; }
  void VideoProcessing(Info&, PictureProcessing&) const;
  std::string hdrType, layers;
  int profile{}, compat{}, videoWidth{}, videoHeight{};
  double videoFps{}, modeHz{};
  bool checking{}, plus{}, streamPlus{};
  struct { std::string signal; } input;
  std::shared_ptr<const Profiles::Decision> decision;
  std::string dv(std::string_view key) const {
    assert(key=="hades.dv.layers");
    return layers;
  }
  Info m_playerInfoPublished;
  unsigned m_detailsHomeEpoch{},detailsEpoch{1};
  std::string m_readerPicture;
  struct Home {
    Info fields;
    unsigned int writes{};
    void SetProperty(const std::string& key, const std::string& value) { fields[key]=value; ++writes; }
  } window;
  struct { void Observe(const std::string&, const std::string&, const std::string&, int) { std::abort(); } } m_infoFlash;
  static bool InfoFlashKey(const std::string&) { return false; }
  const Info& panel(bool open=true, bool summary=false) {
    Info info{
#include "processing_empty.inc"
    };
    auto* home = &window;
    const bool summaryKept=true;
    const int now=0;
    const struct { bool values, flash; } publishing{open, false};
#include "processing_call.inc"
    info["hades.video.hdr10plus"]=plus?"yes":"";
    [[maybe_unused]] const struct { bool hdr10Plus; } stream{streamPlus};
#include "picture_plus.inc"
    std::string readerPicture;
#include "picture_call.inc"
#include "picture_epoch.inc"
#include "processing_publish.inc"
#include "picture_publish.inc"
    return window.fields;
  }
  std::pair<std::string,std::string> labels() {
    const auto& v=panel();
    return {v.at("hades.video.scaling"), v.at("hades.video.tonemap")};
  }
  // Test the translated string IDs. Width and coverage are checked by skin_check.py.
  static std::string EstuaryWord(int id,const char*) { return std::to_string(id); }
};
#include "processing_method.inc"
static void sdr() {
  namespace P = KODI::SETTINGS::PROFILES;
  CWinSystemGbmGLESContext w;
  const auto check=[&](const char* white, const char* gamma, bool open=true) {
    const auto& values=w.panel(open);
    const auto label=[&](const char* key) {
      const auto it=values.find(key);
      return it==values.end() ? std::string{} : it->second;
    };
    assert(label("hades.video.sdrwhite")==white);
    assert(label("hades.video.sdrgamma")==gamma);
  };
  check("","");
  Bridge b;
  auto& p=b.picture;
  w.m_dvConvertBridge=&b;
  w.m_conversionCopied=true;
  p.hdr=true;
  p.mapped=true;
  p.sdr_white=100;
  p.sdr_gamma=2.4f;
  check("100","2.4");
  const unsigned writes=w.window.writes;
  check("100","2.4");
  assert(w.window.writes==writes);
  const unsigned reads=b.reads;
  check("","",false);
  w.panel(false,true);
  assert(b.reads==reads);
  assert(w.window.fields.at("hades.video.sdrwhite").empty());
  assert(w.window.fields.at("hades.video.sdrgamma").empty());
  check("100","2.4");

  // A profile can select a curve, but not the output display. A per-video knee
  // takes precedence. Plain HDR keeps its own curve with the same display.
  const std::string id="videoscreen.hadesdvsdrcurve";
  assert(P::IsProfileSetting(id));
  for (const auto* key : {"videoscreen.hadesdvsdrtarget","videoscreen.hadesdvsdrwhite","videoscreen.hadesdvsdrgamma"})
    assert(!P::IsProfileSetting(key));
  P::Profile profile;
  profile.name="Evening";
  profile.format=P::Format::DV;
  profile.sets={{id, DVBRIDGE_SDR_CURVE_SETTING_ST2094}};
  dvbridge_hdr10_mapping target{};
  target.peak=100;
  target.curve=DVBRIDGE_HDR10_CURVE_BT2390;
  const auto play=[&](P::Kind kind, int chosen, bool knee, const char* curve) {
    P::Facts f;
    f.kind=kind;
    const auto d=P::Decide(f,{profile},true,[](const std::string& s,int v){return P::IsProfileSetting(s) && v==4;},
                           [](const std::string&){return std::optional<int>(3);},chosen);
    const auto value=P::ValueFor(d,id);
    const bool dv=P::FormatMatches(P::Format::DV,kind);
    w.m_dvConvertWithout.profiled=value.has_value();
    w.m_dvConvertWithout.mapping.curve=dvbridge_sdr_curve_of_setting(3,&target,knee,dv);
    w.m_curveFromPlayer=knee;
    p.curve=dvbridge_sdr_curve_of_setting(value.value_or(3),&target,knee,dv);
    check("100","2.4");
    assert(w.window.fields.at("hades.video.tonemap")==curve);
  };
  play(P::Kind::DV7,-1,false,"64579  SMPTE ST 2094-10");
  play(P::Kind::DV7,P::NO_PROFILE,false,"64580  Spline, shadows kept");
  target.peak=203;
  play(P::Kind::DV7,P::NO_PROFILE,false,"64580  BT.2390 (libplacebo)");
  target.peak=100;
  play(P::Kind::DV7,0,true,"64578  BT.2390 (libplacebo)");
  for (auto kind : {P::Kind::HDR10,P::Kind::HLG,P::Kind::HDR10PLUS})
    play(kind,-1,false,"64580  BT.2390");
  p.hdr10plus=true;
  p.sdr_white=300;
  p.sdr_gamma=2.2f;
  check("300","2.2");
  assert(w.window.fields.at("hades.video.tonemap")=="64577");
  p.fits=true;
  p.sdr_white=1500;
  p.sdr_gamma=2.0f;
  check("1500","2.0");
  assert(w.window.fields.at("hades.video.tonemap")=="64576");
  p.sdr_gamma=0; check("","");
  p.sdr_white=0; p.sdr_gamma=2.6f; check("","");
  p.sdr_white=87; check("87","2.6");
  p.mapped=false; check("","");
  p.mapped=true; b.whole=false; check("","");
  b.whole=true; w.m_conversionCopied=false; check("","");
  w.m_conversionCopied=true; w.m_dvSignalling=true; check("","");
  w.m_dvSignalling=false; w.m_outputHandover.tunnel=true; check("","");
  w.m_outputHandover.tunnel=false; check("87","2.6");
  p={}; check("","");
}

static void pictureDetails() {
  namespace P=KODI::SETTINGS::PROFILES;
  CWinSystemGbmGLESContext w;
  auto details=[&](bool open=true, bool summary=false) {
    const auto& fields=w.panel(open, summary);
    const auto it=fields.find("hades.video.picture");
    return it==fields.end()?std::string{}:it->second;
  };
  assert(details().empty());
  assert(!w.m_playerInfoPublished.contains("hades.video.picture"));
  w.checking=true;
  w.hdrType="irrelevant:profile";
  w.input.signal="unused|field";
  w.layers="private";
  w.videoWidth=1920;
  w.videoFps=std::numeric_limits<double>::quiet_NaN();
  w.modeHz=std::numeric_limits<double>::infinity();
  assert(details()=="1|-:0:0:-:0:0:0|64566:0:64574:0|-:0:0|-");

  w.profile=7;
  w.compat=6;
  w.layers="FEL";
  w.hdrType="dolbyvision";
  w.videoWidth=3840;
  w.videoHeight=2160;
  w.videoFps=24000.0/1001;
  w.modeHz=48000.0/1001;
  w.input.signal="dv";
  Bridge b;
  w.m_dvBridge=&b;
  w.m_dvSignalling=true;
  w.m_dvShown.valid=true;
  assert(details()=="1|dv:7:0:FEL:3840:2160:23976|64566:0:64572:0|dv:0:47952|-");
  b.data.valid=true;
  P::Profile rule;
  rule.name="Private profile";
  rule.display={false,1,2,"Private display"};
  rule.peak={false,200,4000};
  rule.format=P::Format::DV7;
  rule.video={3840,2160,23976,P::Scan::PROGRESSIVE};
  P::Facts facts;
  facts.video=rule.video;
  facts.kind=P::Kind::DV7;
  facts.peak=1000;
  facts.display=rule.display;
  auto other=rule;
  other.format=P::Format::HDR10;
  const auto select=[&](int force, bool on=true) {
    w.decision=std::make_shared<const P::Decision>(P::Decide(facts,{other,rule},on,{},{},force));
  };
  select(-1);
  const char* automatic="1|dv:7:0:FEL:3840:2160:23976|64566:0:64573:0|dv:1:47952|auto:2:2:dv7:3840:2160:1:23976:200:4000:1";
  assert(details()==automatic);
  const auto writes=w.window.writes;
  assert(details()==automatic);
  assert(w.window.writes==writes);
  assert(!w.m_playerInfoPublished.contains("hades.video.picture"));
  assert(details(false,true)==automatic);
  assert(w.window.writes==writes);
  w.window.fields.clear();
  ++w.detailsEpoch;
  assert(details()==automatic);
  w.checking=false;
  const auto afterReset=w.window.writes;
  assert(details().empty());
  assert(w.window.writes==afterReset+1);
  assert(details().empty());
  assert(w.window.writes==afterReset+1);
  w.checking=true;
  assert(details()==automatic);
  assert(details(false).empty());
  assert(details()==automatic);
  select(0);
  w.layers="MELSKIP";
  b.data.transport=3;
  w.m_dvLowLatencyMappingSet=true;
  w.m_dvLowLatencyMapping={true,DVBRIDGE_HDR10_CURVE_SPLINE};
  w.m_upscaleRequested=true;
  w.m_dvShown.upscaler=3;
  w.videoWidth=1920;
  w.videoHeight=1080;
  const char* lowLatency="1|dv:7:0:MELSKIP:1920:1080:23976|64568:3:64580:1|dv:2:47952|manual:1:2";
  assert(details()==lowLatency);
  assert(details(false,true)==lowLatency);
  assert(details(false).empty());
  select(P::NO_PROFILE);
  w.layers="FELGAP";
  assert(details()=="1|dv:7:0:FELGAP:1920:1080:23976|64568:3:64580:1|dv:2:47952|manual:0:2");
  facts.peak=0;
  select(-1);
  assert(details().ends_with("|auto:0:2"));
  select(-1,false);
  w.layers="unrecognized";
  w.hdrType="hdr10";
  w.plus=true;
  w.input.signal="pq";
  w.m_dvSignalling=false;
  w.m_upscaleRequested=false;
  w.m_dvConvertBridge=&b;
  w.m_conversionCopied=true;
  b.picture.mapped=true;
  b.picture.hdr10plus=true;
  assert(details()=="1|hdr10plus:0:0:-:1920:1080:23976|64566:0:64577:0|pq:0:47952|-");
  // (a display that is not sent HDR10+: the player's stream alone says it)
  w.plus=false;
  w.streamPlus=true;
  assert(details()=="1|hdr10plus:0:0:-:1920:1080:23976|64566:0:64577:0|pq:0:47952|-");
  w.streamPlus=false;
  assert(details()=="1|hdr10:0:0:-:1920:1080:23976|64566:0:64577:0|pq:0:47952|-");
  w.plus=true;
  w.hdrType="dolbyvision";
  w.profile=8;
  w.compat=1;
  w.layers="BL";
  w.input.signal="hdr10plus";
  assert(details()=="1|dv:8:1:BL:1920:1080:23976|64566:0:64577:0|hdr10plus:0:47952|-");
  // (a 3D film that plays one view: the number that tells 20.4 from 20.0)
  w.profile=20;
  w.compat=4;
  assert(details()=="1|dv:20:4:BL:1920:1080:23976|64566:0:64577:0|hdr10plus:0:47952|-");
  w.compat=0;
  assert(details()=="1|dv:20:0:BL:1920:1080:23976|64566:0:64577:0|hdr10plus:0:47952|-");
  w.checking=false;
  assert(details().empty());
}

static void level_table()
{
  using namespace KODI::UTILS::PLAYERINFO;
  const unsigned l1 = 1u << 1, l2 = 1u << 2, l8 = 1u << 8, l10 = 1u << 10;
  const auto row = [](LevelPath path, bool nativeTrims, unsigned levels) {
    const auto table = LevelTable(MetadataLevels(), {1, 2, 5, 8}, true, path, nativeTrims, levels);
    std::vector<int> used;
    for (size_t i = 0; i < MetadataLevels().size(); ++i)
      if (table.at(2).at(5 * i) == '+')
        used.push_back(MetadataLevels().at(i));
    return used;
  };
  assert(row(LevelPath::LOW_LATENCY, true, l1 | l8) == std::vector<int>({1, 5, 8}));
  assert(row(LevelPath::LOW_LATENCY, false, l2) == std::vector<int>({2, 5}));
  assert(row(LevelPath::LOW_LATENCY_HLG, true, 0) == std::vector<int>({5}));
  assert(row(LevelPath::MAPPED_SDR, false, l8 | l10) == std::vector<int>({8, 10}));
  assert(row(LevelPath::MAPPED_HDR10, true, 0) == std::vector<int>({6}));
  assert(row(LevelPath::AS_MASTERED, true, l2) == std::vector<int>({6}));
  assert(row(LevelPath::NONE, true, ~0u).empty());
  assert(row(LevelPath::NATIVE, true, l8 | l10) == std::vector<int>({1, 2, 5}));
  assert(row(LevelPath::NATIVE, false, l2) == std::vector<int>({1, 5}));
  const auto table = LevelTable({2, 8, 8, 254}, {}, false, LevelPath::LOW_LATENCY, true, l1 | l8);
  assert(table[1][5] == '+' && table[2][5] == '-' && table[2][30] == '+');
  assert(table[2][0] == '-' && table[3].find('+') == std::string::npos);
}

int main() {
  level_table();
  CWinSystemGbmGLESContext w;
  auto verify = [&](int s,int t,const char* name="") {
    const auto v=w.labels();
    if(!v.first.starts_with(std::to_string(s)) || !v.second.starts_with(std::to_string(t)) ||
       !v.second.ends_with(name)) {
      std::fprintf(stderr, "expected %d / %d %s, got %s / %s\n",s,t,name,v.first.c_str(),v.second.c_str());
      std::abort();
    }
  };
  verify(64566,64574);
  Bridge b;
  auto& p=b.picture;
  w.m_dvConvertBridge=&b;
  w.m_upscaleRequested=true;
  w.m_upscaleSmall=true;
  verify(64569,64574);
  w.m_upscaleSmall=false;
  w.m_conversionCopied=true;
  p.upscaler=DVBRIDGE_UPSCALE_FSRCNNX16;
  p.view={0,0,1920,1080,0,0,1920,1080};
  verify(64569,64574);
  p.view.dst_width=2496; p.view.dst_height=1404;
  verify(64569,64574);
  p.view.dst_width=3840;
  verify(64569,64574);
  p.view.dst_height=2160;
  verify(64568,64574);
  assert(w.labels().first.ends_with("FSRCNNX x2 (16-0-4-1)"));
  for(int i=1;i<=7;++i) {
    p.upscaler=i;
    assert(w.labels().first.ends_with(dvbridge_upscale_name(i)));
    p.view.dst_height=1080;
    verify(64569,64574);
    p.view.dst_height=2160;
  }
  puts("ok: 1080p to 1080p, 1.30x, one axis only, 2160p, all seven names and geometry checks");
  p.hdr=true; verify(64568,64575);
  p.mapped=true;
  for(const char* name : {"libplacebo spline","BT.2390","BT.2390 (libplacebo)","SMPTE ST 2094-10",
                          "Spline, shadows kept"}) {
    verify(64568,64580,name);
    ++p.curve;
  }
  verify(64568,64572);
  p.curve=2;
  w.m_dvConvertWithout.profiled=true;
  verify(64568,64579,"BT.2390 (libplacebo)");
  w.m_curveFromPlayer=true;
  verify(64568,64578,"BT.2390 (libplacebo)");
  p.hdr10plus=true; verify(64568,64577);
  p.fits=true; verify(64568,64576);
  puts("ok: HDR passthrough, all five curves, unknown, profile, video override, HDR10+ applied and fitting");
  w.failed=true; verify(64567,64576);
  w.failed=false; b.whole=false; verify(64571,64574);
  b.whole=true; w.m_conversionCopied=false;
  verify(64571,64574);
  w.m_conversionCopied=true;
  w.m_dvSignalling=true; w.m_dvBridge=&b; w.m_dvShown.valid=true;
  verify(64571,64572);
  b.data.valid=true; verify(64571,64573);
  w.m_dvShown.tooSmall=true; verify(64569,64573);
  w.m_dvShown.tooSmall=false; w.m_dvShown.upscaler=3;
  verify(64568,64573);
  b.data.transport=3; verify(64568,64574);
  w.m_dvLowLatencyMappingSet=true; w.m_dvLowLatencyMapping={true,3};
  verify(64568,64580,"SMPTE ST 2094-10");
  w.m_dvLowLatencyWithout.profiled=true; verify(64568,64579,"SMPTE ST 2094-10");
  b.data.hdr10PlusCurve=true; verify(64568,64577);
  b.data.hdr10PlusFits=true; verify(64568,64576);
  w.m_outputHandover.tunnel=true; verify(64570,64575);
  // (3.1.1: what is drawn into the window over the tunnel is the picture of the window's bridge, adapted as it says)
  w.m_tunnelWindow=true; verify(64568,64576);
  puts("ok: guard, discarded conversion, Kodi fallback, TV-led, LLDV, scene override, HDR tunnel");
  w={}; verify(64566,64574);
  sdr();
  pictureDetails();
  puts("ok: reader picture, curve and scaler, private names, unknown fields, rules, summary and close");
  puts("ok: no stale information for the next video, SDR target, profile, format and panel changes");
}
