#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""partial_row.py <Kodi source>: a row of which only a part fits in a list fades instead of being cut through its text.

PartialRowAlpha() of GUIPartialRow.h and the part of CGUIControlGroupList::Process() that places the rows, of the
source, against doubles of the controls and of the graphics. The lists are those of the settings of the player: rows of
76, a heading of 58 and a line of 1. With any of the changes below, the same checks must fail."""
from pathlib import Path
import subprocess
import sys
import tempfile

TESTS = r'''
#include "GUIPartialRow.h"
#include <cmath>
#include <cstdio>
#include <vector>
enum ORIENTATION { HORIZONTAL, VERTICAL };
struct CDirtyRegionList {};
struct CRect { void Union(const CRect&) {} };
struct TransformMatrix { float alpha = 1; static TransformMatrix CreateFader(float a) { return {a}; } };
struct Graphics
{
  std::vector<float> alphas{1.0f}, origins{0.0f};
  void SetOrigin(float x, float y) { origins.push_back(x + y); alphas.push_back(alphas.back()); }
  void RestoreOrigin() { origins.pop_back(); alphas.pop_back(); }
  void AddTransform(const TransformMatrix& m) { alphas.push_back(alphas.back() * m.alpha); }
  void RemoveTransform() { alphas.pop_back(); }
} gfx;
struct WinSystem { Graphics& GetGfxContext() { return gfx; } } win;
struct CServiceBroker { static WinSystem* GetWinSystem() { return &win; } };
struct CGUIControl
{
  float size; bool focus = false, visible = true; float at = -9999, alpha = -1;
  void DoProcess(unsigned int, CDirtyRegionList&) { at = gfx.origins.back(); alpha = gfx.alphas.back(); }
  bool HasFocus() const { return focus; }
  bool IsVisible() const { return visible; }
  CRect GetDrawnRegion() const { return {}; }
};
struct Scroller { float v = 0; float GetValue() const { return v; } };
namespace GUILIB = KODI::GUILIB;
struct List
{
  std::vector<CGUIControl*> m_children; Scroller m_scroller; CRect m_childRegion;
  float m_posX = 0, m_posY = 0, m_itemGap = 0, length; int m_focusedPosition = 0;
  ORIENTATION m_orientation = VERTICAL; bool m_fadePartial = true, m_wholeOnly = false;
  using iControls = std::vector<CGUIControl*>::iterator;
  float GetAlignOffset() const { return 0; }
  float Size() const { return length; }
  float Size(const CGUIControl* c) const { return c->size; }
  bool IsControlOnScreen(float pos, const CGUIControl* c) const
  { return pos >= m_scroller.GetValue() && pos + c->size <= m_scroller.GetValue() + length; }
  void Process(unsigned int currentTime, CDirtyRegionList& dirtyregions)
  {
@LOOP@
  }
};
int checks = 0, bad = 0;
void is(bool ok, const char* what) { ++checks; if (!ok) { ++bad; std::printf("FAILED %s\n", what); } }
int main()
{
  using GUILIB::PartialRowAlpha;
  is(PartialRowAlpha(0, 76, 0, 608) == 1 && PartialRowAlpha(532, 76, 0, 608) == 1, "whole, first and last");
  is(PartialRowAlpha(608, 76, 0, 608) == 0 && PartialRowAlpha(-76, 76, 0, 608) == 0 && PartialRowAlpha(5000, 76, 0, 608) == 0, "out of view");
  // the text of a row (31 high) is from 20 to 56: cut anywhere there, nothing is seen
  bool cut = false, back = false; float last = 1;
  for (float gone = 0; gone <= 76; gone += 0.5f)
  {
    const float below = PartialRowAlpha(532 + gone, 76, 0, 608), above = PartialRowAlpha(100, 76, 100 + gone, 608);
    cut |= (76 - gone < 50 && below > 0) || (gone > 26 && above > 0);
    back |= below > last || std::abs(below - above) > 0.001f; last = below;
  }
  is(!cut, "nothing is seen of a row that is cut through its text"); is(!back, "less and less, and the same above and below");
  is(PartialRowAlpha(545, 76, 0, 608) == 1, "whole while only its margin is out");
  is(PartialRowAlpha(0, 900, 100, 608) == 1 && PartialRowAlpha(10, 0, 0, 608) == 1, "taller than the list, or nothing");
  // the panel of a projector as it opens: a heading, a line, five rows, a heading, a line, three rows
  std::vector<CGUIControl> rows;
  for (float s : {58, 1, 76, 76, 76, 76, 76, 58, 1, 76, 76, 76}) rows.push_back({s});
  List list; list.length = 608; for (auto& r : rows) list.m_children.push_back(&r);
  CDirtyRegionList dirty;
  auto shown = [&]() { gfx = {}; list.Process(1, dirty); is(gfx.alphas.size() == 1 && gfx.origins.size() == 1, "what is put on the graphics is taken away"); };
  rows[2].focus = true; shown();
  bool whole = true; for (int i = 0; i < 10; ++i) whole &= rows[i].alpha == 1;
  is(whole, "the rows that fit, as ever"); is(rows[10].alpha == 0 && rows[11].alpha == 0, "the one through which the edge goes, gone");
  is(rows[10].at == 574 && rows[9].at == 498, "in the same places");
  // the focus goes down: the list is on its way, and the row that has it is seen from the first moment
  rows[2].focus = false; rows[10].focus = true; list.m_scroller.v = 10; shown();
  is(rows[10].alpha == 1 && rows[11].alpha == 0, "the row with the focus, while the list goes to it");
  list.m_scroller.v = 42; shown();
  is(rows[10].alpha == 1 && rows[0].alpha == 0 && rows[2].alpha == 1, "at the end of the list the first one goes");
  // hidden rows take no room, and a list that did not ask is as it was
  list.m_scroller.v = 0; rows[3].visible = false; rows[10].focus = false; shown();
  is(rows[10].alpha == 1 && rows[10].at == 498, "with a hidden row, the next one fits");
  rows[3].visible = true; list.m_fadePartial = false; shown();
  bool same = true; for (auto& r : rows) same &= r.alpha == 1; is(same, "a list that did not ask is as it was");
  // sideways
  list.m_fadePartial = true; list.m_orientation = HORIZONTAL; shown();
  is(rows[10].alpha == 0 && rows[9].alpha == 1, "the same sideways");
  // badges: a frame shows any cut
  is(PartialRowAlpha(532, 76, 0, 608, true) == 1 && PartialRowAlpha(533, 76, 0, 608, true) == 0 && PartialRowAlpha(0, 76, 1, 608, true) == 0, "all of it, or nothing");
  is(PartialRowAlpha(0, 900, 0, 608, true) == 1, "but one that is longer than its place");
  list.length = 645; shown(); is(rows[10].alpha == 1, "cut a little, it is seen where fading is asked for");
  list.m_wholeOnly = true; shown(); is(rows[10].alpha == 0 && rows[9].alpha == 1, "and not where all of it is");
  list.length = 650; shown(); is(rows[10].alpha == 1, "until it fits");
  std::printf("Partial row failures: %d/%d\n", bad, checks);
  return bad != 0;
}
'''


def loop(src):
    text = (src / 'xbmc/guilib/GUIControlGroupList.cpp').read_text()
    start = text.index('  int index = 0;\n  float pos = GetAlignOffset();\n  m_childRegion = CRect();')
    return text[start:text.index('  CGUIControl::Process(currentTime, dirtyregions);', start)]


def run(header, body, tmp):
    (tmp / 'GUIPartialRow.h').write_text(header)
    (tmp / 't.cpp').write_text(TESTS.replace('@LOOP@', body))
    c = subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Werror', '-I', str(tmp), str(tmp / 't.cpp'), '-o', str(tmp / 't')], capture_output=True, text=True)
    if c.returncode:
        return None, c.stderr[-1500:]
    r = subprocess.run([str(tmp / 't')], capture_output=True, text=True, timeout=30)
    return r.returncode, r.stdout


def main():
    src = Path(sys.argv[1])
    header, body = (src / 'xbmc/guilib/GUIPartialRow.h').read_text(), loop(src)
    changes = [
        ('cut as before', body, 'm_fadePartial && !control->HasFocus()', 'false'),
        ('fades the row with the focus', body, ' && !control->HasFocus()', ''),
        ('fades every list', body, 'm_fadePartial && ', ''),
        ('leaves its fading on the graphics', body, '.RemoveTransform();', ''),
        ('looks at the beginning of the list', body, 'm_scroller.GetValue(), Size(),', '0.0f, Size(),'),
        ('a cut text is seen', header, 'GONE = 0.66f', 'GONE = 0.30f'),
        ('a whole text is not', header, 'SEEN = 0.80f', 'SEEN = 1.0f'),
        ('a badge cut a little', header, 'part > 0.999f', 'part > 0.9f'),
        ('nobody asks for all of it', body, 'm_wholeOnly)', 'false)'),
        ('hides what is taller than the list', header, ' || size > length', ''),
    ]
    with tempfile.TemporaryDirectory() as t:
        code, out = run(header, body, Path(t))
        print(out, end='')
        if code != 0:
            return 1
        caught = 0
        for name, where, old, new in changes:
            if where.count(old) != 1:
                print('NOT IN THE SOURCE: %s' % name)
                continue
            if name.startswith('leaves'):  # (the line goes whole)
                line = next(x for x in where.splitlines() if old in x)
                changed = where.replace(line, '      (void)0;')
            else:
                changed = where.replace(old, new)
            code, out = run(changed if where is header else header, changed if where is body else body, Path(t))
            if code == 1:
                caught += 1
            else:
                print('NOT CAUGHT: %s %s' % (name, out if code is None else ''))
        print('Changes caught: %d/%d' % (caught, len(changes)))
        return caught != len(changes)


if __name__ == '__main__':
    sys.exit(main())
