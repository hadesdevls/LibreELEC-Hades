/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * What WinSystemGbmDisplaySwitch.cpp and the functions of VideoPlayer.cpp under test use of Kodi, as a PC with
 * two displays that display_switch_test.cpp looks at: which output shows Kodi, what it carries, what plays.
 */
#pragma once

#include "windowing/gbm/DisplayModeMemory.h"
#include "windowing/gbm/DisplaySwitch.h"
#include "windowing/gbm/drm/DRMOutputChoice.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

#define HAVE_DVBRIDGE 1

enum { LOGDEBUG, LOGINFO, LOGWARNING, LOGERROR };
struct CLog
{
  template<typename... A>
  static void Log(int, const char*, A&&...)
  {
  }
};
struct StringUtils
{
  static int Replace(std::string& text, const std::string& from, const std::string& to)
  {
    int n = 0;
    for (size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size(), ++n)
      text.replace(at, from.size(), to);
    return n;
  }
};
struct CVariant
{
  std::string text;
  explicit CVariant(std::string t) : text(std::move(t)) {}
};

using KODI::WINDOWING::GBM::DRMOutput;

// ---- the PC
struct Pc
{
  int output{0}; //!< where Kodi is
  bool video{false}; //!< the video is set up on it (plane, HDR signalling, native Dolby Vision)
  int endsIn{0}; //!< frames until what is left of it is gone
  bool videoMode{false}; //!< its mode is the one of a video
  bool modeset{false};
  bool rate{false}; //!< the video at its own rate
  std::vector<std::string> log; //!< what happened, in its order
};
inline Pc g_pc;
inline std::mutex g_pcLock;
inline void Note(const std::string& what)
{
  std::unique_lock lock(g_pcLock);
  g_pc.log.push_back(what);
}

struct CDRMConnector
{
  std::string name;
  const std::string& GetName() const { return name; }
};
struct CDRMUtils
{
  virtual ~CDRMUtils() = default;
  std::vector<DRMOutput> outputs;
  std::vector<std::unique_ptr<CDRMConnector>> connectors;
  bool askedKernel{false};
  std::vector<DRMOutput> OwnOutputs(bool now, bool)
  {
    askedKernel = askedKernel || now;
    return outputs;
  }
  CDRMConnector* GetOwnConnector(int at) { return connectors.at(static_cast<size_t>(at)).get(); }
  CDRMConnector* GetConnector() { return connectors.at(static_cast<size_t>(g_pc.output)).get(); }
  std::string GetNode() const { return "/dev/dri/card0"; }
};
struct CDRMAtomic : CDRMUtils
{
  bool active{true};
  bool IsActive() const { return active; }
  bool ModesetPending() const { return g_pc.modeset; }
};
struct CDRMDisplayWatch
{
  std::string asked;
  void SetAsked(const std::string& a) { asked = a; }
};

// ---- the application
enum { TMSG_CALLBACK, TMSG_RESTARTAPP, TMSG_MEDIA_STOP };
namespace KODI::MESSAGING
{
struct ThreadMessageCallback
{
  void (*callback)(void*){nullptr};
  void* userptr{nullptr};
  void (*discard)(void*){nullptr};
};
} // namespace KODI::MESSAGING
struct Messenger
{
  std::deque<KODI::MESSAGING::ThreadMessageCallback*> posted;
  bool restarted{false}, stopped{false};
  bool thread{true};
  ~Messenger()
  {
    for (auto* call : posted) // (what is left when Kodi stops: CApplicationMessenger::Cleanup())
      call->discard(call->userptr);
  }
  bool IsProcessThread() const { return thread; }
  void PostMsg(int what)
  {
    restarted = restarted || what == TMSG_RESTARTAPP;
    stopped = stopped || what == TMSG_MEDIA_STOP;
  }
  void PostMsg(int, int, int, void* call)
  {
    posted.push_back(static_cast<KODI::MESSAGING::ThreadMessageCallback*>(call));
  }
};
struct Application
{
  bool stopping{false};
  bool IsStopping() const { return stopping; }
};
inline Application g_application;

