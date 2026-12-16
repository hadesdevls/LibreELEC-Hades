// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// keptposition_test.cpp (2.0): "Keep subtitles where you move them" (subtitles.hadeskeepposition, off by default):
// SubtitleKeptPosition.h of the tree under test, on a model of what OVERLAY::CRenderer does with it (the position Kodi
// gives subtitles in ResetSubtitlePosition(), given to the player and given back, a move of the user as
// CPlayerController makes it, the calibration line that Manual with "save" sets, a flush at a seek, the save when the
// playback stops). keptposition_src.py checks that the renderer, the settings and the strings are as this model.
//  - off: the position is Kodi's at each video, seek and display mode, as before, and nothing is kept or saved
//  - on, Bottom of screen: a move stays after a seek, in the next video, and in another display mode or a smaller view
//    by the same share of the height (to a pixel); saved once when the playback stops
//  - on, Manual: kept from the calibration line of each mode; "save" sets the line of the mode, as in Kodi, and keeps
//    nothing on top of it; a move after it is kept from the new line
//  - on, Bottom of video and the top: Kodi's position (the actions do not move subtitles there)
//  - the position given back by the player is not kept again (that would round the offset kept at each reset)
//  - turned on during a video: the next move is kept from Kodi's position of that video
//  - in the same display mode the position comes back to the pixel, for every position and every height up to 4320
// -DOLD_RULE keeps nothing, as Kodi, which must fail.
// Prints FAIL lines and "KEPTPOSITION PASSED" or "KEPTPOSITION FAILED (n)" last.
#include "cores/VideoPlayer/VideoRenderers/SubtitleKeptPosition.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>

