// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): when a picture that the bridge makes for the window is
// drawn at once into it and when into a texture (DVConversionWay.h): the first picture of a video, cadences of one, two
// and three refreshes a picture, a pause, a picture refused that waits, a place whose pixels are not those of the
// source, failures, and when the textures go. And in the source: that a picture that will be refused is told, and which
// pictures may be made as the pixels of the window.
#include "cores/VideoPlayer/VideoRenderers/DVConversionWay.h"

#include <cstdio>
#include <fstream>
#include <string>

using namespace DVBRIDGE;

static int g_failures;
static void Check(bool ok, const char* what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what);
    ++g_failures;
  }
}

// a file of the tree, its white space run together
static std::string Source(const char* path)
{
  std::ifstream file(std::string(KODI_TREE "/xbmc/") + path);
  std::string all, word;
  while (file >> word)
    all += word + ' ';
  return all;
}
static size_t Times(const std::string& in, const std::string& what)
{
  size_t n = 0;
  for (size_t at = in.find(what); at != std::string::npos; at = in.find(what, at + 1))
    ++n;
  return n;
}

// draws: how many times a picture is drawn, and how many of them at once, in that many pictures of so many refreshes
struct Drawn
{
  int all = 0, atOnce = 0;
};
static Drawn Play(CConversionWay& way, int pictures, const int* cadence, int length)
{
  Drawn d;
  for (int i = 0; i < pictures; ++i)
  {
    const bool direct = way.New(true, false);
    ++d.all;
    d.atOnce += direct;
    for (int k = 1; k < cadence[i % length]; ++k)
    {
      way.Repeated();
      d.all += direct && k == 1; // (drawn again into the texture that shows it from then on)
    }
  }
  return d;
}

