// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// kept_test.cpp: what Kodi does with a file of the settings that is cut, has a hole, is empty or is of another thing
// (KeptXml.cpp, XmlSalvage.cpp, and CSettings::Load() and CProfileManager::Load() of the tree, by kept_gen.py), with the
// two documents of Kodi over the TinyXML of the image: the last good copy, or what was whole, and the damaged one is never
// lost. Every cut of a file is tried. And the list of profiles is not written while it is read.

#include "platform/posix/filesystem/SafeFile.h"
#include "profiles/Profile.h"
#include "steps.h"
#include "utils/KeptXml.h"
#include "utils/XBMCTinyXML.h"
#include "utils/XBMCTinyXML2.h"
#include "utils/XMLUtils.h"
#include "utils/XmlSalvage.h"
#include "world.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;
namespace KEPT = KODI::UTILS::KEPT;
using KEPT::State;
using How = KEPT::Repaired::How;

namespace world
{
std::string folder;
std::map<std::string, std::string> elsewhere;
std::vector<std::string> log;
int opened = 0;
} // namespace world

// ---------------------------------------------------------------- what CSettings and CProfileManager need of themselves
namespace KODI::SETTINGS::SAFE_SIGNAL
{
bool g_asked = false;
bool AtLoad(TiXmlElement* root, const std::string&)
{
  if (g_asked)
    root->FirstChildElement("setting")->FirstChild()->SetValue("safe");
  return g_asked;
}
} // namespace KODI::SETTINGS::SAFE_SIGNAL

namespace PART
{
std::mutex m_critical;
std::vector<int> m_calibrations;
bool CViewStateSettings(const TiXmlNode* settings);
bool CDisplaySettings(const TiXmlNode* settings);
#include "parts.inc"
} // namespace PART

class CSettings
{
public:
  bool Load(const std::string& file);
  bool Save(const std::string& file) const;

  std::map<std::string, std::string> values{{"a", "1"}, {"b", "2"}};
  bool loaded = false, refuses = false, views = false;

private:
  bool ToXml(CXBMCTinyXML& xmlDoc) const;
  bool Load(const TiXmlElement* root, bool& updated)
  {
    if (!root || loaded || refuses)
    {
      refuses = false;
      return false;
    }
    updated = !root->Attribute("version") || std::string(root->Attribute("version")) != "2";
    for (const auto* one = root->FirstChildElement("setting"); one; one = one->NextSiblingElement("setting"))
      values[one->Attribute("id")] = one->GetText() ? one->GetText() : "";
    views = root->FirstChild("viewstates") != nullptr;
    return loaded = PART::CViewStateSettings(root) && PART::CDisplaySettings(root);
  }
  void Unload()
  {
    values = {{"a", "1"}, {"b", "2"}};
    loaded = false;
  }
  bool SaveValuesToXml(CXBMCTinyXML& doc) const
  {
    TiXmlElement root("settings");
    root.SetAttribute("version", "2");
    auto* to = doc.InsertEndChild(root);
    for (const auto& [id, value] : values)
    {
      TiXmlElement one("setting");
      one.SetAttribute("id", id);
      one.InsertEndChild(TiXmlText(value));
      to->InsertEndChild(one);
    }
    return true;
  }
  bool Save(TiXmlNode*) const { return true; }
};

#include "settings.inc"

using namespace XFILE;
class CSingleExit
{
public:
  explicit CSingleExit(std::recursive_mutex&) {}
};
class CProfileManager
{
public:
  bool Load();
  bool Save() const;
  void AddProfile(const CProfile& profile);
  int GetNextProfileId() const { return m_nextProfileId; }
  std::string GetProfileUserDataFolder() const { return {}; }
  void InsertProfile(const CProfile& profile);
  void SetCurrentProfileId(unsigned int profileId, bool save = true);

  std::vector<CProfile> m_profiles;
  bool m_usingLoginScreen = false;
  int m_autoLoginProfile = -1, m_nextProfileId = 0;
  unsigned int m_lastUsedProfile = 0, m_currentProfile = 0;
  std::shared_ptr<int> m_pendingWindow;
  mutable std::recursive_mutex m_critical;
};

#include "profiles.inc"

