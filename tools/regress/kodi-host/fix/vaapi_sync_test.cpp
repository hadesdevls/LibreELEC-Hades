/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Controlled callbacks exercise the base decoder and output thread. Each stage
 * reports the status it saw, separately from elapsed time and allocation errors.
 */
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#define LIBAVCODEC_VERSION_MAJOR 62
#define vaSyncSurface TestVaSyncSurface
#include <va/va.h>
extern "C"
{
#include "va_sync_fel_api.inc"
void TestFel();
}

static unsigned checks = 0, errors = 0;
extern "C" void Check(int ok, const char* message)
{
  ++checks;
  errors += !ok;
  std::printf("%s: %u %s\n", ok ? "ok" : "FAIL", checks, message);
}

using CCriticalSection = std::recursive_mutex;
constexpr int LOGINFO = 0, LOGWARNING = 1, LOGERROR = 2, DVD_NOPTS_VALUE = -1;
constexpr VASurfaceID VA_INVALID_SURFACE = ~0u;
struct StringUtils
{
  template<typename... T>
  static std::string Format(const char* fmt, const T&... args)
  {
    std::ostringstream line;
    std::string_view rest{fmt};
    auto add = [&](const auto& arg)
    {
      const size_t pos = rest.find("{}");
      if (pos == std::string_view::npos)
        std::abort();
      line << rest.substr(0, pos) << arg;
      rest.remove_prefix(pos + 2);
    };
    if constexpr (sizeof...(T))
      (add(args), ...);
    else
      (void)add;
    if (rest.find("{}") != std::string_view::npos)
      std::abort();
    line << rest;
    return line.str();
  }
};
static std::vector<std::string> lines;
struct CLog
{
  template<typename... T>
  static void Log(int, const char* fmt, const T&... args)
  {
    lines.push_back(StringUtils::Format(fmt, args...));
  }
};
static bool Has(std::initializer_list<std::string_view> parts)
{
  return std::any_of(lines.begin(), lines.end(), [&](const auto& line)
  {
    return std::all_of(parts.begin(), parts.end(), [&](auto part) { return line.find(part) != line.npos; });
  });
}

#include "va_sync_types.inc"

static int display;
static int64_t ns, driver_elapsed;
static VAStatus driver_status;
static std::vector<VASurfaceID> waits;
static bool reject;
static auto TestNow() { return std::chrono::nanoseconds(ns); }
static VAStatus TestVaSyncSurface(VADisplay dpy, VASurfaceID id)
{
  if (dpy != &display)
    std::abort();
  waits.push_back(id);
  ns += driver_elapsed;
  return driver_status;
}

struct AVCodecContext { void* opaque; };
struct AVBufferRef
{
  uint8_t* data;
  void (*release)(void*, uint8_t*);
  void* opaque;
};
struct AVFrame
{
  uint8_t* data[4]{};
  int linesize[4]{};
  AVBufferRef* buf[1]{};
};
static AVBufferRef* av_buffer_create(uint8_t* data, int, void (*release)(void*, uint8_t*), void* owner, int)
{
  return reject ? nullptr : new AVBufferRef{data, release, owner};
}
static void av_frame_unref(AVFrame* pic)
{
  if (auto* ref = pic->buf[0])
  {
    ref->release(ref->opaque, ref->data);
    delete ref;
    *pic = {};
  }
}
static void av_frame_move_ref(AVFrame* dest, AVFrame* src)
{
  *dest = *src;
  *src = {};
}

struct IHardwareDecoder
{
  int references = 0;
  void Acquire() { ++references; }
  void Release() { --references; }
};
struct ICallbackHWAccel
{
  IHardwareDecoder* decoder;
  IHardwareDecoder* GetHWAccel() { return decoder; }
};
struct CDecoder;
struct CVAAPIContext
{
  void Release(CDecoder*) {}
  static void FFReleaseBuffer(void*, uint8_t*);
};
struct Config
{
  VADisplay dpy = &display;
  CVAAPIContext* context = nullptr;
  int vidWidth = 1920, vidHeight = 1080;
  int pixelFormat = 17;
  bool missingPictures = false;
  struct Stats
  {
    int render = 0, processed = 0;
    void IncRender() { ++render; }
    void DecProcessed() { --processed; }
  }* stats = nullptr;
};
struct CDecoder : IHardwareDecoder
{
  enum State { VAAPI_OPEN, VAAPI_LOST } m_DisplayState = VAAPI_OPEN;
  CCriticalSection m_DecoderSection;
  CVideoSurfaces m_videoSurfaces;
  struct
  {
    void Get(uint16_t& a, uint16_t& b, uint16_t& c, bool& d) { a = b = c = 0; d = false; }
  } m_bufferStats;
  int m_getBufferError = 0, m_hevcDpb = 0;
  bool m_hevcReduced = false, m_reuseLast = false;
  unsigned m_reuseHanded = 0, m_reuseWaited = 0;
  SurfaceSyncErrors m_reuseSync{};
  Config m_vaapiConfig;
  std::unique_ptr<int> m_framesRef, m_deviceRef;
  void FiniVAAPIOutput() {}
  static int FFGetBuffer(AVCodecContext*, AVFrame*, int);
  void FFReleaseBuffer(uint8_t*);
  void Close();
};
void CVAAPIContext::FFReleaseBuffer(void* va, uint8_t* data)
{
  static_cast<CDecoder*>(va)->FFReleaseBuffer(data);
}

