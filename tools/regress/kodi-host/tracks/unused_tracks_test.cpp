/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2027 LibreELEC Hades
 *
 * unused_tracks_test.cpp (3.1.1): the tracks of a file that nobody plays (issue #51), by the code that decides it:
 *  - which are let go (UnusedTracks.h), over FFmpeg's own index, of files whose tracks lie together or apart, in
 *    fragments, of a container where it costs nothing, in AVI, HLS and DASH;
 *  - what the memory of the subtitles says of a stream that was not read (SubtitleSeekMemory.h);
 *  - a video with its sound in other files, of which only the one that plays is read, and a jump that fails in the video
 *    (CDemuxMultiSource, CInputStreamMultiSource);
 *  - what the player asks of its demuxer, and when a hidden subtitle stream goes on being read (CVideoPlayer).
 * The last two are cut out of the tree by unused_tracks_gen.py.
 */
#include "cores/VideoPlayer/DVDDemuxers/DemuxReadOrder.h"
#include "cores/VideoPlayer/DVDDemuxers/UnusedTracks.h"
#include "cores/VideoPlayer/SubtitleSeekMemory.h"

#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace
{
int checks = 0, failures = 0;
std::string scene;
void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s: %s\n", scene.c_str(), what.c_str());
  }
}

// ------------------------------------------------------------------------------------- the tracks that are let go
struct AviOptions
{
  const AVClass* avclass;
  int apart;
};
const AVOption AVI_OPTIONS[] = {{"non_interleaved", "", offsetof(AviOptions, apart), AV_OPT_TYPE_BOOL, {.i64 = 0}, 0, 1,
                                 AV_OPT_FLAG_EXPORT | AV_OPT_FLAG_READONLY, nullptr},
                                {}};
const AVClass AVI_CLASS = {.class_name = "avi", .item_name = av_default_item_name, .option = AVI_OPTIONS,
                           .version = LIBAVUTIL_VERSION_INT};

class File
{
public:
  explicit File(const char* format) : context(avformat_alloc_context())
  {
    m_format.name = format;
    context->iformat = &m_format;
  }
  ~File()
  {
    if (context->priv_data)
      av_freep(&context->priv_data);
    context->iformat = nullptr;
    avformat_free_context(context);
  }
  File(const File&) = delete;
  File& operator=(const File&) = delete;
  void Avi(bool apart)
  {
    m_format.priv_class = &AVI_CLASS;
    auto* options = static_cast<AviOptions*>(av_mallocz(sizeof(AviOptions)));
    options->avclass = &AVI_CLASS;
    options->apart = apart;
    context->priv_data = options;
  }
  // a track of `seconds`, a sample each `every` seconds, each at the place that `where` gives for its time
  int Add(AVMediaType type, double seconds, double every, int size, const std::function<int64_t(double)>& where)
  {
    AVStream* stream = avformat_new_stream(context, nullptr);
    stream->time_base = {1, 48000};
    stream->codecpar->codec_type = type;
    for (double t = 0; t < seconds; t += every)
      av_add_index_entry(stream, where(t), static_cast<int64_t>(t * 48000), size, 0, AVINDEX_KEYFRAME);
    return stream->index;
  }
  bool Off(int track) const { return context->streams[track]->discard == AVDISCARD_ALL; }
  AVFormatContext* context;

private:
  AVInputFormat m_format{};
};

constexpr double MB = 1 << 20;
constexpr auto VIDEO = AVMEDIA_TYPE_VIDEO, AUDIO = AVMEDIA_TYPE_AUDIO, TEXT = AVMEDIA_TYPE_SUBTITLE;
constexpr const char* MP4 = "mov,mp4,m4a,3gp,3g2,mj2";

