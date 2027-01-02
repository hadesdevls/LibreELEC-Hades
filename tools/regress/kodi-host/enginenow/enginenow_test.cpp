/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * What the picture engine says that it does with a video, and why (utils/EngineNow.h): every way that a picture goes
 * out, with the code of its reason; what is said of a fidelity that was lowered; that nothing is said of what is not
 * known; and since when it is so, with what there was before: not the steps in which an output is set up, nor what
 * lasts a moment, nor what a menu over the film changes. And how a reason, written to follow a colon, is made a
 * sentence in each language (Sentence() of utils/EngineNowText.cpp, as it is in the source).
 */
#include "utils/EngineNow.h"

#include <codecvt>
#include <cstdio>
#include <cwctype>
#include <locale>
#include <string>
#include <utility>
#include <string_view>
#include <vector>

using namespace KODI::UTILS::ENGINE_NOW;

static int total = 0, failed = 0;
static void Check(bool ok, const std::string& what)
{
  ++total;
  failed += ok ? 0 : 1;
  if (!ok)
    printf("FAIL: %s\n", what.c_str());
}

static Facts Film(const char* source, const char* output, const char* dv = "", const char* reason = "")
{
  Facts f;
  f.playing = true;
  f.source = source;
  f.output = output;
  f.dv = dv;
  f.reason = reason;
  return f;
}

static void Says(const Facts& f, State state, const std::string& what, const std::string& code, const char* name)
{
  const Now now = Decide(f);
  Check(now.state == state && now.what == what && now.Code() == code,
        std::string(name) + ": " + StateName(now.state) + " " + now.what + " " + now.Code());
}

