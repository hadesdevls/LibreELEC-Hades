/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// No devices, scripts or service. Exercise the actual input observer and TV
// question with an in-memory USB tree, a display clock and a modal window.
#include <array>
#include <cstring>
#include <functional>
#include <linux/input.h>

namespace
{
uint64_t micros;
auto InputTime()
{
  return std::chrono::steady_clock::time_point{std::chrono::microseconds{micros}};
}
struct Node
{
  const char* type{};
  Node* parent{};
  int refs{};
};
struct Device
{
  Node* node{};
};
struct Event
{
  int type;
  Device* device;
  unsigned int code;
  bool down;
  uint64_t time;
};
enum { LIBINPUT_EVENT_KEYBOARD_KEY, LIBINPUT_EVENT_DEVICE_REMOVED, LIBINPUT_KEY_STATE_PRESSED = 1 };
auto libinput_event_get_type(Event* event) { return event->type; }
auto* libinput_event_get_device(Event* event) { return event->device; }
auto* libinput_event_get_keyboard_event(Event* event) { return event; }
auto libinput_event_keyboard_get_key(Event* event) { return event->code; }
auto libinput_event_keyboard_get_key_state(Event* event) { return event->down; }
auto libinput_event_keyboard_get_time_usec(Event* event) { return event->time; }
auto* libinput_device_get_udev_device(Device* device)
{
  if (device->node)
    ++device->node->refs;
  return device->node;
}
Node* udev_device_get_parent_with_subsystem_devtype(Node* node, const char* bus, const char* type)
{
  if ((type && !strcmp(type, "usb_device") && !strcmp(bus, "usb")) ||
      (!type && !strcmp(bus, "pci")))
    return node->parent;
  return nullptr;
}
const char* udev_device_get_sysattr_value(Node* host, const char* kind)
{
  return !strcmp(kind, "class") ? host->type : nullptr;
}
void udev_device_unref(Node* node) { --node->refs; }
} // namespace

// PROFILE_KEY

class CLibInputHandler
{
public:
  using libinput_event_type = int;
  using libinput_device = Device;
  static void ProcessEvent(Event* ev)
  {
    // KEY_INPUT
  }
};

#include "guilib/WindowIDs.h"
#include <unordered_map>

enum
{
  GUI_MSG_CLICKED = 1, GUI_MSG_LOSTFOCUS, ACTION_SELECT_ITEM, ANIM_TYPE_WINDOW_OPEN,
  ANIM_TYPE_WINDOW_CLOSE, GUI_MSG_WINDOW_INIT, GUI_MSG_WINDOW_DEINIT,
  CONTROL_NO_BUTTON = 10, CONTROL_YES_BUTTON, CONTROL_CUSTOM_BUTTON
};

struct CGUIMessage
{
  int type, sender;
  CGUIMessage(int message, int from, int, int = 0) : type(message), sender(from) {}
  void SetStringParam(const std::string&) {}
  int GetMessage() const { return type; }
  int GetSenderId() const { return sender; }
  int GetParam1() const { return ACTION_SELECT_ITEM; }
};

