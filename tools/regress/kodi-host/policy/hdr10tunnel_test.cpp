/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades (2.0): host test of when HDR goes over the tunnel as YCbCr 4:2:2 at 12 bits
 * (xbmc/windowing/gbm/HDR10Tunnel.h, Decide()), with "in every mode" (Input::everyMode, the setting
 * videoscreen.hadeshdr10tunnelall) in both directions:
 *  - off: the rule is the one before it (copied below as 2.0-int3pre has it), in every combination
 *    of its fifteen booleans, sizes, rates and links, and (3.0.1) where that one said "mode", the tunnel
 *    too in any known mode that would send HDR as RGB at 8 bits, unless the user chose 8 bits, or as
 *    YCbCr 4:2:0;
 *  - on: the tunnel also where the ordinary output is RGB at 10 bits or more, in any known mode,
 *    against the rule written the other way round (a list of what has to hold, in order);
 *  - "on" never takes the tunnel away where "off" uses it;
 *  - named cases, and the fail-closed ones: no mode, the driver's own 4:2:2, a link not known, the
 *    setting of the tunnel off, native Dolby Vision, the check of the output;
 *  - the callers in the tree (KODI_TREE): the setting (its parent, level, default and
 *    dependencies, right after the setting of the tunnel), what the window feeds the rule with, the
 *    reset list, the log, and the strings in English and Spanish.
 * Built with -I of the Kodi tree's xbmc folder; each check prints FAIL on its own line; the last
 * line says PASSED or FAILED.
 */
#include "windowing/gbm/HDR10Tunnel.h"
#include "windowing/gbm/HDR10TunnelGuard.h"

#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>

namespace T = KODI::WINDOWING::GBM::HDR10_TUNNEL;
using W = T::Why;
using L = T::Link;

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

// The rule before "in every mode", as Kodi 2.0-int3pre (7cf08c6f1f17) has it
static W DecideBefore(const T::Input& in)
{
  if (!in.setting)
    return W::SETTING;
  if (in.disabled)
    return W::DISABLED;
  if (in.tooSlow)
    return W::SLOW;
  if (in.formatChosen)
    return W::CHOICE;
  if (!in.kernelBackend || !in.hasProperty)
    return W::DRIVER;
  if (in.checkNotExact)
    return W::CHECK;
  if (!in.hdmiTmds)
    return W::LINK;
  if (!in.displayYcbcr422 || !in.displayHdr)
    return W::DISPLAY;
  if (!in.hdrPicture)
    return W::PICTURE;
  if (!in.pictureTaken)
    return W::FORMAT;
  if (in.nativeDolbyVision)
    return W::DOLBY_VISION;
  if (!(in.width == 3840 && in.height == 2160 && in.refresh >= 49.5 && in.refresh < 60.5))
    return W::MODE;
  if (in.ordinary != L::RGB8 && in.ordinary != L::YCBCR420)
    return W::ORDINARY;
  return W::USE;
}

// (3.0.1) The rule now without "in every mode": the one before, and what it left out
static W DecideOff(const T::Input& in)
{
  const W before = DecideBefore(in);
  if (before != W::MODE || in.width <= 0 || in.height <= 0 || in.refresh <= 0.0)
    return before;
  switch (in.ordinary)
  {
    case L::RGB8:
      return in.eightBitsChosen ? W::CHOICE : W::USE;
    case L::YCBCR420:
      return W::USE;
    default:
      return W::ORDINARY;
  }
}

// With "in every mode", the other way round: what has to hold, in order, each with the reason given
// when it is the first that does not
static W DecideEveryMode(const T::Input& in)
{
  struct Need
  {
    bool holds;
    W why;
  };
  const bool knownMode = in.width > 0 && in.height > 0 && in.refresh > 0.0;
  const bool replaced =
      in.ordinary == L::RGB8 || in.ordinary == L::YCBCR420 || in.ordinary == L::RGB_DEEP;
  const Need needs[] = {{in.setting, W::SETTING},
                        {!in.disabled, W::DISABLED},
                        {!in.tooSlow, W::SLOW},
                        {!in.formatChosen, W::CHOICE},
                        {in.kernelBackend && in.hasProperty, W::DRIVER},
                        {!in.checkNotExact, W::CHECK},
                        {in.hdmiTmds, W::LINK},
                        {in.displayYcbcr422 && in.displayHdr, W::DISPLAY},
                        {in.hdrPicture, W::PICTURE},
                        {in.pictureTaken, W::FORMAT},
                        {!in.nativeDolbyVision, W::DOLBY_VISION},
                        {knownMode, W::MODE},
                        {replaced, W::ORDINARY}};
  for (const Need& need : needs)
    if (!need.holds)
      return need.why;
  return W::USE;
}

