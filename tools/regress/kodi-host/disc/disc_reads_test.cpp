// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The optical disc, its tray and the unmounting of a removable drive off the threads that draw the menus and run the
// application, on Linux: the code of CMediaManager and of CDetectDVDMedia (disc_reads_gen.py takes it from the tree)
// over a drive, a storage provider and a video database made here. The drive answers when the test says so, so what
// waits for it is seen to wait.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <unistd.h>

#define HAS_OPTICAL_DRIVE 1
#define HAVE_LIBBLURAY 1
#define TARGET_POSIX 1
#define TARGET_LINUX 1

using namespace std::chrono_literals;
using CCriticalSection = std::recursive_mutex;

int checks = 0, failed = 0;
void Check(bool ok, const char* what)
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::printf("FAIL: %s\n", what);
  }
}

template<class F>
bool Until(F condition, std::chrono::milliseconds limit = 4s)
{
  const auto end{std::chrono::steady_clock::now() + limit};
  while (!condition())
  {
    if (std::chrono::steady_clock::now() > end)
      return false;
    std::this_thread::sleep_for(2ms);
  }
  return true;
}

// A door that what passes through it finds open or closed
class Gate
{
public:
  void Close() { Set(false); }
  void Open() { Set(true); }
  void Pass()
  {
    std::unique_lock lock(m_section);
    ++m_waiting;
    m_changed.wait(lock, [this] { return m_open; });
    --m_waiting;
  }
  int Waiting()
  {
    std::unique_lock lock(m_section);
    return m_waiting;
  }

private:
  void Set(bool open)
  {
    {
      std::unique_lock lock(m_section);
      m_open = open;
    }
    m_changed.notify_all();
  }
  std::mutex m_section;
  std::condition_variable m_changed;
  bool m_open{true};
  int m_waiting{0};
};

// ---------------------------------------------------------------------------------------- what Kodi has around it
constexpr int LOGDEBUG = 0, LOGINFO = 1, LOGWARNING = 2, LOGERROR = 3;
struct CLog
{
  template<class... A>
  static void Log(A&&...)
  {
  }
  template<class... A>
  static void LogF(A&&...)
  {
  }
};
constexpr int GUI_MSG_NOTIFY_ALL = 1, GUI_MSG_UPDATE_SOURCES = 2, GUI_MSG_REMOVED_MEDIA = 3;
struct CGUIMessage
{
  CGUIMessage(int, int, int, int what) : what(what) {}
  void SetStringParam(const std::string&) {}
  int what;
};
std::atomic<int> sourceUpdates{0};
struct WindowManager
{
  void SendThreadMessage(CGUIMessage& message)
  {
    if (message.what == GUI_MSG_UPDATE_SOURCES)
      ++sourceUpdates;
  }
};
struct CGUIComponent
{
  WindowManager& GetWindowManager() { return manager; }
  WindowManager manager;
};
struct CJob
{
  enum PRIORITY
  {
    PRIORITY_HIGH
  };
};
// Every job on a thread of its own, as Kodi's job manager does with those of high priority
struct JobManager
{
  void Submit(std::function<void()> work, CJob::PRIORITY)
  {
    std::unique_lock lock(section);
    ++submitted;
    ++running;
    threads.emplace_back(
        [this, work = std::move(work)]
        {
          work();
          --running;
        });
  }
  bool Idle()
  {
    return Until([this] { return running == 0; }, 15s);
  }
  std::mutex section;
  bool IsRunning() const { return !closing; }
  std::vector<std::jthread> threads;
  std::atomic<int> submitted{0}, running{0};
  std::atomic<bool> closing{false};
};
struct AppMessenger
{
  bool IsProcessThread() const { return true; }
};
struct Strings
{
  std::string Get(int id) const { return "#" + std::to_string(id); }
};
struct Resources
{
  Strings GetLocalizeStrings() const { return {}; }
};
class CMediaManager;
struct CServiceBroker
{
  static CMediaManager& GetMediaManager();
  static JobManager* GetJobManager();
  static CGUIComponent* GetGUI();
  static AppMessenger* GetAppMessenger();
  static Resources GetResourcesComponent() { return {}; }
};
struct CURL
{
  explicit CURL(std::string url) : url(std::move(url)) {}
  static std::string GetRedacted(const std::string& path) { return path; }
  void SetHostName(const std::string& name) { host = name; }
  void SetFileName(const std::string& name) { file = name; }
  std::string Get() const { return url + host + "/" + file; }
  std::string url, host, file;
};
struct URIUtils
{
  static bool IsRemote(const std::string& path) { return path.starts_with("smb://"); }
  static bool IsBlurayPath(const std::string& path) { return path.starts_with("bluray://"); }
  static void RemoveSlashAtEnd(std::string& path)
  {
    if (path.ends_with('/'))
      path.pop_back();
  }
  static std::string GetFileName(const std::string& path) { return path.substr(path.rfind('/') + 1); }
  static std::string AddFileToFolder(const std::string& a, const std::string& b) { return a + "/" + b; }
};
struct StringUtils
{
  template<class A, class B>
  static std::string Format(const char*, const A& a, const B& b)
  {
    return "removable://" + a + "_" + b;
  }
};
namespace UTILS::DISCS
{
enum class DiscType
{
  UNKNOWN,
  DVD,
  BLURAY
};
struct DiscInfo
{
  DiscType type{DiscType::UNKNOWN};
  std::string name, serial;
  bool empty() const { return name.empty() && serial.empty(); }
};
} // namespace UTILS::DISCS
struct CCdInfo
{
  bool IsAudio(int) const { return false; }
  bool IsISOUDF(int) const { return false; }
  bool IsISOHFS(int) const { return false; }
  bool IsIso9660(int) const { return false; }
  bool IsIso9660Interactive(int) const { return false; }
};
struct Player
{
  std::string GetPath() const { return "file"; }
};
struct Application
{
  Player CurrentUnstackedItem() const { return {}; }
  void StopPlaying() { ++stopped; }
  int stopped{0};
} g_application;

