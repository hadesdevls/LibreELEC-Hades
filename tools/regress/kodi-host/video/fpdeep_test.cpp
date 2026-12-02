// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// fpdeep_test.cpp (1.3, points 97 and 28, issue #33): the rules of FramePackedOwn.h and LinkDepth.h of the tree under
// test for a video of more than 8 bits in a frame-packed mode of nvidia-drm.
//  - FP_OWN::DeepEyesFormats(): of the formats that a plane takes, those of 10 bits and 4 bytes a pixel (AR30, XR30,
//    AB30, XB30), in the plane's order, once each; never half floats nor 8 bits
//  - FP_OWN::EyesBits(): the buffers of the eyes are of 8 or 10 bits
//  - FP_OWN::TryDeep(): only for a video of more than 8 bits, with OpenGL ES, on a driver that makes the eyes of one
//    buffer, and not where a commit with them was refused before on that display
//  - ModeChangeContent() with LinkDepthFor(): the sequence of issue #33 (a mode of frame packing set during a video of
//    HDR10 whose pictures went out, a buffer of 8 bits, an HDMI link that holds SDR at 8): one change of the link,
//    with the mode, where there were two (8 bits with the mode, 12 with the next picture, about 150 ms later); with
//    Kodi's own buffers of 10 bits, one as well before the first picture; after the video, the GUI's change of mode as
//    before (SDR at 8)
// -DOLD_RULE: the rules before 1.3 (no buffers of 10 bits: the window's format alone, of 8 bits; a change of mode at
// the depth of the window's buffer): it must fail.
// Prints FAIL lines and "FPDEEP-TEST PASSED" or "FPDEEP-TEST FAILED (n)" last.
#include "windowing/gbm/FramePackedOwn.h"
#include "windowing/gbm/LinkDepth.h"

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

#include <drm_fourcc.h>

using namespace KODI::WINDOWING::GBM;

