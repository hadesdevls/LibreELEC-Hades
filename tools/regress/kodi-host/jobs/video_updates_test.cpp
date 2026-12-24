/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  What the window of the videos does with the changes that arrive while the loader
 *  of the thumbnails uses an item of its list: the code of the tree
 *  (video_updates_gen.py), with a loader, a list and a message queue of the test. No
 *  item in use may be read, every change is applied once and in order, the controls
 *  do not wait, and nothing of an earlier list or profile reaches the new one.
 */

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

constexpr int GUI_MSG_NOTIFY_ALL = 1;
constexpr int GUI_MSG_VIDEO_ITEMS_READY = 2;
constexpr int GUI_MSG_WINDOW_RESET = 3;
constexpr int GUI_MSG_UPDATE_ITEM = 4;
constexpr int GUI_MSG_REFRESH_THUMBS = 5;
constexpr int GUI_MSG_FLAG_FORCE_UPDATE = 1;
constexpr int LOGERROR = 0;
constexpr int WINDOW = 9;
constexpr int CONTROL = 3;

static int checks = 0;
static int failed = 0;
static int early = 0; // items read while the loader used them
static int copies = 0;

static void Check(bool good, const char* what)
{
  ++checks;
  if (good)
    return;
  ++failed;
  std::printf("FAIL: %s\n", what);
}

struct CFileItem
{
  explicit CFileItem(int k, int v = 0) : key(k), value(v) {}
  CFileItem(const CFileItem& other) : key(other.key), value(other.value)
  {
    ++copies;
    early += other.loading;
  }
  bool IsSamePath(const CFileItem* other) const
  {
    early += loading || other->loading;
    return key == other->key;
  }
  void FreeMemory(bool) { ++refreshed; }

  int key;
  int value;
  int refreshed{0};
  bool loading{false};
};
using Item = std::shared_ptr<CFileItem>;

class CGUIMessage
{
public:
  CGUIMessage(int message, int sender, int, int64_t param1, int param2 = 0, Item item = {})
    : m_message(message), m_sender(sender), m_param1(param1), m_param2(param2), m_item(item)
  {
  }
  int GetMessage() const { return m_message; }
  int GetSenderId() const { return m_sender; }
  int GetParam1() const { return static_cast<int>(m_param1); }
  int64_t GetParam1AsI64() const { return m_param1; }
  int GetParam2() const { return m_param2; }
  Item GetItem() const { return m_item; }
  void SetItem(Item item) { m_item = item; }

private:
  int m_message;
  int m_sender;
  int64_t m_param1;
  int m_param2;
  Item m_item;
};

struct List
{
  int Size() const { return static_cast<int>(items.size()); }
  Item Get(int i) const { return items.at(i); }
  std::vector<Item> items;
};

struct CLog
{
  static void Log(int, const char* text) { Check(false, text); }
};

struct Application
{
  bool IsStopping() const { return false; }
} g_application;

struct Services
{
  std::recursive_mutex& GetGfxContext() { return mutex; }
  Services& GetWindowManager() { return *this; }
  void SendThreadMessage(CGUIMessage& message, int window)
  {
    Check(window == WINDOW, "a notice for another window");
    queue.push_back(message);
  }
  std::recursive_mutex mutex;
  std::list<CGUIMessage> queue;
} services;

struct CServiceBroker
{
  static Services* GetWinSystem() { return &services; }
  static Services* GetGUI() { return &services; }
};

// The loader holds one item at a time. A hold is told when that item is free.
struct CBackgroundInfoLoader
{
  bool IsLoading() const { return running; }
  void Start(const Item& item)
  {
    current = item;
    current->loading = running = true;
  }
  void Finish()
  {
    if (current)
      current->loading = false;
    current.reset();
    if (notify)
      std::exchange(notify, {})();
  }
  void StopThread()
  {
    Finish();
    running = false;
  }

  class CListHold
  {
  public:
    CListHold(CBackgroundInfoLoader& loader, std::function<void()> ready) : m_loader(loader)
    {
      ++m_loader.holds;
      if (m_loader.current)
        m_loader.notify = std::move(ready);
      if (m_loader.finishesNow)
        m_loader.Finish();
    }
    ~CListHold()
    {
      if (--m_loader.holds == 0)
        m_loader.notify = {};
    }
    bool Ready() const { return !m_loader.current; }
    bool IsReading(const CFileItem* item) const { return m_loader.current.get() == item; }

