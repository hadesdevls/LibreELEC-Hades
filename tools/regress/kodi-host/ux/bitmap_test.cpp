// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Drive the bitmap renderer through the placement it uses for the GUI
// and for HDR overlays. The input is a set of synthetic decoded images.

#include "cores/VideoPlayer/VideoRenderers/OverlayShape.h"
#include "cores/VideoPlayer/VideoRenderers/StereoPictureDepth.h"
#include "cores/VideoPlayer/VideoRenderers/SubtitleBars.h"
#include "rendering/RenderSystemTypes.h"
#include "utils/Geometry.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

struct RESOLUTION_INFO
{
  float fPixelRatio{1};
  int iSubtitles{1080};
  struct { int top{0}; } Overscan;
};

struct CGraphicContext
{
  RESOLUTION_INFO resolution;
  RenderStereoMode mode{RenderStereoMode::OFF};
  RenderStereoView eye{RenderStereoView::OFF};
  bool fullScreen{true};
  bool hdr{false};

  RESOLUTION_INFO GetResInfo() const { return resolution; }
  RenderStereoMode GetStereoMode() const { return mode; }
  RenderStereoView GetStereoView() const { return eye; }
  bool IsFullScreenVideo() const { return fullScreen; }
  bool IsHdrComposite() const { return hdr; }
  CGraphicContext& GetGfxContext() { return *this; }
};

CGraphicContext display;

struct CSettings
{
  static constexpr int SETTING_SUBTITLES_STEREOSCOPICDEPTH = 1;
  int GetInt(int) const { return 7; }
  CSettings* GetSettings() { return this; }
};

struct CServiceBroker
{
  static CGraphicContext* GetWinSystem() { return &display; }
  static CSettings* GetSettingsComponent()
  {
    static CSettings settings;
    return &settings;
  }
};

namespace PROJECTOR
{
double SafeBand() { return 2.40; }
} // namespace PROJECTOR

struct CDVDOverlayImage
{
  int source_width{1920}, source_height{1080}, width{128}, height{48}, linesize{128};
  int x{896}, y{0};
  std::vector<uint32_t> palette{0, 0xffffffff};
  std::vector<uint8_t> pixels;
};

constexpr int PIXEL_ASHIFT = 24; // Generic x86-64
constexpr int LOGINFO = 0;
struct CLog
{
  template<class... T>
  static void Log(const T&...) {}
};
struct StringUtils
{
  template<class... T>
  static std::string Format(const T&...) { return {}; }
};

using namespace KODI;

#include "bitmap_fixture.h"

namespace
{
using SUBTITLES::Align;
using SUBTITLES::BARS::Mode;
int failed{0};

void Check(bool ok, const char* label)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", label);
  if (!ok)
    ++failed;
}

bool Near(float actual, float expected)
{
  return std::abs(actual - expected) < 0.002f;
}

struct Picture : CRenderer
{
  Picture()
  {
    display = {};
    m_barsMarginPerc = 2.0f;
    Wide();
  }

  void Wide(Mode mode = Mode::IN_PICTURE, int bar = 138, bool menu = false)
  {
    const SUBTITLES::BARS::Bar edge{1080, bar, nullptr};
    SetSubtitleBars(mode != Mode::POSITION, edge, menu, mode == Mode::IN_PICTURE, edge);
  }

  std::shared_ptr<COverlay> Line(int y, int height = 48, int padding = 0)
  {
    CDVDOverlayImage image;
    image.height = height + padding * 2;
    image.y = y - padding;
    image.pixels.assign(image.height * image.linesize, 0);
    std::fill_n(image.pixels.begin() + padding * image.linesize, height * image.linesize, 1);
    auto o = std::make_shared<COverlay>();
    o->Geometry(image, m_rs);
    o->m_contentInset = MeasureContentInset(image);
    o->m_isBitmapSubtitle = true;
    o->m_subtitleStream = 1;
    o->m_isHDROverlay = display.hdr;
    m_buffers[0].push_back({o});
    return o;
  }