const std::thread::id mainThread{std::this_thread::get_id()};
constexpr unsigned int TOAST_DISPLAY_TIME = 5000;
struct CGUIDialogKaiToast
{
  enum eMessageType
  {
    Info,
    Warning
  };
  static void QueueNotification(eMessageType type, const std::string& caption, const std::string& text,
                                unsigned int = 0, bool = true)
  {
    shown += (type == Info ? "info " : "warning ") + caption + ": " + text + ";";
  }
  static inline std::string shown;
};
struct CGUIDialogBusy
{
  static bool WaitDetached(const std::function<void(const std::atomic<bool>&)>& work, unsigned int, bool allowCancel)
  {
    cancellable = allowCancel;
    const std::atomic<bool> stop{false};
    std::atomic<bool> done{false};
    std::jthread worker{[&]
                        {
                          work(stop);
                          done = true;
                        }};
    while (!done)
    {
      ++frames;
      std::this_thread::sleep_for(2ms);
    }
    return true;
  }
  static inline std::atomic<int> frames{0};
  static inline bool cancellable{false};
};
std::string chosenPlaylist; // what the video database has for the disc
std::mutex databaseSection;
struct CVideoDatabase
{
  bool Open()
  {
    if (std::this_thread::get_id() == mainThread)
      ++openedOnMain;
    return true;
  }
  void Close() {}
  std::string GetRemovableBlurayPath(const std::string& id)
  {
    std::unique_lock lock(databaseSection);
    return id == "bluray://removable://FILM_1/BDMV/index.bdmv" ? chosenPlaylist : "";
  }
  static inline std::atomic<int> openedOnMain{0};
};

enum class DriveState
{
  NONE,
  OPEN,
  NOT_READY,
  READY,
  CLOSED_NO_MEDIA,
  CLOSED_MEDIA_PRESENT,
  CLOSED_MEDIA_UNDEFINED
};
enum class TrayState
{
  UNDEFINED,
  OPEN,
  CLOSED_NO_MEDIA,
  CLOSED_MEDIA_PRESENT
};
enum class SourceType
{
  OPTICAL_DISC
};
struct CMediaSource
{
  std::string strPath, strDevicePath;
  SourceType m_iDriveType{SourceType::OPTICAL_DISC};
};
struct IDiscDriveHandler
{
};

// The drive and what the OS mounts of it
struct Storage
{
  void GetRemovableDrives(std::vector<CMediaSource>& drives)
  {
    std::unique_lock lock(section);
    if (!mount.empty())
      drives.push_back({mount, device});
  }
  bool Eject(const std::string&)
  {
    ++unmounts;
    unmounting.Pass();
    if (used)
      return false;
    Mount("");
    return true;
  }
  bool PumpDriveChangeEvents(CMediaManager*)
  {
    ++pumps;
    return false;
  }
  std::string GetFirstOpticalDeviceFileName() { return device; }
  void Mount(const std::string& path)
  {
    std::unique_lock lock(section);
    mount = path;
  }
  std::mutex section;
  std::string mount, device;
  std::atomic<bool> used{false}; // by somebody that has a file of it open
  Gate unmounting;
  std::atomic<int> unmounts{0}, pumps{0};
};