// a film of 5 MB a second with its sound; the other tracks `away` bytes after the picture of their time
struct Film : File
{
  explicit Film(double away, const char* format = MP4, double soundAway = 0.0) : File(format)
  {
    const auto at = [](double by) { return [by](double t) { return static_cast<int64_t>(t * 5 * MB + by); }; };
    Add(VIDEO, 300, 0.04, 200000, at(0));
    Add(AUDIO, 300, 0.032, 3000, at(soundAway));
    Add(AUDIO, 300, 0.032, 3000, at(away));
    Add(TEXT, 300, 2.5, 60, at(away));
    Add(TEXT, 300, 2.5, 60, at(away + 1000));
  }
  void Start(AVDiscard level = AVDISCARD_NONE)
  {
    tracks.Play(context, 0, level);
    tracks.Play(context, 1, level);
  }
  // what becomes of the three others, as a word
  std::string LetGo()
  {
    std::string off;
    for (int i = 2; i < 5; ++i)
    {
      const bool told = tracks.LetGo(context, i);
      off += told ? '1' : '0';
      Check(told == Off(i) && told == tracks.IsOff(i), "what it says of a track is what it did");
    }
    return off;
  }
  KODI::UNUSEDTRACKS::CTracks tracks;
};

void Criterion()
{
  scene = "the tracks together";
  {
    Film f(3000);
    f.Start();
    Check(f.LetGo() == "000", "they are read as always");
    Check(f.tracks.Off() == 0, "none is let go");
  }
  scene = "the tracks apart";
  {
    Film f(50 * MB);
    f.Start();
    Check(f.LetGo() == "111", "those that nobody plays are let go");
    Check(f.tracks.Off() == 3 && !f.Off(0) && !f.Off(1), "and only those");
    Check(f.tracks.LetGo(f.context, 2), "asked again, it still is");
    f.tracks.Play(f.context, 2, AVDISCARD_NONREF);
    Check(f.context->streams[2]->discard == AVDISCARD_NONREF && !f.tracks.IsOff(2),
          "played, it is read again, at the level of the others");
    Check(!f.tracks.LetGo(f.context, 1), "and the sound that it took the place of lies with the picture");
    f.tracks.Reset(f.context, AVDISCARD_DEFAULT);
    Check(f.tracks.Off() == 0, "the streams made again: none is off");
    for (int i = 1; i < 5; ++i)
      Check(f.context->streams[i]->discard == (i == 2 ? AVDISCARD_NONREF : AVDISCARD_DEFAULT),
            "and each that was is read");
  }
  scene = "the tracks before the picture";
  {
    Film f(-30 * MB);
    f.Start();
    Check(f.LetGo() == "111", "they are let go");
  }
  // (the picture of a second before and after is read anyway: 5 MB each way)
  scene = "the tracks at 5 MB of what is read";
  {
    Film f(5.5 * MB);
    f.Start();
    Check(f.LetGo() == "000", "too near to cost anything");
  }
  scene = "the tracks at 7 MB";
  {
    Film f(7 * MB);
    f.Start();
    Check(f.LetGo() == "111", "they are let go");
  }
  scene = "a track beside the sound, which is apart from the picture";
  {
    Film f(50 * MB, MP4, 50 * MB);
    f.Start();
    Check(f.LetGo() == "000", "it costs nothing");
  }
  scene = "a track in one piece at the end of the file";
  {
    Film f(0);
    const int words = f.Add(TEXT, 300, 0.1, 60, [](double t) { return static_cast<int64_t>(300 * 5 * MB + t * 600); });
    f.Start();
    Check(f.tracks.LetGo(f.context, words), "it is let go, though the last of it is near the picture");
  }
  scene = "a track that is apart in a tenth of the film";
  {
    Film f(0);
    const int words = f.Add(TEXT, 300, 2.5, 60, [](double t)
                            { return static_cast<int64_t>(t * 5 * MB + (t < 30 ? 50 * MB : 0)); });
    f.Start();
    Check(!f.tracks.LetGo(f.context, words), "it is read as always");
  }
  scene = "a file in fragments, of which the index says nothing of a track";
  {
    Film f(50 * MB);
    const int words = f.Add(TEXT, 0, 1, 0, {});
    f.Start();
    Check(f.tracks.LetGo(f.context, words), "the others lie apart: it is let go as they are");
    Film g(3000);
    const int others = g.Add(TEXT, 0, 1, 0, {});
    g.Start();
    Check(!g.tracks.LetGo(g.context, others), "the others lie together: it is read");
  }
  scene = "the same file in Matroska";
  {
    Film f(50 * MB, "matroska,webm");
    f.Start();
    Check(f.LetGo() == "000", "it is read in order: nothing is let go");
  }
  scene = "HLS and DASH";
  for (const char* format : {"hls", "dash"})
  {
    Film f(0, format);
    f.Start();
    Check(f.LetGo() == "111", std::string("each rendition is downloaded apart: ") + format);
  }
  scene = "AVI";
  {
    Film together(50 * MB, "avi");
    together.Avi(false);
    together.Start();
    Check(together.LetGo() == "000", "interleaved");
    Film apart(0, "avi");
    apart.Avi(true);
    apart.Start();
    Check(apart.LetGo() == "111", "not interleaved");
    Film silent(50 * MB, "avi");
    silent.Start();
    Check(silent.LetGo() == "000", "an FFmpeg that does not say it");
  }
  scene = "names of formats";
  for (const auto& [name, is] : {std::pair{"mov", true}, {"mov,mp4", true}, {"mp4,mov", true}, {"movx", false},
                                 {"xmov,mp4", false}, {"mp4,movie", false}, {"xmov,mov", true}})
  {
    File f(name);
    Check(KODI::UNUSEDTRACKS::IsFormat(f.context, "mov") == is, name);
  }
  scene = "nobody said what plays";
  {
    Film f(50 * MB);
    Check(f.LetGo() == "111", "the picture is what the others are compared with");
    Check(f.tracks.LetGo(f.context, 1) == false, "the sound lies with it");
    f.tracks.Play(f.context, 2, AVDISCARD_NONE);
    f.tracks.Reset(nullptr, AVDISCARD_NONE);
    Check(f.tracks.Off() == 0, "the file is closed");
  }
  scene = "nothing else to read";
  {
    Film f(50 * MB);
    Check(f.LetGo() == "111", "the others");
    f.context->streams[1]->discard = AVDISCARD_ALL;
    Check(!f.tracks.LetGo(f.context, 0), "the last picture or sound is never let go");
    Check(!f.Off(0), "nor left out");
  }
  scene = "a track that FFmpeg leaves out itself";
  {
    Film f(50 * MB);
    f.Start();
    f.context->streams[3]->discard = AVDISCARD_ALL;
    Check(!f.tracks.LetGo(f.context, 3) && !f.tracks.IsOff(3), "it is not ours");
    f.tracks.Reset(f.context, AVDISCARD_NONE);
    Check(f.Off(3), "nor read because of us");
  }
  scene = "no such track";
  {
    Film f(50 * MB);
    f.tracks.Play(f.context, 9, AVDISCARD_NONE);
    f.tracks.Play(nullptr, 0, AVDISCARD_NONE);
    Check(!f.tracks.LetGo(f.context, 9) && !f.tracks.LetGo(f.context, -1) && !f.tracks.LetGo(nullptr, 0), "nothing");
  }
}

