// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// outside_test.cpp: the settings, the skin and the profiles, as JSON-RPC changes and reads them from threads of its own
// (Kodi's web page, an app on a phone, a script) while the interface is drawn. What the interface reads without a lock has
// to change in its own thread, and nobody may be left waiting. It is built with the thread sanitizer, which says it where
// two threads meet, and with the address sanitizer, which says it where one uses what the other has taken away.
//   outside_test            all of it
//   outside_test settings   only changes from outside while the interface is drawn, whoever makes them
//   outside_test profiles   only the list of profiles, read while it changes

#include "world.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <future>
#include <thread>

#include <unistd.h>

using namespace JSONRPC;
using namespace std::chrono_literals;
using KODI::MESSAGING::CApplicationMessenger;
using KODI::MESSAGING::ThreadMessage;

namespace
{
int g_checks = 0, g_failed = 0;

void Check(bool ok, const char* what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what);
    std::fflush(stdout);
  }
}

CSettingsComponent& Component()
{
  return CServiceBroker::component;
}

CApplicationMessenger& Messenger()
{
  return *CServiceBroker::messenger;
}

template<class Setting>
void Add(const char* id, SettingType type)
{
  Component().settings->all[id] = std::make_shared<Setting>(id, type);
}

CVariant Asked(const char* setting, const CVariant& value)
{
  CVariant all(CVariant::VariantTypeObject);
  all["setting"] = setting;
  all["value"] = value;
  return all;
}

JSONRPC_STATUS Put(const char* setting, const CVariant& value, CVariant& result)
{
  return CSettingsOperations::SetSettingValue("", nullptr, nullptr, Asked(setting, value), result);
}

//! The application, which is this thread: it draws, and takes what there is for it, until \a until says it
template<class Until>
bool Draw(Until until, std::chrono::milliseconds most = 20s)
{
  static std::atomic<size_t> drawn{0};
  const auto end = std::chrono::steady_clock::now() + most;
  while (!until())
  {
    if (std::chrono::steady_clock::now() > end)
      return false;
    for (const char c : world::gui.language + world::gui.skin)
      drawn += static_cast<unsigned char>(c);
    Messenger().ProcessMessages();
    std::this_thread::yield();
  }
  return true;
}

template<class T>
bool Ready(const std::future<T>& one)
{
  return one.wait_for(0s) == std::future_status::ready;
}

class CApplication : public KODI::MESSAGING::IMessageTarget
{
public:
  int GetMessageMask() override { return TMSG_MASK_APPLICATION; }
  void OnApplicationMessage(ThreadMessage* message) override
  {
    if (message->dwMessage == TMSG_LOADPROFILE)
      HandleLoadProfile(message);
  }
} g_application;

void NewMessenger()
{
  CServiceBroker::messenger = std::make_shared<CApplicationMessenger>();
  Messenger().SetGUIThread(CThread::GetCurrentThreadId());
  Messenger().SetProcessThread(CThread::GetCurrentThreadId());
  Messenger().RegisterReceiver(&g_application);
}

//! A script of Kodi: a thread of CThread, as somebody may wait for it to end
class CScript : public CThread
{
public:
  explicit CScript(std::function<void()> work) : CThread("script"), m_work(std::move(work)) { Create(); }
  ~CScript() override { StopThread(true); }

protected:
  void Process() override { m_work(); }

private:
  std::function<void()> m_work;
};

// ---------------------------------------------------------------------------------- the settings

//! One change from a thread of its own. \return whether it was made in this one
bool Here()
{
  std::atomic<bool> done{false};
  std::thread web(
      [&]
      {
        CVariant result;
        Put("locale.language", CVariant("one"), result);
        done = true;
      });
  Draw([&] { return done.load(); });
  web.join();
  return world::gui.last == std::this_thread::get_id();
}

