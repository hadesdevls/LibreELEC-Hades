// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The audio and the subtitle of a Blu-ray, with the code of the player as it is (player.inc, made by discstreams_gen.py)
// over a disc and a demuxer of the test: played through its menus, each playlist, the first one too, has the tracks that
// the disc's program chose; opened on one title, those of Kodi's preferences; and a subtitle file beside the film, of
// pictures or of text, opens with the disc where the preferences put it first, and goes on over each next stream until the
// user or the disc's menu chooses something else.

#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

constexpr int STREAM_SOURCE_NONE = 0;
constexpr int STREAM_SOURCE_DEMUX = 0x100;
constexpr int STREAM_SOURCE_DEMUX_SUB = 0x300;
constexpr int STREAM_SOURCE_TEXT = 0x400;
constexpr int STREAM_SOURCE_VIDEOMUX = 0x500;
#define STREAM_SOURCE_MASK(a) ((a)&0xf00)
#define LOGINFO 1
#define LOGWARNING 2

enum class MenuType { NONE, WEB, NATIVE };
enum class StreamType { AUDIO, VIDEO, SUBTITLE };
enum { DVDSTREAM_TYPE_FILE, DVDSTREAM_TYPE_DVD, DVDSTREAM_TYPE_BLURAY };

struct CLog
{
  template<typename... A>
  static void Log(int, const char*, A&&...)
  {
  }
};

struct CLanguageTag
{
  std::string tag;
  bool IsEmpty() const { return tag.empty(); }
};
struct SelectionStream
{
  StreamType type = StreamType::SUBTITLE;
  CLanguageTag language;
  int source = STREAM_SOURCE_DEMUX;
  int id = 0;
  int64_t demuxerId = 0;
  int type_index = 0;
  bool relevant = true;
};
struct CDemuxStream
{
  StreamType type;
  int uniqueId;
  int dvdNavId;
  int source = STREAM_SOURCE_DEMUX;
  int64_t demuxerId = 0;
  bool disabled = false;
};
struct Demuxer
{
  std::vector<CDemuxStream> streams;
  CDemuxStream* GetStream(int64_t, int id)
  {
    for (auto& s : streams)
      if (s.uniqueId == id)
        return &s;
    return nullptr;
  }
};
struct CDVDInputStream
{
  struct IMenus
  {
    virtual ~IMenus() = default;
    virtual MenuType GetSupportedMenuType() = 0;
  };
  explicit CDVDInputStream(int type) : m_type(type) {}
  virtual ~CDVDInputStream() = default;
  bool IsStreamType(int type) const { return type == m_type; }
  int m_type;
};
struct Disc : CDVDInputStream, CDVDInputStream::IMenus
{
  Disc(int type, bool withMenus) : CDVDInputStream(type), menus(withMenus) {}
  MenuType GetSupportedMenuType() override { return menus ? MenuType::NATIVE : MenuType::NONE; }
  bool menus;
};
struct CVideoSettings
{
  int m_SubtitleStream = -1;
  bool m_SubtitleOn = true;
  std::optional<bool> m_isDefaultVideoSettings;
};
struct ProcessInfo
{
  CVideoSettings settings;
  CVideoSettings GetVideoSettings() const { return settings; }
};
struct CCurrentStream
{
  StreamType type;
  int id = -1;
  int64_t demuxerId = -1;
  int source = STREAM_SOURCE_NONE;
  void Clear()
  {
    id = -1;
    demuxerId = -1;
    source = STREAM_SOURCE_NONE;
  }
};
namespace KODI::BLURAYSTREAMS
{
inline bool IsSecondary(int pid)
{
  return pid >= 0x1b00;
}
} // namespace KODI::BLURAYSTREAMS

