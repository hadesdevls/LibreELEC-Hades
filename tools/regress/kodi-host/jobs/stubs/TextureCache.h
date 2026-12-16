// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the loader of the GUI's large images: the texture cache, each call a hook of the test
#include "guilib/AspectRatio.h"
#include "guilib/Texture.h"

#include <functional>
#include <memory>
#include <string>
struct CTextureDetails;
class CTextureCache
{
public:
  std::function<std::string(const std::string& url, bool& needsRecaching)> check;
  std::function<void(const std::string& url)> background;
  std::function<std::string(const std::string& url, std::unique_ptr<CTexture>* texture, unsigned int, unsigned int)>
      cache;
  std::string CheckCachedImage(const std::string& url, bool& needsRecaching) { return check(url, needsRecaching); }
  void BackgroundCacheImage(const std::string& url, const std::string& = "") { background(url); }
  std::string CacheImage(const std::string& image,
                         std::unique_ptr<CTexture>* texture,
                         CTextureDetails*,
                         unsigned int idealWidth,
                         unsigned int idealHeight,
                         CAspectRatio::AspectRatio)
  {
    return cache(image, texture, idealWidth, idealHeight);
  }
};