static std::string Describe(const T::Input& in)
{
  char text[256];
  std::snprintf(text, sizeof(text),
                "every=%d set=%d dis=%d slow=%d chosen=%d eight=%d kb=%d prop=%d notexact=%d hdmi=%d 422=%d "
                "hdr=%d pic=%d taken=%d dv=%d %dx%d@%.3f link=%d",
                in.everyMode, in.setting, in.disabled, in.tooSlow, in.formatChosen, in.eightBitsChosen,
                in.kernelBackend, in.hasProperty, in.checkNotExact, in.hdmiTmds,
                in.displayYcbcr422, in.displayHdr, in.hdrPicture, in.pictureTaken,
                in.nativeDolbyVision, in.width, in.height, in.refresh,
                static_cast<int>(in.ordinary));
  return text;
}

static void Exhaustive()
{
  struct Size
  {
    int w, h;
  };
  const Size sizes[] = {{3840, 2160}, {4096, 2160}, {1920, 1080}, {1280, 720},
                        {0, 0},       {3840, 0},    {0, 2160}};
  const double rates[] = {0.0,  23.976, 24.0,  25.0,  29.97, 30.0, 49.49,
                          49.5, 50.0,   59.94, 60.0,  60.49, 60.5, 120.0};
  const L links[] = {L::UNKNOWN, L::RGB8, L::RGB_DEEP, L::YCBCR420, L::YCBCR422};
  long combos = 0, wrongOff = 0, wrongOn = 0, takenAway = 0, added = 0;
  std::string firstOff, firstOn, firstTaken;
  for (unsigned bits = 0; bits < (1u << 15); ++bits)
  {
    T::Input in;
    in.everyMode = bits & (1u << 0);
    in.setting = bits & (1u << 1);
    in.disabled = bits & (1u << 2);
    in.tooSlow = bits & (1u << 3);
    in.formatChosen = bits & (1u << 4);
    in.kernelBackend = bits & (1u << 5);
    in.hasProperty = bits & (1u << 6);
    in.checkNotExact = bits & (1u << 7);
    in.hdmiTmds = bits & (1u << 8);
    in.displayYcbcr422 = bits & (1u << 9);
    in.displayHdr = bits & (1u << 10);
    in.hdrPicture = bits & (1u << 11);
    in.pictureTaken = bits & (1u << 12);
    in.nativeDolbyVision = bits & (1u << 13);
    in.eightBitsChosen = bits & (1u << 14);
    for (const Size& size : sizes)
      for (const double rate : rates)
        for (const L link : links)
        {
          in.width = size.w;
          in.height = size.h;
          in.refresh = rate;
          in.ordinary = link;
          ++combos;
          const W got = T::Decide(in);
          if (!in.everyMode)
          {
            if (got != DecideOff(in) && wrongOff++ == 0)
              firstOff = Describe(in);
          }
          else
          {
            if (got != DecideEveryMode(in) && wrongOn++ == 0)
              firstOn = Describe(in);
            T::Input off = in;
            off.everyMode = false;
            const bool usedOff = T::Decide(off) == W::USE;
            if (usedOff && got != W::USE && takenAway++ == 0)
              firstTaken = Describe(in);
            if (!usedOff && got == W::USE)
              ++added;
          }
        }
  }
  Check(wrongOff == 0, "off: the rule before and what it left out, in every combination (" + std::to_string(wrongOff) +
                           " of " + std::to_string(combos / 2) + " differ; first: " + firstOff +
                           ")");
  Check(wrongOn == 0, "on: the rule written the other way round, in every combination (" +
                          std::to_string(wrongOn) + " of " + std::to_string(combos / 2) +
                          " differ; first: " + firstOn + ")");
  Check(takenAway == 0, "on never takes the tunnel away where off uses it (" +
                            std::to_string(takenAway) + "; first: " + firstTaken + ")");
  Check(added > 0, "on uses the tunnel where off does not (" + std::to_string(added) + ")");
  std::printf("exhaustive: %ld combinations, on adds the tunnel in %ld\n", combos, added);
}

