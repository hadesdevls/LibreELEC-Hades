// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// vaapi_steps_test.cpp: the thread that prepares VAAPI's pictures and the decoder that waits for them, as the tree has
// them (vaapi_steps_gen.py), with Kodi's messages, events and threads and a driver made here: the steps of a picture
// follow one another without a sleep between them, no picture that is ready is waited for, and nothing goes on after an
// error. A sleep of no time is not free: the kernel gives the thread back some 50 us later (its timer slack), and a
// whole tick later on a machine without high resolution timers.
#include "threads/CriticalSection.h"
#include "threads/Event.h"
#include "threads/Thread.h"
#include "utils/ActorProtocol.h"
#include "utils/log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <dlfcn.h>
#include <list>
#include <mutex>
#include <vector>

using namespace Actor;
using namespace std::chrono_literals;

namespace
{
int checks = 0, failed = 0;
void Check(bool ok, const std::string& what)
{
  ++checks;
  failed += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
}

thread_local bool preparing = false; // the thread of the pictures
std::atomic<int> sleeps{0}; // of that thread, for no time
std::atomic<int> lines{0}; // in the log
} // unnamed namespace

// Every wait with a limit that Kodi's threads make ends here
extern "C" int pthread_cond_clockwait(pthread_cond_t* c, pthread_mutex_t* m, clockid_t clock, const timespec* until)
{
  static const auto real = reinterpret_cast<int (*)(pthread_cond_t*, pthread_mutex_t*, clockid_t, const timespec*)>(
      dlsym(RTLD_NEXT, "pthread_cond_clockwait"));
  timespec now;
  clock_gettime(clock, &now);
  sleeps += preparing && (now.tv_sec > until->tv_sec || (now.tv_sec == until->tv_sec && now.tv_nsec >= until->tv_nsec));
  return real(c, m, clock, until);
}

// ---- what the code of the tree finds around it
struct CountingLog
{
  template<typename... Args>
  static void Log(Args&&...) { ++lines; }
};
#define CLog CountingLog
using VASurfaceID = unsigned;
struct AVCodecContext { void* opaque; };
struct AVBufferRef {};
struct AVFrame
{
  uint8_t* data[4]{};
  AVBufferRef* buf[1]{};
};
void* av_buffer_get_opaque(const AVBufferRef*) { return nullptr; }
#define DVD_CODEC_CTRL_DRAIN 0x1
#define DVD_CODEC_CTRL_HURRY 0x2
#define DVD_CODEC_CTRL_NO_POSTPROC 0x4
struct CDVDVideoCodec
{
  enum VCReturn { VC_NONE, VC_ERROR, VC_FATAL, VC_BUFFER, VC_PICTURE, VC_FLUSHED, VC_NOBUFFER, VC_REOPEN, VC_EOF };
};
struct VideoPicture { int iFlags{0}; };
struct ICallbackHWAccel
{
  bool GetPictureCommon(VideoPicture*) { return true; }
};
#include "vaapi_messages.inc"

struct CVaapiDecodedPicture
{
  VideoPicture DVDPic;
  VASurfaceID videoSurface{0};
  int index{0};
};
struct CVaapiProcessedPicture
{
  VASurfaceID videoSurface{0};
};
//! A picture for the renderer, which gives it back when the next one is shown
struct CVaapiRenderPicture
{
  VASurfaceID surface{0};
  COutputDataProtocol* port{nullptr};
  bool taken{false};
  void Release()
  {
    CVaapiRenderPicture* me = this;
    port->SendOutMessage(COutputDataProtocol::RETURNPIC, &me, sizeof(me));
  }
};
struct CVaapiBufferPool
{
  std::deque<CVaapiDecodedPicture> decodedPics;
  std::deque<CVaapiProcessedPicture> processedPics;
  std::array<CVaapiRenderPicture, 5> pictures;
  CVaapiRenderPicture* Free()
  {
    const auto it = std::find_if(pictures.begin(), pictures.end(), [](const auto& p) { return !p.taken; });
    return it == pictures.end() ? nullptr : &*it;
  }
  bool HasFree() { return Free() != nullptr; }
};
struct CVideoSurfaces
{
  bool IsValid(VASurfaceID) { return true; }
  void MarkRender(VASurfaceID) {}
  bool HasFree() { return true; }
};
//! A driver that gives the picture back, or both fields of it, or nothing at all
struct CPostproc
{
  bool broken{false};
  int fields{1};
  bool AddPicture(CVaapiDecodedPicture& picture)
  {
    m_surface = picture.videoSurface;
    m_left = fields;
    return !broken;
  }
  bool Filter(CVaapiProcessedPicture& picture)
  {
    picture.videoSurface = m_surface;
    return m_left-- > 0;
  }
  TailResult Finish(CVaapiProcessedPicture&) { return TailResult::COMPLETE; }
  bool WantsPic() { return true; }
  bool DoesSync() { return false; }

private:
  VASurfaceID m_surface{0};
  int m_left{0};
};
struct CVaapiConfig
{
  CVaapiBufferStats* stats{nullptr};
};

