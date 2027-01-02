// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// emojifont_test <kodi tree> <font.ttf> [no-emoji | dump <texts> <out> | cost]: the emoji and the symbols in the texts
// of the GUI, with the real GUIFontTTF.cpp and GUIFontCache.cpp, FreeType, HarfBuzz and the font files of the tree.
// - a text without emoji costs what it did: its glyphs in an alpha only texture, and the files of the emoji and of the
//   symbols not even opened; a digit, a heart, a sun or a check mark is a letter, in the colour of the text;
// - an emoji is a picture in its own colours, with the transparency of the text; the letters drawn before it are the
//   same when their texture becomes a colour one; its shadow and its border are silhouettes, and a font with borders
//   keeps its texture alpha only;
// - a family, a flag, a skin tone, a key or a flag made of tags is one picture; U+FE0F asks for a picture, U+FE0E for a
//   letter;
// - a joiner or a variation selector that is not shown takes no room;
// - a glyph is whole in the texture wherever its line ends, also one that starts left of its place;
// - a symbol that no other font has comes from UnicodeSymbols.ttf in the colour of the text, without the emoji's file.
// no-emoji: the same tree without the files of the emoji and of the symbols: letters as always, and nothing breaks.
// dump: for each line of <texts> (UTF-8), a digest of what is drawn: where, with which colour and with which pixels, not
// where the texture keeps them. It compiles against a tree without emoji too, to compare what the two draw.
// cost: how long the text of a list takes, drawn from the cache and shaped again, and the memory of the glyphs.
#include "GUIFontTTF.h"
#include "emojifont_stubs.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

#include FT_GLYPH_H

#if __has_include("utils/EmojiUtils.h")
#define WITH_EMOJI 1
constexpr int COLOR_SHIFT = 32;
constexpr int STYLE_SHIFT = 40;
constexpr char32_t LAST = 0x10FFFF;
#else
#define WITH_EMOJI 0
constexpr int COLOR_SHIFT = 16;
constexpr int STYLE_SHIFT = 24;
constexpr char32_t LAST = 0xFFFF;
#endif

namespace
{
int g_failed = 0;
int g_checks = 0;
void Check(const std::string& what, bool ok, const std::string& detail = {})
{
  ++g_checks;
  if (ok)
    return;
  ++g_failed;
  std::printf("FAIL: %s%s%s\n", what.c_str(), detail.empty() ? "" : ": ", detail.c_str());
}

using Color = KODI::UTILS::COLOR::Color;
constexpr Color TEXT_COLOR = 0xC0204060;
constexpr Color SHADOW_COLOR = 0x80102030;

vecText Text(std::string_view s, int style = 0)
{
  vecText text;
  for (size_t i = 0; i < s.size();)
  {
    const unsigned char c = s[i];
    const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    char32_t letter = n == 1 ? c : c & (0xFF >> (n + 1));
    for (int k = 1; k < n && i + k < s.size(); ++k)
      letter = (letter << 6) | (s[i + k] & 0x3F);
    i += n;
    if (letter <= LAST)
      text.push_back(static_cast<character_t>(letter) | (static_cast<character_t>(style) << STYLE_SHIFT));
  }
  return text;
}

// a glyph as it is drawn: its place, the colour of its vertices and the pixels that it takes from the texture
struct Quad
{
  float x, y;
  int w, h;
  uint32_t rgba; // of the vertices, as 0xRRGGBBAA
  std::vector<uint8_t> pixels; // RGBA
  bool operator==(const Quad&) const = default;
  bool White() const // whether the colour is that of the vertices alone
  {
    for (size_t i = 0; i < pixels.size(); i += 4)
      if (pixels[i + 3] && (pixels[i] != 255 || pixels[i + 1] != 255 || pixels[i + 2] != 255))
        return false;
    return true;
  }
  std::vector<uint8_t> Alpha() const
  {
    std::vector<uint8_t> a;
    for (size_t i = 3; i < pixels.size(); i += 4)
      a.push_back(pixels[i]);
    return a;
  }
};

class CTestFont : public CGUIFontTTF
{
public:
  CTestFont() : CGUIFontTTF("test") {}
  ~CTestFont() override { m_dynamicCache.Flush(); }

