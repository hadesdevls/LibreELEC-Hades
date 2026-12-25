// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Stand-in for xbmc/imagefiles/ImageFileURL.h: the kind of an image that is made out of another file,
// "image://<kind>@<file>/", as largetexture_test.cpp writes them
#pragma once
#include <string>
namespace IMAGE_FILES
{
class CImageFileURL
{
public:
  explicit CImageFileURL(const std::string& path)
  {
    const size_t at = path.find('@');
    if (path.rfind("image://", 0) == 0 && at != std::string::npos)
      m_type = path.substr(8, at - 8);
  }
  const std::string& GetSpecialType() const { return m_type; }

private:
  std::string m_type;
};
} // namespace IMAGE_FILES
