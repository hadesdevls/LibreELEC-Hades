/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  What the interface calls the language of a film's sound and subtitles
 *  (system/language-names, CLocalizeStrings::GetLanguageName(), CGUIInfoUtils::LanguageName() and
 *  FormatLanguage(), CLangInfo::AddLanguages()), with Kodi's own LocalizeStrings.cpp,
 *  GUIInfoUtils.cpp and the function of LangInfo.cpp, on the names of the tree:
 *  - a code, a tag or an English name is said in the language of the interface, and in English with
 *    the interface in English, or where that language has no name for it, or no file;
 *  - a variety by its own name, or by that of its language and the rest of its tag;
 *  - what names no language is left as it is, and a name that the user gave goes before any;
 *  - another language of the interface changes them all;
 *  - the lists of the settings say those names in their order, keep the English ones as what is
 *    stored, and tell two of the same name apart.
 *  Usage: t <work folder> <system/language-names of the tree>. Prints "FAIL: ..." for each check
 *  that fails and a last line "ALL PASSED: <n> of <n>" or "NOT ALL PASSED: <k> of <n> failed".
 */

#include "ServiceBroker.h"
#include "guilib/guiinfo/GUIInfoUtils.h"
#include "resources/LocalizeStrings.h"
#include "utils/LangCodeExpander.h"
#include "utils/LanguageTag.h"
#include "utils/StreamUtils.h"
#include "utils/StringUtils.h"

#include <iostream>
#include <map>
#include <optional>

using KODI::GUILIB::GUIINFO::CGUIInfoUtils;
using KODI::UTILS::CLanguageTag;

std::string g_hostXbmc;
std::vector<std::string> g_hostInfo;

namespace
{
CResourcesComponent g_resources;
int g_checks = 0;
int g_failed = 0;
//! <languagecodes> of advancedsettings.xml
std::map<std::string, std::string> g_ofTheUser;
//! some of what Kodi knows of languages: the tag, its other codes and its English name
struct Known
{
  std::string tag, codes, english;
};
const std::vector<Known> KNOWN = {
    {"en", "eng", "English"},   {"es", "spa", "Spanish"},           {"de", "ger deu", "German"},
    {"ar", "ara", "Arabic"},    {"ca", "cat", "Catalan"},           {"zu", "zul", "Zulu"},
    {"zh", "chi zho", "Chinese"}, {"es-419", "", "Spanish (Latin America)"},
    {"de-LU", "", "German (Luxembourg)"}, {"zh-Hant-SG", "", "Chinese (Traditional, Singapore)"},
    {"xx-one", "", "One"},      {"xx-two", "", "Two"},              {"und", "", "Undetermined"},
    {"mis", "", "Uncoded languages"},
};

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
} // namespace

CResourcesComponent& CServiceBroker::GetResourcesComponent()
{
  return g_resources;
}
CGUIComponent* CServiceBroker::GetGUI()
{
  return nullptr;
}
std::string StreamUtils::GetLayout(unsigned int, uint64_t)
{
  return {};
}

// ---- of Kodi's languages, the least that this asks of them
bool CLangCodeExpander::LookupUserCode(const std::string& desc, std::string& userCode)
{
  for (const auto& [code, name] : g_ofTheUser)
  {
    if (StringUtils::EqualsNoCase(desc, code) || StringUtils::EqualsNoCase(desc, name))
    {
      userCode = code;
      return true;
    }
  }
  return false;
}
std::vector<std::string> CLangCodeExpander::GetLanguageNames(LANGFORMATS, LANG_LIST)
{
  return {"Arabic", "Catalan", "English", "German", "One", "Spanish", "Two", "Zulu"};
}
CLanguageTag CLanguageTag::Parse(const std::string& text)
{
  if (std::string code; CLangCodeExpander::LookupUserCode(text, code))
    return CLanguageTag(code);
  for (const auto& known : KNOWN)
  {
    if (StringUtils::EqualsNoCase(text, known.tag) || StringUtils::EqualsNoCase(text, known.english) ||
        (text.size() == 3 && known.codes.find(text) != std::string::npos))
      return CLanguageTag(known.tag);
  }
  return CLanguageTag(text);
}
std::string CLanguageTag::WithoutExtlangPrefix() const
{
  // (what lang-tags looks at with the function of the tree)
  return m_tag == "zh-yue" ? "yue" : m_tag;
}
std::string CLanguageTag::GetEnglishName() const
{
  if (const auto own = g_ofTheUser.find(m_tag); own != g_ofTheUser.end())
    return own->second;
  for (const auto& known : KNOWN)
  {
    if (known.tag == m_tag)
      return known.english;
  }
  return {};
}

// ---- the lists of the settings: the function of LangInfo.cpp, as names_list.py takes it out
struct StringSettingOption
{
  StringSettingOption(const std::string& l, const std::string& v) : label(l), value(v) {}
  std::string label, value;
};
struct
{
  // (the first letter of each, with its accent apart: all that the order of this test needs)
  void utf8ToW(const std::string& text, std::wstring& wide, bool) const
  {
    wide.clear();
    for (size_t i = 0; i < text.size(); i++)
    {
      const auto c = static_cast<unsigned char>(text[i]);
      if (c < 0x80)
        wide += static_cast<wchar_t>(std::tolower(c));
      else if (c == 0xC3 && ++i < text.size())
        wide += std::wstring(L"a").front(); // Á and á
    }
  }
} g_charsetConverter;
struct CLangInfo
{
  static void AddLanguages(std::vector<StringSettingOption>& list);
};
#include "names_list.inc"

