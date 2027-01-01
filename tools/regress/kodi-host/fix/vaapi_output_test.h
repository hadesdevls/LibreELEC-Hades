/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * vaapireuse_test.cpp also runs Kodi's output methods on the host. The input, video
 * processor and software producer can all have pictures outstanding at the same time.
 * Only the producer knows the storage of a picture. A returned software frame has no
 * deferred reference, even if the render slot has the id of a pending GPU surface.
 */
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <vector>

namespace OutputTest
{
constexpr unsigned VA_INVALID_SURFACE = ~0u;
constexpr unsigned VA_INVALID_ID = VA_INVALID_SURFACE;
constexpr int VAProfileHEVCMain10 = 1;
constexpr int VA_FOURCC_NV12 = MKTAG('N', 'V', '1', '2');
constexpr int VA_FOURCC_P010 = MKTAG('P', '0', '1', '0');
constexpr int VA_FOURCC_Y210 = MKTAG('Y', '2', '1', '0');
constexpr unsigned DVP_FLAG_TOP_FIELD_FIRST = 1;
constexpr unsigned DVP_FLAG_REPEAT_TOP_FIELD = 2;
constexpr unsigned DVP_FLAG_INTERLACED = 4;
constexpr int LOGERROR = 1, LOGINFO = 2, LOGWARNING = 3;
constexpr int DVD_NOPTS_VALUE = -1;
using VASurfaceID = unsigned;
using VAStatus = int;
constexpr VAStatus VA_STATUS_SUCCESS = 0, VA_STATUS_ERROR_DECODING_ERROR = -29;
enum EINTERLACEMETHOD {VS_INTERLACEMETHOD_AUTO, BOB};
struct SDiMethods {};
struct CLog
{
  template<class... Args>
  static void Log(Args&&...) {}
};

struct VideoPicture
{
  unsigned colorBits = 8;
  AVPixelFormat pixelFormat = AV_PIX_FMT_NV12;
  unsigned iFlags = 0;
  double pts = 0;
  int iWidth = 0, iHeight = 0, dts = 0;
  void SetParams(const VideoPicture& other) { *this = other; }
};

struct CPostproc;
#include "vaapi_picture.inc"

struct CPostproc
{
  bool hardware{true};
  std::vector<unsigned> released;
  bool UseVideoSurface() const { return hardware; }
  void ClearRef(CVaapiProcessedPicture& pic) { released.push_back(pic.videoSurface); }
};

struct CVaapiConfig
{
  int profile = 0;
  int pixelFormat = VA_FOURCC_NV12;
  int vidWidth = 1920, vidHeight = 1080, dpy = 0;
  bool missingPictures = false;
};

struct CSkipPostproc : CPostproc
{
  CVaapiConfig m_config;
  int m_step = 0, m_refsToSurfaces = 0;
  CVaapiProcessedPicture m_pic;
  bool Filter(CVaapiProcessedPicture&);
};

struct CVppPostproc : CPostproc
{
  CVaapiConfig m_config;
  int m_targetFourcc{}, m_fallbackFourcc{};
  int m_forwardRefs{}, m_backwardRefs{}, m_nextUntried{}, m_frameCount{};
  EINTERLACEMETHOD m_vppMethod{};
  struct Pool
  {
    unsigned GetFree(unsigned id) { return id; }
  } m_videoSurfaces;