//! Changes from three places at once, while the interface is drawn
void Settings()
{
  const auto here = std::this_thread::get_id();
  std::atomic<int> done{0}, wrong{0};
  std::atomic<bool> elsewhere{false};
  world::changing = [&] { elsewhere = elsewhere || std::this_thread::get_id() != here; };
  const auto many = [&](const std::string& who)
  {
    for (int i = 0; i < 150; ++i)
    {
      CVariant result;
      if (Put("locale.language", who + std::to_string(i), result) != OK || !result.asBoolean())
        ++wrong;
      if (i % 10 == 0)
      {
        CVariant all(CVariant::VariantTypeObject);
        all["setting"] = "locale.language";
        if (CSettingsOperations::ResetSettingValue("", nullptr, nullptr, all, result) != ACK)
          ++wrong;
      }
      CVariant skin;
      if (CSettingsOperations::SetSkinSettingValue("", nullptr, nullptr, Asked("home.picture", who + std::to_string(i)), skin) != OK ||
          CSettingsOperations::GetSkinSettings("", nullptr, nullptr, CVariant(CVariant::VariantTypeObject), skin) != OK ||
          skin["settings"].size() != 2)
        ++wrong;
    }
    ++done;
  };
  // (what the skin set is read by the interface, and another skin takes it away)
  const auto skin = [&]
  {
    auto text = std::make_shared<ADDON::CSkinSettingString>();
    text->name = "home.picture";
    auto yes = std::make_shared<ADDON::CSkinSettingBool>();
    yes->name = "home.clock";
    CSkinSettings::GetInstance().all = {text, yes};
  };
  skin();
  world::gui.changes = 0;
  std::thread web(many, "web "), phone(many, "phone ");
  CScript script([&] { many("script "); });
  int frames = 0;
  const bool all = Draw(
      [&]
      {
        const auto setting = CSkinSettings::GetInstance().GetSetting("home.picture");
        world::gui.skin = std::static_pointer_cast<ADDON::CSkinSettingString>(setting)->value;
        if (++frames % 5 == 0)
          skin();
        return done == 3;
      });
  web.join();
  phone.join();
  Check(all && wrong == 0, "settings from three places while the interface is drawn: each of them done, and answered");
  Check(!elsewhere, "... in the thread of the interface");
  Check(world::gui.changes == 3 * (150 + 15), "... once each");
  world::changing = nullptr;
}

void Kinds()
{
  struct One
  {
    const char* id;
    CVariant good, bad;
    const char* then;
  };
  CVariant list(CVariant::VariantTypeArray);
  list.push_back("a");
  list.push_back("b");
  for (const One& one : {One{"some.bool", CVariant(true), CVariant("true"), "some.bool: true"}, One{"some.int", CVariant(7), CVariant("7"), "some.int: 7"},
                         One{"some.number", CVariant(0.5), CVariant("x"), "some.number: 0.5"},
                         One{"some.text", CVariant("refused"), CVariant(1), "some.text: refused"}, One{"some.list", list, CVariant(1), "some.list: 2 values"}})
  {
    CVariant result;
    const int before = world::gui.changes;
    Check(Put(one.id, one.bad, result) == InvalidParams && world::gui.changes == before, "a value of another kind: refused, and nothing changes");
    Check(Put(one.id, one.good, result) == OK && world::gui.changes == before + 1 && world::gui.language.starts_with(one.then),
          "a value of its kind: put there, at once in the thread of the interface");
    Check(result.isBoolean() && result.asBoolean() == (std::strcmp(one.id, "some.text") != 0), "... and the answer is that of the setting");
  }
  CVariant result;
  Check(Put("some.action", CVariant(true), result) == InvalidParams && Put("none", CVariant(true), result) == InvalidParams, "what has no value, or is none: refused");
  Check(CSettingsOperations::GetSkinSettingValue("", nullptr, nullptr, Asked("none", {}), result) == InvalidParams &&
            CSettingsOperations::SetSkinSettingValue("", nullptr, nullptr, Asked("home.clock", "text"), result) == InvalidParams &&
            CSettingsOperations::SetSkinSettingValue("", nullptr, nullptr, Asked("home.clock", true), result) == OK && result.asBoolean() &&
            CSettingsOperations::GetSkinSettingValue("", nullptr, nullptr, Asked("home.clock", {}), result) == OK && result["value"].asBoolean(),
        "the settings of the skin: as before");
}

