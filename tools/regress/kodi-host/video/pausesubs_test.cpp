// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// pausesubs_test.cpp (2.0): subtitles turned off or on, moved in time or another track chosen while the video is
// paused, shown in the pause (OverlaySelection.h). A model of the player as CVideoPlayerVideo and CRenderManager have
// it: pictures of 24 a second decoded three ahead of the one on screen, each picking its overlays when it is decoded
// (ProcessOverlays(): CleanUp() and PickOverlays(), with Kodi's DVDOverlayContainer.cpp made by pausesubs_gen.py, then
// Shown()), and, while the clock stands, the pictures held for the screen picking again where the choice or the
// overlays changed (RefreshHeldOverlays(): PicksAgain(), PickAgain()). What each picture draws must be:
//  - picked as it is decoded: the same overlays at the same times as Kodi's loop before (forced or not, subtitles
//    hidden or shown, delays of both signs, groups with forced and other overlays, a line of a subtitle file on the
//    time of a title, a line with no end until the next), at every picture of a sweep;
//  - paused on a picture whose line ends in the pictures queued after it (deleted from the container by their
//    CleanUp()): turned off, only the forced line; on again, the line back, in its place; resumed after it was turned
//    off, no line in the pictures queued before the change;
//  - a delay changed in the pause: the line of the new time, at the new time;
//  - another track in the pause (ClearSubtitles() and a line of the new one): its line only;
//  - a line that comes late for the picture on screen: drawn; the lines of later pictures read in the pause: no
//    picture drawn anew;
//  - the menus of a disc after the subtitles, and only the last one of them, also one that a button changed in the
//    pause;
//  - while it plays and a picture stays on screen (one a second, the only one of a track of music): the menu that a
//    button changed, opened or closed is on the picture on screen and on those queued after it at once
//    (StaysOnScreen(), PicksMenuAgain(), PickMenuAgain()), with the subtitles as they were picked;
//  - while a film plays: no picture picks again (a change shows from the next picture decoded, as before);
//  - the subtitles of a commentary (CDiscPip) while they are on: in the place of the film's, with the menus; with
//    subtitles hidden, nothing but the forced lines of the film; held through a seek, the one on screen until the next;
//    its window under everything, and in a pause a picture of it that was over is not kept.
// And the source of the tree: the player picks with the render manager's choice and hands the pick over; the render
// manager picks again only while the clock stands, before the overlays are prepared, only for the pictures still held
// in the same slot, replaces what they draw and lets the picks go with their slots; the container counts its changes
// and its generations (also a button of a DVD's menu drawn into another overlay).
// Built with -DOLD_RULE no picture picks again, as before, which must fail.
// Prints "ok:"/"FAIL:" lines, then "PAUSESUBS PASSED|FAILED (<n> failed)".
// (DVDOverlay.h as Kodi has it: an unused parameter)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlay.h"
#pragma GCC diagnostic pop
#include "cores/VideoPlayer/OverlaySelection.h"

#include <cstdio>
#include <deque>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace KODI::VIDEOPLAYER;

int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}

constexpr double S = DVD_TIME_BASE;
constexpr double FRAME = S / 24.0;

std::shared_ptr<CDVDOverlay> Line(double start, double stop, bool forced = false, bool menu = false)
{
  auto o = std::make_shared<CDVDOverlay>(DVDOVERLAY_TYPE_IMAGE);
  o->iPTSStartTime = start * S;
  o->iPTSStopTime = stop * S;
  o->bForced = forced;
  o->SetDiscMenu(menu);
  return o;
}

//! Kodi's loop before (CVideoPlayerVideo::ProcessOverlays()), for a container and a choice
ShownOverlays Before(CDVDOverlayContainer& c, double pts, double duration, bool on, double delay)
{
  const double matchPts{OverlayMatchTime(pts, duration)};
  VecOverlays overlays;
  std::unique_lock lock(c);
  for (const std::shared_ptr<CDVDOverlay>& o : *c.GetOverlays())
  {
    if (!o->bForced && !on)
      continue;
    const double matchTime{o->bForced ? matchPts : matchPts - delay};
    if (OverlayShownAt(o->iPTSStartTime, o->iPTSStopTime, c.TimeFor(*o, matchTime)))
    {
      if (o->IsOverlayType(DVDOVERLAY_TYPE_GROUP))
        overlays.insert(overlays.end(), static_cast<CDVDOverlayGroup&>(*o).m_overlays.begin(),
                        static_cast<CDVDOverlayGroup&>(*o).m_overlays.end());
      else
        overlays.push_back(o);
    }
  }
  ShownOverlays shown;
  for (const std::shared_ptr<CDVDOverlay>& o : overlays)
    shown.emplace_back(o, o->bForced ? pts : pts - delay);
  return shown;
}

//! The render manager's choice (SetSubtitlesShown(), SetSubtitleDelay(), read in the source below)
struct Choice
{
  SubtitleChoice now;
  void Shown(bool on)
  {
    if (now.on != on)
    {
      now.on = on;
      ++now.stamp;
    }
  }
  void Delay(double delay)
  {
    if (now.delay != delay)
    {
      now.delay = delay;
      ++now.stamp;
    }
  }
};