// ------------------------------------------------------------------------------------------ the memory of the subtitles
constexpr double S = DVD_TIME_BASE;
void Memory()
{
  using Memory = CSubtitleTrackMemory;
  const uint8_t line[] = "a line";
  const auto add = [&](Memory& m, int stream, double t)
  { return m.Remember(1, stream, Memory::Kind::TEXT, t * S, t * S, 2 * S, line, sizeof(line), t * S); };
  const auto recall = [](Memory& m, int stream, double now)
  {
    std::vector<Memory::Packet> out;
    double from;
    std::string why;
    return m.Recall(1, stream, Memory::Kind::TEXT, now * S, out, from, why) ? static_cast<int>(out.size()) : -1;
  };
  const auto read = [&](Memory& m, double from, double to)
  {
    for (double t = from; t < to; t += 1)
    {
      m.NoteRead(t * S);
      add(m, 3, t);
      add(m, 4, t);
    }
  };
  scene = "the memory of the subtitles";
  Memory m;
  read(m, 0, 60);
  Check(recall(m, 3, 50) > 0 && recall(m, 4, 50) > 0, "what is read is kept");
  const size_t both = m.Bytes();
  m.SetRead(1, 4, false);
  Check(recall(m, 4, 50) == -1, "a stream that is not read: nothing is said of it");
  Check(m.Streams() == 1 && m.Bytes() * 2 == both, "and nothing kept of it");
  Check(!add(m, 4, 61), "a packet of it that was on its way is not kept");
  read(m, 60, 100);
  Check(recall(m, 3, 95) > 0, "the other goes on");
  m.SetRead(1, 4, true);
  Check(recall(m, 4, 99) == -1, "read again: nothing until the first packet");
  read(m, 100, 108);
  Check(recall(m, 4, 107) == -1, "a line may have begun before it was read");
  read(m, 108, 130);
  Check(recall(m, 4, 125) > 0, "it is known once it was read for long enough");
  Check(recall(m, 4, 105) == -1, "but not for a time before");
  m.SetRead(1, 4, true);
  Check(recall(m, 4, 125) > 0, "told again, nothing changes");
  m.SetRead(1, 3, true);
  Check(recall(m, 3, 125) > 0, "nor for one that was always read");

  scene = "the memory of the subtitles after a jump";
  m.SetRead(1, 4, false);
  m.Reset();
  read(m, 500, 540);
  Check(recall(m, 3, 530) > 0 && recall(m, 4, 530) == -1, "what was not read still is not");
  m.SetRead(1, 4, true);
  m.Reset();
  read(m, 800, 840);
  Check(recall(m, 4, 820) > 0, "what is read is known from there on");
  Check(recall(m, 4, 805) == -1, "and not before");
  m.SetRead(1, 4, false);
  m.AllRead();
  read(m, 840, 870);
  Check(recall(m, 4, 860) > 0 && recall(m, 4, 845) == -1, "the streams made again: read from there on");
  m.SetRead(1, 4, false);
  m.ResetAll();
  read(m, 0, 30);
  Check(recall(m, 4, 20) > 0, "another file: all of it is read");
}

