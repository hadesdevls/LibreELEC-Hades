// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the loader of the GUI's large images: a texture is the name of the file it was loaded from and the
// size asked for; the test loads it (LoadFromFile(), its hook)
#include "guilib/AspectRatio.h"

#include <functional>
#include <memory>
#include <string>
class CTexture
{
public:
  CTexture(std::string from, unsigned int width, unsigned int height)
    : m_from(std::move(from)), m_width(width), m_height(height)
  {
  }
  static std::function<std::unique_ptr<CTexture>(const std::string&, unsigned int, unsigned int)>& Loader()
  {
    static std::function<std::unique_ptr<CTexture>(const std::string&, unsigned int, unsigned int)> loader;
    return loader;
  }
  static std::unique_ptr<CTexture> LoadFromFile(const std::string& path,
                                                unsigned int idealWidth = 0,
                                                unsigned int idealHeight = 0,
                                                CAspectRatio::AspectRatio = CAspectRatio::CENTER)
  {
    return Loader()(path, idealWidth, idealHeight);
  }
  void LoadToGPUAsync() {}
  unsigned int GetWidth() const { return m_width; }
  unsigned int GetHeight() const { return m_height; }
  unsigned int GetOriginalWidth() const { return m_width; }
  const std::string& From() const { return m_from; }

private:
  std::string m_from;
  unsigned int m_width;
  unsigned int m_height;
};
