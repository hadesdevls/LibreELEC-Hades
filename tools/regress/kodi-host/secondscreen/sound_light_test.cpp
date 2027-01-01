// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// sound_light_test.cpp: a receiver whose graphics output is off is offered for the sound, comes on when it is chosen, and
// the sound stays where it is until it can go there (xbmc/utils/SoundDisplays.h, xbmc/windowing/gbm/SoundLightPlan.h and
// SoundLight.cpp), with a graphics card and an audio engine that this file plays. Prints a line per failed check and
// PASSED or FAILED (n) last.
#include "utils/SoundDisplays.h"
#include "windowing/gbm/SoundLight.h"

#include <chrono>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace KODI::UTILS;
using namespace KODI::WINDOWING::GBM;
using SOUND_DISPLAYS::ChoiceOf;
using SOUND_DISPLAYS::EntriesFor;
using SOUND_LIGHT::CJob;

namespace
{
int g_checks = 0, g_failed = 0;
void expect(bool ok, const char* what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    printf("FAIL: %s\n", what);
  }
}

DisplayIdentity Who(uint16_t maker, uint16_t product, const char* model)
{
  DisplayIdentity id;
  id.maker = maker;
  id.product = product;
  id.model = model;
  return id;
}
const DisplayIdentity PROJECTOR = Who(0x4ca3, 1, "EPSON PJ");
const DisplayIdentity DENON = Who(0x11ee, 2, "DENON-AVR ");
const DisplayIdentity LG = Who(0x1e6d, 3, "LG TV SSCR2");

SoundDisplay On(const char* output, const DisplayIdentity& who, bool lit, bool picture = false)
{
  SoundDisplay d;
  d.node = "/dev/dri/card1";
  d.output = output;
  d.identity = who;
  d.connected = d.audio = d.canLight = true;
  d.lit = lit;
  d.picture = picture;
  return d;
}

void Offering()
{
  // (issue #100: a projector with the picture and a receiver on an output of its own)
  const SoundDisplay picture = On("DP-1", PROJECTOR, true, true);
  const SoundDisplay denon = On("HDMI-A-1", DENON, false);
  auto list = EntriesFor({picture, denon}, {PROJECTOR});
  expect(list.size() == 1 && list[0].name == "DENON-AVR, HDMI" && list[0].value == ChoiceOf(denon),
         "a receiver on an output that is off is offered by its name");
  const auto output = SOUND_DISPLAYS::OutputOfChoice(list[0].value);
  expect(output && output->first == "/dev/dri/card1" && output->second == "HDMI-A-1", "... and stands for that output");
  expect(!SOUND_DISPLAYS::OutputOfChoice("ALSA:hdmi:CARD=NVidia,DEV=1") && !SOUND_DISPLAYS::OutputOfChoice("") &&
             !SOUND_DISPLAYS::OutputOfChoice("Default"),
         "a sound output stands for itself");
  const auto broken = SOUND_DISPLAYS::OutputOfChoice("HADES-LIGHT:/dev/dri/card1");
  expect(broken && broken->second.empty(), "half a value is of no output, and of no sound output");

  expect(EntriesFor({picture}, {PROJECTOR}).empty(), "one display: nothing is added");
  SoundDisplay d = denon;
  d.lit = true;
  expect(EntriesFor({picture, d}, {DENON}).empty(), "one that is on is listed by its sound output");
  d = denon;
  d.connected = false;
  expect(EntriesFor({picture, d}, {}).empty(), "nothing connected");
  d = denon;
  d.audio = false;
  expect(EntriesFor({picture, d}, {}).empty(), "a monitor without sound by its EDID is not offered");
  d = denon;
  d.canLight = false;
  expect(EntriesFor({picture, d}, {}).empty(), "one that cannot be turned on while Kodi runs is not offered");
  d = denon;
  d.identity = {};
  expect(EntriesFor({picture, d}, {}).empty(), "one whose EDID says nothing is not offered");
  d = denon;
  d.picture = true;
  expect(EntriesFor({picture, d}, {}).empty(), "the output with the picture is not turned on for its sound");
  expect(EntriesFor({picture, denon}, {PROJECTOR, DENON}).empty(),
         "one that went off a moment ago and is listed still is not there twice");

  const SoundDisplay lg1 = On("HDMI-A-1", LG, false), lg2 = On("HDMI-A-2", LG, false);
  list = EntriesFor({picture, lg1, lg2}, {});
  expect(list.size() == 2 && list[0].name == "LG TV SSCR2, HDMI (HDMI-A-1)" && list[1].name == "LG TV SSCR2, HDMI (HDMI-A-2)",
         "two TVs of one model: told apart by their outputs");
  SoundDisplay other = lg2;
  other.node = "/dev/dri/card0";
  other.output = lg1.output;
  list = EntriesFor({picture, lg1, other}, {});
  expect(list.size() == 2 && list[0].name == "LG TV SSCR2, HDMI (card1 HDMI-A-1)" &&
             list[1].name == "LG TV SSCR2, HDMI (card0 HDMI-A-1)",
         "... and by their graphics cards");
  SoundDisplay lit = lg1;
  lit.lit = true;
  list = EntriesFor({picture, lit, lg2}, {LG});
  expect(list.size() == 1 && list[0].value == ChoiceOf(lg2), "... of which one is on: the other one is offered");
  list = EntriesFor({picture, lit, lg2}, {LG, LG});
  expect(list.empty(), "... or was a moment ago");
  d = On("DP-2", Who(0x1e6d, 9, ""), false);
  list = EntriesFor({picture, d}, {});
  expect(list.size() == 1 && list[0].name == d.identity.MakerLetters() + ", DisplayPort", "one without a name: its maker");

  expect(Describe(denon) == "/dev/dri/card1 HDMI-A-1: " + DENON.Describe() + ", takes sound, off", "a line of the log");
  d = On("HDMI-A-3", {}, false);
  d.connected = false;
  expect(Describe(d) == "/dev/dri/card1 HDMI-A-3: the driver sees nothing connected", "... of an empty one");
  d = denon;
  d.audio = false;
  d.lit = true;
  d.why = "as Kodi found it";
  expect(Describe(d) == "/dev/dri/card1 HDMI-A-1: " + DENON.Describe() + ", takes no sound by its EDID, on (as Kodi found it)",
         "... of one that says why");
}

