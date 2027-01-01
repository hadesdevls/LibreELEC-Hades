/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Kodi's CLangInfo without any language add-on
 */
#pragma once

#include "utils/LangCodeExpander.h"

#include <locale>
#include <map>
#include <set>
#include <string>

struct CLangInfo
{
  std::string ConvertEnglishNameToAddonLocale(const std::string&) const { return {}; }
  std::string GetEnglishLanguageName(const std::string&) const { return {}; }
  std::string GetLanguageAs(CLangCodeExpander::LANGFORMATS, bool) const { return {}; }
  void GetAddonsLanguageCodes(std::map<std::string, std::string>&) const {}
  bool UseLocaleCollation() const { return false; }
  const std::locale& GetSystemLocale() const { return m_locale; }
  const std::locale& GetOriginalLocale() const { return m_locale; }
  std::locale m_locale = std::locale::classic();
};
inline CLangInfo g_langInfo;