struct CVariant : public std::string
{
  using std::string::string;
  CVariant(int id) : std::string(std::to_string(id)) {}
};
using CDirtyRegionList = int;
struct CGUIDialogBoxBase
{
  const int window;
  explicit CGUIDialogBoxBase(int id, const std::string&) : window(id) {}
  virtual ~CGUIDialogBoxBase() = default;
  std::string m_strHeading, m_text, m_strChoices[3], m_closedHeading, m_closedText;
  mutable std::mutex m_section;
  bool m_bConfirmed{}, m_bCanceled{}, m_bCustom{}, m_bDeclined{}, m_closing{}, m_bAutoClosed{};
  int focusedControl{CONTROL_NO_BUTTON};
  bool visible{true}, disabled{}, focus{true}, m_active{}, animating{}, closingEffect{};
  bool m_autoClosing{}, m_windowLoaded{true}, stopLoop{};
  unsigned int m_closes{}, timeout{}, opens{};
  std::function<void()> run;
  bool OnBack(int) { Close(); return true; }
  virtual bool OnMessage(CGUIMessage& message);
  virtual void OnInitWindow() {}
  bool HasFocus() const { return focus; }
  bool IsDisabled() const { return disabled; }
  bool IsVisible() const { return visible; }
  bool IsConfirmed() const { return m_bConfirmed; }
  bool IsModalDialog() const { return true; }
  bool IsAnimating(int type) const { return type == ANIM_TYPE_WINDOW_CLOSE ? m_closing : animating; }
  bool HasAnimation(int) const { return closingEffect; }
  void QueueAnimation(int) {}
  void DisableAnimations() { closingEffect = false; }
  void ResetControlStates() { focusedControl = 0; }
  void FreeResources(bool) {}
  bool IsDialogRunning() const { return m_active; }
  bool IsAutoClosed() const { return m_bAutoClosed; }
  bool IsDeclined() const { return m_bDeclined; }
  int GetID() const { return window; }
  int GetFocusedControlID() const { return focusedControl; }
  auto* GetControl(int id) { return id == CONTROL_YES_BUTTON ? this : nullptr; }
  void SetInvalid() {}
  void SetAutoClose(unsigned int delay) { timeout = delay; }
  void SetChoice(int id, const std::string& label) { m_strChoices[id] = label; }
  void SetHeading(const std::string& label) { m_strHeading = label; }
  void SetText(const std::string& label) { m_text = label; }
  void Process(unsigned int, CDirtyRegionList&) {}
  void Render() {}
  void Close(bool forceClose = false);
  unsigned int GetClosed(std::string& heading, std::string& text) const;
  virtual void Open_Internal(bool, const std::string&, const std::atomic<bool>*);
  void Open() { Open_Internal(true, "", nullptr); }
};

using CGUIWindow = CGUIDialogBoxBase;
class CGUIWindowManager
{
public:
  std::unordered_map<int, std::shared_ptr<CGUIWindow>> m_mapWindows;
  std::vector<std::shared_ptr<CGUIWindow>> m_activeDialogs;
  bool tv{true};
  CGUIWindowManager& GetWindowManager() { return *this; }
  bool IsProcessThread() const { return tv; }
  bool Initialized() const { return true; }
  int GetActiveWindow() const { return WINDOW_FULLSCREEN_VIDEO; }
  template<class Dialog>
  Dialog* GetWindow(int id)
  {
    const auto it = m_mapWindows.find(id);
    return it != m_mapWindows.end() ? dynamic_cast<Dialog*>(it->second.get()) : nullptr;
  }
  int GetTopmostModalDialog() const { return GetTopmostDialog(true, false); }
  bool IsWindowActive(int id, bool ignoreClosing) const;
  int GetTopmostDialog(bool modal, bool ignoreClosing) const;
  void RegisterDialog(CGUIWindow* dialog);
  void RemoveDialog(int id);
  void DeInitialize();
  void Create();
  void Destroy();
  void Add(CGUIWindow* window)
  {
    auto owned = std::shared_ptr<CGUIWindow>(window);
    m_mapWindows.emplace(window->GetID(), std::move(owned));
  }
  void DestroyWindow(int id) { m_mapWindows.erase(id); }
  bool ProcessRenderLoop(bool)
  {
    const auto current = m_activeDialogs.back();
    if (current->run)
      current->run();
    if (current->stopLoop)
      return false;
    current->Close(true);
    return true;
  }
};

struct CServiceBroker
{
  struct Resources
  {
    std::array<std::string, 6> labels;
    const Resources& GetLocalizeStrings() const { return *this; }
    const std::string& Get(uint32_t id) const { return labels.at(id - 65850); }
  };
  static inline Resources resources;
  static Resources& GetResourcesComponent() { return resources; }
  static inline CGUIWindowManager gui;
  static CGUIWindowManager* GetGUI() { return &gui; }
  static CGUIWindowManager* GetAppMessenger() { return &gui; }
  static std::recursive_mutex& GetGfxContext()
  {
    static std::recursive_mutex gfx;
    return gfx;
  }
  static CServiceBroker* GetWinSystem()
  {
    static CServiceBroker broker;
    return &broker;
  }
};