SoundRequest Ask(const SoundDisplay& display, bool passthrough = false)
{
  SoundRequest r;
  r.node = display.node;
  r.output = display.output;
  r.identity = display.identity;
  r.passthrough = passthrough;
  return r;
}

void Asking()
{
  const SoundDisplay denon = On("HDMI-A-1", DENON, false), lg = On("HDMI-A-2", LG, false);
  expect(CSoundDisplays::Set({denon, lg}) && !CSoundDisplays::Set({denon, lg}) && CSoundDisplays::Get().size() == 2,
         "a list is new once");
  const uint64_t a = CSoundDisplays::Ask(Ask(denon));
  expect(CSoundDisplays::Waits(a) && CSoundDisplays::LastAsked() == a, "asked for");
  const uint64_t b = CSoundDisplays::Ask(Ask(denon, true));
  expect(CSoundDisplays::Waits(a) && CSoundDisplays::Waits(b) && CSoundDisplays::Asked().size() == 2,
         "one for each of the two settings");
  const uint64_t c = CSoundDisplays::Ask(Ask(lg));
  expect(!CSoundDisplays::Waits(a) && CSoundDisplays::Waits(b) && CSoundDisplays::Waits(c), "the last choice of each counts");
  CSoundDisplays::Forget(false);
  expect(!CSoundDisplays::Waits(c) && CSoundDisplays::Waits(b), "something else was chosen there");
  expect(CSoundDisplays::End(b) && !CSoundDisplays::End(b) && CSoundDisplays::Asked().empty(), "it ends once");
}

drmModeModeInfo Mode(int width, int height, int hz, uint32_t khz, uint32_t type = 0)
{
  drmModeModeInfo m{};
  m.hdisplay = static_cast<uint16_t>(width);
  m.vdisplay = static_cast<uint16_t>(height);
  m.vrefresh = static_cast<uint32_t>(hz);
  m.clock = khz;
  m.type = type;
  return m;
}
std::string Order(const std::vector<drmModeModeInfo>& modes)
{
  std::string s;
  for (const auto& m : SOUND_LIGHT::ModesFor(modes))
    s += std::to_string(m.hdisplay) + "x" + std::to_string(m.vdisplay) + "@" + std::to_string(m.vrefresh) + " ";
  return s;
}