enum class RenderStereoMode { OFF, SPLIT_HORIZONTAL };
enum RESOLUTION { RES_DESKTOP = 16, RES_MENUS = 17 };
struct CGraphicContext
{
  RenderStereoMode stereo{RenderStereoMode::OFF};
  bool calibrating{false};
  RenderStereoMode GetStereoMode() const { return stereo; }
  bool IsCalibrating() const { return calibrating; }
  void SetVideoResolution(RESOLUTION, bool)
  {
    if (g_pc.videoMode)
      Note("the mode of the interface");
    g_pc.videoMode = false;
  }
};
struct CDisplaySettings
{
  static CDisplaySettings& GetInstance()
  {
    static CDisplaySettings s;
    return s;
  }
  RESOLUTION GetCurrentResolution() const { return RES_MENUS; }
};

// ---- the interface: the notices, and the question with somebody (or nobody) before it
struct CGUIDialogKaiToast
{
  enum { Info };
  static inline std::vector<std::string> told;
  static void QueueNotification(int, const std::string&, const std::string& text, int)
  {
    told.push_back(text);
  }
};
enum { WINDOW_DIALOG_YES_NO = 10100 };
void Frame(); //!< the frames that go on under a question (display_switch_test.cpp)
struct CGUIDialogYesNo
{
  enum DialogResult { DIALOG_RESULT_CANCEL = -1, DIALOG_RESULT_NO, DIALOG_RESULT_YES };
  enum class Answer { NOBODY, STAY, BACK, KEY_AGAIN, DISPLAY_GOES };
  static inline Answer answer{Answer::STAY};
  static inline std::vector<std::string> asked;
  static inline bool closed{false}; //!< the last one was closed by Kodi, before its time
  static inline std::function<void()> meanwhile;
  static inline CGUIDialogYesNo* it;
  bool running{false}, autoClosed{false};
  CGUIDialogYesNo() { it = this; }
  bool IsDialogRunning() const { return running; }
  bool IsAutoClosed() const { return autoClosed; }
  void Reset() { autoClosed = false; }
  void Close(bool) { running = false; }
  static DialogResult ShowAndGetInput(const CVariant&, const CVariant& text, const CVariant&, const CVariant&,
                                      const CVariant&, unsigned int)
  {
    asked.push_back(text.text);
    it->running = true;
    for (int frame = 0; frame < 12 && it->running; ++frame)
    {
      Frame();
      if (frame == 6 && meanwhile)
        meanwhile();
    }
    closed = !it->running;
    it->running = false;
    if (closed)
      return DIALOG_RESULT_CANCEL;
    it->autoClosed = answer == Answer::NOBODY || answer == Answer::KEY_AGAIN || answer == Answer::DISPLAY_GOES;
    return answer == Answer::STAY ? DIALOG_RESULT_YES : DIALOG_RESULT_NO;
  }
};
struct WindowManager
{
  CGUIDialogYesNo question;
  template<class T>
  T* GetWindow(int)
  {
    return &question;
  }
};
struct CGUIComponent
{
  WindowManager windows;
  bool skin{true};
  WindowManager& GetWindowManager() { return windows; }
  bool GetSkinInfo() const { return skin; }
};
struct Strings
{
  std::map<uint32_t, std::string> texts; //!< those of strings.po
  std::string Get(uint32_t id) const { return texts.count(id) ? texts.at(id) : "?"; }
};
struct Resources
{
  Strings strings;
  Strings& GetLocalizeStrings() { return strings; }
};
struct CGUIUtils
{
  static std::string GetHadesString(uint32_t, uint32_t) { return "button"; }
};

