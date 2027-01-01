// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// stereolines_test: a 3D film that goes out with fewer lines than the display could have is said, and asked once
// (xbmc/windowing/gbm/StereoLines.{h,cpp}, as they are, with what stereolines_gen.py writes in the place of Kodi). Each
// case is a process of its own: what was asked is remembered until Kodi ends.
#include "windowing/gbm/StereoLines.h"
#include "stereolines_stub.h"

#include <chrono>
#include <cstdio>
#include <sys/wait.h>
#include <unistd.h>

using namespace KODI::WINDOWING::GBM::STEREO_LINES;
using namespace std::chrono_literals;

World& W()
{
  static World one;
  return one;
}

KODI::MESSAGING::HELPERS::DialogResponse KODI::MESSAGING::HELPERS::ShowYesNoDialogText(
    CVariant heading, CVariant text, CVariant no, CVariant yes, uint32_t closes)
{
  World& w = W();
  ++w.asked;
  w.heading = heading.text;
  w.text = text.text;
  w.no = no.text;
  w.yes = yes.text;
  w.closes = closes;
  w.closed = w.answer == 0;
  return w.answer > 0 ? DialogResponse::CHOICE_YES : DialogResponse::CHOICE_NO;
}

namespace
{
constexpr uint64_t DISPLAY = 0x0123456789abcdefULL;
const Lines SBS{true, 1920, 1080, 3840, 2160};
const std::string LINES = CSettings::SETTING_VIDEOSCREEN_HADES3DLINES;
const std::string OUTPUT = CSettings::SETTING_VIDEOSCREEN_HADES3DOUTPUT;
int g_failed = 0;

void Check(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    std::fflush(stdout);
    ++g_failed;
  }
}
//! the film goes out so, and whatever comes of it has ended
void Goes(const Lines& lines = SBS, uint64_t display = DISPLAY)
{
  GoesOut(lines, display);
  for (auto& job : W().jobs)
    job.join();
  W().jobs.clear();
}

