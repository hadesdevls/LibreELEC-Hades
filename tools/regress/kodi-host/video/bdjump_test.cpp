// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// bdjump_test.cpp (3.1): what the player had queued when the program of a Blu-ray disc jumps
// (BlurayProgramJump.h), with the events in the order that libbluray 1.5.2 gives them, taken as
// CDVDInputStreamBluray takes them (a model of ReadDisc() and NextStream()). Then, in the source,
// that the input and the player use it so.
//  - a choice in a menu: within its playlist, behind a play item, in another playlist, the menu
//    called from the movie: let go, once
//  - a jump that an HDMV program makes on its own, a loop, a playlist read to its end: shown first
//  - a BD-J application that hears of what plays when the picture gets there: let go, not a loop
// Prints FAIL lines and "BD-JUMP PASSED" or "BD-JUMP FAILED (n)" last.
#include "cores/VideoPlayer/DVDInputStreams/BlurayProgramJump.h"

#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>

using KODI::VIDEOPLAYER::CBlurayProgramJump;
using namespace std::chrono_literals;

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

struct Disc
{
  CBlurayProgramJump jump;
  CBlurayProgramJump::Clock::time_point now{CBlurayProgramJump::Clock::time_point{} + 1h};
  bool withThePicture = false;
  int letGo = 0;

  void Look() { letGo += jump.LetGo(withThePicture, now) ? 1 : 0; }
  void After(std::chrono::milliseconds time) { now += time; }
  void Key() { jump.Asked(now); }
  void Data() { jump.Data(); }

  // A read with one event: a seek, a playlist or a play item is held for NextStream()
  void ReadEvent(uint32_t event)
  {
    jump.Event(event, now);
    Look();
  }
  // The rest of the queue, and the next stream opens
  void NextStream(std::initializer_list<uint32_t> events)
  {
    for (const uint32_t event : events)
      jump.Event(event, now);
    Look();
    jump.Opened();
  }
  // A read of the demuxer opened next, which holds on nothing
  void Opening(uint32_t event) { jump.Event(event, now); }

  int Taken() { return std::exchange(letGo, 0); }
};
} // namespace

