// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// A track keeps its identity when the player replaces the streams of one source.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace
{
#include "streams.inc"

struct CDVDMsg
{
  enum Type { PLAYER_SET_SUBTITLESTREAM };
  explicit CDVDMsg(Type) {}
  virtual ~CDVDMsg() = default;
};
#include "message.inc"

struct SelectionStream
{
  StreamType type{StreamType::NONE};
  int source{0};
  int64_t demuxerId{-1};
  int id{-1};
  std::string filename{};
  int type_index{0};
  bool operator==(const SelectionStream&) const = default;
};
struct CSelectionStreams
{
  std::vector<SelectionStream> m_Streams;
  SelectionStream m_invalid;
#include "playback.inc"
  int SubtitlePosition(const CSelectionStreams& previous, int index) const;
  void Clear(StreamType type, StreamSource source);
  SelectionStream& Get(StreamType type, int index);
  const SelectionStream& Get(StreamType type, int index) const;
  int TypeIndexOf(StreamType type, int source, int64_t demuxerId, int id) const;
  int CountType(StreamType type) const;
  void Update(SelectionStream& s);
};
enum Input { DVDSTREAM_TYPE_DVD, DVDSTREAM_TYPE_BLURAY, FILE_STREAM };
enum class MenuType { NONE, NATIVE };
struct CDVDInputStreamNavigator
{
  Input input{DVDSTREAM_TYPE_DVD};
  bool IsStreamType(Input wanted) const { return wanted == input; }
  int GetActiveAngle() const { return 1; }
  int GetActiveAudioStream() const { return 0; }
  int GetActiveSubtitleStream() const { return 1; }
  int GetSubTitleStreamCount() const { return 2; }
};
struct CVideoSettings
{
  int m_AudioStream{-1}, m_SubtitleStream{-1};
};
struct CVideoSettingsLocked
{
  CVideoSettings m_videoSettings;
  std::mutex m_critSection;
  void SetSubtitleStream(int stream);
  void MoveSubtitleStream(int previous, int current);
  bool visible{false};
  void SetSubtitleVisible(bool on) { visible = on; }
};
struct Process : CVideoSettingsLocked
{
  CVideoSettings& stored{m_videoSettings};
  CVideoSettingsLocked& GetVideoSettingsLocked() { return *this; }
  CVideoSettings GetVideoSettings() const { return stored; }
  void SetVideoSettings(const CVideoSettings& settings) { stored = settings; }
};
struct CVideoPlayer
{
  CSelectionStreams m_SelectionStreams;
  SelectionStream m_CurrentAudio, m_CurrentVideo, m_CurrentSubtitle, m_subtitleStandInFor;
  struct
  {
    std::mutex m_section;
    CSelectionStreams m_selectionStreams;
    std::vector<int> m_programs;
    int m_audioIndex{-1}, m_videoIndex{-1}, m_subtitleIndex{-1};
  } m_content;
  std::shared_ptr<CDVDInputStreamNavigator> m_pInputStream{std::make_shared<CDVDInputStreamNavigator>()};
  struct { MenuType menuType{MenuType::NONE}; } m_State;
  std::shared_ptr<Process> m_processInfo{std::make_shared<Process>()};
  std::vector<int> m_programs;
  enum class SubtitleChange { FLAG_STREAMINFO_CHANGE };
  int announcements{0};
  void NotifySubtitleUpdate(SubtitleChange) { ++announcements; }
  struct Queue
  {
    std::shared_ptr<CDVDMsg> pending;
    void Put(std::shared_ptr<CDVDMsg> msg) { pending = std::move(msg); }
  } m_messenger;
  void SetSubtitle(int iStream);
  void AskForSubtitle(int iStream, bool forNow);
  void UpdateContent();
  void UpdateContentState();
  bool forgotten{false};
  void ForgetForcedStandIn() { forgotten = true; }
  bool m_subtitlesForNow{false};
  bool shown{false};
  void SetSubtitleVisibleInternal(bool on)
  {
    shown = on;
    m_subtitlesForNow = false;
  }
  int Deliver()
  {
    auto pMsg = std::exchange(m_messenger.pending, {});
    if (!pMsg)
      return -1;
    do
    {
#include "pending.inc"
      return st.source != STREAM_SOURCE_NONE ? st.type_index : -1;
    } while (false);
    return -1;
  }
};

#include "selection.inc"
constexpr auto SUB = StreamType::SUBTITLE;
constexpr auto ALL = StreamType::NONE;
constexpr int64_t DEMUX_ID = (INT64_C(1) << 40) + 3;
int Index(const CSelectionStreams& streams, const SelectionStream& s)
{
  return streams.TypeIndexOf(s.type, s.source, s.demuxerId, s.id);
}
int failures = 0;
void Check(bool ok, const char* text)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", text);
  if (!ok)
    ++failures;
}

