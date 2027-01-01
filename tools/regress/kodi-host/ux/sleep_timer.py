# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The PC turns off by itself, as somebody asked at the TV or on a phone: the source of Kodi (the plan, the timer and what
Kodi does when a file ends) against doubles of the player, of the remote control and of the clock, and the changes of the
code that these checks are to see."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile

PLAN, TIMER = 'powermanagement/SleepPlan.h', 'powermanagement/SleepTimer.cpp'
ENDED = 'application/ApplicationMessageHandling.cpp'
DOUBLES = r'''#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
constexpr const char* MediaTypeEpisode = "episode";
struct CVideoInfoTag { std::string m_type; };
struct CFileItem
{
  std::string path, label; CVideoInfoTag tag; bool live = false;
  CFileItem() = default;
  explicit CFileItem(std::string l) : label(std::move(l)) {}
  CFileItem(std::string p, std::string type) : path(std::move(p)), tag{std::move(type)} {}
  const std::string& GetPath() const { return path; }
  bool IsLiveTV() const { return live; }
  bool HasVideoInfoTag() const { return !tag.m_type.empty(); }
  const CVideoInfoTag* GetVideoInfoTag() const { return &tag; }
  void SetLabel2(const std::string&) {}
};
struct CFileItemList { std::vector<std::shared_ptr<CFileItem>> all; int Size() const { return static_cast<int>(all.size()); }
  void Add(std::shared_ptr<CFileItem> item) { all.push_back(std::move(item)); } };
enum class MenuType { NONE, NATIVE };
enum { POWERSTATE_QUIT, POWERSTATE_SHUTDOWN, POWERSTATE_HIBERNATE, POWERSTATE_SUSPEND };
enum { TMSG_SHUTDOWN = 7 };
constexpr int WINDOW_DIALOG_SELECT = 12000;
constexpr unsigned int TOAST_DISPLAY_TIME = 5000;
struct World
{
  int64_t clock = 0; int idle = 0; int state = POWERSTATE_SHUTDOWN;
  CFileItem item; bool plays = false, paused = false, inMenu = false; double time = 0.0, length = 0.0; std::vector<double> chapters;
  MenuType menus = MenuType::NONE;
  std::string inList, goesOn, next; std::vector<std::string> opened; bool reset = false, none = false, off = false;
  std::vector<std::string> toasts; std::string number; int chosen = 0, selected = -1; bool confirmed = false;
};
inline World world;
struct FakeClock { static std::chrono::steady_clock::time_point now()
  { return std::chrono::steady_clock::time_point(std::chrono::milliseconds(world.clock)); } };
namespace StringUtils
{
template<class T> std::string Format(const std::string& text, const T& what)
{ if constexpr (std::is_arithmetic_v<T>) return text + ':' + std::to_string(what); else return text + ':' + what; }
}
struct CDateTimeSpan { int seconds; CDateTimeSpan(int, int, int, int s) : seconds(s) {} };
struct CDateTime { int seconds = 0; static CDateTime GetCurrentDateTime() { return {}; }
  CDateTime operator+(const CDateTimeSpan& span) const { return {seconds + span.seconds}; }
  std::string GetAsLocalizedTime(const std::string&, bool) const { return std::to_string(seconds); } };
struct CVariant { int value; };
struct CApplicationPlayer
{
  bool IsPlaying() const { return world.plays; }
  bool IsPlayingVideo() const { return world.plays; }
  bool IsInMenu() const { return world.inMenu; }
  MenuType GetSupportedMenuType() const { return world.menus; }
  int GetChapterCount() const { return static_cast<int>(world.chapters.size()); }
  int GetChapter() const { return static_cast<int>(std::ranges::count_if(world.chapters, [](double c) { return c <= world.time; })); }
  int64_t GetChapterPos(int chapter) const { return static_cast<int64_t>(world.chapters.at(static_cast<size_t>(chapter) - 1)); }
  void ClosePlayer() { world.plays = false; world.item = {}; }
};
struct CApplicationPowerHandling { int GlobalIdleTime() const { return world.idle; } };
struct Components { template<class T> std::shared_ptr<T> GetComponent() { return std::make_shared<T>(); } };
struct Application : Components { const CFileItem& CurrentFileItem() const { return world.item; }
  double GetTotalTime() const { return world.length; } double GetTime() const { return world.time; } };
inline Application g_application;
struct CGUIDialogKaiToast { enum Kind { Info };
  static void QueueNotification(Kind, const std::string&, const std::string& text, unsigned int = 0) { world.toasts.push_back(text); } };
struct CGUIDialogNumeric { static bool ShowAndGetNumber(std::string& number, const std::string&)
  { number = world.number; return !number.empty(); } };
struct CGUIDialogSelect { void Reset() {} void SetHeading(const CVariant&) {} void SetItems(const CFileItemList&) {}
  void SetSelected(int one) { world.selected = one; } void Open() {} int GetSelectedItem() const { return world.chosen; }
  bool IsConfirmed() const { return world.confirmed; } };
struct Windows { template<class T> T* GetWindow(int) { static T one; return &one; } };
struct Gui { Windows& GetWindowManager() { static Windows w; return w; } };
struct Strings { std::string Get(uint32_t id) const { return '#' + std::to_string(id); } };
struct Resources { Strings& GetLocalizeStrings() { static Strings s; return s; } };
struct CSettings { static constexpr const char* SETTING_POWERMANAGEMENT_SHUTDOWNSTATE = ""; int GetInt(const char*) const { return world.state; } };
struct SettingsComponent { std::shared_ptr<CSettings> GetSettings() { return std::make_shared<CSettings>(); } };
struct Messenger { void PostMsg(int what) { world.off = world.off || what == TMSG_SHUTDOWN; } };
namespace PLAYLIST { enum class Id { TYPE_NONE, TYPE_VIDEO }; }
struct PlaylistPlayer { void Reset() { world.reset = true; } void SetCurrentPlaylist(PLAYLIST::Id id) { world.none = id == PLAYLIST::Id::TYPE_NONE; }
  bool PlayNext(int, bool) { world.next = std::exchange(world.inList, ""); return !world.next.empty(); } };
struct CServiceBroker
{
  static Components& GetAppComponents() { return g_application; }
  static Resources& GetResourcesComponent() { static Resources r; return r; }
  static Gui* GetGUI() { static Gui g; return &g; }
  static SettingsComponent* GetSettingsComponent() { static SettingsComponent s; return &s; }
  static Messenger* GetAppMessenger() { static Messenger m; return &m; }
  static PlaylistPlayer& GetPlaylistPlayer() { static PlaylistPlayer p; return p; }
};
enum { LOGINFO };
struct CLog { template<class... A> static void Log(int, const A&...) {} };
namespace KODI::HOME { inline bool GoOn() { world.next = std::exchange(world.goesOn, ""); return !world.next.empty(); } }
void TheFileEnded();
'''
CHANGES = {
    'the next one of the list opens': (ENDED, 'const bool last = KODI::SLEEP::Ended();', 'const bool last = KODI::SLEEP::Ended() && false;'),
    'the list goes on being the one that plays': (ENDED, '          CServiceBroker::GetPlaylistPlayer().Reset();\n', ''),
    'nobody is warned': (PLAN, '    m_warned = now;\n    return Say::WARN;', '    m_warned = now - WARNING;\n    return Say::NOTHING;'),
    'it does not wait for the minute': (PLAN, 'if (now - m_warned < WARNING || (ends && left > 0))', 'if (ends && left > 0)'),
    'it does not wait for the end': (PLAN, 'if (now - m_warned < WARNING || (ends && left > 0))', 'if (now - m_warned < WARNING / 2)'),
    'what comes after the end keeps it on': (PLAN, 'const bool ends = left >= 0 && left <= WARNING;', 'const bool ends = true;'),
    'and the menu of a disc': (PLAN, '(ends && left > 0)', 'left != 0'),
    'a key after the warning is nothing': (PLAN, 'return m_warned >= 0 && idle < now - m_warned - SETTLE;', 'return false && idle + now > SETTLE;'),
    'a key before it is an answer': (PLAN, 'idle < now - m_warned - SETTLE', 'idle < now - m_warned + 5 * SETTLE'),
    'a busy hand is warned': (PLAN, 'QUIET = 3 * 1000', 'QUIET = 0'),
    'whoever stopped the film is warned at once': (PLAN, 'm_gone == Gone::BY_HAND ? CHOOSING : QUIET', 'QUIET'),
    'the end is what the PC waits for, whoever chose another one': (PLAN, '    m_film = film.name;\n    m_gone = Gone::NO;\n    m_warned = -1;\n', ''),
    'one that was slow to open counts as warned': (PLAN, '    m_gone = Gone::NO;\n    m_warned = -1;\n', '    m_gone = Gone::NO;\n'),
    'what an add-on plays is what somebody chose': (PLAN, 'if (film.name.empty() || m_gone != Gone::BY_HAND)', 'if (film.name.empty())'),
    'a film that breaks is still there': (PLAN, '    else if (m_gone == Gone::NO)\n      m_gone = Gone::BY_ITSELF;\n', ''),
    'the chapter goes to another film': (PLAN, '    if (m_at == At::CHAPTER)\n      return false;\n', ''),
    'it ends with the first chapter': (PLAN, 'if (hands && m_warned < 0)', 'if (false)'),
    'every chapter is that one': (PLAN, 'if (hands && m_warned < 0)', 'if (m_warned < 0)'),
    'the last chapter has no end': (PLAN, 'm_at == At::CHAPTER && m_chapter < m_chapters ? film.chapterLeft : film.left', 'm_at == At::CHAPTER ? film.chapterLeft : film.left'),
    'the next one is offered': (PLAN, 'return m_at == At::FILM || (m_at == At::CHAPTER && m_chapter >= m_chapters);', 'return false;'),
    'it is not in any chapter': (PLAN, '(m_at == At::CHAPTER && m_chapter >= m_chapters)', 'm_at == At::CHAPTER'),
    'a time ends the evening': (PLAN, 'if (m_at == At::NEVER || m_at == At::TIME || IsAnswered(idle, now))', 'if (m_at == At::NEVER || IsAnswered(idle, now))'),
    'a channel has an end': (TIMER, 'item.IsLiveTV() || total <= 0', 'total <= 0'),
    'so has the menu of a disc': (TIMER, '(total < PIECE && player->GetSupportedMenuType() != MenuType::NONE)', 'false'),
    'the list offers the end of a channel': (TIMER, 'if (film.left >= 0 || Player()->IsInMenu() || now == At::FILM)', 'if (true)'),
    'an episode is a film': (TIMER, 'episode ? 66148 : 66146', '66146'),
    'the chapter is there without one': (TIMER, 'if (film.chapters > 1 || now == At::CHAPTER)', 'if (true)'),
    'the time that it is set to is not in the list': (TIMER, 'choices.push_back({AS_IT_IS, Said(), "", true});', ';'),
    'its time moves': (TIMER, 'g_plan.When() != At::TIME && (', '('),
    'an episode that ended is a film': (TIMER, '(g_plan.When() != At::FILM || Player()->IsPlaying())', 'true'),
    'a list that something closed is taken': (TIMER, '!dialog->IsConfirmed() || ', ''),
    'the longest time is any': (TIMER, 'std::min(minutes, LONGEST)', 'minutes'),
    'a time that is no number is the end of the film': (TIMER, 'std::clamp<long>(std::strtol(written.c_str(), nullptr, 10), 0, LONGEST)', 'std::strtol(written.c_str(), nullptr, 10)'),
    'it says that it sleeps': (TIMER, 'state == POWERSTATE_SUSPEND || state == POWERSTATE_HIBERNATE ? 66346 : 66149', 'state >= 0 ? 66346 : 66149'),
    'it can be after nothing': (TIMER, '  if (minutes < 0 && film.name.empty())\n    return false;\n', ''),
}


