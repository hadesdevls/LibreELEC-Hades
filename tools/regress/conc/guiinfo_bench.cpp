// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// CGUIInfoManager's playing item, and what its providers keep of it, changed and read by several
// threads at once. The application's thread changes them as Kodi does (playback starts and stops,
// the information of the item changes, the streams change, a slide show moves on) and processes its
// messages; another thread changes the item as the threads of ID3 tags, RDS, PVR's timers and
// AirTunes do; others read it as Python add-ons (xbmc.getInfoLabel(), xbmc.getInfoImage()),
// JSON-RPC (a copy of the item's tags) and jobs (a condition on a list item) do. Linked with the
// objects of a kodi.bin built by tsan-kodi.sh in place of Kodi's main() (guiinfo.sh).
//
// The windows mode does the same with the interface: the application's thread, holding the frame
// move guard and letting it go once a round as CApplication::FrameMove() does, changes a window's
// property, a control's visibility and a list item, adds and deletes a window and evaluates a
// condition; other threads read them as add-ons, JSON-RPC and jobs do. Then a Python thread that
// holds its interpreter lock reads a window while the application's thread holds the guard and
// takes that lock, and a thread reads a window while the application's thread waits for it
// (CFrameMoveGuardExit, built with GUIINFO_HAS_EXIT).
//
//   guiinfo_bench race <milliseconds>   every thread at once (for ThreadSanitizer), then the order
//                                       of the changes asked by another thread; BENCH lines
//   guiinfo_bench windows <milliseconds>  the windows mode (for ThreadSanitizer); BENCH lines
//   guiinfo_bench measure <calls>       the time of the reads on the application's thread and on
//                                       another one (a kodi.bin built without the sanitizer);
//                                       MEASURE lines
#include "FileItem.h"
#include "GUIInfoManager.h"
#include "ServiceBroker.h"
#include "ServiceManager.h"
#include "application/AppEnvironment.h"
#include "application/AppParams.h"
#include "application/Application.h"
#include "application/FrameMoveGuardLock.h"
#include "cores/VideoPlayer/Interface/StreamInfo.h"
#include "filesystem/SpecialProtocol.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIControlGroup.h"
#include "guilib/GUIListItem.h"
#include "guilib/GUIWindow.h"
#include "guilib/GUIWindowManager.h"
#include "guilib/WindowIDs.h"
#include "guilib/guiinfo/GUIInfoProviders.h"
#include "guilib/guiinfo/PicturesGUIInfo.h"
#include "interfaces/AnnouncementManager.h"
#include "interfaces/info/Info.h"
#include "interfaces/info/InfoBool.h"
#include "interfaces/legacy/LanguageHook.h"
#include "interfaces/legacy/ModuleXbmc.h"
#include "messaging/ApplicationMessenger.h"
#include "music/tags/MusicInfoTag.h"
#include "profiles/Profile.h"
#include "profiles/ProfileManager.h"
#include "settings/SettingsComponent.h"
#include "utils/log.h"
#include "video/VideoInfoTag.h"
#include "windowing/GraphicContext.h"
#include "windowing/WinSystem.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