int main()
{
  // A chapter picked in the menu of an HDMV title: the seek alone
  {
    Disc d;
    d.Data();
    d.Key();
    d.After(40ms);
    d.ReadEvent(BD_EVENT_SEEK);
    d.NextStream({BD_EVENT_SEEK, BD_EVENT_PLAYMARK});
    check(d.Taken() == 1, "a chapter picked in a menu: what was queued goes, once");
    d.Data();
    d.ReadEvent(BD_EVENT_SEEK);
    d.NextStream({BD_EVENT_SEEK});
    check(d.Taken() == 1, "another one picked right after: again");
  }
  // The chapter is in another play item: the seek waits behind the play item that held the read
  {
    Disc d;
    d.Data();
    d.Key();
    d.ReadEvent(BD_EVENT_PLAYITEM);
    check(d.Taken() == 0, "a play item alone is no jump");
    d.NextStream({BD_EVENT_PLAYITEM, BD_EVENT_CHAPTER, BD_EVENT_SEEK});
    check(d.Taken() == 1, "a jump to another play item: what was queued goes");
  }
  // The movie is started from the menu, whose playlist is left in its middle; its start is no jump
  {
    Disc d;
    d.Data();
    d.Key();
    d.After(300ms);
    d.ReadEvent(BD_EVENT_PLAYLIST_STOP);
    check(d.Taken() == 1, "the movie started from the menu: the rest of the menu's video goes");
    d.ReadEvent(BD_EVENT_PLAYLIST);
    d.NextStream({BD_EVENT_PLAYLIST, BD_EVENT_PLAYITEM, BD_EVENT_SEEK});
    check(d.Taken() == 0, "... once, and not at the start of the movie");
    // the BD-J application sets where the movie starts while its demuxer opens
    d.Opening(BD_EVENT_SEEK);
    d.Data();
    d.After(500ms);
    d.ReadEvent(BD_EVENT_PLAYITEM);
    d.NextStream({BD_EVENT_PLAYITEM});
    check(d.Taken() == 0, "a seek while the demuxer opened is no jump at the next play item");
  }
  // A key during a logo, and the movie follows at its end: its start is told with a seek
  {
    Disc d;
    d.Data();
    d.Key();
    d.After(500ms);
    d.ReadEvent(BD_EVENT_END_OF_TITLE);
    d.ReadEvent(BD_EVENT_PLAYLIST);
    d.NextStream({BD_EVENT_PLAYLIST, BD_EVENT_PLAYITEM, BD_EVENT_SEEK});
    check(d.Taken() == 0, "the playlist that follows one read to its end does not cut it");
  }
  // A key that asked for something else, long before the disc goes on by itself
  {
    Disc d;
    d.Data();
    d.Key();
    d.After(CBlurayProgramJump::ASKED_WINDOW + 1ms);
    d.ReadEvent(BD_EVENT_SEEK);
    d.NextStream({BD_EVENT_SEEK});
    check(d.Taken() == 0, "a key of long before does not make it the person's jump");
  }
  // An HDMV program jumps on its own where the reading is: all of it before is shown
  {
    Disc d;
    d.Data();
    d.ReadEvent(BD_EVENT_SEEK);
    d.NextStream({BD_EVENT_SEEK});
    d.Data();
    d.ReadEvent(BD_EVENT_PLAYLIST_STOP);
    d.ReadEvent(BD_EVENT_PLAYLIST);
    d.NextStream({BD_EVENT_PLAYLIST, BD_EVENT_PLAYITEM, BD_EVENT_SEEK});
    check(d.Taken() == 0, "an HDMV program that jumps on its own: what was queued is shown first");
  }
  // The background of a menu loops: read to its end, then again from its start
  for (const bool bdj : {false, true})
  {
    const std::string who = bdj ? "BD-J" : "HDMV";
    Disc d;
    d.withThePicture = bdj;
    d.Data();
    d.Key(); // (moved to another button)
    d.After(500ms);
    d.Data();
    d.ReadEvent(BD_EVENT_END_OF_TITLE);
    d.ReadEvent(BD_EVENT_SEEK);
    d.NextStream({BD_EVENT_SEEK});
    check(d.Taken() == 0, who + ": a loop of the background is not cut by a key before its end");
    d.Data();
    d.After(20s);
    d.ReadEvent(BD_EVENT_END_OF_TITLE);
    d.After(2s);
    d.Key();
    d.ReadEvent(BD_EVENT_SEEK);
    d.NextStream({BD_EVENT_SEEK});
    check(d.Taken() == 1, who + ": a choice while the last seconds are shown is not kept waiting");
    // the next pass: the end of the one before does not count
    d.Data();
    d.After(20s);
    d.Key();
    d.ReadEvent(BD_EVENT_SEEK);
    d.NextStream({BD_EVENT_SEEK});
    check(d.Taken() == 1, who + ": a choice in the next pass is the person's too");
  }
  // The end told again and again while the picture gets there: the first one counts
  {
    Disc d;
    d.Data();
    d.ReadEvent(BD_EVENT_END_OF_TITLE);
    d.Key();
    d.After(100ms);
    d.ReadEvent(BD_EVENT_END_OF_TITLE);
    d.ReadEvent(BD_EVENT_SEEK);
    check(d.Taken() == 1, "the end told again after the key does not make the key an old one");
  }
  // A BD-J application that hears of it with the picture jumps on its own
  {
    Disc d;
    d.withThePicture = true;
    d.Data();
    d.ReadEvent(BD_EVENT_SEEK);
    d.NextStream({BD_EVENT_SEEK});
    check(d.Taken() == 1, "a BD-J application that jumps with the picture: what follows it goes");
  }
  // A key that the disc did not take is put back
  {
    Disc d;
    d.Data();
    const auto before = d.jump.Asked(d.now);
    d.jump.Asked(before);
    d.ReadEvent(BD_EVENT_SEEK);
    d.NextStream({BD_EVENT_SEEK});
    check(d.Taken() == 0, "a key that the disc did not take does not count");
  }

  // The source of the tree
  const std::string in = Read("xbmc/cores/VideoPlayer/DVDInputStreams/DVDInputStreamBluray.cpp");
  const std::string vp = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const auto has = [](const std::string& text, const char* what)
  { return text.find(what) != std::string::npos; };
  check(has(in, "m_jump.Event(m_event.event, std::chrono::steady_clock::now()); // (Hades)\n\n"
                "  int pid = -1;"),
        "ProcessEvent(): every event of the disc is noted");
  check(has(in, "m_jump.Event(m_event.event, std::chrono::steady_clock::now());\n"
                "            LetGoAtJump();\n            return result;"),
        "ReadDisc(): a jump that holds the read is told there");
  check(has(in, "m_jump.Data(); // (Hades)\n      }\n\n      const uint32_t event = m_event.event;\n"
                "      ProcessEvent();"),
        "ReadDisc(): data ends what was told before it, not what is told with it");
  check(has(in, "if (m_hold != HOLD_DATA)\n        LetGoAtJump();"),
        "ReadDisc(): a playlist left in its middle, not while a demuxer opens");
  check(has(in, "ProcessQueuedEvents();\n  LetGoAtJump(); // (Hades)\n  m_jump.Opened();"),
        "NextStream(): the events behind the one that held the read");
  check(has(in, "m_jump.LetGo(m_bdjTiming && IsBdjTitle(), "),
        "only a BD-J title with presentation timing goes with the picture");
  size_t asks = 0;
  for (size_t at = in.find("AskDisc([this"); at != std::string::npos; at = in.find("AskDisc([this", at + 1))
    ++asks;
  size_t passes = 0;
  for (const char* call : {"bd_user_input(m_bd", "bd_menu_call(m_bd"})
    for (size_t at = in.find(call); at != std::string::npos; at = in.find(call, at + 1))
      ++passes;
  // (3.1: six, with the key of the main menu of a disc without BD-J)
  check(asks == 6 && passes == asks, "every key, click and call of the menu is noted");
  check(has(vp, "m_State.menuType == MenuType::NATIVE && !m_dvd.discJump &&"),
        "the player does not wait for players in sync to drop what was let go");
  check(has(vp, "const bool jumped = std::exchange(m_dvd.discJump, false);") &&
            has(vp, "CloseStream(m_CurrentAudio, !jumped, true);") &&
            has(vp, "CloseStream(m_CurrentVideo, !jumped);\n        if (jumped)\n"
                    "          m_renderManager.DiscardBuffer();"),
        "the streams of before a jump are closed without a wait, with the pictures they gave");
  const size_t told = vp.find("    case BD_EVENT_SEEK:");
  const std::string seek = told == std::string::npos ? "" : vp.substr(told, vp.find("break;\n    case", told) - told);
  check(has(seek, "if (m_CurrentAudio.id < 0 && m_CurrentVideo.id < 0)\n        break;") &&
            has(seek, "ReleaseAllBdjPresented();") && has(seek, "m_VideoPlayerAudio->Flush(false);") &&
            has(seek, "m_VideoPlayerVideo->Flush(false);") &&
            has(seek, "m_overlayContainer.ClearSubtitles();") && has(seek, "m_dvd.discJump = true;"),
        "OnDiscNavResult(): the players let go what they have, and the menu of the disc stays");
  if (failures)
    std::printf("BD-JUMP FAILED (%d)\n", failures);
  else
    std::printf("BD-JUMP PASSED\n");
  return failures ? 1 : 0;
}
