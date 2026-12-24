/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * What Kodi's readers of subtitles ask of the rest of Kodi, no more than they need to be built alone
 * (subtitles_test.cpp): every header of the list in ../run-hades-web.sh (SUBTITLES) is this one. */
#pragma once

#include "utils/ColorUtils.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <strings.h>

enum { LOGDEBUG, LOGINFO, LOGWARNING, LOGERROR, LOGFATAL, LOGNONE };
struct CLog
{
  template<typename... A> static void Log(int, std::string_view, const A&...) {}
  template<typename... A> static void LogF(int, std::string_view, const A&...) {}
};

struct StringUtils
{
  static std::string ToLower(std::string_view s)
  {
    std::string lower(s);
    ToLower(lower);
    return lower;
  }
  static void ToLower(std::string& s)
  {
    std::ranges::transform(s, s.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  }
  static int CompareNoCase(std::string_view a, std::string_view b, size_t n = 0)
  {
    const std::string x(n ? a.substr(0, n) : a), y(n ? b.substr(0, n) : b);
    return strcasecmp(x.c_str(), y.c_str());
  }
  static bool EqualsNoCase(std::string_view a, std::string_view b) { return !CompareNoCase(a, b); }
  static bool StartsWith(std::string_view a, std::string_view b) { return a.starts_with(b); }
  static int asciixdigitvalue(char c)
  {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
  }
  static std::string& Trim(std::string& s)
  {
    s.erase(s.find_last_not_of(" \t\r\n\v\f") + 1);
    s.erase(0, s.find_first_not_of(" \t\r\n\v\f"));
    return s;
  }
  static std::vector<std::string> Split(const std::string& s, std::string_view by)
  {
    std::vector<std::string> parts;
    if (s.empty())
      return parts;
    size_t from = 0;
    for (size_t at; (at = s.find(by, from)) != s.npos; from = at + by.size())
      parts.push_back(s.substr(from, at - from));
    parts.push_back(s.substr(from));
    return parts;
  }
  static std::vector<std::string> Split(const std::string& s, char by) { return Split(s, std::string_view(&by, 1)); }
  template<typename T>
  static int ReplaceIn(T& s, const T& from, const T& to)
  {
    if (from.empty())
      return 0;
    int n = 0;
    for (size_t at = 0; (at = s.find(from, at)) != s.npos; at += to.size(), ++n)
      s.replace(at, from.size(), to);
    return n;
  }
  static int Replace(std::string& s, const std::string& from, const std::string& to) { return ReplaceIn(s, from, to); }
  static int Replace(std::wstring& s, const std::wstring& from, const std::wstring& to) { return ReplaceIn(s, from, to); }
  template<typename... A>
  static std::string Format(std::string_view f, A... a) { return std::vformat(f, std::make_format_args(a...)); }
  template<typename... A>
  static std::wstring Format(std::wstring_view f, A... a) { return std::vformat(f, std::make_wformat_args(a...)); }
};
struct URIUtils
{
  static std::string GetFileName(const std::string& path) { return path.substr(path.rfind('/') + 1); }
};

// (as iconv does it for Kodi: what is not UTF-8 gives nothing)
struct CCharsetConverter
{
  static bool utf8ToW(const std::string& in, std::wstring& out, bool = true, bool = false, bool = false);
  static bool wToUTF8(const std::wstring& in, std::string& out, bool = false);
  static bool utf8IsRTLBidiDirection(const std::string& text) { return text.find("\xD7") != text.npos; }
};
inline CCharsetConverter g_charsetConverter;

struct CSpecialProtocol
{
  static std::string TranslatePathConvertCase(const std::string& path) { return path; }
};
class CGUIColorManager
{
public:
  bool LoadColorsListFromXML(const std::string&, std::vector<std::pair<std::string, KODI::UTILS::COLOR::ColorInfo>>& colors, bool)
  {
    colors.emplace_back("orange", KODI::UTILS::COLOR::MakeColorInfo(0xFFFFA500u));
    return true;
  }
};

namespace KODI::SUBTITLES
{
enum class OverrideStyles { DISABLED = 0, POSITIONS, STYLES, STYLES_POSITIONS };
struct CSubtitlesSettings
{
  OverrideStyles GetOverrideStyles() const { return OverrideStyles::DISABLED; }
};
} // namespace KODI::SUBTITLES
struct CSettingsComponent
{
  std::shared_ptr<KODI::SUBTITLES::CSubtitlesSettings> GetSubtitlesSettings() { return std::make_shared<KODI::SUBTITLES::CSubtitlesSettings>(); }
};
struct CServiceBroker
{
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent() { return std::make_shared<CSettingsComponent>(); }
};

class CDVDStreamInfo
{
public:
  int fpsrate{24000}, fpsscale{1001};
};
class CDVDInputStream;
class CDVDSubtitlesLibass
{
};
class CDVDOverlay
{
public:
  virtual ~CDVDOverlay() = default;
  virtual std::shared_ptr<CDVDOverlay> Clone() { return std::make_shared<CDVDOverlay>(*this); }
  void SetForcedMargins(bool) {}
  double iPTSStartTime{0}, iPTSStopTime{0};
};
