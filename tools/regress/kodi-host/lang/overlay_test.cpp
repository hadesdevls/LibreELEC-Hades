/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The translations that the build brings over Kodi's language add-ons
 *  (special://xbmc/system/language-overlay/, LocalizeStrings.cpp) and the strings of Hades read
 *  from Estuary in every skin (CGUIUtils::GetHadesString), with Kodi's own LocalizeStrings.cpp,
 *  POUtils.cpp and GUIUtils.cpp on files written by the test:
 *  - a translation of the build fills a string that the add-on leaves untranslated, or whose
 *    translation was made from an English text that has changed since;
 *  - never a string that the add-on translates from the English of the build;
 *  - never one made from another English text (the English changed after it was translated), nor
 *    an empty one, nor one of a string that the build no longer has;
 *  - the strings of an add-on take only the file with that add-on's id; English takes nothing;
 *  - a language without its add-on still gets them over English;
 *  - without any such file, everything is as Kodi loads it;
 *  - the strings of Hades are Estuary's in any skin, never another skin's string of that number.
 *  Usage: t <work folder>. Prints "FAIL: ..." for each check that fails and a last line
 *  "ALL PASSED: <n> of <n>" or "NOT ALL PASSED: <k> of <n> failed".
 */

#include "ServiceBroker.h"
#include "guilib/GUIUtils.h"
#include "resources/LocalizeStrings.h"

#include <cstdio>
#include <iostream>
#include <map>

std::string g_hostXbmc;
std::vector<std::string> g_hostInfo;

namespace
{
CResourcesComponent g_resources;
CGUIComponent g_gui;
bool g_withGui = true;
int g_checks = 0;
int g_failed = 0;

void Check(bool ok, const std::string& what)
{
  g_checks++;
  if (!ok)
  {
    g_failed++;
    std::cout << "FAIL: " << what << "\n";
  }
}

void Same(const std::string& got, const std::string& want, const std::string& what)
{
  Check(got == want, what + ": \"" + got + "\", not \"" + want + "\"");
}

struct Entry
{
  uint32_t id;
  std::string msgid;
  std::string msgstr;
};

void WritePo(const std::filesystem::path& file, const std::vector<Entry>& entries)
{
  std::filesystem::create_directories(file.parent_path());
  std::ofstream out(file, std::ios::binary);
  out << "# Kodi Media Center language file\n"
         "msgid \"\"\n"
         "msgstr \"\"\n"
         "\"Content-Type: text/plain; charset=UTF-8\\n\"\n"
         "\"Language: xx\\n\"\n\n";
  for (const auto& e : entries)
    out << "msgctxt \"#" << e.id << "\"\nmsgid \"" << e.msgid << "\"\nmsgstr \"" << e.msgstr
        << "\"\n\n";
}

bool InfoSays(const std::string& text)
{
  return std::ranges::any_of(g_hostInfo, [&](const std::string& line)
                             { return line.find(text) != std::string::npos; });
}
} // namespace

CResourcesComponent& CServiceBroker::GetResourcesComponent()
{
  return g_resources;
}
CGUIComponent* CServiceBroker::GetGUI()
{
  return g_withGui ? &g_gui : nullptr;
}

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::cerr << "usage: t <work folder>\n";
    return 2;
  }
  const std::filesystem::path root = std::filesystem::absolute(argv[1]);
  std::filesystem::remove_all(root);
  g_hostXbmc = (root / "xbmc").string();
  const std::filesystem::path langs = root / "langs";
  const std::filesystem::path skins = root / "skins";
  const std::filesystem::path overlay = root / "xbmc" / "system" / "language-overlay";
  const std::string XX = "resource.language.xx_yy";

  // the English of this build (the core and Estuary)
  WritePo(langs / "resource.language.en_gb" / "strings.po",
          {{100, "Alpha", ""},
           {101, "Beta", ""},
           {102, "Gamma, as the build says it now", ""},
           {103, "Delta", ""},
           {104, "Epsilon", ""},
           {105, "Zeta", ""},
           {106, "Eta", ""},
           {107, "Theta", ""},
           {59888, "Connection interrupted", ""},
           {59889, "Nothing received", ""}});
  // the language add-on of Kodi's repository: one current translation, two made from an English
  // text that has changed since, one left empty
  WritePo(langs / XX / "strings.po",
          {{100, "Alpha", "L-Alpha"},
           {103, "Delta, before", "L-Delta-before"},
           {104, "Epsilon, before", "L-Epsilon-before"},
           {105, "Zeta", ""}});
  for (const char* skin : {"skin.estuary", "skin.other"})
    WritePo(skins / skin / "language" / "resource.language.en_gb" / "strings.po",
            {{31000, "Home", ""},
             {31001, "Videos", ""},
             {51616, std::string(skin) == "skin.estuary" ? "Connection interrupted" : "Other",
              ""}});
  WritePo(skins / "skin.estuary" / "language" / XX / "strings.po", {{31000, "Home", "L-Home"}});
  WritePo(skins / "skin.other" / "language" / XX / "strings.po",
          {{31000, "Home", "L-Home"}, {51616, "Other", "Other's 51616"}});

  // 1. Kodi as it is: no file of the build
  {
    CLocalizeStrings strings;
    Check(strings.Load(langs.string() + "/", XX), "the language loads without files of the build");
    Same(strings.Get(100), "L-Alpha", "without files: the add-on's translation");
    Same(strings.Get(101), "Beta", "without files: English where the add-on has none");
    Same(strings.Get(103), "Delta", "without files: English where the add-on's English changed");
    Same(strings.Get(105), "Zeta", "without files: English where the add-on's is empty");
    Check(!InfoSays("translations of the build"), "without files: nothing said of them");
  }

  // 2. the translations of the build for the core
  WritePo(overlay / XX / "strings.po",
          {{100, "Alpha", "O-Alpha"},
           {101, "Beta", "O-Beta"},
           {102, "Gamma, as the build said it before", "O-Gamma-before"},
           {103, "Delta", "O-Delta"},
           {105, "Zeta", "O-Zeta"},
           {106, "Eta", ""},
           {999, "Ghost", "O-Ghost"},
           {59888, "Connection interrupted", "O-Core-Connection"}});
  {
    g_hostInfo.clear();
    CLocalizeStrings strings;
    Check(strings.Load(langs.string() + "/", XX), "the language loads with files of the build");
    Same(strings.Get(100), "L-Alpha", "the add-on's current translation is kept");
    Same(strings.Get(101), "O-Beta", "the build's fills one the add-on lacks");
    Same(strings.Get(102), "Gamma, as the build says it now",
         "the build's made from another English text is left out");
    Same(strings.Get(103), "O-Delta", "the build's replaces one made from an English text that changed");
    Same(strings.Get(104), "Epsilon", "English where neither has a current one");
    Same(strings.Get(105), "O-Zeta", "the build's fills one the add-on left empty");
    Same(strings.Get(106), "Eta", "an empty translation of the build is not taken");
    Same(strings.Get(107), "Theta", "English where neither has one");
    Same(strings.Get(999), "", "a string the build does not have stays out");
    Check(InfoSays("4 of the 7 translations of the build were used"),
          "the log says how many were used: " +
              (g_hostInfo.empty() ? std::string("nothing") : g_hostInfo.back()));
  }

  // 3. English takes nothing from them, even with a file for it
  WritePo(overlay / "resource.language.en_gb" / "strings.po", {{101, "Beta", "O-English"}});
  {
    CLocalizeStrings strings;
    Check(strings.Load(langs.string() + "/", "resource.language.en_gb"), "English loads");
    Same(strings.Get(101), "Beta", "English takes nothing from the files of the build");
  }

  // 4. a language without its add-on still gets them, over English
  WritePo(overlay / "resource.language.zz_zz" / "strings.po",
          {{101, "Beta", "Z-Beta"}, {103, "Delta, before", "Z-Delta-before"}});
  {
    CLocalizeStrings strings;
    Check(strings.Load(langs.string() + "/", "resource.language.zz_zz"),
          "a language without its add-on loads (English)");
    Same(strings.Get(101), "Z-Beta", "without its add-on: the build's translation");
    Same(strings.Get(103), "Delta", "without its add-on: not one made from another English text");
    Same(strings.Get(100), "Alpha", "without its add-on: English");
  }

  // 5. the strings of an add-on take only the file with its id
  WritePo(overlay / XX / "skin.estuary.po",
          {{31000, "Home", "O-Home"},
           {31001, "Videos", "O-Videos"},
           {51616, "Connection interrupted", "O-Estuary-Connection"}});
  auto& strings = g_resources.GetLocalizeStrings();
  strings.Load(langs.string() + "/", XX);
  for (const char* skin : {"skin.estuary", "skin.other"})
    Check(strings.LoadAddonStrings((skins / skin / "language").string() + "/", XX, skin),
          std::string("the strings of ") + skin + " load");
  Same(strings.GetAddonString("skin.estuary", 31000), "L-Home",
       "Estuary: the add-on's own translation is kept");
  Same(strings.GetAddonString("skin.estuary", 51616), "O-Estuary-Connection",
       "Estuary: the build's fills one it lacks");
  Same(strings.GetAddonString("skin.estuary", 31001), "O-Videos",
       "Estuary: the build's fills one of Kodi's own strings of Estuary");
  Same(strings.GetAddonString("skin.other", 51616), "Other's 51616",
       "another skin: its own translation of that number");
  Same(strings.GetAddonString("skin.other", 31001), "Videos",
       "another skin takes nothing of Estuary's file, even with the same English");
  Same(strings.GetAddonString("skin.other", 31000), "L-Home", "another skin: its own translation");

  // 6. the strings of Hades: Estuary's, whatever the skin
  for (const char* skin : {"skin.estuary", "skin.other"})
  {
    g_gui.m_skin = std::make_shared<ADDON::CSkinInfo>(skin);
    Same(CGUIUtils::GetHadesString(59888, 51616), "O-Estuary-Connection",
         std::string("a string of Hades with ") + skin + " as the skin: Estuary's");
    Same(CGUIUtils::GetHadesString(59889, 51700), "Nothing received",
         std::string("a string of Hades that Estuary lacks, with ") + skin + ": the core's");
  }
  g_withGui = false;
  Same(CGUIUtils::GetHadesString(59888, 51616), "O-Estuary-Connection",
       "a string of Hades before the GUI exists: Estuary's");
  g_withGui = true;

  if (g_failed)
    std::cout << "NOT ALL PASSED: " << g_failed << " of " << g_checks << " failed\n";
  else
    std::cout << "ALL PASSED: " << g_checks << " of " << g_checks << "\n";
  std::filesystem::remove_all(root);
  return g_failed ? 1 : 0;
}
