// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What the wrapping of GUITextLayout.cpp uses from the rest of Kodi, for linebreak_test.cpp: the letters of a text,
// a font whose letters at U+1100 and above are two wide and the others one, and a log that writes nothing.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <span>
#include <vector>

#define XBMC_FORCE_INLINE

typedef uint64_t character_t;
typedef std::vector<character_t> vecText;

class CGUIString
{
public:
  typedef vecText::const_iterator iString;
  CGUIString(iString start, iString end, bool carriageReturn);
  vecText m_text;
  bool m_carriageReturn;
};

class CGUIFont
{
public:
  static float Width(character_t letter) { return (letter & 0xffffffff) >= 0x1100 ? 2.0f : 1.0f; }
  float GetTextWidth(std::span<const character_t> text)
  {
    float width = 0;
    for (character_t letter : text)
      width += Width(letter);
    return width;
  }
  size_t GetFittingLength(std::span<const character_t> text, float maxWidth)
  {
    float width = 0;
    size_t count = 0;
    for (character_t letter : text)
    {
      width += Width(letter);
      if (width > maxWidth)
        break;
      ++count;
    }
    return count;
  }
  float GetLineHeight() const { return 10.0f; }
};

enum
{
  LOGWARNING = 2
};
struct CLog
{
  template<typename... Args>
  static void LogF(int, Args&&...)
  {
  }
};