enum class HasBlurayPlaylist
{
  UNKNOWN,
  YES,
  NO
};

class CMediaManager
{
public:
  std::string GetDiskUniqueId(const std::string& devicePath = "", bool polling = false);
  bool HasMediaBlurayPlaylist(const std::string& devicePath = "");
  void ResetBlurayPlaylistStatus();
  bool Eject(const std::string& mountpath);
  void DiscArrived();
  void DiscGone();
  void ProcessEvents();
  void OperateTray(const std::string& devicePath,
                   const std::function<bool(IDiscDriveHandler&, const std::string&)>& operation,
                   bool mayOpen);
  uint64_t BumpDiscGeneration(const std::string& devicePath);
  uint64_t DiscGeneration(const std::string& devicePath);

  // As Kodi's: the drive by the name its tray has, the rest as it comes
  std::string TranslateDevicePath(const std::string& path, bool = false) const { return path.empty() ? tray : path; }
  std::shared_ptr<CCdInfo> GetCdInfo(const std::string& = "") { return std::make_shared<CCdInfo>(); }
  bool IsAudio(const std::string& = "") { return audio; }

  UTILS::DISCS::DiscInfo GetDiscInfo(const std::string& path)
  {
    ++reads;
    if (std::this_thread::get_id() == mainThread)
      ++readsOnMain; // which nobody would be there to open the gate for
    else
      reading.Pass();
    // A Blu-ray is recognised by its BDMV folder, which a device node does not have
    return path == "/media/FILM" ? UTILS::DISCS::DiscInfo{UTILS::DISCS::DiscType::BLURAY, "FILM", "1"}
                                 : UTILS::DISCS::DiscInfo{};
  }

  std::string tray;
  bool audio{false};
  bool played{false}; // what plays is on the disc
  Gate reading;
  std::atomic<int> reads{0}, readsOnMain{0};

  std::unique_ptr<Storage> m_platformStorage{std::make_unique<Storage>()};
  std::shared_ptr<IDiscDriveHandler> m_platformDiscDriveHander{std::make_shared<IDiscDriveHandler>()};
  CCriticalSection m_CritSecStorageProvider, m_muAutoSource;

private:
  struct DiscInfoCacheEntry
  {
    UTILS::DISCS::DiscInfo info;
    std::string label;
    std::chrono::steady_clock::time_point expires{std::chrono::steady_clock::time_point::max()};
  };
  DiscInfoCacheEntry GetCachedDiscInfo(const std::string& mediaPath, bool polling = false);
  void CacheDiscInfo(const std::string& mediaPath, DiscInfoCacheEntry& entry, uint64_t generation);
  void FillBlurayPlaylistStatus(const std::string& devicePath, uint64_t generation);
  std::vector<std::string> GetDiscMountPoints(const std::string& translatedDevicePath);
  static void SendSourcesUpdate();
  bool IsPlayingFromDrive(const std::string&) const { return played; }
  void ResetDriveCaches(const std::string&) {}
  void RemoveDiscInfo(const std::string&) {}
  std::set<std::string> GetRemovableDrivePaths() const { return {}; }
  uint64_t DiscGenerationLocked(const std::string& path) const
  {
    const auto it{m_discGeneration.find(path)};
    return it != m_discGeneration.end() ? it->second : 0;
  }

  std::map<std::string, uint64_t> m_discGeneration;
  std::set<std::string> m_trayBusy;
  std::map<std::string, DiscInfoCacheEntry> m_mapDiscInfo;
  std::set<std::string> m_removableDrivePaths;
  uint64_t m_discInfoGeneration{0};
  CCriticalSection m_discInfoSection;
  std::set<std::string> m_discInfoFilling;
  CCriticalSection m_discReadSection;
  uint64_t m_discChanges{0};
  bool m_playlistStatusFilling{false};
  uint64_t m_playlistStatusGeneration{0};
  std::chrono::steady_clock::time_point m_playlistStatusRetry{};
  std::atomic<HasBlurayPlaylist> m_hasBlurayPlaylist{HasBlurayPlaylist::UNKNOWN};
};