static void Ways()
{
  // as the film is
  Says(Film("dolbyvision", "dolbyvision", "native"), State::FULL, "dv", "", "Dolby Vision");
  Facts f = Film("dolbyvision", "dolbyvision", "native");
  f.layers = "FEL";
  Says(f, State::FULL, "dvfel", "", "with its enhancement layer");
  for (const char* layers : {"MEL", "MELSKIP", "BL"})
  {
    f.layers = layers;
    Says(f, State::FULL, "dv", "", "a layer without detail is not named");
  }
  Says(Film("hdr10", "hdr10"), State::FULL, "hdr10", "", "HDR10");
  Says(Film("hdr10plus", "hdr10plus"), State::FULL, "hdr10plus", "", "HDR10+");
  Says(Film("hlg", "hlg"), State::FULL, "hlg", "", "HLG");
  Says(Film("sdr", "sdr"), State::FULL, "sdr", "", "SDR");

  // Dolby Vision in another way
  Says(Film("dolbyvision", "hdr10", "hdr10", "display"), State::OTHER, "dvashdr10", "display", "rebuilt as HDR10");
  f = Film("dolbyvision", "hdr10plus", "hdr10", "nodv");
  f.plusMade = true;
  Says(f, State::OTHER, "dvashdr10plus", "nodv", "rebuilt as HDR10+");
  Says(Film("dolbyvision", "sdr", "sdr", "legacy"), State::OTHER, "dvassdr", "legacy", "rebuilt as SDR");
  Says(Film("dolbyvision", "hdr10", "", "vaapioff"), State::OTHER, "hdr10notdv", "vaapioff", "its HDR10 part");
  Says(Film("dolbyvision", "hdr10plus", "", "dualhdr"), State::OTHER, "hdr10notdv", "dualhdr", "its own HDR10+");
  Says(Film("dolbyvision", "hlg", "", "hlgbase"), State::OTHER, "hlgnotdv", "hlgbase", "its HLG part");
  Says(Film("dolbyvision", "sdr", "", "sdrbase"), State::OTHER, "sdrnotdv", "sdrbase", "its SDR part");

  // Dolby Vision that Hades makes
  for (const char* origin : {"hdr10plus", "hdr10plusfits", "hdr10pluscurve"})
  {
    f = Film("hdr10plus", "dolbyvision", "native");
    f.origin = origin;
    Says(f, State::OTHER, "dvplus", "madeplus", "made from HDR10+");
    f.chosen = true;
    Says(f, State::OTHER, "dvplus", "choice", "... as chosen for the video");
  }
  f = Film("hdr10", "dolbyvision", "native");
  f.origin = "measured";
  Says(f, State::OTHER, "dvmeasured", "madehdr10", "measured");
  f.chosen = true;
  Says(f, State::OTHER, "dvmeasured", "choice", "... as chosen for the video");
  f.source = "dolbyvision";
  Says(f, State::OTHER, "dvmeasured", "choice", "... in place of the film's own");
  f = Film("hdr10", "dolbyvision", "native");
  f.origin = "measuredauto";
  f.chosen = true;
  Says(f, State::OTHER, "dvmeasured", "madeauto", "measured for an output without HDR10");
  f = Film("hlg", "dolbyvision", "native");
  f.origin = "measuredhlg";
  Says(f, State::OTHER, "dvhlg", "madehlg", "made from HLG");
  f.chosen = true;
  Says(f, State::OTHER, "dvhlg", "choice", "... as chosen for the video");

  // SDR in the output of the menus
  f = Film("sdr", "dolbyvision");
  f.menus = "sdrdv";
  Says(f, State::OTHER, "sdrdv", "menusdv", "SDR with the menus");
  f.menus = "sdrhdr";
  Says(f, State::OTHER, "sdrdv", "menusexpand", "... expanded");
  Says(Film("sdr", "hdr10"), State::OTHER, "sdrashdr10", "sdrhdr10", "SDR as HDR10");
  // SDR that is to go out in Dolby Vision, in a mode that does not carry it: as it is, and what it needs
  for (const auto& [stays, code] : {std::pair<const char*, const char*>{"refresh", "sdrrefresh"},
                                    {"mode", "sdrmode"},
                                    {"noratemode", "sdrmode"},
                                    {"nodv", ""},
                                    {"settings", ""},
                                    {"", ""}})
  {
    f = Film("sdr", "sdr");
    f.sdrStays = stays;
    Says(f, State::FULL, "sdr", code, (std::string("SDR that stays: ") + stays).c_str());
    f = Film("hdr10", "hdr10");
    f.sdrStays = stays;
    Says(f, State::FULL, "hdr10", "", "... and nothing of it for an HDR video");
  }

  // HDR that does not arrive as it is
  f = Film("hdr10", "sdr");
  f.hdrNotSent = "nostatic";
  Says(f, State::OTHER, "hdrlost", "nostatic", "the display is not told");
  f.hdrAsSdr = true;
  Says(f, State::OTHER, "hdrassdr", "hdrassdr", "... because it was chosen");
  f = Film("hdr10plus", "hdr10");
  f.plusNotSent = "displayport";
  Says(f, State::OTHER, "hdr10notplus", "plusdisplayport", "HDR10+ that is not sent");
  for (const char* source : {"hdr10", "hdr10plus"})
  {
    f = Film(source, "hdr10");
    f.adapted = true;
    f.filmPeak = 1000;
    f.displayPeak = 650;
    f.plusNotSent = "display";
    Says(f, State::OTHER, "hdr10adapted", "mapped", "mapped to the display");
    Check(Decide(f).cause.filmPeak == 1000 && Decide(f).cause.displayPeak == 650, "with the two peaks");
  }

  // what is not known
  f = {};
  Says(f, State::NONE, "", "", "no video");
  f = Film("dolbyvision", "dolbyvision", "native");
  f.playing = false;
  Says(f, State::NONE, "", "", "... with values left of one");
  Says(Film("", "hdr10"), State::NONE, "", "", "a source not known yet");
  Says(Film("dolbyvision", "", "", "mode"), State::NONE, "", "", "an output that does not say");
  Says(Film("hdr10", ""), State::NONE, "", "", "... of HDR10");
  Says(Film("hdr10plus", "hdr10"), State::NONE, "", "", "HDR10+ that may still be sent");
  Says(Film("hdr10", "dolbyvision", "native"), State::NONE, "", "", "metadata not known whose");
  Says(Film("sdr", ""), State::NONE, "", "", "SDR to an output that does not say");
}