void Pure()
{
  Check(EyeText(true, 1920, 1080) == "960x1080" && EyeText(false, 1920, 1080) == "1920x540" && EyeText(true, 3840, 2160) == "1920x2160",
        "what each eye has");
  const std::string one = WithDisplay("", DISPLAY);
  Check(one == "0123456789abcdef" && Stays(one, DISPLAY) && !Stays(one, DISPLAY + 1) && !Stays("", DISPLAY), "a display kept");
  Check(WithDisplay(one, 1) == one + ",0000000000000001" && WithDisplay(WithDisplay(one, 1), DISPLAY) == "0000000000000001," + one,
        "two of them, the last that was answered at the end");
  Check(DisplaysOf("x,,0123456789ABCDEF,0123456789abcdef0,;rm," + one + ",").size() == 1, "what is none is left out");
  std::string many;
  for (uint64_t i = 1; i <= MOST_DISPLAYS + 3; ++i)
    many = WithDisplay(many, i);
  Check(DisplaysOf(many).size() == MOST_DISPLAYS && !Stays(many, 3) && Stays(many, 4), "the oldest go");
}
void Keep()
{
  W().answer = 1;
  Goes();
  Check(W().asked == 1 && W().closes == 25000 && W().settings[OUTPUT] == "2" && W().settings[LINES].empty() && W().set == 1 && W().saves == 1,
        "keep: the setting, and the mode is chosen again");
  Check(W().heading == "Switch the display to 3D (HDMI)" && W().yes == "Use 2160p" && W().no == "Stay at 1080p" &&
            W().text == "This display accepts 3D only up to 1080p. The film is sent that way and the display switches to 3D automatically, with "
                        "960x1080 for each eye.[CR]At 2160p, each eye would have 1920x2160. You would have to switch the display to 3D "
                        "yourself, with its remote control, at the start and at the end of each film.",
        "what is asked: " + W().text);
}
void Stay()
{
  W().answer = -1;
  Goes();
  Check(W().asked == 1 && !W().settings.count(OUTPUT) && Stays(W().settings[LINES], DISPLAY) && W().set == 0 && W().saves == 1,
        "stay: remembered for this display, and nothing else changes");
  Goes();
  Check(W().asked == 1, "... and it is not asked again");
  Goes(SBS, DISPLAY + 1);
  Check(W().asked == 2, "another display is, with no start in between");
}
void Known()
{
  W().settings[LINES] = WithDisplay("", DISPLAY);
  Goes();
  Check(W().asked == 0, "a display that stays is not asked again");
  W().answer = 1;
  Goes(SBS, DISPLAY + 1);
  Check(W().asked == 1, "another one is");
}
void NoAnswer()
{
  Goes();
  Goes();
  Check(W().asked == 1 && !W().settings.count(OUTPUT) && W().settings[LINES].empty() && W().set == 0 && W().saves == 0,
        "no answer: nothing changes, and it is not asked again until Kodi starts again");
}
void NoFilm()
{
  W().playing = false;
  Goes();
  Check(W().asked == 0, "no film: not asked");
  W().playing = true;
  W().mode = RenderStereoMode::MONO;
  Goes();
  Check(W().asked == 0, "nor a film that is shown in 2D by then");
  W().mode = RenderStereoMode::SPLIT_VERTICAL;
  Goes(SBS, 0);
  Check(W().asked == 0, "nor a display that is not known");
  Goes();
  Check(W().asked == 1, "the next one is");
}
void Another()
{
  W().open = true;
  Goes();
  Check(W().asked == 0, "another question is open: this one waits for the next film");
  W().open = false;
  Goes({false, 1280, 720, 3840, 2160});
  Check(W().asked == 1 && W().text.find("with 1280x360 for each eye.") != std::string::npos && W().text.find("3840x1080") != std::string::npos,
        "which has its own numbers: " + W().text);
}
void ProjectorOfHades()
{
  W().can = PROJECTOR::CanStereo::UNKNOWN;
  std::thread later([] { std::this_thread::sleep_for(6s); W().can = PROJECTOR::CanStereo::YES; });
  Goes();
  later.join();
  Check(W().asked == 1 && W().text.find("Hades would switch the projector to 3D over the network") != std::string::npos &&
            W().text.find("remote control") == std::string::npos,
        "a projector that Hades switches: waited for, and said so: " + W().text);
}
void ProjectorMute()
{
  W().can = PROJECTOR::CanStereo::UNKNOWN;
  const auto from = std::chrono::steady_clock::now();
  Goes();
  Check(W().asked == 1 && W().text.find("remote control") != std::string::npos && std::chrono::steady_clock::now() - from < 14s,
        "one that does not say whether it can: by hand, and not waited for any longer");
}
void Languages()
{
  for (const char* language : {"es_es", "es_ar", "es_mx"})
  {
    W().language = language;
    if (language[3] == 'a')
      W().can = PROJECTOR::CanStereo::YES;
    W().asked = 0;
    W().text.clear();
    W().playing = true;
    const pid_t child = fork();
    if (child == 0)
    {
      Goes();
      Check(W().asked == 1 && W().text.size() > 100 && W().text.find('{') == std::string::npos && W().yes == "Usar 2160p" &&
                W().no == "Seguir a 1080p",
            std::string(language) + ": " + W().text);
      _exit(g_failed);
    }
    int status = 0;
    waitpid(child, &status, 0);
    g_failed += WIFEXITED(status) ? WEXITSTATUS(status) : 1;
  }
}
void Ends()
{
  W().answer = 1;
  std::thread later([] { std::this_thread::sleep_for(1s); W().stopping = true; });
  Goes();
  later.join();
  Check(W().asked == 0 && W().set == 0, "Kodi ends meanwhile: nothing");
}
} // namespace

int main()
{
  int failed = 0;
  std::vector<pid_t> children;
  for (void (*one)() : {Pure, Keep, Stay, Known, NoAnswer, NoFilm, Another, ProjectorOfHades, ProjectorMute, Languages, Ends})
    if (const pid_t child = fork(); child == 0)
    {
      one();
      _exit(g_failed);
    }
    else
      children.push_back(child);
  for (const pid_t child : children)
  {
    int status = 0;
    waitpid(child, &status, 0);
    failed += WIFEXITED(status) ? WEXITSTATUS(status) : 1;
  }
  std::printf("%d failed\n", failed);
  return failed ? 1 : 0;
}
