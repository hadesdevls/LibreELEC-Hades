// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The playback of a stream of two views (MV-HEVC) from its packets to the pictures drawn, in real time, to see
// what falls behind on a computer that is short of something, what the player blames and what it does then.
//
// Real: FFmpeg's decoder as Kodi opens it, CMultiviewPacker and KODI::MULTIVIEW of the Kodi tree, and every
// copy of a picture in memory (its two views joined, and its upload: the bytes that glTexSubImage2D copies).
// Written again here from Kodi's code, rule by rule (the names are those of the code):
//   the loop of CVideoPlayerVideo::Process() with CalcDropRequirement() and OutputPicture();
//   CRenderManager: its buffers, WaitForBuffer(), AddVideoPicture(), PrepareNextRender(), GetStats();
//   CVideoPlayer: the queues of packets, the audio that plays in real time from its own, and the seek of
//   HandlePlaySpeed() ("audio stream stalled, triggering re-sync") when it has run dry.
// Told: the time the GPU takes to draw a pair (draw=), and what the help of the graphics card's decoder adds to
// the wait for the decoder (hybrid=); or, with card=1 and FFmpeg built on fake_va.c in place of libva, that help is
// FFmpeg's own, and what is told is how long the card decodes and copies (FAKE_VA_DECODE_US, FAKE_VA_COPY_US).
//
// usage: mvhevc_chain <file> [name=value ...]
//   seconds=20     how long it plays
//   fps=47.952     the pictures a second (0: the file's)
//   threads=24     the frame threads of the decoder
//   draw=22.3      the GPU time of a pair, in ms; draw=22.3@0,10@4.8 changes it at 4.8 s
//   decode=0       what the processor adds to each picture that it decodes both views of, in ms (one that is short)
//   hybrid=17      what the graphics card's decoder of the base view adds to each picture, in ms (-1: no such
//                  decoder: the base view alone plays instead)
//   eye=0x0        the pictures of the decoder are taken for ones of this size: all that is done with them after it
//                  is then done with as many bytes, while the decoding costs what the file does (a small file shows
//                  the copies of 4K on a computer that has other work)
//   card=0         1: the graphics card's decoder is FFmpeg's, on fake_va.c (hybrid= is not used)
//   always=0       1: it is asked from the start, as the setting "Always" does
//   queue=4        the seconds that the queues of packets hold (4 is Kodi's default)
//   mbytes=0       ... and the megabytes the one of the video holds (0: any)
//   every=10       a line every that many seconds
// Prints what changes as it happens, a line every so often, and one of the whole at the end ("total ...").
#include "cores/VideoPlayer/DVDCodecs/Video/MultiviewPacker.h"
#include "cores/VideoPlayer/MultiviewChoice.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
}

#include <emmintrin.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

const Clock::time_point g_start = Clock::now();
double Now() { return std::chrono::duration<double>(Clock::now() - g_start).count(); }
void SleepUntil(double t)
{
  std::this_thread::sleep_until(g_start +
                                std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(t)));
}

struct Config
{
  std::string file;
  double seconds = 20;
  double fps = 0;
  int threads = 24;
  std::vector<std::pair<double, double>> draw{{0.0, 10.0}}; // from this second on, this many ms
  double decode = 0;
  double hybrid = 17;
  int eyeWidth = 0, eyeHeight = 0;
  bool card = false;
  bool always = false;
  double queue = 4;
  double mbytes = 0;
  double every = 10;
} g;

struct Packet
{
  AVPacket* packet = nullptr;
  bool key = false;
};
std::vector<Packet> g_packets; // the file's, in decoding order; it is played over and over
double g_period = 0; // of a picture, in seconds
AVCodecParameters* g_par = nullptr;

// what the video thread has in its queue
struct Message
{
  long number = 0; // of the packet since the start of the playback
  bool drop = false; // before the target of an accurate seek
};

// CRenderManager, with the buffers of CLinuxRendererGLES (NUM_BUFFERS)
constexpr int NUM_BUFFERS = 6;
struct Slot
{
  AVFrame* frame = nullptr;
  double pts = 0;
};