  std::vector<CRect> Draw()
  {
    std::vector<CRect> result;
    for (const auto& item : ResolveRenderItems(0, display.hdr))
      result.push_back(GetContentRect(*item.overlay, item.state));
    return result;
  }

  CRect One(int y, int height = 48, int padding = 0)
  {
    m_buffers[0].clear();
    Line(y, height, padding);
    return Draw().at(0);
  }
};

void Bounds()
{
  CDVDOverlayImage o;
  o.width = 9;
  o.height = 5;
  o.linesize = 13;
  o.palette = {0x00ffffff, 0x01000000};
  o.pixels.assign(o.height * o.linesize, 1);
  for (int y = 0; y < o.height; ++y)
    std::fill_n(o.pixels.begin() + y * o.linesize, o.width, 0);
  o.pixels[0] = 255;
  o.pixels[o.linesize + 4] = 1;
  o.pixels[2 * o.linesize + 1] = 1;
  o.pixels[2 * o.linesize + 6] = 1;
  o.pixels[3 * o.linesize + 4] = 1;
  const auto indexed = MeasureContentInset(o);
  Check(Near(indexed.left, 1.0f / 9) && Near(indexed.right, 2.0f / 9) &&
            Near(indexed.top, 0.2f) && Near(indexed.bottom, 0.2f),
        "middle rows extend both edges without counting padding or missing colors");

  o.palette.clear();
  o.linesize = o.width * 4 + 1;
  o.pixels.assign((o.height - 1) * o.linesize + o.width * 4, 0);
  const uint32_t faint = 0x01000000;
  std::memcpy(o.pixels.data() + 3 * o.linesize + 8, &faint, sizeof(faint));
  const auto single = MeasureContentInset(o);
  Check(Near(single.left, 2.0f / 9) && Near(single.right, 6.0f / 9) &&
            Near(single.top, 0.6f) && Near(single.bottom, 0.2f),
        "a single faint pixel on an unaligned row counts without trailing padding");

  const auto untrimmed = [&o]
  {
    const auto inset = MeasureContentInset(o);
    return inset.left == 0 && inset.right == 0 && inset.top == 0 && inset.bottom == 0;
  };
  o.pixels.pop_back();
  Check(untrimmed(), "a partial last row provides no bounds");
  o.linesize = o.width * 4 - 1;
  Check(untrimmed(), "overlapping rows provide no bounds");
  o.linesize = o.width * 4;
  std::fill(o.pixels.begin(), o.pixels.end(), 0);
  Check(untrimmed(), "an empty image has no bounds");

  Picture p;
  auto line = p.Line(860);
  display.hdr = true;
  const auto gui = p.ResolveRenderItems(0, false);
  const auto area = p.m_subtitleArea;
  const auto hdr = p.ResolveRenderItems(0, true);
  Check(gui.size() == 1 && area && hdr.empty() && hdr.capacity() == 0 &&
            p.m_subtitleArea == area,
        "an empty HDR pass preserves GUI geometry without reserving items");
  line->m_isHDROverlay = true;
  const auto other = p.ResolveRenderItems(0, false);
  Check(other.empty() && other.capacity() == 0 && p.ResolveRenderItems(0, true).size() == 1,
        "an empty GUI pass leaves the HDR subtitle for its own plane");
}