  private:
    CBackgroundInfoLoader& m_loader;
  };

  Item current;
  std::function<void()> notify;
  int holds{0};
  bool running{false};
  bool finishesNow{false}; // as soon as the list is held
};

struct CGUIWindow
{
  // A control answers what comes from the window or from none. Its own can send more.
  bool OnMessage(CGUIMessage& message)
  {
    ++forwarded;
    if (message.GetSenderId() == 0 || message.GetSenderId() == WINDOW)
    {
      ++controls;
      if (control)
        std::exchange(control, {})();
    }
    return false;
  }
  int forwarded{0};
  int controls{0};
  std::function<void()> control;
};

struct CGUIMediaWindow : CGUIWindow
{
  bool IsActive() const { return active; }
  int GetID() const { return WINDOW; }
  void RefreshThumbs(const CFileItem* item);
  bool OnMessage(CGUIMessage& message)
  {
    if (message.GetParam1() == GUI_MSG_WINDOW_RESET)
    {
      ++m_profileGeneration;
      return true;
    }
    if (message.GetParam1() == GUI_MSG_REFRESH_THUMBS)
    {
      RefreshThumbs(message.GetItem().get());
      return CGUIWindow::OnMessage(message);
    }
    applied.push_back(message.GetItem()->value);
    if (sorting)
      std::exchange(sorting, {})();
    return true;
  }

  List list;
  List* m_vecItems = &list;
  bool active{true};
  unsigned int m_profileGeneration{1};
  std::vector<int> applied; // the values of the changes, in order
  std::function<void()> sorting; // sends a message from inside a change
};

#include "refresh.inc"

class CGUIWindowVideoBase : public CGUIMediaWindow
{
public:
  bool OnMessage(CGUIMessage& message)
  {
    switch (message.GetMessage())
    {
#include "ready.inc"
#include "notify.inc"
      default:
        Check(false, "a message that the test does not know");
    }
    return CGUIMediaWindow::OnMessage(message);
  }
  void StopVideoLoader();
  void DiscardVideoUpdates();
  CBackgroundInfoLoader m_thumbLoader;

#include "members.inc"
};

#include "updates.inc"

using Window = CGUIWindowVideoBase;

static Item MakeItem(int key, int value = 0)
{
  return std::make_shared<CFileItem>(key, value);
}

static CGUIMessage Refresh(Item item = {}, int sender = 0)
{
  return {GUI_MSG_NOTIFY_ALL, sender, 1, GUI_MSG_REFRESH_THUMBS, 0, item};
}

static CGUIMessage Change(int value)
{
  return {GUI_MSG_NOTIFY_ALL, 0, 1, GUI_MSG_UPDATE_ITEM, 0, MakeItem(1, value)};
}

static void Deliver(Window& window)
{
  if (services.queue.empty())
  {
    Check(false, "no notice that the item is free");
    return;
  }
  CGUIMessage message = services.queue.front();
  services.queue.pop_front();
  Check(window.OnMessage(message), "a notice left unanswered");
}

// The item becomes free as the first change arrives, and its notice comes back from
// inside that change.
static void NoticeInsideAChange()
{
  Window window;
  window.m_thumbLoader.finishesNow = true;
  window.m_thumbLoader.Start(MakeItem(1));
  window.sorting = [&]
  {
    Deliver(window);
    Check(window.m_thumbLoader.holds == 1, "the list let go while a change sorts it");
    CGUIMessage second = Change(2);
    window.OnMessage(second);
    Check(window.applied == std::vector<int>{1}, "a second change applied inside the first");
  };
  CGUIMessage first = Change(1);
  window.OnMessage(first);
  Check(window.applied == std::vector<int>({1, 2}), "the changes in order");
  Check(window.m_thumbLoader.holds == 0, "the list still held after the changes");
}