struct Totals
{
  int shown = 0, skipped = 0, dropped = 0;
  double lateSum = 0, lateMax = 0; // of the pictures shown, in ms
  double gapMax = 0; // the longest time one picture stayed, in ms
  double lastShown = -1;
  int evenGaps = 0; // pictures that stayed as many refreshes as the one before
  int lastStay = 0;
  int pictures = 0; // that the video thread handled
  double decoder = 0, join = 0, bufferWait = 0; // ms, in the video thread
  double upload = 0; // ms, in the render thread
  int uploads = 0;
  int audioDry = 0; // the sound ran out
  int resyncs = 0;
  double silent = 0; // s without sound
  int changes = 0; // of decoder
};

struct Player
{
  std::mutex lock;
  std::condition_variable event;
  std::atomic<bool> stop{false};

  // CVideoPlayer: its clock and its queues
  double clockBase = 0; // the time of the video at clockAt
  double clockAt = 0;
  double refresh = 0; // the last one
  bool clockRuns = false;
  std::deque<Message> vq;
  size_t vqBytes = 0;
  long next = 0; // the packet that the demuxer reads next
  bool flush = false; // for the video thread
  long dropBefore = 0; // packets before the target of the seek
  bool insync = false;
  double syncTimer = 0;
  double syncTarget = 0;
  bool dry = false;

  // CRenderManager
  Slot slots[NUM_BUFFERS];
  std::deque<int> queued, freed, discard;
  int presentsource = 0;
  int lateframes = -1;
  std::deque<double> gains; // CDroppingStats: the pictures dropped before they were given to be drawn
  double presentPts = -1; // the picture that was last chosen
  int skipped = 0; // CRenderManager::GetSkippedFrames()

  Totals total, span;
  double spanAt = 0;

  double Time() const { return clockRuns ? clockBase + Now() - clockAt : clockBase; }
  double DemuxTime() const { return static_cast<double>(next) * g_period; }
  int VideoLevel() const
  {
    if (vq.empty())
      return 0;
    if (g.mbytes > 0 && vqBytes > g.mbytes * 1e6)
      return 100;
    return std::min(100, static_cast<int>(std::ceil(100.0 * vq.size() * g_period / g.queue)));
  }
  int AudioLevel() const
  {
    return static_cast<int>(std::ceil(100.0 * std::max(0.0, DemuxTime() - Time()) / g.queue));
  }
} p;

template<class F>
void Count(F f)
{
  f(p.total);
  f(p.span);
}

void Say(const char* fmt, ...)
{
  va_list args;
  va_start(args, fmt);
  char text[600];
  std::vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);
  std::printf("%7.3f %s\n", Now(), text);
  std::fflush(stdout);
}

// ---------------------------------------------------------------- the decoder and what is made of its pictures
enum class Mode
{
  PROCESSOR, // both views by the processor
  HYBRID, // the base view by the graphics card's decoder
  FLAT, // the base view alone
};

AVCodecContext* Open(Mode mode)
{
  const AVCodec* codec = avcodec_find_decoder_by_name("hevc");
  AVCodecContext* ctx = avcodec_alloc_context3(codec);
  avcodec_parameters_to_context(ctx, g_par);
  ctx->thread_count = g.threads;
  ctx->pkt_timebase = AVRational{1, 1000000};
  if (mode != Mode::FLAT)
    av_opt_set(ctx, "view_ids", "-1", AV_OPT_SEARCH_CHILDREN);
  if (mode == Mode::HYBRID && g.card &&
      (av_hwdevice_ctx_create(&ctx->hw_device_ctx, AV_HWDEVICE_TYPE_VAAPI, "/dev/null", nullptr, 0) < 0 ||
       av_opt_set(ctx, "base_layer_decoder", "separate", AV_OPT_SEARCH_CHILDREN) < 0))
    std::exit(3);
  if (avcodec_open2(ctx, codec, nullptr) < 0)
    std::exit(3);
  return ctx;
}