namespace
{
using Clock = std::chrono::steady_clock;

// Longer than the buffer of a std::string, so that each one lives on the heap: a read of a freed
// one is a read of freed memory
const std::array<std::string, 4> TITLES = {
    "The first title of the bench, long enough for the heap",
    "The second title of the bench, long enough for the heap",
    "The third title of the bench, long enough for the heap",
    "The fourth title of the bench, long enough for the heap"};
const std::array<std::string, 2> VIDEO_CODECS = {"hevc main 10 of the bench, on the heap",
                                                 "h264 high of the bench, on the heap too"};
const std::array<std::string, 2> AUDIO_CODECS = {"truehd atmos of the bench, on the heap",
                                                 "eac3 joc of the bench, on the heap too"};
const std::array<std::string, 2> SUBTITLE_CODECS = {"subrip of the bench, on the heap",
                                                    "pgs of the bench, on the heap too"};

// What an add-on asks for: the playing item, its streams, the slide shown
const std::array<const char*, 13> LABELS = {"VideoPlayer.Title",
                                            "VideoPlayer.Plot",
                                            "Player.Title",
                                            "Player.Filename",
                                            "Player.FolderPath",
                                            "MusicPlayer.Title",
                                            "MusicPlayer.Artist",
                                            "VideoPlayer.VideoCodec",
                                            "VideoPlayer.AudioCodec",
                                            "MusicPlayer.Codec",
                                            "Slideshow.Filename",
                                            "System.Time",
                                            "$INFO[VideoPlayer.Title] - $INFO[Player.Filename]"};

std::unique_ptr<CGUIComponent> g_gui;
std::atomic<bool> g_stop{false};
std::atomic<long> g_invalid{0};
std::atomic<long> g_titles{0};
std::atomic<long> g_roundsGui{0};
std::atomic<long> g_roundsAddon{0};
std::atomic<long> g_roundsRpc{0};
std::atomic<long> g_roundsOther{0};
std::atomic<long> g_roundsJob{0};

std::string VideoPath(int n)
{
  return "/storage/videos/bench-video-" + std::to_string(n) + ".mkv";
}

CFileItem MakeVideo(int n)
{
  CFileItem item(VideoPath(n), false);
  const std::string& title = TITLES[static_cast<size_t>(n) % TITLES.size()];
  item.SetLabel(title);
  CVideoInfoTag* tag = item.GetVideoInfoTag();
  tag->m_strTitle = title;
  tag->m_strPlot = title + ": its plot";
  tag->m_strFileNameAndPath = item.GetPath();
  item.GetMusicInfoTag()->SetTitle(title);
  item.GetMusicInfoTag()->SetArtist("The artist of the bench, long enough for the heap");
  // with a thumb the video provider loads no art (no database)
  item.SetArt("thumb", "/storage/thumbs/bench-video-" + std::to_string(n) + ".jpg");
  return item;
}

void ProcessMessages()
{
  CServiceBroker::GetAppMessenger()->ProcessMessages();
}

// The application's thread. Each change has its own function, so that a report names it.

__attribute__((noinline)) void GuiChangeItem(CGUIInfoManager& im, int n)
{
  switch (n % 4)
  {
    case 0: // a playback starts
      im.SetCurrentItem(MakeVideo(n));
      break;
    case 1: // the information of the item changes
      im.UpdateCurrentItem(MakeVideo(n + 1));
      break;
    case 2: // the thumb of a song played by AirTunes
      im.SetCurrentAlbumThumb("/storage/thumbs/missing-" + std::to_string(n) + ".jpg");
      break;
    default: // the playback stops
      im.ResetCurrentItem();
      break;
  }
}

__attribute__((noinline)) void GuiChangeStreams(CGUIInfoManager& im, int n)
{
  const size_t i = static_cast<size_t>(n) % 2;
  VideoStreamInfo video;
  video.codecName = VIDEO_CODECS[i];
  AudioStreamInfo audio;
  audio.codecName = AUDIO_CODECS[i];
  SubtitleStreamInfo subtitle;
  subtitle.codecName = SUBTITLE_CODECS[i];
  im.GetInfoProviders().UpdateAVInfo(audio, video, subtitle);
}

__attribute__((noinline)) void GuiChangeSlide(CGUIInfoManager& im, int n)
{
  auto& pictures = im.GetInfoProviders().GetPicturesInfoProvider();
  if (n % 2)
  {
    CFileItem slide("/storage/pictures/bench-picture-" + std::to_string(n) + "-of-the-show.jpg",
                    false);
    pictures.SetCurrentSlide(&slide);
  }
  else
    pictures.SetCurrentSlide(nullptr);
}

__attribute__((noinline)) void GuiProcessMessages()
{
  ProcessMessages();
}

__attribute__((noinline)) long GuiReadLabels(CGUIInfoManager& im, const std::vector<int>& ids)
{
  long length = 0;
  for (const int id : ids)
    length += static_cast<long>(im.GetLabel(id, INFO::DEFAULT_CONTEXT).size());
  return length;
}

// Another thread that changes the item: ID3 tags, RDS, PVR's timers, AirTunes, the art job

__attribute__((noinline)) void OtherThreadChangeItem(CGUIInfoManager& im, int n)
{
  switch (n % 3)
  {
    case 0: // CVideoPlayerAudioID3, CVideoPlayerRadioRDS, CPVRGUIChannelNavigator
      im.SetCurrentItem(MakeVideo(n));
      break;
    case 1: // CAirTunesServer::RefreshCoverArt()
      im.SetCurrentAlbumThumb("");
      break;
    default: // CAirTunesServer::RefreshMetadata(), CShoutcastFile: a message, as before
    {
      MUSIC_INFO::CMusicInfoTag tag;
      tag.SetTitle(TITLES[static_cast<size_t>(n) % TITLES.size()]);
      CServiceBroker::GetAppMessenger()->PostMsg(TMSG_UPDATE_CURRENT_ITEM, 1, -1,
                                                 static_cast<void*>(new CFileItem(tag)));
      break;
    }
  }
}

// The readers

// The tags of the playing item, for both trees: CGUIInfoManager::GetCurrent*Tag(hold) with the
// change, GetCurrent*Tag() without it
template<typename IM>
const CVideoInfoTag* CurrentMovieTag(const IM& im, std::shared_ptr<const CFileItem>& hold)
{
  if constexpr (requires { im.GetCurrentMovieTag(hold); })
    return im.GetCurrentMovieTag(hold);
  else
    return im.GetCurrentMovieTag();
}

template<typename IM>
const MUSIC_INFO::CMusicInfoTag* CurrentSongTag(const IM& im,
                                                std::shared_ptr<const CFileItem>& hold)
{
  if constexpr (requires { im.GetCurrentSongTag(hold); })
    return im.GetCurrentSongTag(hold);
  else
    return im.GetCurrentSongTag();
}

__attribute__((noinline)) long AddonReadLabels()
{
  long length = 0;
  for (const char* label : LABELS)
    length += static_cast<long>(XBMCAddon::xbmc::getInfoLabel(label).size());
  length += static_cast<long>(XBMCAddon::xbmc::getInfoImage("Player.Art(thumb)").size());
  const std::string title = XBMCAddon::xbmc::getInfoLabel("VideoPlayer.Title");
  if (!title.empty())
  {
    ++g_titles;
    if (std::find(TITLES.begin(), TITLES.end(), title) == TITLES.end())
      ++g_invalid;
  }
  return length;
}

__attribute__((noinline)) long RpcCopyTags(const CGUIInfoManager& im)
{
  long length = 0;
  // as Player.getVideoInfoTag() and JSON-RPC's Player.GetItem copy them
  if (std::shared_ptr<const CFileItem> playingItem;
      const CVideoInfoTag* movie = CurrentMovieTag(im, playingItem))
  {
    const CVideoInfoTag copy(*movie);
    length += static_cast<long>(copy.m_strTitle.size());
  }
  if (std::shared_ptr<const CFileItem> playingItem;
      const MUSIC_INFO::CMusicInfoTag* song = CurrentSongTag(im, playingItem))
  {
    const MUSIC_INFO::CMusicInfoTag copy(*song);
    length += static_cast<long>(copy.GetTitle().size());
  }
  return length;
}

__attribute__((noinline)) bool JobIsPlaying(CGUIInfoManager& im,
                                            const std::shared_ptr<CGUIListItem>& probe)
{
  // as CAddonSettings and CLibraryDirectory evaluate a condition on their own threads
  return im.EvaluateBool("ListItem.IsPlaying", INFO::DEFAULT_CONTEXT, probe);
}

// The interface (windows mode)

constexpr int WINDOW_LIST = WINDOW_ADDON_START + 1; // a window with a control and a focused item
constexpr int WINDOW_CLOSING = WINDOW_ADDON_START + 2; // a window that is added and deleted
constexpr int CONTROL_GROUP = 9001;
// an OR of three: the part that decides changes with the title, so the main thread reorders them
const char* const CONDITION = "String.Contains(VideoPlayer.Title,first) | "
                              "String.Contains(VideoPlayer.Title,second) | "
                              "String.Contains(VideoPlayer.Title,third)";

// A window system without a display: the graphics context that the window manager locks
class CBenchWinSystem : public CWinSystemBase
{
public:
  bool CreateNewWindow(const std::string&, bool, RESOLUTION_INFO&) override { return true; }
  bool ResizeWindow(int, int, int, int) override { return true; }
  bool SetFullScreen(bool, RESOLUTION_INFO&, bool) override { return true; }
  void Register(IDispResource*) override {}
  void Unregister(IDispResource*) override {}
};

// A window with a focused list item, as a media window has
class CBenchListWindow : public CGUIWindow
{
public:
  CBenchListWindow() : CGUIWindow(WINDOW_LIST, "") {}
  bool HasListItems() const override { return true; }
  CFileItemPtr GetCurrentListItem(int offset = 0) override { return m_item; }
  CFileItem& Item() { return *m_item; }

private:
  const CFileItemPtr m_item = std::make_shared<CFileItem>("/storage/videos/bench-list.mkv", false);
};

std::unique_ptr<CBenchWinSystem> g_winSystem;
CGUIWindow* g_home = nullptr;
CBenchListWindow* g_list = nullptr;
CGUIControl* g_control = nullptr;
std::atomic<long> g_roundsWindows{0};
std::atomic<long> g_roundsAddonWindows{0};
std::atomic<long> g_roundsControl{0};
std::atomic<long> g_roundsListItem{0};
std::atomic<long> g_roundsCondition{0};
std::atomic<long> g_windowReads{0};
std::atomic<long> g_windowInvalid{0};

void SetUpWindows()
{
  g_winSystem = std::make_unique<CBenchWinSystem>();
  CServiceBroker::RegisterWinSystem(g_winSystem.get());
  CGUIWindowManager& wm = g_gui->GetWindowManager();
  g_home = new CGUIWindow(WINDOW_HOME, "");
  wm.Add(g_home);
  g_list = new CBenchListWindow();
  auto* group = new CGUIControlGroup(WINDOW_LIST, CONTROL_GROUP, 0, 0, 100, 100);
  g_list->AddControl(group);
  g_control = group;
  g_list->Item().SetLabel(TITLES[0]);
  wm.Add(g_list);
}

// The application thread's hold of the frame move guard, as Kodi's: taken once
// (CApplication::CreateGUI()) and let go once a frame (CApplication::FrameMove()), without the
// graphics context in between
void HoldGuard()
{
  g_application.LockFrameMoveGuard();
  CServiceBroker::GetWinSystem()->GetGfxContext().unlock();
}

void LetGoGuard()
{
  CServiceBroker::GetWinSystem()->GetGfxContext().lock();
  g_application.UnlockFrameMoveGuard();
}

bool IsTitleOrEmpty(const std::string& value)
{
  return value.empty() || std::find(TITLES.begin(), TITLES.end(), value) != TITLES.end();
}

__attribute__((noinline)) void GuiChangeWindows(CGUIWindowManager& wm, int n)
{
  const std::string& title = TITLES[static_cast<size_t>(n) % TITLES.size()];
  g_home->SetProperty("bench", title);
  g_control->SetVisible(n % 2 == 0);
  g_list->Item().SetLabel(title);
  if (n % 2 == 0)
  {
    auto* closing = new CGUIWindow(WINDOW_CLOSING, "");
    closing->SetProperty("bench", title);
    wm.Add(closing);
  }
  else
  {
    // as a script's window that closes: deleted, then freed by the window manager's next frame
    wm.Delete(WINDOW_CLOSING);
    wm.FrameMove();
  }
}

__attribute__((noinline)) bool GuiEvaluateCondition(CGUIInfoManager& im,
                                                    const INFO::InfoPtr& condition)
{
  im.ResetCache();
  return condition->Get(WINDOW_LIST);
}

__attribute__((noinline)) long AddonReadWindows(const std::vector<std::string>& labels)
{
  long length = 0;
  for (const std::string& label : labels)
  {
    const std::string value = XBMCAddon::xbmc::getInfoLabel(label.c_str());
    ++g_windowReads;
    if (!IsTitleOrEmpty(value))
      ++g_windowInvalid;
    length += static_cast<long>(value.size());
  }
  return length;
}

__attribute__((noinline)) bool JobControlVisible(CGUIInfoManager& im, int controlVisible)
{
  // a condition on a window's control, as a job or JSON-RPC asks for it (the info, no InfoBool)
  return im.GetBool(controlVisible, WINDOW_LIST);
}

__attribute__((noinline)) long RpcReadListItem(CGUIInfoManager& im, int listItemLabel)
{
  // the focused item of a window, as JSON-RPC's XBMC.GetInfoLabels asks for ListItem.Label
  const std::string value = im.GetLabel(listItemLabel, WINDOW_LIST);
  ++g_windowReads;
  if (!IsTitleOrEmpty(value))
    ++g_windowInvalid;
  return static_cast<long>(value.size());
}

__attribute__((noinline)) bool JobCondition(const INFO::InfoPtr& condition)
{
  // as CAddonSettings and CLibraryDirectory evaluate a condition on their own threads
  return condition->Get(WINDOW_LIST);
}

// The interpreter lock of a Python thread (the test's own), and the language hook that lets it go
// as PythonLanguageHook does
std::timed_mutex g_gil;

class CBenchLanguageHook : public XBMCAddon::LanguageHook
{
public:
  void DelayedCallOpen() override
  {
    if (m_depth++ == 0)
    {
      g_gil.unlock();
      m_letGo = true;
    }
  }
  void DelayedCallClose() override
  {
    if (--m_depth == 0)
      g_gil.lock();
  }
  void RegisterPlayerCallback(IPlayerCallback*) override {}
  void UnregisterPlayerCallback(IPlayerCallback*) override {}
  void RegisterMonitorCallback(XBMCAddon::xbmc::Monitor*) override {}
  void UnregisterMonitorCallback(XBMCAddon::xbmc::Monitor*) override {}
  bool WaitForEvent(CEvent&, unsigned int) override { return false; }