// ------------------------------------------------------------------------------- a video and the files beside it
struct CLog
{
  template<typename... A>
  static void Log(A&&...)
  {
  }
  template<typename... A>
  static void LogF(A&&...)
  {
  }
};
enum
{
  LOGDEBUG,
  LOGWARNING
};
struct CURL
{
  static std::string GetRedacted(const std::string& s) { return s; }
};
enum class StreamType
{
  VIDEO,
  AUDIO,
  SUBTITLE,
  DATA
};
struct CDemuxStream
{
  int64_t demuxerId;
  int uniqueId;
  StreamType type;
};
struct DemuxPacket
{
  double dts;
  double pts;
  int iSize;
  int64_t iDemuxerId;
};
struct CDVDInputStream
{
  enum ENextStream
  {
    NEXTSTREAM_NONE,
    NEXTSTREAM_OPEN,
    NEXTSTREAM_RETRY
  };
  virtual ~CDVDInputStream() = default;
  virtual bool IsEOF() { return eof; }
  virtual ENextStream NextStream() { return next; }
  bool IsStreamType(int type) const { return type == is; }
  bool eof = false;
  ENextStream next = NEXTSTREAM_NONE;
  int is = 0;
};
using InputStreamPtr = std::shared_ptr<CDVDInputStream>;