static std::string g_audioAsked; // the audio language that the predicate was made with
struct PredicateSubtitlePriority
{
  PredicateSubtitlePriority(const CLanguageTag& audio, int chosen) : m_chosen(chosen) { g_audioAsked = audio.tag; }
  bool relevant(const SelectionStream& s) const { return s.relevant || s.type_index == m_chosen; }
  int m_chosen;
};
struct Streams
{
  std::vector<SelectionStream> all;
  std::vector<SelectionStream> Get(StreamType type) const
  {
    std::vector<SelectionStream> out;
    for (const auto& s : all)
      if (s.type == type)
        out.push_back(s);
    return out;
  }
  // a file goes first, as in Kodi's order; the one that the user chose before it
  std::vector<SelectionStream> Get(StreamType type, const PredicateSubtitlePriority& psp) const
  {
    std::vector<SelectionStream> out;
    for (int turn = 0; turn < 3; turn++)
      for (const auto& s : Get(type))
        if ((s.type_index == psp.m_chosen ? 0 : STREAM_SOURCE_MASK(s.source) != STREAM_SOURCE_DEMUX ? 1 : 2) == turn)
          out.push_back(s);
    return out;
  }
};

namespace
{
#include "file.inc"
}

class CVideoPlayer
{
public:
  bool PlaysBlurayMenus() const;
  void OpenSubtitleFileOfDisc();
  void OpenDefaultStreams(bool reset);
  bool IsBetterStream(const CCurrentStream& current, CDemuxStream* stream);
  void ReopenSubtitleFileKept();
  void NextStream();

  bool OpenStream(CCurrentStream& current, int64_t demuxerId, int id, int source)
  {
    if (id == refused)
      return false;
    current.id = id;
    current.demuxerId = demuxerId;
    current.source = source;
    opened++;
    return true;
  }
  void OpenByPreference(bool direct, bool)
  {
    byPreference++;
    preferredDirect = direct;
  }
  void SetSubtitleVisibleInternal(bool on) { visible = on; }

  struct
  {
    bool videoOnly = false;
  } m_playerOptions;
  bool m_audioOutputFailed = false;
  std::shared_ptr<CDVDInputStream> m_pInputStream;
  std::unique_ptr<Demuxer> m_pDemuxer;
  struct
  {
    int iSelectedAudioStream = -1;
    int iSelectedSPUStream = -1;
  } m_dvd;
  std::unique_ptr<ProcessInfo> m_processInfo = std::make_unique<ProcessInfo>();
  Streams m_SelectionStreams;
  CCurrentStream m_CurrentVideo{StreamType::VIDEO};
  CCurrentStream m_CurrentAudio{StreamType::AUDIO};
  CCurrentStream m_CurrentSubtitle{StreamType::SUBTITLE};
  std::shared_ptr<Demuxer> m_pSubtitleDemuxer;
  struct SSubtitleFileKept
  {
    int64_t demuxerId;
    int id;
    int source;
  };
  std::optional<SSubtitleFileKept> m_subtitleFileKept;
  bool m_subtitleFileOfDiscDue = false;

  int opened = 0, byPreference = 0, refused = -100;
  bool preferredDirect = false, visible = false;
};
#include "player.inc"

static int g_checks, g_failed;
static std::string g_where;
static void Check(bool ok, const char* what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s: %s\n", g_where.c_str(), what);
  }
}