void UpdateSource()
{
  CSelectionStreams list;
  SelectionStream movie{SUB, STREAM_SOURCE_DEMUX, DEMUX_ID, 0, "movie.mkv"};
  SelectionStream text{SUB, STREAM_SOURCE_TEXT, -1, 0, "first.srt"};
  SelectionStream other{SUB, STREAM_SOURCE_TEXT + 1, -1, 0, "second.srt"};
  list.Update(movie);
  list.Update(text);
  list.Update(other);
  list.Clear(ALL, STREAM_SOURCE_DEMUX);
  Check(Index(list, text) == 0 && list.Get(SUB, Index(list, text)).filename == "first.srt",
        "opening a text subtitle still finds its own file");
  Check(list.CountType(SUB) == 2 && Index(list, other) == 1 &&
            list.Get(SUB, Index(list, other)).filename == "second.srt",
        "the last external file stays reachable");
  list.Update(movie);
  Check(Index(list, movie) == 2 && Index(list, other) != Index(list, movie),
        "rebuilt movie tracks have distinct positions");
  text.filename = "updated.srt";
  list.Update(text);
  Check(text.type_index == 0 && list.Get(SUB, 0) == text &&
            list.Get(SUB, 1).filename == "second.srt" && list.Get(SUB, 2) == movie,
        "refreshing a file cannot overwrite its neighbor");
}

void DvdSelection()
{
  CVideoPlayer p;
  auto& list = p.m_SelectionStreams;
  SelectionStream text{SUB, STREAM_SOURCE_TEXT + 1, -1, 0, "external.srt"};
  SelectionStream bitmap{SUB, STREAM_SOURCE_DEMUX_SUB + 1, DEMUX_ID, 0, "external.sup"};
  SelectionStream first{SUB, STREAM_SOURCE_NAV, -1, 0};
  SelectionStream second{SUB, STREAM_SOURCE_NAV, -1, 1};
  list.Update(text);
  list.Update(bitmap);
  list.Update(first);
  list.Update(second);
  p.m_CurrentSubtitle = text;
  p.UpdateContentState();
  Check(p.m_content.m_subtitleIndex == 0, "DVD navigation respects an external text subtitle");
  p.m_CurrentSubtitle = bitmap;
  p.UpdateContentState();
  Check(p.m_content.m_subtitleIndex == 1, "DVD navigation respects an external bitmap subtitle");
  p.m_CurrentSubtitle = first;
  p.UpdateContentState();
  Check(p.m_content.m_subtitleIndex == 3, "a DVD subtitle follows the navigator");
  p.m_CurrentSubtitle = {};
  p.UpdateContentState();
  Check(p.m_content.m_subtitleIndex == 3, "a DVD with no current subtitle follows the navigator");
  list.Clear(ALL, STREAM_SOURCE_NONE);
  list.Update(first);
  list.Update(second);
  list.Update(text);
  p.m_CurrentSubtitle = text;
  p.UpdateContentState();
  Check(p.m_content.m_subtitleIndex == 2, "an external file added after the DVD streams stays selected");
}

