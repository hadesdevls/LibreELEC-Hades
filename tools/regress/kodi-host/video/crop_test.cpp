// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// crop_test.cpp (2.0): the part of the picture that a file says is shown (ContainerCrop.h: Matroska's PixelCrop,
// which FFmpeg's demuxer gives as AV_PKT_DATA_FRAME_CROPPING, four little-endian 32-bit numbers: top, bottom, left,
// right, in the order matroska_parse_tracks() writes them), and the parts of the tree that show it:
//  - the side data read: a scope film cropped above and below, the order of the four numbers, side data that is
//    short, a crop that leaves no picture (also by exactly nothing), numbers no picture has;
//  - the display size of the part: square pixels, a DVD picture of 16:9 (its pixels as wide as the whole picture's),
//    and at a forced aspect ratio (the demuxer's, of the part);
//  - a display size of the whole picture kept for the part (DisplaySizeOfTheWhole()): a scope film and a pillarbox
//    whose display size stretches the part back to the shape of the whole, given reduced or not; not the display size
//    of the part, a DVD of 16:9 with its own pixels, no crop, a crop that keeps the shape, no sample aspect ratio;
//  - the source: the demuxer reads it and gives the aspect ratio of the part, the stream information and the picture
//    carry it, VideoPlayer gives it to 2D pictures of the stream's size, the render manager gives it to the
//    renderer before Configure() and to the overlays, the renderer draws the part as its source rectangle in 2D and
//    keeps the display size of the file, the zoom to the active area is not drawn over it, an overlay placed in the
//    whole picture is moved with it.
// Built with -DOLD_RULE no crop is read, as before (the picture whole), which must fail.
// Prints FAIL lines, then "CROP PASSED|FAILED (<n> failed)".
#include "cores/VideoPlayer/ContainerCrop.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
namespace C = KODI::CONTAINER_CROP;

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
bool Has(const std::string& text, const std::string& what)
{
  return text.find(what) != std::string::npos;
}
// the text of a function, from its signature to the next line that closes a function
std::string Body(const std::string& text, const std::string& signature)
{
  const size_t at = text.find(signature);
  if (at == std::string::npos)
    return {};
  const size_t end = text.find("\n}\n", at);
  return text.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

std::vector<uint8_t> SideData(uint32_t top, uint32_t bottom, uint32_t left, uint32_t right)
{
  std::vector<uint8_t> data;
  for (uint32_t v : {top, bottom, left, right})
    for (int i = 0; i < 4; ++i)
      data.push_back(static_cast<uint8_t>(v >> (8 * i)));
  return data;
}

C::Crop Parse(const std::vector<uint8_t>& data, size_t size, int width, int height)
{
#ifdef OLD_RULE
  // (before: nothing read, the picture whole)
  (void)data;
  (void)size;
  (void)width;
  (void)height;
  return {};
#else
  return C::FromSideData(data.data(), size, width, height);
#endif
}
} // namespace

