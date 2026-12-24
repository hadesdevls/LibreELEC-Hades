// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// activearea3d_test.cpp (issue #63): the zoom to the active area of a Dolby Vision video is never applied to a picture
// of two views, and is applied to the base view of one shown in 2D as to any picture in 2D. The renderer gives the zoom
// the stereo flags of the picture (CBaseRenderer::ManageRenderArea(): CONF_FLAGS_STEREO_MODE_MASK(m_iFlags)), which it
// sets from the picture's stereo mode (CLinuxRendererGLES: GetFlagsStereoMode(picture.stereoMode)); the decoder gives a
// frame of MVC or MV-HEVC with its two views packed side by side PACKED_STEREO_MODE, and the base view alone
// BASE_ONLY_STEREO_MODE (MultiviewChoice.h). Kodi's RenderFlags.cpp is compiled with the test; the gate of
// CBaseRenderer::ZoomToActiveArea(), which no host test runs, is read in the source of KODI_TREE.

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "cores/VideoPlayer/MultiviewChoice.h"
#include "cores/VideoPlayer/VideoRenderers/RenderFlags.h"

#include <gtest/gtest.h>

namespace
{
std::string ReadSource(const char* path)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + path);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}
} // namespace

TEST(ActiveAreaThreeD, APackedFrameOfTwoViewsHasStereoFlags)
{
  EXPECT_NE(CONF_FLAGS_STEREO_MODE_MASK(GetFlagsStereoMode(KODI::MULTIVIEW::PACKED_STEREO_MODE)), 0u);
}

TEST(ActiveAreaThreeD, TheBaseViewAloneHasNone)
{
  EXPECT_EQ(CONF_FLAGS_STEREO_MODE_MASK(GetFlagsStereoMode(KODI::MULTIVIEW::BASE_ONLY_STEREO_MODE)), 0u);
}

TEST(ActiveAreaThreeD, AnyStereoFlagTurnsTheZoomOff)
{
  const std::string base = ReadSource("xbmc/cores/VideoPlayer/VideoRenderers/BaseRenderer.cpp");
  const std::string gles = ReadSource("xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp");
  ASSERT_FALSE(base.empty());
  ASSERT_FALSE(gles.empty());
  // the flags of the picture, from its stereo mode
  EXPECT_NE(gles.find("GetFlagsChromaPosition(picture.chroma_position) | GetFlagsStereoMode(picture.stereoMode);"),
            std::string::npos);
  // their stereo part given to the zoom
  EXPECT_NE(base.find("unsigned int stereo_mode  = CONF_FLAGS_STEREO_MODE_MASK(m_iFlags);"), std::string::npos);
  EXPECT_NE(base.find("if (ZoomToActiveArea(stereo_mode, inputFrameRatio))"), std::string::npos);
  // and any of it keeps Kodi's own place of the picture
  // (3.0: but for the shape of the user's screen, whose area is the one of each eye: ScreenShape.h)
  EXPECT_NE(base.find("  else if ((stereoMode != 0 && !m_shaped) || m_renderOrientation != 0)\n    off = ACTIVEAREA::OFF_3D;\n"),
            std::string::npos);
}