static void Lowered()
{
  Facts f = Film("dolbyvision", "dolbyvision", "native");
  f.layers = "FEL";
  f.step = f.guiStep = 1;
  f.drawMs = 47.5;
  f.periodMs = 41.7;
  Says(f, State::LESS, "dvsimpler", "step", "a level down");
  Check(Decide(f).cause.drawMs == 47.5 && Decide(f).cause.periodMs == 41.7, "with the two times");
  f.stepSet = true;
  Says(f, State::LESS, "dvsimpler", "step", "... by a setting");
  Check(Decide(f).cause.lowered == "stepset" && Decide(f).cause.drawMs == 0, "which is another reason, without times");
  f.stepSet = false;
  f.layers = "FELGAP";
  Says(f, State::LESS, "dvnolayer", "felgap", "the layer that is missing goes first");
  Check(Decide(f).cause.lowered == "felgap", "it is not there");
  f.layerUnread = true;
  Says(f, State::LESS, "dvnolayer", "felgap", "... and why");
  Check(Decide(f).cause.lowered == "felunread", "or could not be read");

  f = Film("dolbyvision", "hdr10", "hdr10", "display");
  f.step = f.guiStep = 2;
  Says(f, State::LESS, "dvashdr10", "step", "rebuilt, a level down: the way is still said");
  Check(Decide(f).cause.other == "display", "with its own reason");
  f = Film("hdr10plus", "dolbyvision", "native");
  f.origin = "hdr10plus";
  f.step = f.guiStep = 1;
  Says(f, State::LESS, "dvplus", "step", "... and that of one made by Hades");

  f = Film("hdr10", "hdr10");
  f.chroma = true;
  f.drawMs = 17.2;
  f.periodMs = 16.7;
  Says(f, State::LESS, "hdr10", "step", "the chroma of the ordinary renderer");
  Check(Decide(f).cause.lowered == "chroma" && Decide(f).cause.drawMs == 17.2, "with its times");
  f.adapted = true;
  Says(f, State::OTHER, "hdr10adapted", "mapped", "which does not draw a picture of the bridge");
  f.adapted = f.chroma = false;
  f.step = 2; // (of the film before)
  Says(f, State::FULL, "hdr10", "", "nor the bridge one of its own");
  // (3.1.1) HDR10 and HLG drawn by the bridge have a step-down of their own
  f.plainOfBridge = true;
  f.guiStep = 2;
  f.drawMs = 14.5;
  f.periodMs = 16.7;
  Says(f, State::LESS, "hdr10", "step", "HDR10 drawn by the bridge, two levels down");
  Check(Decide(f).cause.drawMs == 14.5 && Decide(f).cause.periodMs == 16.7, "... with the two times");
  f.step = f.guiStep = 0;
  Says(f, State::FULL, "hdr10", "", "... and as it is at level 0");
  f.output = "sdr";
  f.hdrNotSent = "display";
  f.step = f.guiStep = 1;
  Says(f, State::LESS, "hdrlost", "step", "... mapped to SDR, a level down: what it goes out as is still said");
  Check(Decide(f).cause.other == "display", "... with why");
  f = Film("hdr10", "hdr10");
  f.step = 2; // (again of the film before)
  f.upscalerOff = true;
  Says(f, State::LESS, "hdr10", "upscaler", "an upscaler that was turned off");

  f = Film("dolbyvision", "dolbyvision", "native");
  f.guiStep = 1;
  Check(Decide(f).gui && Decide(f).state == State::FULL, "what a menu costs is said apart");
  f.step = 1;
  Check(!Decide(f).gui, "and not twice");
  f = Film("hdr10", "hdr10");
  f.guiStep = 1;
  Check(!Decide(f).gui, "nor of a picture that the bridge does not draw");
}