namespace MEDIA_DETECT
{
class CDetectDVDMedia
{
public:
  void UpdateDvdrom();
  static void WaitMediaReady();
  DriveState PollDriveState()
  {
    asking.Pass();
    return answer;
  }
  static void DetectMediaType() {}
  static void SetNewDVDShareUrl(const std::string&, bool, const std::string&) {}
  void Clear() {}

  Gate asking;
  DriveState answer{DriveState::CLOSED_NO_MEDIA};
  static inline CCriticalSection m_muReadingMedia, m_muDetect;
  static inline std::atomic<DriveState> m_DriveState{DriveState::NONE};
  bool m_bStartup{true}, m_bAutorun{false};
  TrayState m_TrayState{TrayState::UNDEFINED}, m_LastTrayState{TrayState::UNDEFINED};
};
} // namespace MEDIA_DETECT
using namespace MEDIA_DETECT;

std::unique_ptr<CMediaManager> media;
std::unique_ptr<JobManager> jobs;
CGUIComponent gui;
AppMessenger messenger;
CMediaManager& CServiceBroker::GetMediaManager() { return *media; }
JobManager* CServiceBroker::GetJobManager() { return jobs.get(); }
CGUIComponent* CServiceBroker::GetGUI() { return &gui; }
AppMessenger* CServiceBroker::GetAppMessenger() { return &messenger; }

bool IsSameDevice(const std::string& a, const std::string& b)
{
  std::error_code ec;
  return std::filesystem::canonical(a, ec) == std::filesystem::canonical(b, ec);
}
void RunOnAppThread(const std::function<void()>& work) { work(); }

#include "manager.inc"
#include "detect.inc"

// ------------------------------------------------------------------------------------------------------ the checks
const std::string FILM{"/media/FILM"};
const std::string ID{"bluray://removable://FILM_1/BDMV/index.bdmv"};
std::filesystem::path folder;

void Fresh()
{
  jobs.reset(); // joins what is left
  media = std::make_unique<CMediaManager>();
  jobs = std::make_unique<JobManager>();
  media->tray = folder / "cdrom";
  media->m_platformStorage->device = folder / "sr0";
  CVideoDatabase::openedOnMain = 0;
  sourceUpdates = 0;
}

void Sources()
{
  Fresh();
  media->reading.Close();
  std::string first{"unset"};
  std::atomic<bool> listed{false};
  // Listing the sources, several times while the disc is still being read
  first = media->GetDiskUniqueId(FILM, true);
  for (int i = 0; i < 5; ++i)
    media->GetDiskUniqueId(FILM, true);
  listed = true;
  Check(listed && first.empty(), "the sources are listed while the disc is read");
  Check(Until([] { return media->reading.Waiting() > 0; }), "a job reads the disc");
  Check(jobs->submitted == 1, "one job reads it, however often it is listed");
  Check(sourceUpdates == 0, "the sources are not listed again before it was read");
  media->reading.Open();
  Check(jobs->Idle(), "the job ends");
  Check(sourceUpdates == 1, "the sources are listed again once it was read");
  Check(media->GetDiskUniqueId(FILM, true) == ID, "and then by what the disc said");
  Check(media->reads == 1 && media->readsOnMain == 0, "it was read once, and not by the menus");

  Check(media->GetDiskUniqueId(FILM) == ID && media->reads == 2,
        "whoever is about to use the disc has it asked again");

  const int before{jobs->submitted};
  Check(media->GetDiskUniqueId("/media/DATA", true).empty() && jobs->Idle(), "a data disc has no name");
  Check(sourceUpdates == 1, "and nothing is listed again for it");
  media->GetDiskUniqueId("/media/DATA", true);
  Check(jobs->submitted == before + 1, "nor is it read again at once");
}