void Modes()
{
  const auto uhd = Mode(3840, 2160, 60, 594000, DRM_MODE_TYPE_PREFERRED);
  const auto fhd50 = Mode(1920, 1080, 50, 148500), fhd60 = Mode(1920, 1080, 60, 148500), fhd24 = Mode(1920, 1080, 24, 74250);
  const auto hd = Mode(1280, 720, 60, 74250), sd = Mode(720, 480, 60, 27000);
  expect(Order({uhd, fhd24, fhd50, fhd60, hd, sd}) == "1920x1080@60 1280x720@60 3840x2160@60 ", "1080p, 720p, its own");
  expect(Order({uhd, fhd24, fhd50}) == "1920x1080@50 3840x2160@60 ", "1080p at 50 Hz where there is no 60");
  expect(Order({fhd24}) == "1920x1080@24 ", "... at 24 Hz where there is nothing else");
  expect(Order({Mode(1920, 1080, 60, 148352, DRM_MODE_TYPE_PREFERRED), fhd60}) == "1920x1080@60 ", "each once");
  expect(Order({sd}) == "720x480@60 ", "a display with one mode: that one");
  expect(Order({Mode(1920, 1080, 30, 60000), hd, sd}) == "1280x720@60 ", "too slow a clock for some of the formats: not that one");
  expect(Order({Mode(1920, 1080, 30, 60000), sd}) == "1920x1080@30 ", "... but where nothing is left");
  expect(Order({}).empty(), "none at all");
}

void Jobs()
{
  using Do = CJob::Do;
  CJob j;
  expect(j.Next({0, true, false, true}) == Do::NOTHING && j.Next({5, true, true, false}) == Do::TELL_FILM &&
             j.Next({6, true, true, false}) == Do::NOTHING,
         "it waits for the card, and for the film, which is said once");
  expect(j.Next({7, true, false, false}) == Do::LIGHT && j.Next({8, true, false, false}) == Do::NOTHING, "then it is asked for, once");
  expect(j.Next({9, false, false, false}) == Do::NOTHING, "nothing is decided while the driver is on it");
  j.Lit(1000);
  expect(j.Next({2499, true, false, false}) == Do::NOTHING && j.Next({2500, true, false, false}) == Do::LOOK &&
             j.Next({2600, true, false, false}) == Do::NOTHING && j.Next({5000, true, false, false}) == Do::LOOK &&
             j.Next({10999, true, false, false}) == Do::NOTHING,
         "its sound output is looked for twice");
  expect(j.Next({11000, true, false, false}) == Do::GIVE_UP, "... and ten seconds are enough");
  CJob k;
  expect(k.Next({0, false, true, true}) == Do::END, "nobody wants it any more");
  CJob l;
  l.Next({0, true, false, false});
  l.Lit(10);
  expect(l.Next({20, false, false, false}) == Do::END, "its sound output is there");
}

// ---- the card and the rest of Kodi, played
struct World : CSoundLight::IHost
{
  std::vector<std::string> told;
  std::set<std::string> held;
  std::vector<std::string> let, lit, notLit;
  std::set<std::string> inUse; //!< its sound is in use, and its sound output is not there
  int looks{0}, fd{7};
  Device DeviceOf(const std::string&) override
  {
    Device d;
    d.fd = fd;
    d.first.connector = 60;
    d.needsPicture = true;
    return d;
  }
  void Hold(const std::string&, const std::string& output) override { held.insert(output); }
  void LetGo(const std::string&, const std::string& output) override
  {
    held.erase(output);
    let.push_back(output);
  }
  void Lit(const std::string&, const std::string& output, BlackPicture picture) override
  {
    lit.push_back(output + ":" + std::to_string(picture.fb));
  }
  void NotLit(const std::string&, const std::string& output, const std::string& why) override
  {
    notLit.push_back(output + ": " + why);
  }
  bool Missing(const std::string&, const std::string& output) override { return inUse.contains(output); }
  void Look() override { ++looks; }
  void Tell(Say what, const std::string& display) override
  {
    told.push_back((what == Say::TURNS_ON ? "on " : what == Say::AFTER_FILM ? "film " : "stays ") + display);
  }
};
std::string g_refuses;
std::vector<std::string> g_asked;
std::thread::id g_askedOn;
int g_fd = 0;
uint32_t g_first = 0;
bool g_needs = false;
std::atomic<bool> g_slow{false};

void Until(CSoundLight& light, CSoundLight::Facts& f)
{
  while (light.Asks())
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    light.Tick(f);
  }
}
using Lines = std::vector<std::string>;

