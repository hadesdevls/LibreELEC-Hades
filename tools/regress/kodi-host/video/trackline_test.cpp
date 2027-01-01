/*
 *  Copyright (C) 2026 Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The line of the log with all that decides how a sound track goes out (cores/AudioEngine/Utils/SoundTrackLine.h, and
 *  the code of VideoPlayerAudio.cpp that fills it, cut out by trackline_gen.py): for each format, each setting and what
 *  a display declares.
 */

#include "cores/AudioEngine/Utils/SoundTrackLine.h"

#include <cstdio>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

static int failures = 0, checks = 0;
static void Is(const std::string& what, const std::string& got, const std::string& want)
{
  ++checks;
  if (got == want)
    return;
  std::printf("FAIL: %s\n  got  %s\n  want %s\n", what.c_str(), got.c_str(), want.c_str());
  ++failures;
}
static void Ends(const std::string& what, const std::string& got, const std::string& end)
{
  Is(what, got.size() > end.size() ? got.substr(got.size() - end.size()) : got, end);
}

enum AVCodecID
{
  AV_CODEC_ID_AC3 = 1,
  AV_CODEC_ID_EAC3,
  AV_CODEC_ID_TRUEHD,
  AV_CODEC_ID_DTS,
  AV_CODEC_ID_FLAC,
};
static const char* avcodec_get_name(AVCodecID)
{
  return "flac";
}
enum
{
  AV_PROFILE_DTS = 20,
  AV_PROFILE_DTS_HD_HRA = 50,
  AV_PROFILE_DTS_HD_MA = 60,
  AV_PROFILE_DTS_HD_MA_X = 61,
  AV_PROFILE_DTS_HD_MA_X_IMAX = 62,
};
struct CAEStreamInfo
{
  enum DataType
  {
    STREAM_TYPE_NULL,
    STREAM_TYPE_AC3,
  };
};
struct CDVDStreamInfo
{
  AVCodecID codec;
  int profile, channels, samplerate;
};
struct CSettings
{
#include "trackline_settings.h"
  std::map<std::string, bool> bools;
  bool GetBool(const std::string& id) const { return bools.at(id); }
};
struct IAE
{
  std::string name;
  std::vector<uint8_t> eld;
  std::pair<std::string, std::vector<uint8_t>> PassthroughDisplay() const { return {name, eld}; }
};
struct Services
{
  std::shared_ptr<CSettings> settings = std::make_shared<CSettings>();
  IAE ae;
  std::shared_ptr<CSettings> GetSettings() { return settings; }
} g;
struct CServiceBroker
{
  static Services* GetSettingsComponent() { return &g; }
  static IAE* GetActiveAE() { return &g.ae; }
};
static std::string g_line;
constexpr int LOGINFO = 1;
struct CLog
{
  static void Log(int, const char*, const std::string& line) { g_line = line; }
};
namespace fmt = std;
static std::string PassthroughRefusal(AVCodecID, int)
{
  return "the first reason of the settings and the output";
}

#include "trackline_cut.h"

//! An ELD of a display with these descriptors, as ALSA gives it: padded to 128 bytes
static std::vector<uint8_t> Eld(const std::vector<std::array<uint8_t, 3>>& sads)
{
  std::vector<uint8_t> eld(20 + 2, 0);
  eld[0] = 2 << 3;
  eld[4] = (3 << 5) | 2;
  eld[5] = static_cast<uint8_t>(sads.size() << 4);
  eld[20] = 'T';
  eld[21] = 'V';
  for (const auto& sad : sads)
    eld.insert(eld.end(), sad.begin(), sad.end());
  eld[2] = static_cast<uint8_t>((eld.size() - 4 + 3) / 4);
  eld.resize(128, 0);
  return eld;
}
static std::string Line(AVCodecID codec, int profile, int channels, bool passes, const std::string& why = "")
{
  g_line.clear();
  LogSoundTrack({codec, profile, channels, 48000}, passes, why);
  return g_line;
}