struct CDVDDemux
{
  virtual ~CDVDDemux() = default;
  virtual bool EnableStream(int64_t, int id, bool enable)
  {
    asked.emplace_back(id, enable);
    return supports;
  }
  std::vector<CDemuxStream*> GetStreams() const
  {
    std::vector<CDemuxStream*> all;
    for (const auto& s : streams)
      all.push_back(s.get());
    return all;
  }
  int64_t GetDemuxerId() const { return id; }
  std::string GetFileName() const { return "file"; }
  bool CanSeek() const { return canSeek; }
  bool SeekTime(double time, bool backwards, double* start)
  {
    ++seeks;
    wentBack = backwards;
    if (!seekable)
      return false;
    at = time / 1000;
    *start = at * S;
    return true;
  }
  DemuxPacket* Read()
  {
    if (at >= length)
    {
      input->eof = true;
      return nullptr;
    }
    ++reads;
    packet = {at * S, at * S, 1, id};
    at += 1;
    return &packet;
  }
  void Add(int stream, StreamType type) { streams.push_back(std::make_unique<CDemuxStream>(CDemuxStream{id, stream, type})); }

  int64_t id = 0;
  double at = 0, length = 1000;
  bool canSeek = true, seekable = true, wentBack = false, supports = false;
  int seeks = 0, reads = 0;
  DemuxPacket packet{};
  InputStreamPtr input;
  std::vector<std::unique_ptr<CDemuxStream>> streams;
  std::vector<std::pair<int, bool>> asked;
};
using DemuxPtr = std::shared_ptr<CDVDDemux>;

struct CInputStreamMultiSource : CDVDInputStream
{
  bool IsEOF() override;
  ENextStream NextStream() override;
  std::vector<InputStreamPtr> m_InputStreams;
  std::set<InputStreamPtr> m_unusedInputs;
};
#include "inputs.inc"

struct CDemuxMultiSource
{
  bool EnableStream(int64_t demuxerId, int id, bool enable);
  DemuxPacket* Read();
  bool SeekTime(double time, bool backwards, double* startpts);
  bool CanSeek();
  DemuxPtr VideoDemuxer() const;
  bool IsUnused(const DemuxPtr& demuxer) const;
  void TakeBackUsed();
  std::shared_ptr<CInputStreamMultiSource> m_pInput = std::make_shared<CInputStreamMultiSource>();
  std::map<DemuxPtr, InputStreamPtr> m_DemuxerToInputStreamMap;
  KODI::VIDEOPLAYER::CDemuxReadOrder<DemuxPtr> m_readOrder;
  std::map<int64_t, DemuxPtr> m_demuxerMap;
  std::set<std::pair<int64_t, int>> m_notPlayed;
  std::vector<DemuxPtr> m_comeBack;
};
#include "multi.inc"