  // draws a text through the cache, as the GUI does
  void Show(const vecText& text,
            Color color = TEXT_COLOR,
            bool shadow = false,
            uint32_t alignment = XBFONT_LEFT,
            float width = 0)
  {
    const Color colors[] = {color};
#if WITH_EMOJI
    DrawTextInternal(m_context, 100, 100, colors, text, alignment, width, false, false, 0, 0, shadow);
#else
    (void)shadow;
    DrawTextInternal(m_context, 100, 100, colors, text, alignment, width, false, false);
#endif
  }
  std::vector<Quad> Draw(const vecText& text,
                         Color color = TEXT_COLOR,
                         bool shadow = false,
                         uint32_t alignment = XBFONT_LEFT,
                         float width = 0)
  {
    m_dynamicCache.Flush();
    m_last.clear();
    Show(text, color, shadow, alignment, width);
    std::vector<Quad> quads;
    for (size_t i = 0; i + 3 < m_last.size(); i += 4)
    {
      const SVertex& a = m_last[i];
      const SVertex& b = m_last[i + 3];
      Quad q;
      q.x = a.x;
      q.y = a.y;
      const int left = static_cast<int>(std::lround(a.u / m_textureScaleX + 0.5f));
      const int top = static_cast<int>(std::lround(a.v / m_textureScaleY + 0.5f));
      q.w = static_cast<int>(std::lround(b.u / m_textureScaleX - 0.5f)) - left;
      q.h = static_cast<int>(std::lround(b.v / m_textureScaleY - 0.5f)) - top;
      q.rgba = uint32_t{a.r} << 24 | uint32_t{a.g} << 16 | uint32_t{a.b} << 8 | a.a;
      const unsigned int bytes = m_texture->GetPitch() / m_texture->GetWidth();
      for (int y = top; y < top + q.h; ++y)
        for (int x = left; x < left + q.w; ++x)
        {
          const uint8_t* p = m_texture->GetPixels() + size_t{m_texture->GetPitch()} * y + size_t{bytes} * x;
          if (bytes == 4)
            q.pixels.insert(q.pixels.end(), p, p + 4);
          else
            q.pixels.insert(q.pixels.end(), {255, 255, 255, *p});
        }
      quads.push_back(std::move(q));
    }
    return quads;
  }
  float Width(const vecText& text) { return GetTextWidthInternal(text); }
  bool ColorTexture() const { return m_texture && m_texture->GetPitch() > m_texture->GetWidth(); }
  size_t TextureSize() const { return m_texture ? m_texture->Size() : 0; }
  size_t TextureHeight() const { return m_texture ? m_texture->GetHeight() : 0; }
  size_t TextureWidth() const { return m_textureWidth; }
  size_t Glyphs() const { return m_char.size(); }
#if WITH_EMOJI
  // the glyphs that reach out of the texture, and those that start left of their place
  std::pair<size_t, size_t> Outside() const
  {
    std::pair<size_t, size_t> n;
    for (const Character& c : m_char)
    {
      n.first += c.m_right > static_cast<float>(m_textureWidth) || c.m_bottom > static_cast<float>(m_textureHeight);
      n.second += c.m_offsetX < 0;
    }
    return n;
  }
#endif
  size_t Tables() const
  {
#if WITH_EMOJI
    size_t n = 0;
    for (const auto& table : m_charquick)
      n += table ? sizeof(Character*) * 4096 : 0;
    return n;
#else
    return sizeof(m_charquick);
#endif
  }
  int Batches() const { return m_buffers; }
  void Forget() { m_dynamicCache.Flush(); }

private:
  CVertexBuffer CreateVertexBuffer(const std::vector<SVertex>& vertices) const override
  {
    m_last = vertices;
    return CVertexBuffer(static_cast<unsigned int>(++m_buffers), vertices.size() / 4, this);
  }
  void DestroyVertexBuffer(CVertexBuffer& buffer) const override { buffer.bufferHandle = 0; }
  std::unique_ptr<CTexture> ReallocTexture(unsigned int& height) override
  {
    height = CTexture::PadPow2(height);
#if WITH_EMOJI
    auto texture = std::make_unique<CTexture>(m_textureWidth, height, m_colorTexture ? XB_FMT_RGBA8 : XB_FMT_A8);
#else
    auto texture = std::make_unique<CTexture>(m_textureWidth, height, XB_FMT_A8);
#endif
    m_textureHeight = height;
    m_textureScaleY = 1.0f / height;
    m_dynamicCache.Flush();
#if WITH_EMOJI
    FillNewTexture(*texture);
#else
    if (m_texture)
      std::memcpy(texture->GetPixels(), m_texture->GetPixels(), std::min(texture->Size(), m_texture->Size()));
#endif
    return texture;
  }
#if WITH_EMOJI
  bool CopyCharToTexture(const uint8_t* pixels,
                         unsigned int pitch,
                         unsigned int x1,
                         unsigned int y1,
                         unsigned int x2,
                         unsigned int y2) override
  {
    WriteCharPixels(pixels, pitch, x1, y1, x2, y2);
    return true;
  }
#else
  bool CopyCharToTexture(
      FT_BitmapGlyph glyph, unsigned int x1, unsigned int y1, unsigned int x2, unsigned int y2) override
  {
    for (unsigned int y = y1; y < y2; ++y)
      std::memcpy(m_texture->GetPixels() + size_t{y} * m_texture->GetPitch() + x1,
                  glyph->bitmap.buffer + (y - y1) * glyph->bitmap.width, x2 - x1);
    return true;
  }
#endif
  void DeleteHardwareTexture() override {}
  bool FirstBegin() override { return true; }
  void LastEnd() override {}