void Inside()
{
  // 1080 rows with 138 on either side of the picture. The ordinary
  // bottom line is 1027. With a 2% margin inside the picture it is 921.
  Picture p;
  Check(Near(p.One(780).y2, 828), "the disc keeps a line inside the picture");
  Check(Near(p.One(894).y2, 942), "the authored edge may touch the picture edge");
  Check(Near(p.One(895).y2, 921), "one row in the bar raises the line");
  Check(Near(p.One(30).y1, 159), "a sign in the upper bar moves down");
  Check(Near(p.One(139).y1, 139), "an authored sign just inside stays");
  p.m_bitmapPosition = true;
  Check(Near(p.One(780).y2, 921), "a new position cannot move dialogue into the bar");
  p.m_subtitleAlign = Align::BOTTOM_INSIDE;
  Check(Near(p.One(780).y2, 921), "a video with its own bars also protects Bottom of video");
  p.m_subtitleAlign = Align::BOTTOM_OUTSIDE;
  p.m_subtitlePosition = 942;
  Check(Near(p.One(780).y2, 942), "a position on the picture edge is kept");
  p.m_subtitlePosition = 943;
  Check(Near(p.One(780).y2, 921), "a position reaching one row into the bar is moved");
  p.m_subtitlePosition = 800;
  Check(Near(p.One(780).y2, 800), "a position inside the picture is kept");
  Check(Near(p.One(970).y2, 921), "a line authored in the bar still uses its own margin");
  p.m_subtitlePosition = 1027;
  p.m_barsMarginPerc = 0;
  p.m_bitmapZoomPerc = 150;
  display.hdr = true;
  const CRect zoom = p.One(780, 48, 74);
  Check(Near(zoom.y2, 939.84f) && Near(zoom.Height(), 72) && Near(zoom.Width(), 192) &&
            Near(zoom.x1, 864),
        "zoom and transparent padding preserve the gap and center in HDR");
  p.Wide(Mode::IN_PICTURE, 0);
  Check(Near(p.One(780).y2, 1027), "a full height scene restores the selected position");
  p.Wide();
  p.m_barsMarginPerc = 2;
  p.m_bitmapZoomPerc = 100;
  p.m_buffers[0].clear();
  p.Line(823);
  p.Line(50);
  p.Line(546);
  p.Line(760);
  const auto groups = p.Draw();
  Check(groups.size() == 4 && Near(groups[0].y2, 921) && Near(groups[3].y2, 858) &&
            Near(groups[1].y1, 159) && Near(groups[2].y2, 788.4f),
        "the translated sign and both dialogue blocks retain their order and spacing");
}

void Coordinates()
{
  Picture p;
  p.m_bitmapPosition = true;
  p.m_rs = {0, 0, 1920, 804};
  p.m_rd = {0, 138, 1920, 942};
  p.Wide(Mode::IN_PICTURE, 0);
  Check(Near(p.One(780).y2, 921), "a separate 1080p canvas stays inside a cropped film");
  p.m_subtitleAlign = Align::BOTTOM_INSIDE;
  Check(Near(p.One(780).y2, 889), "Bottom of video keeps the margin on the cropped film");
  p.m_subtitleAlign = Align::BOTTOM_OUTSIDE;
  p.m_rd = p.m_rv = {30, 70, 3870, 2230};
  p.m_rs = {0, 0, 1920, 1080};
  p.m_subtitlePosition = 2054 + 13;
  display.resolution.Overscan.top = 13;
  p.Wide();
  const auto large = p.One(780);
  Check(Near(large.y2, 70 + 1884 - 43) && Near(large.Height(), 96) && Near(large.x1, 30 + 1792),
        "a scaled image uses the view origin and the scaled bar margin");
  p.m_subtitlePosition = 1884 + 13;
  Check(Near(p.One(780).y2, 70 + 1884), "overscan is removed once at the boundary");

  Picture band;
  Check(SubtitleBand(band.m_rv) && Near(band.m_rv.y1, 140) && Near(band.m_rv.y2, 940),
        "a scope projector sets its visible band");
  band.m_bitmapsInView = true;
  Check(Near(band.One(970).y2, 940), "the lower line stays in the visible band");
  Check(Near(band.One(42).y1, 140), "the sign stays in the visible band");
  Check(Near(band.One(780).y2, 828), "the band leaves visible dialogue where it was");
}

