// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test of the text boxes that end at a whole line (<wholelines>): the real GUITextBox.cpp of a tree with the
// stand-ins of textbox_stubs.h. A line is 20 high and a letter 10 wide. Without the option a box must draw what
// Kodi draws, the line that is cut at its bottom edge too.
#include "GUITextBox.h"
#include "textbox_animation.inc"

#include <cstdio>

bool CGUITextLayout::Update(const std::string& text, float)
{
  if (text == m_last && !recolored && !stale)
    return false;
  recolored = stale = false;
  m_last = text;
  m_lines.clear();
  CGUIString line{{}, false};
  for (size_t i = 0; i < text.size(); ++i)
  {
    // (UTF-8 of two bytes is enough for the letters of the test)
    const auto c = static_cast<unsigned char>(text[i]);
    if (c == '\n' || c == '|')
    {
      line.m_carriageReturn = c == '\n';
      m_lines.push_back(line);
      line = {{}, false};
    }
    else if (c >= 0xc0)
      line.m_text.push_back((c & 0x1f) << 6 | (static_cast<unsigned char>(text[++i]) & 0x3f));
    else
      line.m_text.push_back(c);
  }
  m_lines.push_back(line);
  return true;
}

namespace
{
int failures = 0, checks = 0;
void Check(const char* what, bool ok)
{
  ++checks;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  failures += !ok;
}
std::string Utf8(const vecText& text)
{
  std::string s;
  for (character_t c : text)
  {
    c &= 0xffffffff;
    if (c < 0x80)
      s += static_cast<char>(c);
    else
    {
      s += static_cast<char>(0xc0 | c >> 6);
      s += static_cast<char>(0x80 | (c & 0x3f));
    }
  }
  return s;
}
struct Box
{
  Box(const std::string& text, float height, bool whole, float width = 200.0f, uint32_t align = 0)
  {
    CLabelInfo info;
    info.font = &font;
    info.align = align;
    box = std::make_unique<CGUITextBox>(1, 2, 0.0f, 100.0f, width, height, info);
    if (whole)
      box->SetWholeLines(true);
    KODI::GUILIB::GUIINFO::CGUIInfoLabel label;
    label.m_label = text;
    box->SetInfo(label);
  }
  std::string Draw(unsigned int elapsed = 16)
  {
    CDirtyRegionList regions;
    box->DoProcess(time += elapsed, regions);
    invalid = !regions.empty();
    font.m_drawn.clear();
    box->Render();
    std::string all;
    for (const auto& line : font.m_drawn)
      all += (all.empty() ? "" : "|") + Utf8(line.text);
    return all;
  }
  CGUIFont font;
  std::unique_ptr<CGUITextBox> box;
  unsigned int time{1000};
  bool invalid{false};
};
// Home waits 6.5 s, takes 900 ms per line and holds the last one for 6 s before fading.
void LastLine(Box& b)
{
  b.box->SetAutoScrolling(6500, 900, 6000, "focused");
  b.Draw();
  b.Draw(6501);
  b.Draw(); // queue the repeat
  b.Draw(); // the dirty flag from the previous call is still seen here
  b.Draw(); // 32 ms into the pause
}

void TestRepeat()
{
  auto& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
  constexpr auto text = "one|two|three";
  {
    Box b(text, 40, false);
    LastLine(b);
    Check("the last line needs no repaint while it waits", !b.invalid);
    Check("a smart redraw still visits the box", b.box->m_dirty & CGUIControl::DIRTY_STATE_CHILD);
    Check("the text stays opaque through the pause",
          b.Draw(5967) == "two|three" && !b.invalid && gfx.shown.alpha == 1.0f);
    b.Draw(251);
    Check("even a late first fade frame repaints", b.invalid && gfx.shown.alpha == 0.75f);
    b.Draw(750);
    Check("the end of the fade repaints", b.invalid && gfx.shown.alpha == 0.0f);
    Check("the first line returns at full opacity",
          b.Draw() == "one|two" && b.invalid && gfx.shown.alpha == 1.0f);
    Check("after restarting, it waits again", b.Draw(6500) == "one|two" && !b.box->Scrolls());
    Check("a second scroll still works", b.Draw(100) == "one|two|three" && b.box->Scrolls());
  }
  {
    // (3.1: a look with no movements: its lines have the same time to be read, and then it begins again at once)
    CHadesLook::motion = HADES_STYLE::Motion::NONE;
    Box b(text, 40, false);
    LastLine(b);
    Check("with no movements the last line has all its time", b.Draw(5960) == "two|three" && gfx.shown.alpha == 1.0f);
    b.Draw(16);
    b.Draw(16);
    Check("... and then the first one is there, with no fade", b.Draw() == "one|two" && gfx.shown.alpha == 1.0f);
    CHadesLook::motion = HADES_STYLE::Motion::FULL;
  }
  {
    Box b(text, 40, false);
    LastLine(b);
    b.Draw(30000);
    Check("a jump past the entire fade repaints its end", b.invalid && gfx.shown.alpha == 0.0f);
    Check("after the jump the box restarts", b.Draw() == "one|two" && gfx.shown.alpha == 1.0f);
  }
  {
    Box b(text, 40, false);
    LastLine(b);
    bool composite = true;
    for (float t : {0.25f, 0.5f, 0.75f, 1.0f})
    {
      // An independent, nonlinear parent animation must still affect the waiting text.
      gfx.parent = TransformMatrix::CreateFader(t * t);
      b.box->MarkDirtyRegion();
      b.Draw();
      composite &= b.invalid && gfx.shown.alpha == t * t;
    }
    Check("a quadratic parent fade is preserved", composite);
    b.Draw(6250 - 96);
    Check("a focus condition is checked while fading", gfx.shown.alpha == 0.75f);
    INFO::InfoBool::enabled = false;
    b.Draw();
    Check("losing focus restores opacity and marks that frame",
          (b.box->m_dirty & CGUIControl::DIRTY_STATE_CONTROL) && gfx.shown.alpha == 1.0f);
    b.Draw();
    b.Draw();
    Check("no further invalidations while unfocused", !b.invalid && !b.box->m_dirty);
    INFO::InfoBool::enabled = true;
    b.Draw(6501);
    b.Draw(6250);
    Check("focus can start another cycle", b.invalid && gfx.shown.alpha == 0.75f);
    b.box->m_visible = false;
    b.Draw();
    b.box->m_visible = true;
    Check("a hidden box restarts when shown", b.Draw(30000) == "one|two" && gfx.shown.alpha == 1.0f);
  }
  {
    Box b(text, 40, false);
    LastLine(b);
    CGUIMessage message(GUI_MSG_LABEL_SET, 1, 2);
    message.SetLabel(text);
    b.box->OnMessage(message);
    Check("resending the same label restarts and repaints it", b.Draw(30000) == "one|two" && b.invalid);
  }
  for (bool same : {false, true})
  {
    Box b(text, 40, false);
    b.box->SetAutoScrolling(6500, 900, 6000);
    b.Draw();
    b.Draw(6500);
    b.Draw(100);
    Check("the old text is moving", b.box->Scrolls());
    if (same)
    {
      CGUIMessage message(GUI_MSG_LABEL_SET, 1, 2);
      message.SetLabel(text);
      b.box->OnMessage(message);
    }
    else
    {
      KODI::GUILIB::GUIINFO::CGUIInfoLabel label;
      label.m_label = "four|five|six";
      b.box->SetInfo(label);
    }
    const std::string start = same ? "one|two" : "four|five";
    Check(same ? "the same title stops scrolling" : "a new title stops the previous movement",
          b.Draw(30000) == start && !b.box->Scrolls());
    Check(same ? "the same title gets its reading time" : "the new title gets its reading time",
          b.Draw(6500) == start && !b.box->Scrolls());
  }
}
} // namespace