// A disc with a video, two audios and two subtitles, and perhaps a file beside it
static constexpr int ENGLISH = 0x1100, SPANISH = 0x1101, PG1 = 0x1200, PG2 = 0x1201;
static constexpr int FILE_ID = 77;
static void Playlist(CVideoPlayer& p)
{
  p.m_pDemuxer = std::make_unique<Demuxer>();
  p.m_pDemuxer->streams = {{StreamType::VIDEO, 0, 0x1b00}, {StreamType::VIDEO, 1, 0x1011}, {StreamType::AUDIO, 2, ENGLISH},
                           {StreamType::AUDIO, 3, SPANISH}, {StreamType::SUBTITLE, 4, PG1}, {StreamType::SUBTITLE, 5, PG2}};
  auto& all = p.m_SelectionStreams.all;
  std::vector<SelectionStream> files;
  for (const auto& s : all)
    if (STREAM_SOURCE_MASK(s.source) != STREAM_SOURCE_DEMUX)
      files.push_back(s);
  all = {{StreamType::AUDIO, {"eng"}, STREAM_SOURCE_DEMUX, 2, 0, 0}, {StreamType::AUDIO, {"spa"}, STREAM_SOURCE_DEMUX, 3, 0, 1},
         {StreamType::SUBTITLE, {"eng"}, STREAM_SOURCE_DEMUX, 4, 0, 0}, {StreamType::SUBTITLE, {"spa"}, STREAM_SOURCE_DEMUX, 5, 0, 1}};
  all.insert(all.end(), files.begin(), files.end());
}
static void Open(CVideoPlayer& p, bool menus, int file = 0, int type = DVDSTREAM_TYPE_BLURAY)
{
  p.m_pInputStream = std::make_shared<Disc>(type, menus);
  if (file)
    p.m_SelectionStreams.all.push_back({StreamType::SUBTITLE, {"spa"}, file | 1, FILE_ID, 9, 2});
  Playlist(p);
  p.m_subtitleFileOfDiscDue = true;
}
static void Program(CVideoPlayer& p, int audio, int subtitle)
{
  p.m_dvd.iSelectedAudioStream = audio;
  p.m_dvd.iSelectedSPUStream = subtitle;
}
// a packet of every stream of the demuxer, in their order, as CheckBetterStream()
static void Packets(CVideoPlayer& p)
{
  for (auto& s : p.m_pDemuxer->streams)
  {
    CCurrentStream& c = s.type == StreamType::VIDEO ? p.m_CurrentVideo : s.type == StreamType::AUDIO ? p.m_CurrentAudio : p.m_CurrentSubtitle;
    if (p.IsBetterStream(c, &s))
      p.OpenStream(c, 0, s.uniqueId, s.source);
  }
}
// what the loop does as the disc goes on
static void Next(CVideoPlayer& p, int audio, int subtitle)
{
  p.m_CurrentAudio.Clear();
  p.m_CurrentVideo.Clear();
  p.NextStream();
  Playlist(p);
  Program(p, audio, subtitle);
  p.OpenDefaultStreams(true);
  p.ReopenSubtitleFileKept();
}
static bool FileShown(const CVideoPlayer& p, int file)
{
  return p.m_CurrentSubtitle.id == FILE_ID && p.m_CurrentSubtitle.demuxerId == 9 && p.m_CurrentSubtitle.source == (file | 1);
}