  CGraphicContext m_context;
  mutable std::vector<SVertex> m_last;
  mutable int m_buffers{0};
};

#if WITH_EMOJI
// every glyph is whole in the texture, wherever the line ends: also one that starts left of its place (a j, a mark of Tamil)
void Inside(const char* fontFile)
{
  size_t outside = 0;
  size_t left = 0;
  for (int size = 12; size <= 72; ++size)
  {
    CTestFont font;
    font.Load(fontFile, static_cast<float>(size));
    vecText text;
    for (const char32_t last : {0x17F, 0x36F, 0x52F})
      for (char32_t letter = last == 0x17F ? 0x21 : last == 0x36F ? 0x300 : 0x400; letter <= last; ++letter)
        text.push_back(letter);
    font.Show(text);
    outside += font.Outside().first;
    left += font.Outside().second;
  }
  Check("there are glyphs that start left of their place", left > 1000, std::to_string(left));
  Check("every glyph is whole in the texture", outside == 0, std::to_string(outside) + " are cut by its edge");
}
#endif

bool Opened(const char* name)
{
  return std::ranges::any_of(g_opened, [name](const std::string& f) { return f.find(name) != std::string::npos; });
}

constexpr uint32_t Rgba(Color argb)
{
  return argb << 8 | argb >> 24;
}

#if WITH_EMOJI
void Emoji(const char* fontFile)
{
  const uint32_t text = Rgba(TEXT_COLOR);
  const uint32_t picture = 0xFFFFFF00 | (TEXT_COLOR >> 24);
  CTestFont font;
  Check("the font is read", font.Load(fontFile, 30.0f));

  // a text without emoji: as always, and at no more cost
  const vecText letters = Text("Dolby Vision 2160p · año 2026 #1 * №5 ★ ♥ ☀ ✓ ▶ ⏸ ⇄ © ™");
  const auto before = font.Draw(letters);
  Check("a text without emoji is in the colour of the text",
        !before.empty() && std::ranges::all_of(before, [&](const Quad& q) { return q.rgba == text && q.White(); }));
  Check("a text without emoji keeps an alpha only texture", !font.ColorTexture());
  font.Draw(Text("\u2600\uFE0E"));
  Check("a text without emoji does not open the file of the emoji", !Opened("Twemoji"));

  // a symbol that only UnicodeSymbols.ttf has
  const auto symbol = font.Draw(Text("\u2BC5"));
  Check("a symbol comes from the font of the symbols, in the colour of the text",
        symbol.size() == 1 && symbol[0].rgba == text && symbol[0].White() && Opened("UnicodeSymbols"));
  Check("a symbol neither opens the file of the emoji nor needs a colour texture",
        !Opened("Twemoji") && !font.ColorTexture());

  // an emoji
  const auto face = font.Draw(Text("\U0001F600"));
  Check("an emoji is one picture in its own colours, with the transparency of the text",
        face.size() == 1 && face[0].rgba == picture && !face[0].White());
  Check("an emoji needs a colour texture", font.ColorTexture());
  Check("the letters are the same in the colour texture", font.Draw(letters) == before);
  const size_t height = font.TextureHeight();
  for (char32_t c = 0x4E00; c < 0x4E00 + 400; ++c)
    font.Draw(vecText{static_cast<character_t>(c)});
  Check("the letters and the emoji are the same when the texture grows",
        font.TextureHeight() > height && font.Draw(letters) == before && font.Draw(Text("\U0001F600")) == face);
  const auto mixed = font.Draw(Text("Río \U0001F3AC 2026"));
  const auto plain = font.Draw(Text("Río "));
  Check("the letters beside an emoji are drawn as without it",
        mixed.size() == plain.size() + 5 && std::equal(plain.begin(), plain.end(), mixed.begin()));

  // its shadow
  const auto shadow = font.Draw(Text("\U0001F600"), SHADOW_COLOR, true);
  Check("the shadow of an emoji is its silhouette in the colour of the shadow",
        shadow.size() == 1 && face.size() == 1 && shadow[0].rgba == Rgba(SHADOW_COLOR) && shadow[0].White() &&
            shadow[0].Alpha() == face[0].Alpha() && shadow[0].x == face[0].x);
  font.Forget();
  const int batches = font.Batches();
  font.Show(Text("\U0001F600"), TEXT_COLOR, false);
  font.Show(Text("\U0001F600"), TEXT_COLOR, true);
  font.Show(Text("\U0001F600"), TEXT_COLOR, false);
  font.Show(Text("\U0001F600"), TEXT_COLOR, true);
  Check("a text and its shadow are two texts of the cache, each made once", font.Batches() == batches + 2,
        std::to_string(font.Batches() - batches));

  // its border
  CTestFont border;
  Check("the font with borders is read", border.Load(fontFile, 30.0f, 1.0f, 1.0f, true));
  const auto outline = border.Draw(Text("\U0001F600"), SHADOW_COLOR, true);
  Check("the border of an emoji is its silhouette, larger on every side",
        outline.size() == 1 && face.size() == 1 && outline[0].White() && outline[0].rgba == Rgba(SHADOW_COLOR) &&
            outline[0].w >= face[0].w + 4 && outline[0].h >= face[0].h + 4 && outline[0].x < face[0].x);
  border.Width(Text("\U0001F600 \U0001F601"));
  border.Draw(Text("\U0001F601"));
  Check("a font with borders keeps an alpha only texture", !border.ColorTexture());

  // what is one picture
  for (const auto& [name, sequence] : std::map<std::string, std::string>{
           {"a family", "\U0001F468\u200D\U0001F469\u200D\U0001F467"},
           {"a flag", "\U0001F1EA\U0001F1F8"},
           {"a skin tone", "\U0001F44D\U0001F3FD"},
           {"a job", "\U0001F469\u200D\U0001F4BB"},
           {"a key", "7\uFE0F\u20E3"},
           {"a heart asked for as a picture", "\u2764\uFE0F"},
           {"a flag of tags", "\U0001F3F4\U000E0067\U000E0062\U000E0065\U000E006E\U000E0067\U000E007F"}})
  {
    const auto quads = font.Draw(Text(sequence));
    Check(name + " is one picture", quads.size() == 1 && quads[0].rgba == picture && !quads[0].White(),
          std::to_string(quads.size()) + " glyphs");
    const float width = font.Width(Text("A" + sequence + "B")) - font.Width(Text("AB"));
    Check(name + " has the width of one", width > 0 && width < 50, std::to_string(width));
  }
  for (const auto& [name, letter] : std::map<std::string, std::string>{
           {"a heart", "\u2764"}, {"a sun asked for as a letter", "\u2600\uFE0E"}, {"a digit", "7"}, {"a hash", "#"}})
  {
    const auto quads = font.Draw(Text(letter));
    Check(name + " is a letter of the text", quads.size() == 1 && quads[0].rgba == text && quads[0].White());
  }
  Check("a bold text has the same emoji", font.Draw(Text("\U0001F600", FONT_STYLE_BOLD)) == face);

  // what is not shown
  for (const auto& [name, mark] :
       std::map<std::string, std::string>{{"a joiner", "\u200D"}, {"a variation selector", "\uFE0F"}})
    Check(name + " that is not shown takes no room", font.Width(Text("a" + mark + "b")) == font.Width(Text("ab")),
          std::to_string(font.Width(Text("a" + mark + "b"))) + ", not " + std::to_string(font.Width(Text("ab"))));

  // a text that does not fit
  const auto cut = font.Draw(Text("\U0001F600\U0001F601\U0001F602\U0001F603\U0001F604\U0001F605"), TEXT_COLOR, false,
                             XBFONT_TRUNCATED, 120);
  Check("a text of emoji that does not fit ends in an ellipsis in the colour of the text",
        cut.size() > 3 && cut.size() < 9 && cut.front().rgba == picture && cut.back().rgba == text);
}

void NoEmoji(const char* fontFile)
{
  g_hidden = "media/Fonts/fallback/";
  CTestFont font;
  Check("the font is read", font.Load(fontFile, 30.0f));
  const auto alone = font.Draw(Text("Río 2026"));
  const auto mixed = font.Draw(Text("Río 2026 \U0001F600 \U0001F1EA\U0001F1F8 \u2764\uFE0F"));
  Check("without the font of the emoji the letters are drawn as always",
        alone.size() == 7 && mixed.size() > 7 && std::equal(alone.begin(), alone.end(), mixed.begin()));
  Check("without the font of the emoji the texture is alpha only", !font.ColorTexture() && !Opened("Twemoji"));
  Check("without the font of the emoji there is no picture",
        std::ranges::all_of(mixed, [](const Quad& q) { return q.White() && q.rgba == Rgba(TEXT_COLOR); }));
}
#endif

void Dump(const char* fontFile, const char* texts, const char* out)
{
  std::ifstream in(texts);
  std::ofstream to(out);
  auto normal = std::make_unique<CTestFont>();
  auto border = std::make_unique<CTestFont>();
  auto load = [&]
  {
    normal = std::make_unique<CTestFont>();
    border = std::make_unique<CTestFont>();
    normal->Load(fontFile, 30.0f);
    border->Load(fontFile, 30.0f, 1.0f, 1.0f, true);
  };
  load();
  int n = 0;
  for (std::string line; std::getline(in, line);)
  {
    if (++n % 5000 == 0)
      load();
    uint64_t digest = 14695981039346656037ull;
    auto add = [&digest](const void* data, size_t size)
    {
      const uint8_t* bytes = static_cast<const uint8_t*>(data);
      for (uint64_t word = 0; size; bytes += std::min(size, sizeof(word)), size -= std::min(size, sizeof(word)))
      {
        std::memcpy(&word, bytes, std::min(size, sizeof(word)));
        digest = (digest ^ word) * 1099511628211ull;
        digest ^= digest >> 32;
      }
    };
    for (CTestFont* font : {normal.get(), border.get()})
      for (const int style : {0, 1})
      {
        const vecText text = Text(line, style);
        const float width = font->Width(text);
        add(&width, sizeof(width));
        for (const uint32_t alignment : {uint32_t{XBFONT_LEFT}, uint32_t{XBFONT_TRUNCATED}})
          for (const Quad& q : font->Draw(text, TEXT_COLOR, false, alignment, alignment ? 300.0f : 0.0f))
          {
            add(&q.x, sizeof(q.x));
            add(&q.y, sizeof(q.y));
            add(&q.w, sizeof(q.w));
            add(&q.h, sizeof(q.h));
            add(&q.rgba, sizeof(q.rgba));
            add(q.pixels.data(), q.pixels.size());
          }
      }
    to << std::hex << digest << "\n";
  }
}

void Cost(const char* fontFile)
{
  using Clock = std::chrono::steady_clock;
  std::vector<std::string> plain;
  std::vector<std::string> pictures;
  for (int i = 0; i < 24; ++i)
  {
    plain.push_back("Blade Runner " + std::to_string(2049 + i) + " (2160p, Dolby Vision, TrueHD Atmos 7.1)");
    pictures.push_back("\U0001F3AC Blade Runner " + std::to_string(2049 + i) + " \U0001F4BE 71.4 GB \U0001F464 " +
                       std::to_string(100 + i) + " \U0001F1EA\U0001F1F8");
  }
  for (const auto& [name, list] :
       std::vector<std::pair<const char*, std::vector<std::string>*>>{{"letters", &plain}, {"with emoji", &pictures}})
  {
    std::vector<vecText> texts;
    for (const auto& line : *list)
      texts.push_back(Text(line));
    CTestFont font;
    font.Load(fontFile, 30.0f);
    const auto start = Clock::now();
    for (const auto& text : texts)
      font.Show(text);
    const auto first = Clock::now();
    double kept = 1e9;
    double shaped = 1e9;
    for (int round = 0; round < 40; ++round)
    {
      const auto a = Clock::now();
      for (int i = 0; i < 50; ++i)
        for (const auto& text : texts)
          font.Show(text);
      const auto b = Clock::now();
      for (int i = 0; i < 10; ++i)
      {
        font.Forget();
        for (const auto& text : texts)
          font.Show(text);
      }
      const auto c = Clock::now();
      kept = std::min(kept, std::chrono::duration<double, std::micro>(b - a).count() / 50);
      shaped = std::min(shaped, std::chrono::duration<double, std::micro>(c - b).count() / 10);
    }
    std::printf("%-10s 24 rows: first time %.0f us, from the cache %.2f us, shaped again %.1f us; texture %zux%zu, %zu kB; "
                "tables %zu kB; %zu glyphs\n",
                name, std::chrono::duration<double, std::micro>(first - start).count(), kept, shaped,
                font.TextureWidth(), font.TextureHeight(), font.TextureSize() / 1024, font.Tables() / 1024,
                font.Glyphs());
  }
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 3)
  {
    std::printf("usage: emojifont_test <kodi tree> <font.ttf> [no-emoji | dump <texts> <out> | cost]\n");
    return 2;
  }
  g_tree = argv[1];
  const std::string mode = argc > 3 ? argv[3] : "";
  if (mode == "dump" && argc == 6)
    Dump(argv[2], argv[4], argv[5]);
  else if (mode == "cost")
    Cost(argv[2]);
#if WITH_EMOJI
  else if (mode == "no-emoji")
    NoEmoji(argv[2]);
  else
  {
    Emoji(argv[2]);
    Inside(argv[2]);
  }
#endif
  if (g_checks)
  {
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    if (!g_failed)
      std::printf("EMOJIFONT%s PASSED\n", mode.empty() ? "" : " no-emoji");
  }
  return g_failed ? 1 : 0;
}