void OtherPlacements()
{
  Picture p;
  p.Wide(Mode::POSITION);
  Check(Near(p.One(960).y2, 1008), "the defaults preserve the encoded position");
  p.m_bitmapPosition = true;
  Check(Near(p.One(780).y2, 1027), "the standard position still applies without bar placement");
  p.Wide(Mode::IN_BAR);
  Check(Near(p.One(780).y2, 1035), "outside the picture a line fits in the lower bar");
  Check(Near(p.One(731, 96).y2, 1059) && Near(p.One(780).y2, 1059),
        "one and two lines keep a common baseline in the bar");
  p.Wide(Mode::IN_BAR, 30);
  Check(Near(p.One(780).y2, 1027), "a narrow bar keeps the ordinary position");
  p.Wide(Mode::IN_PICTURE, 138, true);
  Check(Near(p.One(780).y2, 1027), "the disc menu suppresses bar placement");
  p.Wide();
  p.m_subtitleAlign = Align::MANUAL;
  p.m_subtitlePosition = 990;
  Check(Near(p.One(780).y2, 990), "manual calibration remains in control");
  p.m_subtitleAlign = Align::TOP_OUTSIDE;
  Check(Near(p.One(780).y1, 53), "Top of screen still takes precedence");
  p.m_subtitleAlign = Align::TOP_INSIDE;
  p.m_rd = {0, 138, 1920, 942};
  Check(Near(p.One(780).y1, 191), "Top of video still takes precedence");

  Picture disc;
  disc.m_bitmapPosition = true;
  disc.m_bitmapZoomPerc = 150;
  auto button = disc.Line(970);
  button->m_isBitmapSubtitle = false;
  button->m_isDiscMenu = true;
  Check(Near(disc.Draw().at(0).y2, 1018), "interactive graphics keep their coordinates");
  const CRect graphic = disc.One(280, 520);
  Check(Near(graphic.y1, 280) && Near(graphic.y2, 800) && Near(disc.One(780).y2, 828),
        "a graphic excludes its stream from zoom and repositioning");
  disc.m_buffers[0].clear();
  disc.Line(780)->m_subtitleStream = 2;
  Check(Near(disc.Draw().at(0).Height(), 72), "the next stream uses its own geometry");
}

void OppositeEdges()
{
  Picture p;
  p.m_bitmapPosition = true;
  p.Line(972);
  p.Line(40);
  p.m_barsMarginPerc = 2.0f;
  const auto usual = p.Draw();
  Check(usual.size() == 2 && Near(usual[0].y2, 921) && Near(usual[1].y1, 159),
        "two separate lines keep their requested margin when they fit");
  p.m_barsMarginPerc = 35.0f;
  const auto meeting = p.Draw();
  Check(meeting.size() == 2 && Near(meeting[0].y2, 598.8f) && Near(meeting[1].y1, 481.2f),
        "opposite margins cannot place both lines in the same rows");
  p.m_barsMarginPerc = 50.0f;
  p.m_bitmapZoomPerc = 150;
  const auto crossed = p.Draw();
  Check(crossed.size() == 2 && Near(crossed[0].y1 - crossed[1].y2, 21.6f) &&
            Near(crossed[0].Height(), 72) && Near(crossed[1].Height(), 72),
        "zoomed lines cannot exchange ends even at the largest margin");
  p.m_bitmapZoomPerc = 100;
  p.m_buffers[0].clear();
  p.Line(100);
  p.Line(565);
  p.Line(780);
  const auto stack = p.Draw();
  Check(stack.size() == 3 && Near(stack[1].y1 - stack[0].y2, 21.6f) &&
            Near(stack[2].y1 - stack[1].y2, 21.6f) && Near(stack[0].y1 + stack[2].y2, 1080),
        "the sign clears the entire lower stack after raising dialogue");
  p.m_buffers[0].clear();
  p.Line(180);
  p.Line(772);
  p.m_subtitlePosition = 142;
  const auto moved = p.Draw();
  Check(moved.size() == 2 && moved[0].y1 >= 138 && moved[1].y2 <= 942 &&
            Near(moved[1].y1 - moved[0].y2, 21.6f),
        "a saved move cannot put the sign on top of the dialogue");
  p.m_subtitlePosition = 1027;
  p.m_buffers[0].clear();
  p.Line(60, 320);
  p.Line(700, 320);
  p.Wide(Mode::IN_PICTURE, 216);
  const auto tight = p.Draw();
  Check(tight.size() == 2 && Near(tight[0].y1, 218.16f) && Near(tight[1].y2, 861.84f) &&
            tight[0].y2 <= tight[1].y1,
        "two tall blocks share the room before spilling into the bars");
}