struct Picture
{
  double pts;
  OverlayPick pick;
  ShownOverlays drawn;
};

struct Player
{
  CDVDOverlayContainer container;
  Choice choice;
  std::deque<Picture> held; //!< the picture on screen, then those queued after it
  double next{0.0}; //!< the time of the next picture decoded
  double every{FRAME}; //!< from one picture to the next
  size_t depth{4}; //!< the pictures held, the one on screen and those queued
  double clock{0.0}; //!< the player's, while it plays
  bool paused{false};
  int redrawn{0}; //!< pictures drawn anew by picking again

  //! ProcessOverlays() and AddVideoPicture() (the player in sync)
  void Decode()
  {
    const double pts{next};
    next += every;
    const SubtitleChoice c{choice.now};
    container.CleanUp(OverlayMatchTime(pts, FRAME) - c.delay);
    OverlayPick pick{PickOverlays(container, pts, FRAME, c)};
    ShownOverlays drawn{Shown(pick)};
    held.push_back({pts, std::move(pick), std::move(drawn)});
  }
  void Fill()
  {
    while (held.size() < depth)
      Decode();
  }
  //! the next picture on screen, and one more decoded
  void Present()
  {
    held.pop_front();
    Fill();
  }
  //! RefreshHeldOverlays(), before the overlays are prepared for the screen
  void Refresh()
  {
#ifndef OLD_RULE
    const std::optional<double> following{held.size() > 1 ? std::optional<double>(held[1].pts) : std::nullopt};
    if (!paused && !StaysOnScreen(held.front().pick.pts, following, clock))
      return;
    const SubtitleChoice c{choice.now};
    const uint64_t changes{container.Changes()};
    for (Picture& p : held)
    {
      if (!(paused ? PicksAgain(p.pick, c, changes) : PicksMenuAgain(p.pick, changes)))
        continue;
      p.pick = paused ? PickAgain(container, p.pick, c) : PickMenuAgain(container, p.pick, clock);
      ShownOverlays drawn{Shown(p.pick)};
      if (drawn != p.drawn)
      {
        p.drawn = std::move(drawn);
        ++redrawn;
      }
    }
#endif
  }
  const ShownOverlays& OnScreen()
  {
    Refresh();
    return held.front().drawn;
  }
  bool Holds(const std::shared_ptr<CDVDOverlay>& o)
  {
    std::unique_lock lock(container);
    const VecOverlays& all{*container.GetOverlays()};
    return std::find(all.begin(), all.end(), o) != all.end();
  }
};

std::string Describe(const ShownOverlays& shown, const std::vector<std::pair<std::string, std::shared_ptr<CDVDOverlay>>>& names,
                     double pts)
{
  std::string s{"{"};
  for (const auto& [o, at] : shown)
  {
    std::string name{"?"};
    for (const auto& [n, known] : names)
      if (known == o)
        name = n;
    char t[64];
    std::snprintf(t, sizeof(t), "%s%s@%+.3f", s.size() > 1 ? " " : "", name.c_str(), (at - pts) / S);
    s += t;
  }
  return s + "}";
}

//! The lines of a film: a forced line F, line A that ends at 12 s, line B after it; paused on the picture of 11.875 s
//! (A on screen), the pictures of 11.917, 11.958 and 12.000 s queued after it: decoding the last one deleted A
struct Film
{
  Player p;
  std::shared_ptr<CDVDOverlay> F{Line(9.0, 20.0, true)};
  std::shared_ptr<CDVDOverlay> A{Line(10.0, 12.0)};
  std::shared_ptr<CDVDOverlay> B{Line(12.5, 14.0)};
  std::vector<std::pair<std::string, std::shared_ptr<CDVDOverlay>>> names{{"F", F}, {"A", A}, {"B", B}};

  explicit Film(bool pause = true)
  {
    p.choice.Shown(true);
    p.container.ProcessAndAddOverlayIfValid(F);
    p.container.ProcessAndAddOverlayIfValid(A);
    p.container.ProcessAndAddOverlayIfValid(B);
    p.Fill();
    while (p.held.front().pts < 285 * FRAME - 1.0)
      p.Present();
    p.paused = pause;
  }
  double Pts() const { return p.held.front().pts; }
  std::string Screen() { return Describe(p.OnScreen(), names, Pts()); }
  std::string At(size_t i) { return Describe(p.held[i].drawn, names, p.held[i].pts); }
  void Name(const std::string& n, const std::shared_ptr<CDVDOverlay>& o) { names.emplace_back(n, o); }
};