// the film (1), its sound in a file of two languages (2) and in one of its own (3)
struct Sources : CDemuxMultiSource
{
  Sources()
  {
    for (int id = 1; id <= 3; ++id)
    {
      auto demuxer = std::make_shared<CDVDDemux>();
      demuxer->id = id;
      demuxer->input = std::make_shared<CDVDInputStream>();
      demuxer->Add(0, id == 1 ? StreamType::VIDEO : StreamType::AUDIO);
      if (id == 2)
        demuxer->Add(1, StreamType::AUDIO);
      m_pInput->m_InputStreams.push_back(demuxer->input);
      m_DemuxerToInputStreamMap[demuxer] = demuxer->input;
      m_demuxerMap[id] = demuxer;
      m_readOrder.Add(demuxer, DVD_NOPTS_VALUE);
    }
  }
  CDVDDemux& operator[](int id) { return *m_demuxerMap[id]; }
  // `n` reads: how many packets of each file, and whether they come in the order of time, but for the one that a file
  // begins again at, which is that of the last picture
  std::string Reads(int n)
  {
    int from[4] = {};
    double last = -1;
    bool order = true;
    for (int i = 0; i < n; ++i)
    {
      const DemuxPacket* p = Read();
      if (!p)
        break;
      ++from[p->iDemuxerId];
      order = order && p->dts >= last - S;
      last = p->dts;
    }
    return std::to_string(from[1]) + " " + std::to_string(from[2]) + " " + std::to_string(from[3]) + (order ? "" : " not in order");
  }
};
void Multi()
{
  double start;
  scene = "a video with two files of sound";
  {
    Sources s;
    Check(s.Reads(30) == "10 10 10", "all are read until somebody says what plays");
    Check(!s.EnableStream(2, 1, false), "one language of a file of two: that is the file's own matter");
    Check(s.Reads(30) == "10 10 10", "and the file goes on being read");
    Check(s.EnableStream(3, 0, false), "the other file is let go");
    Check(s.Reads(30) == "15 15 0", "and it is not read");
    Check(s.m_pInput->m_unusedInputs.size() == 1, "nor is its end waited for");
    Check(s.EnableStream(2, 0, false) && s.Reads(5) == "5 0 0", "nor the first one, with both of its languages let go");
    Check(!s.EnableStream(1, 0, false) && s.Reads(5) == "5 0 0", "the video always is");

    s[3].seeks = 0;
    s.EnableStream(3, 0, true);
    Check(s[3].seeks == 0, "played again: it is sought when it is read");
    std::string got = s.Reads(12);
    Check(got == "6 0 6", "and read in step with the video: " + got);
    Check(s[3].seeks == 1 && s[3].wentBack, "sought once, to the time of the video or before");
    Check(s.m_pInput->m_unusedInputs.size() == 1, "its end counts again");

    s[1].seeks = s[2].seeks = s[3].seeks = 0;
    Check(s.SeekTime(500000, true, &start) && start == 500 * S, "a jump, to the time that the video began at");
    Check(s[1].seeks == 1 && s[3].seeks == 1 && s[2].seeks == 0, "of those that are played");
    Check(s[1].wentBack && s[3].wentBack, "each to the time or before");
    Check(s.Reads(10) == "5 0 5", "which go on from there");
    s.EnableStream(2, 1, true);
    got = s.Reads(9);
    Check(got == "3 3 3" && s[2].at > 500, "one that missed the jump goes to where the video is: " + got);
  }
  scene = "chosen and left again before it is read";
  {
    Sources s;
    s.EnableStream(3, 0, false);
    s.EnableStream(3, 0, true);
    s.EnableStream(3, 0, false);
    Check(s.Reads(10) == "5 5 0", "it is not read");
    s.EnableStream(3, 0, true);
    Check(s.SeekTime(100000, false, &start) && !s[3].wentBack && s.Reads(9) == "3 3 3", "sought with the others, once");
    Check(s[3].seeks == 1, "and not once more when it is read");
  }
  scene = "a file that cannot be sought in";
  {
    Sources s;
    s.EnableStream(3, 0, false);
    s.Reads(20);
    s[3].seekable = false;
    s.EnableStream(3, 0, true);
    s.Reads(20);
    Check(s[3].reads > 0, "played again, it goes on from where it was left");
  }
  scene = "a jump that fails in the video";
  {
    Sources s;
    s.Reads(30);
    s[1].seekable = false;
    start = -5;
    Check(!s.SeekTime(300000, false, &start), "it fails");
    Check(s[2].seeks == 0 && s[3].seeks == 0, "and no sound goes there alone");
    Check(start == -5, "nor is there a time that it began at");
    Check(s.Reads(30) == "10 10 10", "all go on from where they were");
    s[1].canSeek = false;
    Check(!s.SeekTime(300000, false, &start) && s[1].seeks == 1, "a video that says it cannot is not asked");
  }
  scene = "a jump past the end of the video";
  {
    Sources s;
    s[1].seekable = false;
    s[1].input->eof = true;
    Check(s.SeekTime(300000, false, &start) && s.Reads(10) == "0 5 5", "the sound that is left is played");
    s[2].seekable = s[3].seekable = false;
    Check(!s.SeekTime(300000, false, &start), "and with none left, it fails");
  }
  scene = "a jump before the start";
  {
    Sources s;
    Check(s.SeekTime(-5000, true, &start) && start == 0, "goes to the start");
    Check(s.SeekTime(1000, true, nullptr), "nobody asks where it began");
  }
  scene = "the end";
  {
    Sources s;
    s[1].length = s[2].length = 20;
    s.EnableStream(3, 0, false);
    Check(s.Reads(100) == "20 20 0" && s.m_pInput->IsEOF(), "comes with the files that are read");
    s[3].input->next = CDVDInputStream::NEXTSTREAM_RETRY;
    Check(s.m_pInput->NextStream() == CDVDInputStream::NEXTSTREAM_NONE, "and the other one is not asked for more");
    s.EnableStream(3, 0, true);
    Check(!s.m_pInput->IsEOF() && s.m_pInput->NextStream() == CDVDInputStream::NEXTSTREAM_RETRY, "until it is played");
  }
}

