// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What GUIFontTTF.cpp and GUIFontCache.cpp use of the rest of Kodi, so that the two real files can be compiled and run on
// the build host (emojifont_test.cpp): the tree under test is special://xbmc, there is no special://home, a texture is
// memory, and every font file that is opened is written down.
#pragma once

#include "utils/ColorUtils.h"
#include "utils/Geometry.h"
#include "utils/GlobalsHandling.h"
#include "utils/TransformMatrix.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

enum
{
  LOGDEBUG,
  LOGINFO,
  LOGWARNING,
  LOGERROR
};
struct CLog
{
  template<typename... Args>
  static void Log(int, Args&&...)
  {
  }
  template<typename... Args>
  static void LogF(int, Args&&...)
  {
  }
};

inline std::string g_tree; // special://xbmc
inline std::string g_hidden; // a file of the tree that is not there for this run
inline std::vector<std::string> g_opened; // the font files opened, in order

struct CSpecialProtocol
{
  static std::string Real(const std::string& path)
  {
    const std::string xbmc = "special://xbmc/";
    if (path.starts_with(xbmc))
      return g_tree + "/" + path.substr(xbmc.size());
    return path.starts_with("special://") ? "/nonexistent" : path;
  }
  // (asked for a font when it is opened, and only then)
  static std::string TranslatePath(const std::string& path)
  {
    g_opened.push_back(path);
    return Real(path);
  }
};

class CURL
{
public:
  explicit CURL(std::string path) : m_path(std::move(path)) {}
  const std::string& GetFileName() const { return m_path; }
  std::string GetProtocol() const { return {}; }

private:
  std::string m_path;
};

class CFileItem
{
public:
  explicit CFileItem(std::string path) : m_path(std::move(path)) {}
  bool IsFolder() const { return false; }
  const std::string& GetPath() const { return m_path; }

private:
  std::string m_path;
};

class CFileItemList
{
public:
  int Size() const { return static_cast<int>(m_items.size()); }
  std::shared_ptr<CFileItem> operator[](int i) const { return m_items[i]; }
  std::vector<std::shared_ptr<CFileItem>> m_items;
};

namespace XFILE
{
enum
{
  DIR_FLAG_NO_FILE_DIRS = 1
};
class CFile
{
public:
  static bool Exists(const std::string& path)
  {
    return (g_hidden.empty() || path.find(g_hidden) == std::string::npos) &&
           std::filesystem::exists(CSpecialProtocol::Real(path));
  }
  long LoadFile(const CURL&, std::vector<uint8_t>&) { return 0; }
};
class CDirectory
{
public:
  static bool Exists(const std::string& path) { return std::filesystem::is_directory(CSpecialProtocol::Real(path)); }
  static bool GetDirectory(const std::string& path, CFileItemList& items, const std::string&, int)
  {
    for (const auto& entry : std::filesystem::directory_iterator(CSpecialProtocol::Real(path)))
      if (entry.path().extension() == ".ttf" || entry.path().extension() == ".otf")
        items.m_items.push_back(std::make_shared<CFileItem>(path + entry.path().filename().string()));
    return true;
  }
};
} // namespace XFILE

enum XB_FMT
{
  XB_FMT_A8,
  XB_FMT_RGBA8
};

class CTexture
{
public:
  CTexture(unsigned int width, unsigned int height, XB_FMT format)
    : m_width(width), m_height(height), m_format(format), m_pixels(size_t{width} * height * (format == XB_FMT_A8 ? 1 : 4))
  {
  }
  static uint32_t PadPow2(uint32_t x)
  {
    uint32_t p = 1;
    while (p < x)
      p *= 2;
    return p;
  }
  unsigned char* GetPixels() { return m_pixels.data(); }
  uint32_t GetPitch() const { return m_width * (m_format == XB_FMT_A8 ? 1 : 4); }
  uint32_t GetRows() const { return m_height; }
  uint32_t GetWidth() const { return m_width; }
  uint32_t GetHeight() const { return m_height; }
  size_t Size() const { return m_pixels.size(); }

private:
  uint32_t m_width, m_height;
  XB_FMT m_format;
  std::vector<unsigned char> m_pixels;
};

class CRenderSystemBase
{
public:
  unsigned int GetMaxTextureSize() const { return 16384; }
};
inline CRenderSystemBase g_renderSystem;

struct CServiceBroker
{
  static CRenderSystemBase* GetRenderSystem() { return &g_renderSystem; }
};

class CGraphicContext
{
public:
  const TransformMatrix& GetGUIMatrix() const { return m_matrix; }
  float GetGUIScaleX() const { return 1.0f; }
  float GetGUIScaleY() const { return 1.0f; }
  CRect GetClipRegion() const { return CRect(0, 0, 3840, 2160); }

private:
  TransformMatrix m_matrix;
};

class CGUIFontTTF;
class GUIFontManager
{
public:
  void FreeFontFile(CGUIFontTTF*) {}
};
XBMC_GLOBAL_REF(GUIFontManager, g_fontManager);
#define g_fontManager XBMC_GLOBAL_USE(GUIFontManager)

namespace KODI::UTILS::GL
{
enum class ColorChannel
{
  A,
  R,
  G,
  B,
};
inline uint8_t GetChannelFromARGB(ColorChannel channel, uint32_t argb)
{
  constexpr int SHIFT[] = {24, 16, 8, 0};
  return static_cast<uint8_t>(argb >> SHIFT[static_cast<int>(channel)]);
}
} // namespace KODI::UTILS::GL