void LargeBlocks()
{
  Picture p;
  p.m_bitmapPosition = true;
  p.m_barsMarginPerc = 50;
  Check(Near(p.One(572, 320).y1, 140.16f), "a large lower line avoids the opposite bar");
  Check(Near(p.One(60, 320).y2, 939.84f), "a large upper sign avoids the opposite bar");
  p.m_buffers[0].clear();
  p.Line(550, 136);
  p.Line(852, 136);
  const auto lower = p.Draw();
  Check(lower.size() == 2 && Near(lower[0].y1, 140.16f) && Near(lower[1].y1 - lower[0].y2, 21.6f),
        "a lower stack keeps its spacing near the opposite bar");
  p.Wide(Mode::IN_PICTURE, 244);
  p.m_buffers[0].clear();
  p.Line(30, 320);
  p.Line(711, 320);
  const auto full = p.Draw();
  Check(full.size() == 2 && Near(full[0].Height(), 320) && Near(full[1].Height(), 320) &&
            full[0].y2 <= full[1].y1 && full[0].y1 >= 0 && full[1].y2 <= 1080,
        "blocks taller than the active picture together keep their size and order");
  p.Wide(Mode::IN_PICTURE, 0);
  p.m_buffers[0].clear();
  p.m_subtitleVerticalMargin = 515;
  p.m_subtitlePosition = 617;
  p.Line(30);
  p.Line(820);
  const auto flat = p.Draw();
  Check(flat.size() == 2 && Near(flat[0].y1, 515) && Near(flat[1].y2, 617),
        "without bars the position settings stay in control");
}

void StationaryCenter()
{
  Picture p;
  p.m_bitmapPosition = true;
  p.m_barsMarginPerc = 35;
  p.m_bitmapZoomPerc = 150;
  p.Line(562);
  p.Line(824);
  const auto middle = p.Draw();
  Check(middle.size() == 2 && Near(middle[0].y1, 538) && Near(middle[0].y2, 610) &&
            middle[1].y1 >= middle[0].y2 && middle[1].y2 <= 942,
        "a zoomed block spanning the center stays clear of raised dialogue");
  p.Line(60);
  const auto both = p.Draw();
  Check(both.size() == 3 && Near(both[0].y1, 538) && both[2].y2 <= both[0].y1 &&
            both[1].y1 >= both[0].y2 && both[1].y2 <= 942,
        "a stationary center separates the two stacks");
  p.m_buffers[0].clear();
  p.Line(772);
  p.Line(974);
  p.m_barsMarginPerc = 2;
  p.m_bitmapZoomPerc = 100;
  const auto next = p.Draw();
  Check(next.size() == 2 && Near(next[1].y2, 921) && Near(next[0].y2, 719),
        "the next subtitle has no stale obstacle");
}