int main()
{
  using S = CSettings;
  auto& b = g.settings->bools;
  b = {{S::SETTING_AUDIOOUTPUT_PASSTHROUGH, true},     {S::SETTING_AUDIOOUTPUT_AC3PASSTHROUGH, true},
       {S::SETTING_AUDIOOUTPUT_EAC3PASSTHROUGH, false}, {S::SETTING_AUDIOOUTPUT_TRUEHDPASSTHROUGH, true},
       {S::SETTING_AUDIOOUTPUT_DTSPASSTHROUGH, true},  {S::SETTING_AUDIOOUTPUT_DTSHDPASSTHROUGH, true},
       {S::SETTING_AUDIOOUTPUT_DTSHDCOREFALLBACK, false}, {S::SETTING_AUDIOOUTPUT_HADESDTSANYWAY, false},
       {S::SETTING_VIDEOPLAYER_USEDISPLAYASCLOCK, false}};
  // PCM 2 ch, Dolby Digital 6, Dolby Digital Plus 8 with Atmos, TrueHD 8 with Atmos: a TV of today
  const auto dolby = Eld({{0x09, 0x07, 0x07}, {0x15, 0x07, 0x50}, {0x57, 0x07, 0x01}, {0x67, 0x7e, 0x01}});
  const std::string says = "PCM 2 ch, Dolby Digital 6 ch, Dolby Digital Plus 8 ch with Atmos, TrueHD 8 ch with Atmos";
  g.ae = {"LG TV SSCR2", dolby};

  Is("a track that the display declares", Line(AV_CODEC_ID_TRUEHD, 0, 8, true),
     "Sound track: TrueHD, 8 ch, 48000 Hz; sent as it is; settings: \"Allow passthrough\" on, \"TrueHD\" on, \"Sync "
     "playback to display\" off; LG TV SSCR2 declares " + says + ". The display declares it");
  Is("one that is decoded, with its reason", Line(AV_CODEC_ID_EAC3, 0, 6, false, "it is off"),
     "Sound track: E-AC-3, 6 ch, 48000 Hz; decoded to PCM; settings: \"Allow passthrough\" on, \"Dolby Digital Plus\" "
     "off, \"Sync playback to display\" off; LG TV SSCR2 declares " + says + ". Decoded because it is off");
  b[S::SETTING_AUDIOOUTPUT_HADESDTSANYWAY] = true;
  Is("DTS-HD that is sent to a display of Dolby alone", Line(AV_CODEC_ID_DTS, AV_PROFILE_DTS_HD_MA_X, 8, true),
     "Sound track: DTS-HD MA, 8 ch, 48000 Hz; sent as it is; settings: \"Allow passthrough\" on, \"DTS\" on, \"DTS-HD\" "
     "on, \"DTS-HD as its core\" off, \"DTS even if not declared\" on, \"Sync playback to display\" "
     "off; LG TV SSCR2 declares " + says + ". The display does not declare DTS-HD: if there is no sound, turn it off in "
     "Settings > System > Audio");
  Is("a format that is never sent as it is", Line(AV_CODEC_ID_FLAC, 0, 2, false),
     "Sound track: flac, 2 ch, 48000 Hz; decoded to PCM; LG TV SSCR2 declares " + says + ". This format is always decoded");
  Ends("DTS core of DTS alone", Line(AV_CODEC_ID_DTS, AV_PROFILE_DTS, 6, true),
       "The display does not declare DTS: if there is no sound, turn it off in Settings > System > Audio");

  // what the display declares of DTS
  const std::array<uint8_t, 3> pcm{0x0f, 0x7f, 0x07}, dts{0x3e, 0x1e, 0xc0}, dtshd{0x5f, 0x7e, 0x01};
  g.ae = {"", Eld({pcm, dts})};
  Ends("DTS to one that declares it", Line(AV_CODEC_ID_DTS, AV_PROFILE_DTS, 6, true),
       "; the display declares PCM 8 ch, DTS 7 ch. The display declares it");
  Ends("DTS-HD to one of DTS", Line(AV_CODEC_ID_DTS, AV_PROFILE_DTS_HD_HRA, 8, true),
       "The display does not declare DTS-HD: if there is no sound, turn it off in Settings > System > Audio");
  b[S::SETTING_AUDIOOUTPUT_DTSHDPASSTHROUGH] = false;
  Ends("... whose core alone is sent", Line(AV_CODEC_ID_DTS, AV_PROFILE_DTS_HD_MA, 8, true), "DTS 7 ch. The display declares it");
  g.ae.eld = Eld({pcm, dtshd});
  Ends("DTS to one that names DTS-HD alone", Line(AV_CODEC_ID_DTS, AV_PROFILE_DTS, 6, true),
       "declares PCM 8 ch, DTS-HD 8 ch. The display declares it");
  // Atmos is not a word of the others' third byte
  g.ae.eld = Eld({{0x15, 0x07, 0x51}, {0x57, 0x07, 0x00}});
  Ends("Atmos only where it is declared", Line(AV_CODEC_ID_AC3, 0, 6, true),
       "declares Dolby Digital 6 ch, Dolby Digital Plus 8 ch. The display declares it");
  // nothing known of the display
  for (const auto& eld : {std::vector<uint8_t>{}, std::vector<uint8_t>(128, 0), std::vector<uint8_t>(dolby.begin(), dolby.begin() + 25)})
  {
    g.ae = {"", eld};
    Is("no audio data", Line(AV_CODEC_ID_AC3, 0, 6, true),
       "Sound track: AC-3, 6 ch, 48000 Hz; sent as it is; settings: \"Allow passthrough\" on, \"Dolby Digital\" on, \"Sync "
       "playback to display\" off. What the display takes is not known");
  }

  // why: the first thing that keeps it
  using T = CAEStreamInfo;
  Is("the settings or the output", Why(T::STREAM_TYPE_NULL, true, true, false), PassthroughRefusal(AV_CODEC_ID_AC3, 0));
  Is("a commentary", Why(T::STREAM_TYPE_AC3, true, true, false), "the commentary of the disc is added to it");
  Is("the clock of the display", Why(T::STREAM_TYPE_AC3, false, true, false), "\"Sync playback to display\" is on");
  Is("a live stream", Why(T::STREAM_TYPE_AC3, false, false, false), "the sound of live streams is decoded, by its setting");
  Is("the decoder", Why(T::STREAM_TYPE_AC3, false, false, true), "the passthrough decoder could not open it");

  std::printf("TRACK LINE %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
