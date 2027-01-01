// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// Complete a second operation inside the first, before its result comes
// back. A mutex held over a player call would also block the inner call.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

using namespace std::chrono_literals;

namespace XbmcThreads
{
std::chrono::milliseconds now{};
template<typename = void>
struct EndTime
{
  std::chrono::milliseconds end{};
  void Set(std::chrono::milliseconds duration) { end = now + duration; }
  void SetExpired() { end = now; }
  bool IsTimePast() const { return now >= end; }
};
} // namespace XbmcThreads

struct IPlayer
{
  virtual ~IPlayer() = default;
  virtual bool CloseFile(bool = false)
  {
    ++closes;
    return true;
  }
  std::string m_type{"music"};
  int closes{};
  int audio{1};
  int video{2};
  int subtitle{3};
  int reads{};
  std::function<void()> onRead;
  std::function<void()> onChange;
  int GetAudioStream() { return audio; }
  int GetVideoStream() const { return video; }
  int GetSubtitle()
  {
    ++reads;
    const int found = subtitle;
    if (onRead)
      onRead();
    return found;
  }
  void SetAudioStream(int i) { audio = i; }
  void SetVideoStream(int i) { video = i; }
  void SetSubtitle(int i)
  {
    subtitle = i;
    if (onChange)
      onChange();
  }
  void SetSubtitleVisible(bool on) { subtitle = on ? 3 : -1; }
};

struct CVideoSettings
{
  int m_ViewMode;
  int color;
};
struct Renderer
{
  int mode{0};
  int color{0};
  int calls{};
  void SetVideoSettings(CVideoSettings settings)
  {
    ++calls;
    color = settings.color;
  }
  void SetViewMode(int i) { mode = i; }
};
struct Port
{
  int messages{};
  void VideoParamsChange() { ++messages; }
};
constexpr int LOGINFO{1};

struct CDataCacheCore
{
  static CDataCacheCore& GetInstance()
  {
    static CDataCacheCore cache;
    return cache;
  }
  void SetPlayerOwner(IPlayer*) {}
  bool ResetForPlayer(IPlayer*) { return false; }
};

struct Driver
{
  static inline int pictures{};
  static inline int releases{};
  void UnInit()
  {
    ++releases;
    pictures = 0;
  }
  void Abort() {}
  void Clear() {}
  void SetDataCache(CDataCacheCore*) {}
  int GetGfxContext() { return 0; }
};

struct CSingleExit
{
  explicit CSingleExit(int) {}
};

struct CVideoPlayer : IPlayer
{
  CVideoPlayer() { m_type = "video"; }
  ~CVideoPlayer() override { CloseFile(); }
  bool CloseFile(bool reopen = false) override;
  void Open()
  {
    m_needsClose = true;
    Driver::pictures = 1;
  }
  void StopThread() { ++joins; }

  int joins{};
  bool m_needsClose{};
  bool m_bAbortRequest{}, m_bCloseRequest{}, m_discMenuOnly{}, m_bStop{}, m_HasVideo{}, m_HasAudio{};
  Driver* m_pDemuxer{};
  Driver* m_pSubtitleDemuxer{};
  Driver* m_pInputStream{};
  Driver* m_processInfo{};
  Driver m_renderManager, m_Edl;
};

struct CServiceBroker
{
  static Driver* GetWinSystem() { return nullptr; }
  static CDataCacheCore& GetDataCacheCore() { return CDataCacheCore::GetInstance(); }
  static inline bool drawing{false};
  static CServiceBroker* GetAppMessenger()
  {
    static CServiceBroker messenger;
    return &messenger;
  }
  bool IsProcessThread() { return drawing; }
};
constexpr int LOGDEBUG{0};
struct CLog
{
  static void Log(int, const char*, const char* = nullptr) {}
  static void LogF(int, const char*, size_t = 0) {}
};
struct CRenderManager
{
  std::mutex m_statelock;
  Renderer* m_pRenderer{nullptr};
  Port* m_playerPort{nullptr};
  std::optional<CVideoSettings> m_pendingSettings;
  std::optional<int> m_pendingViewMode;
  void ApplyPendingSettings();
  void SetVideoSettings(const CVideoSettings& settings);
  void SetViewMode(int iViewMode);
  void DeleteRenderer();
  void Draw()
  {
    std::unique_lock lock(m_statelock);
    CServiceBroker::drawing = true;
    ApplyPendingSettings();
    CServiceBroker::drawing = false;
  }
};

#include "callbacks.inc"

static int failed;
static void check(bool ok, const char* what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  failed += !ok;
}

