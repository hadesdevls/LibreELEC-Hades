#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise the production control messages, wrapper removal, skin unload and the add-ons that hold
controls of a window that Kodi has."""

from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(sys.argv[1]) / "xbmc"
gui = (root / "guilib/GUIWindow.cpp").read_text()
bridge = (root / "interfaces/legacy/Window.cpp").read_text()
header = (root / "guilib/GUIWindow.h").read_text()


def method(name):
    start = bridge.index("void Window::" + name + "(")
    return bridge[start:bridge.index("\n    }", start) + 6]


code = r"""
#include <cassert>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>

#define XBMC_TRACE ((void)0)
enum { GUI_MSG_ADD_CONTROL, GUI_MSG_REMOVE_CONTROL };
struct Guard
{
  unsigned int depth{};
  Guard& GetGfxContext() { return *this; }
  void lock() { ++depth; }
  void unlock() { assert(depth); --depth; }
} gfx;
struct CGUIMessage
{
  int mode;
  void* ptr{};
  CGUIMessage(int m, int, int) : mode(m) {}
  void SetPointer(void* value) { ptr = value; }
  void* GetPointer() const { return ptr; }
  int GetMessage() const { return mode; }
};
int allocated, freed, destroyed;
struct CGUIControl
{
  void AllocResources() { assert(gfx.depth); ++allocated; }
  void FreeResources(bool now) { assert(gfx.depth && now); ++freed; }
  ~CGUIControl() { assert(gfx.depth); ++destroyed; }
};
struct Messenger
{
  std::function<void(CGUIMessage&, int, bool)> deliver;
  void SendGUIMessage(CGUIMessage& msg, int dest, bool wait)
  {
    assert(!gfx.depth);
    deliver(msg, dest, wait);
  }
} bus;
struct CServiceBroker
{
  static Guard* GetWinSystem() { return &gfx; }
  static Messenger* GetAppMessenger() { return &bus; }
};
struct View
{
  CGUIControl* current{};
  CGUIControl* GetControl(int id) const
  {
    assert(gfx.depth);
    return id == 3001 ? current : nullptr;
  }
  void AddControl(CGUIControl* c) { assert(gfx.depth && !current); current = c; }
  bool RemoveControl(CGUIControl* c)
  {
    assert(gfx.depth);
    if (current != c) return false;
    current = nullptr;
    return true;
  }
  bool dispatch(CGUIMessage& message)
  {
    switch (message.GetMessage())
    {
"""
code += gui[gui.index("  case GUI_MSG_ADD_CONTROL:"):gui.index(
    "  case GUI_MSG_NOTIFY_ALL:", gui.index("  case GUI_MSG_ADD_CONTROL:"))]
code += r"""
    }
    return false;
  }
  void attach(CGUIControl* c)
  {
    CGUIMessage m(GUI_MSG_ADD_CONTROL, 0, 0);
    m.SetPointer(c);
    assert(dispatch(m));
    assert(!gfx.depth && current == c);
  }
};
struct Control
{
  CGUIControl* pGUIControl{};
  int iControlId{};
  int iParentId{};
};
struct AddonClass { template<class T> using Ref = std::shared_ptr<T>; };
using WindowException = std::runtime_error;
View* ref(View* view) { return view; }
struct Window
{
  View* window;
  int iWindowId;
  std::vector<std::shared_ptr<Control>> vecControls, m_unloadedControls;
  void OnWindowUnload();
  void doRemoveControl(Control*, bool);
};
"""
code += method("OnWindowUnload") + "\n"
code += method("doRemoveControl") + "\n"
code += r"""
int main()
{
  for (bool wait : {false, true})
  {
    View a, b;
    Window first{&a, 5000, {}, {}}, second{&b, 5100, {}, {}};
    auto x = std::make_shared<Control>(new CGUIControl, 3001, 5000);
    auto y = std::make_shared<Control>(new CGUIControl, 3001, 5100);
    first.vecControls.push_back(x);
    second.vecControls.push_back(y);
    CGUIMessage blank(GUI_MSG_ADD_CONTROL, 0, 0);
    assert(a.dispatch(blank) && !a.current);
    a.attach(x->pGUIControl);
    b.attach(y->pGUIControl);
    int delivered = 0;
    bus.deliver = [&](CGUIMessage& msg, int id, bool sync) {
      assert(wait == sync && !gfx.depth);
      ++delivered;
      assert((id == 5000 ? a : b).dispatch(msg));
    };
    auto rejected = [&](Control* c) {
      try { first.doRemoveControl(c, wait); assert(false); }
      catch (const WindowException&) { assert(!gfx.depth); }
    };
    rejected(y.get());
    Control stale{b.current, 3001, 5000};
    rejected(&stale);
    assert(!delivered && a.current && b.current);
    CGUIMessage foreign(GUI_MSG_REMOVE_CONTROL, 0, 0);
    foreign.SetPointer(b.current);
    const int count = destroyed;
    assert(a.dispatch(foreign) && destroyed == count && a.current && b.current);
    second.doRemoveControl(y.get(), wait);
    assert(!b.current && !y->iControlId && !y->iParentId && !y->pGUIControl);
    assert(second.vecControls.empty() && delivered == 1 && destroyed == count + 1);
    bus.deliver = [&](CGUIMessage& msg, int id, bool sync) {
      assert(wait == sync && id == 5000 && !gfx.depth);
      std::unique_lock lock(gfx);
      first.OnWindowUnload();
      assert(first.vecControls.empty() && first.m_unloadedControls.front() == x);
      assert(!x->pGUIControl && !x->iControlId && !x->iParentId);
      assert(a.dispatch(msg));
      *x = {new CGUIControl, 3001, 5100};
      second.vecControls.push_back(x);
      lock.unlock();
      b.attach(x->pGUIControl);
    };
    first.doRemoveControl(x.get(), wait);
    assert(!a.current && b.current && b.current == x->pGUIControl && x->iParentId == 5100);
    bus.deliver = [&](CGUIMessage& msg, int id, bool sync) {
      assert(wait == sync && id == 5100 && b.dispatch(msg));
    };
    second.doRemoveControl(x.get(), wait);
    assert(!b.current && second.vecControls.empty() && !gfx.depth);
  }
  assert(allocated == 6 && freed == 6 && destroyed == 6);
  std::puts("Window controls: 2 delivery modes, 6 lifetimes, 2 reloads");
}
"""


def body(text, start):
    """A function of the source, from its first line to the brace in the column of that line."""
    begin = text.index(start)
    column = begin - text.rindex("\n", 0, begin) - 1
    end = text.index("\n" + " " * column + "}", begin)
    return text[begin:text.index("\n", end + 1)] + "\n"


# An add-on that holds controls of a window that Kodi has: the window's side and the add-on's are the
# production ones, and AddressSanitizer looks for what is used after it is deleted
guests = r"""
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#define XBMC_TRACE ((void)0)
struct Guard
{
  unsigned int depth{};
  Guard& GetGfxContext() { return *this; }
  void lock() { ++depth; }
  void unlock() { assert(depth); --depth; }
} gfx;
struct CServiceBroker { static Guard* GetWinSystem() { return &gfx; } };
struct CGUIControl { int label{}; };
struct CGUIControlGroup
{
  std::vector<std::unique_ptr<CGUIControl>> children;
  void ClearAll() { children.clear(); }
};
struct OpenOverVideo {};
class CGUIWindow;
OpenOverVideo* OpenOverVideoOf(CGUIWindow*) { return nullptr; }
class CGUIWindow : public CGUIControlGroup
{
public:
  virtual ~CGUIWindow();
  virtual void OnWindowUnload() {}
  void ClearAll();
"""
guests += header[header.index("  class IGuest\n"):header.index("protected:", header.index("  class IGuest\n"))]
guests += r"""
  uint32_t m_controlsGeneration{0};
  std::vector<IGuest*> m_guests;
  bool m_windowLoaded{}, m_dynamicResourceAlloc{};
  std::shared_ptr<int> m_visibleCondition;
  std::optional<int> m_wide;
};
"""
for name in ("CGUIWindow::~CGUIWindow()", "void CGUIWindow::AddGuest(", "void CGUIWindow::RemoveGuest(",
             "void CGUIWindow::ClearAll()"):
    guests += body(gui, name)
guests += r"""
struct Control
{
  CGUIControl* pGUIControl{};
  int iControlId{};
  int iParentId{};
  bool setLabel(int label)
  {
    std::unique_lock lock(gfx);
    if (!pGUIControl) return false;
    pGUIControl->label = label;
    return true;
  }
};
struct AddonClass { template<class T> using Ref = std::shared_ptr<T>; };
using WindowException = std::runtime_error;
struct InterceptorBase { virtual ~InterceptorBase() = default; virtual CGUIWindow* get() = 0; };
struct Window
{
  InterceptorBase* window{};
  bool existingWindow{true};
  std::vector<std::shared_ptr<Control>> vecControls, m_unloadedControls;
  explicit Window(CGUIWindow* other);
  ~Window();
  void OnWindowUnload();
  std::shared_ptr<Control> getControl(size_t at);
};
"""
guests += body(bridge, "class ProxyExistingWindowInterceptor") + body(bridge, "CGUIWindow* ProxyExistingWindowInterceptor::get()")
guests += method("OnWindowUnload")
leave = bridge[bridge.index("          if (existingWindow && window)\n"):]
guests += r"""
Window::Window(CGUIWindow* other)
{
  std::unique_lock lock(gfx);
  window = new ProxyExistingWindowInterceptor(other, this);
}
Window::~Window()
{
  {
    std::unique_lock lock(gfx);
""" + "\n".join(leave.split("\n")[:2]) + r"""
  }
  delete window;
}
std::shared_ptr<Control> Window::getControl(size_t at)
{
  std::unique_lock lock(gfx);
  CGUIControl* c = window->get()->children.at(at).get();
  return vecControls.emplace_back(std::make_shared<Control>(Control{c, 100 + static_cast<int>(at), 10000}));
}
void Fill(CGUIWindow& window)
{
  for (int i = 0; i < 3; ++i) window.children.push_back(std::make_unique<CGUIControl>());
}
int main()
{
  auto home = std::make_unique<CGUIWindow>();
  Fill(*home);
  auto script = std::make_unique<Window>(home.get());
  auto other = std::make_unique<Window>(home.get());
  auto kept = script->getControl(1), theirs = other->getControl(2);
  assert(kept->setLabel(5) && home->children[1]->label == 5 && theirs->setLabel(6));
  // the skin is loaded again
  home->ClearAll();
  Fill(*home);
  assert(!kept->setLabel(7) && !kept->iControlId && !kept->iParentId && !theirs->setLabel(7));
  assert(script->vecControls.empty() && !gfx.depth);
  // ... and the add-on goes on with the window
  auto again = script->getControl(1);
  assert(again->setLabel(8) && home->children[1]->label == 8);
  // one that ended is not told of anything
  other.reset();
  assert(home->m_guests.size() == 1);
  home->ClearAll();
  assert(!again->setLabel(9));
  Fill(*home);
  again = script->getControl(0);
  // the window of another add-on, that ends first
  home.reset();
  assert(!again->setLabel(9) && !gfx.depth);
  bool said = false;
  try { script->getControl(0); }
  catch (const WindowException&) { said = true; }
  assert(said && !gfx.depth);
  script.reset();
  std::puts("Window guests: a skin loaded again, an add-on that ends and a window that goes");
}
"""

with tempfile.TemporaryDirectory() as directory:
    for name, text, flags in (("window_controls", code, ["-O2"]),
                              ("window_guests", guests, ["-O1", "-g", "-fsanitize=address,undefined",
                                                         "-fno-sanitize-recover=all"])):
        exe = Path(directory) / name
        subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", *flags, "-x", "c++",
                        "-", "-o", exe], input=text, text=True, check=True)
        subprocess.run([exe], check=True, timeout=10)
