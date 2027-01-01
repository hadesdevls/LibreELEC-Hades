/*
 *  Copyright (C) 2026 Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A DTS track to a display that does not declare DTS: what the user is told, once for each display, and
 *  what the log says of why it is decoded (the code of VideoPlayerAudio.cpp, cut out by dtsnotice_gen.py).
 */

#include "cores/VideoPlayer/DtsNotice.h"

#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
static void Check(const std::string& what, bool ok)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
  }
}

enum AVCodecID
{
  AV_CODEC_ID_AC3,
  AV_CODEC_ID_EAC3,
  AV_CODEC_ID_TRUEHD,
  AV_CODEC_ID_DTS,
};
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
    STREAM_TYPE_DTSHD_CORE,
    STREAM_TYPE_DTSHD_MA,
  };
};
struct CSettings
{
#include "dtsnotice_settings.h"
  std::map<std::string, bool> bools;
  std::map<std::string, std::string> strings;
  int saved = 0;
  bool GetBool(const std::string& id) const { return bools.at(id); }
  std::string GetString(const std::string& id) const { return strings.count(id) ? strings.at(id) : ""; }
  void SetString(const std::string& id, const std::string& v) { strings[id] = v; }
  void Save() { ++saved; }
};
struct IAE
{
  bool core = false, hd = false;
  std::string name;
  bool DisplayRefuses(CAEStreamInfo::DataType type, std::string* display) const
  {
    *display = name;
    return type == CAEStreamInfo::STREAM_TYPE_DTSHD_CORE ? core : hd;
  }
};
#include "dtsnotice_texts.h"
struct Services
{
  std::shared_ptr<CSettings> settings = std::make_shared<CSettings>();
  IAE ae;
  std::shared_ptr<CSettings> GetSettings() { return settings; }
  Services& GetLocalizeStrings() { return *this; }
  std::string Get(int id) const { return TEXTS[id]; }
} g;
struct CServiceBroker
{
  static Services* GetSettingsComponent() { return &g; }
  static Services& GetResourcesComponent() { return g; }
  static IAE* GetActiveAE() { return &g.ae; }
};
struct CGUIDialogKaiToast
{
  static constexpr int Info = 0;
  static inline std::vector<std::string> shown;
  static void QueueNotification(int, const std::string& title, const std::string& text, unsigned int, bool)
  {
    shown.push_back(title + "|" + text);
  }
};
struct StringUtils
{
  static std::string Format(std::string f, const std::string& a) { return f.replace(f.find("{}"), 2, a); }
};

#include "dtsnotice_cut.h"

static void Reset()
{
  g.settings->strings.clear();
  g.settings->bools = {{"audiooutput.passthrough", true}, {"audiooutput.ac3passthrough", true},
                       {"audiooutput.eac3passthrough", true}, {"audiooutput.truehdpassthrough", true},
                       {"audiooutput.dtspassthrough", true}, {"audiooutput.dtshdpassthrough", true}};
  g.ae = {};
  g.ae.name = "GSM LG TV (product 0xC0A0)";
  CGUIDialogKaiToast::shown.clear();
}
static std::string Told(int profile, bool allowed, bool passes)
{
  CGUIDialogKaiToast::shown.clear();
  TellDtsRefused(profile, allowed, passes);
  Check("one notice at most", CGUIDialogKaiToast::shown.size() <= 1);
  return CGUIDialogKaiToast::shown.empty() ? "" : CGUIDialogKaiToast::shown[0];
}