AVPacket* PacketOf(long number)
{
  const long n = static_cast<long>(g_packets.size());
  AVPacket* packet = av_packet_clone(g_packets[number % n].packet);
  const int64_t shift = llround((number / n) * n * g_period * 1e6);
  packet->pts += shift;
  packet->dts += shift;
  return packet;
}

// the staging memory that an upload is copied into (GL keeps the pictures of the last frames in flight)
struct Staging
{
  uint8_t* data = nullptr;
  size_t size = 0;
};

// The bytes that glTexSubImage2D copies, row by row, into memory that the GPU reads (written past the caches, as
// the write-combined memory of a driver is)
void CopyRows(uint8_t*& to, const uint8_t* from, int linesize, int bytes, int rows)
{
  for (int y = 0; y < rows; ++y, from += linesize)
  {
    for (int x = 0; x + 64 <= bytes; x += 64, to += 64)
      for (int i = 0; i < 64; i += 16)
        _mm_stream_si128(reinterpret_cast<__m128i*>(to + i),
                         _mm_loadu_si128(reinterpret_cast<const __m128i*>(from + x + i)));
  }
}

void Upload(const AVFrame* f)
{
  const CMultiviewPair* pair = CMultiviewPair::Of(f);
  static Staging ring[3];
  static int at = 0;
  Staging& s = ring[at = (at + 1) % 3];
  const size_t size = av_image_get_buffer_size(static_cast<AVPixelFormat>(f->format), f->width, f->height, 1);
  if (s.size < size)
  {
    std::free(s.data);
    s.data = static_cast<uint8_t*>(std::aligned_alloc(4096, (size + 8191) & ~size_t{4095}));
    std::memset(s.data, 1, size);
    s.size = size;
  }
  uint8_t* to = s.data;
  // two views still apart: CLinuxRendererGLES::UploadHalves()
  if (pair)
    for (int plane = 0; plane < 3; ++plane)
      for (const AVFrame* half : {&pair->Left(), &pair->Right()})
        CopyRows(to, half->data[plane], half->linesize[plane],
                 av_image_get_linesize(static_cast<AVPixelFormat>(half->format), half->width, plane),
                 plane ? (half->height + 1) / 2 : half->height);
  for (int plane = 0; plane < 3 && !pair; ++plane)
  {
    if (!f->data[plane])
      continue;
    const int bytes = av_image_get_linesize(static_cast<AVPixelFormat>(f->format), f->width, plane);
    CopyRows(to, f->data[plane], f->linesize[plane], bytes, plane ? (f->height + 1) / 2 : f->height);
  }
  _mm_sfence();
}

// A picture of the size of eye= with all that the decoder said of this one, in memory of its own as a decoder's is
void Grow(AVFrame* f)
{
  if (!g.eyeWidth)
    return;
  static AVBufferPool* pool = nullptr;
  const AVPixelFormat format = static_cast<AVPixelFormat>(f->format);
  const int size = av_image_get_buffer_size(format, g.eyeWidth, g.eyeHeight, 64);
  if (!pool)
    pool = av_buffer_pool_init(size,
                               [](size_t bytes)
                               {
                                 AVBufferRef* buffer = av_buffer_alloc(bytes);
                                 if (buffer)
                                   std::memset(buffer->data, 1, bytes);
                                 return buffer;
                               });
  AVFrame* big = av_frame_alloc();
  av_frame_copy_props(big, f);
  big->format = format;
  big->width = g.eyeWidth;
  big->height = g.eyeHeight;
  big->buf[0] = av_buffer_pool_get(pool);
  if (!big->buf[0])
    std::exit(3);
  av_image_fill_arrays(big->data, big->linesize, big->buf[0]->data, format, big->width, big->height, 64);
  big->crop_left = big->crop_right = big->crop_top = big->crop_bottom = 0;
  av_frame_unref(f);
  av_frame_move_ref(f, big);
  av_frame_free(&big);
}

// ---------------------------------------------------------------- the video thread (CVideoPlayerVideo)
struct Picture
{
  AVFrame* frame = nullptr;
  double pts = 0;
  bool dropped = false;
};