def failures(xbmc, edit=None):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        texts = {name: (xbmc / name).read_text(encoding='utf-8') for name in (PLAN, 'powermanagement/SleepTimer.h', TIMER, ENDED)}
        if edit:
            name, old, new = edit
            if texts[name].count(old) != 1:
                raise ValueError(f'expected once in {name}: {old!r}')
            texts[name] = texts[name].replace(old, new)
        timer = texts[TIMER].replace('std::chrono::steady_clock', 'FakeClock')
        (work / 'powermanagement').mkdir()
        (work / 'doubles.h').write_text(DOUBLES)
        for name in re.findall(r'#include "([^"]+)"', timer):
            (work / name).parent.mkdir(parents=True, exist_ok=True)
            (work / name).write_text('#include "doubles.h"\n')
        for name in (PLAN, 'powermanagement/SleepTimer.h'):
            (work / name).write_text(texts[name], encoding='utf-8')
        (work / 'SleepTimer.h').write_text('#include "powermanagement/SleepTimer.h"\n')
        ended = re.search(r'^ +const bool last = KODI::SLEEP::Ended\(\).*?ClosePlayer\(\);\n', texts[ENDED], re.M | re.S)
        if not ended:
            raise ValueError('where a file ends is written in another way')
        (work / 'timer.cpp').write_text(timer + 'static Application m_app;\nvoid TheFileEnded()\n{\n' + ended[0] + '}\n', encoding='utf-8')
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-w' if edit else '-Werror', '-I', work,
                        Path(__file__).with_suffix('.cpp'), work / 'timer.cpp', '-o', work / 'sleep'], check=True)
        return subprocess.run([work / 'sleep'], timeout=60, capture_output=edit is not None).returncode


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() / 'xbmc'
    # One timer: the page of the phone asks it and says what it is set to, and has none of its own
    web = (root / 'network/hadesweb/WebFilm.cpp').read_text(encoding='utf-8')
    if any(word in web for word in ('CTimer', 'TMSG_SHUTDOWN')) or not all(
            word in web for word in ('KODI::SLEEP::Ask(order.number)', 'KODI::SLEEP::When()', 'KODI::SLEEP::Until()')):
        sys.exit('Sleep timer: the phone has one of its own')
    if not re.search(r'last = KODI::SLEEP::IsLast\(\);\s*g_follows = last \? Follows\{\}',
                     (root / 'windows/HomeFollows.cpp').read_text(encoding='utf-8')):
        sys.exit('Sleep timer: what comes next is offered over the last one')
    code = failures(root)
    if code or '--quick' in sys.argv:
        sys.exit(code)
    missed = [name for name, edit in CHANGES.items() if not failures(root, edit)]
    for name in missed:
        print('NOT SEEN: ' + name)
    print(f'Changes caught: {len(CHANGES) - len(missed)}/{len(CHANGES)}')
    sys.exit(1 if missed else 0)