int main(int argc, char** argv)
{
  if (argc < 3)
  {
    std::cerr << "usage: t <work folder> <system/language-names>\n";
    return 2;
  }
  const std::filesystem::path root = std::filesystem::absolute(argv[1]);
  std::filesystem::remove_all(root);
  g_hostXbmc = (root / "xbmc").string();
  const std::filesystem::path langs = root / "langs";
  const std::filesystem::path names = root / "xbmc" / "system" / "language-names";
  std::filesystem::create_directories(names.parent_path());
  std::filesystem::copy(argv[2], names);
  const auto words = [&langs](const std::string& language, const std::string& unknown)
  {
    std::filesystem::create_directories(langs / language);
    std::ofstream(langs / language / "strings.po")
        << "msgid \"\"\nmsgstr \"\"\n\nmsgctxt \"#13205\"\nmsgid \"Unknown\"\nmsgstr \"" << unknown
        << "\"\n\n";
  };
  words("resource.language.en_gb", "");
  words("resource.language.es_es", "Desconocido");
  words("resource.language.de_de", "Unbekannt");
  words("resource.language.szl", "Niyznany");
  words("resource.language.xx_yy", "Xunknown");
  auto& strings = g_resources.GetLocalizeStrings();
  const auto in = [&](const std::string& language)
  { Check(strings.Load(langs.string() + "/", language), language + " loads"); };
  const auto said = [](const std::string& text, const std::string& want)
  { Same(CGUIInfoUtils::LanguageName(text), want, "\"" + text + "\""); };
  const auto format = [](const std::string& tag)
  { return CGUIInfoUtils::FormatLanguage(CLanguageTag::Parse(tag)); };

  // before any language is loaded
  said("eng", "English");

  in("resource.language.en_gb");
  Same(strings.GetLanguageName("es"), "", "in English: Kodi's own names");
  said("spa", "Spanish");
  Same(format("und"), "Undetermined", "in English, a track that says no language");

  in("resource.language.es_es");
  said("eng", "Inglés");
  said("en", "Inglés");
  said("English", "Inglés");
  said("ger", "Alemán");
  said("deu", "Alemán");
  said("es-419", "Español latinoamericano");
  said("de-LU", "Alemán (LU)");
  said("zh-Hant-SG", "Chino tradicional (SG)");
  said("zh-yue", "Cantonés");
  Same(format("zh-yue"), "Cantonés", "a language that is a kind of another, by its own name");
  said("mis", "Uncoded languages");
  said("English Dub", "English Dub");
  said("", "");
  Same(strings.GetLanguageName("ZH-hant"), "Chino tradicional", "a tag in any case");
  Same(strings.GetLanguageName("-"), "", "a tag that is none");
  Same(strings.GetLanguageName(""), "", "no tag");
  Same(format("eng"), "Inglés", "the track that plays");
  Same(format("und"), "Lengua desconocida", "a track that says no language");
  Same(format("English Dub"), "Desconocido", "a track whose language has no name");
  g_ofTheUser = {{"en", "La de Londres"}, {"qaa", "La de casa"}};
  said("eng", "La de Londres");
  said("qaa", "La de casa");
  Same(format("en"), "La de Londres", "the name that the user gave, for the track that plays");
  g_ofTheUser.clear();

  std::vector<StringSettingOption> list{{"Idioma original", "original"}};
  CLangInfo::AddLanguages(list);
  std::string rows;
  for (const auto& [label, value] : list)
    rows += label + "=" + value + ";";
  Same(rows,
       "Idioma original=original;Alemán=German;Árabe=Arabic;Catalán=Catalan;Español=Spanish;"
       "Inglés=English;One=One;Two=Two;Zulú=Zulu;",
       "the list of the settings");

  in("resource.language.de_de");
  said("eng", "Englisch");
  in("resource.language.szl");
  said("eng", "English");
  in("Resource.Language.ES_es");
  said("eng", "Inglés");

  // a file that is not as it should be: what of it is a name is taken
  std::ofstream(names / "resource.language.xx_yy.txt", std::ios::binary)
      << "en\tXenglish\nen\tAgain\n\nxx-ONE\tXsame\nxx-two\tXsame\nno tab\n\tno tag\nes\t\nde\tXgerman\nzh\tXchinese";
  in("resource.language.xx_yy");
  said("en", "Xenglish");
  said("es", "Spanish");
  said("de", "Xgerman");
  said("zh-yue", "Xchinese (yue)");
  list.clear();
  CLangInfo::AddLanguages(list);
  rows.clear();
  for (const auto& [label, value] : list)
    rows += label.starts_with("Xsame") ? label + "=" + value + ";" : "";
  Same(rows, "Xsame (One)=One;Xsame (Two)=Two;", "two that are called the same");

  if (g_failed)
    std::cout << "NOT ALL PASSED: " << g_failed << " of " << g_checks << " failed\n";
  else
    std::cout << "ALL PASSED: " << g_checks << " of " << g_checks << "\n";
  std::filesystem::remove_all(root);
  return g_failed ? 1 : 0;
}
