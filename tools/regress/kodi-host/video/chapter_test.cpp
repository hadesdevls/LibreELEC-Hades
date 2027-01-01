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
#include "cores/VideoPlayer/ChapterThumbnail.h"
#include "video/dialogs/ChapterLabel.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <deque>
#include <fstream>
#include <limits>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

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

// The thumbnail reader reopens the original file. A chapter seek and its
// regenerated thumbnail must point at the same scene after an edit.
void CheckChapterThumbnails()
{
  using namespace std::chrono_literals;
  using namespace KODI::VIDEO::CHAPTER_THUMBNAIL;
  using Ms = std::chrono::milliseconds;
  struct Source
  {
    std::array<Ms, 4> starts{0ms, 10000ms, 24567ms, 45123ms};
    int GetChapterCount() const { return static_cast<int>(starts.size()); }
    Ms GetChapterPos(int index) const { return starts.at(index - 1); }
  } source;

  const std::array<EDL::Edit, 2> cuts{{{10000ms, 20000ms}, {20000ms, 24567ms}}};
  std::vector<int> raw;
  std::vector<ChapterThumbnailWindow> windows;
  for (int i = 1; i <= source.GetChapterCount(); ++i)
  {
    const Ms start = source.GetChapterPos(i);
    const Ms end = i == source.GetChapterCount() ? 60000ms : source.GetChapterPos(i + 1);
    if (const auto first = FirstUncutWindow(cuts, start, end))
    {
      raw.push_back(i);
      windows.push_back(*first);
    }
  }

  CChapterTarget jump;
  jump.Asked(2);
  const int visible = jump.From(1);
  check(raw == std::vector<int>{1, 3, 4} && visible == 2, "a fully cut chapter stays hidden");
  if (visible == 2 && raw.size() == 3 && windows.size() == 3)
  {
    const auto sought = source.GetChapterPos(raw.at(visible - 1));
    const auto& window = windows.at(visible - 1);
    const auto regenerated = Parse(std::to_string(visible), std::to_string(window.start.count()),
                                   std::to_string(window.end.count()));
    check(sought == 24567ms && regenerated && regenerated->chapter == visible &&
              regenerated->Target(source, 60000) == sought.count() && regenerated->endMs == 45123,
          "the second visible chapter seeks and regenerates at the third original chapter");
  }

  const std::array<EDL::Edit, 2> partial{{{8000ms, 11200ms}, {11200ms, 12000ms}}};
  const std::array<EDL::Edit, 1> mute{{{0ms, 20000ms, EDL::Action::MUTE}}};
  const auto shortened = FirstUncutWindow(partial, 10000ms, 24567ms);
  const auto muted = FirstUncutWindow(mute, 10000ms, 24567ms);
  check(shortened && shortened->start == 12000ms && shortened->end == 24567ms &&
            muted && muted->start == 10000ms && muted->end == 24567ms,
        "a partial cut advances the preview, muting leaves it alone");

  const std::array<EDL::Edit, 3> split{
      {{8000ms, 12000ms}, {12000ms, 14000ms, EDL::Action::MUTE}, {12001ms, 18000ms}}};
  const auto brief = FirstUncutWindow(split, 10000ms, 24567ms);
  const auto briefTime = DVD_MSEC_TO_TIME(12000);
  check(brief && brief->IsValid() && brief->start == 12000ms && brief->end == 12001ms &&
            Classify(briefTime + 999, brief->start.count(), brief->end.count()) == Picture::USE &&
            Classify(briefTime + 1000, brief->start.count(), brief->end.count()) == Picture::STOP,
        "a one millisecond gap ends exactly at the next cut");
  const auto shortChapter = FirstUncutWindow(split, 12000ms, 12001ms);
  check(shortChapter && shortChapter->end == 12001ms &&
            !ChapterThumbnailWindow{0ms, 0ms}.IsValid() &&
            !ChapterThumbnailWindow{-1ms, 1ms}.IsValid() &&
            !ChapterThumbnailWindow{2147483648ms, Ms::max()}.IsValid(),
        "reject empty or unseekable edited intervals without asking for an ordinary thumbnail");

  const auto edition = Parse("2", "11555", "47000");
  const auto zero = Parse("1", "0", "1");
  const auto ordinary = Parse("2", "", "");
  const auto poster = Parse("", "", "");
  check(edition && edition->Target(source, 60000) == 11555 && edition->endMs == 47000 &&
            zero && zero->timeMs == 0 && zero->endMs == 1 && ordinary &&
            ordinary->Target(source, 60000) == 10000 && ordinary->endMs == -1 &&
            poster && poster->Target(source, 60000) == 20000 && poster->endMs == -1,
        "edition time, chapter at zero, default chapters and posters");
  const auto last = Parse("3", "2147483647", std::to_string(Ms::max().count()));
  check(last && last->timeMs == 2147483647 && last->endMs == Ms::max().count(),
        "the last chapter can have an unknown duration");
  for (const char* bad : {"", "0", "-1", " 2", "2 ", "2abc", "2.3", "2e6", "2/1", "+2", "4294967296"})
    check(!Parse(bad, "200", "300"), std::string("reject incomplete chapter number [") + bad + "]");
  for (const char* bad : {"", "-1", "-0", " 1", "+2", "1 ", "1ms", "1.1", "1e3", "2147483648",
                          "4294967296"})
    check(!Parse("2", bad, "5000000000"), std::string("reject invalid chapter time [") + bad + "]");
  for (const char* bad : {"", "-1", "0", "199", "200", "201 ", "201ms", "9223372036854775808"})
    check(!Parse("2", "200", bad), std::string("reject invalid chapter end [") + bad + "]");

  const auto at = DVD_MSEC_TO_TIME(24567);
  check(Classify(at - 1, 24567, 24568) == Picture::WAIT &&
            Classify(DVD_NOPTS_VALUE, 24567, 24568) == Picture::WAIT &&
            Classify(std::numeric_limits<double>::infinity(), 24567, 24568) == Picture::WAIT &&
            Classify(std::numeric_limits<double>::quiet_NaN(), 24567, 24568) == Picture::WAIT &&
            Classify(at, 24567, 24568) == Picture::USE && Classify(at + 1, 24567, 24568) == Picture::USE &&
            Classify(at + 42000, 24567, 24568) == Picture::STOP,
        "hold out for a dated picture and stop when a jump skips the whole chapter");

  const auto player = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const auto dialog = Read("xbmc/video/dialogs/GUIDialogVideoBookmarks.cpp");
  const auto loader = Read("xbmc/video/VideoGeneratedImageFileLoader.cpp");
  const auto decoder = Read("xbmc/cores/VideoPlayer/DVDFileInfo.cpp");
  const auto demux = Read("xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp");
  check(Has(player, "fileChapters->GetFileChapterEnd(i + 1)") &&
            Has(player, "window.end = std::min(window.end, *end);") &&
            Has(demux, "dynamic_cast<const CDVDInputStream::IChapter*>(m_pInput.get())") &&
            Has(demux, "if (chapter.m_endPts <= chapter.m_startPts)") &&
            Classify(DVD_MSEC_TO_TIME(10042), 10000, 10001) == Picture::STOP &&
            Classify(DVD_MSEC_TO_TIME(10042), 10000, 10050) == Picture::USE,
        "a short edition gap is playable but outside the chapter preview");
  check(Has(player, "m_pDemuxer->SeekChapter(ToRawChapter(newChapter)") &&
            Has(player, "m_Edl.HasCuts() || !m_editionStateTag.empty()") &&
            Has(player, "chapterThumbnailWindows.emplace_back(*first)") &&
            Has(dialog, "chapterPath.AddOption(\"chapter\", std::to_string(i))") &&
            Has(dialog, "appPlayer->GetChapterThumbnailWindow(i)") &&
            Has(dialog, "chapterPath.AddOption(\"chapterms\", std::to_string(window->start.count()))") &&
            Has(dialog, "chapterPath.AddOption(\"chapterendms\", std::to_string(window->end.count()))"),
        "seek by the original index and distinguish edited chapter intervals in the cache");
  check(Has(loader, "CHAPTER_THUMBNAIL::Parse(") &&
            Has(loader, "request->chapter, request->timeMs, request->endMs") &&
            Has(decoder, "request.Target(*demuxer, nTotalLen)") &&
            Has(decoder, "packetsTried, request.endMs)") &&
            Has(decoder, "CHAPTER_THUMBNAIL::Classify(picture.pts, seekTo_ms, chapterEndMs)") &&
            Has(decoder, "picture.Reset();") && Has(decoder, "if (stopped || action == Picture::STOP)"),
        "check the time of the decoded picture and stop at the boundary or on shutdown");
}
} // namespace

int main()
{
  CheckChapterThumbnails();
  {
    using KODI::VIDEO::IsChapterInRange;
    check(!IsChapterInRange(-1, 0), "a missing chapter has no bookmark");
    check(IsChapterInRange(42, 0), "a stream of unknown length keeps its chapters");
    check(IsChapterInRange(0, 400), "a short clip can start with a chapter");
    check(IsChapterInRange(61, 60980), "round the final chapter like the player");
    check(!IsChapterInRange(61, 60500), "the midpoint rounds to the even second");
    check(IsChapterInRange(62, 61500), "the midpoint can also round up");
    check(!IsChapterInRange(INT64_MAX, 60000), "do not multiply an invalid timestamp");
    // (what a chapter is called: chapter_name_test.cpp)
    const auto dialog = Read("xbmc/video/dialogs/GUIDialogVideoBookmarks.cpp");
    check(Has(dialog, "chapterName = KODI::VIDEO::ChapterName(chapterName, i, numbered);") &&
              Has(dialog, "item->SetLabel2(time);"),
          "bookmarks show the title and its time on separate lines");
  }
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