  enum Rejection {NONE, SURFACE, FILTER, BOTH};
  Rejection reject = NONE;
  int disposed = 0;
  std::vector<int> opened;
  bool PreInit(CVaapiConfig&, SDiMethods*);
  bool Init(EINTERLACEMETHOD);
  bool OpenFallback();
  TailResult Handoff(CVaapiProcessedPicture&, unsigned);
  bool OpenTarget(int target, SDiMethods*)
  {
    opened.push_back(target);
    m_targetFourcc = target;
    return reject != SURFACE || opened.size() > 1;
  }
  void Dispose() { ++disposed; }
  bool UpdateDeintMethod(EINTERLACEMETHOD)
  {
    return reject != BOTH && (reject != FILTER || opened.size() > 1);
  }
};

struct CVaapiRenderPicture
{
  CVaapiProcessedPicture procPic;
  VideoPicture DVDPic;
  AVFrame* avFrame = nullptr;
  int vadsp = 0;
  bool valid = false;
  void Release() {}
};

struct Pool
{
  std::array<CVaapiRenderPicture, 3> slots{};
  std::deque<CVaapiProcessedPicture> processedPicsAway;
  int procPicId = 0;
  size_t next = 0;
  CVaapiRenderPicture* GetVaapi() { return &slots.at(next++); }
};

VAStatus vaSyncSurface(int, unsigned) { return VA_STATUS_SUCCESS; }
struct COutput
{
  CVaapiConfig m_config;
  Pool* m_bufferPool;
  SurfaceSyncErrors m_outputSync{};
  unsigned int m_missingInRow = 0;
  bool m_missingTold = false;
  CVaapiRenderPicture* ProcessPicture(CVaapiProcessedPicture&);
  void ReleaseProcessedPicture(CVaapiProcessedPicture&);
  void ProcessReturnPicture(CVaapiRenderPicture*);
  void ProcessReturnProcPicture(int);
};

#include "vaapi_output.inc"

void CheckSurfaces()
{
  using Vpp = CVppPostproc;
  struct Sample
  {
    int profile, layout, fallback;
    unsigned depth;
    AVPixelFormat pixelFormat;
  };
  constexpr Sample samples[] = {
      {0, VA_FOURCC_NV12, VA_FOURCC_NV12, 8, AV_PIX_FMT_NV12},
      {0, VA_FOURCC_P010, VA_FOURCC_NV12, 10, AV_PIX_FMT_P010},
      {0, VA_FOURCC_Y210, VA_FOURCC_NV12, 10, AV_PIX_FMT_Y210},
      {VAProfileHEVCMain10, VA_FOURCC_P010, VA_FOURCC_P010, 10, AV_PIX_FMT_P010},
      {VAProfileHEVCMain10, VA_FOURCC_NV12, VA_FOURCC_P010, 8, AV_PIX_FMT_NV12}};
  for (const Sample& sample : samples)
  {
    CVaapiConfig config{sample.profile, sample.layout};
    SDiMethods methods;
    Vpp probe;
    Need(probe.PreInit(config, &methods) && probe.opened == std::vector<int>{sample.fallback},
         "one capability probe at startup");
    CSkipPostproc direct;
    direct.m_config = config;
    direct.m_pic.videoSurface = 11;
    CVaapiProcessedPicture early{};
    Need(direct.Filter(early) && early.fourcc == sample.layout && early.videoSurface == 11,
         "direct picture retains decoder storage");

    for (auto rejection : {Vpp::NONE, Vpp::SURFACE, Vpp::FILTER, Vpp::BOTH})
    {
      Vpp vpp;
      vpp.reject = rejection;
      const bool ready = vpp.PreInit(config, nullptr) && vpp.Init(BOB);
      const bool retry = rejection != Vpp::NONE && sample.layout != sample.fallback;
      std::vector<int> expected{sample.layout};
      if (retry)
        expected.push_back(sample.fallback);
      Need(vpp.opened == expected && vpp.disposed == int(retry), "at most one distinct retry");
      Need(ready == (rejection == Vpp::NONE || (retry && rejection != Vpp::BOTH)),
           "a failed processor never becomes a source");
      if (!ready)
        continue;

      CVaapiProcessedPicture frame{};
      frame.DVDPic.colorBits = sample.depth;
      frame.DVDPic.pixelFormat = sample.pixelFormat;
      frame.DVDPic.iFlags = DVP_FLAG_INTERLACED;
      Need(vpp.Handoff(frame, 12) == TailResult::PICTURE,
           "processor hands off a completed picture");
      Pool pool;
      COutput output{config, &pool};
      auto* render = output.ProcessPicture(frame);
      const bool p010 = expected.back() == VA_FOURCC_P010;
      const unsigned depth = retry ? (p010 ? 10 : 8) : sample.depth;
      const auto format = retry ? (p010 ? AV_PIX_FMT_P010 : AV_PIX_FMT_NV12) : sample.pixelFormat;
      Need(render && render->procPic.fourcc == expected.back() &&
               render->procPic.videoSurface == 12 && render->DVDPic.colorBits == depth &&
               render->DVDPic.pixelFormat == format && !render->DVDPic.iFlags,
           "rendered layout and depth describe the accepted output");
      if (render)
        output.ProcessReturnPicture(render);
      Need(vpp.released == std::vector<unsigned>{12}, "producer receives its own picture");
    }
  }
}

void CheckReturns()
{
  std::array<int, 3> order{0, 1, 2};
  do
  {
    CPostproc gpu, cpu;
    cpu.hardware = false;
    Pool pool;
    COutput output{{}, &pool};
    AVFrame from{}, to{};
    pool.slots[1].avFrame = &to;
    pool.slots[1].procPic.id = 0;
    pool.slots[1].procPic.fourcc = VA_FOURCC_P010;
    std::array<CVaapiRenderPicture*, 3> frames{};
    for (int i : {0, 1, 2})
    {
      CVaapiProcessedPicture picture{};
      picture.source = i == 1 ? &cpu : &gpu;
      picture.videoSurface = i == 1 ? VA_INVALID_SURFACE : unsigned(i + 10);
      picture.frame = i == 1 ? &from : nullptr;
      frames[i] = output.ProcessPicture(picture);
    }
    Need(frames[1] && frames[1]->procPic.videoSurface == VA_INVALID_SURFACE &&
             !frames[1]->procPic.fourcc && cpu.released.size() == 1,
         "copied software frame holds no surface");
    std::vector<unsigned> returned;
    for (int i : order)
    {
      if (i != 1)
        returned.push_back(unsigned(i + 10));
      if (frames[i])
        output.ProcessReturnPicture(frames[i]);
      Need(gpu.released == returned && cpu.released.size() == 1 &&
               pool.processedPicsAway.size() == 2 - returned.size(),
           "only the matching hardware return releases a surface");
    }
  } while (std::next_permutation(order.begin(), order.end()));
}
} // namespace OutputTest