  std::atomic<bool> m_letGo{false};

private:
  int m_depth = 0;
};

__attribute__((noinline)) std::string PythonReadWindow(CGUIInfoManager& im, int label)
{
  // an entry of the Python API that does not let go of the interpreter lock first (xbmcaddon.Settings
  // does not), reaching the label of a window
  return im.GetLabel(label, INFO::DEFAULT_CONTEXT);
}

std::atomic<long> g_sink{0};

bool SetUp()
{
  // as Kodi's tests set up their environment (xbmc/test/TestBasicEnvironment.cpp)
  const auto params = std::make_shared<CAppParams>();
  params->SetUserDirectoriesLocation(UserDirectoriesLocation::TEST);
  CAppEnvironment::SetUp(params);
  // kodi.log in special://temp (<run dir>/home/test_data/temp)
  CServiceBroker::GetLogging().Initialize(CSpecialProtocol::TranslatePath("special://temp/"));
  CServiceBroker::RegisterAppMessenger(std::make_shared<KODI::MESSAGING::CApplicationMessenger>());
  g_application.m_ServiceManager = std::make_unique<CServiceManager>();
  const CProfile profile("special://temp");
  CServiceBroker::GetSettingsComponent()->GetProfileManager()->AddProfile(profile);
  CServiceBroker::GetSettingsComponent()->GetProfileManager()->CreateProfileFolders();
  if (!g_application.m_ServiceManager->InitForTesting())
  {
    std::printf("BENCH setup: CServiceManager::InitForTesting() failed (kodi.log)\n");
    return false;
  }

  // what the item's announcements need
  const auto announcements = std::make_shared<ANNOUNCEMENT::CAnnouncementManager>();
  announcements->Start();
  CServiceBroker::RegisterAnnouncementManager(announcements);

  // this thread is the application's: it processes the messages, as Kodi's main thread does
  CServiceBroker::GetAppMessenger()->SetProcessThread(std::this_thread::get_id());
  g_gui = std::make_unique<CGUIComponent>();
  g_gui->GetInfoManager().Initialize();
  CServiceBroker::RegisterGUI(g_gui.get());
  return true;
}

std::string FilenameAndPath(CGUIInfoManager& im)
{
  return im.GetLabel(im.TranslateString("Player.FilenameAndPath"), INFO::DEFAULT_CONTEXT);
}

int Race(int milliseconds)
{
  CGUIInfoManager& im = g_gui->GetInfoManager();
  std::vector<int> ids;
  for (const char* label : LABELS)
    ids.push_back(im.TranslateString(label));

  std::thread addon(
      []
      {
        while (!g_stop)
        {
          g_sink += AddonReadLabels();
          ++g_roundsAddon;
        }
      });
  std::thread rpc(
      [&im]
      {
        while (!g_stop)
        {
          g_sink += RpcCopyTags(im);
          ++g_roundsRpc;
        }
      });
  std::thread other(
      [&im]
      {
        for (int n = 0; !g_stop; ++n)
        {
          OtherThreadChangeItem(im, n);
          ++g_roundsOther;
          // 100 changes a second: more than any thread of Kodi asks for (a radio's ID3 tags and
          // RDS data, the keys of the PVR channel navigator, AirTunes), which the application's
          // thread makes for them (with the info providers' loading of tags and art)
          std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
      });
  std::thread job(
      [&im]
      {
        const std::shared_ptr<CGUIListItem> probe =
            std::make_shared<CFileItem>(VideoPath(3), false);
        while (!g_stop)
        {
          g_sink += JobIsPlaying(im, probe) ? 1 : 0;
          ++g_roundsJob;
        }
      });

  const auto end = Clock::now() + std::chrono::milliseconds(milliseconds);
  for (int n = 0; Clock::now() < end; ++n)
  {
    GuiChangeItem(im, n);
    GuiChangeStreams(im, n);
    GuiChangeSlide(im, n);
    g_sink += GuiReadLabels(im, ids);
    GuiProcessMessages();
    ++g_roundsGui;
  }
  g_stop = true;
  addon.join();
  rpc.join();
  other.join();
  job.join();
  ProcessMessages();

  std::printf("BENCH rounds gui=%ld addon=%ld rpc=%ld other=%ld job=%ld\n", g_roundsGui.load(),
              g_roundsAddon.load(), g_roundsRpc.load(), g_roundsOther.load(), g_roundsJob.load());
  std::printf("BENCH values titles=%ld invalid=%ld\n", g_titles.load(), g_invalid.load());

  // A change asked by another thread is applied by the application's thread when it processes its
  // messages
  im.ResetCurrentItem();
  ProcessMessages();
  const std::string empty = FilenameAndPath(im);
  std::thread([&im] { im.SetCurrentItem(MakeVideo(9001)); }).join();
  ProcessMessages();
  const std::string applied = FilenameAndPath(im);
  std::printf("BENCH applied %s | read '%s', expected '%s'\n",
              applied == VideoPath(9001) ? "PASSED" : "FAILED", applied.c_str(),
              VideoPath(9001).c_str());

  // ... and in the order asked: one asked by another thread before a change of the application's
  // thread comes before it
  std::thread([&im] { im.SetCurrentItem(MakeVideo(9002)); }).join();
  im.ResetCurrentItem();
  ProcessMessages();
  const std::string ordered = FilenameAndPath(im);
  std::printf("BENCH order %s | read '%s', expected '%s' (no item)\n",
              ordered == empty ? "PASSED" : "FAILED", ordered.c_str(), empty.c_str());
  std::printf("BENCH end\n");
  return 0;
}

const char* YesNo(bool value)
{
  return value ? "yes" : "no";
}

// A Python thread that holds its interpreter lock reads a window's label while the application's
// thread holds the guard; the application's thread then takes the interpreter lock, as it does to
// stop a script (XBPython::RunWithGil()). The read must wait for the guard with the interpreter lock
// let go, or the two threads wait for each other for good.
void GilTest(CGUIInfoManager& im)
{
  const std::string expected = "the value read by the thread of the interpreter";
  g_home->SetProperty("gil", expected);
  const int label = im.TranslateString("Window(Home).Property(gil)");
  auto* hook = new CBenchLanguageHook;
  hook->Acquire(); // kept: the thread's ClearLanguageHook() lets go of its own reference only
  std::atomic<bool> started{false};
  std::atomic<bool> read{false};
  std::string value;
  std::thread python(
      [&]
      {
        g_gil.lock();
        XBMCAddon::LanguageHook::SetLanguageHook(hook);
        started = true;
        value = PythonReadWindow(im, label);
        read = true;
        XBMCAddon::LanguageHook::ClearLanguageHook();
        g_gil.unlock();
      });
  while (!started)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  const bool readEarly = read;
  const bool letGo = hook->m_letGo;
  const bool taken = g_gil.try_lock_for(std::chrono::seconds(2));
  if (taken)
    g_gil.unlock();
  LetGoGuard();
  python.join();
  HoldGuard();
  const bool passed = !readEarly && letGo && taken && value == expected;
  std::printf("BENCH gil %s | the read waited for the guard: %s; it let go of the interpreter lock: "
              "%s; the application's thread took that lock with the guard held: %s; read '%s'\n",
              passed ? "PASSED" : "FAILED", YesNo(!readEarly), YesNo(letGo), YesNo(taken),
              value.c_str());
}

// A thread reads a window's label while the application's thread, holding the guard, waits for it as
// CPythonInvoker::stop() waits for a script: 15 ms at a time, with the guard let go meanwhile
// (CFrameMoveGuardExit). The thread gets in during the wait, and the guard is held again after it.
void ExitTest(CGUIInfoManager& im)
{
#if defined(GUIINFO_HAS_EXIT)
  const std::string expected = "the value read while the application's thread waits";
  g_home->SetProperty("exit", expected);
  const int label = im.TranslateString("Window(Home).Property(exit)");
  std::atomic<bool> read{false};
  std::string value;
  std::thread script(
      [&]
      {
        value = PythonReadWindow(im, label);
        read = true;
      });
  const auto start = Clock::now();
  for (int i = 0; i < 100 && !read; ++i)
  {
    const CFrameMoveGuardExit letOthersIn;
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }
  const long waited = static_cast<long>(
      std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
  const bool gotIn = read;
  std::atomic<bool> second{false};
  std::thread again(
      [&]
      {
        PythonReadWindow(im, label);
        second = true;
      });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  const bool heldAgain = !second;
  LetGoGuard();
  script.join();
  again.join();
  HoldGuard();
  const bool passed = gotIn && heldAgain && value == expected;
  std::printf("BENCH exit %s | the thread got in while the application's thread waited: %s (%ld "
              "ms); the guard held again after the wait: %s; read '%s'\n",
              passed ? "PASSED" : "FAILED", YesNo(gotIn), waited, YesNo(heldAgain), value.c_str());
#else
  (void)im;
  std::printf("BENCH exit NOT-RUN | this tree has no CFrameMoveGuardExit\n");
#endif
}

int Windows(int milliseconds)
{
  CGUIInfoManager& im = g_gui->GetInfoManager();
  CGUIWindowManager& wm = g_gui->GetWindowManager();
  const int controlVisible = im.TranslateString("Control.IsVisible(9001)");
  const int listItemLabel = im.TranslateString("ListItem.Label");
  const INFO::InfoPtr condition = im.Register(CONDITION, 0);
  const std::vector<std::string> windowLabels = {
      "Window(Home).Property(bench)",
      "Window(" + std::to_string(WINDOW_CLOSING) + ").Property(bench)"};
  std::printf("BENCH mode windows\n");
  HoldGuard();

  std::thread addon(
      [&windowLabels]
      {
        while (!g_stop)
        {
          g_sink += AddonReadWindows(windowLabels);
          ++g_roundsAddonWindows;
        }
      });
  std::thread control(
      [&im, controlVisible]
      {
        while (!g_stop)
        {
          g_sink += JobControlVisible(im, controlVisible) ? 1 : 0;
          ++g_roundsControl;
        }
      });
  std::thread listItem(
      [&im, listItemLabel]
      {
        while (!g_stop)
        {
          g_sink += RpcReadListItem(im, listItemLabel);
          ++g_roundsListItem;
        }
      });
  // the job's condition starts half way: where the conditions are not safe on two threads, what the
  // two threads reorder at once can break the application's thread, and the other races have had
  // their half by then
  std::thread job;
  const auto start = Clock::now();
  const auto half = start + std::chrono::milliseconds(milliseconds / 2);
  const auto end = start + std::chrono::milliseconds(milliseconds);
  // The application's thread must come back from its rounds and the readers end: where a race has
  // broken what one of them walks, it does not, and the bench says so rather than run until its
  // time-out
  std::mutex doneMutex;
  std::condition_variable doneChanged;
  bool done = false;
  std::thread watchdog(
      [&, milliseconds]
      {
        std::unique_lock<std::mutex> lock(doneMutex);
        if (!doneChanged.wait_for(lock,
                                  std::chrono::milliseconds(milliseconds) + std::chrono::seconds(60),
                                  [&done] { return done; }))
        {
          std::printf("BENCH hang | the application's thread or a reader did not come back within "
                      "60 s of the end of the rounds (win=%ld condition=%ld)\n",
                      g_roundsWindows.load(), g_roundsCondition.load());
          std::fflush(stdout);
          std::_Exit(3);
        }
      });
  for (int n = 0; Clock::now() < end; ++n)
  {
    if (!job.joinable() && Clock::now() >= half)
      job = std::thread(
          [&condition]
          {
            while (!g_stop)
            {
              g_sink += JobCondition(condition) ? 1 : 0;
              ++g_roundsCondition;
            }
          });
    GuiChangeItem(im, n);
    GuiChangeWindows(wm, n);
    g_sink += GuiEvaluateCondition(im, condition) ? 1 : 0;
    GuiProcessMessages();
    ++g_roundsWindows;
    // the door of CApplication::FrameMove()
    LetGoGuard();
    std::this_thread::sleep_for(std::chrono::microseconds(200));
    HoldGuard();
  }
  g_stop = true;
  // the readers that wait for the guard get in and see the stop
  LetGoGuard();
  addon.join();
  control.join();
  listItem.join();
  if (job.joinable())
    job.join();
  HoldGuard();
  {
    const std::lock_guard<std::mutex> lock(doneMutex);
    done = true;
  }
  doneChanged.notify_one();
  watchdog.join();
  ProcessMessages();

  std::printf("BENCH rounds win=%ld addon=%ld control=%ld listitem=%ld condition=%ld\n",
              g_roundsWindows.load(), g_roundsAddonWindows.load(), g_roundsControl.load(),
              g_roundsListItem.load(), g_roundsCondition.load());
  std::printf("BENCH winvalues reads=%ld invalid=%ld\n", g_windowReads.load(),
              g_windowInvalid.load());
  GilTest(im);
  ExitTest(im);
  LetGoGuard();
  std::printf("BENCH end\n");
  return 0;
}

// The time of one call, in ns: the least and the median of 7 runs of `calls` calls
template<typename F>
void Time(const char* thread, const char* what, long calls, F&& call)
{
  std::vector<double> runs;
  for (int r = 0; r < 7; ++r)
  {
    const auto start = Clock::now();
    for (long i = 0; i < calls; ++i)
      g_sink += call();
    const std::chrono::duration<double, std::nano> took = Clock::now() - start;
    runs.push_back(took.count() / static_cast<double>(calls));
  }
  std::sort(runs.begin(), runs.end());
  std::printf("MEASURE %s %s min=%.1f median=%.1f\n", thread, what, runs.front(), runs[3]);
}

void MeasureOn(const char* thread, CGUIInfoManager& im, long calls)
{
  const std::shared_ptr<CGUIListItem> probe = std::make_shared<CFileItem>(VideoPath(3), false);
  const int isPlaying = im.TranslateString("ListItem.IsPlaying");
  for (const char* label : {"VideoPlayer.Title", "Player.Filename", "MusicPlayer.Artist",
                            "VideoPlayer.VideoCodec", "Slideshow.Filename", "Player.Art(thumb)"})
  {
    const int id = im.TranslateString(label);
    Time(thread, label, calls,
         [&im, id] { return static_cast<long>(im.GetLabel(id, INFO::DEFAULT_CONTEXT).size()); });
  }
  Time(thread, "GetBool(ListItem.IsPlaying)", calls, [&im, isPlaying, &probe]
       { return im.GetBool(isPlaying, INFO::DEFAULT_CONTEXT, probe.get()) ? 1L : 0L; });
  Time(thread, "GetCurrentMovieTag()", calls,
       [&im]
       {
         std::shared_ptr<const CFileItem> playingItem;
         const CVideoInfoTag* tag = CurrentMovieTag(im, playingItem);
         return tag ? static_cast<long>(tag->m_strTitle.size()) : 0L;
       });
  Time(thread, "getInfoLabel(VideoPlayer.Title)", calls / 4,
       [] { return static_cast<long>(XBMCAddon::xbmc::getInfoLabel("VideoPlayer.Title").size()); });
  // the interface: on another thread these take the frame move guard (no one else holds it here)
  const int windowProperty = im.TranslateString("Window(Home).Property(bench)");
  Time(thread, "Window(Home).Property(bench)", calls / 4, [&im, windowProperty]
       { return static_cast<long>(im.GetLabel(windowProperty, INFO::DEFAULT_CONTEXT).size()); });
  const int controlVisible = im.TranslateString("Control.IsVisible(9001)");
  Time(thread, "GetBool(Control.IsVisible(9001))", calls / 4, [&im, controlVisible]
       { return im.GetBool(controlVisible, WINDOW_LIST) ? 1L : 0L; });
  const int listItemLabel = im.TranslateString("ListItem.Label");
  Time(thread, "ListItem.Label (focused item)", calls / 4, [&im, listItemLabel]
       { return static_cast<long>(im.GetLabel(listItemLabel, WINDOW_LIST).size()); });
  // a condition: the main thread's value kept within a frame; another thread evaluates it
  const INFO::InfoPtr condition = im.Register(CONDITION, 0);
  Time(thread, "InfoBool::Get(expression), same frame", calls, [&condition]
       { return condition->Get(WINDOW_LIST) ? 1L : 0L; });
  if (CServiceBroker::GetAppMessenger()->IsProcessThread())
    Time(thread, "InfoBool::Get(expression), new frame", calls / 4, [&im, &condition]
         {
           im.ResetCache();
           return condition->Get(WINDOW_LIST) ? 1L : 0L;
         });
  // code that the change does not touch: what the layout of each build does to the same code
  Time(thread, "control: TranslateString(VideoPlayer.Title)", calls / 4,
       [&im] { return static_cast<long>(im.TranslateString("VideoPlayer.Title")); });
}

int Measure(long calls)
{
  CGUIInfoManager& im = g_gui->GetInfoManager();
  SetUpWindows();
  g_home->SetProperty("bench", TITLES[1]);
  im.SetCurrentItem(MakeVideo(1));
  GuiChangeStreams(im, 1);
  GuiChangeSlide(im, 1);
  ProcessMessages();
  MeasureOn("application", im, calls);
  std::thread([&im, calls] { MeasureOn("other", im, calls); }).join();
  std::printf("BENCH end\n");
  return 0;
}
} // namespace

int main(int argc, char* argv[])
{
  if (argc != 3)
  {
    std::fprintf(stderr, "usage: %s race|windows <milliseconds> | measure <calls>\n", argv[0]);
    return 2;
  }
  const std::string mode = argv[1];
  const long n = std::atol(argv[2]);
  if ((mode != "race" && mode != "windows" && mode != "measure") || n <= 0)
    return 2;
  if (!SetUp())
  {
    std::printf("BENCH setup FAILED\n");
    return 1;
  }
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  int result = 0;
  if (mode == "race")
    result = Race(static_cast<int>(n));
  else if (mode == "windows")
  {
    SetUpWindows();
    result = Windows(static_cast<int>(n));
  }
  else
    result = Measure(n);
  std::fflush(stdout);
  // Kodi's services are not torn down: what is checked has been printed
  _exit(result);
}