namespace
{
namespace KEPT = KODI::SUBTITLES::KEPT_POSITION;

int failures = 0;

void check(bool ok, const std::string& what)
{
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

std::string N(long v)
{
  return std::to_string(v);
}

#ifdef OLD_RULE
// Kodi: the position worked out again is Kodi's, and a move is never kept
class Keeper
{
public:
  int Reset(int kodi, int, bool, int, int, int) { return kodi; }
  std::optional<int> Moved(int, bool, bool) { return std::nullopt; }
  void SetResetting(bool) {}
  void Clear() {}
  bool TakeSave() { return false; }
};
#else
using Keeper = KEPT::CKeeper;
#endif

// KODI::SUBTITLES::Align
enum class Align
{
  MANUAL = 0,
  BOTTOM_INSIDE = 1,
  BOTTOM_OUTSIDE = 2,
  TOP_INSIDE = 3,
  TOP_OUTSIDE = 4,
};

// a display mode: the height of the interface, its overscan and the calibration line of Manual (RESOLUTION_INFO)
struct Mode
{
  int height;
  int top;
  int bottom;
  int calibration;
};

// the settings: subtitles.hadeskeepposition, subtitles.hadeskeptposition, subtitles.align, subtitles.marginvertical
struct Settings
{
  bool keep = false;
  int kept = 0;
  Align align = Align::BOTTOM_OUTSIDE;
  float margin = 4.95f;
  int writes = 0; // of the offset kept
  int saves = 0; // of the settings to the file
  std::map<int, Mode> modes;
};

int MarginOf(int height, float perc)
{
  return static_cast<int>(static_cast<float>(height) / 100 * perc);
}

// OVERLAY::CRenderer, for the position of subtitles, in a display mode, with a view of the video this high
class Renderer
{
public:
  Renderer(Settings& settings, int mode, int view = 0) : m_s(settings), m_mode(mode), m_view(view) { Reset(); }

  int Position() const { return m_position; }

  // ResetSubtitlePosition(): Kodi's position, the kept move, given to the player, which gives it back
  void Reset()
  {
    const Mode& md = m_s.modes.at(m_mode);
    int pos;
    int height;
    if (m_s.align == Align::MANUAL)
    {
      m_margin = MarginOf(md.height, m_s.margin);
      pos = md.calibration - m_margin;
      height = md.height;
    }
    else
    {
      m_margin = MarginOf(View(), m_s.margin);
      pos = View() - m_margin + md.top;
      height = View();
    }
    m_kodi = pos;
    pos = m_keeper.Reset(pos, height, Keeps(), m_s.kept, md.top, Bottom());
    m_keeper.SetResetting(true);
    Set(pos, false);
    m_keeper.SetResetting(false);
  }

  // CPlayerController, ACTION_SUBTITLE_VSHIFT_UP and _DOWN: only in Manual and Bottom of screen
  void Move(int by, bool save = false)
  {
    if (m_s.align != Align::MANUAL && m_s.align != Align::BOTTOM_OUTSIDE)
      return;
    const Mode& md = m_s.modes.at(m_mode);
    int pos = m_position + by;
    if (pos < md.top)
      pos = md.top;
    if (pos > Bottom())
      pos = Bottom();
    Set(pos, save);
  }

  // SetSubtitleVerticalPosition(), and for "save" in Manual the line that UpdateSubtitlePosition() sets
  void Set(int value, bool save)
  {
    m_position = value;
    const bool saveManual = save && m_s.align == Align::MANUAL;
    if (saveManual)
      m_s.modes.at(m_mode).calibration = value + m_margin;
    const std::optional<int> kept = m_keeper.Moved(value, saveManual, Keeps());
    if (kept)
    {
      m_s.kept = *kept;
      ++m_s.writes;
    }
  }

  // Flush() (a seek, UnInit() at the end of a video): the position is worked out again before the next picture
  void Flush() { m_keeper.Clear(); }

  // a seek: a flush, and the position worked out again
  void Seek()
  {
    Flush();
    Reset();
  }

  // the display mode of the next video, set before its first picture
  void ModeOnly(int mode) { m_mode = mode; }

  // another display mode, or another view of the video (ObservableMessagePositionChanged, a view change)
  void ChangeMode(int mode, int view = 0)
  {
    m_mode = mode;
    m_view = view;
    Reset();
  }

  // UnInit(): the settings saved where a move was kept
  void Stop()
  {
    if (m_keeper.TakeSave())
      ++m_s.saves;
  }

  int Kodi() const { return m_kodi; }

private:
  int View() const { return m_view > 0 ? m_view : m_s.modes.at(m_mode).height; }

  bool Keeps() const
  {
    return m_s.keep && (m_s.align == Align::MANUAL || m_s.align == Align::BOTTOM_OUTSIDE);
  }

  int Bottom() const
  {
    const Mode& md = m_s.modes.at(m_mode);
    return m_s.align == Align::BOTTOM_OUTSIDE ? md.bottom + MarginOf(md.height, m_s.margin) : md.bottom;
  }

  Settings& m_s;
  int m_mode;
  int m_view;
  Keeper m_keeper;
  int m_position = 0;
  int m_kodi = 0;
  int m_margin = 0;
};

Settings Screens()
{
  Settings s;
  s.modes[1080] = {1080, 0, 1080, 1000};
  s.modes[2160] = {2160, 0, 2160, 2050};
  s.modes[720] = {720, 0, 720, 680};
  s.modes[1081] = {1080, 20, 1060, 990}; // 1080 lines with an overscan calibrated
  return s;
}

void Off()
{
  Settings s = Screens();
  {
    Renderer r(s, 1080);
    const int kodi = r.Position();
    check(kodi == 1080 - 53, "off: Kodi's position at 1080 lines is 1027 (found " + N(kodi) + ")");
    r.Move(-100);
    r.Move(-20);
    check(r.Position() == kodi - 120, "off: a move moves subtitles");
    r.Seek();
    check(r.Position() == kodi, "off: a seek puts them back where Kodi does, as before");
    r.Move(-100);
    r.ChangeMode(2160);
    check(r.Position() == 2160 - 106, "off: another display mode puts them back where Kodi does, as before");
    r.Stop();
  }
  {
    Renderer r(s, 1080);
    check(r.Position() == 1080 - 53, "off: the next video starts where Kodi puts them, as before");
    r.Stop();
  }
  check(s.kept == 0 && s.writes == 0 && s.saves == 0,
        "off: nothing kept, written or saved (kept " + N(s.kept) + ", written " + N(s.writes) + " times, saved " +
            N(s.saves) + " times)");
  s.align = Align::MANUAL;
  {
    Renderer r(s, 1080);
    r.Move(-50);
    r.Stop();
  }
  {
    Renderer r(s, 1080);
    check(r.Position() == 1000 - 53, "off, Manual: the next video at the calibration line, as before");
  }
  check(s.writes == 0 && s.saves == 0, "off, Manual: nothing written or saved");
  s.align = Align::BOTTOM_OUTSIDE;
  s.kept = -926;
  {
    Renderer r(s, 1080);
    check(r.Position() == 1080 - 53, "off: a move kept in the settings file is not used");
    r.Move(-10);
    r.Stop();
  }
  check(s.kept == -926 && s.writes == 0 && s.saves == 0, "off: nor changed");
}

void BottomOfScreen()
{
  Settings s = Screens();
  s.keep = true;
  int moved = 0;
  {
    Renderer r(s, 1080);
    const int kodi = r.Position();
    r.Move(-60);
    r.Move(-40);
    moved = r.Position();
    check(moved == kodi - 100, "on: a move moves subtitles");
    check(s.kept == -926, "on: kept as -926 ten-thousandths of 1080 lines (found " + N(s.kept) + ")");
    r.Seek();
    check(r.Position() == moved, "on: a seek leaves them where they were moved (found " + N(r.Position()) + ")");
    r.Stop();
  }
  check(s.saves == 1, "on: saved once when the playback stops (" + N(s.saves) + " times)");
  {
    Renderer r(s, 1080);
    check(r.Position() == moved, "on: the next video starts where they were moved (found " + N(r.Position()) + ")");
    r.ChangeMode(2160);
    check(r.Position() == r.Kodi() - 200,
          "on: at 2160 lines by the same share, 200 pixels (found " + N(r.Position() - r.Kodi()) + ")");
    r.ChangeMode(720);
    check(r.Position() == r.Kodi() - 67,
          "on: at 720 lines by the same share, 66.7 pixels (found " + N(r.Position() - r.Kodi()) + ")");
    check(s.kept == -926, "on: the position given back by the player is not kept again: still -926 in a 720-line "
                          "mode (found " + N(s.kept) + ")");
    r.ChangeMode(1080, 540);
    check(r.Position() == r.Kodi() - 50,
          "on: in a view of the video 540 lines high by the same share (found " + N(r.Position() - r.Kodi()) + ")");
    r.ChangeMode(1081);
    check(r.Position() == r.Kodi() - 100 && r.Kodi() == 1080 - 53 + 20,
          "on: with an overscan, from Kodi's position, which includes it (found " + N(r.Position()) + ")");
    r.Stop();
  }
  check(s.saves == 1, "on: a video without a move does not save the settings (" + N(s.saves) + " times)");
  {
    // the renderer of the player, for the next video: its mode set before its first picture, and a move then
    Renderer r(s, 1080);
    r.Stop();
    r.Flush();
    r.ModeOnly(2160);
    r.Move(-10);
    check(s.kept == -926, "on: a move before the position of a video is worked out is not kept (found " + N(s.kept) +
                              ")");
    r.Reset();
    check(r.Position() == r.Kodi() - 200, "on: then by the same share (found " + N(r.Position() - r.Kodi()) + ")");
  }
  {
    Renderer r(s, 1080);
    r.Move(-5000);
    check(r.Position() == 0, "on: a move stops at the top of the screen, as in Kodi");
    r.Stop();
  }
  {
    Renderer r(s, 2160);
    check(r.Position() == 0, "on: kept at the top in another mode (found " + N(r.Position()) + ")");
    r.Move(5000);
    check(r.Position() == 2160 + 106, "on: a move stops under the bottom by the margin, as in Kodi");
  }
}

void Manual()
{
  Settings s = Screens();
  s.keep = true;
  s.align = Align::MANUAL;
  {
    Renderer r(s, 1080);
    check(r.Position() == 1000 - 53, "Manual: Kodi's position is the calibration line less the margin");
    r.Move(-50);
    check(s.kept == -463, "Manual: kept as -463 ten-thousandths (found " + N(s.kept) + ")");
    r.Stop();
  }
  {
    Renderer r(s, 1080);
    check(r.Position() == 1000 - 53 - 50, "Manual: the next video where they were moved (found " + N(r.Position()) + ")");
    r.ChangeMode(2160);
    check(r.Position() == 2050 - 106 - 100,
          "Manual: at 2160 lines from that mode's own line by the same share (found " + N(r.Position()) + ")");
    r.ChangeMode(1080);
    r.Move(-20, true);
    check(s.modes.at(1080).calibration == 1000 - 70 && s.kept == 0,
          "Manual, save: the line of the mode takes the position, as in Kodi, and nothing is kept on top of it (line " +
              N(s.modes.at(1080).calibration) + ", kept " + N(s.kept) + ")");
    r.Move(-10);
    check(s.kept == -93, "Manual: a move after a save is kept from the new line (found " + N(s.kept) + ")");
    r.Move(10);
    r.Stop();
  }
  {
    Renderer r(s, 1080);
    check(r.Position() == 930 - 53, "Manual: the next video at the line saved (found " + N(r.Position()) + ")");
    r.ChangeMode(2160);
    check(r.Position() == 2050 - 106, "Manual: another mode at its own line (found " + N(r.Position()) + ")");
  }
}

void OtherAlignments()
{
  for (Align a : {Align::BOTTOM_INSIDE, Align::TOP_INSIDE, Align::TOP_OUTSIDE})
  {
    Settings s = Screens();
    s.keep = true;
    s.kept = -926;
    s.align = a;
    Renderer r(s, 1080);
    check(r.Position() == 1080 - 53, "alignment " + N(static_cast<int>(a)) + ": Kodi's position, the move kept is not "
                                     "used where the actions do not move subtitles");
    r.Set(900, false);
    check(s.kept == -926 && s.writes == 0,
          "alignment " + N(static_cast<int>(a)) + ": a position given there is not kept");
  }
}

void TurnedOnDuringAVideo()
{
  Settings s = Screens();
  Renderer r(s, 1080);
  const int kodi = r.Position();
  r.Move(-30);
  s.keep = true; // (and the offset kept forgotten, CSubtitlesSettings::OnSettingChanged())
  s.kept = 0;
  r.Move(-30);
  check(s.kept == KEPT::Offset(kodi - 60, kodi, 1080),
        "turned on during a video: the next move kept from Kodi's position (found " + N(s.kept) + ")");
}

void RoundTrip()
{
  int wrong = 0;
  int cross = 0;
  for (int h : {480, 576, 720, 1080, 1440, 1600, 2160, 4320})
  {
    const int kodi = h - MarginOf(h, 4.95f);
    for (int v = 0; v <= h + MarginOf(h, 4.95f); ++v)
    {
      if (KEPT::Position(kodi, KEPT::Offset(v, kodi, h), h, 0, h + MarginOf(h, 4.95f)) != v)
        ++wrong;
      // in another height, within a pixel of the same share
      const int h2 = h == 1080 ? 2160 : 1080;
      const int kodi2 = h2 - MarginOf(h2, 4.95f);
      const double want = kodi2 + static_cast<double>(v - kodi) * h2 / h;
      const int got = KEPT::Position(kodi2, KEPT::Offset(v, kodi, h), h2, -100000, 100000);
      if (got < want - 1.0 || got > want + 1.0)
        ++cross;
    }
  }
  check(wrong == 0, "in the same mode every position comes back to the pixel, up to 4320 lines (" + N(wrong) + " not)");
  check(cross == 0, "in another mode within a pixel of the same share (" + N(cross) + " not)");
  check(KEPT::Offset(500, 0, 100) == KEPT::PARTS && KEPT::Offset(-500, 0, 100) == -KEPT::PARTS &&
            KEPT::Offset(10, 0, 0) == 0,
        "an offset kept is at most the whole height, and nothing on a height of nothing");
  check(KEPT::Position(100, -KEPT::PARTS, 1080, 0, 1133) == 0 &&
            KEPT::Position(1000, KEPT::PARTS, 1080, 0, 1133) == 1133 && KEPT::Position(5, 0, 1080, 10, 0) == 10,
        "a position is kept between the limits of the actions");
}
} // namespace

int main()
{
  Off();
  BottomOfScreen();
  Manual();
  OtherAlignments();
  TurnedOnDuringAVideo();
  RoundTrip();
  if (failures)
    std::printf("KEPTPOSITION FAILED (%d)\n", failures);
  else
    std::printf("KEPTPOSITION PASSED\n");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