namespace
{
int failures = 0;
int checks = 0;

void check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

#if defined(OLD_RULE)
std::vector<uint32_t> DeepFormats(const std::vector<uint32_t>&)
{
  return {};
}
bool Eyes(int bits)
{
  return bits == 8;
}
bool Try(bool, bool, int, bool)
{
  return false;
}
LinkContent ModeContent(std::optional<LinkContent>, LinkContent current)
{
  return current;
}
#else
std::vector<uint32_t> DeepFormats(const std::vector<uint32_t>& active)
{
  return FP_OWN::DeepEyesFormats(active);
}
bool Eyes(int bits)
{
  return FP_OWN::EyesBits(bits);
}
bool Try(bool byOffsets, bool gles, int bits, bool refused)
{
  return FP_OWN::TryDeep(byOffsets, gles, bits, refused);
}
LinkContent ModeContent(std::optional<LinkContent> picture, LinkContent current)
{
  return ModeChangeContent(picture, current);
}
#endif

void Formats()
{
  // (a plane of nvidia-drm as the 615/620 drivers list it, and one with the formats twice; one of 8 bits alone)
  const std::vector<uint32_t> nvidia = {DRM_FORMAT_ARGB8888,    DRM_FORMAT_XRGB8888,    DRM_FORMAT_ABGR8888,
                                        DRM_FORMAT_XBGR8888,    DRM_FORMAT_ARGB2101010, DRM_FORMAT_XRGB2101010,
                                        DRM_FORMAT_ABGR2101010, DRM_FORMAT_XBGR2101010, DRM_FORMAT_ABGR16161616F,
                                        DRM_FORMAT_XBGR16161616F, DRM_FORMAT_RGB565};
  const std::vector<uint32_t> want = {DRM_FORMAT_ARGB2101010, DRM_FORMAT_XRGB2101010, DRM_FORMAT_ABGR2101010,
                                      DRM_FORMAT_XBGR2101010};
  check(DeepFormats(nvidia) == want, "DeepEyesFormats(): the four of 10 bits of a plane of nvidia-drm, in its order");
  std::vector<uint32_t> twice = nvidia;
  twice.insert(twice.end(), nvidia.begin(), nvidia.end());
  check(DeepFormats(twice) == want, "DeepEyesFormats(): each one once");
  const std::vector<uint32_t> abgrFirst = {DRM_FORMAT_XBGR2101010, DRM_FORMAT_ABGR16161616F, DRM_FORMAT_ARGB2101010};
  check(DeepFormats(abgrFirst) == std::vector<uint32_t>({DRM_FORMAT_XBGR2101010, DRM_FORMAT_ARGB2101010}),
        "DeepEyesFormats(): the plane's order kept, half floats left out");
  check(DeepFormats({DRM_FORMAT_ARGB8888, DRM_FORMAT_XRGB8888, DRM_FORMAT_ABGR16161616F}).empty(),
        "DeepEyesFormats(): nothing where the plane takes no format of 10 bits");
  check(DeepFormats({}).empty(), "DeepEyesFormats(): nothing of nothing");
  check(Eyes(8) && Eyes(10), "EyesBits(): 8 and 10 bits");
  check(!Eyes(16) && !Eyes(12) && !Eyes(0), "EyesBits(): no other depth (half floats: 8 bytes a pixel)");
}

void Offered()
{
  check(Try(true, true, 10, false), "TryDeep(): a video of 10 bits in a frame-packed mode of nvidia-drm, GLES");
  check(Try(true, true, 16, false), "TryDeep(): ... and one whose window would be of half floats");
  check(!Try(true, true, 8, false), "TryDeep(): not for a video of 8 bits (MVC): as before");
  check(!Try(false, true, 10, false), "TryDeep(): not where the driver does not make the eyes of one buffer");
  check(!Try(true, false, 10, false), "TryDeep(): not with desktop OpenGL");
  check(!Try(true, true, 10, true), "TryDeep(): not where a commit with them was refused before on that display");
}

// The link: what LinkDepthFor() does with each request, as CWinSystemGbm::QueueLinkDepth() applies it
struct Link
{
  LinkDepthOutput out{true, true, 12, false};
  uint64_t bpc = 8;
  int changes = 0;
  void Request(LinkContent content, bool setsHead)
  {
    const LinkDepthStep step = LinkDepthFor(out, content, 0, bpc, setsHead);
    if (step.maxBpc && *step.maxBpc != bpc)
    {
      bpc = *step.maxBpc;
      ++changes;
    }
  }
};

void Links()
{
  // Issue #33, the second opening of the 3D video: pictures of the video (HDR10) out, then the frame-packed mode,
  // with a buffer of 8 bits and no HDR metadata queued at that moment, then the next picture (HDR)
  {
    Link l;
    l.bpc = 12;
    const std::optional<LinkContent> picture = LinkContent::HDR;
    l.Request(ModeContent(picture, LinkContent::SDR), true); // the change of mode
    const int atMode = l.changes;
    l.Request(LinkContentOfPicture(true, true, true), false); // the next picture
    check(l.bpc == 12, "HDR10 video, a mode of frame packing during it: 12 bits on the link at the end");
    check(l.changes - atMode == 0,
          "HDR10 video, a mode of frame packing during it: the next picture changes the link no more (one change of "
          "mode, not two)");
    check(atMode == 0, "HDR10 video, a mode of frame packing during it: the link stays at 12 with the mode");
  }
  // The same before any picture of the video, with Kodi's own buffers of 10 bits: SDR of more than 8 bits from the
  // buffer, then HDR: one change
  {
    Link l;
    l.Request(ModeContent(std::nullopt, LinkContent::SDR_DEEP), true);
    const int atMode = l.changes;
    l.Request(LinkContentOfPicture(true, true, true), false);
    check(atMode == 1 && l.changes == 1, "HDR10 video, frame packing in buffers of 10 bits before its first picture: "
                                         "the link at 12 with the mode, unchanged by the picture");
  }
  // Unchanged: no video (the GUI's change of mode), SDR of 8 bits at 8
  {
    Link l;
    l.bpc = 8;
    l.Request(ModeContent(std::nullopt, LinkContent::SDR), true);
    check(l.bpc == 8 && l.changes == 0, "the GUI's change of mode without a video: SDR at 8, as before");
    check(ModeContent(std::nullopt, LinkContent::HDR) == LinkContent::HDR &&
              ModeContent(std::nullopt, LinkContent::SDR_DEEP) == LinkContent::SDR_DEEP,
          "without a video: what the output carries now, as before");
  }
  // An SDR video of 8 bits: a change of mode during it stays at 8, as its pictures do
  {
    Link l;
    l.bpc = 8;
    l.Request(ModeContent(LinkContent::SDR, LinkContent::SDR), true);
    l.Request(LinkContentOfPicture(true, false, false), false);
    check(l.bpc == 8 && l.changes == 0, "an SDR video of 8 bits: 8 with the mode and its pictures, as before");
  }
}
} // namespace

int main()
{
  Formats();
  Offered();
  Links();
  if (failures)
    std::printf("FPDEEP-TEST FAILED (%d of %d)\n", failures, checks);
  else
    std::printf("FPDEEP-TEST PASSED (%d checks)\n", checks);
  return failures ? 1 : 0;
}