//! A request of a server, or of a script, while the application cannot take it: nobody is left waiting
void Waits()
{
  CEvent stop(true);
  const auto request = [&stop](const char* id)
  {
    return std::async(std::launch::async,
                      [&stop, id]
                      {
                        const CApplicationMessenger::CStopScope scope(stop);
                        CVariant result;
                        return Put(id, CVariant("x"), result);
                      });
  };

  // the server stops (the application waits for its requests to end), and the change is not taken yet
  int before = world::gui.changes;
  auto one = request("locale.language");
  std::this_thread::sleep_for(50ms);
  stop.Set();
  Check(one.wait_for(5s) == std::future_status::ready && one.get() == FailedToExecute, "the server stops with a change that is waiting: given up");
  Messenger().ProcessMessages();
  Check(world::gui.changes == before, "... and it is not done later");

  // it is being done, and what it does stops the server
  stop.Reset();
  std::shared_ptr<std::future<JSONRPC_STATUS>> two;
  bool ended = false;
  world::changing = [&]
  {
    stop.Set();
    ended = two->wait_for(5s) == std::future_status::ready;
  };
  two = std::make_shared<std::future<JSONRPC_STATUS>>(request("locale.language"));
  Check(Draw([&] { return Ready(*two); }) && ended && two->get() == FailedToExecute, "the change itself stops the server: its request ends, and the change goes on");
  world::changing = nullptr;

  // those of the servers: in the thread of the request, as the server knows it by that
  stop.Reset();
  auto three = request("services.webserverport");
  Check(three.wait_for(5s) == std::future_status::ready && three.get() == OK && world::gui.last != std::this_thread::get_id(),
        "a setting of the servers, from one of them: in the thread of its request");
  {
    std::atomic<bool> done{false};
    CScript script(
        [&]
        {
          CVariant result;
          Put("services.webserverport", CVariant("y"), result);
          done = true;
        });
    Check(Draw([&] { return done.load(); }) && world::gui.last == std::this_thread::get_id(), "... and from a script: in the thread of the interface");
  }

  // a script that is waited for, with nobody to take what it asks
  before = world::gui.changes;
  {
    std::atomic<int> said{0};
    CScript script(
        [&]
        {
          CVariant result;
          said = Put("locale.language", CVariant("z"), result);
        });
    std::this_thread::sleep_for(50ms);
    const auto from = std::chrono::steady_clock::now();
    script.StopThread(true);
    Check(std::chrono::steady_clock::now() - from < 5s && said == FailedToExecute, "a script whose thread is waited for: it ends");
  }
  Messenger().ProcessMessages();
  Check(world::gui.changes == before, "... and its change is not done later");

  // the application stops: the scripts are told to end after that, and put back what they changed
  auto four = request("locale.language");
  std::this_thread::sleep_for(50ms);
  Messenger().Stop();
  Check(four.wait_for(5s) == std::future_status::ready && four.get() == OK, "Kodi stops with a change that is waiting: done, as it was");
  {
    std::atomic<int> said{1};
    before = world::gui.changes;
    CScript script(
        [&]
        {
          CVariant result;
          said = Put("locale.language", CVariant("as it was"), result);
        });
    script.StopThread(false);
    while (said == 1)
      std::this_thread::sleep_for(1ms);
    Check(said == OK && world::gui.changes == before + 1, "... and so is what a script puts back as it ends");
  }
  NewMessenger();
}

// ---------------------------------------------------------------------------------- the profiles

CProfile Profile(int id, const std::string& name, bool locked = false)
{
  CProfile profile("profiles/" + name + "/", name, id);
  profile.setThumb("special://masterprofile/" + name + std::string(40, 't'));
  if (locked)
    profile.SetLocks(CProfile::CLock(LockMode::QWERTY, "md5 of secret"));
  return profile;
}

CVariant Load(const char* name, const char* password = nullptr, bool prompt = false)
{
  CVariant all(CVariant::VariantTypeObject);
  all["profile"] = name;
  all["prompt"] = prompt;
  if (password)
  {
    all["password"]["value"] = password;
    all["password"]["encryption"] = "none";
  }
  return all;
}

//! The list, read from outside while somebody renames, adds and deletes profiles
void Profiles()
{
  auto& manager = *Component().profiles;
  manager.m_profiles = {Profile(0, "Master user"), Profile(1, "Ann"), Profile(2, "Bob", true)};
  CVariant wanted(CVariant::VariantTypeObject);
  wanted["properties"].push_back("lockmode");
  wanted["properties"].push_back("thumbnail");
  std::atomic<int> done{0}, wrong{0};
  const auto read = [&]
  {
    for (int i = 0; i < 400; ++i)
    {
      CVariant result;
      if (CProfilesOperations::GetProfiles("", nullptr, nullptr, wanted, result) != OK || result["profiles"].size() < 2)
        ++wrong;
      for (auto it = result["profiles"].begin_array(); it != result["profiles"].end_array(); ++it)
        if ((*it)["label"].asString() == "Bob" ? (*it)["lockmode"].asInteger() != 3 : (*it)["lockmode"].asInteger() != 0)
          ++wrong;
      if (CProfilesOperations::GetCurrentProfile("", nullptr, nullptr, wanted, result) != OK || result["label"].asString().empty())
        ++wrong;
      const auto status = CProfilesOperations::LoadProfile("", nullptr, nullptr, Load("Bob", "secret"), result);
      if (status != ACK && status != InvalidParams)
        ++wrong;
    }
    ++done;
  };
  std::thread web(read), phone(read);
  int turn = 0;
  const bool all = Draw(
      [&]
      {
        // (as the window of the profiles does it)
        ++turn;
        CProfile ann = *manager.GetProfile(1);
        ann.setName(turn % 2 ? "Ann" : "Annabel, whose name is longer than the other one");
        if (!manager.UpdateProfile(ann))
          ++wrong;
        {
          std::unique_lock lock(manager.m_critical);
          if (turn % 3 == 0)
            manager.m_profiles.pop_back();
          else if (turn % 3 == 1 && manager.m_profiles.size() == 2)
            manager.m_profiles.push_back(Profile(2, "Bob", true));
        }
        return done == 2;
      });
  web.join();
  phone.join();
  Messenger().ProcessMessages();
  Check(all && wrong == 0, "the profiles, read from outside while they change: each answer is of one moment");
  Check(std::ranges::all_of(manager.loaded, [](const std::string& name) { return name == "Bob"; }), "... and no other one is loaded than the one that was asked for");
}