void ZoomedBand()
{
  Picture p;
  p.m_bitmapPosition = true;
  p.m_bitmapZoomPerc = 200;
  p.m_rd = {-960, -540, 2880, 1620};
  p.m_bitmapsInView = SubtitleBand(p.m_rv);
  p.m_subtitleVerticalMargin = 39;
  p.m_subtitlePosition = 761;
  p.Wide(Mode::IN_PICTURE, 0);
  const auto top = p.One(0, 201);
  Check(Near(top.y1, 140) && Near(top.Height(), 804),
        "a block taller than the projector band keeps the top edge");
  const auto bottom = p.One(879, 201);
  Check(Near(bottom.y2, 940) && Near(bottom.Height(), 804),
        "a block taller than the projector band keeps the bottom edge");
  const auto exact = p.One(879, 200);
  Check(Near(exact.y1, 140) && Near(exact.y2, 940), "a block exactly as tall as the band still fits");
}

void SeveralObjects()
{
  Picture p;
  p.m_bitmapPosition = true;
  for (int y : {615, 205, 0, 820, 1025, 410})
    p.Line(y, 32);
  const auto many = p.Draw();
  Check(many.size() == 6 && Near(many[2].y1, 159) && Near(many[1].y1, 212.6f) &&
            Near(many[5].y1, 266.2f) && Near(many[0].y2, 813.8f) && Near(many[3].y2, 867.4f) &&
            Near(many[4].y2, 921),
        "six separate groups keep their object indices and both anchors");
  p.m_buffers[0].clear();
  for (int y : {750, 773, 796, 819, 842, 865})
    p.Line(y, 18);
  const auto block = p.Draw();
  Check(block.size() == 6 && Near(block[0].y1, 788) && Near(block[5].y2, 921),
        "six close objects move as one block");
  p.m_buffers[0].clear();
  p.Line(30);
  p.Line(780);
  p.m_barsMarginPerc = 30.0f;
  p.m_subtitlePosition = 560;
  const auto adjacent = p.Draw();
  Check(adjacent.size() == 2 && Near(adjacent[0].y1, 462) && Near(adjacent[1].y2, 560),
        "separate positions a few rows apart stay where requested");
}

void Authored()
{
  Picture p;
  p.m_barsMarginPerc = 35;
  p.Line(40);
  p.Line(516);
  p.Line(970);
  const auto centered = p.Draw();
  Check(centered.size() == 3 && Near(centered[1].y1, 516) && Near(centered[1].y2, 564) &&
            centered[0].y2 <= centered[1].y1 && centered[2].y1 >= centered[1].y2,
        "a fixed sign at the center keeps raised dialogue below it");
  p.m_barsMarginPerc = 50;
  const auto crossed = p.Draw();
  Check(crossed.size() == 3 && Near(crossed[1].y1, 516) &&
            crossed[0].y2 <= crossed[1].y1 && crossed[2].y1 >= crossed[1].y2,
        "a fixed sign keeps both translated lines on their original sides");
  Check(Near(p.One(40, 320).y2, 939.84f), "a tall sign misses the opposite bar without stacking");
  Check(Near(p.One(677, 320).y1, 140.16f), "a tall line misses the opposite bar without stacking");
  p.m_buffers[0].clear();
  p.Line(40, 320);
  p.Line(700, 320);
  const auto tall = p.Draw();
  Check(tall.size() == 2 && tall[0].y1 >= 138 && tall[1].y2 <= 942 && tall[0].y2 <= tall[1].y1,
        "a raised line leaves room for the sign without stacking");
  p.Wide(Mode::IN_PICTURE, 216);
  const auto tight = p.Draw();
  Check(tight.size() == 2 && Near(tight[0].y1, 218.16f) && Near(tight[1].y2, 861.84f) &&
            tight[0].y2 <= tight[1].y1,
        "a narrow picture gives up spacing before covering a bar without stacking");
  p.Wide();
  p.m_buffers[0].clear();
  p.Line(80, 70);
  p.Line(328, 72);
  p.Line(676, 72);
  p.Line(960, 100);
  const auto several = p.Draw();
  Check(several.size() == 4 && several[0].y1 >= 138 && several[3].y2 <= 942 &&
            several[0].y2 <= several[1].y1 && several[1].y2 <= several[2].y1 &&
            several[2].y2 <= several[3].y1,
        "raising a line keeps all the groups above it clear of the upper bar");
  p.m_buffers[0].clear();
  p.Line(40);
  p.Line(516);
  const auto sign = p.Draw();
  Check(sign.size() == 2 && Near(sign[1].y1, 516) && sign[0].y2 <= sign[1].y1 && sign[0].y1 >= 138,
        "a fixed sign keeps the title above it even without dialogue");
  p.m_buffers[0].clear();
  p.Line(200);
  p.Line(516);
  p.Line(806);
  const auto kept = p.Draw();
  Check(kept.size() == 3 && Near(kept[0].y1, 200) && Near(kept[1].y1, 516) && Near(kept[2].y1, 806),
        "three authored positions inside the picture stay put");
}