namespace
{
int checks = 0, failed = 0;

void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

std::string Text(const std::string& path)
{
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

void Put(const std::string& path, const std::string& text)
{
  std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
}

void Fresh()
{
  fs::remove_all(world::folder);
  fs::create_directories(world::folder);
  KEPT::TakeRepaired();
  world::log.clear();
}

std::string Names()
{
  std::vector<std::string> names;
  for (const auto& one : fs::directory_iterator(world::folder))
    names.push_back(one.path().filename());
  std::ranges::sort(names);
  std::string all;
  for (const auto& name : names)
    all += (all.empty() ? "" : " ") + name;
  return all;
}

const std::string MASTER = "special://masterprofile/";

// ---------------------------------------------------------------------------------------------------- guisettings.xml
constexpr int MANY = 40;

std::string Settings(const std::string& value)
{
  CXBMCTinyXML doc;
  TiXmlElement root("settings");
  root.SetAttribute("version", "2");
  auto* to = doc.InsertEndChild(root);
  for (int i = 0; i < MANY; ++i)
  {
    TiXmlElement one("setting");
    one.SetAttribute("id", "s" + std::to_string(i));
    one.InsertEndChild(TiXmlText(value + " < & \"" + std::to_string(i)));
    to->InsertEndChild(one);
  }
  TiXmlPrinter printer;
  doc.Accept(&printer);
  return printer.CStr();
}

//! The settings that are read, by their number; -1 for one whose value is not the one it had
std::set<int> Numbers(const CXBMCTinyXML& doc, const std::string& value)
{
  std::set<int> all;
  for (const auto* one = doc.RootElement()->FirstChildElement("setting"); one; one = one->NextSiblingElement("setting"))
  {
    const std::string id = one->Attribute("id") ? one->Attribute("id") : "";
    if (id.size() < 2 || id.find_first_not_of("0123456789", 1) != std::string::npos)
    {
      all.insert(-1);
      continue;
    }
    const int n = std::stoi(id.substr(1));
    const bool same = one->GetText() && one->GetText() == value + " < & \"" + std::to_string(n);
    all.insert(same ? n : -1);
  }
  return all;
}

//! Which ones \a text has whole, each from the beginning of its line
std::set<int> WholeIn(const std::string& text)
{
  std::set<int> all;
  const std::string closes = "</setting>";
  for (int i = 0; i < MANY; ++i)
  {
    const size_t at = text.find("\n    <setting id=\"s" + std::to_string(i) + "\">");
    const size_t end = at == std::string::npos ? at : text.find(closes, at);
    if (end != std::string::npos && text.substr(at, end - at).find('\0') == std::string::npos &&
        text.substr(at + 6, end - at - 6).find("<setting") == std::string::npos)
      all.insert(i);
  }
  return all;
}

//! The one thing that is said
KEPT::Repaired Told()
{
  auto all = KEPT::TakeRepaired();
  return all.size() == 1 ? all[0] : KEPT::Repaired{How::NOTHING, 0, "(" + std::to_string(all.size()) + " are)", "-"};
}

void Cut()
{
  const std::string file = MASTER + "guisettings.xml", path = world::folder + "/guisettings.xml";
  const std::string whole = Settings("new"), old = Settings("old");
  bool found = true, kept = true, said = true, again = true, copy = true;
  int lost = 0;
  const size_t last = whole.rfind("</settings>") + 10; // (up to its last character it is not whole)
  for (size_t at = 1; at <= last; at += at > last - 30 ? 1 : 7)
  {
    Fresh();
    const std::string cut = whole.substr(0, at);
    Put(path, cut);
    const std::set<int> expected = WholeIn(cut);
    CXBMCTinyXML doc;
    const State state = KEPT::Load(file, KEPT::SETTINGS, doc);
    lost += state == State::LOST;
    found = found && (expected.empty() ? state == State::LOST : state == State::PARTS && Numbers(doc, "new") == expected);
    kept = kept && Text(path + ".damaged") == cut;
    const auto told = KEPT::TakeRepaired();
    said = said && told.size() == 1 && told[0].how == (expected.empty() ? How::NOTHING : How::PARTS) &&
           told[0].aside == path + ".damaged" && told[0].label == 5;
    CXBMCTinyXML next;
    again = again && KEPT::Load(file, KEPT::SETTINGS, next) == (expected.empty() ? State::MISSING : State::READ) &&
            KEPT::TakeRepaired().empty();

    Fresh();
    Put(path, cut);
    Put(path + ".good", old);
    CXBMCTinyXML good;
    copy = copy && KEPT::Load(file, KEPT::SETTINGS, good) == State::READ && Numbers(good, "old").size() == MANY &&
           !Numbers(good, "old").contains(-1) && Text(path) == old && Text(path + ".good") == old &&
           Text(path + ".damaged") == cut && Told().how == How::COPY;
  }
  Check(found, "cut anywhere, with no copy: every setting that is whole, and no other");
  Check(lost > 2, "and nothing where there is none");
  Check(kept, "the cut one is kept");
  Check(said, "and it is said once what happened");
  Check(again, "the next start finds it well");
  Check(copy, "with a copy: the copy, which stays");
}

void Holes()
{
  const std::string file = MASTER + "guisettings.xml", path = world::folder + "/guisettings.xml";
  const std::string whole = Settings("new");
  bool middle = true, garbage = true;
  for (size_t at = 40; at + 300 < whole.size(); at += 61)
  {
    Fresh();
    std::string hole = whole;
    hole.replace(at, 200, std::string(200, '\0'));
    Put(path, hole);
    const std::set<int> expected = WholeIn(hole);
    CXBMCTinyXML doc;
    middle = middle && KEPT::Load(file, KEPT::SETTINGS, doc) == State::PARTS && Numbers(doc, "new") == expected &&
             expected.size() > MANY - 8;

    Fresh();
    hole = whole;
    hole.replace(at, 200, std::string(200, '\x07'));
    Put(path, hole);
    CXBMCTinyXML other;
    const State state = KEPT::Load(file, KEPT::SETTINGS, other);
    const std::set<int> numbers = Numbers(other, "new");
    garbage = garbage && (state == State::PARTS || state == State::READ) && numbers.size() > MANY - 8;
  }
  Check(middle, "with a hole in the middle: what is before it and after it");
  Check(garbage, "with what is no text in the middle");

  Fresh();
  std::string head = whole;
  head.replace(0, 250, std::string(250, '\0'));
  Put(path, head);
  CXBMCTinyXML doc;
  Check(KEPT::Load(file, KEPT::SETTINGS, doc) == State::PARTS && Numbers(doc, "new") == WholeIn(head) &&
            std::string(doc.RootElement()->Attribute("version")) == "2",
        "without its beginning: what follows, with the version it had");

  Fresh();
  Put(path, whole + std::string(3000, '\0'));
  CXBMCTinyXML tail;
  Check(KEPT::Load(file, KEPT::SETTINGS, tail) == State::READ && Numbers(tail, "new").size() == MANY && Names() == "guisettings.xml",
        "zeros after its end are nothing to repair");
}

void Others()
{
  const std::string file = MASTER + "guisettings.xml", path = world::folder + "/guisettings.xml";
  CXBMCTinyXML doc;
  Fresh();
  Put(path + ".good", Settings("old"));
  Check(KEPT::Load(file, KEPT::SETTINGS, doc) == State::MISSING && Names() == "guisettings.xml.good" &&
            KEPT::TakeRepaired().empty(),
        "one that somebody deleted does not come back");

  Fresh();
  Put(path, "");
  Check(KEPT::Load(file, KEPT::SETTINGS, doc) == State::LOST && Names().empty() &&
            Told().how == How::NOTHING,
        "an empty one is nothing to keep");
  Put(path, "");
  Put(path + ".good", Settings("old"));
  Check(KEPT::Load(file, KEPT::SETTINGS, doc) == State::READ && Numbers(doc, "old").size() == MANY &&
            Text(path) == Settings("old") && Names() == "guisettings.xml guisettings.xml.good",
        "an empty one, with its copy");

  Fresh();
  Put(path, "<sources>\n    <video>\n    </video>\n</sources>\n");
  Check(KEPT::Load(file, KEPT::SETTINGS, doc) == State::LOST && Names() == "guisettings.xml.damaged", "what is of another thing");

  Fresh();
  Put(path, Settings("new").substr(0, 900));
  Put(path + ".good", Settings("old").substr(0, 500));
  Check(KEPT::Load(file, KEPT::SETTINGS, doc) == State::PARTS && Numbers(doc, "new").size() > 5, "with a copy that is damaged too");

  // saving: the one before is the copy
  Fresh();
  CXBMCTinyXML one, two;
  one.Parse(Settings("one"));
  two.Parse(Settings("two"));
  Check(KEPT::Save(file, KEPT::SETTINGS, one) && KEPT::Save(file, KEPT::SETTINGS, two) && Text(path) == Settings("two") &&
            Text(path + ".good") == Settings("one"),
        "the one before stays beside");
  Check(KEPT::Save(file, KEPT::ADDON, one) && Text(path + ".good") == Settings("one") && KEPT::ADDON.copy == KEPT::Copy::NONE,
        "the settings of an add-on leave none");

  // (the key of a service that somebody has closed in an add-on does not stay beside)
  Fresh();
  Put(path, Settings("new").substr(0, 900));
  Put(path + ".good", Settings("old"));
  Check(KEPT::Load(file, KEPT::ADDON, doc, "A video add-on") == State::PARTS && Told().name == "A video add-on",
        "an add-on is read from its own, and named");
}

void Sources()
{
  const std::string file = MASTER + "sources.xml", path = world::folder + "/sources.xml";
  std::string whole = "<sources>\n";
  for (const char* list : {"programs", "video", "music"})
  {
    whole += "    <" + std::string(list) + ">\n        <default pathversion=\"1\"></default>\n";
    for (int i = 0; i < 4; ++i)
      whole += "        <source>\n            <name>" + std::string(list) + std::to_string(i) +
               "</name>\n            <path pathversion=\"1\">smb://nas/" + std::to_string(i) +
               "/</path>\n            <allowsharing>true</allowsharing>\n        </source>\n";
    whole += "    </" + std::string(list) + ">\n";
  }
  whole += "</sources>\n";
  bool right = true;
  for (size_t at = 60; at < whole.size() - 2; at += 5)
  {
    Fresh();
    Put(path, whole.substr(0, at));
    std::set<std::string> expected, found;
    const std::string cut = whole.substr(0, at);
    for (const char* list : {"programs", "video", "music"})
      for (int i = 0; i < 4; ++i)
      {
        const size_t from = cut.find("<name>" + std::string(list) + std::to_string(i));
        if (from != std::string::npos && cut.find("</source>", from) != std::string::npos)
          expected.insert(list + std::to_string(i));
      }
    CXBMCTinyXML2 doc;
    const State state = KEPT::Load(file, KEPT::SOURCES, doc);
    if (state == State::PARTS)
      for (const auto* list = doc.RootElement()->FirstChildElement(); list; list = list->NextSiblingElement())
        for (const auto* one = list->FirstChildElement("source"); one; one = one->NextSiblingElement("source"))
        {
          const std::string name = one->FirstChildElement("name")->GetText();
          found.insert(name.starts_with(list->Value()) ? name : "in another list");
        }
    right = right && found == expected;
  }
  Check(right, "the sources, cut anywhere: each one that is whole, in its list");
}

void Passwords()
{
  const std::string file = MASTER + "passwords.xml", path = world::folder + "/passwords.xml";
  const auto with = [](const std::vector<std::string>& all)
  {
    std::string text = "<passwords>\n";
    for (const auto& one : all)
      text += "    <path>\n        <from pathversion=\"1\">smb://" + one + "/</from>\n        <to pathversion=\"1\">smb://me:secret@" +
              one + "/</to>\n    </path>\n";
    return text + "</passwords>\n";
  };
  Fresh();
  CXBMCTinyXML2 two, one, none;
  two.Parse(with({"nas", "other"}));
  one.Parse(with({"nas"}));
  Check(KEPT::Save(file, KEPT::PASSWORDS, two), "the passwords");
  chmod(path.c_str(), 0600);
  Check(KEPT::Save(file, KEPT::PASSWORDS, one) && Text(path + ".good").find("other") == std::string::npos &&
            Text(path + ".good") == Text(path),
        "one that is taken out is not in the copy either");
  Put(path, Text(path).substr(0, 60));
  Check(KEPT::Load(file, KEPT::PASSWORDS, none) == State::READ && none.RootElement()->FirstChildElement("path"),
        "a damaged one is its copy");
}

void Elsewhere()
{
  const std::string file = "smb://nas/kodi/sources.xml";
  Fresh();
  CXBMCTinyXML2 doc;
  Check(KEPT::Load(file, KEPT::SOURCES, doc) == State::MISSING, "none on the other computer");
  world::elsewhere[file] = "<sources><video><source>";
  Check(KEPT::Load(file, KEPT::SOURCES, doc) == State::LOST && world::elsewhere.size() == 1 && world::opened == 0 &&
            world::elsewhere[file] == "<sources><video><source>" && KEPT::TakeRepaired().empty(),
        "a damaged one there is left as it is");
  doc.Clear();
  doc.Parse(std::string_view("<sources/>"));
  Check(doc.SaveFile(file) && world::opened == 1 && world::elsewhere[file] == "<sources/>\n", "and saved as always");
  const std::string here = world::folder + "/any.xml";
  Check(doc.SaveFile(here) && Text(here) == "<sources/>\n" && world::opened == 1, "here, whole or not at all");
  CXBMCTinyXML old;
  old.Parse(std::string("<a/>"));
  Check(old.SaveFile(here) && Text(here) == "<a />\n" && world::opened == 1, "and so does the other document");
  world::elsewhere.clear();
}

// -------------------------------------------------------------------------------------------- the settings at the start
void Start()
{
  const std::string file = MASTER + "guisettings.xml", path = world::folder + "/guisettings.xml";
  const std::string mine = "<settings version=\"2\">\n    <setting id=\"a\">mine</setting>\n    <setting id=\"b\">too</setting>\n</settings>\n";
  {
    Fresh();
    CSettings settings;
    Check(settings.Load(file) && settings.values["a"] == "1" && Text(path).find("<setting id=\"a\">1</setting>") != std::string::npos &&
              Names() == "guisettings.xml" && KEPT::TakeRepaired().empty(),
          "a new computer: the default ones, saved");
  }
  {
    Fresh();
    Put(path, mine);
    CSettings settings;
    steps::Watch([&] { settings.Load(file); });
    Check(settings.values["a"] == "mine" && steps::g_done.empty(), "what there is, and nothing is written");
    Check(!settings.views && Names() == "guisettings.xml" && KEPT::TakeRepaired().empty(),
          "a file with some settings only, as the one of a first start, is whole");
  }
  {
    Fresh();
    Put(path, mine.substr(0, 70));
    CSettings settings;
    Check(settings.Load(file) && settings.values["a"] == "mine" && settings.values["b"] == "2" &&
              Text(path + ".damaged") == mine.substr(0, 70),
          "cut: what was whole of it, the default of the rest, and the cut one is kept");
    Check(settings.views, "and what comes after a part that was lost is read");
  }
  {
    Fresh();
    Put(path, "no");
    CSettings settings;
    Check(settings.Load(file) && settings.values["a"] == "1" && Text(path + ".damaged") == "no" &&
              Text(path).find("version=\"2\"") != std::string::npos,
          "nothing of it: the default ones are saved, and it is kept");
  }
  {
    // (of a later version, as after going back to an older one)
    Fresh();
    Put(path, mine);
    CSettings settings;
    settings.refuses = true;
    Check(settings.Load(file) && settings.values["a"] == "1" && Text(path + ".damaged") == mine, "whole but of no use: kept too");
    Check(KEPT::TakeRepaired().size() == 1, "and said");
  }
  {
    Fresh();
    chmod(world::folder.c_str(), 0555);
    CSettings settings;
    Check(settings.Load(file) && settings.loaded && settings.values["a"] == "1", "where nothing can be saved, Kodi starts");
    chmod(world::folder.c_str(), 0755);
  }
  {
    Fresh();
    Put(path, mine);
    KODI::SETTINGS::SAFE_SIGNAL::g_asked = true;
    CSettings settings;
    steps::Watch([&] { settings.Load(file); });
    Check(settings.values["a"] == "safe" && Text(path).find(">safe<") != std::string::npos, "the safe picture, asked for from a phone, is saved");
    KODI::SETTINGS::SAFE_SIGNAL::g_asked = false;
  }
}

// ------------------------------------------------------------------------------------------------- the list of profiles
std::string Profiles(const CProfileManager& all)
{
  std::string names;
  for (const auto& one : all.m_profiles)
    names += (names.empty() ? "" : ",") + one.getName() + ":" + std::to_string(one.getId());
  return names;
}

void List()
{
  const std::string path = world::folder + "/profiles.xml";
  Fresh();
  {
    CProfileManager all;
    steps::Watch([&] { all.Load(); });
    Check(Profiles(all) == "Master user:0" && Text(path).find("Master user") != std::string::npos, "a new list");
    all.AddProfile(CProfile("profiles/Ann/", "Ann", 1));
    all.AddProfile(CProfile("profiles/Ben/", "Ben", 2));
    all.m_autoLoginProfile = 1;
    all.m_usingLoginScreen = false;
    all.SetCurrentProfileId(1);
  }
  const std::string list = Text(path);
  CProfileManager again;
  steps::Watch([&] { again.Load(); });
  Check(Profiles(again) == "Master user:0,Ann:1,Ben:2" && again.m_currentProfile == 1 && again.m_autoLoginProfile == 1,
        "the list, and who was last");
  Check(steps::g_done.empty() && Text(path) == list, "nothing is written while it is read, nor after with nothing new");

  // (whoever entered last is somebody else than who enters alone: there is something to save, once)
  {
    CProfileManager other;
    other.Load();
    other.SetCurrentProfileId(2);
  }
  CProfileManager once;
  const std::string before = Text(path);
  bool whole = true;
  steps::StopAtEach([&] { Put(path, before); }, [&] { once.Load(); },
                    [&](int)
                    {
                      const std::string now = Text(path);
                      whole = whole && now.find("Ann") != std::string::npos && now.find("Ben") != std::string::npos;
                    });
  Check(whole, "stopped at any moment of a start, nobody is missing from the list");
  Put(path, before);
  steps::Watch([&] { once.Load(); });
  Check(std::ranges::count_if(steps::g_done, [](const auto& one) { return one.starts_with("pwrite"); }) == 1, "saved once");

  {
    Fresh();
    Put(path, list.substr(0, list.find("Ben")));
    CProfileManager all;
    all.Load();
    Check(Profiles(all) == "Master user:0,Ann:1", "cut: those that are whole");
    Check(all.m_currentProfile == 0 && all.m_autoLoginProfile == -1 && all.m_usingLoginScreen,
          "and as the numbers say nothing, who it is, is asked");
    Check(Text(path + ".damaged") == list.substr(0, list.find("Ben")), "the cut one is kept");
  }
  {
    // the first one is who the folders of all hang from
    std::string hole = list;
    const size_t at = hole.find("Master user");
    hole.replace(at, 11, std::string(11, '\0'));
    Fresh();
    Put(path, hole);
    CProfileManager all;
    all.Load();
    Check(Profiles(all) == "Master user:0,Ann:1,Ben:2" && all.m_profiles[0].getDirectory() == MASTER,
          "without the first one: it is there again, and first");
  }
  {
    Fresh();
    Put(path, list.substr(0, 300));
    Put(path + ".good", list);
    CProfileManager all;
    all.Load();
    Check(Profiles(all) == "Master user:0,Ann:1,Ben:2" && all.m_currentProfile == 1 && !all.m_usingLoginScreen, "with its copy, as it was");
  }
  {
    Fresh();
    Put(path, "no");
    CProfileManager all;
    all.Load();
    Check(Profiles(all) == "Master user:0" && Text(path + ".damaged") == "no", "nothing of it: the first one, and it is kept");
  }
}
} // namespace

int main(int argc, char** argv)
{
  world::folder = std::string(argc > 1 ? argv[1] : ".") + "/user";
  Cut();
  Holes();
  Others();
  Sources();
  Passwords();
  Elsewhere();
  Start();
  List();
  fs::remove_all(world::folder);
  std::printf("KEPT SETTINGS %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