// ---- the player: CVideoPlayer with the functions of VideoPlayer.cpp, on a thread of its own
struct CThread
{
  template<typename T>
  static void Sleep(T t)
  {
    std::this_thread::sleep_for(t / 10);
  }
};
struct CDVDMsg
{
  enum Message { PLAYER_LEAVE_DISPLAY, PLAYER_SEEK, OTHER };
  Message type;
  explicit CDVDMsg(Message t) : type(t) {}
  virtual ~CDVDMsg() = default;
};
struct CDVDMsgPlayerSeek : CDVDMsg
{
  struct CMode
  {
    double time{0};
    bool relative{false}, backward{false}, accurate{false}, trickplay{false}, sync{true};
  } mode;
  explicit CDVDMsgPlayerSeek(CMode m) : CDVDMsg(PLAYER_SEEK), mode(m) {}
};
struct Queue
{
  std::mutex lock;
  std::deque<std::shared_ptr<CDVDMsg>> first, then;
  void Put(std::shared_ptr<CDVDMsg> m, int priority = 0)
  {
    std::unique_lock l(lock);
    (priority > 0 ? first : then).push_back(std::move(m));
  }
  std::shared_ptr<CDVDMsg> Get()
  {
    std::unique_lock l(lock);
    auto& from = first.empty() ? then : first;
    if (from.empty())
      return nullptr;
    auto m = from.front();
    from.pop_front();
    return m;
  }
};
struct Renderer
{
  void UnInit()
  {
    Note("the renderer goes");
    std::unique_lock lock(g_pcLock);
    if (g_pc.video)
      g_pc.endsIn = 4;
    g_pc.video = false;
  }
  void PreInit() {}
};
struct Demuxer
{
  void DVOutputChoiceChanged() { Note("the demuxer looks at the display"); }
};
struct CurrentStream
{
  const char* name;
  int64_t demuxerId;
  int id;
  int source;
};
struct IPlayer
{
  virtual ~IPlayer() = default;
  virtual bool LeaveDisplay() { return false; }
  virtual bool HasLeftDisplay() { return false; }
  virtual void TakeDisplay() {}
};
struct CVideoPlayer : IPlayer
{
  Queue m_messenger;
  Renderer m_renderManager;
  std::unique_ptr<Demuxer> m_pDemuxer{std::make_unique<Demuxer>()};
  CurrentStream m_CurrentVideo{"video", 5, 0, 2}, m_CurrentAudio{"sound", 5, 1, 2};
  std::atomic<bool> m_HasVideo{true}, m_bAbortRequest{false}, m_menu{false}, m_discMenuOnly{false},
      m_hadesPatterns{false}, m_hadesStills{false}, m_busy{false};
  std::atomic<int64_t> position{61234};
  std::atomic<int> seeks{0};
  bool IsInMenu() const { return m_menu; }
  int64_t GetUpdatedTime() const { return position; }
  void CloseStream(CurrentStream& s, bool)
  {
    if (s.id < 0)
      return;
    Note(std::string(s.name) + " closes");
    s = {s.name, -1, -1, 0};
  }
  void OpenStream(CurrentStream& s, int64_t demuxerId, int id, int source)
  {
    int output;
    {
      std::unique_lock lock(g_pcLock);
      output = g_pc.output;
      if (s.name[0] == 'v')
      {
        g_pc.video = true;
        g_pc.videoMode = true;
        g_pc.rate = true;
      }
    }
    s = {s.name, demuxerId, id, source};
    Note(std::string(s.name) + " " + std::to_string(id) + " opens on " + std::to_string(output));
  }
#include "display_switch_player.h" // the declarations of VideoPlayer.h

  std::thread thread;
  void Run()
  {
    thread = std::thread(
        [this]
        {
          while (!m_bAbortRequest)
          {
            // (its thread waits for the network: no message is got to)
            const auto m = m_busy ? nullptr : m_messenger.Get();
            if (m && m->type == CDVDMsg::PLAYER_LEAVE_DISPLAY)
              WaitForDisplay();
            else if (m && m->type == CDVDMsg::PLAYER_SEEK)
            {
              const auto seek = std::static_pointer_cast<CDVDMsgPlayerSeek>(m)->mode;
              Note(std::string(seek.accurate ? "accurate" : "inaccurate") + " seek to " +
                   std::to_string(static_cast<int>(seek.time)));
              ++seeks; // (the test reads the log once it sees this)
            }
            else if (!m)
              std::this_thread::sleep_for(1ms);
          }
        });
  }
  ~CVideoPlayer() override
  {
    m_bAbortRequest = true;
    if (thread.joinable())
      thread.join();
  }
};
struct CApplicationPlayer
{
  std::shared_ptr<IPlayer> player;
  std::shared_ptr<CVideoPlayer> video; //!< the same one, where it plays a video
  bool IsPlayingVideo() const { return player != nullptr; }
  bool LeaveDisplay() { return player && player->LeaveDisplay(); }
  bool HasLeftDisplay() { return player && player->HasLeftDisplay(); }
  void TakeDisplay()
  {
    if (player)
      player->TakeDisplay();
  }
};
struct CApplicationPowerHandling
{
  int woken{0};
  bool WakeUpScreenSaverAndDPMS()
  {
    ++woken;
    return true;
  }
};
struct Components
{
  std::shared_ptr<CApplicationPlayer> player{std::make_shared<CApplicationPlayer>()};
  std::shared_ptr<CApplicationPowerHandling> power{std::make_shared<CApplicationPowerHandling>()};
  template<class T>
  std::shared_ptr<T> GetComponent()
  {
    if constexpr (std::is_same_v<T, CApplicationPlayer>)
      return player;
    else
      return power;
  }
};