int main()
{
  constexpr int ONE[] = {1}, TWO[] = {2}, PULLDOWN[] = {2, 3};
  {
    CConversionWay way;
    const Drawn d = Play(way, 1000, ONE, 1);
    Check(d.all == 1000 && d.atOnce == 999, "24 pictures a second at 24 Hz: all but the first at once");
  }
  {
    CConversionWay way;
    const Drawn d = Play(way, 1000, TWO, 1);
    Check(d.all == 1000 && d.atOnce == 0, "25 at 50 Hz: each drawn once, into the texture");
  }
  {
    CConversionWay way;
    const Drawn d = Play(way, 1000, PULLDOWN, 2);
    Check(d.all == 1000 && d.atOnce == 0, "24 at 60 Hz: each drawn once, into the texture");
  }
  {
    CConversionWay way;
    Play(way, 100, ONE, 1);
    Check(way.New(true, false), "at once before the pause");
    way.Repeated();
    way.Repeated();
    int kept = 0;
    while (kept < 1000 && !way.New(true, false))
      ++kept;
    Check(kept == CConversionWay::SETTLED, "after a repeat, a second and more of pictures into the texture");
    Check(way.New(true, false), "and then at once again");
  }
  {
    CConversionWay way;
    Play(way, 100, ONE, 1);
    Check(!way.New(true, true), "the picture before a refused one into the texture");
    Check(way.New(true, false), "and the one after it at once");
    Check(!way.New(false, false), "a place whose pixels are not those of the source: into the texture");
    way.Restart();
    Check(!way.New(true, false) && way.New(true, false), "another video: its first picture into the texture");
  }
  {
    Check(RefusedAhead(8, 7) && !RefusedAhead(7, 7) && !RefusedAhead(6, 7), "refused, by the order of the serials");
    Check(!RefusedAhead(0, 7) && !RefusedAhead(8, 0), "none refused, or a picture with no serial");
    Check(RefusedAhead(3, 0xFFFFFFFEu) && !RefusedAhead(0xFFFFFFFEu, 3), "and past the end of the count");
  }
  {
    CConversionWay way;
    way.New(true, false);
    int releases = 0, at = 0;
    for (int i = 1; i <= 1000; ++i)
    {
      way.New(true, false);
      if (way.Release())
        ++releases, at = i;
    }
    Check(releases == 1 && at == CConversionWay::RELEASE, "the textures go once, after ten seconds at once");
  }
  {
    CConversionWay way;
    way.New(true, false);
    way.Failed();
    way.Failed();
    way.Made();
    way.Failed();
    way.Failed();
    Check(way.Usable() && way.New(true, false), "failures that do not follow one another");
    way.Failed();
    Check(!way.Usable() && !way.New(true, false), "three in a row: not again");
    way.Made();
    way.Restart();
    way.New(true, false);
    Check(!way.New(true, false), "nor in the next video");
  }
  {
    Check(DrawnAtOnceExact(0, 0, 3840, 2160, 3840, 2160) && DrawnAtOnceExact(0, 0, 3840, 1600, 3840, 1600), "at its size");
    Check(DrawnAtOnceExact(0, 0, 1920, 1080, 3840, 2160) && DrawnAtOnceExact(0, 140, 1920, 940, 3840, 1600), "twice");
    Check(DrawnAtOnceExact(0, 0, 1920, 1080, 3840, 1080), "twice in one direction");
    Check(!DrawnAtOnceExact(0, 0, 1280, 720, 3840, 2160), "three times");
    Check(!DrawnAtOnceExact(0, 0, 3840, 2160, 1920, 1080), "half");
    Check(!DrawnAtOnceExact(0, 0, 3840, 2160, 3840, 2158) && !DrawnAtOnceExact(0, 0, 3840, 2160, 3838, 2160),
          "a row or two short");
    Check(!DrawnAtOnceExact(0.5f, 0, 1920.5f, 1080, 1920, 1080) && !DrawnAtOnceExact(0, 0.25f, 1920, 1080.25f, 1920, 1080),
          "from the middle of a pixel");
    Check(!DrawnAtOnceExact(0, 0, 0, 1080, 0, 1080), "nothing");
  }
  {
    CMenuPictures pictures;
    int first = 0, second = 0;
    for (int i = 1; i <= 2 * CMenuPictures::IDLE; ++i)
      if (pictures.Idle())
        (first ? second : first) = i;
    Check(first == CMenuPictures::IDLE && second == 2 * CMenuPictures::IDLE, "looked at again and again with nothing over it");
    for (int i = 1; i < CMenuPictures::IDLE; ++i)
      pictures.Idle();
    pictures.Used();
    Check(!pictures.Idle(), "a menu over it: from the start again");
    Check(CMenuPictures::Scarce(100ull << 20) && !CMenuPictures::Scarce(CMenuPictures::SCARCE), "little memory left, or enough");
    Check(!CMenuPictures::Scarce(0), "not known how much");
    Check(Times(Source("cores/VideoPlayer/VideoRenderers/DVBridgeGLES.cpp"),
                "if (!m_direct) m_menuPictures.Used(); else if (m_menuPictures.Idle())") == 1,
          "a native frame that is not drawn at once has something over it");
  }
  {
    CNativeDirect way;
    Check(!way.Failed() && !way.Failed() && way.Usable(), "two pictures that only the composed way draws");
    way.Made();
    Check(!way.Failed() && !way.Failed() && way.Usable(), "one drawn at once between them: from the start again");
    Check(way.Failed() && !way.Usable() && !way.ForGood(), "three in a row: composed, for this video");
    Check(!way.Failed(), "said once");
    way.Made();
    Check(!way.Usable(), "no way back within the video");
    way.Restart();
    Check(way.Usable(), "tried again in the next");
    Check(!way.Failed() && !way.Failed(), "with its own count");
    way.Restart();
    Check(!way.Failed() && !way.Failed() && way.Usable(), "failures of a video that ended are not of the next");
    Check(way.Failed() && way.ForGood(), "given up in a second video: until Kodi starts again");
    way.Restart();
    Check(!way.Usable(), "and not tried in the third");
    const std::string bridge = Source("cores/VideoPlayer/VideoRenderers/DVBridgeGLES.cpp"),
                      header = Source("cores/VideoPlayer/VideoRenderers/DVBridgeGLES.h");
    Check(Times(bridge, "void CDVBridgeGLES::Reset()") == 1 && Times(bridge, "m_nativeDirect.Restart();") == 1 &&
              bridge.find("m_nativeDirect.Restart();") > bridge.find("void CDVBridgeGLES::Reset()") &&
              bridge.find("m_nativeDirect.Restart();") - bridge.find("void CDVBridgeGLES::Reset()") < 1500,
          "the end of a native output is told");
    Check(Times(bridge, "if (packedFailed && m_prepared && m_nativeDirect.Failed())") == 1 &&
              Times(bridge, "else if (m_direct) m_nativeDirect.Made();") == 1,
          "only a picture that the composed way drew counts");
    Check(Times(bridge, "m_nativeDirect.Usable()") == 2 && Times(header, "m_nativeDirect.Usable()") == 1,
          "drawn, asked for and foretold by the same answer");
  }
  {
    const std::string renderer = Source("cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp"),
                      window = Source("windowing/gbm/WinSystemGbmGLESContext.cpp");
    Check(Times(renderer, "if (m_dvConvert && dvbridge_map_color_refused(picture.doviMetadata.Data(), "
                          "picture.doviMetadata.Size())) CDVBridgeGLES::ConversionWillRefuse(serial);") == 1,
          "a picture whose metadata are refused is told when it is given to the renderer");
    Check(Times(window, "return layer.stereo == 0 && m_stereoRole == KODI::UTILS::STEREO3D::Role::NONE && shiftX == 0 && "
                        "shiftY == 0 && DVBRIDGE::DrawnAtOnceExact(") == 1 &&
              Times(window, "ConversionOfWindow(layer, view, shiftX, shiftY) && !DVPlusMeasures());") == 1 &&
              Times(window, "ConversionOfWindow(layer, view, shiftX, shiftY));") == 1 &&
              Times(window, "SetConversionTarget(") == 3,
          "as the pixels of the window: no 3D, not moved, the same bytes, no HDR10+ measured; not the picture of the "
          "upscaler alone");
  }
  std::printf(g_failures ? "FAILED: %d\n" : "PASSED\n", g_failures);
  return g_failures != 0;
}