void Sweep()
{
  CDVDOverlayContainer c;
  const auto add = [&c](const std::shared_ptr<CDVDOverlay>& o) { c.ProcessAndAddOverlayIfValid(o); };
  add(Line(1.0, 3.0));
  add(Line(2.5, 4.0, true));
  auto g = std::make_shared<CDVDOverlayGroup>();
  g->iPTSStartTime = 3.0 * S;
  g->iPTSStopTime = 5.0 * S;
  g->m_overlays = {Line(3.0, 5.0, true), Line(3.0, 5.0)};
  add(g);
  auto h = std::make_shared<CDVDOverlayGroup>();
  h->iPTSStartTime = 4.0 * S;
  h->iPTSStopTime = 6.0 * S;
  h->bForced = true;
  h->m_overlays = {Line(4.0, 6.0), Line(4.0, 6.0, true)};
  add(h);
  auto file = Line(2.0, 4.0);
  file->ToFileTime(0.5 * S);
  add(file);
  add(Line(5.0, 0.0)); // no end until the next
  add(Line(7.0, 9.0));
  add(Line(0.0, 30.0, true, true)); // a menu of a disc
  c.SetTitleShift(0.3 * S);

  int pictures = 0;
  int differ = 0;
  for (const bool on : {false, true})
    for (const double delay : {0.0, 0.7 * S, -1.2 * S})
      for (const double duration : {FRAME, 0.0})
        for (double pts = 0.0; pts < 10.0 * S; pts += FRAME)
        {
          SubtitleChoice choice;
          choice.on = on;
          choice.delay = delay;
          ++pictures;
          if (Shown(PickOverlays(c, pts, duration, choice)) != Before(c, pts, duration, on, delay))
            ++differ;
        }
  check(differ == 0, "picked as it is decoded: what each picture draws is what Kodi's loop drew (" +
                         std::to_string(differ) + " of " + std::to_string(pictures) + " pictures differ)");
}

