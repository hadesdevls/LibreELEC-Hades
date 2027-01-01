/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  profiles_test.cpp: the picture profiles (xbmc/settings/HadesProfiles.h), run: the text of the profiles read
 *  strictly, whole or not at all, and written back the same; which profile a video takes (the first whose format,
 *  peak of mastering and display it meets: one at most); what it sets (only values that the setting offers, only
 *  settings that exist, nothing while the profiles are off); the line of kodi.log; and the peak of the two common
 *  mastering displays of Dolby Vision as their metadata give it (KODI::DOVI::PqToNits(), rounded). Built against the
 *  Kodi tree under test (-I <tree>/xbmc, with its DoviRpuL1.cpp). Prints FAIL lines and "ALL PASSED: n of n" last.
 */

#include "settings/HadesProfiles.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace P = KODI::SETTINGS::PROFILES;

static int g_checks = 0;
static int g_failed = 0;

static void Need(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

static bool Reads(const std::string& text)
{
  return P::Parse(text).has_value();
}

// the settings of a Kodi as the caller reads them: their values now, and the values they offer
static std::map<std::string, int> g_now{
    {"videoscreen.hadesdvcm40", 0},          {"videoscreen.hadesdvnotrims", 0},
    {"videoscreen.hadesdvtrimpass", 0},      {"videoscreen.hadesdvblacklift", 0},
    {"videoscreen.hadesdvexpand", 0},        {"videoscreen.hadesdvllcurve", 3},
    {"videoscreen.hadesdvhdr10curve", 3},    {"videoscreen.hadeshdr10brightness", 0},
    {"videoscreen.hadeshdr10highlights", 0},
    // (2.0)
    {"videoscreen.hadesdvtrimpasshdr", 1},   {"videoscreen.hadesdvbrighter", 0},
    {"videoscreen.hadesdvsdrcurve", 3},      {"videoscreen.hadesdvbrighterstart", 100},
    {"videoscreen.hadesdvbrighteramount", 100},
    // (3.1)
    {"videoscreen.hadesdvblackliftcurve", 0},
    {"videoscreen.hadesdvtrimbetween", 1},
};
static bool Valid(const std::string& id, int value)
{
  if (id == "videoscreen.hadesdvnotrims" || id == "videoscreen.hadesdvtrimpass" ||
      id == "videoscreen.hadeshdr10specks" || id == "videoscreen.hadesdvtrimpasshdr")
    return value == 0 || value == 1;
  if (id == "videoscreen.hadesdvcm40")
    return value >= 0 && value <= 4;
  if (id == "videoscreen.hadesdvexpand" || id == "videoscreen.hadesdvbrighter")
    return value >= 0 && value <= 2;
  if (id == "videoscreen.hadesdvblacklift")
    return value >= 0 && value <= 256;
  // (2.0, on the steps of their settings)
  if (id == "videoscreen.hadesdvbrighterstart")
    return value >= 100 && value <= 1000 && value % 50 == 0;
  if (id == "videoscreen.hadesdvbrighteramount")
    return value >= 0 && value <= 100 && value % 5 == 0;
  return value >= 0 && value <= 4;
}
static std::optional<int> Now(const std::string& id)
{
  const auto it = g_now.find(id);
  return it == g_now.end() ? std::nullopt : std::optional<int>(it->second);
}

static P::Facts Video(P::Kind kind, int peak, uint16_t maker = 0x1E6D, uint16_t product = 0xC0A1,
                      const std::string& model = "LG TV SSCR2")
{
  P::Facts f;
  f.kind = kind;
  f.peak = peak;
  f.peakFrom = peak > 0 ? "rpu" : "";
  f.display = {false, maker, product, model};
  return f;
}

// the index of the profile that a video takes, or -1
static int Takes(const std::vector<P::Profile>& profiles, const P::Facts& f)
{
  return P::Decide(f, profiles, true, Valid, Now).profile;
}

int main()
{
  // ---- the text: read whole and written back the same
  const std::string text =
      "v1;Bright films,dv,1000-,*,videoscreen.hadesdvexpand=1+videoscreen.hadesdvllcurve=1"
      ";Proyector %C3%B1,hdr10,0-1000,1E6D:C0A1:LG TV SSCR2,videoscreen.hadeshdr10brightness=2"
      ";Any,any,*,*,videoscreen.hadesdvblacklift=64";
  const auto profiles = P::Parse(text);
  Need(profiles.has_value() && profiles->size() == 3, "a text of three profiles is read");
  Need(profiles && P::Serialize(*profiles) == text, "... and written back byte for byte");
  Need(profiles && (*profiles)[1].name == "Proyector \xC3\xB1", "... a name with a byte outside ASCII as %XX");
  Need(profiles && (*profiles)[0].peak == P::PeakRange{false, 1000, 0} &&
           (*profiles)[1].peak == P::PeakRange{false, 0, 1000} && (*profiles)[2].peak.any,
       "... the peaks: more than 1000, up to 1000, any");
  Need(profiles && (*profiles)[1].display == P::Display{false, 0x1E6D, 0xC0A1, "LG TV SSCR2"} &&
           (*profiles)[0].display.any,
       "... the displays");
  Need(Reads("") && P::Parse("")->empty() && Reads("v1") && P::Parse("v1")->empty(),
       "no text, or only the version: no profiles");
  Need(P::Serialize({}).empty(), "no profiles: no text");

  // ---- the text: refused whole where any part is not as written
  Need(!Reads("v2;A,dv,*,*,videoscreen.hadesdvcm40=1"), "v2 without the video field is refused");
  Need(!Reads("v1;A,dv,*,*,videoscreen.hadesdvcm40=1;"), "an empty profile is refused");
  Need(!Reads("v1;,dv,*,*,videoscreen.hadesdvcm40=1"), "an empty name is refused");
  Need(!Reads("v1;A%c3,dv,*,*,videoscreen.hadesdvcm40=1"), "%xx in lower case is refused");
  Need(!Reads("v1;A%41,dv,*,*,videoscreen.hadesdvcm40=1"), "a plain byte written as %XX is refused");
  Need(!Reads("v1;A%0A,dv,*,*,videoscreen.hadesdvcm40=1"), "a control character in a name is refused");
  Need(!Reads("v1;A%C3,dv,*,*,videoscreen.hadesdvcm40=1"), "a name that is not UTF-8 is refused");
  // (2.0) [ and ], which Kodi reads in a label as its formatting: a name with them is refused, and the text with it
  // is not read at all, the other profiles neither (as any text not read whole)
  Need(!Reads("v1;%5BB%5DNight,dv,*,*,videoscreen.hadesdvcm40=1") && !Reads("v1;Night%5D,dv,*,*,videoscreen.hadesdvcm40=1"),
       "a name with [ or ] is refused");
  {
    std::string why;
    Need(!P::Parse("v1;Night,dv,*,*,videoscreen.hadesdvcm40=1;Room%5B2%5D,dv,*,*,videoscreen.hadesdvcm40=1", &why) &&
             why == "profile 2: its name has [ or ], which Kodi reads as formatting",
         "a text with a name with [ or ] is not read, and kodi.log says why (" + why + ")");
  }
  Need(P::ValidName("Night (room)") && !P::ValidName("[B]Night") && !P::ValidName("Night]") && !P::ValidName("") &&
           !P::ValidName(std::string(P::MAX_NAME + 1, 'x')),
       "the names that a profile may have: not empty, at most 40 bytes, without [ or ]");
  Need(!Reads("v1;A%E0%80%80,dv,*,*,videoscreen.hadesdvcm40=1"), "an overlong UTF-8 form is refused");
  Need(!Reads("v1;A/B,dv,*,*,videoscreen.hadesdvcm40=1"), "a byte that must be %XX written as itself is refused");
  Need(!Reads("v1;" + std::string(41, 'a') + ",dv,*,*,videoscreen.hadesdvcm40=1"),
       "a name of more than 40 bytes is refused");
  Need(Reads("v1;" + std::string(40, 'a') + ",dv,*,*,videoscreen.hadesdvcm40=1"), "... one of 40 is read");
  Need(!Reads("v1;A,dv9,*,*,videoscreen.hadesdvcm40=1"), "a format that is not known is refused");
  Need(!Reads("v1;A,dv,0-,*,videoscreen.hadesdvcm40=1"), "a peak of more than 0 with no bound is refused");
  Need(!Reads("v1;A,dv,500-500,*,videoscreen.hadesdvcm40=1"), "an empty range of peaks is refused");
  Need(!Reads("v1;A,dv,600-500,*,videoscreen.hadesdvcm40=1"), "a range upside down is refused");
  Need(!Reads("v1;A,dv,0-10001,*,videoscreen.hadesdvcm40=1"), "a peak above 10000 is refused");
  Need(Reads("v1;A,dv,0-10000,*,videoscreen.hadesdvcm40=1"), "... one of 10000 is read");
  Need(!Reads("v1;A,dv,01-500,*,videoscreen.hadesdvcm40=1"), "a number with a leading zero is refused");
  Need(!Reads("v1;A,dv,*,1e6d:C0A1:X,videoscreen.hadesdvcm40=1"), "a maker in lower case hex is refused");
  Need(!Reads("v1;A,dv,*,0000:C0A1:X,videoscreen.hadesdvcm40=1"), "a display of maker 0 is refused");
  Need(!Reads("v1;A,dv,*,1E6D:C0A1,videoscreen.hadesdvcm40=1"), "a display without its name part is refused");
  Need(Reads("v1;A,dv,*,1E6D:C0A1:,videoscreen.hadesdvcm40=1"), "... with an empty name it is read");
  Need(!Reads("v1;A,dv,*,*,videoscreen.hadesdvnative=0"), "a setting that a profile cannot set is refused");
  // (2.0) the settings of 2.0 that change how a video looks are of a profile, one by one; those that carry the
  // picture, or that only SDR videos take, are not
  Need(Reads("v1;A,dv,*,*,videoscreen.hadesdvtrimpasshdr=0"),
       "the trim pass where Hades maps Dolby Vision to an HDR display is of a profile");
  Need(Reads("v1;A,dv,*,*,videoscreen.hadesdvbrighter=1"),
       "brighter than mastered in standard Dolby Vision is of a profile");
  Need(Reads("v1;A,dv,*,*,videoscreen.hadesdvbrighterstart=400+videoscreen.hadesdvbrighteramount=60"),
       "where brighter than mastered starts and how much of its rise it gives are of a profile");
  Need(Reads("v1;A,dv,*,*,videoscreen.hadesdvsdrcurve=2"), "the curve of Dolby Vision as SDR is of a profile");
  Need(!Reads("v1;A,any,*,*,videoscreen.hadeshdr10tunnelall=1") && !Reads("v1;A,any,*,*,videoscreen.hadeshdrrgb12=1") &&
           !Reads("v1;A,any,*,*,videoscreen.hadesdvsdrvideo=1") &&
           !Reads("v1;A,any,*,*,videoscreen.hadesdvsdrexpand=1") &&
           !Reads("v1;A,any,*,*,videoscreen.hadesdvmenuskept=1"),
       "what carries HDR (the tunnel in every mode, RGB at 12 bits), the menus and SDR videos in Dolby Vision, and "
       "SDR videos expanded to HDR are not of a profile");
  Need(!Reads("v1;A,dv,*,*,videoscreen.hadesdvcm40=1+videoscreen.hadesdvcm40=2"),
       "a setting twice in a profile is refused");
  Need(!Reads("v1;A,dv,*,*,"), "a profile that sets nothing is refused");
  Need(!Reads("v1;A,dv,*,*,videoscreen.hadesdvcm40"), "a setting without its value is refused");
  Need(!Reads("v1;A,dv,*,*,videoscreen.hadesdvcm40=x"), "a value that is no number is refused");
  Need(!Reads("v1;A,dv,*,*,videoscreen.hadesdvcm40=1,extra"), "a sixth part is refused");
  {
    std::string sixteen = "v1", seventeen;
    for (int i = 0; i < 16; ++i)
      sixteen += ";P" + std::to_string(i) + ",dv,*,*,videoscreen.hadesdvcm40=1";
    seventeen = sixteen + ";P16,dv,*,*,videoscreen.hadesdvcm40=1";
    Need(Reads(sixteen) && !Reads(seventeen), "16 profiles are read, 17 refused");
    std::string all = "v1;A,dv,*,*,";
    for (size_t i = 0; i < P::Settings().size(); ++i)
      all += (i ? "+" : "") + P::Settings()[i] + "=1";
    Need(Reads(all), "a profile of every setting that a profile sets is read");
    Need(P::Settings().size() == P::MAX_SETTINGS && P::Settings().size() == 52,
         "a profile sets each of the 52 settings at most once (MAX_SETTINGS)");
    // (3.0: sixteen profiles with every setting at its longest value, and names of the longest, fit in the text)
    {
      std::vector<P::Profile> most(P::MAX_PROFILES);
      for (P::Profile& p : most)
      {
        p.name = std::string(P::MAX_NAME, '#');
        for (const std::string& id : P::Settings())
          p.sets.push_back({id, id.find("hadesfilmpeak") != std::string::npos ? 10000 : -100});
      }
      const std::string longest = P::Serialize(most);
      Need(longest.size() <= P::MAX_TEXT && P::Parse(longest) == most, "the most that can be set fits, and is read as it was");
    }
    // (what profiles of before may have set, whatever is added: read as it was, and written the same)
    const std::string before =
        "v1;Everything of before,dv,*,*,videoscreen.hadesdvcm40=1+videoscreen.hadesdvnotrims=1"
        "+videoscreen.hadesdvtrimpass=1+videoscreen.hadesdvtrimpasshdr=1+videoscreen.hadesdvblacklift=1"
        "+videoscreen.hadesdvbrighter=1+videoscreen.hadesdvexpand=1+videoscreen.hadesdvbrighterstart=1"
        "+videoscreen.hadesdvbrighteramount=1+videoscreen.hadesdvllcurve=1+videoscreen.hadesdvhdr10curve=1"
        "+videoscreen.hadesdvsdrcurve=1+videoscreen.hadeshdr10brightness=1+videoscreen.hadeshdr10highlights=1"
        "+videoscreen.hadeshdr10specks=1+videoscreen.hadeschromaedges=1+videoscreen.hadesdeband=1"
        "+videoscreen.hadessharpness=1+videoplayer.stretch43=1";
    const auto kept = P::Parse(before);
    Need(kept && kept->front().sets.size() == 19 && P::Serialize(*kept) == before,
         "a profile kept before the upscalers were of one is read as it was");
    const std::string larger = "v2;Old series,sdr,*,*,720:576:25000:i,videoplayer.hadesupscalersd=3+videoplayer.hadesupscalerhd=1"
                               "+videoplayer.hadesupscalerfast=-1+videoplayer.hadesupscaleranime=7"
                               "+videoplayer.hqscalers=0";
    const auto upscaled = P::Parse(larger);
    Need(upscaled && upscaled->front().sets.size() == 5 && upscaled->front().sets[2].value == -1,
         "how a picture is made larger is of a profile: the four upscalers (\"as the others\" too) and from how much "
         "larger on Kodi's own scalers take it");
    Need(!Reads(std::string(P::MAX_TEXT + 1, 'v')), "a text longer than the limit is refused");
  }

  // ---- which profile a video takes
  {
    const std::vector<P::Profile> list = *P::Parse(
        "v1;Up to 1000,dv,0-1000,*,videoscreen.hadesdvcm40=1;Above 1000,dv,1000-,*,videoscreen.hadesdvcm40=2"
        ";HDR10 here,hdr10,*,1E6D:C0A1:LG TV SSCR2,videoscreen.hadesdvhdr10curve=1"
        ";P7 only,dv7,*,*,videoscreen.hadesdvexpand=1;Any HDR,any,*,*,videoscreen.hadesdvblacklift=32");
    Need(Takes(list, Video(P::Kind::DV8, 1000)) == 0, "a peak of 1000 is in \"up to 1000\"");
    Need(Takes(list, Video(P::Kind::DV8, 1001)) == 1, "a peak of 1001 is in \"more than 1000\"");
    const P::PeakRange above1000{false, 1000, 0};
    Need(!P::PeakMatches(above1000, 1000) && P::PeakMatches(above1000, 1001),
         "a peak of 1000 is not in \"more than 1000\" alone, one of 1001 is");
    Need(Takes(list, Video(P::Kind::DV5, 4000)) == 1, "Dolby Vision profile 5 is Dolby Vision");
    Need(Takes(list, Video(P::Kind::DV7, 4000)) == 1, "Dolby Vision profile 7 is Dolby Vision: the first that holds");
    Need(Takes(list, Video(P::Kind::DV_OTHER, 600)) == 0, "Dolby Vision of another profile is Dolby Vision");
    Need(Takes(list, Video(P::Kind::DV8, 0)) == 4, "a peak not known is only in \"any peak\"");
    Need(Takes(list, Video(P::Kind::HDR10, 1000)) == 2, "HDR10 on that display takes its profile");
    Need(Takes(list, Video(P::Kind::HDR10, 1000, 0x1E6D, 0xC0A2)) == 4, "... not on another product");
    Need(Takes(list, Video(P::Kind::HDR10, 1000, 0x4C2D, 0xC0A1)) == 4, "... nor of another maker");
    Need(Takes(list, Video(P::Kind::HDR10, 1000, 0x1E6D, 0xC0A1, "LG TV X")) == 4, "... nor of another name");
    Need(Takes(list, Video(P::Kind::HDR10, 1000, 0x1E6D, 0xC0A1, "")) == 2,
         "... a display that gives no name is that display by its maker and product");
    P::Facts unknown = Video(P::Kind::HDR10, 1000);
    unknown.display = {};
    Need(Takes(list, unknown) == 4, "a display not known is no display of a profile");
    Need(Takes(list, Video(P::Kind::HDR10PLUS, 1000)) == 4, "HDR10+ is not HDR10");
    Need(Takes(list, Video(P::Kind::HLG, 0)) == 4, "HLG takes \"any HDR\"");
    Need(Takes(list, Video(P::Kind::SDR, 1000)) == -1, "SDR takes none of those, not even \"any HDR\"");
    // (3.0) a profile for SDR videos
    const std::vector<P::Profile> sdr = *P::Parse(
        "v1;Old series,sdr,*,*,videoscreen.hadesdeband=0+videoscreen.hadessharpness=30+videoplayer.stretch43=7"
        ";Any HDR,any,*,*,videoscreen.hadeschromaedges=0");
    Need(Takes(sdr, Video(P::Kind::SDR, 0)) == 0 && Takes(sdr, Video(P::Kind::HDR10, 1000)) == 1 &&
             Takes(sdr, Video(P::Kind::HLG, 0)) == 1 && Takes(sdr, Video(P::Kind::DV8, 1000)) == 1,
         "\"SDR\" is every SDR video and no other");
    Need(P::Serialize(sdr) == "v1;Old series,sdr,*,*,videoscreen.hadesdeband=0+videoscreen.hadessharpness=30"
                              "+videoplayer.stretch43=7;Any HDR,any,*,*,videoscreen.hadeschromaedges=0",
         "... and is written as it is read");
    const std::vector<P::Profile> p7 = *P::Parse("v1;P7,dv7,*,*,videoscreen.hadesdvexpand=1");
    Need(Takes(p7, Video(P::Kind::DV7, 1000)) == 0 && Takes(p7, Video(P::Kind::DV8, 1000)) == -1 &&
             Takes(p7, Video(P::Kind::DV5, 1000)) == -1,
         "\"Dolby Vision profile 7\" is profile 7 only");
  }

  // ---- what it sets
  {
    const std::vector<P::Profile> list = *P::Parse(
        "v1;Films,dv,*,*,videoscreen.hadesdvcm40=2+videoscreen.hadesdvexpand=7+videoscreen.hadeshdr10specks=1"
        "+videoscreen.hadesdvnotrims=1");
    const P::Facts f = Video(P::Kind::DV8, 1000);
    const P::Decision d = P::Decide(f, list, true, Valid, Now);
    Need(d.profile == 0 && d.name == "Films", "the profile is decided, with its name");
    Need(P::ValueFor(d, "videoscreen.hadesdvcm40") == 2 && P::ValueFor(d, "videoscreen.hadesdvnotrims") == 1,
         "its values are given in place of the settings");
    Need(!P::ValueFor(d, "videoscreen.hadesdvexpand"), "a value that the setting does not offer is not given");
    Need(!P::ValueFor(d, "videoscreen.hadeshdr10specks"), "a setting that this Kodi does not have is not given");
    Need(d.applied.size() == 2 && d.notApplied.size() == 2, "... and both are said as not set");
    Need(!P::ValueFor(d, "videoscreen.hadesdvllcurve"), "a setting that the profile does not set keeps its own");
    const P::Decision off = P::Decide(f, list, false, Valid, Now);
    Need(off.profile < 0 && off.applied.empty() && !P::ValueFor(off, "videoscreen.hadesdvcm40"),
         "off: no profile, nothing given");
    const P::Decision forced =
        P::Decide(Video(P::Kind::SDR, 0), list, true, Valid, Now, 0);
    Need(forced.profile == 0 && forced.forced && P::ValueFor(forced, "videoscreen.hadesdvcm40") == 2,
         "a profile chosen by hand applies whatever the video is");

    const std::string line = P::LogLine(f, d);
    Need(line.find("Dolby Vision profile 8 video, mastered at 1000 cd/m2 (the source display of its Dolby Vision "
                   "metadata)") != std::string::npos,
         "the line of kodi.log says what the video is and where its peak comes from");
    Need(line.find("profile 1 \"Films\" applies") != std::string::npos &&
             line.find("videoscreen.hadesdvcm40=2 (was 0)") != std::string::npos,
         "... the profile, and each setting with the value it had");
    Need(line.find("videoscreen.hadesdvexpand=7 (not a value that this setting offers)") != std::string::npos &&
             line.find("videoscreen.hadeshdr10specks (not in this build)") != std::string::npos,
         "... and what it does not set, and why");
    Need(P::LogLine(f, off).rfind("Picture profiles: off", 0) == 0, "off is said");
    Need(P::LogLine(f, P::Decide(Video(P::Kind::SDR, 0), list, true, Valid, Now))
                 .find("no profile applies (1 profile)") != std::string::npos,
         "a video that no profile is for is said");
  }
  // (2.0) where brighter than mastered starts and how much of its rise it gives: given with it, and only on the
  // steps of their settings
  {
    const auto lifted = P::Parse("v1;Lifted,dv,*,*,videoscreen.hadesdvbrighter=1+"
                                 "videoscreen.hadesdvbrighterstart=400+videoscreen.hadesdvbrighteramount=60");
    const auto offStep = P::Parse("v1;Off step,dv,*,*,videoscreen.hadesdvbrighterstart=420+"
                                  "videoscreen.hadesdvbrighteramount=62");
    Need(lifted && offStep, "profiles with where brighter than mastered starts and how much it gives: read");
    if (lifted && offStep)
    {
      const P::Facts film = Video(P::Kind::DV8, 1000);
      const P::Decision given = P::Decide(film, *lifted, true, Valid, Now);
      Need(given.profile == 0 && given.applied.size() == 3 && P::ValueFor(given, "videoscreen.hadesdvbrighter") == 1 &&
               P::ValueFor(given, "videoscreen.hadesdvbrighterstart") == 400 &&
               P::ValueFor(given, "videoscreen.hadesdvbrighteramount") == 60,
           "brighter than mastered is given with where it starts and how much of its rise it gives");
      const P::Decision notGiven = P::Decide(film, *offStep, true, Valid, Now);
      Need(notGiven.profile == 0 && notGiven.applied.empty() && notGiven.notApplied.size() == 2 &&
               !P::ValueFor(notGiven, "videoscreen.hadesdvbrighterstart") &&
               !P::ValueFor(notGiven, "videoscreen.hadesdvbrighteramount"),
           "a start or a share off the steps of their settings is not given");
    }
  }

  // ---- the peak of a mastering display of Dolby Vision, from its 12-bit PQ level (source_max_pq)
  Need(P::PeakOfPq(3079) == 1000, "source_max_pq 3079 (1000.6 cd/m2) is a display of 1000 cd/m2");
  Need(P::PeakOfPq(3696) == 4000, "source_max_pq 3696 (3999.7 cd/m2) is a display of 4000 cd/m2");
  Need(P::PeakOfPq(2081) == 100 && P::PeakOfPq(2851) == 600 && P::PeakOfPq(3388) == 2000 &&
           P::PeakOfPq(4095) == 10000 && P::PeakOfPq(0) == 0,
       "... and of 100, 600, 2000 and 10000; level 0 is not known");
  {
    // (a level stands for the luminances from half a level below it to half a level above: the peak is one of
    // them, or the whole cd/m2 nearest them where they are less than one; and a higher level is never a lower
    // peak)
    int wrong = 0, first = -1, before = 0;
    for (unsigned int c = 1; c <= 4095; ++c)
    {
      const int n = P::PeakOfPq(c);
      const double low = P::DETAIL::NitsOfPq((c - 0.5) / 4095.0);
      const double high = P::DETAIL::NitsOfPq(std::min(c + 0.5, 4095.0) / 4095.0);
      if (n < before || n < 1 || n > P::MAX_PEAK || n < std::floor(low) - 0.0 || n > std::ceil(high))
      {
        ++wrong;
        first = first < 0 ? static_cast<int>(c) : first;
      }
      before = n;
    }
    Need(wrong == 0, "every level is a peak among its luminances, never lower than a lower level's (" +
                         std::to_string(wrong) + " wrong, the first " + std::to_string(first) + ")");
  }
  {
    const std::vector<P::Profile> list =
        *P::Parse("v1;Up to 1000,dv,0-1000,*,videoscreen.hadesdvcm40=1;More,dv,1000-,*,videoscreen.hadesdvcm40=2");
    Need(Takes(list, Video(P::Kind::DV8, P::PeakOfPq(3079))) == 0 &&
             Takes(list, Video(P::Kind::DV8, P::PeakOfPq(3696))) == 1,
         "a film mastered at 1000 (3079) is \"up to 1000\", one at 4000 (3696) \"more than 1000\"");
  }

  if (g_failed)
    std::printf("NOT ALL PASSED: %d of %d failed\n", g_failed, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failed ? 1 : 0;
}
