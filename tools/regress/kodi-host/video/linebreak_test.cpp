// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// linebreak_test <ref.txt>: a line of the GUI in Chinese or Japanese wraps between its letters (UAX #14), the code
// of Kodi as it is (wrap_pieces.h, from GUITextLayout.cpp and xbmc/guilib/TextLineBreak.h):
// - the table of TextLineBreak.h is that of the Unicode database of the distribution's Perl (ref.txt, written by
//   linebreak_table.pl ref), code point by code point, and no letter outside its blocks has a flag;
// - pairs: between two letters of CJK a line may break, not before a closing mark, small kana or the prolonged
//   sound mark, not after an opening mark; Latin and Korean, never;
// - WrapText: Japanese, Chinese with a word of Latin inside, a closing mark kept on the line before, an opening one
//   on the line after, a run without a break still cut by its width, spaces dropped at the end of a line as before;
// - a text with no letter of CJK (Latin, punctuation, Korean, Thai, a smiley of the BMP...) wraps where it did
//   before: NextWrapPosition() finds its spaces and nothing else, from every position of 20000 random texts;
// - in 20000 random texts that mix them, no letter is lost or repeated and no line is wider than the width, unless
//   it has a single letter;
// - a line with no letter written from right to left is measured as stored, never through VisualText(); a line with
//   Hebrew is measured through it, and with this font, as wide in either order, wraps where the same line with Latin
//   letters in place of the Hebrew ones does (the most letters that fit, found by halving);
// - Thai, which has no spaces between its words: a line longer than the width ends where a syllable begins with one of
//   the five leading vowels, if that fills half of it; without one, a vowel or a tone stays with its letter.
#include "wrap_pieces.h"

#include <cstdio>
#include <fstream>
#include <random>
#include <set>
#include <string>

using namespace KODI::GUILIB::LINE_BREAK;

