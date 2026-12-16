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
//   guiinfo_bench race <milliseconds>   every thread at once (for ThreadSanitizer), then the order
//                                       of the changes asked by another thread; BENCH lines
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
#include "cores/VideoPlayer/Interface/StreamInfo.h"
#include "filesystem/SpecialProtocol.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIListItem.h"
#include "guilib/guiinfo/GUIInfoProviders.h"
#include "guilib/guiinfo/PicturesGUIInfo.h"
#include "interfaces/AnnouncementManager.h"
#include "interfaces/info/Info.h"
#include "interfaces/legacy/ModuleXbmc.h"
#include "messaging/ApplicationMessenger.h"
#include "music/tags/MusicInfoTag.h"
#include "profiles/Profile.h"
#include "profiles/ProfileManager.h"
#include "settings/SettingsComponent.h"
#include "utils/log.h"
#include "video/VideoInfoTag.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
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
  // code that the change does not touch: what the layout of each build does to the same code
  Time(thread, "control: TranslateString(VideoPlayer.Title)", calls / 4,
       [&im] { return static_cast<long>(im.TranslateString("VideoPlayer.Title")); });
}

int Measure(long calls)
{
  CGUIInfoManager& im = g_gui->GetInfoManager();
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
    std::fprintf(stderr, "usage: %s race <milliseconds> | measure <calls>\n", argv[0]);
    return 2;
  }
  const std::string mode = argv[1];
  const long n = std::atol(argv[2]);
  if ((mode != "race" && mode != "measure") || n <= 0)
    return 2;
  if (!SetUp())
  {
    std::printf("BENCH setup FAILED\n");
    return 1;
  }
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  const int result = mode == "race" ? Race(static_cast<int>(n)) : Measure(n);
  std::fflush(stdout);
  // Kodi's services are not torn down: what is checked has been printed
  _exit(result);
}
