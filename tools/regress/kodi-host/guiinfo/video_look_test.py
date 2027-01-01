#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What a video that plays lacks is looked for beside its file away from the application's thread.

The look (CVideoGUIInfo::CLook), InitCurrentItem() and TakeWhatWasFound() are Kodi's own text, with a
loader whose server answers when the test says so. Each broken copy has to fail.
"""

from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(sys.argv[1]) / "xbmc/guilib/guiinfo"
src = (root / "VideoGUIInfo.cpp").read_text()
look = (root / "VideoLook.h").read_text()


def between(text, first, last):
    start = text.index(first)
    return text[start:text.index(last, start)]


code = r"""
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#define LOGDEBUG 0
namespace KODI::ART { using Artwork = std::map<std::string, std::string>; }
struct CStreamDetails
{
  std::string codec;
  bool operator==(const CStreamDetails&) const = default;
};
struct CVideoInfoTag
{
  CStreamDetails m_streamDetails;
  int duration = 0;
  bool HasStreamDetails() const { return !m_streamDetails.codec.empty(); }
  int GetStaticDuration() const { return duration; }
  void SetDuration(int value) { duration = value; }
};
struct CFileItem
{
  std::string path;
  bool stream = false;
  KODI::ART::Artwork art;
  std::mutex m_artMutex;
  void SetInvalid() {}
  void ApplyArtChanges(const KODI::ART::Artwork&, const KODI::ART::Artwork&);
  std::map<std::string, std::string> properties;
  std::shared_ptr<CVideoInfoTag> tag;
  CFileItem(std::string p, bool s) : path(std::move(p)), stream(s) {}
  CFileItem(const CFileItem& o)
    : path(o.path), stream(o.stream), art(o.art), properties(o.properties),
      tag(o.tag ? std::make_shared<CVideoInfoTag>(*o.tag) : nullptr)
  {
  }
  const std::string& GetPath() const { return path; }
  KODI::ART::Artwork GetArt() const { return art; }
  std::string GetArt(const std::string& type) const { return art.contains(type) ? art.at(type) : ""; }
  bool HasArt(const std::string& type) const { return !GetArt(type).empty(); }
  void SetArt(const KODI::ART::Artwork& a) { art = a; }
  void SetArt(const std::string& type, const std::string& url) { art[type] = url; }
  bool HasVideoInfoTag() const { return tag != nullptr; }
  CVideoInfoTag* GetVideoInfoTag() { if (!tag) tag = std::make_shared<CVideoInfoTag>(); return tag.get(); }
  const CVideoInfoTag* GetVideoInfoTag() const { return tag.get(); }
  const std::map<std::string, std::string>& GetProperties() const { return properties; }
  std::string GetProperty(const std::string& n) const
  {
    return properties.contains(n) ? properties.at(n) : "";
  }
  void SetProperty(const std::string& n, const std::string& v) { properties[n] = v; }
};
struct CURL { static const std::string& GetRedacted(const std::string& p) { return p; } };
struct CLog { template<class... A> static void Log(A&&...) {} };
namespace VIDEO { bool IsVideo(const CFileItem&) { return true; } }
namespace NETWORK { bool IsInternetStream(const CFileItem& item) { return item.stream; } }
struct { std::string m_strPlayListFile; } g_application;
struct CApplicationPlayer
{
  bool open = false; //!< the file is open, and its streams are known
  bool IsPlayingAudio() const { return false; }
  bool HasVideo() const { return open; }
  bool HasAudio() const { return false; }
};
struct AudioStreamInfo {};
struct VideoStreamInfo {};
struct SubtitleStreamInfo {};
struct CGUIInfoProvider
{
  int told = 0;
  void UpdateAVInfo(const AudioStreamInfo&, const VideoStreamInfo&, const SubtitleStreamInfo&) { ++told; }
};