#define SET_CONTROL_FOCUS(id, param) focusedControl = (id)
#define SET_CONTROL_VISIBLE(id) ((void)0)
#define SET_CONTROL_HIDDEN(id) ((void)0)
class CGUIDialogYesNo : public CGUIDialogBoxBase
{
  // PRIVATE_API
  int m_defaultButtonId{};
public:
  explicit CGUIDialogYesNo(int overrideId = -1);
  ~CGUIDialogYesNo() override;
  enum DialogResult { DIALOG_RESULT_CANCEL = -1, DIALOG_RESULT_NO, DIALOG_RESULT_YES, DIALOG_RESULT_CUSTOM };
  DialogResult GetResult() const;
  static DialogResult ShowAndGetInput(const CVariant&, const CVariant&, const CVariant&,
                                      const CVariant&, const CVariant&, unsigned int, int);
  // PICTURE_API
  bool OnMessage(CGUIMessage& message) override;
  bool OnBack(int actionID);
  void OnInitWindow() override;
  void Process(unsigned int currentTime, CDirtyRegionList& dirtyregions);
  void Reset();
  void Click(int id, int type = GUI_MSG_CLICKED)
  {
    CGUIMessage message{type, id, 0};
    OnMessage(message);
  }
  void Step()
  {
    int dirty{};
    Process(0, dirty);
  }
  void Draw()
  {
    focusedControl = CONTROL_YES_BUTTON;
    Step();
    Render();
  }
};

// PICTURE_DIALOG
// PICTURE_CLICK
// PICTURE_RESET
// WINDOW_LIFETIME
#undef SET_CONTROL_HIDDEN
#undef SET_CONTROL_VISIBLE
#undef SET_CONTROL_FOCUS

bool CGUIDialogBoxBase::OnMessage(CGUIMessage& message)
{
  if (message.GetMessage() == GUI_MSG_WINDOW_INIT)
  {
    ++opens;
    OnInitWindow();
    m_bConfirmed = false;
  }
  if (message.GetMessage() == GUI_MSG_WINDOW_DEINIT)
  {
    // SNAPSHOT
    // UNREGISTER
    m_active = false;
  }
  return true;
}

void CGUIDialogBoxBase::Close(bool forceClose)
{
  // CLOSE_ANIMATION
}

void CGUIWindowManager::Create()
{
  // ADD_DIALOGS
}
void CGUIWindowManager::Destroy()
{
  // DESTROY_DIALOGS
}

namespace
{
struct TrialWindow
{
  TestTV tv;
  CGUIDialogYesNo& dialog;
  CGUIDialogYesNo& normal;
  Node host{"0x0c0330"}, usb{nullptr, &host}, keyboard{nullptr, &usb};
  Device device{&keyboard}, second{&keyboard};
  uint64_t offer = tv.Change(Action::PROPOSE, tv.Preview());
  int before = writes;
  static CGUIDialogYesNo& Fresh()
  {
    auto& ui = CServiceBroker::gui;
    ui = {}; // Each case gets a fresh registry, even when testing a missing removal.
    ui.Create();
    return *ui.GetWindow<CGUIDialogYesNo>(WINDOW_DIALOG_HADES_PROFILE_CONFIRM);
  }
  ~TrialWindow() { CServiceBroker::gui.Destroy(); }
  TrialWindow()
    : dialog(Fresh()), normal(*CServiceBroker::gui.GetWindow<CGUIDialogYesNo>(WINDOW_DIALOG_YES_NO))
  {
    micros = tv.tick * 1000;
    CServiceBroker::resources.labels = {"Question", "Profile {0:d}", "USB", "Again", "Confirm", "End"};
  }