void Playlist()
{
  Fresh();
  {
    std::unique_lock lock(databaseSection);
    chosenPlaylist = "bluray://film/BDMV/PLAYLIST/00800.mpls";
  }
  media->m_platformStorage->Mount(FILM);
  media->reading.Close();
  Check(!media->HasMediaBlurayPlaylist() && !media->HasMediaBlurayPlaylist(),
        "nothing is known of the playlist while the disc is read");
  Check(jobs->submitted == 1, "one job finds it out");
  Check(Until([] { return media->reading.Waiting() > 0; }), "by reading the disc");
  media->reading.Open();
  Check(jobs->Idle() && media->HasMediaBlurayPlaylist(), "the playlist chosen before is known where the disc is mounted");
  Check(media->readsOnMain == 0 && CVideoDatabase::openedOnMain == 0, "the menus read neither disc nor database");
  const int before{jobs->submitted};
  media->HasMediaBlurayPlaylist();
  Check(jobs->submitted == before, "and do not ask again");

  media->DiscGone();
  media->m_platformStorage->Mount("");
  Check(!media->HasMediaBlurayPlaylist() && jobs->Idle(), "it goes with the disc");
  Check(media->GetDiskUniqueId(FILM, true).empty() && jobs->Idle(), "and so does its name");
  const int alone{jobs->submitted};
  media->HasMediaBlurayPlaylist();
  Check(jobs->submitted == alone, "a disc that is not mounted yet is not looked for at every frame");

  // A playlist is chosen while the disc is still read for whether there was one
  Fresh();
  {
    std::unique_lock lock(databaseSection);
    chosenPlaylist.clear();
  }
  media->m_platformStorage->Mount(FILM);
  media->reading.Close();
  media->HasMediaBlurayPlaylist();
  Until([] { return media->reading.Waiting() > 0; });
  media->ResetBlurayPlaylistStatus();
  media->reading.Open();
  jobs->Idle();
  {
    std::unique_lock lock(databaseSection);
    chosenPlaylist = "bluray://film/BDMV/PLAYLIST/00800.mpls";
  }
  media->HasMediaBlurayPlaylist();
  jobs->Idle();
  Check(media->HasMediaBlurayPlaylist(), "an answer from before the choice is not kept");
}

void Arrival()
{
  Fresh();
  media->DiscArrived();
  std::this_thread::sleep_for(100ms);
  Check(media->reads == 0, "a disc is not read before it is mounted");
  media->m_platformStorage->Mount(FILM);
  Check(Until([] { return media->reads == 1; }), "and is as soon as it is");
  Check(jobs->Idle() && media->GetDiskUniqueId(FILM, true) == ID && media->reads == 1 && media->readsOnMain == 0,
        "it is known when it is played");
  media->m_platformStorage->Mount("");
  media->DiscArrived();
  Check(media->GetDiskUniqueId(FILM, true).empty(), "the next disc does not take its name, even if nobody saw it leave");
  media->m_platformStorage->Mount(FILM);
  jobs->Idle();

  Fresh();
  media->DiscArrived();
  std::this_thread::sleep_for(50ms);
  media->DiscGone();
  std::this_thread::sleep_for(300ms);
  media->m_platformStorage->Mount(FILM);
  Check(jobs->Idle() && media->reads == 0, "nobody waits for a disc that was taken out");

  Fresh();
  media->DiscArrived();
  std::this_thread::sleep_for(50ms);
  Check(jobs->running == 1, "a disc that is not mounted yet is waited for");
  jobs->closing = true;
  Check(Until([] { return jobs->running == 0; }, 1s) && media->reads == 0, "but not to close Kodi");

  Fresh();
  media->audio = true;
  const int before{jobs->submitted};
  media->DiscArrived();
  Check(jobs->submitted == before, "a disc of audio is not mounted, so nobody waits for it");
}

void Tray()
{
  Fresh();
  std::atomic<int> moved{0};
  const auto open{[&moved](IDiscDriveHandler&, const std::string&)
                  {
                    ++moved;
                    return true;
                  }};
  media->m_platformStorage->Mount(FILM);
  media->reading.Close();
  media->GetDiskUniqueId(FILM, true);
  Until([] { return media->reading.Waiting() > 0; });
  media->OperateTray("", open, true);
  std::this_thread::sleep_for(400ms);
  Check(media->m_platformStorage->unmounts == 0 && moved == 0, "the tray waits for a read of the disc");

  // From here the OS takes its time to let go of the disc
  media->m_platformStorage->unmounting.Close();
  media->reading.Open();
  Check(Until([] { return media->m_platformStorage->unmounts == 1; }), "and unmounts it after that");
  std::atomic<bool> looked{false};
  std::jthread application{[&looked]
                           {
                             media->ProcessEvents();
                             looked = true;
                           }};
  Check(Until([&looked] { return looked.load(); }, 1s) && media->m_platformStorage->pumps == 0,
        "the application does not wait for the unmount");
  const uint64_t before{media->DiscGeneration((folder / "sr0").string())};
  media->m_platformStorage->unmounting.Open();
  application.join();
  Check(jobs->Idle() && moved == 1, "the tray opens");
  Check(media->DiscGeneration((folder / "sr0").string()) == before + 1,
        "the disc that left is that of the event, whatever the drive is called");
  const int pumps{media->m_platformStorage->pumps};
  media->ProcessEvents();
  Check(media->m_platformStorage->pumps == pumps + 1, "what happened meanwhile is looked at the next time");

  // Asked twice while it moves, as when a button is pressed again: it goes one way
  Fresh();
  moved = 0;
  g_application.stopped = 0;
  media->m_platformStorage->Mount(FILM);
  media->m_platformStorage->unmounting.Close();
  media->OperateTray("", open, true);
  media->OperateTray("", open, true);
  Until([] { return media->m_platformStorage->unmounting.Waiting() > 0; });
  media->m_platformStorage->unmounting.Open();
  Check(jobs->Idle() && moved == 1, "asked again while it moves, the tray does not turn back");
  media->OperateTray("", open, true);
  Check(jobs->Idle() && moved == 2, "and it moves the next time");
  Check(g_application.stopped == 0, "what plays from elsewhere goes on");
  media->played = true;
  media->OperateTray("", open, false);
  Check(jobs->Idle() && g_application.stopped == 0, "closing it stops nothing");
  media->OperateTray("", open, true);
  Check(jobs->Idle() && g_application.stopped == 1, "what plays from the disc stops before the tray opens");

  const uint64_t inside{media->DiscGeneration((folder / "sr0").string())};
  media->OperateTray("", [](IDiscDriveHandler&, const std::string&) { return false; }, true);
  Check(jobs->Idle() && media->DiscGeneration((folder / "sr0").string()) == inside,
        "a drive that keeps its disc has not lost it");
}