struct COutput : CThread
{
  explicit COutput(CEvent* in)
    : CThread("Vaapi-Output"),
      m_controlPort("OutputControlPort", in, &m_outMsgEvent),
      m_dataPort("OutputDataPort", in, &m_outMsgEvent)
  {
  }
  void OnStartup() override { preparing = true; }
  void Process() override;
  void StateMachine(int signal, Protocol* port, Message* msg);
  bool HasWork();
  bool PreferPP();
  void InitCycle() {}
  CVaapiRenderPicture* ProcessPicture(CVaapiProcessedPicture& picture)
  {
    CVaapiRenderPicture* free = m_bufferPool->Free();
    *free = {picture.videoSurface, &m_dataPort, true};
    return free;
  }
  void QueueReturnPicture(CVaapiRenderPicture* picture) { picture->taken = false; }
  void ProcessReturnProcPicture(int) {}
  void ProcessSyncPicture() {}
  bool Init() { return true; }
  bool Uninit() { return true; }
  void Flush() {}
  void EnsureBufferPool() {}
  void ReleaseBufferPool(bool) {}
  CEvent m_outMsgEvent;
  COutputControlProtocol m_controlPort;
  COutputDataProtocol m_dataPort;
  int m_state{0};
  bool m_bStateMachineSelfTrigger{false};
  std::chrono::milliseconds m_extTimeout{0};
  bool m_finishing{false};
  CVaapiConfig m_config;
  std::shared_ptr<CVaapiBufferPool> m_bufferPool{std::make_shared<CVaapiBufferPool>()};
  CVaapiDecodedPicture m_currentPicture;
  CPostproc processor;
  CPostproc* m_pp{&processor};
  unsigned int m_missingInRow{0};
};

struct CDecoder
{
  //! The event that the decoder waits on: how long it was waited for at most with a picture there already (whoever
  //! sends one puts it in the queue and sets the event after that)
  struct CWatchedEvent : CEvent
  {
    COutputDataProtocol* port{nullptr};
    std::chrono::duration<double, std::milli> late{0};
    bool Wait(std::chrono::milliseconds most)
    {
      port->Lock();
      const bool there = !port->inMessages.empty();
      port->Unlock();
      const auto start = std::chrono::steady_clock::now();
      const bool set = CEvent::Wait(most);
      if (there)
        late = std::max<decltype(late)>(late, std::chrono::steady_clock::now() - start);
      return set;
    }
  };
  enum { VAAPI_OPEN, VAAPI_ERROR };
  CDecoder()
  {
    m_inMsgEvent.port = &m_vaapiOutput.m_dataPort;
    m_vaapiOutput.m_config.stats = &m_bufferStats;
  }
  void Start()
  {
    m_vaapiOutput.Create();
    Message* reply = nullptr;
    ::Check(m_vaapiOutput.m_controlPort.SendOutMessageSync(COutputControlProtocol::INIT, &reply, 2000ms,
                                                         &m_vaapiOutput.m_config, sizeof(CVaapiConfig)) &&
              reply->signal == COutputControlProtocol::ACC,
          "the thread of the pictures begins");
    if (reply)
      reply->Release();
  }
  ~CDecoder()
  {
    m_vaapiOutput.m_bStop = true;
    m_vaapiOutput.m_outMsgEvent.Set();
    m_vaapiOutput.StopThread();
  }
  CDVDVideoCodec::VCReturn Check(AVCodecContext*) { return CDVDVideoCodec::VC_NONE; }
  CDVDVideoCodec::VCReturn Decode(AVCodecContext* avctx, AVFrame* pFrame);

