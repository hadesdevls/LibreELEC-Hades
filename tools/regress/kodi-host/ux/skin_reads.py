# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""skin_reads.py <Kodi source>: an add-on that asks for a label while the skin is loaded again.

xbmc.getInfoLabel() of the source against a skin that a main thread throws away and loads a hundred times, with a thread that
asks for one of its variables without a rest: it never reads it meanwhile. Any other label does not wait for that thread.
Each of the changes listed below must be seen."""

from pathlib import Path
import subprocess
import sys
import tempfile

BEFORE = r'''
#include <atomic>
#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
using String = std::string;
#define XBMC_TRACE
struct DelayedCallGuard {};
namespace INFO { constexpr int DEFAULT_CONTEXT = 0; }
constexpr int WINDOW_INVALID = 9999, WINDOW_DIALOG_X = 0;
std::mutex guard; // the main thread has it but between two frames
std::thread::id mainThread;
std::atomic_bool loading{false};
std::atomic_int meanwhile{0}, reads{0}, taken{0};
std::map<std::string, std::string> variables;
struct Messenger { bool IsProcessThread() const { return std::this_thread::get_id() == mainThread; } };
struct CFrameMoveGuardLock
{
  explicit CFrameMoveGuardLock(bool take) : held(take) { if (held) guard.lock(), ++taken; }
  CFrameMoveGuardLock() : CFrameMoveGuardLock(std::this_thread::get_id() != mainThread) {}
  ~CFrameMoveGuardLock() { if (held) guard.unlock(); }
  bool held;
};
struct CGUIInfoManager
{
  std::string Value(const std::string& text)
  {
    if (!text.starts_with("$VAR[") && !text.starts_with("$MAP["))
      return "12:00";
    ++reads;
    if (loading)
    {
      ++meanwhile;
      return {};
    }
    const auto it = variables.find(text);
    const std::string value = it == variables.end() ? "" : it->second;
    if (loading)
      ++meanwhile;
    return value;
  }
  int TranslateString(const std::string&) { return 0; }
  std::string GetLabel(int, int) { return {}; }
  std::string GetImage(int, int) { return {}; }
};
namespace GUILIB::GUIINFO { struct CGUIInfoLabel
{ static std::string GetLabel(const std::string& text, int) { static CGUIInfoManager m; return m.Value(text); } }; }
struct Windows { int GetTopmostModalDialog() { return WINDOW_INVALID; } int GetActiveWindow() { return 0; } };
struct Gui { CGUIInfoManager& GetInfoManager() { static CGUIInfoManager m; return m; } Windows& GetWindowManager() { static Windows w; return w; } };
struct CServiceBroker { static Messenger* GetAppMessenger() { static Messenger m; return &m; } static Gui* GetGUI() { static Gui g; return &g; } };
'''
AFTER = r'''
int main()
{
  mainThread = std::this_thread::get_id();
  const auto load = []
  {
    loading = true;
    variables.clear();
    std::this_thread::sleep_for(std::chrono::microseconds(300));
    for (int i = 0; i < 200; ++i)
      variables["$VAR[Of" + std::to_string(i) + "]"] = "a value of the skin that is long enough to be somewhere else";
    loading = false;
  };
  guard.lock();
  load();
  std::atomic_bool stop{false};
  std::atomic_int other{0}, wrong{0};
  std::thread addon([&] { while (!stop) wrong += getInfoLabel("$VAR[Of7]").size() < 20 || getInfoLabel("$MAP[Of7,1]").size() > 20; });
  for (int i = 0; i < 100; ++i)
  {
    load();
    guard.unlock();
    std::this_thread::sleep_for(std::chrono::microseconds(300));
    guard.lock();
  }
  const int asked = reads;
  // (the main thread does not let go: what is not of the skin is said all the same, and the main thread itself reads it)
  std::thread clock([&] { for (int i = 0; i < 1000; ++i) other += getInfoLabel("System.Time") == "12:00"; });
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  const bool waits = other != 1000;
  const int before = taken;
  wrong += getInfoLabel("$VAR[Of7]").size() < 20 || taken != before || getInfoLabel(nullptr) != "";
  stop = true;
  guard.unlock();
  addon.join(), clock.join();
  std::printf("Reads of the skin while it is loaded: %d; wrong labels: %d; a label that waits: %d; asked for %s\n", meanwhile.load(),
              wrong.load(), waits, asked > 200 ? "all the time" : "hardly ever");
  return meanwhile || wrong || waits || asked <= 200;
}
'''
CHANGES = (
    ('text.find("VAR[") != std::string_view::npos', 'false'),
    ('text.find("MAP[") != std::string_view::npos', 'false'),
    ('(text.find("VAR[") != std::string_view::npos ||', '(true || '),
)


def run(tree, change=None):
    text = (tree / 'xbmc/interfaces/legacy/ModuleXbmc.cpp').read_text(encoding='utf-8')
    start = text.index('    String getInfoLabel(const char* cLine)')
    body = text[start:text.index('\n    }\n', start) + 7]
    if change:
        if body.count(change[0]) != 1:
            raise ValueError(f'expected once: {change[0]!r}')
        body = body.replace(*change)
    with tempfile.TemporaryDirectory() as folder:
        exe = Path(folder) / 'reads'
        subprocess.run(['g++', '-std=c++20', '-O1', '-w', '-pthread', '-x', 'c++', '-', '-o', exe],
                       input=BEFORE + body + AFTER, text=True, check=True)
        return subprocess.run([exe], capture_output=True, text=True, timeout=60)


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve()
    got = run(tree)
    print(got.stdout.strip())
    caught = sum(run(tree, change).returncode != 0 for change in CHANGES)
    print(f'Changes caught: {caught}/{len(CHANGES)}')
    sys.exit(bool(got.returncode) or caught != len(CHANGES))