// A video that is looked at twice a second
struct Video
{
  CTold told;
  unsigned int video = 1;
  double now = 100;
  int64_t film = 0;
  Facts f = Film("dolbyvision", "dolbyvision", "native");
  void Run(double seconds)
  {
    for (double t = 0; t < seconds; t += 0.5)
    {
      now += 0.5;
      film += 500;
      told.Take(video, now, film, Decide(f));
    }
  }
  std::string What() const { return told.Shown() ? told.Shown()->what : "-"; }
  std::string Was() const { return told.Was() ? told.Was()->what : "-"; }
  int64_t Since() const { return told.Since() ? *told.Since() : -1; }
};

static void Since()
{
  {
    // its first seconds: the HDR10 of the mode before, a black screen, and then as it stays
    Video v;
    v.f = Film("dolbyvision", "hdr10", "", "mode");
    v.Run(0.5);
    Check(v.What() == "-", "nothing is said of the first look");
    v.Run(2);
    Check(v.What() == "hdr10notdv", "what holds is");
    v.f = Film("dolbyvision", "");
    v.Run(2);
    Check(v.What() == "hdr10notdv", "between two outputs nothing changes");
    v.f = Film("dolbyvision", "dolbyvision", "native");
    v.Run(2);
    Check(v.What() == "dv" && v.Since() == -1 && v.Was() == "-", "the steps of its start are no change");
    v.Run(3600);
    Check(v.What() == "dv" && v.Since() == -1 && v.Was() == "-", "the video began so");

    // it leaves Dolby Vision, and comes back
    const int64_t left = v.film + 500;
    v.f = Film("dolbyvision", "hdr10", "hdr10", "rpu");
    v.Run(0.5);
    Check(v.What() == "dv", "a look alone is not a change");
    v.Run(1);
    Check(v.What() == "dvashdr10" && v.Since() == left && v.Was() == "dv", "it is told when it began, with what was before");
    v.f = Film("dolbyvision", "dolbyvision", "native");
    const int64_t back = v.film + 500;
    v.Run(60);
    Check(v.What() == "dv" && v.Since() == back && v.Was() == "dvashdr10", "and when it came back");

    // a moment
    v.f.layers = "FELGAP";
    v.Run(0.5);
    v.f.layers = "BL";
    v.Run(60);
    Check(v.Since() == back && v.Was() == "dvashdr10", "one picture without its layer is no change");
    v.f.layers = "FELGAP";
    v.Run(0.5);
    v.f = Film("dolbyvision", "");
    v.Run(5);
    v.f = Film("dolbyvision", "dolbyvision", "native");
    v.f.layers = "FELGAP";
    v.Run(0.5);
    Check(v.What() == "dv", "nor two, with an output between them");

    // what is over the film
    v.f.layers = "BL";
    v.f.guiStep = 1;
    v.Run(20);
    Check(v.What() == "dv" && v.told.Shown()->gui && v.Since() == back, "a menu over it is said, and is no change");
    v.f.guiStep = 0;
    v.Run(1);
    Check(!v.told.Shown()->gui && v.Since() == back, "and goes with the menu");

    // numbers that move
    v.f.step = v.f.guiStep = 1;
    v.f.drawMs = 40;
    v.f.periodMs = 41.7;
    v.Run(5);
    const int64_t down = v.Since();
    v.f.drawMs = 44;
    v.Run(5);
    Check(v.Since() == down && down > back && v.told.Shown()->cause.drawMs == 44, "another time of the same is no change");

    // another video
    v.video = 2;
    v.Run(0.5);
    Check(v.What() == "-" && v.Since() == -1 && v.Was() == "-", "another video begins again");
    v.video = 0;
    v.Run(5);
    Check(v.What() == "-", "and without one nothing is said");
  }
  {
    // it is left before it lasted, again and again
    Video v;
    for (int i = 0; i < 6; ++i)
    {
      v.f = Film("dolbyvision", "hdr10", "", "failed");
      v.Run(2);
      v.f = Film("dolbyvision", "dolbyvision", "native");
      v.Run(2);
    }
    Check(v.What() == "dv" && v.Was() == "-", "a start that takes long is still a start");
    v.Run(4);
    v.f = Film("dolbyvision", "hdr10", "", "failed");
    v.Run(2);
    Check(v.Was() == "dv", "until it lasts");
  }
}