void Cropped()
{
  Picture p;
  p.m_rs = CRect(0, 0, 1920, 804);
  p.m_rd.y1 = 138;
  p.m_rd.y2 = 942;
  p.Wide(Mode::IN_PICTURE, 0);
  p.m_barsMarginPerc = 50;
  p.m_bitmapZoomPerc = 200;
  const auto text = p.BarsPlace(320, "text", 540);
  Check(!text.above && text.why == SUBTITLES::BARS::WHY_PICTURE_TOO_SMALL,
        "a cropped film keeps the existing text layout");
  const auto oversized = p.BarsPlace(805, "picture", 540);
  Check(!oversized.above && oversized.why == SUBTITLES::BARS::WHY_PICTURE_TOO_SMALL,
        "no margin can fit a bitmap taller than the cropped film");
  Check(Near(p.One(32, 160).y2, 939.84f), "a cropped film gives a tall sign the available margin");
  Check(Near(p.One(854, 160).y1, 140.16f), "a cropped film gives tall dialogue the available margin");
  p.m_buffers[0].clear();
  p.Line(28);
  p.Line(244);
  p.Line(968);
  const auto result = p.Draw();
  Check(result.size() == 3 && Near(result[0].y1, 140.16f) && Near(result[1].y1, 356.16f) &&
            Near(result[2].y1, 468.24f),
        "an enlarged two-part sign clears the raised line on a cropped film");
}

void Stereo()
{
  for (bool vertical : {false, true})
  {
    Picture p;
    p.m_stereomode = vertical ? "top_bottom" : "left_right";
    display.mode = vertical ? RenderStereoMode::SPLIT_HORIZONTAL : RenderStereoMode::SPLIT_VERTICAL;
    display.resolution.fPixelRatio = vertical ? 0.5f : 2.0f;
    p.m_rs = {0, 0, 1920, 804};
    p.m_rv = p.m_rd = {0, 0, vertical ? 1920.0f : 960.0f, vertical ? 540.0f : 1080.0f};
    const bool noBand = !SubtitleBand(p.m_rv);
    p.m_subtitlePlaneOffset = 12;
    p.Line(965)->m_stereoView = DVDOverlayStereoView::LEFT;
    p.Line(960)->m_stereoView = DVDOverlayStereoView::RIGHT;
    display.eye = RenderStereoView::LEFT;
    const auto left = p.Draw();
    display.eye = RenderStereoView::RIGHT;
    const auto right = p.Draw();
    const float sx = vertical ? 1 : 0.5f;
    const float sy = vertical ? 0.5f : 1;
    Check(noBand && left.size() == 1 && right.size() == 1 &&
              Near(left[0].x1, 908 * sx) && Near(right[0].x1, 884 * sx) &&
              Near(left[0].y1, 965 * sy) && Near(right[0].y1, 960 * sy) &&
              Near(left[0].Height(), 48 * sy) && Near(right[0].Width(), 128 * sx),
          vertical ? "top and bottom retain each eye and depth" : "side by side retains each eye and depth");
    p.m_stereomode = vertical ? "bottom_top" : "right_left";
    p.m_bitmapPosition = true;
    p.m_subtitlePosition = vertical ? 514 : 1027;
    const auto placed = p.Draw();
    Check(placed.size() == 1 && Near(placed[0].y2, p.m_subtitlePosition) && !p.BarsApply(),
          vertical ? "the lower eye keeps its chosen position" : "the right eye keeps its chosen position");
    display.mode = RenderStereoMode::MONO;
    display.eye = RenderStereoView::LEFT;
    p.m_bitmapPosition = false;
    const auto mono = p.Draw();
    Check(mono.size() == 1 && Near(mono[0].x1, 896 * sx) && Near(mono[0].y1, 960 * sy),
          vertical ? "reversed top and bottom preview has no depth" : "reversed side by side preview has no depth");
  }
}

