// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the loader of the GUI's large images: the texture array it hands over, and the texture manager's path
// of an image (the image's own)
#include <memory>
#include <string>
#include <vector>
class CTexture;
class CTextureArray
{
public:
  void Set(std::shared_ptr<CTexture> texture, int width, int height)
  {
    m_textures.assign(1, std::move(texture));
    m_width = width;
    m_height = height;
  }
  void Free() { m_textures.clear(); }
  unsigned int size() const { return static_cast<unsigned int>(m_textures.size()); }
  std::vector<std::shared_ptr<CTexture>> m_textures;
  int m_width = 0;
  int m_height = 0;
};
class CGUITextureManager
{
public:
  std::string GetTexturePath(const std::string& path) const { return path; }
};