void Lighting()
{
  const SoundDisplay picture = On("DP-1", PROJECTOR, true, true);
  SoundDisplay denon = On("HDMI-A-1", DENON, false);
  CSoundDisplays::Set({picture, denon});
  {
    World w;
    CSoundLight light(w);
    CSoundLight::Facts f;
    light.Tick(f);
    expect(g_asked.empty() && w.told.empty() && w.held.empty(), "nothing chosen: nothing happens");
    const uint64_t n = CSoundDisplays::Ask(Ask(denon));
    f.busy = true;
    light.Tick(f);
    expect(g_asked.empty(), "a card that is on its way to something else is waited for");
    f.busy = false;
    g_slow = true;
    light.Tick(f);
    expect(light.Asks() && w.held.contains("HDMI-A-1") && w.told == Lines{"on DENON-AVR"},
           "chosen: it is held from before it is on, and said by its name");
    f.now = 60000;
    light.Tick(f);
    expect(light.Asks() && CSoundDisplays::Waits(n) && w.lit.empty(), "Kodi goes on while the driver takes its time");
    g_slow = false;
    Until(light, f);
    expect(g_asked == Lines{"HDMI-A-1"} && g_fd == 7 && g_first == 60 && g_needs, "the driver is asked, with what is Kodi's own");
    expect(g_askedOn != std::this_thread::get_id(), "... not on Kodi's thread");
    expect(w.lit == Lines{"HDMI-A-1:77"} && CSoundDisplays::Waits(n) && w.let.empty(), "it is on, and waits for its sound output");
    f.now += 1400;
    light.Tick(f);
    expect(w.looks == 0, "the audio engine finds it by itself");
    f.now += 200;
    light.Tick(f);
    expect(w.looks == 1, "... or is told to look");
    CSoundDisplays::End(n); // (CActiveAE::TakeLitOutputs())
    light.Tick(f);
    f.now += 4900;
    light.Tick(f);
    expect(w.let.empty() && w.held.contains("HDMI-A-1"), "the sound is there: the output is held until that is known");
    f.now += 200;
    light.Tick(f);
    expect(w.let == Lines{"HDMI-A-1"} && w.told.size() == 1 && w.notLit.empty(), "... and then is of the sound in use");
  }
  {
    World w;
    CSoundLight light(w);
    CSoundLight::Facts f;
    g_asked.clear();
    g_refuses = "the driver refused it: No space left on device";
    const uint64_t n = CSoundDisplays::Ask(Ask(denon));
    light.Tick(f);
    Until(light, f);
    expect(w.told == Lines{"on DENON-AVR", "stays DENON-AVR"} && !CSoundDisplays::Waits(n) && w.held.empty() && w.lit.empty(),
           "refused: it is said, and nothing waits for it");
    g_refuses.clear();
    // (chosen again: asked again)
    CSoundDisplays::Ask(Ask(denon));
    light.Tick(f);
    Until(light, f);
    expect(g_asked.size() == 2 && w.lit.size() == 1, "chosen again: asked again");
    f.now = 10100;
    light.Tick(f);
    expect(CSoundDisplays::Asked().empty() && w.told.back() == "stays DENON-AVR", "no sound output comes: it is said");
    f.now += SOUND_LIGHT::STAYS;
    light.Tick(f);
    expect(w.held.empty(), "... and it goes off again");
  }
  {
    World w;
    CSoundLight light(w);
    CSoundLight::Facts f;
    f.film = true;
    g_asked.clear();
    CSoundDisplays::Ask(Ask(denon));
    light.Tick(f);
    light.Tick(f);
    expect(g_asked.empty() && w.told == Lines{"film DENON-AVR"} && w.held.empty(), "a film in Dolby Vision is not touched, and it is said");
    CSoundDisplays::Forget(false);
    light.Tick(f);
    f.film = false;
    light.Tick(f);
    expect(g_asked.empty() && w.told.size() == 1, "something else is chosen meanwhile: it stays off");
  }
  {
    // the audio and the passthrough setting, one after the other; and the one that is on already
    World w;
    CSoundLight light(w);
    CSoundLight::Facts f;
    g_asked.clear();
    const uint64_t a = CSoundDisplays::Ask(Ask(denon));
    light.Tick(f);
    const uint64_t b = CSoundDisplays::Ask(Ask(denon, true));
    light.Tick(f);
    expect(g_asked.size() <= 1, "one request to the driver at a time");
    Until(light, f);
    denon.lit = true;
    CSoundDisplays::Set({picture, denon});
    light.Tick(f);
    expect(g_asked.size() == 1 && w.told.size() == 1 && CSoundDisplays::Waits(b), "it is on: the other setting asks the driver nothing");
    CSoundDisplays::End(a);
    light.Tick(f);
    f.now += SOUND_LIGHT::STAYS + 1;
    light.Tick(f);
    expect(w.let.empty() && w.held.contains("HDMI-A-1"), "... and it stays on while that one waits");
    CSoundDisplays::End(b);
    light.Tick(f);
    f.now += SOUND_LIGHT::STAYS + 1;
    light.Tick(f);
    expect(w.let.size() == 1, "... and no longer");
    denon.lit = false;
    CSoundDisplays::Set({picture, denon});
  }
  {
    // it came on with something else since the list was made: with the second screen, or the picture
    World w;
    CSoundLight light(w);
    CSoundLight::Facts f;
    g_asked.clear();
    CSoundDisplays::Ask(Ask(denon));
    denon.lit = true;
    CSoundDisplays::Set({picture, denon});
    light.Tick(f);
    Until(light, f);
    expect(g_asked.empty() && w.told.empty() && w.held.contains("HDMI-A-1"), "one that is on is only held on");
    CSoundDisplays::Forget(false);
    denon.lit = false;
    CSoundDisplays::Set({picture, denon});
  }
  {
    // the sound in use is of an output that is off: a receiver that was turned on later (issue #43)
    World w;
    CSoundLight light(w);
    CSoundLight::Facts f;
    g_asked.clear();
    w.inUse = {"HDMI-A-1"};
    CSoundDisplays::Set({picture});
    light.Bring("/dev/dri/card1", "HDMI-A-1");
    light.Bring("/dev/dri/card1", "HDMI-A-1");
    CSoundDisplays::Set({picture, denon}); // (its name is known a moment later)
    light.Tick(f);
    Until(light, f);
    expect(g_asked.size() == 1 && w.lit.size() == 1 && w.told.empty(), "it comes on by itself, once, and nothing is said");
    w.inUse.clear();
    light.Tick(f);
    f.now += SOUND_LIGHT::STAYS;
    light.Tick(f);
    expect(w.let.size() == 1 && w.looks == 0, "its sound is there");
    g_refuses = "the driver refused it: Invalid argument";
    w.inUse = {"HDMI-A-1"};
    light.Bring("/dev/dri/card1", "HDMI-A-1");
    light.Tick(f);
    Until(light, f);
    expect(w.notLit == Lines{"HDMI-A-1: " + g_refuses} && w.told.empty(), "refused: the way there was before is next");
    g_refuses.clear();
    w.fd = -1;
    g_asked.clear();
    light.Bring("/dev/dri/card1", "HDMI-A-1");
    light.Tick(f);
    Until(light, f);
    expect(g_asked.empty() && w.notLit.size() == 2, "a device that cannot be opened");
  }
  {
    // Kodi moves to another output: the request is done first, and what came of it is known
    World w;
    CSoundLight light(w);
    CSoundLight::Facts f;
    CSoundDisplays::Ask(Ask(denon));
    light.Tick(f);
    light.Wait(5);
    expect(!light.Asks() && w.lit.size() == 1, "waited for");
    CSoundDisplays::Forget(false);
    CSoundDisplays::Ask(Ask(denon));
    light.Tick(f);
  }
  expect(true, "and it ends with a request on its way");
}
} // namespace

namespace KODI::WINDOWING::GBM::SECOND_SCREEN
{
LitForSound LightForSound(int fd, const First& first, const std::string& output, bool needsPicture)
{
  for (int ms = 0; g_slow && ms < 2000; ++ms)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  g_asked.push_back(output);
  g_askedOn = std::this_thread::get_id();
  g_fd = fd;
  g_first = first.connector;
  g_needs = needsPicture;
  LitForSound lit;
  lit.why = g_refuses;
  if (lit.why.empty())
    lit.picture.fb = 77;
  return lit;
}
} // namespace KODI::WINDOWING::GBM::SECOND_SCREEN

int main()
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Offering();
  Asking();
  Modes();
  Jobs();
  Lighting();
  if (g_failed)
    printf("FAILED (%d of %d)\n", g_failed, g_checks);
  else
    printf("PASSED\n");
  return g_failed ? 1 : 0;
}
