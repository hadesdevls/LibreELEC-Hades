// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// pausesubs_test.cpp (2.0): subtitles turned off or on, moved in time or another track chosen while the video is
// paused, shown in the pause (OverlaySelection.h). A model of the player as CVideoPlayerVideo and CRenderManager have
// it: pictures of 24 a second decoded three ahead of the one on screen, each picking its overlays when it is decoded
// (ProcessOverlays(): CleanUp() and PickOverlays(), with Kodi's DVDOverlayContainer.cpp made by pausesubs_gen.py, then
// Shown()), and, while the clock stands, the pictures held for the screen picking again where the choice or the
// overlays changed (RefreshOverlaysInPause(): PicksAgain(), PickAgain()). What each picture draws must be:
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
//  - the menus of a disc after the subtitles;
//  - while it plays: no picture picks again (a change shows from the next picture decoded, as before).
// And the source of the tree: the player picks with the render manager's choice and hands the pick over; the render
// manager picks again only while the clock stands, before the overlays are prepared, only for the pictures still held
// in the same slot, replaces what they draw and lets the picks go with their slots; the container counts its changes
// and its generations (also a button of a DVD's menu drawn into another overlay).
// Built with -DOLD_RULE no picture picks again in a pause, as before, which must fail.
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
  bool paused{false};
  int redrawn{0}; //!< pictures drawn anew by picking again

  //! ProcessOverlays() and AddVideoPicture() (the player in sync)
  void Decode()
  {
    const double pts{next};
    next += FRAME;
    const SubtitleChoice c{choice.now};
    container.CleanUp(OverlayMatchTime(pts, FRAME) - c.delay);
    OverlayPick pick{PickOverlays(container, pts, FRAME, c)};
    ShownOverlays drawn{Shown(pick)};
    held.push_back({pts, std::move(pick), std::move(drawn)});
  }
  void Fill()
  {
    while (held.size() < 4)
      Decode();
  }
  //! the next picture on screen, and one more decoded
  void Present()
  {
    held.pop_front();
    Fill();
  }
  //! RefreshOverlaysInPause(), before the overlays are prepared for the screen
  void Refresh()
  {
#ifndef OLD_RULE
    if (!paused)
      return;
    const SubtitleChoice c{choice.now};
    const uint64_t changes{container.Changes()};
    for (Picture& p : held)
    {
      if (!PicksAgain(p.pick, c, changes))
        continue;
      p.pick = PickAgain(container, p.pick, c);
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
  check(Count(Body(vpv, "void CVideoPlayerVideo::EnableSubtitle("), "  m_renderManager.SetSubtitlesShown(bEnable);") == 1 &&
            Count(Body(vpv, "void CVideoPlayerVideo::SetSubtitleDelay("),
                  "  m_renderManager.SetSubtitleDelay(delay); // (Hades: OverlaySelection.h)") == 1 &&
            Count(Body(vpv, "CVideoPlayerVideo::CVideoPlayerVideo("),
                  "  m_renderManager.SetOverlayContainer(m_pOverlayContainer);\n"
                  "  m_renderManager.SetSubtitlesShown(m_bRenderSubs);\n"
                  "  m_renderManager.SetSubtitleDelay(m_iSubtitleDelay);\n") == 1,
        "the player tells the render manager its overlays, whether subtitles are shown and their delay");

  const std::string rm{Read("xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp")};
  const std::string move{Body(rm, "void CRenderManager::FrameMove()")};
  const size_t refresh = move.find("  RefreshOverlaysInPause();\n");
  const size_t prepare = move.find("  m_overlays.PrepareOverlays(m_presentsource);\n");
  check(refresh != std::string::npos && prepare != std::string::npos && refresh < prepare,
        "the render manager picks again before the overlays are prepared (FrameMove())");
  const std::string again{Body(rm, "void CRenderManager::RefreshOverlaysInPause()")};
  check(Count(again, "  if (!container || !m_dvdClock.IsPaused())\n    return;") == 1 &&
            Count(again, "KODI::VIDEOPLAYER::PicksAgain(m_Queue[idx].overlays, choice, changes)") == 1 &&
            Count(again, "    held.pick = KODI::VIDEOPLAYER::PickAgain(*container, held.pick, choice);") == 1 &&
            Count(again, "      if (std::find(stillHeld.begin(), stillHeld.end(), held.idx) == stillHeld.end() ||\n"
                         "          m_Queue[held.idx].serial != held.serial || !m_Queue[held.idx].overlays.valid)\n"
                         "        continue;") == 1 &&
            Count(again, "      if (m_overlays.SetOverlays(held.idx, KODI::VIDEOPLAYER::Shown(held.pick)))") == 1 &&
            Count(again, "  if (changed)\n    OVERLAY::MarkDirty();") == 1,
        "only while the clock stands, for the pictures still held in the same slot, what they draw replaced "
        "(RefreshOverlaysInPause())");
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
  PgsPlacement();
  Source();
  if (failures)
    std::printf("PAUSESUBS FAILED (%d failed)\n", failures);
  else
    std::printf("PAUSESUBS PASSED\n");
  return failures ? 1 : 0;
}