struct CPostproc;
struct VideoPicture
{
  int dts = 0, iWidth = 0, iHeight = 0;
  void SetParams(const VideoPicture& pic) { *this = pic; }
};
struct CVaapiProcessedPicture
{
  CPostproc* source = nullptr;
  AVFrame* frame = nullptr;
  VASurfaceID videoSurface = 0;
  VideoPicture DVDPic;
  int id = 0, fourcc = 17;
};
struct CPostproc
{
  bool hardware = true;
  unsigned released = 0;
  bool UseVideoSurface() const { return hardware; }
  void ClearRef(CVaapiProcessedPicture&) { ++released; }
};
struct CVaapiRenderPicture
{
  AVFrame frame;
  AVFrame* avFrame = &frame;
  VideoPicture DVDPic;
  CVaapiProcessedPicture procPic;
  VADisplay vadsp = nullptr;
  bool valid = false, released = false;
  void Release() { released = true; }
};
struct Pool
{
  CVaapiRenderPicture picture;
  int procPicId = 0;
  std::deque<CVaapiProcessedPicture> processedPicsAway, processedPics;
  CVaapiRenderPicture* GetVaapi() { return &picture; }
};
struct COutputControlProtocol { enum { STATS, ERROR }; };
struct COutputDataProtocol { enum { PICTURE }; };
enum { O_TOP_ERROR, O_TOP_CONFIGURED_IDLE, O_TOP_CONFIGURED_OUTPUT };
using namespace std::chrono_literals;
struct Port
{
  std::vector<int> sent;
  void SendInMessage(int signal, void* = nullptr, size_t = 0) { sent.push_back(signal); }
};
struct COutput
{
  Config m_config;
  Pool* m_bufferPool;
  SurfaceSyncErrors m_outputSync{};
  unsigned int m_missingInRow = 0;
  bool m_missingTold = false;
  int m_state = O_TOP_CONFIGURED_OUTPUT;
  std::chrono::milliseconds m_extTimeout{};
  Port m_controlPort, m_dataPort;
  void OutputStep();
  void OnExit();
  CVaapiRenderPicture* ProcessPicture(CVaapiProcessedPicture&);
  void ReleaseProcessedPicture(CVaapiProcessedPicture&);
  void ProcessReturnPicture(CVaapiRenderPicture*);
  void ProcessReturnProcPicture(int);
};

#include "va_sync_methods.inc"

extern "C" void CheckFelLog(dvbridge_fel* f, int incomplete)
{
  lines.clear();
  struct
  {
    dvbridge_fel* value;
    dvbridge_fel* get() const { return value; }
  } m_dvFel{f};
#include "va_sync_log.inc"
  if (incomplete)
  {
    Check(Has({"DV FEL", "at least 6 surfaces", "some pictures could not be counted"}) &&
              !Has({"at most 6 surfaces"}), "uncounted pictures make the observed peak a lower bound");
    return;
  }
  Check(Has({"DV FEL", "at most 6 surfaces", "2 calls", "0.1 ms"}) && !Has({"pending"}), "layer log reports time without inferring a pending copy");
  Check(Has({"DV FEL", "decode errors = 2"}), "layer log identifies decode results");
  Check(Has({"DV FEL", "other errors = 3", "-11"}), "layer log reports other errors and last status");
}