// -------------------------------------------------------------------------------------- what the player asks for
enum
{
  DVDSTREAM_TYPE_NONE,
  DVDSTREAM_TYPE_FILE,
  DVDSTREAM_TYPE_MULTIFILES,
  DVDSTREAM_TYPE_FFMPEG,
  DVDSTREAM_TYPE_ADDON,
  DVDSTREAM_TYPE_BLURAY
};
enum StreamSource
{
  STREAM_SOURCE_NONE = 0x000,
  STREAM_SOURCE_DEMUX = 0x100,
  STREAM_SOURCE_DEMUX_SUB = 0x300
};
int STREAM_SOURCE_MASK(int source)
{
  return source & 0xf00;
}
struct Item
{
  bool remote = false;
};
namespace NETWORK
{
bool IsRemote(const Item& item)
{
  return item.remote;
}
} // namespace NETWORK
enum
{
  CODEC_TEXT,
  CODEC_PGS
};
namespace StreamUtils
{
bool IsCodecSupportForcedOverlay(int codec)
{
  return codec == CODEC_PGS;
}
} // namespace StreamUtils
struct CCurrentStream
{
  int source = STREAM_SOURCE_NONE;
  int64_t demuxerId = -1;
  int id = -1;
  struct
  {
    int codec = CODEC_TEXT;
  } hint;
  bool demuxDisabled = false;
  StreamType type = StreamType::SUBTITLE;
};
struct Selection
{
  bool Contains(StreamType type, int, int64_t, int) const { return type != StreamType::DATA; }
};
struct CVideoPlayer
{
  void SetEnableStream(CCurrentStream& current, bool isEnabled);
  void LeaveHiddenSubtitle();
  bool PlaysFileStreams() const;
  void StopReadingUnusedStreams();
  InputStreamPtr m_pInputStream = std::make_shared<CDVDInputStream>();
  DemuxPtr m_pDemuxer = std::make_shared<CDVDDemux>();
  Item m_item;
  Selection m_SelectionStreams;
  CSubtitleTrackMemory m_subtitleTracks;
  CCurrentStream m_CurrentVideo, m_CurrentAudio, m_CurrentSubtitle, m_CurrentTeletext, m_CurrentRadioRDS, m_CurrentAudioID3;
};
#include "player.inc"