struct Decoder
{
  Mode mode = Mode::PROCESSOR;
  AVCodecContext* ctx = nullptr;
  std::unique_ptr<CMultiviewPacker> packer;
  AVFrame* decoded = av_frame_alloc();
  double busy = 0; // CDVDVideoCodecFFmpeg::m_multiviewBusy, ms
  double joined = 0, waited = 0; // of the picture, for the totals
  double last = -1; // when the picture before went out: m_multiviewLast
  bool behind = false; // the player asked for pictures to be dropped, at the last packet: m_codecControlFlags
  std::deque<long> kept; // CVideoPlayerVideo::m_packets: since the last key frame

  void Start(Mode m)
  {
    mode = m;
    avcodec_free_context(&ctx);
    ctx = Open(m);
    packer.reset();
    if (m != Mode::FLAT)
      packer = std::make_unique<CMultiviewPacker>(KODI::MULTIVIEW::BaseEye::LEFT, true);
    if (packer)
      packer->LeaveApart();
    busy = 0;
    last = -1;
  }
  void Reset()
  {
    avcodec_flush_buffers(ctx);
    if (packer)
      packer->Reset(behind);
    kept.clear();
    busy = 0;
    last = -1;
  }
  void Send(long number)
  {
    AVPacket* packet = PacketOf(number);
    if (packet->flags & AV_PKT_FLAG_KEY)
      kept.clear();
    kept.push_back(number);
    const double at = Now();
    avcodec_send_packet(ctx, packet);
    // (the graphics card's decoder of the base view is asked in the part of a picture's decoding that no other
    // thread shares, one picture at a time: ffmpeg-9976)
    if (mode == Mode::PROCESSOR && g.decode > 0)
      SleepUntil(at + g.decode / 1000.0);
    if (mode == Mode::HYBRID && !g.card)
      SleepUntil(at + g.hybrid / 1000.0);
    busy += (Now() - at) * 1000;
    if (packer)
      packer->Sent(false);
    av_packet_free(&packet);
  }
  enum class Got
  {
    NONE,
    PICTURE,
    REOPEN,
  };
  Got Receive(Picture& out, bool late, bool judged)
  {
    for (;;)
    {
      double at = Now();
      const int ret = avcodec_receive_frame(ctx, decoded);
      busy += (Now() - at) * 1000;
      if (ret != 0)
        return Got::NONE;
      Grow(decoded);
      if (packer)
      {
        at = Now();
        const auto made = packer->Add(decoded);
        joined += (Now() - at) * 1000;
        if (made == CMultiviewPacker::Result::NONE)
          continue;
        if (made == CMultiviewPacker::Result::FAILED)
          return Got::REOPEN;
        const double now = Now();
        packer->Paced(late, judged, KODI::MULTIVIEW::PairTimes{busy, 0.0, last < 0 ? 0.0 : (now - last) * 1000, g_period * 1000},
                      1.0 / g_period);
        last = now;
      }
      waited = busy;
      busy = 0;
      if (packer && packer->GivenUp())
      {
        av_frame_unref(decoded);
        return Got::REOPEN;
      }
      out.pts = decoded->best_effort_timestamp / 1e6;
      out.frame = av_frame_alloc();
      av_frame_move_ref(out.frame, decoded);
      return Got::PICTURE;
    }
  }
};

void ReleaseSlot(int i)
{
  av_frame_free(&p.slots[i].frame);
}

// CRenderManager::WaitForBuffer(): -1 when none came in time
int WaitForBuffer(std::unique_lock<std::mutex>& lock, double timeout)
{
  const double end = Now() + timeout;
  while (p.freed.empty())
  {
    p.event.wait_for(lock, std::chrono::duration<double>(std::min(0.05, timeout)));
    if (Now() >= end || p.stop || p.flush)
      return -1;
  }
  return static_cast<int>(p.queued.size() + p.discard.size());
}

