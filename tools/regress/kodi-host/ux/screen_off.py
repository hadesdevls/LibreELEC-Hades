# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
"""screen_off.py <Kodi source>: the picture that the user turns off, with the sound going on.

Kodi's own functions, run on a clock of this test: that the display stays awake and no screensaver comes for as long as
something sounds, that it may sleep after that, what brings the picture back and that it does nothing else, and that
neither the order itself nor the key that is still held does. And the window that is black: all of it, over everything,
with its words for a moment and nothing that is drawn again after them. Each of the changes listed below must be seen."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile

POWER, INPUT, WINDOW = ('xbmc/application/ApplicationPowerHandling.cpp', 'xbmc/input/InputManager.cpp',
                        'xbmc/windows/GUIWindowHadesDark.cpp')
DRAWS, FIRST = 'xbmc/guilib/GUIWindowManager.cpp', 'xbmc/application/Application.cpp'

# What Kodi has around those functions, as far as they ask
WORLD = r'''
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
using namespace std::chrono_literals;
inline int bad, total;
inline void Is(const char* what, bool ok) { ++total; if (!ok) ++bad, std::fprintf(stderr, "Screen off: %s\n", what); }
struct Clock
{
  using duration = std::chrono::nanoseconds; using rep = duration::rep; using period = duration::period;
  using time_point = std::chrono::time_point<Clock>;
  static constexpr bool is_steady = true;
  static inline time_point t{1h};
  static time_point now() { return t; }
};
struct CStopWatch
{
  bool runs{true}; Clock::time_point from{Clock::t};
  void StartZero() { runs = true; from = Clock::t; }
  void Stop() { runs = false; }
  bool IsRunning() const { return runs; }
  float GetElapsedSeconds() const { return std::chrono::duration<float>(Clock::t - from).count(); }
};
struct CLog { template<class... A> static void Log(A&&...) {} template<class... A> static void LogF(A&&...) {} };
enum { LOGINFO, LOGDEBUG };
struct CVariant { enum { VariantTypeObject }; std::map<std::string, bool> v; CVariant(int = 0) {} bool& operator[](const char* k) { return v[k]; } };
namespace ANNOUNCEMENT { enum { GUI }; }
struct Told { std::vector<std::string> said; template<class... A> void Announce(int, const char* what, A&&...) { said.push_back(what); } };
struct CSettings
{
  static constexpr const char* SETTING_SCREENSAVER_MODE = "mode"; static constexpr const char* SETTING_SCREENSAVER_TIME = "time";
  static constexpr const char* SETTING_SCREENSAVER_DISABLEFORAUDIO = "audio"; static constexpr const char* SETTING_POWERMANAGEMENT_DISPLAYSOFF = "off";
  std::string mode{"saver"}; int time{3}, off{10}; bool audio{false};
  std::string GetString(const char*) const { return mode; }
  int GetInt(const std::string& n) const { return n == "time" ? time : off; }
  bool GetBool(const char*) const { return audio; }
};
struct CDPMSSupport
{
  bool sleeps{false};
  bool IsSupported() const { return true; } std::vector<int> GetSupportedModes() const { return {1}; }
  bool EnablePowerSaving(int) { return sleeps = true; } bool DisablePowerSaving() { sleeps = false; return true; }
};
struct Inhibitor { bool on{false}; explicit operator bool() const { return on; } void Release() { on = false; } };
struct OsSaver { Inhibitor CreateInhibitor() { return {true}; } };
struct Context { int order{0}; int GetWidth() const { return 3840; } int GetHeight() const { return 2160; } int GetRenderOrder() const { return order; }
  void SetRenderOrder(int o) { order = o; } uint32_t MergeAlpha(uint32_t c) const { return c; } };
struct Win { std::shared_ptr<CDPMSSupport> dpms = std::make_shared<CDPMSSupport>(); OsSaver os; Context context;
  std::shared_ptr<CDPMSSupport> GetDPMSManager() { return dpms; } OsSaver* GetOSScreenSaver() { return &os; } Context& GetGfxContext() { return context; } };
constexpr int WINDOW_SCREENSAVER = 1, WINDOW_HADES_DARK = 93;
struct Windows { bool IsWindowActive(int) const { return false; } };
struct Gui { Windows windows; Windows& GetWindowManager() { return windows; } };
struct Input { bool mouse{true}; void SetMouseActive(bool on) { mouse = on; } };
struct CApplicationPlayer { bool video{false}, audio{false}, paused{false};
  bool IsPlaying() const { return video || audio; } bool IsPlayingVideo() const { return video; } bool IsPlayingAudio() const { return audio; }
  bool IsPaused() const { return paused; } };
struct CApplicationPowerHandling
{
  void ResetScreenSaver(); void ResetScreenSaverTimer(); void ResetSystemIdleTimer() {} bool ToggleDPMS(bool manual);
  void TurnPictureOff(); bool IsDark() const { return m_dark; } Clock::duration DarkFor() const; Clock::duration PictureSince() const;
  bool WakeUpScreenSaverAndDPMS(bool bPowerOffKeyPressed = false); void CheckScreenSaverAndDPMS();
  void CheckOSScreenSaverInhibitionSetting() {} void SetRenderGUI(bool) {}
  void ActivateScreenSaver() { m_screensaverActive = true; }
  bool WakeUpScreenSaver(bool = false) { return std::exchange(m_screensaverActive, false); }
  bool m_dpmsIsActive{false}, m_dpmsIsManual{false}, m_screensaverActive{false}, m_bResetScreenSaver{false}, m_bInhibitScreenSaver{false};
  int m_iScreenSaveLock{0}; std::atomic_bool m_dark{false}; std::atomic<Clock::time_point> m_darkSince{};
  CStopWatch m_screenSaverTimer, m_shutdownTimer, m_idleTimer; Inhibitor m_screensaverInhibitor;
};
struct Components { mutable CApplicationPlayer player; mutable CApplicationPowerHandling power;
  template<class T> T* GetComponent() const { if constexpr (std::is_same_v<T, CApplicationPlayer>) return &player; else return &power; } };
struct SettingsComponent { CSettings s; CSettings* GetSettings() { return &s; } };
struct Strings { const char* Get(int) const { return "words"; } }; struct Resources { Strings s; Strings& GetLocalizeStrings() { return s; } };
struct CServiceBroker
{
  static inline Win win; static inline Gui gui; static inline Input input; static inline Told told; static inline Components components;
  static inline SettingsComponent settings; static inline Resources resources;
  static Win* GetWinSystem() { return &win; } static Gui* GetGUI() { return &gui; } static Input& GetInputManager() { return input; }
  static Told* GetAnnouncementManager() { return &told; } static Components& GetAppComponents() { return components; }
  static SettingsComponent* GetSettingsComponent() { return &settings; } static Resources& GetResourcesComponent() { return resources; }
};
namespace TV { inline std::vector<bool> dark; inline void PictureIsDark(bool on) { dark.push_back(on); } }
'''

POWERS = r'''
#include "world.h"
constexpr uint32_t KEY_MOUSE_MOVE = 1, KEY_MOUSE_CLICK = 2;
struct CKey { unsigned int held{0}; unsigned int GetHeld() const { return held; } uint32_t GetButtonCode() const { return 0; } };
struct Keyboard { std::string GetKeyName(uint32_t) const { return {}; } } m_Keyboard;
CUT_POWER
// What a key and the mouse do before anything that they are for: true is that they do no more
bool KeyTaken(const CKey& key, bool processKey)
{
  auto* const appPower = &CServiceBroker::components.power;
CUT_HELD
CUT_KEY
  return false;
}
bool MouseTaken(uint32_t mousekey)
{
  auto* const appPower = &CServiceBroker::components.power;
CUT_MOUSE
  return false;
}
int main()
{
  auto& power = CServiceBroker::components.power; auto& player = CServiceBroker::components.player; auto& display = *CServiceBroker::win.dpms;
  auto& set = CServiceBroker::settings.s; auto& told = CServiceBroker::told.said;
  const auto go = [&](auto time) { for (const auto end = Clock::t + time; Clock::t < end;) Clock::t += 1s, power.CheckScreenSaverAndDPMS(); };
  const auto restart = [&] { Clock::t += 1h; power.m_dark = false; power.m_screensaverActive = power.m_dpmsIsActive = display.sleeps = false; player = {};
    power.ResetScreenSaver(); told.clear(); TV::dark.clear(); set = {}; };

  // ---- the display stays awake for what sounds, for hours, whatever is set; and nobody is told of a screensaver
  for (const bool audio : {false, true})
    for (const bool video : {false, true})
    {
      restart(); set.audio = audio; (video ? player.video : player.audio) = true;
      CServiceBroker::input.mouse = true;
      power.TurnPictureOff();
      Is("the picture is not off", power.IsDark());
      Is("the pointer stays on it", !CServiceBroker::input.mouse);
      go(5h);
      Is("the display sleeps, and the sound with it", !display.sleeps && !power.m_dpmsIsActive);
      Is("a screensaver comes, or is told of", !power.m_screensaverActive && told.empty());
      Is("it comes back by itself", power.IsDark());
      // ---- and once nothing sounds it may sleep, in its own time
      (video ? player.video : player.audio) = false;
      go(9min);
      Is("it sleeps before its time", !display.sleeps);
      go(2min);
      Is("nothing sounds, and it never sleeps", display.sleeps && power.IsDark());
      Is("one key is not enough", KeyTaken({}, false) && !power.IsDark() && !display.sleeps && !KeyTaken({}, false));
    }
  restart(); player = {.audio = true, .paused = true}; power.TurnPictureOff(); go(11min);
  Is("what is paused keeps it awake", display.sleeps);
  restart(); set.off = 0; power.TurnPictureOff(); go(5h);
  Is("it sleeps where that is turned off", !display.sleeps && !power.m_screensaverActive && power.IsDark());
  restart(); power.TurnPictureOff(); go(5min); power.WakeUpScreenSaverAndDPMS(); go(2min);
  Is("a screensaver comes as soon as a phone lights it", !power.IsDark() && !power.m_screensaverActive && !display.sleeps);
  go(2min);
  Is("or never again", power.m_screensaverActive);
  // ---- a screensaver that was there already
  restart(); power.ActivateScreenSaver(); power.TurnPictureOff(); player.audio = true; go(1min); power.m_bResetScreenSaver = true; go(1min);
  Is("what wakes a screensaver lights it", power.IsDark());
  Is("one key for both", KeyTaken({}, false) && !power.IsDark() && !power.m_screensaverActive && !KeyTaken({}, false));
  // ---- a display that sleeps has nothing to turn off
  restart(); power.ToggleDPMS(false); power.TurnPictureOff();
  Is("it is turned off behind a display that sleeps", !power.IsDark() && TV::dark.empty());

  // ---- the television is told, once each way
  restart(); power.TurnPictureOff(); Clock::t += 10s; const auto since = power.DarkFor(); power.TurnPictureOff();
  Is("asked twice, it begins again", power.DarkFor() == since && since == 10s && TV::dark == std::vector{true});
  KeyTaken({}, false); KeyTaken({}, false);
  Is("the television is not told that it is on", TV::dark == std::vector{true, false} && power.DarkFor() == 0s);

  // ---- what comes with the order, and what comes after it
  restart(); power.TurnPictureOff();
  Is("the event server lights it again", power.WakeUpScreenSaverAndDPMS() && power.IsDark());
  Clock::t += 250ms;
  Is("a key that bounces lights it", KeyTaken({}, false) && power.IsDark());
  Clock::t += 100ms;
  Is("the first key does something else too", KeyTaken({}, false) && !power.IsDark());
  Is("the second one does nothing", !KeyTaken({}, false));
  // (a key for the power or the volume does what it is for, and lights it)
  restart(); power.TurnPictureOff(); Clock::t += 5s;
  Is("the key of the power does nothing", !KeyTaken({}, true) && !power.IsDark());

  // ---- a key that is held: how long, by who counts it, and when it turned the picture off (from: the key was down before)
  for (const auto from : {0ms, 1ms, 260ms, 700ms})
    for (const auto late : {0ms, 1ms, 40ms})
    {
      restart(); power.TurnPictureOff();
      bool dark = true;
      for (auto at = 400ms; at < 8s; at += 33ms, Clock::t += 33ms)
      {
        if (at == 400ms) Clock::t += at;
        dark = dark && KeyTaken({static_cast<unsigned int>((at + from - std::min(late, at)).count())}, false) && power.IsDark();
      }
      Is("the key that turned it off turns it on while it is held", dark);
      Is("and the next one does not", KeyTaken({}, false) && !power.IsDark());
      bool quiet = true;
      const auto lit = Clock::t;
      for (Clock::t += 400ms; Clock::t < lit + 8s; Clock::t += 33ms)
        quiet = quiet && KeyTaken({static_cast<unsigned int>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::t - lit - late).count())}, false);
      Is("the key that turned it on moves something while it is held", quiet);
      Is("the next press does nothing", !KeyTaken({}, false));
      Clock::t += 400ms;
      Is("a key that is held does nothing any more", !KeyTaken({400}, false));
      Clock::t += 1s;
      Is("nor later", !KeyTaken({1400}, false));
    }
  // (and with no picture turned off ever, nothing of it)
  restart(); power.m_darkSince = Clock::time_point{};
  Is("a key that is held does nothing before it was ever off", !KeyTaken({60000}, false) && !MouseTaken(KEY_MOUSE_MOVE));

  // ---- the mouse: the hand that leaves it does not count, a click does, and later both
  restart(); power.TurnPictureOff(); Clock::t += 1900ms;
  Is("the hand that leaves the mouse lights it", MouseTaken(KEY_MOUSE_MOVE) && power.IsDark());
  Is("a click does not light it", MouseTaken(KEY_MOUSE_CLICK) && !power.IsDark());
  Is("the mouse is not for anything after it", !MouseTaken(KEY_MOUSE_CLICK));
  restart(); power.TurnPictureOff(); Clock::t += 3s;
  Is("the mouse does not light it", MouseTaken(KEY_MOUSE_MOVE) && !power.IsDark());
  std::printf("Screen off failures: %d/%d\n", bad, total);
  return bad != 0;
}
'''

# The window, whole, with the little of the interface that it uses
STUBS = {
    'guilib/GUIDialog.h': r'''
#pragma once
#include "world.h"
enum class DialogModalityType { MODELESS, MODAL };
enum { ANIM_TYPE_WINDOW_OPEN = 1, ANIM_TYPE_WINDOW_CLOSE = 2 };
enum { RENDER_ORDER_BACK_TO_FRONT = 7, RENDER_ORDER_ALL_BACK_TO_FRONT = 8, RENDER_ORDER_FRONT_TO_BACK = 9, RENDER_ORDER_WINDOW_SCREENSAVER = 2000000 };
using RENDER_ORDER = int;
struct CRect { float a{}, b{}, c{}, d{}; void SetRect(float x, float y, float z, float w) { a = x, b = y, c = z, d = w; } };
struct RESOLUTION_INFO { int iWidth{1920}, iHeight{1080}; };
struct CDirtyRegionList {};
struct CAnimation { int type; static CAnimation CreateFader(float, float, int, int, int type) { return {type}; } };
class CGUIDialog
{
public:
  CGUIDialog(int id, const char*, DialogModalityType) { Is("it is another window", id == WINDOW_HADES_DARK); }
  virtual ~CGUIDialog() = default;
  virtual void Process(unsigned int, CDirtyRegionList&) {}
  virtual void Render() {}
  void Open() { running = true; begins = Clock::t; moves = ANIM_TYPE_WINDOW_OPEN; OnInitWindow(); }
  void Close() { moves = ANIM_TYPE_WINDOW_CLOSE; begins = Clock::t; }
  bool IsDialogRunning() const { return running; }
  bool IsAnimating(int type) const { return running && moves == type && Clock::t - begins < 500ms; }
  void Frame(CDirtyRegionList& list)
  {
    UpdateVisibility();
    if (moves == ANIM_TYPE_WINDOW_CLOSE && !IsAnimating(ANIM_TYPE_WINDOW_CLOSE)) running = false;
    if (running) Process(0, list);
  }
  int marked{0};
  CRect m_renderRegion;
protected:
  virtual void UpdateVisibility() {}
  virtual void OnInitWindow() {}
  void MarkDirtyRegion() { ++marked; }
  void SetCoordsRes(const RESOLUTION_INFO& r) { m_coordsRes = r; }
  RESOLUTION_INFO m_coordsRes; bool m_needsScaling{false}; std::vector<CAnimation> m_animations; int m_renderOrder{0};
private:
  bool running{false}; int moves{0}; Clock::time_point begins{};
};
''',
    'guilib/GUITexture.h': r'''
#pragma once
#include "guilib/GUIDialog.h"
struct Quad { CRect r; uint32_t c; };
struct CGUITexture { static inline std::vector<Quad> quads; static void DrawQuad(const CRect& r, uint32_t c) { quads.push_back({r, c}); } };
''',
    'guilib/GUITextLayout.h': r'''
#pragma once
#include "guilib/GUIDialog.h"
class CGUIFont {};
enum { XBFONT_CENTER_X = 1, XBFONT_CENTER_Y = 2 };
namespace KODI::UTILS::COLOR { using Color = uint32_t; }
class CGUITextLayout
{
public:
  static inline std::vector<uint32_t> drawn; static inline bool whole;
  CGUITextLayout(CGUIFont*, bool) {} void Update(const std::string& s, float) { whole = s == "words"; }
  void Render(float x, float y, float, uint32_t c, uint32_t, uint32_t, float) { drawn.push_back(c); whole = whole && x == 960 && y == 540; }
};
''',
    'guilib/GUIFontManager.h': r'''
#pragma once
#include "guilib/GUITextLayout.h"
struct Fonts { CGUIFont one; CGUIFont* GetFont(const std::string& name) { return name == "font13" ? &one : nullptr; } };
inline Fonts g_fontManager;
''',
    'addons/Skin.h': '#pragma once\n#include "guilib/GUIDialog.h"\nnamespace ADDON { struct CSkinInfo { static void TranslateResolution(const char*, RESOLUTION_INFO&) {} }; }\n',
}
EMPTY = ('ServiceBroker.h', 'application/ApplicationComponents.h', 'application/ApplicationPlayer.h', 'application/ApplicationPowerHandling.h',
         'guilib/GUIFont.h', 'guilib/WindowIDs.h', 'resources/LocalizeStrings.h', 'resources/ResourcesComponent.h', 'utils/ColorUtils.h',
         'windowing/GraphicContext.h', 'windowing/WinSystem.h')

SCREEN = r'''
#include "world.h"
CUT_POWER
#include "guilib/GUITexture.h"
#include "guilib/GUIFontManager.h"
#include "GUIWindowHadesDark.cpp"
int main()
{
  auto& power = CServiceBroker::components.power; auto& player = CServiceBroker::components.player; auto& context = CServiceBroker::win.context;
  CGUIWindowHadesDark window; CDirtyRegionList list;
  const auto draw = [&](int order = RENDER_ORDER_ALL_BACK_TO_FRONT) { CGUITexture::quads.clear(); CGUITextLayout::drawn.clear(); context.order = order; window.Render(); return context.order == order; };
  const auto frames = [&](auto time) { window.marked = 0; for (const auto end = Clock::t + time; Clock::t < end;) Clock::t += 20ms, window.Frame(list); return window.marked; };
  Is("something is drawn with the picture on", frames(1s) == 0 && !window.IsDialogRunning() && !window.Covers());
  player.audio = true; power.TurnPictureOff();
  Is("it does not go off little by little", frames(300ms) >= 15 && window.IsDialogRunning() && !window.Covers());
  frames(700ms);
  Is("it does not cover all of it", window.Covers() && window.m_renderRegion.c == 3840 && window.m_renderRegion.d == 2160);
  Is("the words are not read", draw() && CGUITextLayout::drawn.size() == 1 && CGUITextLayout::drawn[0] >> 24 == 0xB0 && CGUITextLayout::whole);
  Is("it is not black under them", CGUITexture::quads.size() == 1 && CGUITexture::quads[0].c == 0xFF000000 && CGUITexture::quads[0].r.a == 0 &&
                                       CGUITexture::quads[0].r.b == 0 && CGUITexture::quads[0].r.c == 3840 && CGUITexture::quads[0].r.d == 2160);
  Is("they are not there long enough", frames(1900ms) == 0 && draw() && CGUITextLayout::drawn.size() == 1 && CGUITextLayout::drawn[0] >> 24 == 0xB0);
  Is("they do not go", frames(1500ms) > 10 && draw() && CGUITextLayout::drawn.empty() && CGUITexture::quads.size() == 1);
  Is("something is drawn again, for hours", frames(1h) == 0 && draw() && CGUITextLayout::drawn.empty() && window.Covers());
  // (the pass from the front draws nothing, as a black quad has no depth; the other one is as it was after it)
  Is("the pass from the front", draw(RENDER_ORDER_FRONT_TO_BACK) && CGUITexture::quads.empty());
  Is("the pass from the back", draw(RENDER_ORDER_BACK_TO_FRONT) && CGUITexture::quads.size() == 1);
  player.video = true;
  Is("the frames of a film are not taken", !window.Covers() && draw() && CGUITexture::quads.size() == 1);
  player.video = false;
  power.WakeUpScreenSaverAndDPMS();
  Is("it does not come back little by little", frames(200ms) >= 9 && !window.Covers() && window.IsDialogRunning());
  Is("words are seen as it comes back", draw() && CGUITextLayout::drawn.empty());
  frames(1s);
  Is("it stays", !window.IsDialogRunning() && !window.Covers());
  // (and the words each time)
  power.TurnPictureOff(); frames(1s);
  Is("the second time it does not say how", draw() && CGUITextLayout::drawn.size() == 1);
  // one that is turned on before they are gone
  power.WakeUpScreenSaverAndDPMS(); frames(20ms);
  Is("the words stay as it comes back", draw() && CGUITextLayout::drawn.empty());
  std::printf("Screen off failures: %d/%d (its window)\n", bad, total);
  return bad != 0;
}
'''

CHANGES = {
    'the display sleeps with the music': (POWER, '  if (m_dark && appPlayer && appPlayer->IsPlaying() && !appPlayer->IsPaused())\n    haveIdleActivity = true;\n', ''),
    'it never sleeps, with nothing to hear': (POWER, 'm_dark && appPlayer && appPlayer->IsPlaying() && !appPlayer->IsPaused()', 'm_dark'),
    'what is paused keeps it awake': (POWER, 'appPlayer->IsPlaying() && !appPlayer->IsPaused())\n    haveIdleActivity', 'appPlayer->IsPlaying())\n    haveIdleActivity'),
    'a screensaver comes over it': (POWER, 'm_screensaverActive || m_dark', 'm_screensaverActive'),
    'what wakes a screensaver lights it': (POWER, 'haveIdleActivity && !m_dark)', 'haveIdleActivity)'),
    'the pointer stays': (POWER, '  CServiceBroker::GetInputManager().SetMouseActive(false);\n', ''),
    'off behind a display that sleeps': (POWER, 'm_dark || m_dpmsIsActive', 'm_dark'),
    'asked twice, it begins again': (POWER, 'm_dark || m_dpmsIsActive', 'm_dpmsIsActive'),
    'the order lights it again': (POWER, '    if (DarkFor() < DARK_AT_LEAST)\n      return true;\n', ''),
    'it is not lit': (POWER, '    m_dark = false;\n', ''),
    'the first key is for something else too': (POWER, 'return result || lit;', 'return result;'),
    'the television keeps its panel dark': (POWER, '    TV::PictureIsDark(false);\n', ''),
    'when it was lit is not known': (POWER, '    m_darkSince = std::chrono::steady_clock::now();\n    m_dark = false;', '    m_dark = false;'),
    'a screensaver comes as soon as it is lit': (POWER, '    lit = true;\n    ResetScreenSaverTimer();\n', '    lit = true;\n'),
    'a key that is held goes on': (INPUT, 'key.GetHeld() > 0 &&\n      std::chrono::milliseconds(key.GetHeld() + 200)', 'false &&\n      std::chrono::milliseconds(key.GetHeld() + 200)'),
    'a key is for nothing after it': (INPUT, '!processKey && key.GetHeld() > 0 &&', '!processKey &&'),
    'who counts the ms is believed': (INPUT, 'key.GetHeld() + 200)', 'key.GetHeld())'),
    'the hand that leaves the mouse': (INPUT, 'appPower->DarkFor() < std::chrono::seconds(2)', 'false'),
    'a click is a hand that leaves it': (INPUT, 'mousekey == KEY_MOUSE_MOVE && appPower', 'appPower'),
    'the mouse does not light it': (INPUT, 'appPower->DarkFor() < std::chrono::seconds(2)', 'true'),
    'grey': (WINDOW, '0xFF000000', '0xF0000000'),
    'the words stay': (WINDOW, 'since <= START || since >= START + RISE + STAY + FALL', 'since <= START'),
    'the words again at each hour': (WINDOW, 'm_shown ? WordsAt(', 'm_shown ? 1 + WordsAt('),
    'it is drawn again without end': (WINDOW, 'std::exchange(m_moved, moves) || moves ||', 'true ||'),
    'the last step is not drawn': (WINDOW, 'if (std::exchange(m_moved, moves) || moves || std::exchange(m_words, words) != words)', 'if (moves)'),
    'the frames of a film are not taken': (WINDOW, ' &&\n         !CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>()->IsPlayingVideo()', ''),
    'what is under it goes at once': (WINDOW, '!IsAnimating(ANIM_TYPE_WINDOW_OPEN) &&', ''),
    'it does not open': (WINDOW, '    Open();\n', ''),
    'the order of the pass is left': (WINDOW, '  context.SetRenderOrder(order);\n}', '}'),
    'it is under the other ones': (DRAWS, '  Add(new CGUIWindowHadesDark);', '  // Add(new CGUIWindowHadesDark);'),
    'the shape of a projector leaves a part lit': (DRAWS, ' || window == WINDOW_HADES_DARK || !readShape()', ' || !readShape()'),
    'a film of its own is over it': (DRAWS, 'for (const int id : {WINDOW_SCREENSAVER_DIM, WINDOW_HADES_DARK})', 'for (const int id : {WINDOW_SCREENSAVER_DIM})'),
    'the menu that closes keeps the order': (FIRST, '  if (action.GetID() == ACTION_SCREEN_OFF)\n',
                                             '  if (CServiceBroker::GetGUI()->GetWindowManager().OnAction(action))\n    return true;\n'
                                             '  if (action.GetID() == ACTION_SCREEN_OFF)\n'),
    'the order does nothing': (FIRST, '    GetComponent<CApplicationPowerHandling>()->TurnPictureOff();\n', ''),
    'the end of the music lights the room': (FIRST, '    if (!appPower->IsDark()) // (Hades: the end of the music does not light the room)\n', ''),
}


def body(text, signature):
    at = text.index(signature)
    return text[at:text.index('\n}\n', at) + 3]


def between(text, first, last):
    at = text.index(first)
    return text[at:text.index(last, at)]


def failures(tree, edit=None):
    texts = {name: (tree / name).read_text(encoding='utf-8') for name in (POWER, INPUT, WINDOW, DRAWS, FIRST)}
    if edit:
        name, old, new = edit
        if texts[name].count(old) != 1:
            raise ValueError(f'expected once in {name}: {old!r}')
        texts[name] = texts[name].replace(old, new)
    draws, first = texts[DRAWS], texts[FIRST]
    order = body(first, 'bool CApplication::OnAction(const CAction &action)')
    # where they are: the window is the last one that is made of those that cover all, the order is one of Kodi before it
    # is one of a window (a dialog that is closing, as the menu that it is in, lets nothing through), and the end of what
    # plays does not light it (twice: the two windows that end with it)
    wired = (draws.find('  Add(new CGUIWindowHadesSaver);') < draws.find('\n  Add(new CGUIWindowHadesDark);') and
             'alone(GetWindow<CGUIWindowHadesDark>(WINDOW_HADES_DARK)) ||\n      alone(GetWindow<CGUIWindowHadesSaver>' in draws and
             'window == WINDOW_FULLSCREEN_VIDEO || window == WINDOW_HADES_DARK || !readShape()' in draws and
             draws.count('{WINDOW_SCREENSAVER_DIM, WINDOW_HADES_DARK}') == 2 and '    DestroyWindow(WINDOW_HADES_DARK);\n' in draws and
             0 < order.find('  if (action.GetID() == ACTION_SCREEN_OFF)\n  {\n    GetComponent<CApplicationPowerHandling>()->TurnPictureOff();\n'
                            '    return true;\n') < order.index('GetGUI()->GetWindowManager().OnAction(action))') and
             len(re.findall(r'if \(!appPower->IsDark\(\)\)[^\n]*\n\s*appPower->WakeUpScreenSaverAndDPMS\(\);', body(first, 'void CApplication::PlaybackCleanup()'))) == 2)
    if not wired:
        if not edit:
            print('Screen off: its window, or its order, is not where it has to be')
        return 1
    power = 'constexpr std::chrono::milliseconds DARK_AT_LEAST' + between(texts[POWER], '{300}', ';') + ';\n' + ''.join(
        body(texts[POWER], ('bool ' if what in ('ToggleDPMS(bool manual)', 'WakeUpScreenSaverAndDPMS(') else
                            'std::chrono::steady_clock::duration ' if what in ('DarkFor()', 'PictureSince()') else 'void ') +
             'CApplicationPowerHandling::' + what)
        for what in ('ResetScreenSaver()', 'ResetScreenSaverTimer()', 'ToggleDPMS(bool manual)', 'TurnPictureOff()', 'DarkFor()', 'PictureSince()',
                     'WakeUpScreenSaverAndDPMS(', 'CheckScreenSaverAndDPMS()'))
    power = power.replace('std::chrono::steady_clock', 'Clock').replace(' /* = false */', '')
    handle, mouse = body(texts[INPUT], 'bool CInputManager::HandleKey('), body(texts[INPUT], 'bool CInputManager::ProcessMouse(')
    parts = {'CUT_POWER': power, 'CUT_HELD': between(handle, '  if (!processKey', '  if (StringUtils::'),
             'CUT_KEY': between(handle, '  appPower->ResetScreenSaver();', '  if (iWin != '),
             'CUT_MOUSE': between(mouse, '  if (appPower->IsDark()', '  // Retrieve the corresponding action')}
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name, text in {**STUBS, **dict.fromkeys(EMPTY, '#pragma once\n'), 'world.h': '#pragma once\n' + WORLD,
                           'GUIWindowHadesDark.cpp': texts[WINDOW],
                           'GUIWindowHadesDark.h': (tree / WINDOW).with_suffix('.h').read_text(encoding='utf-8')}.items():
            (work / name).parent.mkdir(parents=True, exist_ok=True)
            (work / name).write_text(text, encoding='utf-8')
        failed = 0
        for name, text in (('powers', POWERS), ('screen', SCREEN)):
            for key, value in parts.items():
                text = text.replace(key, value)
            built = subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-missing-field-initializers',
                                    '-Wno-unused-variable', '-w' if edit else '-Werror', '-I', work, '-x', 'c++', '-', '-o', work / name],
                                   input=text, text=True, capture_output=edit is not None)
            # (a change that the compiler sees is seen: one of the words has its own check in the source)
            failed |= built.returncode or subprocess.run([work / name], capture_output=edit is not None).returncode
        return failed


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve()
    code = failures(root)
    if code or '--quick' in sys.argv:
        sys.exit(1 if code else 0)
    missed = [name for name, edit in CHANGES.items() if not failures(root, edit)]
    for name in missed:
        print('NOT SEEN: ' + name)
    print(f'Changes caught: {len(CHANGES) - len(missed)}/{len(CHANGES)}')
    sys.exit(1 if missed else 0)