// what Sentence() asks Kodi for
static std::string g_language;
struct Info
{
  Info& GetLocale() { return *this; }
  const std::string& GetLanguageCode() { return g_language; }
} g_langInfo;
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
struct Convert
{
  std::wstring_convert<std::codecvt_utf8<wchar_t>> with;
  bool utf8ToW(const std::string& from, std::wstring& to, bool)
  {
    to = with.from_bytes(from);
    return true;
  }
  void wToUTF8(const std::wstring& from, std::string& to) { to = with.to_bytes(from); }
} g_charsetConverter;
struct StringUtils
{
  static std::wstring ToUpper(std::wstring_view text)
  {
    std::wstring out(text);
    for (auto& c : out)
      c = c >= L'\u10D0' && c <= L'\u10FA' ? c + 0xBC0 : static_cast<wchar_t>(std::towupper(c));
    return out;
  }
};
#include "sentence.inc"

static void Sentences()
{
  if (!setlocale(LC_CTYPE, "C.UTF-8"))
    Check(false, "the capitals of every alphabet need a UTF-8 locale");
  const struct
  {
    const char *language, *text, *sentence;
  } cases[] = {
      {"en", "turned off in the settings", "Turned off in the settings."},
      {"en", "Kodi waits. It comes back by itself", "Kodi waits. It comes back by itself."},
      {"en", "It is said whole.", "It is said whole."},
      {"en", "why?", "Why?"},
      {"es", "\u00e9l lo pide", "\u00c9l lo pide."},
      {"ru", "\u0432\u044b\u043a\u043b", "\u0412\u044b\u043a\u043b."},
      {"tr", "istemci yok", "\u0130stemci yok."},
      {"it", "in pausa", "In pausa."},
      {"ka", "\u10d0\u10e0", "\u10d0\u10e0."},
      {"ja", "\u8a2d\u5b9a", "\u8a2d\u5b9a\u3002"},
      {"zh", "\u8bbe\u7f6e\u3002", "\u8bbe\u7f6e\u3002"},
      {"hi", "\u092c\u0902\u0926", "\u092c\u0902\u0926\u0964"},
      {"th", "\u0e1b\u0e34\u0e14", "\u0e1b\u0e34\u0e14"},
      {"en", "", ""},
  };
  for (const auto& c : cases)
  {
    g_language = c.language;
    Check(Sentence(c.text) == c.sentence, std::string("a sentence in ") + c.language + ": " + Sentence(c.text));
  }
  Check(Together("One.", "Two.") == "One. Two." && Together("", "Two.") == "Two." && Together("One.", "") == "One.",
        "two sentences, or the one there is");
  Check(Together("\u8a2d\u5b9a\u3002", "\u8a2d\u5b9a\u3002") == "\u8a2d\u5b9a\u3002\u8a2d\u5b9a\u3002",
        "no space where the writing has none");
}

int main()
{
  Ways();
  Lowered();
  Since();
  Sentences();
  Check(std::string(StateName(State::FULL)) == "full" && std::string(StateName(State::OTHER)) == "other" &&
            std::string(StateName(State::LESS)) == "less" && std::string(StateName(State::NONE)).empty(),
        "the names that skins read");
  if (failed)
    printf("FAILED: %d of %d\n", failed, total);
  else
    printf("ALL PASSED: %d of %d\n", total, total);
  return failed ? 1 : 0;
}