void VideoThread()
{
  Decoder d;
  d.Start(g.always ? Mode::HYBRID : Mode::PROCESSOR);
  std::deque<long> again; // the packets given again to a decoder opened again
  KODI::MULTIVIEW::CPairPace pace;
  KODI::MULTIVIEW::HybridTimes times;
  while (!p.stop)
  {
    Message message;
    bool late = false;
    {
      std::unique_lock lock(p.lock);
      if (p.flush)
      {
        p.flush = false;
        again.clear();
        d.Reset();
        for (int i : p.queued)
        {
          ReleaseSlot(i);
          p.freed.push_back(i);
        }
        p.queued.clear();
        p.gains.clear();
        p.presentPts = -1;
        p.lateframes = 0;
        pace.Flushed(Now());
        p.event.notify_all();
      }
      if (!again.empty())
      {
        message.number = again.front();
        message.drop = message.number < p.dropBefore;
        again.pop_front();
      }
      else if (!p.vq.empty())
      {
        message = p.vq.front();
        p.vqBytes -= g_packets[message.number % g_packets.size()].packet->size;
        p.vq.pop_front();
        // CalcDropRequirement(): DROP_VERYLATE
        while (!p.gains.empty() && p.presentPts >= p.gains.front())
          p.gains.pop_front();
        late = p.lateframes / 10 - static_cast<int>(p.gains.size()) > 0 && !p.vq.empty() && !message.drop;
      }
      else
      {
        p.event.wait_for(lock, 10ms);
        continue;
      }
    }
    d.behind = late;
    d.Send(message.number);
    for (;;)
    {
      Picture picture;
      const auto got = d.Receive(picture, late, !message.drop);
      if (got == Decoder::Got::NONE)
        break;
      if (got == Decoder::Got::REOPEN)
      {
        const std::string why = d.packer->Reason();
        const bool slow = d.packer->Slow();
        // CDVDVideoCodecFFmpeg::LeaveMultiview()
        using namespace KODI::MULTIVIEW;
        const WhenSlow next = slow ? AfterSlow(times, d.mode == Mode::HYBRID, d.packer->SlowMs(),
                                               g.hybrid >= 0 ? HybridBase::ASKED : HybridBase::NO_DEVICE)
                                   : WhenSlow::BASE_VIEW;
        const Mode to = next == WhenSlow::WITH_CARD      ? Mode::HYBRID
                        : next == WhenSlow::WITHOUT_CARD ? Mode::PROCESSOR
                                                         : Mode::FLAT;
        Say("a pair waited for %.1f ms with the processor alone, %.1f ms with the card (0: not measured)",
            times.processorMs, times.cardMs);
        Say("CHANGE of decoder to %s: %s",
            to == Mode::HYBRID      ? "the graphics card's for the base view"
            : to == Mode::PROCESSOR ? "the processor alone"
                                    : "2D",
            why.c_str());
        Count([](Totals& t) { ++t.changes; });
        again = d.kept;
        d.Start(to);
        d.kept.clear();
        break;
      }
      const double decoder = d.waited, join = d.joined;
      d.waited = d.joined = 0;
      if (message.drop && picture.pts < p.dropBefore * g_period - 1e-4)
      {
        av_frame_free(&picture.frame);
        continue;
      }
      // OutputPicture()
      std::unique_lock lock(p.lock);
      Count(
          [&](Totals& t)
          {
            ++t.pictures;
            t.decoder += decoder;
            t.join += join;
          });
      // CVideoPlayerVideo::ShowPair(), and OutputPicture() with DVP_FLAG_DROPPED
      if (p.insync && d.mode != Mode::FLAT)
      {
        const int before = pace.Every();
        const bool show =
            pace.Show(Now(), picture.pts, 1.0 / g_period, p.skipped, static_cast<int>(p.queued.size()));
        if (pace.Every() != before)
          Say("PACE: one of every %d is shown; %.1f a second were drawn", pace.Every(), pace.Drawn());
        if (!show)
        {
          p.gains.push_back(picture.pts);
          Count([](Totals& t) { ++t.dropped; });
          av_frame_free(&picture.frame);
          continue;
        }
      }
      const double waitAt = Now();
      for (;;)
      {
        const double maxWait = std::clamp(picture.pts - p.Time() + 0.5, 0.05, 0.5);
        if (WaitForBuffer(lock, maxWait) >= 0 || p.stop || p.flush)
          break;
      }
      const double waited = (Now() - waitAt) * 1000;
      Count([&](Totals& t) { t.bufferWait += waited; });
      if (p.stop || p.flush)
      {
        av_frame_free(&picture.frame);
        break;
      }
      const int i = p.freed.front();
      p.freed.pop_front();
      p.slots[i] = {picture.frame, picture.pts};
      p.queued.push_back(i);
      if (!p.insync)
      {
        // both players are ready: the clock starts at the target
        p.insync = true;
        p.clockBase = std::max(p.syncTarget, picture.pts);
        // (in step with the refreshes, as Kodi keeps it with the display: a picture is due at a refresh)
        p.clockAt = p.refresh;
        p.clockRuns = true;
        p.syncTimer = Now() + 3.0;
      }
      p.event.notify_all();
      lock.unlock();
      // (after a picture the thread asks for messages of priority alone, for 1 ms)
      std::this_thread::sleep_for(1ms);
    }
  }
}

