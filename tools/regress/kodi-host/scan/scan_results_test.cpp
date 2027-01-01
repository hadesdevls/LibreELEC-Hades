// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What a scan of the video library does with a search that fails, what it says when it ends, and the subtitles beside
// a video as it adds it: the code of CVideoInfoScanner, CVideoInfoDownloader and CScraper (scan_results_gen.py) over
// a scraper, a screen and files made here.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

static int s_checks, s_failed;
static void Check(bool ok, const std::string& what)
{
  ++s_checks;
  if (!ok)
  {
    ++s_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

// ---- what the person sees, and the event log
struct World
{
  int questions{0}, errors{0};
  std::vector<std::string> toasts, events;
  std::vector<int> levels;
  bool ignoreErrors{false};
  // the scraper: for each title, -1 fails, 0 finds nothing, 1 finds it; and the searches made
  std::map<std::string, int> titles;
  std::vector<std::string> searches;
  // the probes made, and each search of subtitles: video, flags, streams
  std::vector<std::string> probes, subtitles;
} w;

using MediaType = std::string;
#define MediaTypeMovie "movie"
#define MediaTypeTvShow "tvshow"
#define MediaTypeEpisode "episode"
#define MediaTypeMusicVideo "musicvideo"
enum { LOGDEBUG, LOGINFO, LOGWARNING, LOGERROR };
struct CLog
{
  template<typename... A> static void Log(int, const char*, A&&...) {}
  template<typename... A> static void LogF(int, const char*, A&&...) {}
};
struct StringUtils
{
  template<typename... A> static std::string Format(std::string_view text, A&&... a)
  { return std::vformat(text, std::make_format_args(a...)); }
  static void Replace(std::string& s, char a, char b) { std::ranges::replace(s, a, b); }
};
struct CURL
{
  static std::string GetRedacted(const std::string& s) { return s; }
  static std::string Encode(const std::string& s) { return s; }
};
struct CVariant { template<typename T> explicit CVariant(T&&) {} };
struct CGUIDialogProgress
{
  void Progress() {}
  bool IsCanceled() const { return false; }
};
enum class DialogResponse { CHOICE_YES, CHOICE_NO };
namespace HELPERS
{
static void ShowOKDialogText(const CVariant&, const CVariant&) { ++w.errors; }
[[maybe_unused]] static DialogResponse ShowYesNoDialogText(const CVariant&, const CVariant&) { ++w.questions; return DialogResponse::CHOICE_YES; }
}
#define TOAST_DISPLAY_TIME 5000L
struct CGUIDialogKaiToast
{
  enum eMessageType { Default, Info, Warning, Error };
  static void QueueNotification(eMessageType, const std::string&, const std::string& text, unsigned = 0, bool = true)
  { w.toasts.push_back(text); }
};
enum class EventLevel { Basic, Information, Warning, Error };
struct CEvent { std::string text; EventLevel level; };
struct CNotificationEvent : CEvent
{
  CNotificationEvent(int, const std::string& text, EventLevel level) : CEvent{text, level} {}
};
struct CMediaLibraryEvent : CEvent
{
  CMediaLibraryEvent(const MediaType&, const std::string&, int, const std::string& text, EventLevel level) : CEvent{text, level} {}
};
struct CEventLog
{
  template<typename T> void Add(const std::shared_ptr<T>& e, bool toast = false, bool = true)
  {
    w.events.push_back(e->text);
    w.levels.push_back(static_cast<int>(e->level));
    if (toast)
      w.toasts.push_back(e->text);
  }
};
struct Strings
{
  // an English text of Kodi and one of Hades, told apart
  std::string Get(int id) const { return id == 24147 ? "Failed to scan {0:s}: {1:s}" : "core " + std::to_string(id); }
};
struct Resources { const Strings& GetLocalizeStrings() const { static Strings s; return s; } };
struct CGUIUtils
{
  static std::string GetHadesString(unsigned core, unsigned estuary)
  {
    if (core == 24190 && estuary == 54250)
      return "Hecho {0:d} {1:d} {2:d} {3:d} {4:d}";
    if (core == 24191 && estuary == 54251)
      return "Fallo {0:s}: {1:s}";
    if (core == 62252 && estuary == 54252)
      return "Sin datos ({0:d})";
    return "?";
  }
};
struct AdvancedSettings { bool m_bVideoScannerIgnoreErrors; };
struct SettingsComponent { std::shared_ptr<AdvancedSettings> GetAdvancedSettings() { return std::make_shared<AdvancedSettings>(AdvancedSettings{w.ignoreErrors}); } };
struct CServiceBroker
{
  static CEventLog* GetEventLog() { static CEventLog e; return &e; }
  static const Resources& GetResourcesComponent() { static Resources r; return r; }
  static SettingsComponent* GetSettingsComponent() { static SettingsComponent s; return &s; }
};

// ---- files
static bool Starts(const std::string& s, const char* p) { return s.starts_with(p); }
struct URIUtils
{
  static std::string GetFileName(const std::string& p) { return p.substr(p.rfind('/') + 1); }
  static std::string GetDirectory(const std::string& p) { return p.substr(0, p.rfind('/') + 1); }
  static bool IsStack(const std::string& p) { return Starts(p, "stack://"); }
  static bool IsBlurayPath(const std::string& p) { return Starts(p, "bluray://"); }
  static bool IsBDFile(const std::string& p) { return !IsStack(p) && p.ends_with("index.bdmv"); }
};
struct CStackDirectory
{
  static std::string GetFirstStackedFile(const std::string& p) { return p.substr(8, p.find(" , ") - 8); }
};
struct CStreamDetails { std::string streams; };
struct CVideoInfoTag
{
  CStreamDetails m_streamDetails;
  bool nfo{false};
  bool HasStreamDetails() const { return !m_streamDetails.streams.empty(); }
  bool HasNFOStreamDetails() const { return nfo; }
};
struct CFileItem
{
  CFileItem() = default;
  CFileItem(const std::string& p, bool f) : path(p), folder(f) {}
  std::string path;
  bool folder{false};
  CVideoInfoTag tag;
  const std::string& GetPath() const { return path; }
  bool IsFolder() const { return folder; }
  void SetDynPath(const std::string& p) { path = p; }
  CVideoInfoTag* GetVideoInfoTag() { return &tag; }
  // a disc is known by the folder that holds BDMV, as CFileItem::GetSubtitleAnchorPath() has it
  std::string GetSubtitleAnchorPath() const
  {
    std::string p{path};
    if (const auto n = p.find("/BDMV/"); n != std::string::npos)
      p.resize(n);
    return Starts(p, "bluray://") ? p.substr(9) : p;
  }
};
struct CFileItemList
{
  std::vector<std::shared_ptr<CFileItem>> items;
  auto begin() const { return items.begin(); }
  auto end() const { return items.end(); }
};
enum { DIR_FLAG_DEFAULTS = 0, DIR_FLAG_READ_CACHE = 16 };
struct CUtil
{
  static void GetVideoBasePathAndFileName(const std::string& p, std::string& folder, std::string& name)
  { folder = URIUtils::GetDirectory(p); name = URIUtils::GetFileName(p); }
  static void CleanString(const std::string& in, std::string& title, std::string&, std::string&, bool, bool) { title = in; }
};
struct CDVDFileInfo
{
  static bool GetFileStreamDetails(CFileItem* item, int flags = 0, CStreamDetails* probed = nullptr)
  {
    w.probes.push_back(item->path);
    if (item->path.find("broken") != std::string::npos)
      return false;
    if (probed)
      probed->streams = "probed";
    AddExternalSubtitles(*item, {"probed"}, flags);
    return true;
  }
  static void AddExternalSubtitles(CFileItem& item, CStreamDetails streams, int flags = 0)
  {
    w.subtitles.push_back(item.GetSubtitleAnchorPath() + (flags == DIR_FLAG_READ_CACHE ? " cached " : " listed ") + streams.streams);
    item.tag.m_streamDetails.streams = streams.streams + "+srt";
  }
};

// ---- the scraper
struct CScraperUrl { std::string title; };
using MOVIELIST = std::vector<CScraperUrl>;
template<typename T> T FromFileItem(const CFileItem& item) { return {item.path}; }
namespace XFILE
{
struct IHttpClient {};
struct CDirectory
{
  static bool GetDirectory(const std::string& url, CFileItemList& items, const std::string&, int)
  {
    const auto a = url.find("title=") + 6;
    const std::string title{url.substr(a, url.find('&', a) - a)};
    w.searches.push_back(title);
    const int n{w.titles.contains(title) ? w.titles[title] : 0};
    if (n > 0)
      items.items.push_back(std::make_shared<CFileItem>(title, false));
    return n >= 0;
  }
};
}
namespace ADDON
{
#include "error.inc"
}
using ADDON::CScraperError;
struct CVersion { std::string asString() const { return "1"; } };
struct CScraper
{
  bool m_isPython{true};
  bool IsNoop() const { return false; }
  std::string ID() const { return "metadata.test"; }
  std::string Name() const { return ID(); }
  std::string Path() const { return ID(); }
  int Content() const { return 0; }
  CVersion Version() const { return {}; }
  std::string GetPathSettingsAsJSON() const { return "{}"; }
  std::vector<CScraperUrl> FindMovieUncached(XFILE::IHttpClient&, const std::string&, int, bool);
  std::vector<CScraperUrl> FindMovie(XFILE::IHttpClient& h, const std::string& t, int y, bool f) { return FindMovieUncached(h, t, y, f); }
};
using ScraperPtr = std::shared_ptr<CScraper>;
using namespace std::chrono_literals;
namespace CThread { [[maybe_unused]] static void Sleep(std::chrono::milliseconds) {} }
struct CVideoInfoDownloader
{
  explicit CVideoInfoDownloader(ScraperPtr s) : m_info(std::move(s)), m_http(std::make_unique<XFILE::IHttpClient>()) {}
  int InternalFindMovie(const std::string&, int, MOVIELIST&, bool cleanChars = true);
  int FindMovie(const std::string&, int, MOVIELIST&, CGUIDialogProgress* = nullptr);
  static void ShowErrorDialog(const ADDON::CScraperError&);
  // the thread of a search with a dialog, run at once
  enum { DO_NOTHING, FIND_MOVIE };
  void Create() { m_found = FindMovie(m_movieTitle, m_movieYear, m_movieList); m_state = DO_NOTHING; }
  bool IsRunning() const { return false; }
  void StopThread() {}
  void CloseThread() {}
  int m_state{DO_NOTHING}, m_movieYear{0}, m_found{0};
  std::string m_movieTitle;
  MOVIELIST m_movieList;
  ScraperPtr m_info;
  std::unique_ptr<XFILE::IHttpClient> m_http;
};
using XFILE::CDirectory;
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter" // (of the searches of an xml scraper, left out)
#include "scraper.inc"
#pragma GCC diagnostic pop

// ---- the scanner
// What a call that waits for a server of the network answers (NFS)
struct CWaitForServer
{
  static inline bool gaveUp{false};
  static bool GaveUp() { return gaveUp; }
};

struct CVideoInfoScanner
{
#include "summary.inc"
  int FindVideo(const std::string&, int, const ScraperPtr&, CScraperUrl&, CGUIDialogProgress*);
  bool IsStopping();
  static bool DownloadFailed(CGUIDialogProgress*);
  void NoteListed(const CFileItemList&);
  void NotAdded(ScanSummary::Type, const std::string&, bool);
  void ReportSummary() const;
  void Subtitles(CFileItem* pItem, const std::string& path);

  //! One video of a scan, as RetrieveVideoInfo() treats the answer; false: the scan stopped
  bool Video(const std::string& title, CGUIDialogProgress* progress = nullptr)
  {
    CScraperUrl url;
    const unsigned failed{m_failedLookups};
    const int found{FindVideo(title, 2001, std::make_shared<CScraper>(), url, progress)};
    if (found < 0)
      return false;
    if (found == 0)
      NotAdded(ScanSummary::Type::MOVIE, "/films/" + title + ".mkv", m_failedLookups != failed);
    else
      m_summary.added.push_back({ScanSummary::Type::MOVIE, "/films/" + title + ".mkv", title});
    return true;
  }

  ScanSummary m_summary;
  unsigned int m_failedLookups{0};
  bool m_bStop{false};
  std::optional<std::pair<std::string, CStreamDetails>> m_lastProbed;
  std::set<std::string, std::less<>> m_listedFolders;
};
#include "scanner.inc"
void CVideoInfoScanner::Subtitles(CFileItem* pItem, const std::string& path)
{
  CVideoInfoTag& movieDetails{*pItem->GetVideoInfoTag()};
#include "subtitles.inc"
}

static std::string Join(const std::vector<std::string>& v)
{
  std::string s;
  for (const auto& i : v)
    s += (s.empty() ? "" : " | ") + i;
  return s;
}
static void Same(const std::string& got, const std::string& want, const std::string& what) { Check(got == want, what + ": " + got); }

int main()
{
  // A scan in the background: the first search fails, the next finds nothing, the last finds its film
  {
    w = {};
    w.titles = {{"Fails", -1}, {"Nothing", 0}, {"Found", 1}};
    CVideoInfoScanner scan;
    Check(scan.Video("Fails") && scan.Video("Nothing") && scan.Video("Found"), "a scan with a failed search went on");
    Check(w.questions == 0 && w.errors == 0, "nothing was asked during a scan");
    Check(!scan.m_bStop && scan.m_failedLookups == 1, "one failed lookup was counted, for the folder to be looked at again");
    Same(Join(w.searches), "Fails | Nothing | Nothing | Found", "a failed search is not made again; one with no result is, once");
    Check(scan.m_summary.failed.size() == 1 && scan.m_summary.notFound.size() == 1 && scan.m_summary.added.size() == 1,
          "one failed, one was not found and one was added");
    Same(Join(w.events), "Fallo movie: Fails.mkv | Failed to scan movie: Nothing.mkv", "the event log has the two, each with its reason");
    Check(w.toasts.empty(), "no notification during the scan");
    scan.m_summary.existing.push_back({CVideoInfoScanner::ScanSummary::Type::EPISODE, "/e", {}});
    scan.m_summary.existing.push_back({CVideoInfoScanner::ScanSummary::Type::MOVIE, "/f", {}});
    scan.m_summary.unchangedDirectories = 7;
    scan.ReportSummary();
    Same(w.events.back(), "Hecho 1 2 7 1 1", "the event log has the totals at the end");
    Check(w.levels.back() == static_cast<int>(EventLevel::Warning), "the totals of a scan with failures are a warning");
    Same(Join(w.toasts), "Sin datos (1)", "one notification at the end, that says how many failed");
  }
  // Many failures: still one notification
  {
    w = {};
    CVideoInfoScanner scan;
    for (int i = 0; i < 16; ++i)
    {
      w.titles["F" + std::to_string(i)] = -1;
      scan.Video("F" + std::to_string(i));
    }
    scan.ReportSummary();
    Check(w.questions == 0 && w.toasts.size() == 1, "16 failures are one notification and no question");
    Same(Join(w.toasts), "Sin datos (16)", "with the number of failures");
  }
  // A server that does not answer: the scan ends there, and the video is not taken for one that failed
  {
    w = {};
    w.titles = {{"Fails", -1}};
    CWaitForServer::gaveUp = true;
    CVideoInfoScanner scan;
    Check(!scan.Video("Fails") && scan.m_bStop, "a server that does not answer ends the scan");
    Check(w.questions == 0 && scan.m_failedLookups == 0 && scan.m_summary.failed.empty() && w.events.empty(),
          "with no question, and nothing is said of the video");
    CWaitForServer::gaveUp = false;
  }
  // Nothing failed: the event log only
  {
    w = {};
    w.titles = {{"Found", 1}};
    CVideoInfoScanner scan;
    scan.Video("Found");
    scan.ReportSummary();
    Check(w.toasts.empty() && w.events.size() == 1 && w.levels[0] == static_cast<int>(EventLevel::Basic), "a scan with no failure shows nothing");
    scan.Video("Nothing");
    scan.ReportSummary();
    Check(w.toasts.empty() && w.levels.back() == static_cast<int>(EventLevel::Warning), "a video not found is a warning of the event log, not a notification");
  }
  // A refresh the person asked for, with its dialog
  {
    w = {};
    w.titles = {{"Fails", -1}};
    CGUIDialogProgress dialog;
    CVideoInfoScanner scan;
    Check(!scan.Video("Fails", &dialog) && w.errors == 1 && w.questions == 0, "a refresh with a dialog says the error and stops");
    Check(CVideoInfoScanner{}.Video("Nothing", &dialog) && w.errors == 1, "a refresh that finds nothing is no error");
    w.ignoreErrors = true;
    Check(CVideoInfoScanner{}.Video("Fails", &dialog) && w.errors == 1, "ignoreerrors still passes over it");
  }
  // The subtitles beside a video, with the streams it has
  const auto run = [](CVideoInfoScanner& s, const std::string& path, const std::string& streams, bool nfo = false)
  {
    CFileItem item{path, false};
    item.tag.m_streamDetails.streams = streams;
    item.tag.nfo = nfo;
    s.Subtitles(&item, path);
    return item.tag.m_streamDetails.streams;
  };
  {
    w = {};
    CVideoInfoScanner s;
    CFileItemList list;
    list.items = {std::make_shared<CFileItem>("/tv/Show/a.mkv", false), std::make_shared<CFileItem>("/films/Sub/", true)};
    s.NoteListed(list);
    Same(run(s, "/tv/Show/a.mkv", ""), "probed+srt", "a file is probed and given its subtitles");
    Same(run(s, "/tv/Show/a.mkv", ""), "probed+srt", "the second episode of the file has its streams and its own subtitles");
    Same(run(s, "/tv/Show/b.mkv", ""), "probed+srt", "another file is probed");
    Same(Join(w.probes), "/tv/Show/a.mkv | /tv/Show/b.mkv", "a file of two episodes is probed once");
    Same(Join(w.subtitles), "/tv/Show/a.mkv cached probed | /tv/Show/a.mkv cached probed | /tv/Show/b.mkv cached probed",
         "in the listing the scan took");
    w.subtitles.clear();
    run(s, "/films/c.mkv", "");
    Same(Join(w.subtitles), "/films/c.mkv listed probed", "a folder the scan did not list is listed");
    Same(run(s, "/films/broken.mkv", ""), "", "a file that cannot be read has no streams");
    Same(run(s, "/films/broken.mkv", ""), "", "nor those of the file before it");
  }
  {
    w = {};
    CVideoInfoScanner s;
    Same(run(s, "/films/Film/BDMV/index.bdmv", "disc"), "disc+srt", "a Blu-ray folder has the subtitles beside it");
    Same(run(s, "bluray:///films/Film/BDMV/PLAYLIST/00800.mpls", "list"), "list+srt", "and so has a playlist of it");
    Same(run(s, "stack:///films/Film 1/BDMV/index.bdmv , /films/Film 2/BDMV/index.bdmv", "stack"), "stack+srt", "and a stack of them, those of the first disc");
    Same(Join(w.subtitles), "/films/Film listed disc | /films/Film listed list | /films/Film 1 listed stack", "looked for where the player looks, afresh");
    Check(w.probes.empty(), "without opening the disc");
    w.subtitles.clear();
    Same(run(s, "/films/Film/BDMV/index.bdmv", "nfo", true), "nfo", "what an nfo says is left");
    Same(run(s, "/films/Film/VIDEO_TS/VIDEO_TS.IFO", "dvd"), "dvd", "a dvd, which plays none, is left");
    Same(run(s, "stack:///films/a.mkv , /films/b.mkv", "files"), "files", "and so are streams that were there");
    Check(w.subtitles.empty() && w.probes.empty(), "nothing is looked for then");
  }
  if (s_failed)
    std::printf("FAILED: %d of %d\n", s_failed, s_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", s_checks, s_checks);
  return s_failed != 0;
}