void QueuedChoice()
{
  CVideoPlayer p;
  p.m_pInputStream->input = FILE_STREAM;
  auto& list = p.m_SelectionStreams;
  SelectionStream movie{SUB, STREAM_SOURCE_DEMUX, DEMUX_ID, 0, "movie.mkv"};
  SelectionStream text{SUB, STREAM_SOURCE_TEXT, -1, 0, "movie.srt"};
  list.Update(movie);
  list.Update(text);
  p.m_CurrentSubtitle = text;
  p.UpdateContent();
  p.UpdateContentState();
  p.SetSubtitle(1);
  list.Clear(ALL, STREAM_SOURCE_DEMUX);
  list.Update(movie);
  p.UpdateContent();
  Check(p.m_content.m_subtitleIndex == 0, "the published list and selected position move together");
  Check(p.m_processInfo->stored.m_SubtitleStream == 0 && p.announcements == 1,
        "the stored choice moves once without sending a second selection");
  Check(p.Deliver() == 0 && p.forgotten, "a delayed choice still opens the intended file");
  p.forgotten = false;
  p.SetSubtitle(0);
  list.Clear(ALL, STREAM_SOURCE_NONE);
  list.Update(text);
  p.m_processInfo->stored.m_SubtitleStream = -1;
  p.UpdateContent();
  Check(p.Deliver() == -1 && !p.forgotten && p.m_processInfo->stored.m_SubtitleStream == -1,
        "the next movie ignores the previous request even with matching ids");
  p.forgotten = false;
  p.SetSubtitle(0);
  list.Clear(SUB, STREAM_SOURCE_TEXT);
  list.Update(movie);
  p.UpdateContent();
  Check(p.Deliver() == -1 && !p.forgotten, "a removed track cannot open a replacement or end a stand-in");
}

void SourceChanges()
{
  CVideoPlayer p;
  p.m_pInputStream->input = FILE_STREAM;
  auto& list = p.m_SelectionStreams;
  SelectionStream first{SUB, STREAM_SOURCE_DEMUX, DEMUX_ID, 0, "film"};
  SelectionStream second{SUB, STREAM_SOURCE_DEMUX, 3, 0, "film"};
  SelectionStream file{SUB, STREAM_SOURCE_DEMUX_SUB, DEMUX_ID, 0, "film.sup"};
  list.Update(first);
  list.Update(second);
  list.Update(file);
  p.m_CurrentSubtitle = first;
  p.m_subtitleStandInFor = file;
  p.UpdateContent();
  p.UpdateContentState();
  p.SetSubtitle(0);
  list.Clear(ALL, STREAM_SOURCE_DEMUX);
  list.Update(second);
  list.Update(first);
  p.UpdateContent();
  Check(p.m_content.m_subtitleIndex == 0 && p.m_processInfo->stored.m_SubtitleStream == 2 &&
            p.Deliver() == 2,
        "hidden stand-in, full demuxer id and pending user choice move independently");
  p.SetSubtitle(2);
  list.Clear(ALL, STREAM_SOURCE_DEMUX);
  list.Update(second);
  p.UpdateContent();
  p.forgotten = false;
  Check(p.Deliver() == -1 && !p.forgotten, "a different demuxer with the same low bits cannot match");
  p.m_processInfo->SetSubtitleStream(1);
  p.m_processInfo->MoveSubtitleStream(2, 0);
  Check(p.m_processInfo->stored.m_SubtitleStream == 1, "a newer user choice wins while remapping");
  p.SetSubtitle(0);
  list.Clear(ALL, STREAM_SOURCE_DEMUX_SUB);
  p.UpdateContent();
  Check(p.m_content.m_subtitleIndex == -1 && p.m_processInfo->stored.m_SubtitleStream == -1 &&
            p.Deliver() == -1,
        "a vanished subtitle file cannot leave another track selected at its position");

  CVideoPlayer early;
  early.m_pInputStream->input = FILE_STREAM;
  early.SetSubtitle(1);
  early.m_SelectionStreams.Update(second);
  early.m_SelectionStreams.Update(file);
  early.UpdateContent();
  Check(early.Deliver() == 1 && early.m_processInfo->stored.m_SubtitleStream == 1,
        "an initial choice made before discovery still works");
  early.m_pInputStream->input = DVDSTREAM_TYPE_BLURAY;
  early.m_State.menuType = MenuType::NATIVE;
  early.m_CurrentSubtitle = second;
  early.UpdateContentState();
  Check(early.m_processInfo->stored.m_SubtitleStream == 0,
        "a native Blu-ray menu still controls the subtitle setting");
}