// the server: a name is answered when the test lets it, or never
const std::thread::id application = std::this_thread::get_id();
[[noreturn]] void Leave(const char* what)
{
  std::printf("FAIL %s\n", what);
  std::fflush(nullptr);
  std::_Exit(1); // with threads that wait
}
struct Server
{
  std::mutex lock;
  std::condition_variable change;
  int asked = 0, answered = 0, atTheScreen = 0;
  void Ask()
  {
    std::unique_lock l(lock);
    if (std::this_thread::get_id() == application)
    {
      ++atTheScreen;
      return;
    }
    const int mine = ++asked;
    change.notify_all();
    if (!change.wait_for(l, std::chrono::seconds(3), [&] { return answered >= mine; }))
      Leave("a name that nobody should ask for");
  }
  void Answer(int names) { std::lock_guard l(lock); answered += names; change.notify_all(); }
  void Asked(int names) { std::unique_lock l(lock); if (!change.wait_for(l, std::chrono::seconds(2), [&] { return asked >= names; })) Leave("a name that is not asked for"); }
} server;

struct CVideoThumbLoader
{
  virtual ~CVideoThumbLoader() = default;
  bool LoadItem(CFileItem* item) { return LoadItemCached(item) && LoadItemLookup(item); }
  bool LoadItemCached(CFileItem* item) { item->SetArt("icon", "known"); return true; }
  void DetectAndAddMissingItemData(CFileItem& item) { item.SetProperty("stereomode", "mono"); }
  bool LoadItemLookup(CFileItem* item)
  {
    for (const char* type : {"thumb", "fanart"})
    {
      if (m_stopReads)
        return false;
      server.Ask();
      item->SetArt(type, item->path + "-" + type);
    }
    item->GetVideoInfoTag()->m_streamDetails.codec = "hevc";
    item->GetVideoInfoTag()->duration = 60;
    item->SetProperty("HdrType.1", "dolbyvision");
    return true;
  }
  bool FillThumb(CFileItem&) { return false; }
  std::atomic<bool> m_stopReads{false};
};

struct CJob { enum PRIORITY { PRIORITY_NORMAL }; };
struct Jobs
{
  std::vector<std::thread> threads;
  template<class F> void Submit(F f, CJob::PRIORITY) { threads.emplace_back(std::move(f)); }
  void Wait() { for (auto& t : threads) t.join(); threads.clear(); }
} jobs;
struct Info
{
  std::mutex lock;
  std::vector<std::function<bool(CFileItem&)>> queued;
  void CompleteCurrentItem(std::function<bool(CFileItem&)> f)
  {
    std::lock_guard l(lock);
    queued.push_back(std::move(f));
  }
  //! the application's thread takes its messages. How many changed the item
  int Take(CFileItem& item)
  {
    std::vector<std::function<bool(CFileItem&)>> now;
    { std::lock_guard l(lock); now.swap(queued); }
    int changed = 0;
    for (auto& f : now)
      changed += f(item);
    return changed;
  }
} info;
struct CGUIComponent { Info& GetInfoManager() { return info; } } component;
struct CServiceBroker
{
  static Jobs* GetJobManager() { return &jobs; }
  static CGUIComponent* GetGUI() { return &component; }
};
struct CVideoGUIInfo : CGUIInfoProvider
{
  CVideoGUIInfo() : m_appPlayer(std::make_shared<CApplicationPlayer>()) {}
  ~CVideoGUIInfo();
  bool InitCurrentItem(CFileItem* item);
  void UpdateAVInfo(const AudioStreamInfo&, const VideoStreamInfo&, const SubtitleStreamInfo&);
  void LookOnceOpen();
  const std::shared_ptr<CApplicationPlayer> m_appPlayer;
  class CLook;
  std::shared_ptr<CLook> m_look;
};
//LOOK
using namespace KODI::GUILIB::GUIINFO;
//SOURCE

int checks = 0, failed = 0;
void Check(bool good, const char* what)
{
  ++checks;
  if (good)
    return;
  ++failed;
  std::printf("FAIL %s\n", what);
}