int main()
{
  const std::string plot = "a keeper of the light|crosses the bay before|dawn, alone and cold|to light the beacon";
  Check("without the option, the line cut at the edge is drawn too",
        Box(plot, 50, false).Draw() == "a keeper of the light|crosses the bay before|dawn, alone and cold");
  Check("the last whole line ends with an ellipsis, at a word",
        Box(plot, 50, true).Draw() == "a keeper of the light|crosses the bay...");
  Check("a comma does not stay before the ellipsis",
        Box("one two, three|four", 20, true, 110).Draw() == "one two...");
  Check("nor a full stop", Box("The end. Then|more", 20, true, 200).Draw() == "The end. Then..." &&
                               Box("It is over.\nMore", 20, true).Draw() == "It is over...");
  Check("a text that fits is drawn as it is", Box(plot, 80, true).Draw() == Box(plot, 80, false).Draw());
  Check("a box as high as its lines but for the room under the letters keeps them",
        Box(plot, 78, true).Draw() == Box(plot, 80, false).Draw() &&
            Box("one|two", 38, true).Draw() == "one|two");
  Check("half a line is no line", Box("one|two|three", 50, true).Draw() == "one|two...");
  Check("a box lower than a line has its first one",
        Box("one|two", 12, true).Draw() == "one..." && Box("one", 12, true).Draw() == "one");
  Check("empty lines at the end are no text", Box("one\n\n", 20, true).Draw() == "one");
  Check("no ellipsis on the space between two paragraphs",
        Box("one\n\nthree", 40, true).Draw() == "one..." && Box("one\n\nthree", 60, true).Draw() == "one||three");
  Check("a word wider than the box is left to the font",
        [] {
          Box b("incomprehensibilities|x", 20, true, 100);
          return b.Draw() == "incomprehensibilities..." && (b.font.m_drawn[0].align & XBFONT_TRUNCATED);
        }());
  Check("no text", Box("", 50, true).Draw().empty());
  // "one two three" in Hebrew letters, in the order in which they are drawn: the end is at the left
  Check("a right-to-left text ends at its left",
        Box("\u05d2\u05d2\u05d2 \u05d1\u05d1\u05d1 \u05d0\u05d0\u05d0|\u05d3", 20, true, 110).Draw() ==
            "...\u05d1\u05d1\u05d1 \u05d0\u05d0\u05d0");
  Check("a Latin name in it does not turn it", Box("\u05d2\u05d2\u05d2\u05d2 ab \u05d0\u05d0\u05d0\u05d0|\u05d3", 20, true, 200)
                                                       .Draw() == "...\u05d2\u05d2\u05d2\u05d2 ab \u05d0\u05d0\u05d0\u05d0");
  Check("a justified line that ends is not stretched",
        [] {
          Box b("one two|three", 20, true, 200, XBFONT_JUSTIFIED);
          b.Draw();
          return !(b.font.m_drawn[0].align & XBFONT_JUSTIFIED);
        }());
  Check("centred in its height, by its whole lines", [] {
    Box b("one|two|three", 50, true, 200, XBFONT_CENTER_Y);
    b.Draw();
    return b.font.m_drawn.size() == 2 && b.font.m_drawn[0].y == 105.0f;
  }());
  // (what a name beside it may take: the longest of its lines, 30 or 250 in the 200 of the box, which is at 0)
  const auto begins = [](uint32_t align, const char* said = "a|two") {
    Box b(said, 50, true, 200, align);
    b.Draw();
    return b.box->GetTextStart();
  };
  Check("a text at the left begins with its box", begins(0) == 0.0f && begins(XBFONT_CENTER_Y) == 0.0f);
  Check("one at the right, where its longest line does", begins(XBFONT_RIGHT) == 170.0f);
  Check("one in the middle, at half of the room", begins(XBFONT_CENTER_X) == 85.0f);
  Check("one wider than its box, with it", begins(XBFONT_RIGHT, "a|twenty five letters or so") == 0.0f);

  // The page of a scroll bar and the lines that move by themselves
  {
    Box b(plot, 50, true);
    b.Draw();
    b.box->Scroll(1);
    Check("while it moves, the lines come and go at the edges",
          b.Draw(20) == "a keeper of the light|crosses the bay before|dawn, alone and cold");
    b.Draw(400);
    Check("at rest it ends at a whole line again", b.Draw() == "crosses the bay before|dawn, alone and...");
    b.box->Scroll(9);
    b.Draw(400);
    Check("the end of the text has no ellipsis", b.Draw() == "dawn, alone and cold|to light the beacon");
  }
  {
    // (a page after another shows every word: the scroll bar tells that there are more)
    Box b(plot, 50, true);
    b.box->SetPageControl(60);
    const std::string first = b.Draw();
    b.box->Scroll(2);
    b.Draw(400);
    Check("the pages of a scroll bar have all the words",
          first + "|" + b.Draw() == Box(plot, 80, false).Draw());
  }
  {
    Box b(plot, 50, true);
    b.box->SetAutoScrolling(1000, 500, 1000);
    Check("before it scrolls by itself", b.Draw() == "a keeper of the light|crosses the bay...");
    // (this step ends on a line, with more text below)
    bool ellipsis = b.Draw(1100).find("...") != std::string::npos;
    for (int i = 0; i < 40 && b.time < 3000; ++i)
      ellipsis |= b.Draw(16).find("...") != std::string::npos;
    Check("it never blinks between two lines", !ellipsis);
    for (int i = 0; i < 100; ++i)
      b.Draw(16);
    Check("and its end is whole", b.Draw() == "dawn, alone and cold|to light the beacon");
  }
  {
    Box b(plot, 50, true);
    b.Draw();
    KODI::GUILIB::GUIINFO::CGUIInfoLabel label;
    label.m_label = "another film|with another plot|to tell";
    b.box->SetInfo(label);
    Check("another text has its own end", b.Draw() == "another film|with another plot...");
  }
  {
    // (3.1: the large letters of the look, 30 high: where all of it is seen with them too, or where it can be moved)
    CHadesLook::large = true;
    const auto size = [](const std::string& text, float height, void (*more)(CGUITextBox&) = nullptr) {
      Box b(text, height, false);
      CGUIFont large;
      large.m_high = 30.0f;
      b.font.m_large = &large;
      if (more)
        more(*b.box);
      b.Draw();
      return !large.m_drawn.empty() && b.font.m_drawn.empty() ? 30 : large.m_drawn.empty() && !b.font.m_drawn.empty() ? 20 : 0;
    };
    Check("large: the letters of a text that fits with them", size("one|two", 60) == 30);
    Check("large: not where a line would be lost", size("one|two|three", 60) == 20);
    Check("large: ... though it moves by itself", size("one|two|three", 60, [](CGUITextBox& b) { b.SetAutoScrolling(1000, 500, 1000); }) == 20);
    Check("large: one that goes on anyway has them if it moves", size("one|two|three|four", 60, [](CGUITextBox& b) { b.SetAutoScrolling(1000, 500, 1000); }) == 30);
    Check("large: ... or has a scroll bar", size("one|two|three|four", 60, [](CGUITextBox& b) { b.SetPageControl(60); }) == 30);
    Check("large: and not if nobody can read the rest", size("one|two|three|four", 60) == 20);
    CHadesLook::large = false;
    Check("large: never unless they are asked for", size("one|two", 60) == 20);

    // (the page of the same film, after the setting was changed)
    Box b("one|two", 60, false);
    CGUIFont large;
    large.m_high = 30.0f;
    b.font.m_large = &large;
    b.Draw();
    CHadesLook::large = CGUITextLayout::stale = true;
    b.Draw();
    Check("large: turned on, a text that was there already has them", !large.m_drawn.empty() && b.font.m_drawn.empty());
    CHadesLook::large = false;
    CGUITextLayout::recolored = CGUITextLayout::stale = true;
    large.m_drawn.clear();
    b.Draw();
    Check("large: turned off, it goes back to those of the skin", large.m_drawn.empty() && !b.font.m_drawn.empty());
  }
  {
    // (3.1: other colours, while it is being read, are no other text)
    Box b(plot, 50, true);
    b.Draw();
    b.box->Scroll(2);
    b.Draw(400);
    const std::string read = b.Draw();
    CGUITextLayout::recolored = true;
    Check("other colours leave it where it was being read", b.Draw() == read && read.starts_with("dawn"));
    Check("... and they are drawn", b.invalid);
    CGUITextLayout::recolored = true;
    KODI::GUILIB::GUIINFO::CGUIInfoLabel label;
    label.m_label = "another film|with another plot|to tell";
    b.box->SetInfo(label);
    Check("... but another text at the same time begins at its start", b.Draw() == "another film|with another plot...");
  }
  {
    // (3.0.1: the text comes after the controls of this frame have made theirs)
    Box b("3301MB", 50, true);
    b.Draw();
    CGUIMessage message(GUI_MSG_LABEL_SET, 1, 2);
    message.SetLabel("3288MB");
    b.box->OnMessage(message);
    b.font.m_drawn.clear();
    b.box->Render();
    Check("a new text leaves no empty frame", b.font.m_drawn.size() == 1);
    Check("and is there in the next one", b.Draw() == "3288MB");
  }
  {
    // (the layout of a list copies its controls before they have a text)
    Box b(plot, 50, true);
    b.box.reset(b.box->Clone());
    Check("a copy of the control has it too", b.Draw() == "a keeper of the light|crosses the bay...");
  }
  TestRepeat();
  std::printf("TEXTBOX-TEST %s: %d of %d checks failed\n", failures ? "FAILED" : "PASSED", failures, checks);
  return failures != 0;
}
