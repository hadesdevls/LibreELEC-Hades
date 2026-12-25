// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The dialog of a script that a new skin closes and deletes before the message that its script sent about it is read:
// the code of GUIWindowManager.cpp and WindowDialogMixin.cpp (scriptdialog_gen.py), under AddressSanitizer.

#include <iostream>
#include <memory>
#include <string>
#include <unordered_map>

#define XBMC_TRACE
enum
{
  TMSG_GUI_PYTHON_DIALOG = 1,
  HACK_CUSTOM_ACTION_OPENING,
  HACK_CUSTOM_ACTION_CLOSING
};

struct CAction
{
  explicit CAction(int action) : id(action) {}
  int id;
};

class CGUIWindow
{
public:
  virtual ~CGUIWindow() = default;
  virtual bool OnAction(const CAction& action)
  {
    last = action.id;
    ++actions;
    return true;
  }
  int last{0};
  int actions{0};
};

struct ThreadMessage
{
  int dwMessage;
  int param1;
  int param2;
  void* lpVoid;
};

struct Manager
{
  void Handle(ThreadMessage* pMsg);
  std::unordered_map<int, std::shared_ptr<CGUIWindow>> m_mapWindows;
};

// The messages wait here until they are read
struct Messenger
{
  void SendMsg(int message, int param1, int param2, void* window) { sent = {message, param1, param2, window}; }
  ThreadMessage sent{};
};
Messenger messenger;
struct CServiceBroker
{
  static Messenger* GetAppMessenger() { return &messenger; }
};

struct Interceptor
{
  CGUIWindow* window;
  CGUIWindow* get() const { return window; }
};
// (3.0.1: a script that only fills a row of Home shows nothing)
struct LanguageHook
{
  bool quiet{false};
};
bool IsQuietRun(LanguageHook* hook)
{
  return hook->quiet;
}
struct Window
{
  LanguageHook* GetLanguageHook() { return &hook; }
  LanguageHook hook;
  void EnableCallbacks() {}
  void PulseActionEvent() {}
  Interceptor* window{nullptr};
  int iWindowId{-1};
  int iOldWindowId{0};
  bool bModal{false};
};
struct WindowDialogMixin
{
  void show();
  void close();
  Window* w;
};

#include "scriptdialog.inc"

namespace
{
int failures = 0;
int checks = 0;

void Check(bool good, const std::string& what)
{
  ++checks;
  failures += !good;
  std::cout << (good ? "ok: " : "FAIL: ") << what << '\n';
}
} // namespace

int main()
{
  Manager manager;
  auto dialog = std::make_shared<CGUIWindow>();
  manager.m_mapWindows[13000] = dialog;
  Interceptor interceptor{dialog.get()};
  Window window;
  window.window = &interceptor;
  window.iWindowId = 13000;
  WindowDialogMixin script{&window};

  window.hook.quiet = true;
  script.show();
  Check(!messenger.sent.dwMessage, "a script that fills a row in the background opens nothing");
  window.hook.quiet = false;
  script.show();
  manager.Handle(&messenger.sent);
  Check(dialog->actions == 1 && dialog->last == HACK_CUSTOM_ACTION_OPENING, "a dialog of a script opens");
  script.close();
  manager.Handle(&messenger.sent);
  Check(dialog->actions == 2 && dialog->last == HACK_CUSTOM_ACTION_CLOSING, "and closes");

  // another window took its number
  script.close();
  auto other = std::make_shared<CGUIWindow>();
  manager.m_mapWindows[13000] = other;
  manager.Handle(&messenger.sent);
  Check(other->actions == 0 && dialog->actions == 2, "a window with the number of one that is gone is left alone");

  // a new skin has deleted it before the message is read
  manager.m_mapWindows.clear();
  dialog.reset();
  manager.Handle(&messenger.sent);
  Check(true, "a dialog that a new skin has deleted is not called");
  if (failures)
    std::cout << "NOT ALL PASSED: " << failures << " of " << checks << " failed\n";
  else
    std::cout << "ALL PASSED: " << checks << " of " << checks << '\n';
  return failures ? 1 : 0;
}