static void RefreshWhileLoading(bool active)
{
  Window window;
  window.active = active;
  const Item loading = MakeItem(1), other = MakeItem(2), twin = MakeItem(2);
  window.list.items = {loading, other, twin};
  window.m_thumbLoader.Start(loading);

  CGUIMessage refresh = Refresh(MakeItem(2));
  Check(!window.OnMessage(refresh) && window.controls == 1 && window.forwarded == 1,
        "the controls refreshed at once");
  Check(early == 0 && other->refreshed == 0, "the list read before the item is free");
  refresh.GetItem()->key = 1; // the sender uses its item again

  CGUIMessage alias = Refresh(loading, CONTROL);
  const int before = copies;
  Check(!window.OnMessage(alias) && window.controls == 1 && window.forwarded == 2,
        "a message of another control kept from the controls");
  Check(copies == before, "the item in use copied");

  CGUIMessage all = Refresh();
  window.OnMessage(all);
  Check(loading->refreshed == 1 && other->refreshed == 1 && twin->refreshed == 1,
        "a refresh of everything at once");

  window.m_thumbLoader.Finish();
  Check(services.queue.size() == 1, "one notice for all the changes");
  Deliver(window);
  Check(window.forwarded == 3 && window.controls == 2, "the controls refreshed once");
  Check(loading->refreshed == 2 && other->refreshed == 2 && twin->refreshed == 2 && early == 0,
        "each refresh on the items it names");
}

static void AnotherListTakesItsPlace(bool profile)
{
  Window window;
  const Item old = MakeItem(1), fresh = MakeItem(1);
  window.list.items = {old};
  window.m_thumbLoader.Start(old);
  CGUIMessage refresh = Refresh(MakeItem(1));
  window.OnMessage(refresh);
  window.m_thumbLoader.Finish();
  if (profile)
  {
    CGUIMessage reset(GUI_MSG_NOTIFY_ALL, 0, 1, GUI_MSG_WINDOW_RESET);
    window.OnMessage(reset);
  }
  else
    window.StopVideoLoader();
  Check(old->refreshed == (profile ? 0 : 1), "the changes of a folder done, those of a profile left");

  window.list.items = {fresh};
  window.m_thumbLoader.Start(fresh);
  window.OnMessage(refresh);
  window.m_thumbLoader.Finish();
  Check(services.queue.size() == 2, "a notice for each list");
  Deliver(window);
  Check(fresh->refreshed == 0 && window.m_thumbLoader.holds == 1, "a late notice used for the new list");
  if (!services.queue.empty())
    Deliver(window);
  Check(fresh->refreshed == 1 && window.m_thumbLoader.holds == 0 && early == 0, "the change of the new list");
}

static void RefreshesAndChangesMixed()
{
  Window window;
  const Item first = MakeItem(1), second = MakeItem(2);
  window.list.items = {first, second};
  CGUIMessage refreshFirst = Refresh(MakeItem(1)), refreshSecond = Refresh(MakeItem(2));
  const int before = copies;
  window.OnMessage(refreshSecond);
  Check(copies == before && second->refreshed == 1 && window.controls == 1 && !window.m_videoUpdates,
        "nothing kept while the loader rests");

  window.m_thumbLoader.Start(first);
  window.control = [&]
  {
    CGUIMessage change = Change(12);
    window.OnMessage(change);
  };
  window.OnMessage(refreshFirst);
  window.OnMessage(refreshSecond);
  window.sorting = [&]
  { Check(first->refreshed == 1 && second->refreshed == 1, "a change applied out of its turn"); };
  window.m_thumbLoader.Finish();
  Deliver(window);
  Check(first->refreshed == 1 && second->refreshed == 2 && window.applied == std::vector<int>{12},
        "each change once");
  Check(early == 0 && window.controls == 3, "the controls after a mixed batch");
}

int main()
{
  const auto run = [](const auto& scene)
  {
    services.queue.clear();
    early = 0;
    scene();
    Check(services.queue.empty(), "a notice left over");
  };
  run(NoticeInsideAChange);
  run([] { RefreshWhileLoading(true); });
  run([] { RefreshWhileLoading(false); });
  run([] { AnotherListTakesItsPlace(true); });
  run([] { AnotherListTakesItsPlace(false); });
  run(RefreshesAndChangesMixed);
  std::printf("VIDEO UPDATES: %d of %d checks passed\n", checks - failed, checks);
  if (!failed)
    std::printf("VIDEO UPDATES PASSED\n");
  return failed ? 1 : 0;
}