int main()
{
  const std::string decoded = TEXTS[67549] + "|" + TEXTS[67550], core = TEXTS[67551] + "|" + TEXTS[67552];
  for (const int id : {67549, 67550, 67551, 67552})
    Check("there is a text " + std::to_string(id), !TEXTS[id].empty());
  // the notices name the setting as it is named
  for (const int id : {67550, 67552})
    Check("the notice names the setting " + std::to_string(id),
          TEXTS[id].find('"' + TEXTS[67547] + '"') != std::string::npos);

  // a TV of Dolby alone, first a DTS track and then one of each DTS-HD
  Reset();
  g.ae.core = g.ae.hd = true;
  Check("a DTS track that is decoded is told", Told(AV_PROFILE_DTS, true, false) == decoded);
  Check("... and kept", g.settings->saved == 1 && !g.settings->strings["audiooutput.hadesdtstold"].empty());
  Check("... once", Told(AV_PROFILE_DTS, true, false).empty() && g.settings->saved == 1);
  Check("... for DTS-HD too", Told(AV_PROFILE_DTS_HD_MA, true, false).empty());
  g.ae.name = "TCL Q85H (product 0x0001)";
  Check("another display is another notice", Told(AV_PROFILE_DTS_HD_MA, true, false) == decoded);

  // a receiver of plain DTS
  for (const int hd : {AV_PROFILE_DTS_HD_HRA, AV_PROFILE_DTS_HD_MA, AV_PROFILE_DTS_HD_MA_X, AV_PROFILE_DTS_HD_MA_X_IMAX})
  {
    Reset();
    g.ae.hd = true;
    Check("DTS to a receiver of DTS says nothing", Told(AV_PROFILE_DTS, true, true).empty());
    Check("DTS-HD that goes out as its core is told", Told(hd, true, true) == core);
    Check("... once", Told(hd, true, true).empty());
    Check("DTS-HD that is decoded loses nothing", Told(hd, true, false).empty());
    g.settings->strings.clear();
    g.settings->bools["audiooutput.dtshdpassthrough"] = false;
    Check("... nor is it told where the user has it off", Told(hd, true, true).empty());
  }

  // a display that takes it, or says nothing
  Reset();
  for (const bool passes : {false, true})
    for (const int p : {AV_PROFILE_DTS, AV_PROFILE_DTS_HD_MA})
      Check("nothing to tell of a display that takes it", Told(p, true, passes).empty());

  // what else keeps it from passing through is not the display
  Reset();
  g.ae.core = g.ae.hd = true;
  Check("not of a track that the player decodes for something else", Told(AV_PROFILE_DTS, false, false).empty());
  for (const char* id : {"audiooutput.passthrough", "audiooutput.dtspassthrough"})
  {
    g.settings->bools[id] = false;
    Check(std::string("not with the setting off: ") + id, Told(AV_PROFILE_DTS, true, false).empty());
    g.settings->bools[id] = true;
  }
  Check("... and it is still to be told then", Told(AV_PROFILE_DTS, true, false) == decoded);

  // the log: the first of the reasons, in the words of the settings
  Reset();
  g.ae.core = g.ae.hd = true;
  std::string why = PassthroughRefusal(AV_CODEC_ID_DTS, AV_PROFILE_DTS_HD_MA);
  Check("the log names the display", why.find("(GSM LG TV (product 0xC0A0)) declares") != std::string::npos);
  Check("... and the setting", why.find('"' + TEXTS[67547] + '"') != std::string::npos);
  g.ae.name.clear();
  Check("... or says that it has no name",
        PassthroughRefusal(AV_CODEC_ID_DTS, AV_PROFILE_DTS).find("(not named)") != std::string::npos);
  why = PassthroughRefusal(AV_CODEC_ID_TRUEHD, 0);
  Check("... of DTS alone", why.find("the output does not take it") == 0);
  g.settings->bools["audiooutput.dtspassthrough"] = false;
  why = PassthroughRefusal(AV_CODEC_ID_DTS, AV_PROFILE_DTS);
  Check("a setting that is off comes first", why.find("\"DTS capable receiver\" is off") == 0);
  g.ae = {};
  g.settings->bools["audiooutput.dtspassthrough"] = true;
  why = PassthroughRefusal(AV_CODEC_ID_DTS, AV_PROFILE_DTS);
  Check("... and the display only where it says so", why.find("the output does not take it") == 0);

  std::printf("DTS NOTICE %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