// (3.1) the subtitles seen only for a while ("What did they say?")
void ForNow()
{
  CVideoPlayer p;
  p.m_pInputStream->input = FILE_STREAM;
  auto& list = p.m_SelectionStreams;
  SelectionStream first{SUB, STREAM_SOURCE_DEMUX, DEMUX_ID, 0, "movie.mkv"};
  SelectionStream second{SUB, STREAM_SOURCE_DEMUX, DEMUX_ID, 1, "movie.mkv"};
  list.Update(first);
  list.Update(second);
  p.UpdateContent();
  p.m_processInfo->stored.m_SubtitleStream = 0;
  p.m_subtitlesForNow = true;
  p.AskForSubtitle(1, true);
  Check(p.Deliver() == 1 && p.m_processInfo->stored.m_SubtitleStream == 0 && !p.shown &&
            !p.m_processInfo->visible && p.m_subtitlesForNow,
        "a track seen for now opens and is not the choice of the user");
  p.SetSubtitle(1);
  Check(p.Deliver() == 1 && p.m_processInfo->stored.m_SubtitleStream == 1 && p.shown &&
            p.m_processInfo->visible && !p.m_subtitlesForNow,
        "a track chosen while they are seen for now stays on");
  p.shown = p.m_processInfo->visible = false;
  p.SetSubtitle(0);
  Check(p.Deliver() == 0 && !p.shown && !p.m_processInfo->visible,
        "a track chosen while they are hidden does not bring them");
}

void MixedLists()
{
  constexpr auto audio = StreamType::AUDIO;
  const std::array<SelectionStream, 7> pool{{
      {SUB, STREAM_SOURCE_TEXT, -1, 0, "first.srt"},
      {SUB, STREAM_SOURCE_TEXT + 1, -1, 0, "second.srt"},
      {SUB, STREAM_SOURCE_DEMUX, DEMUX_ID, 2, "movie"},
      {SUB, STREAM_SOURCE_DEMUX_SUB, DEMUX_ID + 1, 2, "bitmap.sup"},
      {SUB, STREAM_SOURCE_VIDEOMUX, 3, 0, "CC"},
      {audio, STREAM_SOURCE_DEMUX, DEMUX_ID, 1, "main"},
      {audio, STREAM_SOURCE_NAV, -1, 1, "disc"},
  }};
  std::array<int, 7> order{0, 1, 2, 3, 4, 5, 6};
  int count = 0;
  bool stable = true, indexed = true, valid = true;
  do
  {
    CSelectionStreams before;
    for (const int i : order)
    {
      auto stream = pool[i];
      before.Update(stream);
    }
    for (auto type : {ALL, SUB, audio})
    {
      for (auto source : {STREAM_SOURCE_NONE, STREAM_SOURCE_DEMUX, STREAM_SOURCE_NAV,
                          STREAM_SOURCE_DEMUX_SUB, STREAM_SOURCE_TEXT, STREAM_SOURCE_VIDEOMUX})
      {
        CSelectionStreams list = before;
        list.Clear(type, source);
        ++count;
        unsigned row = 0;
        int a = 0, s = 0;
        for (const int i : order)
        {
          auto want = pool[i];
          if ((type == ALL || type == want.type) &&
              (source == STREAM_SOURCE_NONE || source == want.source))
          {
            valid &= Index(list, want) == -1;
            continue;
          }
          want.type_index = want.type == SUB ? s++ : a++;
          stable &= row < list.m_Streams.size() && list.m_Streams[row++] == want;
          indexed &= Index(list, want) == want.type_index &&
                     list.Get(want.type, want.type_index) == want;
        }
        valid &= list.m_Streams.size() == row && list.CountType(audio) == a && list.CountType(SUB) == s;
      }
    }
  } while (std::next_permutation(order.begin(), order.end()));
  Check(count == 90720 && stable, "90720 mixed orders and filters keep every surviving row in order");
  Check(indexed, "the per-type position round-trips through the full stream identity");
  Check(valid, "no removed stream remains and every count matches");

  CSelectionStreams mixed;
  for (int i = 1; i <= static_cast<int>(StreamType::AUDIO_ID3); ++i)
  {
    const auto type = static_cast<StreamType>(i);
    SelectionStream remove{type, STREAM_SOURCE_DEMUX, 3, 1};
    SelectionStream keep{type, STREAM_SOURCE_NAV, -1, 1};
    mixed.Update(remove);
    mixed.Update(keep);
  }
  mixed.Clear(ALL, STREAM_SOURCE_DEMUX);
  Check(mixed.m_Streams.size() == static_cast<size_t>(StreamType::AUDIO_ID3) &&
            std::ranges::all_of(mixed.m_Streams, [](const auto& s)
                               { return s.type_index == 0 && s.source == STREAM_SOURCE_NAV; }),
        "every stream type is counted independently");
}
} // namespace

int main()
{
  UpdateSource();
  DvdSelection();
  QueuedChoice();
  SourceChanges();
  ForNow();
  MixedLists();
  std::printf("STREAMINDEX %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