int main()
{
  auto provider = std::make_unique<CVideoGUIInfo>();
  CFileItem film("smb://nas/a.mkv", false);

  // a server that does not answer: the interface goes on, with what is known
  CFileItem playing(film);
  provider->InitCurrentItem(&playing);
  if (server.atTheScreen)
    Leave("a name is asked for on the application's thread");
  Check(jobs.threads.empty(), "no name is asked for while the player opens the file");
  provider->UpdateAVInfo({}, {}, {});
  Check(jobs.threads.empty() && provider->told == 1, "nor when the streams of the one before end");
  provider->m_appPlayer->open = true;
  provider->UpdateAVInfo({}, {}, {});
  server.Asked(1);
  Check(playing.GetArt("icon") == "known", "what is known is there at once");
  Check(playing.GetProperty("stereomode") == "mono", "and so is what the name of the file says");
  Check(info.Take(playing) == 0 && !playing.HasArt("thumb"), "and nothing else yet");

  // set again meanwhile, as its playback starts: one look
  CFileItem again(film);
  provider->InitCurrentItem(&again);
  provider->UpdateAVInfo({}, {}, {});
  Check(jobs.threads.size() == 1, "one look for a video that is set twice");

  // what something else gives it meanwhile stays
  again.SetArt("fanart", "of an add-on");
  server.Answer(2);
  jobs.Wait();
  Check(info.Take(again) == 1, "the item is completed once");
  Check(again.GetArt("thumb") == "smb://nas/a.mkv-thumb", "with its picture");
  Check(again.GetArt("fanart") == "of an add-on", "not over the one of an add-on");
  Check(again.GetVideoInfoTag()->m_streamDetails.codec == "hevc", "with its streams");
  Check(again.GetVideoInfoTag()->duration == 60, "with its duration");
  Check(again.GetProperty("HdrType.1") == "dolbyvision", "with what its streams are");

  // set again later: what was found is given again, and nothing is asked for
  CFileItem later(film);
  provider->InitCurrentItem(&later);
  Check(jobs.threads.empty() && later.GetArt("thumb") == "smb://nas/a.mkv-thumb",
        "what was found stays with the video");

  // another video, while the names of the one before wait: they are left
  CFileItem second("smb://nas/b.mkv", false), third("smb://nas/c.mkv", false);
  provider->InitCurrentItem(&second);
  server.Asked(3);
  provider->InitCurrentItem(&third);
  server.Asked(4);
  Check(jobs.threads.size() == 2, "another video has its own look");
  server.Answer(4);
  jobs.Wait();
  Check(server.asked == 5, "the names of a video that no longer plays are not asked for");
  Check(info.Take(third) == 1 && third.GetArt("thumb") == "smb://nas/c.mkv-thumb",
        "each picture goes to its own video");

  // a file that never opens: nothing is asked for
  provider->m_appPlayer->open = false;
  CFileItem absent("smb://off/e.mkv", false);
  provider->InitCurrentItem(&absent);
  provider->InitCurrentItem(nullptr);
  provider->UpdateAVInfo({}, {}, {});
  provider->m_appPlayer->open = true;
  provider->UpdateAVInfo({}, {}, {});
  Check(jobs.threads.empty(), "nothing is asked for beside a file that does not open");

  // the end of the playback, with the answer on its way
  CFileItem fourth("smb://nas/d.mkv", false), none("", false);
  provider->InitCurrentItem(&fourth);
  server.Answer(1);
  jobs.Wait();
  provider->InitCurrentItem(nullptr);
  Check(info.Take(none) == 0 && none.GetArt().empty(), "nothing is given once the playback ended");

  // the same video played again is looked for again
  CFileItem fifth("smb://nas/d.mkv", false);
  provider->InitCurrentItem(&fifth);
  Check(jobs.threads.size() == 1, "a video played again is looked for again");
  server.Answer(10);
  jobs.Wait();
  provider.reset();
  Check(info.Take(fifth) == 0, "nothing is given once Kodi closes");

  // the rules of what is taken
  CFileItem before("x", false), found("x", false), now("x", false);
  before.art = {{"thumb", "old"}, {"fanart", "old"}, {"poster", "old"}};
  found.art = {{"thumb", "new"}, {"poster", "old"}};
  now.art = {{"thumb", "old"}, {"fanart", "old"}, {"poster", "other"}};
  before.GetVideoInfoTag()->m_streamDetails.codec = "h264";
  before.GetVideoInfoTag()->duration = 5;
  found.GetVideoInfoTag()->m_streamDetails.codec = "hevc";
  found.GetVideoInfoTag()->duration = 6;
  now.GetVideoInfoTag()->m_streamDetails.codec = "av1";
  now.GetVideoInfoTag()->duration = 5;
  before.properties = {{"a", "1"}, {"b", "1"}};
  found.properties = {{"a", "2"}, {"b", "2"}};
  now.properties = {{"a", "1"}, {"b", "3"}};
  TakeWhatWasFound(now, before, found);
  Check(now.GetArt("thumb") == "new", "a picture that was replaced");
  Check(!now.HasArt("fanart"), "a picture that is gone");
  Check(now.GetArt("poster") == "other", "a picture given meanwhile");
  Check(now.GetVideoInfoTag()->m_streamDetails.codec == "av1", "streams given meanwhile");
  Check(now.GetVideoInfoTag()->duration == 6, "the duration");
  Check(now.GetProperty("a") == "2" && now.GetProperty("b") == "3", "properties");
  if (!failed)
    std::printf("PASS %d checks of the look for what a video lacks\n", checks);
  return failed != 0;
}
"""

look = between(look, "namespace KODI::GUILIB::GUIINFO", "\n} // namespace") + "\n}\n"
merge = between((root.parent / "GUIListItem.cpp").read_text(), "void CGUIListItem::ApplyArtChanges(",
                "\nbool CGUIListItem::HasArt(")
look = merge.replace("CGUIListItem::", "CFileItem::").replace("m_art,", "art,").replace(
    "m_art[", "art[").replace("m_art.", "art.") + "\n" + look
source = (between(src, "class CVideoGUIInfo::CLook", "\nCVideoGUIInfo::CVideoGUIInfo()")
          + between(src, "\nCVideoGUIInfo::~CVideoGUIInfo()", "\nint CVideoGUIInfo::GetPercentPlayed")
          + between(src, "\nbool CVideoGUIInfo::InitCurrentItem", "\nbool CVideoGUIInfo::GetLabel"))

BROKEN = (
    ("on the application's thread", "loader.LoadItemCached(item);", "loader.LoadItem(item);"),
    ("another video does not stop it", "(!item || !m_look->IsOf(*item))", "!item"),
    ("the end does not stop it", "(!item || !m_look->IsOf(*item))", "item && !m_look->IsOf(*item)"),
    ("a look each time that it is set", "else if (!m_look)", "else"),
    ("while the player opens the file", "!(m_appPlayer->HasVideo() || m_appPlayer->HasAudio()) || ", ""),
    ("a look each time that the streams change", " || !m_look->Begin()", ""),
    ("never", "  CGUIInfoProvider::UpdateAVInfo(audioInfo, videoInfo, subtitleInfo);\n  LookOnceOpen();",
     "  CGUIInfoProvider::UpdateAVInfo(audioInfo, videoInfo, subtitleInfo);"),
    ("not given again", "m_look->Give(*item);", "(void)0;"),
    ("Kodi closing does not stop it", "  if (m_look)\n    m_look->Stop();\n}", "}"),
    ("over what came meanwhile", "value(art, type) != value(before, type) || ", ""),
    ("a picture that is gone stays", "        art.erase(type);", "        continue;"),
    ("streams over those that came", "if (tag.m_streamDetails == had.m_streamDetails)", "if (true)"),
    ("properties over those that came",
     "if (item.GetProperty(name) == before.GetProperty(name))", "if (true)"),
)


def run(directory, name, look, source):
    exe = Path(directory) / name
    text = code.replace("//LOOK", look).replace("//SOURCE", source)
    subprocess.run(["g++", "-std=c++20", "-O1", "-Wall", "-Wextra", "-pthread", "-x", "c++", "-", "-o", exe],
                   input=text, text=True, check=True, capture_output=True)
    return subprocess.run([exe], timeout=20, text=True, capture_output=True)


with tempfile.TemporaryDirectory() as directory:
    result = run(directory, "whole", look, source)
    print(result.stdout, end="")
    if result.returncode:
        sys.exit(1)
    caught = 0
    for number, (name, old, new) in enumerate(BROKEN):
        assert (look + source).count(old) == 1, name
        broken = run(directory, "broken%d" % number, look.replace(old, new), source.replace(old, new))
        if broken.returncode == 1 and broken.stdout.startswith("FAIL "):
            caught += 1
        else:
            print("FAIL a broken copy passes: " + name + " " + broken.stdout.strip())
    print("PASS %d of %d broken copies fail" % (caught, len(BROKEN)))
    sys.exit(caught != len(BROKEN))