// ---------------------------------------------------------------- the render thread
double DrawMs(double at)
{
  double ms = g.draw.front().second;
  for (const auto& [from, value] : g.draw)
    if (at >= from)
      ms = value;
  return ms;
}

void RenderThread()
{
  double tick = Now();
  std::deque<double> inFlight; // when the GPU ends the frames given to it
  while (!p.stop)
  {
    // the next refresh; a frame is begun with one more at most on the GPU
    tick += g_period;
    if (tick < Now())
      tick += std::ceil((Now() - tick) / g_period) * g_period;
    SleepUntil(tick);
    while (!inFlight.empty() && inFlight.front() <= Now())
      inFlight.pop_front();
    if (inFlight.size() > 1)
      continue;

    AVFrame* draw = nullptr;
    {
      std::unique_lock lock(p.lock);
      p.refresh = tick;
      for (int i : p.discard)
      {
        ReleaseSlot(i);
        p.freed.push_back(i);
      }
      if (!p.discard.empty())
        p.event.notify_all();
      p.discard.clear();
      if (!p.queued.empty() && p.clockRuns)
      {
        // PrepareNextRender()
        const double renderPts = p.Time() + g_period / 2;
        if (renderPts >= p.slots[p.queued.front()].pts)
        {
          auto iter = p.queued.begin();
          int idx = *iter++;
          while (iter != p.queued.end())
          {
            const double x = p.lateframes <= 6 ? 0.98 : 0;
            if (renderPts < p.slots[*iter].pts + x * g_period)
              break;
            idx = *iter++;
          }
          int skipped = 0;
          while (p.queued.front() != idx)
          {
            p.discard.push_back(p.queued.front());
            p.queued.pop_front();
            ++skipped;
          }
          const double late = renderPts - p.slots[idx].pts;
          const int lateframes = static_cast<int>(late / g_period);
          p.lateframes = lateframes ? p.lateframes + lateframes : 0;
          p.discard.push_back(p.presentsource);
          p.presentsource = idx;
          p.presentPts = p.slots[idx].pts;
          p.skipped += skipped;
          p.queued.pop_front();
          draw = p.slots[idx].frame;
          const double now = Now();
          Count(
              [&](Totals& t)
              {
                ++t.shown;
                t.skipped += skipped;
                const double lateMs = (late - g_period / 2) * 1000;
                t.lateSum += lateMs;
                t.lateMax = std::max(t.lateMax, lateMs);
                if (t.lastShown >= 0)
                {
                  t.gapMax = std::max(t.gapMax, (now - t.lastShown) * 1000);
                  const int stay = static_cast<int>(std::lround((now - t.lastShown) / g_period));
                  t.evenGaps += stay == t.lastStay;
                  t.lastStay = stay;
                }
                t.lastShown = now;
              });
        }
      }
    }
    if (!draw)
      continue;
    const double at = Now();
    Upload(draw);
    const double ms = (Now() - at) * 1000;
    {
      std::unique_lock lock(p.lock);
      Count(
          [&](Totals& t)
          {
            t.upload += ms;
            ++t.uploads;
          });
    }
    const double from = std::max(Now(), inFlight.empty() ? 0.0 : inFlight.back());
    inFlight.push_back(from + DrawMs(Now()) / 1000);
  }
}