static void DecoderChecks()
{
  CDecoder va;
  ICallbackHWAccel cb{&va};
  AVCodecContext ctx{&cb};
  AVFrame pic{}, spare{};
  auto& pool = va.m_videoSurfaces;
  pool.AddSurface(1);
  pool.AddSurface(2);
  Check(!va.FFGetBuffer(&ctx, &pic, 0) && waits.empty() && pic.data[3] == reinterpret_cast<uint8_t*>(1),
        "the ordinary decoder remains FIFO with no reuse wait");
  av_frame_unref(&pic);
  va.m_reuseLast = true;
  pool.SetReuseLast(true);
  const VAStatus code[] = {VA_STATUS_SUCCESS, VA_STATUS_ERROR_DECODING_ERROR, -15, -16};
  const int delay[] = {100001, 100000, 0, 110000};
  bool ok = true;
  for (unsigned i = 0; i < std::size(code); ++i)
  {
    driver_status = code[i];
    driver_elapsed = delay[i];
    ok &= va.FFGetBuffer(&ctx, &pic, 0) == 0 && pic.data[3] == reinterpret_cast<uint8_t*>(1) &&
          va.references == 1 && pic.buf[0] && waits.size() == i + 1 && waits.back() == 1;
    av_frame_unref(&pic);
  }
  Check(ok && !va.references && pool.NumFree() == 2, "NVDEC waits once before each reuse and retains LIFO");
  Check(va.m_reuseHanded == 4 && va.m_reuseWaited == 2 && lines.empty(), "reuse timing is independent of status and quiet per frame");
  va.Close();
  Check(Has({"2 of 4", "0.1 ms"}) && !Has({"pending"}), "decoder reports elapsed time without guessing why");
  Check(Has({"before reuse", "decode errors = 1"}), "decoder reports decode errors before reuse");
  Check(Has({"before reuse", "other errors = 2", "-16"}), "decoder reports other errors and last status before reuse");
  lines.clear();
  va.Close();
  Check(!Has({"errors"}) && !Has({"0.1 ms"}), "closing twice never repeats the totals");
  va.m_DisplayState = CDecoder::VAAPI_LOST;
  Check(va.FFGetBuffer(&ctx, &pic, 0) < 0 && waits.size() == 4 && pool.NumFree() == 2, "no wait during device recovery");
  va.m_DisplayState = CDecoder::VAAPI_OPEN;
  driver_elapsed = 0;
  driver_status = VA_STATUS_SUCCESS;
  reject = true;
  Check(va.FFGetBuffer(&ctx, &pic, 0) < 0 && !pic.data[3] && !pic.data[0] &&
            waits.size() == 5 && !va.references && pool.NumFree() == 2, "failed buffer allocation returns its surface");
  reject = false;
  if (va.FFGetBuffer(&ctx, &pic, 0) || !pool.MarkRender(1))
    std::abort();
  av_frame_unref(&pic);
  Check(pool.NumFree() == 1 && !va.FFGetBuffer(&ctx, &pic, 0) && !waits.empty() && waits.back() == 2,
        "the last render pin protects a dropped decoder reference");
  va.m_hevcReduced = true;
  const auto previous = waits.size();
  bool empty = true;
  for (int i = 0; i < 599; ++i)
    empty &= va.FFGetBuffer(&ctx, &spare, 0) == -1;
  Check(empty && !g_hevcFullPool && va.m_getBufferError == 599, "temporary pressure leaves the reference budget intact");
  Check(va.FFGetBuffer(&ctx, &spare, 0) == -1 && g_hevcFullPool && previous == waits.size(),
        "sustained starvation requests the full pool without a spurious wait");
  pool.ClearRender(1);
  Check(!va.FFGetBuffer(&ctx, &spare, 0) && !waits.empty() && waits.back() == 1 && !va.m_getBufferError,
        "return of a render pin permits decoding again");
  av_frame_unref(&spare);
  av_frame_unref(&pic);
  Check(!va.references && pool.NumFree() == 2, "all base surfaces return exactly once");
}