int main()
{
#ifdef OLD_RULE
  std::printf("the rule before (OLD_RULE: no crop read): it must fail\n");
#endif
  // --- the side data
  const std::vector<uint8_t> scope = SideData(140, 140, 0, 0);
  const C::Crop film = Parse(scope, scope.size(), 1920, 1080);
  check(film == C::Crop{0, 140, 0, 140}, "a scope film cropped above and below: 140 rows each");
  const std::vector<uint8_t> order = SideData(1, 2, 3, 4);
  const C::Crop o = Parse(order, order.size(), 1920, 1080);
  check(o.top == 1 && o.bottom == 2 && o.left == 3 && o.right == 4,
        "the four numbers are top, bottom, left, right");
  check(!C::FromSideData(scope.data(), 15, 1920, 1080).Any() && !C::FromSideData(nullptr, 16, 1920, 1080).Any(),
        "side data that is short, or none: no crop");
  const std::vector<uint8_t> all = SideData(0, 0, 960, 960);
  const std::vector<uint8_t> more = SideData(600, 600, 0, 0);
  check(!C::FromSideData(all.data(), all.size(), 1920, 1080).Any() &&
            !C::FromSideData(more.data(), more.size(), 1920, 1080).Any(),
        "a crop that leaves no picture (by exactly nothing, or less): no crop");
  const std::vector<uint8_t> huge = SideData(0xffffffffu, 0, 0, 0);
  const std::vector<uint8_t> big = SideData(1u << 16, 0, 0, 0);
  check(!C::FromSideData(huge.data(), huge.size(), 1920, 1080).Any() &&
            !C::FromSideData(big.data(), big.size(), 1920, 1080).Any(),
        "numbers that no picture has: no crop");
  check(C::For(C::Crop{0, 140, 0, 140}, 1920, 1080) == C::Crop{0, 140, 0, 140} &&
            !C::For(C::Crop{0, 140, 0, 140}, 1920, 280).Any(),
        "For(): the crop where it leaves a picture of the size, none otherwise");

  // --- the display size of the part
  const C::Size square = C::ShownDisplaySize(film, 1920, 1080, 1920, 1080);
  check(square.width == 1920 && square.height == 800,
        "square pixels: the scope film shown at 1920x800 (" + std::to_string(square.width) + "x" +
            std::to_string(square.height) + ")");
  // (a DVD picture of 16:9, 720x576 displayed as VideoPlayer gives it, 720x405, with 8 columns off each side: its
  // pixels keep their shape, 704 of them at 576 rows are 1.738:1)
  const C::Size dvd = C::ShownDisplaySize(C::Crop{8, 0, 8, 0}, 720, 576, 720, 405);
  const double dvdAspect = static_cast<double>(dvd.width) / dvd.height;
  check(dvd.width == 704 && dvdAspect > 1.735 && dvdAspect < 1.741,
        "a DVD picture of 16:9 cropped at its sides: its pixels keep their shape (" + std::to_string(dvd.width) +
            "x" + std::to_string(dvd.height) + ")");
  const C::Size forced = C::ShownSizeAt(film, 1920, 1080, 2.4);
  check(forced.width == 1920 && forced.height == 800, "at the forced aspect ratio of the part (2.4): 1920x800");
  const C::Size none = C::ShownDisplaySize(C::Crop{}, 1920, 1080, 1920, 1080);
  check(none.width == 1920 && none.height == 1080, "no crop: the display size as it is");

  // --- a display size of the whole picture kept for the part
  // (a UHD scope film cropped 276 rows above and below, its display size left at 3840x2160: FFmpeg's sample aspect
  // ratio, cropped height x display width : cropped width x display height, is 1608:2160 = 67:90; with 1920x1080 it
  // is the same, given here as it is before av_reduce())
  const C::Crop uhd{0, 276, 0, 276};
  check(C::DisplaySizeOfTheWhole(uhd, 3840, 2160, 67, 90) &&
            C::DisplaySizeOfTheWhole(uhd, 3840, 2160, 1608 * 1920, 3840 * 1080),
        "a scope film whose display size is the whole picture's (67:90 pixels): the display size of the whole");
  check(C::DisplaySizeOfTheWhole(C::Crop{240, 0, 240, 0}, 1920, 1080, 4, 3),
        "a pillarbox, 1440x1080 at 4:3 pixels: the display size of the whole");
  check(!C::DisplaySizeOfTheWhole(uhd, 3840, 2160, 1, 1),
        "the display size of the part (square pixels): not the whole's");
  check(!C::DisplaySizeOfTheWhole(C::Crop{8, 0, 8, 0}, 720, 576, 16, 11),
        "a DVD of 16:9 cropped at its sides, with its own pixels: not the whole's");
  check(!C::DisplaySizeOfTheWhole(C::Crop{}, 3840, 2160, 67, 90) &&
            !C::DisplaySizeOfTheWhole(C::Crop{960, 540, 960, 540}, 3840, 2160, 1, 1) &&
            !C::DisplaySizeOfTheWhole(uhd, 3840, 2160, 0, 1) && !C::DisplaySizeOfTheWhole(uhd, 3840, 2160, 67, 0),
        "no crop, a crop that keeps the shape, no sample aspect ratio: nothing");

  // --- the source of the tree
  const std::string demux = Read("xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp");
  check(Has(demux, "AV_PKT_DATA_FRAME_CROPPING)})") &&
            Has(demux, "st->crop = KODI::CONTAINER_CROP::FromSideData(cropping->data, cropping->size, st->iWidth,"),
        "the demuxer reads the crop of the stream's side data");
  check(Has(demux, "          st->fAspect *=\n              static_cast<double>(KODI::CONTAINER_CROP::ShownWidth("
                   "st->crop, st->iWidth)) /\n              KODI::CONTAINER_CROP::ShownHeight(st->crop, st->iHeight);"),
        "the demuxer gives the display aspect ratio of the part");
  {
    const size_t select = demux.find("        st->fAspect = SelectAspect(pStream, st->bForcedAspect);\n");
    const size_t whole = demux.find("        if (m_bMatroska && st->crop.Any() &&\n"
                                    "            !av_dict_get(pStream->metadata, \"stereo_mode\", nullptr, 0) &&\n"
                                    "            KODI::CONTAINER_CROP::DisplaySizeOfTheWhole(st->crop, st->iWidth, "
                                    "st->iHeight,\n");
    const size_t part = demux.find("          st->fAspect *=\n");
    check(select != std::string::npos && whole != std::string::npos && part != std::string::npos &&
              select < whole && whole < part &&
              Has(demux, "              ? av_q2d(codec)\n                            : 1.0;"),
          "a Matroska file in 2D that gives the part the display size of the whole: the pixels of the codec, else "
          "square ones, before the aspect ratio of the part");
  }
  const std::string info = Read("xbmc/cores/VideoPlayer/DVDStreamInfo.cpp");
  check(Has(info, "    crop = stream->crop;") && Has(info, "  crop = right.crop;") &&
            Has(info, "  || crop != right.crop") && Has(info, "  crop = {};"),
        "the stream information carries it");
  const std::string pic = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodec.cpp");
  check(Has(Body(pic, "bool VideoPicture::IsSameParams("), "this->crop == pic.crop") &&
            Has(Body(pic, "void VideoPicture::Reset()"), "  crop = {};"),
        "a picture carries it: compared, and cleared");
  const std::string vpv = Read("xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp");
  check(Has(vpv, "      const bool sameSize{width == m_hints.width && height == m_hints.height};") &&
            Has(vpv, "          sameSize ? KODI::CONTAINER_CROP::For(m_hints.crop, width, height)"),
        "VideoPlayer: only for a picture of the stream's size");
  check(Has(vpv, "      if (crop.Any() && !stereo)\n") && Has(vpv, "        m_picture.crop = crop;\n"),
        "VideoPlayer: only for a 2D picture");
  check(Has(vpv, "            ? KODI::CONTAINER_CROP::ShownSizeAt(crop, width, height, m_fForcedAspectRatio)"),
        "VideoPlayer: the display size of the part at the forced aspect ratio");
  check(Has(vpv, "    if (m_picture.crop.Any() && m_picture.iDisplayHeight > 0)\n") &&
            Has(vpv, "      if (m_processInfo.GetVideoDAR() != aspect)\n"
                     "        m_processInfo.SetVideoDAR(aspect);\n") &&
            Has(vpv, "    else if (m_cropAspectSet && m_picture.iDisplayHeight > 0)\n"),
        "VideoPlayer: the player's information gives the aspect ratio of the part, and that of the whole "
        "picture again without it");
  const std::string rm = Read("xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp");
  const size_t given = rm.find("  m_pRenderer->SetContainerCrop(m_pConfigPicture->crop);");
  const size_t configured = rm.find("m_pRenderer->Configure(*m_pConfigPicture, m_fps, m_orientation);");
  check(given != std::string::npos && configured != std::string::npos && given < configured,
        "the render manager gives it to the renderer before Configure()");
  std::string::size_type at = 0;
  int overlays = 0;
  while ((at = rm.find("m_overlays.SetContainerCrop(m_pRenderer->ContainerCropShown());", at)) != std::string::npos)
  {
    ++overlays;
    ++at;
  }
  check(overlays == 2 && Has(rm, "  m_overlays.SetContainerCrop({});\n  m_overlays.SetVideoRect(view, view, view);"),
        "the render manager gives the crop drawn to the overlays (none without a picture)");
  const std::string base = Read("xbmc/cores/VideoPlayer/VideoRenderers/BaseRenderer.cpp");
  const std::string area = Body(base, "void CBaseRenderer::ManageRenderArea()");
  check(Has(area, "  if (m_crop.Any() && CONF_FLAGS_STEREO_MODE_MASK(m_iFlags) == 0 &&") &&
            Has(area, "    m_sourceRect.x1 = static_cast<float>(m_crop.left);\n"
                      "    m_sourceRect.y1 = static_cast<float>(m_crop.top);\n") &&
            Has(area, "    m_sourceRect.x2 = static_cast<float>(static_cast<int>(m_sourceWidth) - m_crop.right);\n"
                      "    m_sourceRect.y2 = static_cast<float>(static_cast<int>(m_sourceHeight) - m_crop.bottom);"),
        "the renderer draws the part as its source rectangle, in 2D");
  check(Has(Body(base, "void CBaseRenderer::CalculateFrameAspectRatio("),
            "  if (m_crop.Any())\n  {\n"
            "    const float shownWidth = static_cast<float>(static_cast<int>(m_sourceWidth) - m_crop.left - m_crop.right);\n"
            "    const float shownHeight = static_cast<float>(static_cast<int>(m_sourceHeight) - m_crop.top - m_crop.bottom);\n"
            "    m_sourceFrameRatio = KODI::SQUARE_PIXELS::Shape(m_sourceFrameRatio, shownWidth, shownHeight);\n"
            "    return;\n  }\n"),
        "the renderer keeps the display size of the file (no correction of DVD sizes)");
  check(Has(Body(base, "bool CBaseRenderer::ZoomToActiveArea("),
            "  else if (m_cropShown.Any())\n    off = ACTIVEAREA::OFF_CROPPED;"),
        "the zoom to the active area is not drawn over it");
  const std::string ov = Read("xbmc/cores/VideoPlayer/VideoRenderers/OverlayRenderer.cpp");
  check(Has(ov, "      if (o->m_pos == COverlay::POSITION_ABSOLUTE)\n      {\n"
                "        state.x -= static_cast<float>(m_crop.left);\n"
                "        state.y -= static_cast<float>(m_crop.top);\n      }"),
        "an overlay placed in the whole picture is moved with the part");

  if (failures == 0)
    std::printf("CROP PASSED\n");
  else
    std::printf("CROP FAILED (%d failed)\n", failures);
  return failures == 0 ? 0 : 1;
}