int main()
{
  {
    g_where = "through the menus";
    CVideoPlayer p;
    Open(p, true);
    Program(p, SPANISH, PG2);
    p.OpenDefaultStreams(true);
    Check(p.byPreference == 0 && p.opened == 0, "the first playlist is not opened by Kodi's preferences");
    Packets(p);
    Check(p.m_CurrentVideo.id == 1, "its main video, and not the picture-in-picture one");
    Check(p.m_CurrentAudio.id == 3 && p.m_CurrentSubtitle.id == 5, "the audio and the subtitle of the disc's program");
    Next(p, ENGLISH, PG1);
    Packets(p);
    Check(p.byPreference == 0 && p.m_CurrentAudio.id == 2 && p.m_CurrentSubtitle.id == 4, "and those of the next playlist");
    Program(p, SPANISH, PG1);
    Packets(p);
    Check(p.m_CurrentAudio.id == 3, "and the audio that its menu changes to");
    p.NextStream();
    Check(!p.m_subtitleFileKept, "a subtitle of the disc is not kept: its program chooses again");
    CVideoPlayer q;
    Open(q, true);
    q.OpenDefaultStreams(true);
    Check(q.byPreference == 1 && !q.preferredDirect, "a disc that chose nothing: Kodi's preferences, and the disc is not told");
  }
  {
    g_where = "one title opened directly";
    CVideoPlayer p;
    Open(p, false, STREAM_SOURCE_TEXT);
    Program(p, SPANISH, PG2);
    Check(!p.PlaysBlurayMenus(), "it has no menus");
    p.OpenDefaultStreams(true);
    Check(p.byPreference == 1 && p.preferredDirect && p.opened == 0, "Kodi's preferences, as before");
  }
  {
    g_where = "not a Blu-ray";
    CVideoPlayer p;
    Check(!p.PlaysBlurayMenus(), "nothing open");
    Open(p, true, STREAM_SOURCE_TEXT, DVDSTREAM_TYPE_DVD);
    Check(!p.PlaysBlurayMenus(), "a DVD");
    Program(p, 1, 1);
    p.OpenDefaultStreams(true);
    Check(p.byPreference == 0 && p.opened == 0, "a DVD goes on choosing by itself");
    p.OpenStream(p.m_CurrentSubtitle, 9, FILE_ID, STREAM_SOURCE_TEXT | 1);
    p.NextStream();
    Check(!p.m_subtitleFileKept, "and its next title too");
    p.m_pInputStream = std::make_shared<CDVDInputStream>(DVDSTREAM_TYPE_FILE);
    Program(p, -1, -1);
    p.OpenDefaultStreams(true);
    Check(p.byPreference == 1 && !p.preferredDirect && !p.PlaysBlurayMenus(), "a file: the preferences");
  }
  for (const int file : {STREAM_SOURCE_TEXT, STREAM_SOURCE_DEMUX_SUB})
    for (const bool on : {true, false})
    {
      g_where = std::string(file == STREAM_SOURCE_TEXT ? "a file of text" : "a file of pictures") + (on ? "" : ", subtitles off");
      CVideoPlayer p;
      p.m_processInfo->settings.m_SubtitleOn = on;
      Open(p, true, file);
      Program(p, SPANISH, PG2);
      p.visible = !on;
      p.OpenDefaultStreams(true);
      Check(FileShown(p, file) && p.visible == on, "it opens with the disc");
      Check(g_audioAsked == "spa", "chosen for the audio of the disc's program");
      Packets(p);
      Check(FileShown(p, file) && p.m_CurrentAudio.id == 3, "and the disc's own does not take its place");
      for (const int subtitle : {PG1, -1, PG2})
      {
        Next(p, ENGLISH, subtitle);
        Packets(p);
        Check(FileShown(p, file) && !p.m_subtitleFileKept, "nor over the next stream");
      }
      // the user goes back to the disc's own
      p.OpenStream(p.m_CurrentSubtitle, 0, 4, STREAM_SOURCE_DEMUX);
      Next(p, ENGLISH, PG2);
      Packets(p);
      Check(p.m_CurrentSubtitle.id == 5, "until the user chooses one of the disc");
      Next(p, ENGLISH, PG1);
      Packets(p);
      Check(p.m_CurrentSubtitle.id == 4, "and it does not come back by itself");
      // a file that cannot be read again
      p.OpenStream(p.m_CurrentSubtitle, 9, FILE_ID, file | 1);
      p.refused = FILE_ID;
      Next(p, ENGLISH, PG2);
      Packets(p);
      Check(p.m_CurrentSubtitle.id == 5, "a file that is gone leaves the place to the disc's");
    }
  {
    g_where = "a file that the preferences do not put first";
    CVideoPlayer p;
    Open(p, true, STREAM_SOURCE_TEXT);
    p.m_SelectionStreams.all.back().relevant = false;
    Program(p, ENGLISH, PG1);
    p.OpenDefaultStreams(true);
    Packets(p);
    Check(p.m_CurrentSubtitle.id == 4, "in another language: the disc's own");
    CVideoPlayer q;
    q.m_processInfo->settings.m_SubtitleStream = 1;
    q.m_processInfo->settings.m_isDefaultVideoSettings = false;
    Open(q, true, STREAM_SOURCE_TEXT);
    Program(q, ENGLISH, PG1);
    q.OpenDefaultStreams(true);
    Packets(q);
    Check(q.m_CurrentSubtitle.id == 4, "a track of the disc kept for this film: the disc's program chooses");
    CVideoPlayer r;
    r.m_processInfo->settings.m_SubtitleStream = 2;
    r.m_processInfo->settings.m_isDefaultVideoSettings = false;
    Open(r, true, STREAM_SOURCE_TEXT);
    r.m_SelectionStreams.all.back().relevant = false;
    Program(r, ENGLISH, PG1);
    r.OpenDefaultStreams(true);
    Check(FileShown(r, STREAM_SOURCE_TEXT), "the file kept for this film, whatever its language");
  }
  std::printf("DISC STREAMS %s: %d checks, %d failed\n", g_failed ? "FAILED" : "PASSED", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