// ---------------------------------------------------------------- CVideoPlayer
void Line(const char* what, const Totals& t, double seconds)
{
  const double n = std::max(1, t.pictures);
  std::printf("%7.3f %s: %.1f pairs a second shown, %.1f skipped, %.1f dropped; %.0f ms late on average, %.0f at "
              "most; longest still %.0f ms; %.0f %% stayed as the one before; a pair in the video thread: decoder "
              "%.2f ms, join %.2f ms, wait for a buffer %.2f ms; upload %.2f ms; the sound ran out %d times "
              "(%.1f s silent), %d jumps, %d changes of decoder\n",
              Now(), what, t.shown / seconds, t.skipped / seconds, t.dropped / seconds,
              t.shown ? t.lateSum / t.shown : 0.0, t.lateMax, t.gapMax, t.shown > 1 ? 100.0 * t.evenGaps / t.shown : 0.0,
              t.decoder / n, t.join / n, t.bufferWait / n, t.uploads ? t.upload / t.uploads : 0.0, t.audioDry,
              t.silent, t.resyncs, t.changes);
  std::fflush(stdout);
}

void PlayerThread()
{
  double last = Now();
  while (Now() < g.seconds)
  {
    std::this_thread::sleep_for(4ms);
    std::unique_lock lock(p.lock);
    const double now = Now();
    // the demuxer reads while both players take packets
    bool pushed = false;
    while (p.VideoLevel() < 100 && p.AudioLevel() < 100)
    {
      p.vq.push_back({p.next, p.next < p.dropBefore});
      p.vqBytes += g_packets[p.next % g_packets.size()].packet->size;
      ++p.next;
      pushed = true;
    }
    if (pushed)
      p.event.notify_all();
    // the sound plays in real time from its queue
    const bool dry = p.insync && p.AudioLevel() == 0;
    if (dry && !p.dry)
      Count([](Totals& t) { ++t.audioDry; });
    if (dry || !p.insync)
      Count([&](Totals& t) { t.silent += now - last; });
    p.dry = dry;
    // HandlePlaySpeed()
    if (dry && now > p.syncTimer)
    {
      const double target = p.Time();
      const double shown = p.slots[p.presentsource].frame ? p.slots[p.presentsource].pts : 0;
      Say("audio stream stalled, triggering re-sync: the picture is %.0f ms behind; video queue %d %%",
          (target - shown) * 1000, p.VideoLevel());
      Count([](Totals& t) { ++t.resyncs; });
      p.vq.clear();
      p.vqBytes = 0;
      p.flush = true;
      p.insync = false;
      p.clockBase = target;
      p.clockRuns = false;
      p.syncTarget = target;
      p.dropBefore = static_cast<long>(target / g_period);
      long key = p.dropBefore;
      while (key > 0 && !g_packets[key % g_packets.size()].key)
        --key;
      p.next = key;
      p.event.notify_all();
    }
    last = now;
    if (now - p.spanAt >= g.every)
    {
      Line("span", p.span, now - p.spanAt);
      const double lastShown = p.span.lastShown;
      p.span = {};
      p.span.lastShown = lastShown;
      p.spanAt = now;
    }
  }
  p.stop = true;
  p.event.notify_all();
}

