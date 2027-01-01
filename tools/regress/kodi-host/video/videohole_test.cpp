// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// videohole_test.cpp (point 13 of 1.3): the video in a window (CGUIVideoControl) under the GUI composite. Where the
// GUI is drawn into a buffer of its own and put over the video (the composite into HDR, IsHdrComposite(), and into
// SDR of BT.2020, IsGuiComposite()), the control opens a hole in the GUI for the video drawn behind it. It opened it
// for HDR only: in SDR of BT.2020 (a video of BT.2020 primaries sent as it is, HDR mapped to SDR in BT.2020, and an
// HDR 3D video sent as SDR in BT.2020 by the choice for 3D video, Automatic by default) the video was drawn behind
// the GUI's opaque background. The rule is checked on each kind of composite (a model of the window system's two
// answers, WinSystemGbmGLESContext.h), and in the source. -DOLD_RULE takes IsHdrComposite(), which must fail.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}
std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
bool Has(const std::string& t, const std::string& w)
{
  return t.find(w) != std::string::npos;
}
// CWinSystemGbmGLESContext: IsHdrComposite() = compositing && !sdrWide, IsGuiComposite() = compositing; and while the
// menus of a second display are drawn (menus), into an FBO of their own in SDR: no HDR composite, and a composite
bool Hole(bool videoLayer, bool compositing, bool sdrWide, bool menus = false)
{
  const bool hdr = compositing && !sdrWide && !menus;
  const bool gui = compositing || menus;
#ifdef OLD_RULE
  (void)gui;
  return videoLayer || hdr;
#else
  (void)hdr;
  return videoLayer || gui;
#endif
}
} // namespace

int main()
{
  check(Hole(false, true, false), "HDR composite: a hole");
  check(Hole(false, true, true), "SDR of BT.2020 (also a 3D HDR video sent so by Automatic): a hole");
  check(!Hole(false, false, false), "no composite (SDR of BT.709, the video drawn first): no hole, as before");
  check(Hole(true, false, false), "a video layer of its own: a hole, as before");
  check(Hole(false, false, false, true) && Hole(false, true, false, true),
        "the menus of a second display, which the film is not in: a hole, whatever the first one shows");

  const std::string c = Read("xbmc/guilib/GUIVideoControl.cpp");
  check(Has(c, "if (appPlayer->IsRenderingVideoLayer() || CServiceBroker::GetWinSystem()->IsGuiComposite())") &&
            !Has(c, "IsHdrComposite()"),
        "GUIVideoControl.cpp: the hole for every composite");
  const std::string h = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.h");
  check(Has(h, "bool IsHdrComposite() const override { return m_guiCompositing && !m_compositeSdrWide && !m_menusDrawing; }") &&
            Has(h, "bool IsGuiComposite() const override { return m_guiCompositing || m_menusDrawing; }"),
        "the window system's two answers are those of the model");
  std::printf("%s (%d failed)\n", failures ? "VIDEO-HOLE FAILED" : "VIDEO-HOLE PASSED", failures);
  return failures != 0;
}