  CCriticalSection m_DecoderSection;
  bool m_vaapiConfigured{true};
  int m_DisplayState{VAAPI_OPEN};
  int m_codecControl{0};
  bool m_sentPicture{false};
  bool m_drainingInput{false};
  CVideoSurfaces m_videoSurfaces;
  CVaapiBufferStats m_bufferStats;
  CVaapiRenderPicture* m_presentPicture{nullptr};
  CWatchedEvent m_inMsgEvent;
  COutput m_vaapiOutput{&m_inMsgEvent};
};

#include "vaapi_steps.inc"

namespace
{
//! A film of this many pictures, as fast as they are given: the time of each, in us
double Play(CDecoder& decoder, int pictures, int fields)
{
  ICallbackHWAccel accel;
  AVCodecContext context{&accel};
  decoder.m_vaapiOutput.processor.fields = fields;
  int shown = 0;
  bool inOrder = true;
  const auto start = std::chrono::steady_clock::now();
  CDVDVideoCodec::VCReturn result = CDVDVideoCodec::VC_BUFFER;
  const auto took = [&]
  {
    for (; result == CDVDVideoCodec::VC_PICTURE; result = decoder.Decode(&context, nullptr))
    {
      inOrder = inOrder && decoder.m_presentPicture->surface == static_cast<unsigned>(1 + shown / fields);
      ++shown;
    }
  };
  for (int i = 1; i <= pictures && result == CDVDVideoCodec::VC_BUFFER; ++i)
  {
    AVFrame frame;
    frame.data[3] = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(i));
    result = decoder.Decode(&context, &frame);
    took();
  }
  decoder.m_codecControl = DVD_CODEC_CTRL_DRAIN;
  result = decoder.Decode(&context, nullptr);
  took();
  const std::chrono::duration<double, std::micro> time = std::chrono::steady_clock::now() - start;
  Check(result == CDVDVideoCodec::VC_EOF && shown == pictures * fields && inOrder,
        std::to_string(shown) + " pictures of " + std::to_string(pictures * fields) + " are shown, in order");
  return time.count() / pictures;
}
} // unnamed namespace

int main()
{
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  for (const int fields : {1, 2})
  {
    CDecoder decoder;
    decoder.Start();
    sleeps = 0;
    const double took = Play(decoder, 2000, fields);
    std::printf("%.0f us for a picture (%d fields)\n", took, fields);
    std::printf("%.2f sleeps for no time in each\n", sleeps / 2000.0);
    Check(sleeps == 0, "no step sleeps before the next one");
    std::printf("%.2f ms at most for a picture that was there\n", decoder.m_inMsgEvent.late.count());
    Check(decoder.m_inMsgEvent.late < 500ms, "no picture that is ready is waited for");
  }
  {
    // the driver fails, and the player is paused: nothing asks the decoder for a while
    CDecoder decoder;
    decoder.Start();
    decoder.m_vaapiOutput.processor.broken = true;
    ICallbackHWAccel accel;
    AVCodecContext context{&accel};
    AVFrame frame;
    lines = 0;
    const bool atOnce = decoder.Decode(&context, &frame) == CDVDVideoCodec::VC_ERROR;
    std::this_thread::sleep_for(200ms);
    Check(atOnce || decoder.Decode(&context, nullptr) == CDVDVideoCodec::VC_ERROR, "the error of the driver is told");
    std::printf("%d lines in the log\n", lines.load());
    Check(lines <= 3, "and nothing goes on after it");
  }
  std::printf("VAAPI STEPS %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed != 0;
}