void Removable()
{
  // What was copied to a USB drive is written as it is unmounted
  Fresh();
  CGUIDialogBusy::frames = 0;
  CGUIDialogKaiToast::shown.clear();
  media->m_platformStorage->Mount("/media/STICK");
  media->m_platformStorage->unmounting.Close();
  std::jthread written{[]
                       {
                         Until([] { return CGUIDialogBusy::frames >= 50; }, 1s);
                         media->m_platformStorage->unmounting.Open();
                       }};
  const bool removed{media->Eject("/media/STICK/")};
  Check(removed && CGUIDialogBusy::frames >= 50, "the interface goes on while the drive is written to");
  Check(!CGUIDialogBusy::cancellable, "and there is no leaving it half way");
  Check(CGUIDialogKaiToast::shown == "info #13023: STICK;", "the user is told that it can be unplugged");
  Check(sourceUpdates == 1, "and it is not listed any more");
  written.join();

  Fresh();
  CGUIDialogKaiToast::shown.clear();
  media->m_platformStorage->Mount("/media/STICK");
  media->m_platformStorage->used = true;
  Check(!media->Eject("/media/STICK") && CGUIDialogKaiToast::shown == "warning STICK: #66630;",
        "the user is told that it is still in use");
  Check(sourceUpdates == 0, "and it stays in the list");
}

void Drive()
{
  Fresh();
  CDetectDVDMedia drive;
  drive.asking.Close();
  std::jthread watcher{[&drive] { drive.UpdateDvdrom(); }};
  Check(Until([&drive] { return drive.asking.Waiting() > 0; }), "the drive is asked");
  // As the name of the disc is read at every frame
  const bool readable{CDetectDVDMedia::m_muReadingMedia.try_lock()};
  if (readable)
    CDetectDVDMedia::m_muReadingMedia.unlock();
  Check(readable, "the menus do not wait for a drive that does not answer");
  std::atomic<bool> ready{false};
  std::jthread reader{[&ready]
                      {
                        CDetectDVDMedia::WaitMediaReady();
                        ready = true;
                      }};
  std::this_thread::sleep_for(100ms);
  Check(!ready, "who needs the disc detected does");
  drive.asking.Open();
  watcher.join();
  reader.join();
  Check(ready && CDetectDVDMedia::m_DriveState == DriveState::CLOSED_NO_MEDIA, "and the answer is published");
}

int main(int, char** argv)
{
  folder = std::filesystem::path{argv[0]}.parent_path() / "dev";
  std::filesystem::create_directories(folder);
  std::fclose(std::fopen((folder / "sr0").c_str(), "w"));
  std::error_code ec;
  std::filesystem::create_symlink("sr0", folder / "cdrom", ec);
  folder = std::filesystem::canonical(folder);

  Sources();
  Playlist();
  Arrival();
  Tray();
  Removable();
  Drive();
  jobs.reset();
  if (failed == 0)
    std::printf("ALL PASSED: %d of %d\n", checks, checks);
  else
    std::printf("FAILED: %d of %d\n", failed, checks);
  return failed != 0;
}