// The display of the user's board output (LG C5 by HDMI from amdgpu or i915 with the property): an
// HDR10 video that the bridge draws as it is
static constexpr T::Input Board(int width, int height, double refresh, L ordinary, bool everyMode)
{
  T::Input in;
  in.setting = true;
  in.everyMode = everyMode;
  in.kernelBackend = true;
  in.hasProperty = true;
  in.hdmiTmds = true;
  in.displayYcbcr422 = true;
  in.displayHdr = true;
  in.hdrPicture = true;
  in.pictureTaken = true;
  in.width = width;
  in.height = height;
  in.refresh = refresh;
  in.ordinary = ordinary;
  return in;
}

static void Named()
{
  Check(!T::Input{}.everyMode, "a new Input is not in every mode");
  // off: as before
  Check(T::Decide(Board(3840, 2160, 23.976, L::RGB_DEEP, false)) == W::ORDINARY,
        "off: 2160p23.976 with RGB at 10 bits goes out as before (ordinary)");
  // (3.0.1) Intel HD and UHD 6xx: a port of 300 MHz does not carry RGB at 10 bits at 2160p24
  Check(T::Decide(Board(3840, 2160, 23.976, L::RGB8, false)) == W::USE,
        "off: 2160p23.976 with RGB at 8 bits goes over the tunnel");
  Check(T::Decide(Board(1920, 1080, 120.0, L::RGB8, false)) == W::USE,
        "off: 1080p120 with RGB at 8 bits goes over the tunnel");
  Check(T::Decide(Board(3840, 2160, 24.0, L::YCBCR422, false)) == W::ORDINARY,
        "off: 2160p24 with the driver's own 4:2:2 is not replaced");
  Check(T::Decide(Board(0, 0, 0.0, L::RGB8, false)) == W::MODE, "off: no mode, no tunnel");
  {
    T::Input in = Board(3840, 2160, 23.976, L::RGB8, false);
    in.eightBitsChosen = true;
    Check(T::Decide(in) == W::CHOICE, "off: 2160p23.976 at the 8 bits that the user chose is theirs");
    in.refresh = 59.94;
    Check(T::Decide(in) == W::USE, "off: ... and 2160p59.94 goes over the tunnel as before");
  }
  Check(T::Decide(Board(3840, 2160, 59.94, L::YCBCR420, false)) == W::USE,
        "off: 2160p59.94 with 4:2:0 goes over the tunnel");
  Check(T::Decide(Board(3840, 2160, 60.0, L::RGB_DEEP, false)) == W::ORDINARY,
        "off: 2160p60 with RGB at 10 bits is not replaced (ordinary)");
  // on: the tunnel in every mode
  Check(T::Decide(Board(3840, 2160, 23.976, L::RGB_DEEP, true)) == W::USE,
        "on: 2160p23.976 with RGB at 10 bits goes over the tunnel");
  Check(T::Decide(Board(3840, 2160, 24.0, L::RGB_DEEP, true)) == W::USE,
        "on: 2160p24 with RGB at 10 bits goes over the tunnel");
  Check(T::Decide(Board(1920, 1080, 60.0, L::RGB_DEEP, true)) == W::USE,
        "on: 1080p60 with RGB at 10 bits goes over the tunnel");
  Check(T::Decide(Board(4096, 2160, 24.0, L::RGB8, true)) == W::USE,
        "on: 4096x2160 at 24 with RGB at 8 bits goes over the tunnel");
  Check(T::Decide(Board(3840, 2160, 60.0, L::RGB_DEEP, true)) == W::USE,
        "on: 2160p60 with RGB at 10 bits goes over the tunnel");
  Check(T::Decide(Board(3840, 2160, 59.94, L::YCBCR420, true)) == W::USE,
        "on: 2160p59.94 with 4:2:0 still goes over the tunnel");
  // on, and still no
  Check(T::Decide(Board(3840, 2160, 23.976, L::YCBCR422, true)) == W::ORDINARY,
        "on: the driver's own 4:2:2 is not replaced");
  Check(T::Decide(Board(3840, 2160, 23.976, L::UNKNOWN, true)) == W::ORDINARY,
        "on: a link not known is not replaced");
  Check(T::Decide(Board(0, 0, 0.0, L::RGB_DEEP, true)) == W::MODE, "on: no mode, no tunnel");
  Check(T::Decide(Board(3840, 2160, 0.0, L::RGB_DEEP, true)) == W::MODE,
        "on: a mode without a refresh rate, no tunnel");
  Check(T::Decide(Board(0, 2160, 24.0, L::RGB_DEEP, true)) == W::MODE,
        "on: a mode without a width, no tunnel");
  Check(T::Decide(Board(3840, 0, 24.0, L::RGB_DEEP, true)) == W::MODE,
        "on: a mode without a height, no tunnel");
  {
    T::Input in = Board(3840, 2160, 23.976, L::RGB_DEEP, true);
    in.setting = false;
    Check(T::Decide(in) == W::SETTING, "on, with the setting of the tunnel off: no tunnel");
  }
  {
    T::Input in = Board(3840, 2160, 23.976, L::RGB_DEEP, true);
    in.nativeDolbyVision = true;
    Check(T::Decide(in) == W::DOLBY_VISION, "on: native Dolby Vision keeps the output");
  }
  {
    T::Input in = Board(3840, 2160, 23.976, L::RGB_DEEP, true);
    in.checkNotExact = true;
    Check(T::Decide(in) == W::CHECK, "on: not where the check found the card changing pixels");
  }
  {
    T::Input in = Board(3840, 2160, 23.976, L::RGB_DEEP, true);
    in.tooSlow = true;
    Check(T::Decide(in) == W::SLOW, "on: not in a mode whose frames did not keep up");
  }
  {
    T::Input in = Board(3840, 2160, 23.976, L::RGB_DEEP, true);
    in.disabled = true;
    Check(T::Decide(in) == W::DISABLED, "on: not after the tunnel failed on this display");
  }
  {
    T::Input in = Board(3840, 2160, 23.976, L::RGB_DEEP, true);
    in.formatChosen = true;
    Check(T::Decide(in) == W::CHOICE, "on: not where the user chose the colour format");
  }
  {
    T::Input in = Board(3840, 2160, 23.976, L::RGB_DEEP, true);
    in.hdmiTmds = false;
    Check(T::Decide(in) == W::LINK, "on: not where the link is not HDMI over TMDS");
  }
  {
    T::Input in = Board(3840, 2160, 23.976, L::RGB_DEEP, true);
    in.displayYcbcr422 = false;
    Check(T::Decide(in) == W::DISPLAY, "on: not where the EDID has no 4:2:2");
  }
  {
    T::Input in = Board(1920, 1080, 24.0, L::RGB_DEEP, true);
    in.pictureTaken = false;
    Check(T::Decide(in) == W::FORMAT, "on: not a picture the bridge does not draw as it is");
  }
  static_assert(T::Decide(Board(3840, 2160, 24.0, L::RGB_DEEP, true)) == W::USE);
  static_assert(T::IsKnownMode(1, 1, 0.001) && !T::IsKnownMode(0, 1, 1.0));
}