namespace
{
int g_failed = 0;
int g_checks = 0;
int g_visualCalls = 0;

void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

std::string Utf8(const std::u32string& text)
{
  std::string out;
  for (char32_t c : text)
  {
    if (c < 0x80)
      out += static_cast<char>(c);
    else if (c < 0x800)
    {
      out += static_cast<char>(0xC0 | (c >> 6));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
    else if (c >= 0x10000)
    {
      out += static_cast<char>(0xF0 | (c >> 18));
      out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
    else
    {
      out += static_cast<char>(0xE0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return out;
}

// the letters with a colour, as the GUI keeps them (bits 32 and above)
vecText Text(const std::u32string& text)
{
  vecText out;
  for (char32_t c : text)
    out.push_back(static_cast<character_t>(c) | (character_t{3} << 32));
  return out;
}

std::vector<std::u32string> Wrap(const std::u32string& text, float width)
{
  CGUIFont font;
  CGUITextLayout layout(&font);
  layout.WrapText(Text(text), width);
  std::vector<std::u32string> lines;
  for (const CGUIString& line : layout.m_lines)
  {
    std::u32string letters;
    for (character_t c : line.m_text)
      letters += static_cast<char32_t>(c & 0xffffffff);
    lines.push_back(letters);
  }
  return lines;
}

std::string Shown(const std::vector<std::u32string>& lines)
{
  std::string out;
  for (const auto& line : lines)
    out += "[" + Utf8(line) + "]";
  return out;
}

void Expect(const char* what, const std::u32string& text, float width, const std::vector<std::u32string>& want)
{
  const auto got = Wrap(text, width);
  Check(got == want, std::string(what) + ": " + Shown(got) + ", wanted " + Shown(want));
}

void Pair(char32_t before, char32_t after, bool want)
{
  char name[64];
  std::snprintf(name, sizeof(name), "U+%04X U+%04X: %s", unsigned(before), unsigned(after),
                want ? "a break" : "no break");
  Check(CanBreakBetween(before, after) == want, name);
}
} // namespace

// the bidi algorithm of Kodi (BidiFlip, with FriBidi) is not in the test: in its place, the line in reverse, which is
// what it does with a run of Hebrew, and the number of calls
vecText CGUITextLayout::VisualText(std::span<const character_t> text, bool)
{
  ++g_visualCalls;
  return vecText(text.rbegin(), text.rend());
}

int main(int argc, char** argv)
{
  if (argc != 2)
  {
    std::printf("usage: linebreak_test <ref.txt>\n");
    return 2;
  }

  // the table, code point by code point
  {
    bool sorted = true;
    for (size_t i = 0; i < std::size(RANGES); ++i)
      sorted = sorted && RANGES[i].first <= RANGES[i].last &&
               (i + 1 == std::size(RANGES) || RANGES[i].last < RANGES[i + 1].first) && RANGES[i].flags != 0;
    Check(sorted, "the ranges are in order, apart, and each has a flag");
    std::ifstream ref(argv[1]);
    std::set<unsigned> covered;
    unsigned cp = 0;
    unsigned flags = 0;
    size_t differ = 0;
    while (ref >> std::hex >> cp >> std::dec >> flags)
    {
      covered.insert(cp);
      if (FlagsOf(static_cast<char32_t>(cp)) != flags && ++differ <= 5)
        std::printf("U+%04X: %u in the header, %u in the Unicode database\n", cp,
                    unsigned(FlagsOf(static_cast<char32_t>(cp))), flags);
    }
    Check(covered.size() > 160000 && differ == 0,
          "the table is the Unicode database's for " + std::to_string(covered.size()) + " code points (" +
              std::to_string(differ) + " differ)");
    size_t outside = 0;
    size_t cjkLow = 0;
    for (unsigned c = 0; c <= 0x10FFFF; ++c)
    {
      const uint8_t f{FlagsOf(static_cast<char32_t>(c))};
      outside += !covered.count(c) && f;
      cjkLow += c < 0x2E80 && (f & kCjk);
    }
    Check(outside == 0, "no letter outside the blocks has a flag (" + std::to_string(outside) + ")");
    Check(cjkLow == 0, "no letter of CJK before U+2E80, as CanBreakBetween() takes it (" + std::to_string(cjkLow) +
                           ")");
  }

  // pairs
  Pair(U'あ', U'い', true);
  Pair(U'う', U'。', false); // U+3002 ideographic full stop: CL
  Pair(U'。', U'え', true);
  Pair(U'字', U'、', false);
  Pair(U'い', U'「', true);
  Pair(U'「', U'う', false); // OP
  Pair(U'え', U'」', false);
  Pair(U'」', U'お', true);
  Pair(U'コ', U'ー', false); // U+30FC prolonged sound mark: CJ, strict as UAX #14 resolves it
  Pair(U'あ', U'っ', false); // small tsu: CJ
  Pair(U'字', U'々', false); // NS
  Pair(U'字', U'！', false); // U+FF01: EX
  Pair(U'（', U'字', false); // U+FF08: OP
  Pair(U'字', U'）', false);
  Pair(U'用', U'K', true);
  Pair(U'i', U'看', true);
  Pair(U'(', U'字', false);
  Pair(U'字', U')', false);
  Pair(U'字', U',', false);
  Pair(U'字', U'%', false);
  Pair(U'$', U'字', false);
  Pair(U'"', U'字', false);
  Pair(U'字', U'"', false);
  Pair(U'字', U'゙', false); // combining voiced sound mark
  Pair(U'字', U'　', false); // ideographic space: BA
  Pair(U'　', U'字', true);
  Pair(U'字', U'️', false); // variation selector
  Pair(U'한', U'국', false);     // Hangul syllables: Korean wraps at its spaces
  Pair(U'한', U'國', true);
  Pair(U'國', U'한', true);
  Pair(U'a', U'b', false);
  Pair(U'é', U'è', false);
  Pair(U'a', U'-', false);
  Pair(U'☺', U'a', false); // a smiley of the BMP, as before
  Pair(U'\U00020BB7', U'野', true); // a letter of CJK beyond the BMP
  Pair(U'\U00020BB7', U'。', false);
  Pair(U'\U0001F600', U'a', false); // an emoji, as the smiley

  // WrapText (letters at U+1100 and above are two wide, the others one)
  Expect("Japanese, a full stop kept on its line", U"あいう。えお", 6, {U"あい", U"う。え", U"お"});
  Expect("an opening mark goes with the letter after it", U"あい「うえ」お", 6, {U"あい", U"「う", U"え」お"});
  Expect("Chinese with a word of Latin inside", U"我用Kodi看电影", 8, {U"我用Kodi", U"看电影"});
  Expect("the prolonged sound mark never begins a line", U"コーヒーを飲む", 4, {U"コー", U"ヒー", U"を飲", U"む"});
  Expect("a space at the end of a line is dropped, as before", U"日本 語です", 6, {U"日本", U"語です"});
  Expect("a run without a break is still cut by its width", U"。。。。。。", 6, {U"。。。", U"。。。"});
  Expect("a name with a letter beyond the BMP", U"\U00020BB7野家へ行く", 6, {U"\U00020BB7野家", U"へ行く"});
  Expect("Latin, at its spaces", U"hello world", 7, {U"hello", U"world"});
  Expect("Korean, at its spaces", U"한국어 텍스트", 8, {U"한국어", U"텍스트"});
  Expect("Japanese that fits stays on one line", U"今日は良い天気です。", 20, {U"今日は良い天気です。"});
  Expect("Thai, cut where a syllable begins", U"จอหลักมีแต่ภาพยนตร์", 14, {U"จอหลักมี", U"แต่ภาพยนตร์"});
  Expect("Thai, a leading vowel that is the first that does not fit", U"กำลังเล่น", 5, {U"กำลัง", U"เล่น"});
  Expect("Thai, a leading vowel that would leave most of the line empty", U"กกเบราว์กนนนนนนน", 10,
         {U"กกเบราว์กน", U"นนนนนน"});
  Expect("Thai, a tone stays with its letter", U"กนนที่นนน", 5, {U"กนน", U"ที่นน", U"น"});
  Expect("Thai, a leading vowel does not end a line", U"นเนนนน", 2, {U"น", U"เน", U"นน", U"น"});
  Expect("Thai, leading vowels alone still make progress", U"เเเเเ", 3, {U"เเเ", U"เเ"});
  Expect("Thai, the sign that repeats a word stays with it", U"นนนๆนน", 3, {U"นน", U"นๆน", U"น"});
  Expect("Thai that fits is not cut", U"แต่ภาพยนตร์ แต่", 11, {U"แต่ภาพยนตร์", U"แต่"});
  Expect("Thai, marks alone still make progress", U"่่่่", 2, {U"่่", U"่่"});
  Expect("Latin, a word longer than the line, as before", U"abcdefgh", 3, {U"abc", U"def", U"gh"});
  Expect("Japanese, five letters a line", U"今日は良い天気です。", 10, {U"今日は良い", U"天気です。"});

  // a text with no letter of CJK wraps where it did before
  std::mt19937 random(20261215);
  {
    const std::u32string latin = U"abc ,.-()\"' é́А—«»가각힣ᄀ"
                                 U"ᅡก☺1";
    size_t differ = 0;
    for (int n = 0; n < 20000; ++n)
    {
      vecText text;
      const int length = static_cast<int>(random() % 25);
      for (int i = 0; i < length; ++i)
        text.push_back(latin[random() % latin.size()]);
      CGUIFont font;
      CGUITextLayout layout(&font);
      for (auto from = text.cbegin(); ; ++from)
      {
        const auto spaces = std::find_if(from, text.cend(), [&](character_t c) { return layout.CanWrapAtLetter(c); });
        differ += layout.NextWrapPosition(from, text.cend()) != spaces;
        if (from == text.cend())
          break;
      }
    }
    Check(differ == 0, "a text without CJK wraps at its spaces only (" + std::to_string(differ) + " places differ)");
  }
  {
    const std::u32string mixed = U"あいう。、「」ーっ字用ab ,()한1　เแกนำี่ๆ";
    size_t lost = 0;
    size_t wide = 0;
    for (int n = 0; n < 20000; ++n)
    {
      std::u32string text;
      const int length = static_cast<int>(random() % 30);
      for (int i = 0; i < length; ++i)
        text += mixed[random() % mixed.size()];
      const float width = static_cast<float>(2 + random() % 11);
      std::u32string letters;
      for (const auto& line : Wrap(text, width))
      {
        float w = 0;
        for (char32_t c : line)
          w += CGUIFont::Width(c);
        wide += w > width && line.size() > 1;
        for (char32_t c : line)
          if (c != U' ')
            letters += c;
      }
      std::u32string want;
      for (char32_t c : text)
        if (c != U' ')
          want += c;
      lost += letters != want;
    }
    Check(lost == 0, "no letter lost or repeated in mixed texts (" + std::to_string(lost) + " texts)");
    Check(wide == 0, "no line wider than the width but for a single letter (" + std::to_string(wide) + ")");
  }
  Check(g_visualCalls == 0, "a line with no letter written from right to left is measured as stored (" +
                                std::to_string(g_visualCalls) + " calls of VisualText)");
  {
    const std::u32string hebrew = U"\u05D0\u05D1\u05D2 abc,()1";
    size_t differ = 0;
    for (int n = 0; n < 5000; ++n)
    {
      std::u32string text;
      std::u32string latin;
      const int length = static_cast<int>(1 + random() % 30);
      for (int i = 0; i < length; ++i)
      {
        const char32_t c = hebrew[random() % hebrew.size()];
        text += c;
        latin += (c >= 0x05D0 && c <= 0x05D2) ? static_cast<char32_t>(U'x' + (c - 0x05D0)) : c;
      }
      const float width = static_cast<float>(1 + random() % 11);
      std::vector<size_t> drawn;
      std::vector<size_t> stored;
      for (const auto& line : Wrap(text, width))
        drawn.push_back(line.size());
      for (const auto& line : Wrap(latin, width))
        stored.push_back(line.size());
      differ += drawn != stored;
    }
    Check(g_visualCalls > 0, "a line with Hebrew is measured as it is drawn, through VisualText");
    Check(differ == 0, "a line with Hebrew wraps where the same line in Latin does (" + std::to_string(differ) +
                           " texts differ)");
  }

  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  if (g_failed)
    return 1;
  std::printf("LINEBREAK PASSED\n");
  return 0;
}