// a film (0), its sound (1) and another language (2), subtitles (3, 4) and a track of data (5); the first sound plays,
// and the first subtitles
struct Player : CVideoPlayer
{
  Player(int type, bool remote, bool supports)
  {
    m_pInputStream->is = type;
    m_item.remote = remote;
    m_pDemuxer->supports = supports;
    m_pDemuxer->id = 7;
    int id = 0;
    for (const StreamType t : {StreamType::VIDEO, StreamType::AUDIO, StreamType::AUDIO, StreamType::SUBTITLE,
                               StreamType::SUBTITLE, StreamType::DATA})
      m_pDemuxer->Add(id++, t);
    m_CurrentVideo = {STREAM_SOURCE_DEMUX, 7, 0, {}, false, {}};
    m_CurrentAudio = {STREAM_SOURCE_DEMUX, 7, 1, {}, false, {}};
    m_CurrentSubtitle = {STREAM_SOURCE_DEMUX, 7, 3, {}, false, {}};
  }
  std::string Asked()
  {
    std::string all;
    for (const auto& [id, enable] : std::exchange(m_pDemuxer->asked, {}))
      all += std::to_string(id) + (enable ? "+" : "-");
    return all;
  }
};
void Asks()
{
  scene = "the streams of a file";
  for (const int type : {DVDSTREAM_TYPE_FILE, DVDSTREAM_TYPE_MULTIFILES, DVDSTREAM_TYPE_FFMPEG})
    for (const bool remote : {false, true})
    {
      Player p(type, remote, true);
      p.StopReadingUnusedStreams();
      Check(p.Asked() == "2-4-5-", "those that nobody plays are not read, on a disk or over a network");
    }
  {
    Player p(DVDSTREAM_TYPE_FILE, false, true);
    p.m_CurrentSubtitle = {STREAM_SOURCE_DEMUX_SUB, 7, 3, {}, false, {}};
    p.StopReadingUnusedStreams();
    Check(p.Asked() == "2-3-4-5-", "subtitles of another file are none of its streams");
    p.m_CurrentSubtitle = {STREAM_SOURCE_DEMUX, 8, 3, {}, false, {}};
    p.m_CurrentTeletext = {STREAM_SOURCE_DEMUX, 7, 5, {}, false, {}};
    p.StopReadingUnusedStreams();
    Check(p.Asked() == "2-3-4-", "nor those of another demuxer; and the teletext is played");
    p.m_pDemuxer.reset();
    p.StopReadingUnusedStreams();
  }
  scene = "the memory of its subtitles";
  for (const bool supports : {false, true})
  {
    Player p(DVDSTREAM_TYPE_FILE, false, supports);
    const uint8_t line[] = "a line";
    const auto read = [&](double t)
    {
      return p.m_subtitleTracks.Remember(7, 4, CSubtitleTrackMemory::Kind::TEXT, t * S, t * S, S, line, sizeof(line), t * S);
    };
    read(10);
    p.StopReadingUnusedStreams();
    Check(read(11) != supports, "a stream that the demuxer goes on reading is kept, and one that it lets go is not");
  }
  scene = "the streams of an add-on";
  {
    Player p(DVDSTREAM_TYPE_ADDON, true, true);
    p.StopReadingUnusedStreams();
    Check(p.Asked() == "2-4-", "as before: what it says of its streams of data is its matter");
    Player local(DVDSTREAM_TYPE_ADDON, false, true);
    local.StopReadingUnusedStreams();
    Check(local.Asked().empty(), "and nothing of what is not remote");
    Player disc(DVDSTREAM_TYPE_BLURAY, false, true);
    disc.StopReadingUnusedStreams();
    Check(disc.Asked().empty(), "nor of a disc");
  }
  scene = "a subtitle stream that is hidden";
  for (const int codec : {CODEC_TEXT, CODEC_PGS})
  {
    for (const int type : {DVDSTREAM_TYPE_FILE, DVDSTREAM_TYPE_MULTIFILES, DVDSTREAM_TYPE_FFMPEG, DVDSTREAM_TYPE_ADDON,
                           DVDSTREAM_TYPE_BLURAY})
    {
      Player p(type, true, true);
      p.m_CurrentSubtitle.hint.codec = codec;
      p.LeaveHiddenSubtitle();
      // (the pictures marked as forced are still shown; and a list of HLS would take a jump to be shown again)
      const bool left = type == DVDSTREAM_TYPE_FILE ? codec == CODEC_TEXT
                                                    : type == DVDSTREAM_TYPE_ADDON || type == DVDSTREAM_TYPE_BLURAY;
      Check(p.Asked() == (left ? "3-" : "") && p.m_CurrentSubtitle.demuxDisabled == left,
            "of type " + std::to_string(type) + " and codec " + std::to_string(codec));
    }
  }
}
} // namespace

int main()
{
  Criterion();
  Memory();
  Multi();
  Asks();
  std::printf("UNUSED-TRACKS %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures ? 1 : 0;
}
