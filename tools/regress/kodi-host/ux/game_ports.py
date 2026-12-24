#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""game_ports.py <Kodi source>: the window of the ports of a game, opened with a game and without one.

CGUIPortWindow::OnInitWindow() of the source against doubles of what it calls. The same with the title as Kodi had it,
which read the name of a client that is not there, must stop."""
from pathlib import Path
import subprocess
import sys
import tempfile

SOURCE = 'xbmc/games/ports/windows/GUIPortWindow.cpp'
GUARD = '''                    m_gameClient
                        ? StringUtils::Format("$LOCALIZE[35111] - {}", m_gameClient->Name())
                        : std::string{"$LOCALIZE[35111]"});'''
BEFORE = '''                    StringUtils::Format("$LOCALIZE[35111] - {}", m_gameClient->Name()));'''
DOUBLES = r'''
#include <cstdio>
#include <format>
#include <memory>
#include <string>
namespace StringUtils { template<typename... A> std::string Format(std::string_view f, A&&... a) { return std::vformat(f, std::make_format_args(a...)); } }
struct CGameClient { std::string name; const std::string& Name() const { return name; } };
using GameClientPtr = std::shared_ptr<CGameClient>;
bool playing = false;
std::string title;
namespace ADDON
{
using AddonPtr = std::shared_ptr<CGameClient>;
enum class AddonType { GAMEDLL };
enum class OnlyEnabled { CHOICE_YES };
}
struct Handle { std::string GameClientID() const { return "game.test"; } };
struct Manager
{
  std::unique_ptr<Handle> RegisterGameSettingsDialog() { return playing ? std::make_unique<Handle>() : nullptr; }
  bool GetAddon(const std::string&, ADDON::AddonPtr& addon, ADDON::AddonType, ADDON::OnlyEnabled)
  {
    addon = std::make_shared<CGameClient>("A client");
    return true;
  }
};
struct CServiceBroker
{
  static Manager& GetGameRenderManager() { static Manager one; return one; }
  static Manager& GetAddonMgr() { return GetGameRenderManager(); }
};
constexpr int CONTROL_PORT_DIALOG_LABEL = 2, CONTROL_PORT_LIST = 3, GUI_MSG_SETFOCUS = 4;
#define SET_CONTROL_LABEL(control, text) title = text
struct CGUIMessage { CGUIMessage(int, int, int) {} };
struct CGUIDialog { void OnInitWindow() {} };
struct List { bool told = false, client = false; void Initialize(GameClientPtr c) { told = true; client = c != nullptr; } };
struct CGUIPortWindow : CGUIDialog
{
  void OnInitWindow();
  void UpdatePortList() { ++updates; }
  void OnMessage(CGUIMessage&) { ++messages; }
  int GetID() const { return 1; }
  GameClientPtr m_gameClient;
  std::unique_ptr<List> m_portList = std::make_unique<List>();
  int updates = 0, messages = 0;
};
'''
CASES = r'''
int main()
{
  int bad = 0;
  for (const bool game : {true, false})
  {
    playing = game;
    title.clear();
    CGUIPortWindow window;
    window.OnInitWindow();
    const std::string wanted = game ? "$LOCALIZE[35111] - A client" : "$LOCALIZE[35111]";
    bad += title != wanted;
    bad += !(window.m_portList->told && window.m_portList->client == game);
    bad += !(window.updates == 1 && window.messages == 1);
  }
  std::printf("Port window failures: %d/6\n", bad);
  return bad != 0;
}
'''


def method(source):
    start = source.index('void CGUIPortWindow::OnInitWindow()\n{')
    return source[start:source.index('\n}\n', start) + 3]


def build(folder, name, body):
    source, program = folder / f'{name}.cpp', folder / name
    source.write_text(DOUBLES + body + CASES, encoding='utf-8')
    subprocess.run(['g++', '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    '-Wall', '-o', program, source], check=True)
    return subprocess.run([program], capture_output=True, text=True, timeout=60)


def main():
    body = method((Path(sys.argv[1]) / SOURCE).read_text(encoding='utf-8'))
    if body.count(GUARD) != 1:
        sys.exit('the title of the window is not where this test looks for it')
    with tempfile.TemporaryDirectory(prefix='hades-ports-') as folder:
        now = build(Path(folder), 'now', body)
        before = build(Path(folder), 'before', body.replace(GUARD, BEFORE))
    if before.returncode == 0:
        sys.exit('it does not notice the title as it was')
    print(now.stdout + now.stderr, end='')
    return now.returncode


if __name__ == '__main__':
    raise SystemExit(main())