/*! The controls of the player over the foot of the picture, from 850 of 1080: what they would cover ends 12 above them */
void Controls()
{
  using namespace std::chrono_literals;
  Picture p;
  SUBTITLES::LIFT::CLift::Clock::time_point now{};
  const auto controls = [&](std::optional<float> top)
  {
    for (int i = 0; i < 3; ++i, now += 200ms)
      p.m_lift.Follow(top, now);
  };
  const auto items = [&] { return p.ResolveRenderItems(0, display.hdr); };
  p.Wide(Mode::POSITION);
  p.Line(200);
  p.Line(900);
  p.Line(960);
  Check(Near(p.Draw().at(2).y2, 1008), "without the controls a line is at its own place");
  controls(850.0f / 1080.0f);
  auto drawn = p.Draw();
  Check(Near(drawn.at(2).y2, 838), "the controls send a line up above them");
  Check(Near(drawn.at(1).y1, 730), "the other line of the subtitle goes with it, as far");
  Check(Near(drawn.at(0).y1, 200), "a sign in the upper part stays where the film needs it");
  const auto moved = items();
  Check(moved.at(0).lifted == 0 && moved.at(1).lifted == 170 && moved.at(2).lifted == 170,
        "how far each one went is said, for the bars of level 5");
  display.hdr = true;
  for (auto& e : p.m_buffers[0])
    e.overlay_dvd->m_isHDROverlay = true;
  Check(Near(p.Draw().at(2).y2, 838), "over HDR a line goes up the same way");
  display.hdr = false;
  for (auto& e : p.m_buffers[0])
    e.overlay_dvd->m_isHDROverlay = false;
  controls({});
  Check(Near(p.Draw().at(2).y2, 1008), "a line comes back when the controls go");
  controls(850.0f / 1080.0f);
  Check(Near(p.One(700).y2, 748), "a line that is higher than the controls does not move");
  p.Wide();
  Check(Near(p.One(970).y2, 838), "a line put inside the picture goes up from there");
  p.m_buffers[0].clear();
  p.Line(300, 700);
  Check(Near(p.Draw().at(0).y1, 300), "a page as high as the screen does not move");
  p.m_buffers[0].clear();
  p.Line(900);
  p.Line(100)->m_isBitmapSubtitle = false;
  p.m_covered = true;
  const auto under = items();
  Check(under.at(0).covered && !under.at(1).covered,
        "under the player information a subtitle is not drawn, and another image is");
  p.m_covered = false;
  Check(!items().at(0).covered, "without the player information the subtitle is drawn");
}
} // unnamed namespace

int main()
{
  Bounds();
  Inside();
  Coordinates();
  OtherPlacements();
  OppositeEdges();
  LargeBlocks();
  StationaryCenter();
  ZoomedBand();
  SeveralObjects();
  Authored();
  Cropped();
  Stereo();
  Controls();
  std::printf("BITMAP %s (%d failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