  void Edge(bool down, unsigned int code = KEY_ENTER, Device* source = nullptr,
            uint64_t when = 0, int type = LIBINPUT_EVENT_KEYBOARD_KEY)
  {
    ++micros;
    Event event{type, source ? source : &device, code, down, when ? when : micros};
    CLibInputHandler::ProcessEvent(&event);
  }
  void Key(unsigned int code = KEY_ENTER)
  {
    Edge(true, code);
    dialog.Click(CONTROL_YES_BUTTON);
    Edge(false, code);
  }
  auto Ask()
  {
    return CGUIDialogYesNo::ShowPictureProfile(tv.owner, offer);
  }
  bool Clean()
  {
    return offer && !dialog.m_active && !normal.m_active && tv.Back() && !keyboard.refs &&
           before == writes && files.empty() && CServiceBroker::gui.m_activeDialogs.empty();
  }
};

int AddonQuestion()
{
  const char* heading = "Add-on";
  const char* message = "Continue?";
  const char* nolabel = "No";
  const char* yeslabel = "Yes";
  const char* customlabel = "Later";
  constexpr int autoclose = 17000;
  constexpr int defaultbutton = CONTROL_YES_BUTTON;
  // ADDON_CALL
}

void Modals()
{
  using Dialog = CGUIDialogYesNo;
  auto& manager = CServiceBroker::gui;
  {
    TrialWindow w;
    w.dialog.Open();
    Check(manager.m_mapWindows.size() == 2 && !w.dialog.opens &&
              w.dialog.GetID() != w.normal.GetID() && manager.m_activeDialogs.empty(),
          "independent windows with no direct launch");
  }
  Check(manager.m_mapWindows.empty(), "retire both window registrations");
  for (bool closing : {false, true})
  {
    TrialWindow w;
    auto& n = w.normal;
    n.closingEffect = closing;
    bool intact = false;
    n.run = [&] {
      if (closing)
        n.Click(CONTROL_CUSTOM_BUTTON);
      intact = !w.Ask() && !w.dialog.opens && n.m_text == "Continue?" &&
               n.m_strChoices[1] == "Yes" && n.focusedControl == CONTROL_YES_BUTTON &&
               manager.GetTopmostModalDialog() == n.GetID() && n.m_closing == closing;
      if (!closing)
        n.Click(CONTROL_YES_BUTTON);
    };
    const auto result = AddonQuestion();
    Check(intact && result == (closing ? Dialog::DIALOG_RESULT_CUSTOM : Dialog::DIALOG_RESULT_YES) &&
              n.m_closes == 1 && w.Clean(),
          closing ? "respect closing add-on window" : "respect active add-on window");
  }
  {
    TrialWindow w;
    auto& d = w.dialog;
    auto& n = w.normal;
    bool second = false, returned = false;
    n.run = [&] {
      second = n.m_strHeading == "Add-on" && n.m_text == "Continue?" &&
               n.m_strChoices[2] == "Later" && n.timeout == 17000 &&
               d.m_text == "Profile 1\nUSB" && d.m_strChoices[1] == "Confirm" &&
               d.timeout == 60000 && manager.GetTopmostModalDialog() == n.GetID() &&
               d.m_active && n.m_active && !n.m_bConfirmed;
      n.Click(CONTROL_CUSTOM_BUTTON);
    };
    d.run = [&] {
      d.Draw();
      w.Key();
      const auto answer = AddonQuestion();
      d.Render(); // A frame without processing must not arm the old selection.
      w.Edge(true);
      w.Edge(false);
      d.Step();
      returned = answer == Dialog::DIALOG_RESULT_CUSTOM && manager.GetTopmostModalDialog() == d.GetID() &&
                 d.focusedControl == CONTROL_NO_BUTTON && d.m_active && d.m_closes == 0;
      d.Draw();
      w.Key(KEY_OK);
      d.Step();
    };
    const auto choice = w.Ask();
    std::string head, body;
    Check(second && returned && choice && d.GetClosed(head, body) == 1 && head == "Question" &&
              body == "Profile 1\nUSB" && n.GetClosed(head, body) == 1 && head == "Add-on" &&
              body == "Continue?" && w.Clean(), "add-on over comparison, new press after return");
  }
  for (int step : {0, 1, 2, 3})
  {
    TrialWindow w;
    auto& d = w.dialog;
    auto& n = w.normal;
    bool answered = false;
    n.run = [&] {
      if (step == 1)
        w.Edge(false);
      if (step == 2)
      {
        w.Edge(true);
        w.Edge(false);
      }
      n.closingEffect = step == 3;
      n.Click(CONTROL_YES_BUTTON);
      if (step == 3)
      {
        d.Step();
        d.Render();
        w.Edge(true);
        w.Edge(false);
      }
    };
    d.run = [&] {
      d.Draw();
      if (step == 0)
        w.Key();
      if (step == 1)
        w.Edge(true);
      answered = AddonQuestion() == Dialog::DIALOG_RESULT_YES;
      d.Step();
      d.Draw();
      d.Step();
    };
    Check(!w.Ask() && answered && n.m_closes == 1 && w.Clean(),
          "do not reuse a gesture across an overlay " + std::to_string(step));
  }
  for (int step : {0, 1, 2, 3, 4})
  {
    TrialWindow w;
    auto& d = w.dialog;
    d.closingEffect = true;
    bool observed = false;
    d.run = [&] {
      d.Draw();
      w.Key();
      if (step > 0)
        d.Step();
      observed = d.m_active && d.m_closing == (step > 0);
      if (step < 2)
        manager.DeInitialize();
      else if (step == 2)
      {
        w.normal.run = [&] { w.normal.Click(CONTROL_NO_BUTTON); };
        observed &= AddonQuestion() == Dialog::DIALOG_RESULT_NO;
      }
      else if (step == 3)
        d.stopLoop = true;
      else
      {
        d.Click(CONTROL_NO_BUTTON); // An old mapped action cannot alter a closing answer.
        d.Open();
      }
    };
    const auto answer = w.Ask();
    Check(observed && !!answer == (step == 4) && d.opens == 1 && d.m_closes == 1 && w.Clean(),
          std::array{"skin reload with queued key", "skin reload during close",
                     "another question during close", "shutdown inside modal loop",
                     "animation completes without reopening"}[step]);
  }
  {
    TrialWindow w;
    w.dialog.run = [&] {
      w.dialog.Draw();
      w.Edge(true);
      w.dialog.Close(true);
    };
    const bool dismissed = !w.Ask();
    bool fresh = false;
    w.normal.run = [&] {
      w.Edge(false);
      fresh = w.normal.m_active && !w.normal.m_bConfirmed;
      w.normal.Click(CONTROL_YES_BUTTON);
    };
    Check(dismissed && AddonQuestion() == Dialog::DIALOG_RESULT_YES && fresh && w.Clean(),
          "key pending when closing cannot confirm the following dialog");
  }
}

void Physical()
{
  for (const unsigned int code : {KEY_ENTER, KEY_OK, KEY_KPENTER, KEY_SELECT})
  {
    TrialWindow w;
    bool ready = false;
    auto& d = w.dialog;
    d.run = [&] {
      ready = d.focusedControl == CONTROL_NO_BUTTON && d.timeout == 60000 &&
              d.m_strHeading == "Question" && d.m_text == "Profile 1\nUSB" &&
              d.m_strChoices[0] == "Again" && d.m_strChoices[1] == "Confirm" &&
              d.m_strChoices[2] == "End";
      d.Draw();
      w.Key(code);
      w.tv.Publish();
      d.Step();
    };
    const auto choice = w.Ask();
    Check(ready && choice && choice->selected == P::Chosen{false, "Day"} &&
              choice->context == w.tv.pictureNow.context && !w.Ask() && w.Clean(),
          "new local press and release " + std::to_string(code));
  }
  TrialWindow w;
  auto& normal = w.normal;
  normal.run = [&] { normal.Click(CONTROL_YES_BUTTON); };
  normal.Open();
  Check(normal.m_bConfirmed && !normal.m_active, "ordinary yes/no remains unchanged");
}

template<class Attempt>
void Reject(const char* name, Attempt attempt)
{
  TrialWindow w;
  auto& d = w.dialog;
  d.run = [&] {
    d.Draw();
    attempt(w, d);
    d.Step();
  };
  const auto choice = w.Ask();
  Check(d.opens == 1 && !choice && !d.m_bConfirmed && w.Clean(), name);
}

void Input()
{
  Reject("Kodi Select alone", [](auto&, auto& d) { d.Click(CONTROL_YES_BUTTON); });
  Reject("key up only", [](auto& w, auto&) { w.Edge(false); });
  Reject("key held down", [](auto& w, auto&) { w.Edge(true); });
  Reject("key started before focus", [](auto& w, auto&) {
    w.Edge(true, KEY_ENTER, nullptr, micros - 1);
    w.Edge(false);
  });
  Reject("repeat is not a new press", [](auto& w, auto&) { w.Edge(true); w.Key(); });
  Reject("different USB devices", [](auto& w, auto&) {
    w.Edge(true);
    w.Edge(false, KEY_ENTER, &w.second);
  });
  Reject("different keys", [](auto& w, auto&) { w.Edge(true); w.Edge(false, KEY_OK); });
  Reject("other key", [](auto& w, auto&) { w.Key(KEY_SPACE); });
  Reject("missing ancestry", [](auto& w, auto&) { w.device.node = nullptr; w.Key(); });
  Reject("virtual device", [](auto& w, auto&) { w.keyboard.parent = nullptr; w.Key(); });
  Reject("virtual USB bus", [](auto& w, auto&) { w.usb.parent = nullptr; w.Key(); });
  Reject("wrong host", [](auto& w, auto&) { w.host.type = "0x030000"; w.Key(); });
  Reject("unknown host class", [](auto& w, auto&) { w.host.type = nullptr; w.Key(); });
  Reject("device unplugged", [](auto& w, auto&) {
    w.Edge(true);
    w.Edge(false, 0, nullptr, 0, LIBINPUT_EVENT_DEVICE_REMOVED);
    w.Edge(false);
  });
  Reject("stale release", [](auto& w, auto&) { w.Key(); micros += 500000; });
  Reject("future input timestamp", [](auto& w, auto&) {
    w.Edge(true, KEY_ENTER, nullptr, micros + 3000);
    w.Edge(false);
  });
  Reject("obscured", [](auto& w, auto& d) {
    w.Key();
    w.normal.run = [&] { d.Step(); };
    w.normal.Open();
  });
  Reject("hidden", [](auto& w, auto& d) { w.Key(); d.visible = false; });
  Reject("disabled", [](auto& w, auto& d) { w.Key(); d.disabled = true; });
  Reject("opening", [](auto& w, auto& d) { w.Key(); d.animating = true; });
  Reject("focus moved", [](auto& w, auto& d) { w.Key(); d.focusedControl = CONTROL_NO_BUTTON; });
  Reject("lost then regained focus", [](auto& w, auto& d) {
    w.Edge(true);
    d.Click(CONTROL_YES_BUTTON, GUI_MSG_LOSTFOCUS);
    d.Draw();
    w.Edge(false);
  });
  Reject("window reused", [](auto& w, auto& d) { w.Key(); ++d.m_closes; });
  Reject("heading replaced", [](auto& w, auto& d) { w.Key(); d.SetHeading("Another dialog"); });
  Reject("answer changed", [](auto& w, auto& d) { w.Key(); d.SetChoice(1, "Other"); });
  Reject("automatic close", [](auto& w, auto& d) { w.Key(); d.m_bAutoClosed = true; });
  Reject("back", [](auto& w, auto& d) { w.Key(); d.OnBack(0); });
  Reject("end comparison", [](auto& w, auto& d) { w.Key(); d.Click(CONTROL_CUSTOM_BUTTON); });
  Reject("disconnect", [](auto& w, auto&) { w.Key(); w.tv.owner.Disconnect(w.tv.phone); });
  Reject("revoked", [](auto& w, auto&) { w.Key(); w.tv.owner.CancelOnTV(); });
  Reject("closing movie", [](auto& w, auto&) { w.Key(); w.tv.display.Release(); });
  Reject("stale publication", [](auto& w, auto&) { w.Key(); w.tv.Publish(false); });
  Reject("unsettled output", [](auto& w, auto&) { w.Key(); w.tv.owner.Interrupt(); });
  Reject("interruption between draws", [](auto& w, auto&) {
    w.Key();
    w.tv.Publish(false);
    w.tv.Publish();
  });
  Reject("interruption during close", [](auto& w, auto& d) {
    w.Key();
    d.Step();
    w.tv.owner.Interrupt();
    w.tv.Publish();
  });
  Reject("old picture", [](auto& w, auto&) { micros += 1500000; w.Key(); });
  Reject("expires while closing", [](auto& w, auto& d) {
    for (int i = 0; i < 59; ++i)
    {
      w.tv.tick += 1000;
      micros += 1000000;
      w.tv.Publish();
    }
    w.Key();
    d.Step();
    micros += 1000000;
  });
  Reject("at one minute", [](auto& w, auto&) {
    for (int i = 0; i < 60; ++i)
    {
      w.tv.tick += 1000;
      micros += 1000000;
      w.tv.Publish();
    }
    w.Key();
  });
}

void Playback()
{
  // Run the actual publication prologue and receipt for more than a single
  // sample. The player can also redraw the same paused picture.
  for (bool paused : {false, true})
  {
    TrialWindow w;
    bool visible = true;
    bool incomplete = false;
    w.dialog.run = [&] {
      w.dialog.Draw();
      for (int i = 0; i < 12; ++i)
      {
        micros += 500000;
        w.tv.Clock(w.tv.tick + 500);
        if (!paused)
        {
          w.tv.Submit();
          TestTV::Interrupt(&w.tv.window, &w.tv.owner, w.tv.home.Pause(), false);
        }
        w.tv.Publish();
        w.dialog.Step();
        const auto view = w.tv.View();
        visible &= w.dialog.m_active && view && view->action == w.offer && view->pending;
      }
      w.Edge(true);
      TestTV::Begin(&w.tv.window, &w.tv.owner);
      incomplete = !w.tv.View();
      w.tv.Publish();
      w.Edge(false);
      w.dialog.Step();
    };
    const auto choice = w.Ask();
    Check(choice && visible && incomplete && w.Clean(),
          paused ? "compare with a paused picture" : "compare during regular output updates");
  }
  Reject("forced refresh while focused", [](auto& w, auto&) {
    w.Edge(true);
    TestTV::Interrupt(&w.tv.window, &w.tv.owner, w.tv.home.Pause());
    w.tv.Publish();
    w.Edge(false);
  });
}

void Lifetime()
{
  {
    TrialWindow w;
    w.dialog.run = [&] {
      w.dialog.focusedControl = CONTROL_YES_BUTTON;
      w.dialog.Step();
      w.Key();
      w.dialog.Draw();
      w.dialog.Step();
    };
    Check(!w.Ask() && w.Clean(), "only after drawing focus");
  }
  {
    TrialWindow w;
    w.dialog.run = [&] { w.dialog.Click(CONTROL_NO_BUTTON); };
    const auto result = w.Ask();
    w.tv.Show();
    const auto state = w.tv.View();
    Check(!result && state && !state->preview && !state->pending && state->action != w.offer &&
              !w.Ask() && w.tv.owner.Open() && writes == w.before, "decline restores and retires");
  }
  {
    TrialWindow w;
    uint64_t undo{};
    w.dialog.run = [&] {
      w.dialog.Draw();
      w.Key();
      undo = w.tv.Change(Action::RESTORE, w.offer);
      w.dialog.Step();
    };
    const auto decision = w.Ask();
    w.tv.Show();
    const auto state = w.tv.View();
    Check(!decision && undo && state && !state->pending && state->action == undo &&
              w.tv.owner.Open() && writes == w.before, "undo withdraws while open");
  }
  {
    TrialWindow w;
    const auto first = w.offer;
    w.dialog.run = [&] {
      w.dialog.Draw();
      w.Key();
      const auto restored = w.tv.Change(Action::RESTORE, first);
      w.tv.Show();
      const auto nextPreview = w.tv.Change(Action::PREVIEW, restored);
      w.tv.Show();
      w.offer = w.tv.Change(Action::PROPOSE, nextPreview);
      w.dialog.Step();
    };
    const auto result = w.Ask();
    const auto state = w.tv.View();
    Check(!result && state && state->pending && state->action == w.offer && w.offer != first &&
              w.tv.owner.Open() && writes == w.before, "old question cannot consume or close its replacement");
  }
  {
    TrialWindow w;
    w.dialog.run = [&] {
      w.dialog.Draw();
      w.Key();
      Choose(none);
      w.dialog.Step();
    };
    Check(!w.Ask() && Choice() == none && !w.tv.owner.Open() && !V::Active(),
          "explicit TV choice wins during modal loop");
  }
  {
    TrialWindow w;
    CServiceBroker::resources.labels[4] = CServiceBroker::resources.labels[3];
    Check(!w.Ask() && w.Clean() && !w.dialog.opens, "ambiguous local labels");
  }
  {
    TrialWindow w;
    CServiceBroker::resources.labels[1] = "Use this?";
    Check(!w.Ask() && w.Clean() && !w.dialog.opens, "missing local profile number");
  }
  {
    TrialWindow w;
    CServiceBroker::resources.labels[1] = "Use {0:d} or {0:d}?";
    Check(!w.Ask() && w.Clean() && !w.dialog.opens, "ambiguous local profile number");
  }
  {
    TrialWindow w;
    CServiceBroker::gui.tv = false;
    Check(!w.Ask() && !w.dialog.opens && w.tv.owner.Open(), "worker cannot open dialog");
  }
  {
    TrialWindow w;
    w.dialog.run = [&] {
      w.dialog.Draw();
      w.Edge(true);
      w.Edge(false);
      w.dialog.Step();
      w.tv.owner.CancelOnTV();
    };
    Check(!w.Ask() && w.Clean(), "revoked while closing");
  }
  {
    TrialWindow w;
    const auto first = w.offer;
    w.dialog.run = [&] {
      w.dialog.Draw();
      w.Key();
      w.dialog.Step();
      const auto restored = w.tv.Change(Action::RESTORE, first);
      w.tv.Show();
      const auto again = w.tv.Change(Action::PREVIEW, restored);
      w.tv.Show();
      w.offer = w.tv.Change(Action::PROPOSE, again);
    };
    const auto result = w.Ask();
    const auto state = w.tv.View();
    Check(!result && state && state->pending && state->action == w.offer && w.offer != first &&
              w.tv.owner.Open() && writes == w.before, "replacement while closing");
  }
  {
    auto w = std::make_unique<TrialWindow>();
    auto& dialog = w->dialog;
    auto owner = std::make_unique<Owner>();
    w->tv.owner.CancelOnTV();
    w->tv.display.m_profileOwner = owner.get();
    auto& tv = w->tv;
    const auto request = owner->Request(tv.phone, owner->InviteOnTV(tv.video, 4, tv.tick), tv.tick);
    const auto grant = owner->AllowOnTV(request, tv.tick);
    const bool start = owner->CompareOnTV(tv.window, grant, 1, tv.tick);
    tv.display.Reload();
    tv.Submit();
    tv.Publish();
    const auto view = owner->Read(tv.phone, tv.tick);
    const auto next = owner->Change(tv.phone, Action::PREVIEW, view ? view->action : 0, tv.tick);
    tv.Show();
    const auto offer = owner->Change(tv.phone, Action::PROPOSE, next, tv.tick);
    dialog.run = [&] {
      dialog.Draw();
      w->Key();
      tv.display.m_profileOwner = nullptr;
      owner.reset();
      dialog.Step();
    };
    const auto decision = CGUIDialogYesNo::ShowPictureProfile(*owner, offer);
    Check(start && offer && !decision && !owner && w->Clean(), "owner destroyed inside modal loop");
  }
}
} // namespace

int main()
{
  Physical();
  Modals();
  Input();
  Playback();
  Lifetime();
  std::printf("PROFILE CONSENT %s (%d failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