// ---- the files
inline std::map<std::string, std::string> g_files;
namespace XFILE
{
struct CFile
{
  std::string name;
  bool OpenForWrite(const std::string& n, bool)
  {
    name = n;
    g_files[n].clear();
    return true;
  }
  ssize_t Write(const void* data, size_t size)
  {
    g_files[name].append(static_cast<const char*>(data), size);
    return static_cast<ssize_t>(size);
  }
  void Close() {}
  static bool Rename(const std::string& from, const std::string& to)
  {
    g_files[to] = g_files[from];
    return g_files.erase(from) == 1;
  }
};
} // namespace XFILE
namespace KODI::UTILS
{
inline std::string ReadSmallFile(const std::string& path, size_t)
{
  return g_files.count(path) ? g_files.at(path) : std::string();
}
} // namespace KODI::UTILS

// ---- the window system, with the members that the header of the real one declares for this
namespace KODI::WINDOWING::GBM
{
struct CWinSystemBase
{
  virtual ~CWinSystemBase() = default;
};
struct CWinSystemGbm : CWinSystemBase
{
  enum class OutputMoved { MOVED, STAYED, LOST };
  std::shared_ptr<CDRMUtils> m_DRM{std::make_shared<CDRMAtomic>()};
  std::unique_ptr<CDRMDisplayWatch> m_displayWatch{std::make_unique<CDRMDisplayWatch>()};
  std::atomic<bool> m_dispReset{false};
  std::string m_monitorSetting{"HDMI-A-1"};
  CDRMConnector* m_moveUndo{nullptr};
  CGraphicContext gfx;
  std::vector<OutputMoved> refuses; //!< how the moves to come end
  CGraphicContext& GetGfxContext() { return gfx; }
  void EndVideoAtOwnRate() { g_pc.rate = false; }
  bool menusSetting{false}, menusHdr{false}; //!< HDR for the menus: asked for, and on the output
  void DVMenusStop(const char*)
  {
    g_pc.modeset = g_pc.modeset || menusHdr;
    menusHdr = false;
  }
  bool OutputMoveBlocked()
  {
    std::unique_lock lock(g_pcLock);
    return g_pc.video || g_pc.endsIn > 0 || menusHdr;
  }
  OutputMoved MoveOutputTo(CDRMConnector* target, const char*)
  {
    const bool clean =
        !g_pc.video && g_pc.endsIn == 0 && !g_pc.videoMode && !g_pc.rate && !g_pc.modeset && !menusHdr;
    OutputMoved how = OutputMoved::MOVED;
    if (!refuses.empty())
    {
      how = refuses.front();
      refuses.erase(refuses.begin());
    }
    if (how == OutputMoved::MOVED)
      for (size_t i = 0; i < m_DRM->connectors.size(); ++i)
        if (m_DRM->connectors[i].get() == target)
          g_pc.output = static_cast<int>(i);
    g_pc.modeset = how == OutputMoved::MOVED;
    m_dispReset = how == OutputMoved::MOVED;
    Note((how == OutputMoved::MOVED ? "moves to " : "does not move to ") + target->name +
         (clean ? "" : " UNDER A VIDEO"));
    return how;
  }
  std::string DisplayModeKey() const
  {
    const auto& model = m_DRM->outputs[static_cast<size_t>(g_pc.output)].model;
    return model.empty() ? "" : "maker / " + model;
  }
  std::string DisplayWaitKey() const
  {
    const std::string key = DisplayModeKey();
    return key.empty() ? key : m_DRM->outputs[static_cast<size_t>(g_pc.output)].name + ": " + key;
  }
#include "display_switch_winsystem.h" // the declarations of WinSystemGbm.h
};
} // namespace KODI::WINDOWING::GBM

struct CServiceBroker
{
  static inline std::shared_ptr<Messenger> messenger;
  static inline std::unique_ptr<CGUIComponent> gui;
  static inline std::unique_ptr<Components> components;
  static inline std::unique_ptr<KODI::WINDOWING::GBM::CWinSystemGbm> winSystem;
  static inline Resources resources;
  static std::shared_ptr<Messenger> GetAppMessenger() { return messenger; }
  static CGUIComponent* GetGUI() { return gui.get(); }
  static Components& GetAppComponents() { return *components; }
  static KODI::WINDOWING::GBM::CWinSystemBase* GetWinSystem() { return winSystem.get(); }
  static Resources& GetResourcesComponent() { return resources; }
};