void Paused()
{
  {
    Film f;
    check(f.Screen() == "{F@+0.000 A@+0.000}" && !f.p.Holds(f.A) && f.At(3) == "{F@+0.000}",
          "the pause: the picture on screen draws A, which decoding the last picture queued deleted (" + f.Screen() +
              ", the last queued " + f.At(3) + ")");
    f.p.choice.Shown(false);
    check(f.Screen() == "{F@+0.000}", "turned off in the pause: only the forced line (" + f.Screen() + ")");
    f.p.choice.Shown(true);
    check(f.Screen() == "{F@+0.000 A@+0.000}", "on again in the pause: line A back, in its place (" + f.Screen() + ")");
  }
  {
    Film f;
    f.Screen();
    f.p.choice.Shown(false);
    f.Screen();
    f.p.paused = false;
    f.p.Present();
    const std::string next{f.Screen()};
    f.p.Present();
    check(next == "{F@+0.000}" && f.Screen() == "{F@+0.000}",
          "resumed after it was turned off: no line A in the pictures queued before (" + next + ", " + f.Screen() +
              ")");
  }
  {
    Film f;
    f.Screen();
    f.p.choice.Delay(-1.0 * S);
    check(f.Screen() == "{F@+0.000 B@+1.000}",
          "a delay changed in the pause: the line of the new time, at it (" + f.Screen() + ")");
  }
  {
    Film f;
    f.Screen();
    f.p.container.ClearSubtitles();
    auto n = Line(11.0, 13.0);
    f.Name("N", n);
    f.p.container.ProcessAndAddOverlayIfValid(n);
    check(f.Screen() == "{N@+0.000}", "another track in the pause: its line only (" + f.Screen() + ")");
  }
  {
    Film f;
    f.Screen();
    const int before{f.p.redrawn};
    f.p.container.ProcessAndAddOverlayIfValid(Line(20.0, 21.0));
    f.p.container.ProcessAndAddOverlayIfValid(Line(21.5, 23.0));
    f.Screen();
    const int ahead{f.p.redrawn - before};
    auto l = Line(11.5, 12.6);
    f.Name("L", l);
    f.p.container.ProcessAndAddOverlayIfValid(l);
    check(ahead == 0 && f.Screen() == "{F@+0.000 A@+0.000 L@+0.000}",
          "lines of later pictures read in the pause: no picture drawn anew (" + std::to_string(ahead) +
              "); a line late for the picture on screen: drawn (" + f.Screen() + ")");
  }
  {
    Film f(false);
    auto m = Line(0.0, 0.0, true, true);
    f.Name("M", m);
    f.p.container.ProcessAndAddOverlayIfValid(m);
    // (the menu reaches the pictures decoded after it: the pause comes four pictures on)
    for (int i = 0; i < 4; ++i)
      f.p.Present();
    f.p.paused = true;
    const std::string start{f.Screen()};
    auto l = Line(12.0, 12.6);
    f.Name("L", l);
    f.p.container.ProcessAndAddOverlayIfValid(l);
    check(start == "{F@+0.000 M@+0.000}" && f.Screen() == "{F@+0.000 L@+0.000 M@+0.000}",
          "the menus of a disc after the subtitles (" + start + ", then " + f.Screen() + ")");
  }
  {
    Film f(false);
    f.p.choice.Shown(false);
    const std::string now{f.Screen()};
    f.p.Present();
    const std::string queued{f.Screen()};
    f.p.Present();
    f.p.Present();
    f.p.Present();
    check(now == "{F@+0.000 A@+0.000}" && queued == "{F@+0.000 A@+0.000}" && f.Screen() == "{F@+0.000}" &&
              f.p.redrawn == 0,
          "while it plays: no picture picks again, the first decoded after the change shows it (" + now + ", " +
              queued + ", " + f.Screen() + ")");
  }
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
size_t Count(const std::string& text, const std::string& what)
{
  size_t n = 0;
  for (size_t i = text.find(what); i != std::string::npos; i = text.find(what, i + what.size()))
    ++n;
  return n;
}
std::string Body(const std::string& text, const std::string& head)
{
  const size_t i = text.find(head);
  if (i == std::string::npos)
    return "";
  const size_t open = text.find('{', i);
  int depth = 0;
  for (size_t j = open; j < text.size(); ++j)
  {
    if (text[j] == '{')
      ++depth;
    else if (text[j] == '}' && --depth == 0)
      return text.substr(i, j + 1 - i);
  }
  return "";
}

void Commentary()
{
  // the film: a forced line, a line and a menu; the commentary: two lines, the second one ends the first
  const auto F = Line(1.0, 30.0, true);
  const auto A = Line(1.0, 30.0);
  const auto M = Line(1.0, 30.0, true, true);
  const auto C = Line(9.0, 0.0);
  const auto D = Line(12.0, 14.0);
  const auto film = [&](CDVDOverlayContainer& c) {
    for (const auto& o : {F, A, M})
      c.ProcessAndAddOverlayIfValid(o);
  };
  std::vector<std::pair<std::string, std::shared_ptr<CDVDOverlay>>> names{
      {"F", F}, {"A", A}, {"M", M}, {"C", C}, {"D", D}};
  const auto at = [&names](CDVDOverlayContainer& c, double seconds, bool on = true) {
    const double pts{seconds * S};
    return Describe(Shown(PickOverlays(c, pts, FRAME, {on, 0.0, 1})), names, pts);
  };
  const auto all = std::string{"{F@+0.000 A@+0.000 M@+0.000}"};
  {
    CDVDOverlayContainer c;
    film(c);
    c.AddPipText(C);
    const std::string before{at(c, 10.0)};
    c.ShowPipText(true);
    const std::string none{at(c, 10.0)};
    c.AddPipText(C);
    c.AddPipText(D);
    check(before == all && none == "{M@+0.000}" && at(c, 8.0) == none && at(c, 10.0) == "{C@+0.000 M@+0.000}" &&
              at(c, 13.0) == "{D@+0.000 M@+0.000}" && at(c, 15.0) == none,
          "the commentary's subtitles in the place of the film's, one after another, with the menu (" + at(c, 10.0) +
              ", " + at(c, 13.0) + ")");
    check(at(c, 10.0, false) == "{F@+0.000 M@+0.000}",
          "subtitles hidden: the forced line of the film (" + at(c, 10.0, false) + ")");
    // a part of the title, whose time is two seconds less than the player's
    c.SetTitleShift(-2.0 * S);
    c.SetPipTextParts({{8.0 * S, 9.0 * S}, {11.0 * S, 12.0 * S}});
    const std::string parts{at(c, 10.5) + at(c, 11.5) + at(c, 13.5) + at(c, 14.5)};
    c.SetPipTextParts({});
    const std::string nowhere{at(c, 10.5)};
    c.SetPipTextParts({{0.0, 99.0 * S}});
    check(parts == "{C@+0.000 M@+0.000}" + all + "{D@+0.000 M@+0.000}" + all && nowhere == all,
          "where the commentary is not, the film has its own (" + parts + ")");
    c.HoldPipText(13.0 * S);
    const std::string held{at(c, 13.0) + at(c, 2.0) + at(c, 20.0)};
    const auto E = Line(3.0, 4.0);
    names.emplace_back("E", E);
    c.AddPipText(E);
    check(held == "{D@+0.000 M@+0.000}{D@+0.000 M@+0.000}{D@+0.000 M@+0.000}" && at(c, 2.0) == "{D@+0.000 M@+0.000}" &&
              at(c, 3.5) == "{E@+0.000 M@+0.000}" && at(c, 5.0) == none,
          "held: the one on screen, wherever the clock goes, until the next one begins (" + held + ", " + at(c, 3.5) +
              ")");
    c.FlushPipText();
    const std::string flushed{at(c, 3.5)};
    c.ShowPipText(false);
    check(flushed == none && at(c, 10.0) == all, "off: the film's again (" + at(c, 10.0) + ")");
  }
  {
    // in a pause on the picture of 11.875 s: A of the film was taken out by a later picture
    Film f;
    f.Screen();
    const auto T = Line(11.0, 12.6);
    f.Name("T", T);
    f.p.container.ShowPipText(true);
    f.p.container.AddPipText(T);
    const std::string on{f.Screen()};
    f.p.choice.Shown(false);
    const std::string hidden{f.Screen()};
    f.p.choice.Shown(true);
    const std::string again{f.Screen()};
    f.p.container.ShowPipText(false);
    check(on == "{T@+0.000}" && hidden == "{F@+0.000}" && again == on && f.Screen() == "{F@+0.000}",
          "turned on in the pause, hidden, shown and turned off (" + on + ", " + hidden + ", " + again + ", " +
              f.Screen() + ")");
  }
  {
    // hidden while it plays, and shown in a pause where a line of the film was taken out by a later picture
    Film f(false);
    const auto T = Line(11.0, 15.0);
    f.Name("T", T);
    f.p.container.ShowPipText(true);
    f.p.container.AddPipText(T);
    f.p.choice.Shown(false);
    while (f.p.held.front().pts < 333 * FRAME - 1.0)
      f.p.Present();
    f.p.paused = true;
    const std::string hidden{f.Screen()};
    f.p.choice.Shown(true);
    check(hidden == "{F@+0.000}" && !f.p.Holds(f.B) && f.Screen() == "{T@+0.000}",
          "shown in the pause: the commentary's and none of the film's (" + hidden + ", " + f.Screen() + ")");
  }
  {
    Film f;
    f.Screen();
    const auto window = [&f](const std::string& name, double from, double to) {
      auto o = std::make_shared<CDVDOverlay>(DVDOVERLAY_TYPE_PIP);
      o->iPTSStartTime = from * S;
      o->iPTSStopTime = to * S;
      o->bForced = true;
      f.Name(name, o);
      f.p.container.AddPip(o);
      return o;
    };
    window("W", 11.0, 12.5);
    const std::string first{f.Screen()};
    window("X", 11.8, 12.5);
    check(first == "{W@+0.000 F@+0.000 A@+0.000}" && f.Screen() == "{X@+0.000 F@+0.000 A@+0.000}",
          "its window under the subtitles, one picture of it at a time (" + first + ", " + f.Screen() + ")");
    f.p.container.HoldPip(11.9 * S);
    const std::string held{f.Screen()};
    f.p.paused = false;
    for (int i = 0; i < 20; ++i)
      f.p.Present();
    check(held == "{X@+0.000 F@+0.000}" && f.Screen() == "{X@+0.000 F@+0.000 B@+0.000}",
          "held: the last one stays (" + held + ", " + f.Screen() + ")");
  }
}

void PgsPlacement()
{
  namespace F = KODI::VIDEOPLAYER::SUBTITLE_FILE_TIME;
  constexpr double offset = 100000.0;
  constexpr double titleShift = 72000.0;
  constexpr double delay = 50000.0;
  constexpr double picture = 9978000.0;
  const auto put = [](CDVDOverlayContainer& c, bool external, bool forced) {
    auto group = std::make_shared<CDVDOverlayGroup>(external);
    group->iPTSStartTime = 10.0 * S - offset;
    group->iPTSStopTime = 12.0 * S - offset;
    group->bForced = forced;
    group->m_overlays.push_back(Line(10.0, 12.0, forced));
    group->ToFileTime(offset);
    c.ProcessAndAddOverlayIfValid(group);
    return group;
  };
  std::vector<F::Placement> reports;
  CDVDOverlayContainer c;
  c.SetTitleShift(titleShift);
  const auto group = put(c, true, false);
  const SubtitleChoice shown{true, delay, 1};
  const auto before = PickOverlays(c, picture, FRAME, shown);
  const auto withLog = PickOverlays(c, picture, FRAME, shown, &reports);
  check(before.candidates == withLog.candidates && Shown(before) == Shown(withLog),
        "external PGS selects and draws the same line with the diagnostic enabled");
  check(reports.size() == 1 && reports[0].cue == 10.0 * S &&
            reports[0].previous == 9950000.0 && reports[0].title == picture &&
            reports[0].title - reports[0].previous == 28000.0 && reports[0].picture == picture,
        "external PGS logs both placements on the same clock, 28 ms apart including the delay");
  reports.clear();
  PickOverlays(c, picture + FRAME, FRAME, shown, &reports);
  check(reports.empty(), "a PGS line is logged once, not on each picture");
  reports.clear();

  c.ClearFileLines();
  check(c.GetSubtitleSize() == 0, "a new read drops the PGS group");
  put(c, true, false);
  PickOverlays(c, picture, FRAME, {false, delay, 2}, &reports);
  check(reports.empty(), "a hidden PGS line is not reported as presented");
  PickOverlays(c, picture, FRAME, shown, &reports);
  check(reports.size() == 1, "after a new read or showing the subtitles the cue is reported");
  reports.clear();

  CDVDOverlayContainer forced;
  forced.SetTitleShift(titleShift);
  put(forced, true, true);
  PickOverlays(forced, 9928000.0, FRAME, {false, delay, 2}, &reports);
  check(reports.size() == 1 && reports[0].previous == 9900000.0 &&
            reports[0].title == 9928000.0,
        "a forced external PGS line uses both clocks without the subtitle delay");
  reports.clear();

  CDVDOverlayContainer other;
  other.SetTitleShift(titleShift);
  put(other, false, false);
  PickOverlays(other, picture, FRAME, shown, &reports);
  check(reports.empty(), "other subtitles do not produce external PGS placement messages");

  CDVDOverlayContainer noTitle;
  put(noTitle, true, false);
  PickOverlays(noTitle, picture, FRAME, shown, &reports);
  check(reports.empty(), "a PGS file without a title's clock does not produce the comparison");
}

//! The menu of a disc drawn anew: a group of its own that starts "now" (-1), as CDVDInputStreamBluray::OverlayFlush()
//! posts it; with no part where the menu closes
std::shared_ptr<CDVDOverlay> Menu(int parts, double start = -1.0 / S)
{
  auto group = std::make_shared<CDVDOverlayGroup>();
  group->bForced = true;
  group->iPTSStartTime = start * S;
  group->iPTSStopTime = 0.0;
  group->SetDiscMenu(true);
  for (int i = 0; i < parts; ++i)
    group->m_overlays.push_back(Line(start, 0.0, true, true));
  return group;
}

void HeldMenu()
{
  const auto draws = [](const Picture& p, const std::shared_ptr<CDVDOverlay>& menu, size_t others)
  {
    const auto& parts = static_cast<const CDVDOverlayGroup&>(*menu).m_overlays;
    if (p.drawn.size() != others + parts.size())
      return false;
    for (size_t i = 0; i < parts.size(); ++i)
      if (p.drawn[others + i].first != parts[i])
        return false;
    return true;
  };
  const auto all = [&](const Player& p, const std::shared_ptr<CDVDOverlay>& menu, size_t others)
  { return std::ranges::all_of(p.held, [&](const Picture& held) { return draws(held, menu, others); }); };

  // one picture a second, the menu on it and a forced line: a button, the menu closed, the menu open again
  for (const double every : {S, 3.0 * S})
  {
    Player p;
    p.every = every;
    p.container.ProcessAndAddOverlayIfValid(Line(0.0, 100.0, true));
    const auto first = Menu(2), second = Menu(2), closed = Menu(0), open = Menu(1);
    p.container.ProcessAndAddOverlayIfValid(first);
    p.Fill();
    p.clock = 0.1 * S;
    p.Refresh();
    bool ok = all(p, first, 1) && p.redrawn == 0;
    int shown = 0;
    for (const auto& menu : {second, closed, open})
    {
      p.container.ProcessAndAddOverlayIfValid(menu);
      p.OnScreen();
      shown += all(p, menu, 1);
    }
    ok = ok && shown == 3 && p.redrawn == 3 * 4;
    p.Present();
    p.clock = every + 0.1 * S;
    p.OnScreen();
    check(ok && all(p, open, 1) && p.redrawn == 3 * 4,
          "a picture each " + std::to_string(static_cast<int>(every / S)) +
              " s: a button of the menu, its end and another one are on the picture on screen at once, with the line (" +
              std::to_string(shown) + " of 3)");
  }

  // the only picture of a track of music
  {
    Player p;
    p.depth = 1;
    const auto first = Menu(1), second = Menu(1);
    p.container.ProcessAndAddOverlayIfValid(first);
    p.Fill();
    p.container.ProcessAndAddOverlayIfValid(second);
    p.clock = 0.1 * S; // (the next picture of a film would still come)
    const bool before = draws((p.OnScreen(), p.held.front()), first, 0);
    p.clock = 0.2 * S;
    const bool after = draws((p.OnScreen(), p.held.front()), second, 0);
    // a menu made for a later time waits for it, and it is not on screen before
    const auto later = Menu(1, 60.0);
    p.container.ProcessAndAddOverlayIfValid(later);
    p.clock = 59.0 * S;
    const bool waits = draws((p.OnScreen(), p.held.front()), second, 0);
    p.container.ProcessAndAddOverlayIfValid(Line(0.0, 0.5)); // (any change of the container)
    p.clock = 60.0 * S;
    const bool comes = draws((p.OnScreen(), p.held.front()), later, 0);
    check(before && after && waits && comes,
          "the only picture of a track of music: the menu of now from 0.2 s on, one made for later at its time");
  }

  // subtitles that change while it plays stay as each picture picked them
  {
    Player p;
    p.every = S;
    p.choice.Shown(true);
    const auto line = Line(0.0, 100.0);
    p.container.ProcessAndAddOverlayIfValid(line);
    p.Fill();
    const auto menu = Menu(1);
    p.choice.Shown(false);
    p.container.ProcessAndAddOverlayIfValid(menu);
    p.OnScreen();
    check(all(p, menu, 1) && p.held.front().drawn.front().first == line,
          "a menu that opens leaves the subtitles of the pictures held as they were picked");
  }

  // a film: nothing is picked again, and the pictures decoded from then on have the menu
  {
    Player p;
    const auto first = Menu(1), second = Menu(1);
    p.container.ProcessAndAddOverlayIfValid(first);
    p.Fill();
    p.container.ProcessAndAddOverlayIfValid(second);
    bool ok = true;
    for (int i = 0; i < 4; ++i)
    {
      p.clock = p.held.front().pts;
      p.OnScreen();
      ok = ok && draws(p.held.front(), first, 0);
      p.Present();
    }
    p.OnScreen();
    check(ok && draws(p.held.front(), second, 0) && p.redrawn == 0, "a film: no picture picks the menu again");
  }

  // a pause: the last menu only, also where a button changed it or it closed
  {
    Player p;
    const auto first = Menu(2), second = Menu(2), closed = Menu(0);
    p.container.ProcessAndAddOverlayIfValid(first);
    p.Fill();
    p.paused = true;
    p.container.ProcessAndAddOverlayIfValid(second);
    p.OnScreen();
    const bool button = all(p, second, 0);
    p.container.ProcessAndAddOverlayIfValid(closed);
    p.OnScreen();
    check(button && all(p, closed, 0), "in a pause a button of the menu and its end leave nothing of the menu before");
  }
}

void Source()
{
  const std::string vpv{Read("xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp")};
  const std::string process{Body(vpv, "void CVideoPlayerVideo::ProcessOverlays(")};
  check(Count(process, "  const KODI::VIDEOPLAYER::SubtitleChoice choice{m_renderManager.SubtitleChoiceNow()};") == 1 &&
            Count(process, "    m_pOverlayContainer->CleanUp(matchPts - choice.delay);") == 1 &&
            Count(process, "  auto pick = KODI::VIDEOPLAYER::PickOverlays(\n"
                           "      *m_pOverlayContainer, pts, pSource->iDuration, choice,\n"
                           "      CServiceBroker::GetLogging().IsLogLevelLogged(LOGDEBUG) ? &pgsPlacements : nullptr);") == 1 &&
            Count(process, "  m_renderManager.AddOverlays(std::move(pick));") == 1 &&
            Count(process, "External PGS on Blu-ray: file cue") == 1 &&
            Count(process, "AddOverlay(") == 0,
        "the player picks with the render manager's choice and hands the pick over (ProcessOverlays())");
  check(Count(Body(vpv, "bool CVideoPlayerVideo::IsSubtitleEnabled("),
              "return m_renderManager.SubtitleChoiceNow().on;") == 1 &&
            Count(Body(vpv, "double CVideoPlayerVideo::GetSubtitleDelay("),
                  "return m_renderManager.SubtitleChoiceNow().delay;") == 1,
        "the player reports the same subtitle choice that the renderer uses");
  check(Count(Body(vpv, "void CVideoPlayerVideo::EnableSubtitle("), "  m_renderManager.SetSubtitlesShown(bEnable);") == 1 &&
            Count(Body(vpv, "void CVideoPlayerVideo::SetSubtitleDelay("),
                  "  m_renderManager.SetSubtitleDelay(delay); // (Hades: OverlaySelection.h)") == 1 &&
            Count(Body(vpv, "CVideoPlayerVideo::CVideoPlayerVideo("),
                  "  m_renderManager.SetOverlayContainer(m_pOverlayContainer);\n"
                  "  m_renderManager.SetSubtitlesShown(false);\n"
                  "  m_renderManager.SetSubtitleDelay(0.0);\n") == 1,
        "the player tells the render manager its overlays, whether subtitles are shown and their delay");

  const std::string rm{Read("xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp")};
  const std::string move{Body(rm, "void CRenderManager::FrameMove()")};
  const size_t refresh = move.find("  RefreshHeldOverlays();\n");
  const size_t prepare = move.find("  m_overlays.PrepareOverlays(m_presentsource);\n");
  check(refresh != std::string::npos && prepare != std::string::npos && refresh < prepare,
        "the render manager picks again before the overlays are prepared (FrameMove())");
  const std::string again{Body(rm, "void CRenderManager::RefreshHeldOverlays()")};
  check(Count(again, "  if (!container)\n    return;") == 1 &&
            Count(again, "  const bool paused{m_dvdClock.IsPaused()};\n") == 1 &&
            Count(again, "    if (!paused)\n    {\n"
                         "      // (the one on screen is the first of them, if there is one)\n"
                         "      if (held.size() == m_queued.size() || !m_Queue[held.front()].overlays.valid)\n"
                         "        return;\n"
                         "      const std::optional<double> next{\n"
                         "          m_queued.empty() ? std::nullopt : "
                         "std::optional<double>(m_Queue[m_queued.front()].pts)};\n"
                         "      if (!KODI::VIDEOPLAYER::StaysOnScreen(m_Queue[held.front()].overlays.pts, next, now))\n"
                         "        return;\n    }\n") == 1 &&
            Count(again, "      if (paused ? KODI::VIDEOPLAYER::PicksAgain(m_Queue[idx].overlays, choice, changes)\n"
                         "                 : KODI::VIDEOPLAYER::PicksMenuAgain(m_Queue[idx].overlays, changes))\n") == 1 &&
            Count(again, "    held.pick = paused ? KODI::VIDEOPLAYER::PickAgain(*container, held.pick, choice)\n"
                         "                       : KODI::VIDEOPLAYER::PickMenuAgain(*container, held.pick, now);\n") == 1 &&
            Count(again, "      if (std::find(stillHeld.begin(), stillHeld.end(), held.idx) == stillHeld.end() ||\n"
                         "          m_Queue[held.idx].serial != held.serial || !m_Queue[held.idx].overlays.valid)\n"
                         "        continue;") == 1 &&
            Count(again, "      if (m_overlays.SetOverlays(held.idx, KODI::VIDEOPLAYER::Shown(held.pick)))") == 1 &&
            Count(again, "  if (changed)\n    OVERLAY::MarkDirty();") == 1,
        "only while the clock stands, or the menu of a picture that stays, for the pictures still held in the same "
        "slot, what they draw replaced (RefreshHeldOverlays())");
  const std::string state{Body(Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp"), "void CVideoPlayer::UpdatePlayState(")};
  check(Count(state, "        if (!m_pInputStream->IsStreamType(DVDSTREAM_TYPE_BLURAY) || haveTimes ||\n"
                     "            state.dts == DVD_NOPTS_VALUE || pDisplayTime->GetTotalTime() <= 0)\n"
                     "          state.time = pDisplayTime->GetTime();\n") == 1,
        "the time in the menu of a Blu-ray is the one of the picture, as outside it (UpdatePlayState())");
  const std::string heldPictures{Body(rm, "std::vector<int> CRenderManager::HeldPictures() const")};
  check(Count(heldPictures, "  if (!in(m_free, m_presentsource) && !in(m_discard, m_presentsource) &&\n"
                            "      !in(m_queued, m_presentsource))\n    held.push_back(m_presentsource);") == 1 &&
            Count(heldPictures, "  held.insert(held.end(), m_queued.begin(), m_queued.end());") == 1,
        "the pictures held: the one on screen, not let go, and those queued (HeldPictures())");
  check(Count(Body(rm, "void CRenderManager::AddOverlays("), "    m_Queue[idx].overlays = std::move(pick);") == 1 &&
            Count(Body(rm, "void CRenderManager::SetSubtitlesShown("), "  ++m_subtitleChoice.stamp;") == 1 &&
            Count(Body(rm, "void CRenderManager::SetSubtitleDelay("), "  ++m_subtitleChoice.stamp;") == 1,
        "a pick kept with its picture, and each change of the choice numbered (AddOverlays(), SetSubtitles...())");
  check(Count(Body(rm, "void CRenderManager::FrameMove()"), "        m_Queue[*it].overlays = {}; // (Hades: OverlaySelection.h)") == 1 &&
            Count(Body(rm, "int CRenderManager::WaitForBuffer("),
                  "  m_Queue[m_free.front()].overlays = {}; // (Hades: OverlaySelection.h)") == 1 &&
            Count(Body(rm, "bool CRenderManager::AddVideoPicture("),
                  "  if (m.overlays.valid && m.overlays.pts != picture.pts)\n    m.overlays = {};") == 1 &&
            Count(Body(rm, "bool CRenderManager::Configure()"), "      present.overlays = {}; // (Hades: OverlaySelection.h)") == 1 &&
            Count(Body(rm, "bool CRenderManager::Flush("), "        present.overlays = {}; // (Hades: OverlaySelection.h)") == 1,
        "the picks let go with their slots (the slot let go, taken for the next picture, another picture, a new "
        "stream, a flush)");
  const std::string set{Body(Read("xbmc/cores/VideoPlayer/VideoRenderers/OverlayRenderer.cpp"), "bool CRenderer::SetOverlays(")};
  check(Count(set, "{ return e.overlay_dvd == o.first && e.pts == o.second; }))\n    return false;") == 1 &&
            Count(set, "  Release(buffer);") == 1 && Count(set, "    buffer.push_back(e);") == 1 &&
            Count(set, "  return true;") == 1,
        "what a picture draws replaced where it changed, and only then (CRenderer::SetOverlays())");

  const std::string cont{Read("xbmc/cores/VideoPlayer/DVDOverlayContainer.cpp")};
  check(Count(Body(cont, "void CDVDOverlayContainer::ProcessAndAddOverlayIfValid("), "  ++m_changes; // (Hades: Changes())") == 1 &&
            Count(Body(cont, "VecOverlays::iterator CDVDOverlayContainer::Remove("), "  ++m_changes; // (Hades: Changes())") == 1 &&
            Count(Body(cont, "void CDVDOverlayContainer::ClearFileLines()"), "  NewGeneration(); // (Hades)") == 1 &&
            Count(Body(cont, "void CDVDOverlayContainer::Flush()"), "  NewGeneration(); // (Hades)") == 1 &&
            Count(Body(cont, "void CDVDOverlayContainer::Clear()"), "  NewGeneration(); // (Hades)") == 1 &&
            Count(Body(cont, "void CDVDOverlayContainer::ClearSubtitles()"), "  NewGeneration(); // (Hades)") == 1 &&
            Count(Body(cont, "void CDVDOverlayContainer::UpdateOverlayInfo("),
                  "          (*it) = pOverlaySpu;\n          NewGeneration(); // (Hades: the button drawn anew in "
                  "another overlay)") == 1,
        "the container counts its changes and its generations (also a button of a DVD's menu in another overlay)");
}
} // namespace

int main()
{
  Sweep();
  Paused();
  HeldMenu();
  Commentary();
  PgsPlacement();
  Source();
  if (failures)
    std::printf("PAUSESUBS FAILED (%d failed)\n", failures);
  else
    std::printf("PAUSESUBS PASSED\n");
  return failures ? 1 : 0;
}
