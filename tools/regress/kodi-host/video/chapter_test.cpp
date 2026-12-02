// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// chapter_test.cpp (point 47 of 1.3): "next chapter" and "previous chapter" pressed again before the player is in the
// chapter asked for. ChapterTarget.h of the tree in a model of CVideoPlayer: the keys queue a seek to a chapter
// (OnAction()), the player takes only the last chapter seek of its queue (Process(), as VideoPlayer.cpp does) and
// lands on it, and its state says the new chapter some time later (UpdatePlayState()). Two, three and five presses in
// a row, forward and back, a cut of the EDL that skips a chapter, a seek in time in between, a seek that fails, and a
// new file. Threads: presses from one thread while the player takes the queue in another (ThreadSanitizer build).
// -DOLD_RULE steps from the chapter of the state, as 1.2.3 did, which must fail. Then, in the source.
#include "cores/VideoPlayer/ChapterTarget.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}
std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
bool Has(const std::string& t, const std::string& w)
{
  return t.find(w) != std::string::npos;
}

// A model of the player: 10 chapters, chapter 4 in a cut of the EDL when cut is set; state as the player read it last
struct Player
{
  int chapters = 10;
  int state = 1; // m_State.chapter
  bool cut4 = false;
  bool failNext = false;
  std::deque<int> queue; // the chapter seeks queued
  CChapterTarget target;
  int64_t now = 0;

  int From() const
  {
#ifdef OLD_RULE
    return state;
#else
    return target.From(state);
#endif
  }
  void Next()
  {
    const int from = From();
    if (state > 0 && from < chapters)
    {
      target.Asked(from + 1);
      queue.push_back(from + 1);
    }
  }
  void Prev()
  {
#ifdef OLD_RULE
    const int previous = std::max(1, state - 1); // at the start of a chapter
#else
    const int asked = target.From(0);
    const int previous = asked > 0 ? std::max(1, asked - 1) : std::max(1, state - 1);
#endif
    target.Asked(previous);
    queue.push_back(previous);
  }
  // Process(): only the last chapter seek of the queue is taken
  int Process()
  {
    if (queue.empty())
      return 0;
    const int asked = queue.back();
    queue.clear();
    int landed = asked;
    if (cut4 && landed == 4)
      landed = 5; // FinishChapterSeek() after the cut is skipped
    const bool done = !std::exchange(failNext, false);
    target.Landed(std::max(1, asked), done ? landed : 0, now);
    return done ? landed : 0;
  }
  // UpdatePlayState(): some time later
  void State(int chapter)
  {
    state = chapter;
    target.Reached(chapter, now);
  }
  void SeekInTime() { target.Forget(); }
};
} // namespace

int main()
{
  {
    Player p;
    p.Next();
    p.Next();
    const int landed = p.Process();
    p.State(landed);
    check(landed == 3 && p.state == 3, "two presses of next from 1: chapter 3 (" + std::to_string(landed) + ")");
  }
  {
    Player p;
    p.state = 2;
    for (int i = 0; i < 5; ++i)
      p.Next();
    const int landed = p.Process();
    p.State(landed);
    check(landed == 7, "five presses of next from 2: chapter 7 (" + std::to_string(landed) + ")");
    p.Next();
    check(p.queue.back() == 8, "the next press after the state says 7: 8");
  }
  {
    Player p;
    p.state = 9;
    p.Next();
    p.Next();
    p.Next();
    check(p.queue.back() == 10 && p.queue.size() == 1, "presses past the last chapter: the last chapter, once");
  }
  {
    Player p;
    p.state = 6;
    p.Prev();
    p.Prev();
    const int landed = p.Process();
    p.State(landed);
    check(landed == 4, "two presses of previous at the start of 6: chapter 4 (" + std::to_string(landed) + ")");
  }
  {
    Player p;
    p.state = 2;
    p.Next();
    p.Process(); // landed on 3, the state not read yet
    p.Next();
    const int landed = p.Process();
    p.State(landed);
    check(landed == 4, "a press after the seek is taken but before the state says it: 4 (" + std::to_string(landed) + ")");
  }
  {
    Player p;
    p.cut4 = true;
    p.state = 3;
    p.Next(); // 4 is in a cut: lands on 5
    const int landed = p.Process();
    p.Next(); // before the state says 5
    check(landed == 5 && p.queue.back() == 6, "a cut skipped 4: the next press goes from 5, to 6");
  }
  {
    Player p;
    p.state = 3;
    p.Next();
    p.SeekInTime();
    p.queue.clear();
    p.Next();
    check(p.queue.back() == 4, "a seek in time ends the step: the next press goes from the state");
  }
  {
    Player p;
    p.state = 3;
    p.Next();
    p.failNext = true;
    p.Process();
    p.Next();
    check(p.queue.back() == 4, "a chapter seek that fails is forgotten");
  }
  {
    // landed on a chapter that the state never says (a demuxer that counts otherwise): kept 2 s, then forgotten
    Player p;
    p.state = 3;
    p.Next();
    p.Process();
    p.now += 1000;
    p.State(3);
    check(p.From() == 4, "1 s after landing on 4 with the state at 3: from 4");
    p.now += 1500;
    p.State(3);
    check(p.From() == 3, "2.5 s after: forgotten, from the state");
  }
  // Threads: presses on one thread while the player takes the queue on another
  {
    Player p;
    std::mutex m;
    std::thread player([&] {
      for (int i = 0; i < 20000; ++i)
      {
        std::unique_lock l(m);
        const int landed = p.Process();
        if (landed)
          p.State(landed);
      }
    });
    for (int i = 0; i < 20000; ++i)
    {
      std::unique_lock l(m);
      p.Next();
      if (p.state == p.chapters)
        p.state = 1, p.target.Forget();
    }
    player.join();
    check(true, "presses and the player on two threads");
  }

  const std::string v = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  check(Has(v, "if (const int from = m_chapterTarget.From(GetChapter());\n          GetChapter() > 0 && from < GetChapterCount())") &&
            Has(v, "pMenus->CanSeek() && GetChapterCount() > 0 && from < GetChapterCount())"),
        "the keys and the menus step from the chapter asked for");
  check(Has(v, "const int previous = PreviousChapterOfStep();") &&
            Has(v, ": m_chapterTarget.From(chapter) + 1;"),
        "previous, and the steps of a smart seek, too");
  check(Has(v, "m_chapterTarget.Landed(std::max(1, msg.GetChapter()), seekDone ? newChapter : 0,") &&
            Has(v, "m_chapterTarget.Forget(); // (Hades: a seek in time ends a step to a chapter)") &&
            Has(v, "m_chapterTarget.Forget(); // (Hades: a step to a chapter is of the file before)") &&
            Has(v, "  m_chapterTarget.Reached(state.chapter,"),
        "the player lands, forgets on a seek in time and a new file, and reaches with its state");
  std::printf("%s (%d failed)\n", failures ? "CHAPTER FAILED" : "CHAPTER PASSED", failures);
  return failures != 0;
}