int main()
{
  CApplicationPlayer app;
  check(app.GetSubtitle() == -1 && app.GetAudioStream() == -1 && app.GetVideoStream() == -1,
        "no player has no current track");
  auto old = app.m_pPlayer = std::make_shared<IPlayer>();
  check(app.GetSubtitle() == 3 && app.GetSubtitle() == 3 && old->reads == 1,
        "read the current subtitle once");
  XbmcThreads::now += 999ms;
  check(app.GetSubtitle() == 3 && old->reads == 1, "still cached at 999 ms");
  XbmcThreads::now += 1ms;
  old->onRead = [&] { app.SetSubtitle(5); };
  check(app.GetSubtitle() == 3 && old->reads == 2, "the earlier query finishes");
  old->onRead = {};
  check(app.GetSubtitle() == 5 && old->reads == 2, "the late answer cannot overwrite a selection");
  app.SetAudioStream(7);
  app.SetVideoStream(8);
  app.SetSubtitleVisible(false);
  check(app.GetSubtitle() == -1 && old->reads == 3, "hiding subtitles can close their track");
  check(app.GetAudioStream() == 7 && app.GetVideoStream() == 8, "audio and video are independent");
  app.SetSubtitleVisible(true);
  old->onRead = [&] { app.InvalidateStreams(); };
  app.GetSubtitle();
  old->onRead = {};
  old->subtitle = 6;
  check(app.GetSubtitle() == 6, "reopening on the same player cancels the earlier query");
  old->onChange = [&]
  {
    app.m_pPlayer = std::make_shared<IPlayer>();
    app.InvalidateStreams();
  };
  app.SetSubtitle(10);
  check(app.GetSubtitle() == 3 && app.GetAudioStream() == 1 && app.GetVideoStream() == 2,
        "the old selection cannot follow the next player");
  auto current = app.m_pPlayer;
  bool once = false;
  current->onChange = [&]
  {
    if (!once)
    {
      once = true;
      app.SetSubtitle(0);
    }
  };
  app.SetSubtitle(4);
  check(app.GetSubtitle() == 0, "a later choice of track zero wins");

  Port port;
  CRenderManager manager;
  manager.m_playerPort = &port;
  manager.m_pRenderer = new Renderer;
  manager.SetVideoSettings({1, 10});
  manager.SetViewMode(1);
  manager.SetVideoSettings({2, 20});
  check(manager.m_pRenderer->calls == 0 && port.messages == 0, "no update mid-frame");
  manager.Draw();
  check(manager.m_pRenderer->color == 20 && manager.m_pRenderer->mode == 2 && port.messages == 1,
        "the next draw applies the latest matching settings and view");
  manager.Draw();
  check(manager.m_pRenderer->calls == 1 && port.messages == 1, "nothing to reapply");
  manager.SetVideoSettings({3, 30});
  CServiceBroker::drawing = true;
  manager.SetVideoSettings({4, 40});
  CServiceBroker::drawing = false;
  manager.Draw();
  check(manager.m_pRenderer->color == 40, "a menu change takes precedence over an earlier job");
  manager.SetVideoSettings({5, 50});
  manager.SetViewMode(5);
  manager.DeleteRenderer();
  manager.m_pRenderer = new Renderer;
  manager.Draw();
  check(manager.m_pRenderer->calls == 0 && port.messages == 1, "a new renderer owns a new picture");
  manager.DeleteRenderer();

  check(!StopResult(false, false, false), "end of file");
  check(StopResult(true, false, false), "stop before the end");
  check(!StopResult(true, true, false), "a stop in the menu counts as an end");
  check(StopResult(true, true, true), "a later stop remains a stop after menu handling");
  check(StopResult(false, false, true), "a stop arriving during a normal end is kept");
  for (bool explicitClose : {false, true})
  {
    CApplicationPlayer release;
    auto reader = std::make_shared<CVideoPlayer>();
    release.m_pPlayer = reader;
    reader->Open();
    Driver::releases = 0;
    release.ResetPlayer(explicitClose);
    check(!release.m_pPlayer && reader->joins == 1 && Driver::releases == 1,
          explicitClose ? "stop with a reader" : "end of file with a reader");
    release.DestroyRetiredPlayers();
    check(release.m_retiredPlayers.size() == 1, "retain a player while a query runs");
    auto next = std::make_shared<CVideoPlayer>();
    release.m_pPlayer = next;
    next->Open();
    reader.reset();
    release.DestroyRetiredPlayers();
    check(release.m_retiredPlayers.empty() && Driver::pictures == 1 && Driver::releases == 1,
          "the last query cannot clear the next paused picture");
    next->CloseFile();
    next->CloseFile();
    check(Driver::releases == 2 && next->joins == 1, "one close for each open");
    next->Open();
    next.reset();
    release.ResetPlayer(false);
    check(Driver::releases == 3 && release.m_retiredPlayers.empty(),
          "reopen and finish without other readers");
  }

  CApplicationPlayer music;
  auto audio = std::make_shared<IPlayer>();
  music.m_pPlayer = audio;
  music.ResetPlayer(false);
  check(audio->closes == 0, "do not issue stop at the natural end of audio");
  music.m_pPlayer = std::make_shared<IPlayer>();
  auto stopping = music.m_pPlayer;
  music.ResetPlayer(true);
  check(stopping->closes == 1, "explicit stop still closes audio");

  if (!failed)
    std::puts("PLAYER CHANGES PASSED");
  return failed ? 1 : 0;
}