static std::string Read(const std::string& relative)
{
  std::ifstream file(std::string(KODI_TREE) + "/" + relative, std::ios::binary);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

// The text between the line that starts with `from` and the next `until`, or nothing
static std::string Between(const std::string& text, const std::string& from,
                           const std::string& until)
{
  const size_t start = text.find(from);
  if (start == std::string::npos)
    return "";
  const size_t end = text.find(until, start);
  return end == std::string::npos ? "" : text.substr(start, end - start + until.size());
}

static void Tree()
{
  const std::string xml = Read("system/settings/settings.xml");
  const std::string block =
      Between(xml, "<setting id=\"videoscreen.hadeshdr10tunnelall\"", "</setting>");
  Check(!block.empty(), "settings.xml: videoscreen.hadeshdr10tunnelall is there");
  Check(block.find("type=\"boolean\" parent=\"videoscreen.hadeshdr10tunnel\" label=\"60490\" "
                   "help=\"60491\">") != std::string::npos,
        "settings.xml: a boolean under the setting of the tunnel, strings 60490 and 60491");
  Check(block.find("<dependency type=\"visible\" on=\"property\" name=\"supportshdr10tunnel\"/>") !=
            std::string::npos,
        "settings.xml: shown where the connector has the tunnel");
  Check(block.find("<dependency type=\"enable\" setting=\"videoscreen.hadeshdr10tunnel\">true"
                   "</dependency>") != std::string::npos,
        "settings.xml: enabled only with the setting of the tunnel on");
  Check(block.find("<level>3</level>") != std::string::npos, "settings.xml: expert level");
  Check(block.find("<default>false</default>") != std::string::npos &&
            block.find("<default>true</default>") == std::string::npos,
        "settings.xml: off by default");
  {
    const size_t tunnel = xml.find("<setting id=\"videoscreen.hadeshdr10tunnel\"");
    const size_t all = xml.find("<setting id=\"videoscreen.hadeshdr10tunnelall\"");
    const size_t next = xml.find("<setting id=\"videoscreen.hadeshdr420\"");
    const size_t between = tunnel == std::string::npos
                               ? std::string::npos
                               : xml.find("<setting id=", tunnel + 1);
    Check(tunnel != std::string::npos && all != std::string::npos && next != std::string::npos &&
              between == all && all < next,
          "settings.xml: right after the setting of the tunnel, before 4:2:0 for HDR");
  }

  const std::string ctx = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  const size_t fedSetting = ctx.find(
      "  in.setting = BoolSetting(settings, CSettings::SETTING_VIDEOSCREEN_HADESHDR10TUNNEL, true);\n");
  const size_t fedEvery = ctx.find("  in.everyMode = BoolSetting(settings, "
                                   "CSettings::SETTING_VIDEOSCREEN_HADESHDR10TUNNELALL, false);\n");
  const size_t without = ctx.find("  T::Input without = in;\n");
  Check(fedSetting != std::string::npos && fedEvery != std::string::npos &&
            without != std::string::npos && fedSetting < fedEvery && fedEvery < without,
        "Hdr10TunnelWanted(): the rule is fed the setting, off without it, before it is asked");
  // (3.0.1) the driver is asked with the depth that HDR goes out at, not with the 8 bits of the menus
  Check(ctx.find("  in.eightBitsChosen = settings && settings->GetSetting(CSettings::SETTING_VIDEOSCREEN_HADESMAXBPC) &&\n"
                 "                       settings->GetInt(CSettings::SETTING_VIDEOSCREEN_HADESMAXBPC) == 8;\n") !=
            std::string::npos,
        "Hdr10TunnelWanted(): the rule is fed the 8 bits of the user");
  const std::string asked =
      Between(ctx, "int CWinSystemGbmGLESContext::Hdr10TunnelOrdinaryLink(", "\n}\n");
  Check(asked.find("  const auto maxBpc = HdrMaxBpc();\n") != std::string::npos &&
            asked.find("                               maxBpc, shorter.has_value());\n") != std::string::npos &&
            asked.find("    if (maxBpc)\n      properties.emplace_back(\"max bpc\", *maxBpc);\n") !=
                std::string::npos,
        "Hdr10TunnelOrdinaryLink(): asked, and remembered, with the depth of HDR");
  const std::string gbm = Read("xbmc/windowing/gbm/WinSystemGbm.cpp");
  const std::string depth =
      Between(gbm, "std::optional<uint64_t> CWinSystemGbm::HdrMaxBpc() const", "\n}\n");
  const size_t chosen = depth.find("SETTING_VIDEOSCREEN_HADESMAXBPC");
  const size_t given = depth.find("LinkDepthWanted(m_linkDepth, LinkContent::HDR,");
  Check(chosen != std::string::npos && given != std::string::npos && chosen < given &&
            depth.find("  if (!m_linkDepth.managed)\n    return std::nullopt;\n") < given,
        "HdrMaxBpc(): the choice of the user first, then the depth that Kodi gives HDR, if it gives one");
  Check(ctx.find("\"RGB at 10 bits or more (HDR at 12 bits in every mode)\"") != std::string::npos,
        "Hdr10TunnelWanted(): kodi.log says when RGB at 10 bits or more is replaced");
  Check(Read("xbmc/settings/Settings.h")
                .find("SETTING_VIDEOSCREEN_HADESHDR10TUNNELALL = \"videoscreen.hadeshdr10tunnelall\";") !=
            std::string::npos,
        "Settings.h: the name of the setting");
  Check(Read("xbmc/settings/DisplaySettings.cpp")
                .find("    \"videoscreen.hadeshdr10tunnel\",\n    \"videoscreen.hadeshdr10tunnelall\",\n") !=
            std::string::npos,
        "DisplaySettings.cpp: in the list that \"Reset the settings of LibreELEC Hades\" resets");

  const std::string label = "msgid \"HDR in 4:2:2 at 12 bits in every mode\"\n";
  const std::string core = Read("addons/resource.language.en_gb/resources/strings.po");
  Check(core.find("msgctxt \"#60490\"\n" + label) != std::string::npos &&
            core.find("msgctxt \"#60491\"\nmsgid \"For experts. ") != std::string::npos,
        "the strings in English (core)");
  for (const char* language : {"en_gb", "es_es", "es_ar", "es_mx"})
  {
    const std::string po = Read(std::string("addons/skin.estuary/language/resource.language.") +
                                language + "/strings.po");
    const bool spanish = std::string(language) != "en_gb";
    const std::string labelTr =
        spanish ? "msgstr \"HDR en 4:2:2 a 12 bits en todos los modos\"\n" : "msgstr \"\"\n";
    Check(po.find("msgctxt \"#60490\"\n" + label + labelTr) != std::string::npos &&
              po.find("msgctxt \"#60491\"\nmsgid \"For experts. ") != std::string::npos &&
              (!spanish || po.find("msgstr \"Para expertos. En los modos") != std::string::npos),
          std::string("the strings in Estuary, ") + language);
  }
}

// (3.0) Which pictures are packed as they are drawn (HDR10TunnelGuard.h, CHdr10TunnelAtOnce), after the guard has
// counted its frames
void AtOnce()
{
  namespace T = KODI::WINDOWING::GBM::HDR10_TUNNEL;
  const auto run = [](std::initializer_list<unsigned> serials, bool alone = true, bool keepsUp = true)
  {
    T::CHdr10TunnelAtOnce choice;
    std::string taken;
    for (const unsigned serial : serials)
      taken += choice.Takes(serial, alone, keepsUp) ? '1' : '0';
    return taken;
  };
  Check(run({1, 2, 3, 4, 5}) == "01111", "at once: a picture a refresh, from the second on");
  Check(run({1, 1, 2, 2, 2, 3, 3, 4, 4, 4}) == "0000000000", "at once: never at 24 a second in 60 Hz");
  Check(run({1, 2, 3, 3, 3, 3, 4, 5}) == "01100001",
        "at once: not a picture shown again (a pause), nor the one after it");
  Check(run({1, 2, 3}, false) == "000", "at once: not with something over the picture");
  Check(run({1, 2, 3}, true, false) == "000", "at once: not before the guard has counted its frames");
  Check(run({0, 0, 5, 0, 6, 7}) == "000001", "at once: not a picture that has no number, nor the one after it");

  T::CHdr10TunnelGuard guard;
  bool early = false;
  for (unsigned i = 0; i + 1 < T::CHdr10TunnelGuard::WARMUP + T::CHdr10TunnelGuard::WINDOW; ++i)
  {
    guard.Frame(8.0, 16.7);
    early = early || guard.KeepsUp();
  }
  guard.Frame(8.0, 16.7);
  Check(!early && guard.KeepsUp(), "the guard: they keep up once a whole window of them was counted");
  for (unsigned i = 0; i < T::CHdr10TunnelGuard::TRIP; ++i)
    guard.Frame(16.0, 16.7);
  Check(guard.Tripped() && !guard.KeepsUp(), "the guard: and no longer once they do not");

  const std::string ctx = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  const std::string bridge = Read("xbmc/cores/VideoPlayer/VideoRenderers/DVBridgeGLES.cpp");
  Check(ctx.find("const bool alone = PictureAlone(FrameCaptured());") != std::string::npos &&
            ctx.find("m_hdr10TunnelAtOnce.Takes(serial, alone, m_hdr10TunnelGuard.KeepsUp());") !=
                std::string::npos &&
            ctx.find("m_dvBridge->PrepareTunnel(layer, plain, view, serial, atOnce);") != std::string::npos,
        "RenderHdr10Tunnel(): asked for the picture, what is over it and the guard");
  Check(bridge.find("if ((atOnce || !m_tunnelDrawn) && m_tunnelAtOnceFailed < 3 && m_scanout &&\n"
                    "      dvbridge_render_plain_packs(m_renderer, view))") != std::string::npos &&
            bridge.find("m_direct = packed && atOnce;") != std::string::npos,
        "PrepareTunnel(): the first picture both ways, and the other way after three failures");
}

int main()
{
  Exhaustive();
  Named();
  AtOnce();
  Tree();
  std::printf("%d checks, %d failed\n", g_checks, g_failures);
  std::printf("HDR10TUNNEL-TEST %s\n", g_failures ? "FAILED" : "PASSED");
  return g_failures ? 1 : 0;
}