void Loads()
{
  auto& manager = *Component().profiles;
  const auto fresh = [&]
  {
    Messenger().ProcessMessages();
    manager.loaded.clear();
    manager.m_profiles = {Profile(0, "Master user"), Profile(1, "Ann"), Profile(5, "Bob", true), Profile(7, "Carl")};
  };
  const auto ask = [&](const CVariant& what)
  {
    CVariant result;
    return CProfilesOperations::LoadProfile("", nullptr, nullptr, what, result);
  };
  const auto loaded = [&]
  {
    Messenger().ProcessMessages();
    return manager.loaded;
  };
  using Names = std::vector<std::string>;

  fresh();
  Check(ask(Load("carl")) == ACK && loaded() == Names{"Carl"}, "a profile is loaded by its name");
  fresh();
  Check(ask(Load("nobody")) == InvalidParams && ask(Load("Bob", "wrong")) == InvalidParams && loaded().empty(), "one that is not there, or a wrong code: none is");
  fresh();
  Check(ask(Load("Bob", "secret")) == ACK && loaded() == Names{"Bob"}, "its code: it is");
  fresh();
  Check(ask(Load("Carl")) == ACK, "a profile before it is deleted,");
  manager.m_profiles.erase(manager.m_profiles.begin() + 1);
  Check(loaded() == Names{"Carl"}, "... before the application loads it: it is the same one");
  fresh();
  Check(ask(Load("Ann")) == ACK, "the profile itself is deleted,");
  manager.m_profiles.erase(manager.m_profiles.begin() + 1);
  Check(loaded().empty(), "... and nobody else's takes its place");
  fresh();
  world::asking = [&] { manager.m_profiles.erase(manager.m_profiles.begin() + 1); };
  Check(ask(Load("Bob", nullptr, true)) == InvalidParams && loaded().empty(), "the list changes while its code is asked for: not loaded, as it may be that of another one");
  world::asking = nullptr;
  fresh();
  Check(!manager.UpdateProfile(Profile(9, "Nobody")) && manager.GetProfileIndexById(7) == 3 && manager.GetProfileIndexById(9) == INVALID_PROFILE_ID,
        "one that is not in the list: it is not put in the place of another");
  manager.m_currentProfile = 9;
  CVariant result, none(CVariant::VariantTypeObject);
  Check(CProfilesOperations::GetCurrentProfile("", nullptr, nullptr, none, result) == OK && result["label"].asString().empty(), "a current one that is not there: none, and it is said");
  manager.m_currentProfile = 0;
}
} // namespace

int main(int argc, char** argv)
{
  alarm(90); // (what waits for ever ends here)
  const std::string only = argc > 1 ? argv[1] : "";
  Add<CSettingString>("locale.language", SettingType::String);
  Add<CSettingString>("services.webserverport", SettingType::String);
  Add<CSettingBool>("some.bool", SettingType::Boolean);
  Add<CSettingInt>("some.int", SettingType::Integer);
  Add<CSettingNumber>("some.number", SettingType::Number);
  Add<CSettingString>("some.text", SettingType::String);
  Add<CSettingList>("some.list", SettingType::List);
  Add<CSetting>("some.action", SettingType::Action);
  NewMessenger();

  // (made elsewhere, the rest would only end where two threads meet)
  const bool here = only.empty() && Here();
  if (only.empty())
    Check(here, "a change from outside is made in the thread of the interface");
  if (here || only == "settings")
    Settings();
  if (here)
  {
    Kinds();
    Waits();
  }
  if (only.empty() || only == "profiles")
    Profiles();
  if (only.empty())
    Loads();
  CServiceBroker::messenger.reset();
  std::printf("FROM OUTSIDE %s: %d checks, %d failed\n", g_failed ? "FAILED" : "PASSED", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
