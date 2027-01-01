/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Feed the real VAAPI processor two fields per input. Refuse a call on
 * the second field, then check the very next output and every release.
 */
#pragma once

#include <optional>
#include <set>

namespace OutputTest::VppTest
{
constexpr int VS_INTERLACEMETHOD_NONE = 0;
constexpr unsigned DVD_CODEC_CTRL_SKIPDEINT = 8, VA_DEINTERLACING_BOTTOM_FIELD_FIRST = 1,
                   VA_DEINTERLACING_BOTTOM_FIELD = 2;
using VABufferID = unsigned;
constexpr int VAProcPipelineParameterBufferType = 1;
constexpr int VAProcFilterParameterBufferType = 2;
constexpr int VAProcFilterDeinterlacing = 3;
constexpr int VAProcDeinterlacingBob = 4;
constexpr int LOGWARNING = 5;
struct VAProcPipelineCaps
{
  uint32_t *input_pixel_format{}, *output_pixel_format{};
  uint32_t num_input_pixel_formats{}, num_output_pixel_formats{};
  uint32_t num_forward_references{}, num_backward_references{};
  uint32_t min_input_width{}, min_input_height{}, max_input_width{}, max_input_height{};
  uint32_t min_output_width{}, min_output_height{}, max_output_width{}, max_output_height{};
};
struct VARectangle
{
  unsigned width{}, height{};
};
struct VAProcFilterParameterBufferDeinterlacing
{
  int type{}, algorithm{};
  unsigned flags{};
};
struct VAProcPipelineParameterBuffer
{
  VARectangle *output_region{}, *surface_region{};
  unsigned output_background_color{}, num_filters{}, surface{};
  unsigned *forward_references{}, *backward_references{}, *filters{};
  unsigned num_forward_references{}, num_backward_references{};
};

enum class Fault { None, Map, Unmap, Create, Begin, Render, End, Destroy };
enum class Refusal
{
  None, Allocate, Query, Past, Future, WrongInput, WrongOutput, Absent, Excess, Small, Large
};
struct Driver
{
  Refusal refusal{};
  int probes{}, created{}, discarded{}, copies{}, bobs{};
  Fault fault{};
  bool busy = false;
  bool switching{}, oneFree{};
  unsigned future{};
  bool tail = false, futureOnly = false;
  int rejectAt = 2;
  unsigned first = 100, last = 100;
  int occurrence{}, failures{}, open{}, live{}, mapped{};
  VAProcFilterParameterBufferDeinterlacing filter{};
  VAProcPipelineParameterBuffer params{};
  std::set<unsigned> held;
  bool Fail(Fault call)
  {
    if (fault != call || ++occurrence != rejectAt)
      return false;
    ++failures;
    return true;
  }
};
Driver driver;

VAStatus vaCreateBuffer(int, int, int type, size_t, int,
                        VAProcFilterParameterBufferDeinterlacing* data, VABufferID* id)
{
  Need(type == VAProcFilterParameterBufferType && data->type == VAProcFilterDeinterlacing &&
           data->algorithm == VAProcDeinterlacingBob && !data->flags,
       "the boundary filter is a separate Bob filter");
  if (driver.refusal == Refusal::Allocate)
    return -1;
  ++driver.created;
  *id = 8;
  return 0;
}
VAStatus vaQueryVideoProcPipelineCaps(int, int, VABufferID* filter, unsigned count,
                                      VAProcPipelineCaps* caps)
{
  ++driver.probes;
  Need((count == 1 && filter && *filter == 8) || (!count && !filter),
       "only check the boundary processor, never change the main filter");
  if (driver.refusal == Refusal::Query)
    return -1;
  Need(caps->input_pixel_format && caps->num_input_pixel_formats &&
           caps->output_pixel_format && caps->num_output_pixel_formats,
       "supply storage for the driver");
  caps->input_pixel_format[0] = caps->output_pixel_format[0] = VA_FOURCC_P010;
  caps->num_input_pixel_formats = caps->num_output_pixel_formats = 1;
  switch (driver.refusal)
  {
    case Refusal::Past: caps->num_forward_references = 1; break;
    case Refusal::Future: caps->num_backward_references = 1; break;
    case Refusal::WrongInput: caps->input_pixel_format[0] = VA_FOURCC_NV12; break;
    case Refusal::WrongOutput: caps->output_pixel_format[0] = VA_FOURCC_NV12; break;
    case Refusal::Absent: caps->input_pixel_format = nullptr; break;
    case Refusal::Excess: caps->num_output_pixel_formats = ~0u; break;
    case Refusal::Small: caps->min_input_height = 1081; break;
    case Refusal::Large: caps->max_output_width = 1919; break;
    default: break;
  }
  return 0;
}
VAStatus vaMapBuffer(int, int, void** mapped)
{
  if (driver.Fail(Fault::Map))
    return -1;
  *mapped = &driver.filter;
  ++driver.mapped;
  return 0;
}
VAStatus vaUnmapBuffer(int, int)
{
  --driver.mapped;
  return driver.Fail(Fault::Unmap) ? -1 : 0;
}
VAStatus vaCreateBuffer(int, int, int, size_t, int, VAProcPipelineParameterBuffer* data,
                        VABufferID* id)
{
  if (driver.Fail(Fault::Create))
    return -1;
  ++driver.live;
  driver.params = *data;
  *id = 9;
  return 0;
}
VAStatus vaBeginPicture(int, int, VASurfaceID)
{
  if (driver.Fail(Fault::Begin))
    return -1;
  ++driver.open;
  return 0;
}
VAStatus vaRenderPicture(int, int, VABufferID*, int)
{
  const auto& p = driver.params;
  if (driver.switching && p.num_filters == 1 && p.filters && p.filters[0] == 5)
  {
    Need(p.num_forward_references == 1 && p.forward_references[0] + 1 == p.surface &&
             p.num_backward_references == driver.future &&
             (!driver.future || p.backward_references[0] == p.surface + 1),
         "a changed method keeps all references for the next pending frame");
    return 0;
  }
  if (driver.tail || driver.switching)
  {
    Need(driver.open == 1 && driver.live == 1 && !driver.mapped &&
             !p.forward_references && !p.num_forward_references &&
             !p.backward_references && !p.num_backward_references &&
             p.surface_region->width == 1920 && p.output_region->height == 1080,
         "an edge does not supply a partial reference window");
    if (p.num_filters)
    {
      Need(p.num_filters == 1 && p.filters && p.filters[0] == 8,
           "interlaced edges use Bob only");
      ++driver.bobs;
    }
    else
    {
      Need(!p.filters, "progressive edges skip deinterlacing");
      ++driver.copies;
    }
    return driver.Fail(Fault::Render) ? -1 : 0;
  }
  if (driver.futureOnly)
  {
    Need(driver.open == 1 && driver.live == 1 && !driver.mapped && p.num_filters == 1 &&
             p.filters && p.filters[0] == 5 && !p.num_forward_references &&
             p.num_backward_references == 1 && p.backward_references[0] == p.surface + 1,
         "the central filter still has its required successor");
    return 0;
  }
  Need(driver.open == 1 && driver.live == 1 && !driver.mapped && p.num_filters == 1 &&
           p.filters && p.filters[0] == 5 &&
           p.num_forward_references == 2 && p.num_backward_references == 1 &&
           p.forward_references[0] + 1 == p.surface && p.forward_references[1] + 2 == p.surface &&
           p.backward_references[0] == p.surface + 1 && p.surface_region->width == 1920 &&
           p.output_region->height == 1080,
       "VPP submits the source and its three references together");
  return driver.Fail(Fault::Render) ? -1 : 0;
}
VAStatus vaEndPicture(int, int)
{
  --driver.open;
  return driver.Fail(Fault::End) ? -1 : 0;
}
VAStatus vaDestroyBuffer(int, VABufferID id)
{
  if (id == 8)
  {
    ++driver.discarded;
    return 0;
  }
  --driver.live;
  return driver.Fail(Fault::Destroy) ? -1 : 0;
}

struct CVaapiDecodedPicture
{
  VideoPicture DVDPic;
  VASurfaceID videoSurface{};
  int index{};
};
struct CVppPostproc : CPostproc
{
  struct Config
  {
    int dpy{}, pixelFormat = VA_FOURCC_P010;
    unsigned surfaceWidth = 1920, surfaceHeight = 1080;
    Config *stats = this, *videoSurfaces = this;
    void SetCanSkipDeint(bool) {}
    void ClearRender(unsigned id) { Need(driver.held.erase(id) == 1, "one return per input"); }
  } m_config;
  struct Targets
  {
    unsigned GetFree(unsigned) { return driver.busy ? VA_INVALID_SURFACE : 50; }
    int NumFree() const { return driver.oneFree ? 1 : 4; }
    void ClearReference(unsigned) {}
  } m_videoSurfaces;
  int m_nextUntried{};
  bool m_tailRejected{};
  int m_retiredIndex{-1};
  double m_retiredPts{};
  VABufferID m_bob = VA_INVALID_ID;
  bool m_bobSupported{};
  std::optional<bool> m_bobReady, m_copyReady;
  bool PrepareEdge(bool);
  bool WantsPic();
  int m_frameCount{}, m_step{}, m_contextId{}, m_vppMethod = 1;
  int m_forwardRefs = 2, m_backwardRefs = 1, m_targetFourcc = VA_FOURCC_P010;
  VABufferID m_filter = 5;
  std::deque<CVaapiDecodedPicture> m_decodedPics;
  bool AddPicture(CVaapiDecodedPicture&);
  bool Filter(CVaapiProcessedPicture&);
  TailResult SubmitField(int, CVaapiProcessedPicture&);
  TailResult Finish(CVaapiProcessedPicture&);
  void Advance();
  void Flush();
  bool CheckSuccess(VAStatus status, const char*) { return status == 0; }
};

#include "vaapi_vpp.inc"

void CheckFields()
{
  for (auto fault : {Fault::None, Fault::Map, Fault::Unmap, Fault::Create, Fault::Begin,
                     Fault::Render, Fault::End, Fault::Destroy})
  {
    driver = {};
    driver.fault = fault;
    CVppPostproc processor;
    int outputs = 0;
    for (int i = 0; i < 12; ++i)
    {
      CVaapiDecodedPicture pic{};
      pic.videoSurface = 100 + i;
      pic.DVDPic.iFlags = DVP_FLAG_INTERLACED | DVP_FLAG_TOP_FIELD_FIRST;
      pic.DVDPic.pts = i * 40;
      driver.held.insert(pic.videoSurface);
      Need(processor.AddPicture(pic), "VPP accepts an input");
      CVaapiProcessedPicture output{};
      int field = 0;
      while (field < 3 && processor.Filter(output))
      {
        Need(driver.params.surface == pic.videoSurface - 1 && field < 2 &&
                 output.DVDPic.pts == (i - 1) * 40 + field * 20 &&
                 driver.filter.flags == (field ? VA_DEINTERLACING_BOTTOM_FIELD : 0u),
             "correct field, timestamp and source after a rejection");
        ++outputs;
        ++field;
      }
      Need(driver.held.size() <= 3 && !driver.open && !driver.live && !driver.mapped,
           "VPP ends every picture and keeps only the reference window");
    }
    processor.Flush();
    Need(driver.held.empty() && driver.failures == (fault != Fault::None) &&
             outputs == (fault == Fault::None || fault == Fault::Destroy ? 18 : 17),
         "only a rejected field is missing");
  }
}

void CheckEnd()
{
  for (unsigned count : {1u, 2u, 3u, 4u, 12u})
  {
    for (unsigned flags : {0u, DVP_FLAG_INTERLACED, DVP_FLAG_INTERLACED | DVD_CODEC_CTRL_SKIPDEINT})
    {
      driver = {};
      CVppPostproc processor;
      processor.m_bobSupported = true;
      CVaapiProcessedPicture output;
      const unsigned fields = flags == DVP_FLAG_INTERLACED ? 2 : 1;
      for (unsigned i = 0; i < count; ++i)
      {
        CVaapiDecodedPicture input{};
        input.videoSurface = driver.first + i;
        driver.held.insert(input.videoSurface);
        input.DVDPic.iFlags = flags | DVP_FLAG_TOP_FIELD_FIRST;
        input.DVDPic.pts = i * 40;
        Need(processor.AddPicture(input), "a sequence before its end");
        driver.tail = i <= 2;
        if (i)
        {
          for (unsigned n = 0; n < fields; ++n)
            Need(processor.Filter(output) && driver.params.surface == input.videoSurface - 1 &&
                     output.DVDPic.pts == (i - 1) * 40 + n * 20,
                 "earlier and middle pictures keep their order and field times");
        }
        Need(!processor.Filter(output), "no repeated field");
      }
      driver.tail = true;
      driver.last = driver.first + count - 1;
      for (unsigned n = 0; n < fields; ++n)
      {
        driver.busy = true;
        Need(processor.Finish(output) == TailResult::BUSY, "a busy target keeps the field");
        driver.busy = false;
        Need(processor.Finish(output) == TailResult::PICTURE &&
                 driver.params.surface == driver.last && output.fourcc == VA_FOURCC_P010 &&
                 output.DVDPic.pts == (count - 1) * 40 + (count > 1 ? n * 20 : 0) &&
                 (!flags || driver.filter.flags == (n ? VA_DEINTERLACING_BOTTOM_FIELD : 0u)),
             "end returns each pending field once with the right source, depth and time");
      }
      const int edges = static_cast<int>(std::min(count, 3u) * fields);
      Need(driver.probes == 1 && driver.bobs == (flags ? edges : 0) &&
               driver.copies == (flags ? 0 : edges),
           "check the edge path once, keep the full filter between edges");
      Need(processor.Finish(output) == TailResult::COMPLETE &&
               processor.Finish(output) == TailResult::COMPLETE && driver.held.empty() &&
               !driver.open && !driver.mapped && !driver.live,
           "the end releases its inputs once and a repeated end has no work");

      CVaapiDecodedPicture input{};
      input.videoSurface = 100;
      driver.held.insert(100);
      Need(processor.AddPicture(input) && !processor.Filter(output), "a new reference window");
      processor.Flush();
      Need(processor.Finish(output) == TailResult::COMPLETE && driver.held.empty(),
           "seeking drops the previous window instead of displaying it");
    }
  }
  for (double previous : {60.0, 115.0, static_cast<double>(DVD_NOPTS_VALUE)})
  {
    driver = {};
    driver.futureOnly = true;
    CVppPostproc processor;
    processor.m_forwardRefs = 0;
    processor.m_bobSupported = true;
    CVaapiProcessedPicture output;
    for (unsigned i = 0; i < 2; ++i)
    {
      CVaapiDecodedPicture input{};
      input.videoSurface = driver.first + i;
      input.DVDPic.iFlags = DVP_FLAG_INTERLACED;
      input.DVDPic.pts = i ? 100.0 : previous;
      driver.held.insert(input.videoSurface);
      Need(processor.AddPicture(input), "a sequence with no past references");
      if (i)
        Need(processor.Filter(output) && processor.Filter(output),
             "keep both normal fields before the last input");
      Need(!processor.Filter(output), "end the normal cycle");
    }
    driver.tail = true;
    Need(driver.held.size() == 1 && processor.Finish(output) == TailResult::PICTURE &&
             output.DVDPic.pts == 100.0 && processor.Finish(output) == TailResult::PICTURE &&
             output.DVDPic.pts == (previous == 60.0 ? 120.0 : 100.0),
         "only use a valid predecessor time, even after its surface was released");
    Need(processor.Finish(output) == TailResult::COMPLETE && driver.held.empty() &&
             processor.m_retiredIndex == -1,
         "the next sequence cannot inherit a retired timestamp");
  }
  for (auto refusal : {Refusal::Allocate, Refusal::Query, Refusal::Past, Refusal::Future,
                       Refusal::WrongInput, Refusal::WrongOutput, Refusal::Absent,
                       Refusal::Excess, Refusal::Small, Refusal::Large})
  {
    driver = {};
    driver.refusal = refusal;
    CVppPostproc processor;
    processor.m_bobSupported = true;
    CVaapiProcessedPicture output;
    for (unsigned i = 0; i < 4; ++i)
    {
      CVaapiDecodedPicture input{};
      input.videoSurface = driver.first + i;
      input.DVDPic.iFlags = DVP_FLAG_INTERLACED;
      driver.held.insert(input.videoSurface);
      Need(processor.AddPicture(input), "a sequence without a matching edge filter");
      if (i == 3)
        Need(processor.Filter(output) && processor.Filter(output),
             "the temporal processor survives a refused edge");
      Need(!processor.Filter(output), "a refused edge cannot start processing");
    }
    Need(processor.Finish(output) == TailResult::REJECTED &&
             driver.probes == (refusal == Refusal::Allocate ? 0 : 1) &&
             driver.created == driver.discarded && driver.held.empty() && !driver.live,
         "reject incompatible capabilities and release the temporary filter");
  }
  for (bool interlaced : {false, true})
  {
    driver = {};
    CVppPostproc processor;
    processor.m_bobSupported = true;
    processor.m_targetFourcc = VA_FOURCC_NV12;
    Need(!processor.PrepareEdge(interlaced) && !driver.probes && !driver.created,
         "a different surface layout is not an edge fallback");
  }
  for (auto fault : {Fault::Map, Fault::Unmap, Fault::Create, Fault::Begin,
                     Fault::Render, Fault::End, Fault::Destroy})
  {
    for (int rejectAt : {1, 2})
    {
      driver = {};
      driver.tail = true;
      driver.fault = fault;
      driver.rejectAt = rejectAt;
      driver.held.insert(100);
      CVppPostproc processor;
      processor.m_bobSupported = true;
      CVaapiDecodedPicture input{};
      input.videoSurface = 100;
      input.DVDPic.iFlags = DVP_FLAG_INTERLACED;
      CVaapiProcessedPicture output;
      Need(processor.AddPicture(input) && !processor.Filter(output), "a single still picture");
      const bool cleanup = fault == Fault::Destroy;
      if (rejectAt == 2 || cleanup)
        Need(processor.Finish(output) == TailResult::PICTURE, "first valid field survives");
      if (cleanup)
        Need(processor.Finish(output) == TailResult::PICTURE, "a cleanup error keeps the picture");
      const auto status = cleanup ? TailResult::COMPLETE : TailResult::REJECTED;
      Need(processor.Finish(output) == status && driver.failures == 1 &&
               driver.held.empty() && !driver.live && !driver.open && !driver.mapped,
           "a refused field is reported once and releases the input");
      Need(processor.Finish(output) == TailResult::COMPLETE, "no replay after a refusal");
    }
  }

  driver = {};
  driver.tail = true;
  driver.last = 101;
  driver.fault = Fault::Render;
  CVppPostproc processor;
  processor.m_bobSupported = true;
  processor.m_backwardRefs = 2;
  CVaapiProcessedPicture output;
  for (unsigned surface : {100u, 101u})
  {
    CVaapiDecodedPicture input{};
    input.videoSurface = surface;
    input.DVDPic.iFlags = DVP_FLAG_INTERLACED;
    driver.held.insert(surface);
    Need(processor.AddPicture(input) && !processor.Filter(output), "a short sequence");
  }
  for (unsigned surface : {100u, 101u, 101u})
    Need(processor.Finish(output) == TailResult::PICTURE && driver.params.surface == surface,
         "a later valid picture survives a previous refusal");
  Need(processor.Finish(output) == TailResult::REJECTED && driver.held.empty(),
       "report any loss after delivering the remaining fields");
}
void CheckSwitch()
{
  {
    driver = {};
    CVppPostproc processor;
    processor.m_forwardRefs = 1;
    processor.m_backwardRefs = 0;
    CVaapiDecodedPicture input{};
    input.videoSurface = driver.first;
    input.DVDPic.iFlags = DVP_FLAG_INTERLACED;
    driver.held.insert(input.videoSurface);
    CVaapiProcessedPicture output;
    Need(processor.AddPicture(input) && !processor.Filter(output) &&
             processor.Finish(output) == TailResult::REJECTED &&
             processor.Finish(output) == TailResult::COMPLETE && driver.held.empty(),
         "an unsupported first picture cannot disappear behind a clean end");
  }
  {
    driver = {};
    driver.tail = true;
    CVppPostproc processor;
    processor.m_bobSupported = true;
    CVaapiProcessedPicture output;
    const int stamps[] = {0, 120, 160};
    for (unsigned i = 0; i < 3; ++i)
    {
      CVaapiDecodedPicture input{};
      input.videoSurface = driver.first + i;
      input.DVDPic.pts = stamps[i];
      input.DVDPic.iFlags = DVP_FLAG_INTERLACED;
      driver.held.insert(input.videoSurface);
      Need(processor.AddPicture(input), "an uneven interval before the end");
      if (i)
        Need(processor.Filter(output) && output.DVDPic.pts == stamps[i - 1] &&
                 processor.Filter(output) && output.DVDPic.pts == (stamps[i - 1] + stamps[i]) / 2,
             "a boundary field never crosses the next picture");
      Need(!processor.Filter(output), "a field pair completes");
    }
    Need(processor.Finish(output) == TailResult::PICTURE && output.DVDPic.pts == 160 &&
             processor.Finish(output) == TailResult::PICTURE && output.DVDPic.pts == 180 &&
             processor.Finish(output) == TailResult::COMPLETE && driver.held.empty(),
         "the final pair uses the most recent valid interval");
  }
  for (unsigned start : {0u, 1u})
  {
    for (bool limited : {false, true})
    {
      driver = {};
      driver.switching = true;
      CVppPostproc processor;
      processor.m_bobSupported = true;
      processor.m_forwardRefs = 1;
      CVaapiProcessedPicture output;
      unsigned fields = 0;
      auto check = [&]()
      {
        const unsigned index = fields / 2;
        const unsigned second = fields % 2;
        const bool timed = index || start;
        Need(fields < 12 && driver.params.surface == driver.first + index &&
                 output.DVDPic.pts == index * 40 + (timed && second ? 20 : 0) &&
                 driver.filter.flags == (second ? VA_DEINTERLACING_BOTTOM_FIELD : 0u),
             "changing the reference count does not skip or replay a field");
        ++fields;
      };
      for (unsigned i = 0; i < 6; ++i)
      {
        driver.future = (i == 2 || i == 3) ? 1 - start : start;
        processor.m_backwardRefs = static_cast<int>(driver.future);
        driver.oneFree = limited && i && !driver.future;
        CVaapiDecodedPicture input{};
        input.videoSurface = driver.first + i;
        driver.held.insert(input.videoSurface);
        input.DVDPic.pts = i * 40;
        input.DVDPic.iFlags = DVP_FLAG_INTERLACED | DVP_FLAG_TOP_FIELD_FIRST;
        Need(processor.AddPicture(input), "an input during a change of method");
        const unsigned before = fields;
        while (fields < 14 && processor.Filter(output))
          check();
        Need(!driver.oneFree || fields <= before + 2, "reserve a whole pair to catch up");
      }
      driver.oneFree = false;
      while (fields < 14 && processor.Finish(output) == TailResult::PICTURE)
        check();
      Need(fields == 12 && driver.held.empty() &&
               processor.Finish(output) == TailResult::COMPLETE,
           "both changes keep all six pictures and release all surfaces");
    }
  }
}
} // namespace OutputTest::VppTest