static void OutputChecks()
{
  waits.clear();
  lines.clear();
  Pool p;
  COutput output{};
  output.m_bufferPool = &p;
  CPostproc gpu, cpu;
  cpu.hardware = false;
  CVaapiProcessedPicture pic;
  pic.source = &gpu;
  bool good = true;
  for (auto value : {VA_STATUS_SUCCESS, VA_STATUS_ERROR_DECODING_ERROR, -4, -5})
  {
    pic.videoSurface = 7;
    driver_status = value;
    auto* frame = output.ProcessPicture(pic);
    good &= frame && frame->valid && frame->procPic.videoSurface == 7 && frame->vadsp == &display &&
            frame->procPic.fourcc == pic.fourcc && p.processedPicsAway.size() == 1;
    if (frame)
      output.ProcessReturnPicture(frame);
  }
  Check(good && waits == std::vector<unsigned>{7, 7, 7, 7} && gpu.released == 4 &&
            p.processedPicsAway.empty() && lines.empty(), "hardware output keeps its waits and references, without per-frame logs");
  AVFrame sw;
  pic.source = &cpu;
  pic.frame = &sw;
  auto* frame = output.ProcessPicture(pic);
  Check(frame && frame->procPic.videoSurface == VA_INVALID_SURFACE && cpu.released == 1 &&
            waits.size() == 4, "software output does not wait on old hardware storage");
  if (frame)
    output.ProcessReturnPicture(frame);
  output.OnExit();
  Check(Has({"at output", "decode errors = 1"}), "output reports decode results at thread exit");
  Check(Has({"at output", "other errors = 2", "-5"}), "output reports other errors at thread exit");
  lines.clear();
  output.OnExit();
  Check(!Has({"errors"}), "a second output session starts clean");
  pic.source = nullptr;
  Check(!output.ProcessPicture(pic) && p.picture.released && waits.size() == 4, "missing source does not wait");
}

// A driver that says that the picture is not in its surface: it is not shown, its surface goes back and
// whoever waits for it is told to count again. The next that is there is shown as always.
static void MissingChecks()
{
  waits.clear();
  lines.clear();
  Pool p;
  Config::Stats stats;
  COutput output{};
  output.m_bufferPool = &p;
  output.m_config.missingPictures = true;
  output.m_config.stats = &stats;
  CPostproc gpu;
  auto step = [&](VAStatus status, VASurfaceID surface)
  {
    CVaapiProcessedPicture pic;
    pic.source = &gpu;
    pic.videoSurface = surface;
    p.processedPics.push_back(pic);
    ++stats.processed;
    driver_status = status;
    p.picture = {};
    output.m_controlPort.sent.clear();
    output.m_dataPort.sent.clear();
    output.m_state = O_TOP_CONFIGURED_OUTPUT;
    output.OutputStep();
    return !output.m_dataPort.sent.empty();
  };
  Check(step(VA_STATUS_SUCCESS, 5) && stats.render == 1 && gpu.released == 0 && p.processedPicsAway.size() == 1 &&
            output.m_controlPort.sent.empty() && output.m_state == O_TOP_CONFIGURED_IDLE,
        "a picture that is there goes to the renderer");
  Check(!step(VA_STATUS_ERROR_DECODING_ERROR, 6) && stats.render == 1 && gpu.released == 1 && p.picture.released &&
            p.processedPicsAway.size() == 1 && !stats.processed,
        "one that is not stays out, and its surface and its slot go back");
  Check(output.m_controlPort.sent == std::vector<int>{COutputControlProtocol::STATS} &&
            output.m_state == O_TOP_CONFIGURED_IDLE,
        "the decoder that waits for it counts again");
  Check(Has({"is not shown", "before stays"}) && lines.size() == 1, "the log says it");
  Check(step(-4, 7) && gpu.released == 1, "another error is of the wait: the picture is shown as before");
  bool idle = true;
  lines.clear();
  for (unsigned i = 1; i < MISSING_PICTURES_LIMIT; ++i)
    idle &= !step(VA_STATUS_ERROR_DECODING_ERROR, 8) && output.m_state == O_TOP_CONFIGURED_IDLE;
  Check(idle && lines.empty(), "it is said once, and the decoder goes on");
  Check(step(VA_STATUS_SUCCESS, 9), "a picture in between");
  for (unsigned i = 1; i < MISSING_PICTURES_LIMIT; ++i)
    idle &= !step(VA_STATUS_ERROR_DECODING_ERROR, 8) && output.m_state == O_TOP_CONFIGURED_IDLE;
  Check(idle, "starts the count again");
  Check(!step(VA_STATUS_ERROR_DECODING_ERROR, 8) && output.m_state == O_TOP_ERROR &&
            output.m_controlPort.sent == std::vector<int>{COutputControlProtocol::ERROR} && Has({"30 pictures in a row"}),
        "none for a second: the decoder is opened again");
  Check(waits.size() == 63 && !stats.processed, "each one waited for once and counted");
  // a driver that means a damaged picture by it
  output.m_config.missingPictures = false;
  output.m_missingInRow = 0;
  const auto before = gpu.released;
  Check(step(VA_STATUS_ERROR_DECODING_ERROR, 10) && gpu.released == before,
        "with another driver a damaged picture is shown");
}

int main()
{
  DecoderChecks();
  OutputChecks();
  TestFel();
  MissingChecks();
  std::printf("VA sync: %u checks, %u failed\n", checks, errors);
  return errors ? 1 : 0;
}
