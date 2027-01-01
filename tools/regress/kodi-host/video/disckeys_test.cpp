/*
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The keys of the two menus of a disc (the code of CVideoPlayer and CDVDInputStreamBluray cut out by
 *  disckeys_gen.py): each opens its own, the usual key does as before, and what a disc does not have is said. The
 *  discs are of this file.
 */
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
static void Check(const std::string& what, bool ok)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
  }
}

constexpr int LOGDEBUG = 0;
struct CLog
{
  template<typename... A> static void Log(A&&...) {}
  template<typename... A> static void LogF(A&&...) {}
};
#define THREAD_ACTION(action) (void)0
#define TOAST_DISPLAY_TIME 5000L
constexpr int DVD_PLAYSPEED_PAUSE = 0, DVD_PLAYSPEED_NORMAL = 1000;
enum { ACTION_SHOW_VIDEOMENU = 134, ACTION_DISC_POPUP_MENU = 292, ACTION_DISC_TOP_MENU = 293 };
struct CAction
{
  int id;
  int GetID() const { return id; }
};
enum class MenuType { NONE, WRAPPED, NATIVE };
namespace ANNOUNCEMENT { enum { Player }; }

struct BLURAY_TITLE { int bdj{0}; };
struct BLURAY_DISC_INFO
{
  uint32_t num_titles{0};
  int top_menu_supported{0};
  const BLURAY_TITLE* top_menu{nullptr};
};
constexpr int BD_VK_POPUP = 10, BD_VK_ROOT_MENU = 11;
struct BLURAY
{
  BLURAY_DISC_INFO info;
  bool popup{false}, forbids{false}, java{false};
  std::string did; // what it was made to do
};
static const BLURAY_DISC_INFO* bd_get_disc_info(BLURAY* bd) { return &bd->info; }
static int bd_menu_call(BLURAY* bd, int64_t)
{
  if (bd->forbids)
    return 0;
  bd->did += "top ";
  return 1;
}
static int bd_user_input(BLURAY* bd, int64_t pts, int key)
{
  if (key == BD_VK_ROOT_MENU)
    return bd_menu_call(bd, pts);
  if (!bd->popup && !bd->java)
    return -1;
  bd->did += "popup ";
  return 0;
}

struct CDVDInputStreamBluray
{
  BLURAY disc;
  BLURAY* m_bd{&disc};
  BLURAY_TITLE film, menu;
  const BLURAY_TITLE* m_title{&film};
  bool m_navmode{true}, m_isInMainMenu{false}, m_popupMenu{false};
  bool AskDisc(const std::function<bool()>& ask) { return ask(); }
  bool OnMenu();
  bool OnTopMenu();
  bool OnPopupMenu();
  bool HasTopMenuBesides();
  MenuType GetSupportedMenuType() const { return m_navmode ? MenuType::NATIVE : MenuType::NONE; }
};

static std::string notice;
static int announced = 0;
struct CGUIDialogKaiToast
{
  enum { Info };
  static void QueueNotification(int, const std::string& heading, const std::string& text, unsigned, bool)
  {
    notice = heading + ":" + text;
  }
};
struct CServiceBroker
{
  struct Strings { std::string Get(uint32_t id) const { return std::to_string(id); } };
  struct Resources { Strings GetLocalizeStrings() const { return {}; } };
  static Resources GetResourcesComponent() { return {}; }
  struct Announcer { void Announce(int, const char*) { ++announced; } };
  static Announcer* GetAnnouncementManager() { static Announcer a; return &a; }
};
struct CVideoPlayer
{
  CDVDInputStreamBluray disc;
  int m_playSpeed{DVD_PLAYSPEED_NORMAL};
  struct { int resumed{0}; void OnPlayBackResumed() { ++resumed; } } m_callback;
  void SetPlaySpeed(int speed) { m_playSpeed = speed; }
  bool OnAction(const CAction& action);
};
#include "disckeys_cut.h"

struct Player : CVideoPlayer
{
  Player(bool popup, bool java, uint32_t titles = 5, bool top = true)
  {
    disc.disc.popup = disc.m_popupMenu = popup;
    disc.disc.java = java;
    disc.film.bdj = disc.menu.bdj = java;
    disc.disc.info = {titles, top, &disc.menu};
    notice.clear();
    announced = 0;
  }
  // what the disc did at a key, and what was said
  std::string Key(int key)
  {
    disc.disc.did.clear();
    notice.clear();
    announced = 0;
    OnAction({key});
    return disc.disc.did + (announced ? "" : "nothing ") + notice;
  }
};

int main()
{
  {
    Player p(true, false);
    Check("a film with a pop-up menu: the usual key", p.Key(ACTION_SHOW_VIDEOMENU) == "popup ");
    Check("... the key of the pop-up menu", p.Key(ACTION_DISC_POPUP_MENU) == "popup ");
    Check("... the key of the main menu", p.Key(ACTION_DISC_TOP_MENU) == "top ");
    Check("... and its button is there", p.disc.HasTopMenuBesides());
    p.disc.m_title = &p.disc.menu;
    Check("... not in the main menu itself", !p.disc.HasTopMenuBesides());
    p.disc.m_title = &p.disc.film;
    p.disc.m_isInMainMenu = true;
    Check("... nor in what it opened", !p.disc.HasTopMenuBesides());
  }
  {
    Player p(true, false);
    p.m_playSpeed = DVD_PLAYSPEED_PAUSE;
    p.Key(ACTION_DISC_TOP_MENU);
    Check("a pause ends for the menu", p.m_playSpeed == DVD_PLAYSPEED_NORMAL && p.m_callback.resumed == 1);
  }
  {
    Player p(false, false);
    Check("a film without one: the usual key", p.Key(ACTION_SHOW_VIDEOMENU) == "top ");
    Check("... the key of the pop-up menu stays in the film, and says it",
          p.Key(ACTION_DISC_POPUP_MENU) == "nothing 33061:67562");
    Check("... the key of the main menu", p.Key(ACTION_DISC_TOP_MENU) == "top ");
    Check("... no second button, which would do the same", !p.disc.HasTopMenuBesides());
  }
  {
    Player p(false, true);
    Check("a disc with Java: the usual key is its application's", p.Key(ACTION_SHOW_VIDEOMENU) == "popup ");
    Check("... the key of the main menu", p.Key(ACTION_DISC_TOP_MENU) == "top ");
    Check("... and its button is there", p.disc.HasTopMenuBesides());
  }
  {
    Player p(true, false);
    p.disc.disc.forbids = true;
    Check("a disc that does not let it: it is said", p.Key(ACTION_DISC_TOP_MENU) == "nothing 33061:67561");
  }
  {
    Player p(true, false, 0);
    Check("a copy of the film alone: calling the main menu could end it", p.Key(ACTION_DISC_TOP_MENU) == "nothing 33061:67561");
    Check("... no button", !p.disc.HasTopMenuBesides());
  }
  {
    Player p(true, false, 5, false);
    Check("a disc without a main menu: no button", !p.disc.HasTopMenuBesides());
  }
  {
    Player p(true, false);
    p.disc.m_navmode = false;
    Check("a title played directly: nothing", p.Key(ACTION_DISC_TOP_MENU) == "nothing " &&
                                                  p.Key(ACTION_DISC_POPUP_MENU) == "nothing " && !p.disc.HasTopMenuBesides());
    p.disc.m_bd = nullptr;
    Check("nor without a disc", !p.disc.OnTopMenu() && !p.disc.OnPopupMenu() && !p.disc.HasTopMenuBesides());
  }

  std::printf("DISC KEYS %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