// The place of each packet's picture among those of the file, as they are shown: the timestamps of a file made of a
// bare stream are those of the packets, in the order they are decoded. The base view is decoded once for it.
bool Order()
{
  AVCodecContext* ctx = Open(Mode::FLAT);
  AVFrame* frame = av_frame_alloc();
  std::vector<int> place(g_packets.size(), -1);
  int next = 0;
  size_t sent = 0;
  for (;;)
  {
    const int got = avcodec_receive_frame(ctx, frame);
    if (got == AVERROR_EOF)
      break;
    if (got == 0)
      place.at(frame->pts) = next++;
    else if (sent <= g_packets.size())
    {
      AVPacket* packet = sent < g_packets.size() ? av_packet_clone(g_packets[sent].packet) : nullptr;
      if (packet)
        packet->pts = packet->dts = static_cast<int64_t>(sent);
      avcodec_send_packet(ctx, packet);
      av_packet_free(&packet);
      ++sent;
    }
    else
      break;
  }
  av_frame_free(&frame);
  avcodec_free_context(&ctx);
  for (size_t i = 0; i < place.size(); ++i)
  {
    if (place[i] < 0)
      return false;
    g_packets[i].packet->pts = llround(place[i] * g_period * 1e6);
    g_packets[i].packet->dts = llround(static_cast<double>(i) * g_period * 1e6);
  }
  return true;
}

bool Read()
{
  AVFormatContext* fmt = nullptr;
  if (avformat_open_input(&fmt, g.file.c_str(), nullptr, nullptr) < 0 || avformat_find_stream_info(fmt, nullptr) < 0)
    return false;
  const int si = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  if (si < 0)
    return false;
  AVStream* st = fmt->streams[si];
  g_par = avcodec_parameters_alloc();
  avcodec_parameters_copy(g_par, st->codecpar);
  if (!(g.fps > 0))
    g.fps = av_q2d(st->avg_frame_rate);
  g_period = 1.0 / g.fps;
  AVPacket* packet = av_packet_alloc();
  while (av_read_frame(fmt, packet) >= 0)
  {
    if (packet->stream_index == si)
    {
      // (nor is any left out for the edit list that such a file gets)
      packet->flags &= ~AV_PKT_FLAG_DISCARD;
      g_packets.push_back({av_packet_clone(packet), (packet->flags & AV_PKT_FLAG_KEY) != 0});
    }
    av_packet_unref(packet);
  }
  av_packet_free(&packet);
  avformat_close_input(&fmt);
  return !g_packets.empty() && g_packets.front().key && Order();
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
    return 2;
  g.file = argv[1];
  for (int i = 2; i < argc; ++i)
  {
    const std::string arg = argv[i];
    const size_t eq = arg.find('=');
    if (eq == std::string::npos)
      return 2;
    const std::string name = arg.substr(0, eq), value = arg.substr(eq + 1);
    const double number = std::atof(value.c_str());
    if (name == "seconds")
      g.seconds = number;
    else if (name == "fps")
      g.fps = number;
    else if (name == "threads")
      g.threads = static_cast<int>(number);
    else if (name == "decode")
      g.decode = number;
    else if (name == "hybrid")
      g.hybrid = number;
    else if (name == "eye")
      std::sscanf(value.c_str(), "%dx%d", &g.eyeWidth, &g.eyeHeight);
    else if (name == "card")
      g.card = number != 0;
    else if (name == "always")
      g.always = number != 0;
    else if (name == "queue")
      g.queue = number;
    else if (name == "mbytes")
      g.mbytes = number;
    else if (name == "every")
      g.every = number;
    else if (name == "draw")
    {
      g.draw.clear();
      size_t from = 0;
      while (from < value.size())
      {
        const size_t end = std::min(value.find(',', from), value.size());
        const std::string part = value.substr(from, end - from);
        const size_t sep = part.find('@');
        g.draw.emplace_back(sep == std::string::npos ? 0.0 : std::atof(part.c_str() + sep + 1), std::atof(part.c_str()));
        from = end + 1;
      }
    }
    else
      return 2;
  }
  av_log_set_level(AV_LOG_ERROR);
  if (!Read())
    return 1;
  for (int i = 1; i < NUM_BUFFERS; ++i)
    p.freed.push_back(i);
  p.spanAt = Now();
  const double began = Now();
  std::thread video(VideoThread), render(RenderThread);
  PlayerThread();
  video.join();
  render.join();
  Line("total", p.total, Now() - began);
  return 0;
}
