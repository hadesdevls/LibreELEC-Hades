// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
//
// A new stream may have the same layout and timestamps as its predecessor.
// Give each track a different peak. Model the picture slots and GPU submissions.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>
#include <optional>

#include "DVHdr10PlusFill.h"

#define HAVE_DVBRIDGE 1

namespace
{
int checks{}, failures{};
void Check(bool ok, const char* what)
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what);
  }
}

constexpr int NUM_BUFFERS = 4, DVBRIDGE_P010 = 1, DVBRIDGE_BASE_HLG_TO_PQ = 2;
constexpr double DVD_NOPTS_VALUE = -1;
struct CDVBridgeGLES
{
  struct Layer
  {
    int layout{DVBRIDGE_P010}, width{3840}, height{2160}, baseTransfer{};
    double pts{};
    struct { int texture{}; } planes[2];
  };
};
struct Meter
{
  int jobs{}, resets{}, peak{};
  bool retained{};
  uint64_t tag{};
  double first{}; // the first picture asked for since the last reset
  Meter* get() { return this; }
  explicit operator bool() const { return true; }
};
void dvbridge_dvplus_reset(Meter* m) { ++m->resets; }
void dvbridge_dvplus_gl_reset(Meter* m) { ++m->resets; }
void dvbridge_measure_reset(Meter* m) { ++m->resets; m->first = 0; }
void dvbridge_measured_reset(Meter* m, bool keep) { m->retained = keep; }
void dvbridge_scene_map_reset(int* map) { *map = 0; }
void dvbridge_measured_window(Meter*, int, int*) {}
bool dvbridge_measure_full(const Meter*) { return false; }
bool dvbridge_measure_submit(Meter* m, int code, int, int, int, int*, double pts, uint64_t tag)
{
  ++m->jobs;
  m->peak = code;
  if (!m->first)
    m->first = pts;
  m->tag = tag;
  return true;
}
bool dvbridge_measure_submit_ex(Meter* m, int code, int c, int w, int h, int* win, double pts,
                                uint64_t tag, bool)
{
  return dvbridge_measure_submit(m, code, c, w, h, win, pts, tag);
}

struct CWinSystemGbmGLESContext
{
  bool m_dvBridge{true}, m_dvFillHaveLast{};
  struct { bool HoldsOutput() const { return true; } } m_outputHandover;
  std::atomic<bool> m_sceneRestart{}, m_dvMeasureRestart{};
  uint64_t m_sceneEpoch{}, m_dvMeasureEpoch{};
  std::optional<uint64_t> m_sceneDrainEpoch;
  struct
  {
    struct { unsigned int attempted{}, accepted{}; } ahead, atDraw;
  } m_sceneTiming;
  void SceneCollectMeasurements() {}
  std::deque<double> m_sceneSubmitted, m_dvMeasureSubmitted;
  double m_scenePts{DVD_NOPTS_VALUE}, m_dvMeasuredPts{DVD_NOPTS_VALUE}, m_dvFillPts{DVD_NOPTS_VALUE};
  Meter m_sceneMeasure, m_sceneMeasured, m_dvMeasure, m_dvMeasured;
  ::KODI::WINDOWING::GBM::CDVHdr10PlusFill m_dvFill;
  int m_sceneMap{};
  Meter m_dvPlus, m_dvPlusGl;
  std::atomic<bool> m_dvPlusRestart{};
  int m_dvPlusOn{1};
  unsigned int m_dvPlusSerial{}, m_dvPlusProvisionalFrames{};
  double m_dvPlusPresentedPts{DVD_NOPTS_VALUE};
  double m_dvPlusMeasuredPts{DVD_NOPTS_VALUE}, m_dvPlusStartPts{DVD_NOPTS_VALUE};
  std::optional<int> m_dvPlusProvisional, m_dvPlusCopied;
  void DVPlusResetMeasurements();
  bool DVPlusBeginPicture(double, unsigned int);
  bool DVMeasureReady() const { return true; }
  bool SceneMeasureReady() const { return true; }
  void DVCollectMeasurements() {}
  void DVBridgeDiscarded() {}
  void ResetVideoMeasurements(bool);
  bool SceneMeasurePicture(const CDVBridgeGLES::Layer&, bool = false);
  bool DVMeasurePicture(const CDVBridgeGLES::Layer&);
};
#include "measure.inc"

namespace KODI::WINDOWING::GBM { using ::CWinSystemGbmGLESContext; }
struct CServiceBroker
{
  static inline CWinSystemGbmGLESContext* context{};
  static auto* GetWinSystem() { return context; }
};

struct CRenderManager
{
  CWinSystemGbmGLESContext display;
  bool m_showVideo{}, m_latencyDiscarded{};
  int m_presentsource{}, m_lateframes{}, m_presentstep{};
  uint64_t m_addSerial{};
  struct { uint64_t serial{}; CDVBridgeGLES::Layer layer; } m_Queue[NUM_BUFFERS]{};
  std::mutex m_presentlock;
  std::deque<int> m_discard, m_queued;
  enum { PRESENT_IDLE, PRESENT_READY };
  struct { void Reset() {} } m_activeArea;
  struct { void notifyAll() {} } m_presentevent;
  CRenderManager* m_pRenderer{this};
#include "state.inc"
  void DiscardBuffer();
  void Open()
  {
    auto& m_renderManager = *this;
#include "open.inc"
  }
  void Add(int slot, double pts, int peak)
  {
    auto& entry = m_Queue[slot];
    entry.serial = ++m_addSerial;
    entry.layer.pts = pts;
    entry.layer.planes[0].texture = peak;
    m_queued.push_back(slot);
  }
  void MeasureAhead(int slot)
  {
    display.DVMeasurePicture(m_Queue[slot].layer);
    display.SceneMeasurePicture(m_Queue[slot].layer);
  }
  void Render(bool advance)
  {
    if (advance)
    {
      m_presentsource = m_queued.front();
      m_queued.pop_front();
    }
#include "ahead.inc"
    MeasureAhead(m_presentsource);
  }
};
#include "discard.inc"

void Rebuilt()
{
  CWinSystemGbmGLESContext w;
  Check(!w.DVPlusBeginPicture(10, 1), "a first picture has no packet to replace");
  w.m_dvPlusCopied = 42;
  w.m_dvPlusMeasuredPts = w.m_dvPlusStartPts = 10;
  w.m_dvPlusProvisional = 12;
  w.m_dvPlusProvisionalFrames = 5;
  Check(!w.DVPlusBeginPicture(10, 1) && w.m_dvPlusGl.resets == 0,
        "keep the reading while paused");
  w.ResetVideoMeasurements(true);
  Check(w.m_dvPlus.resets == 1, "discard the rebuilt CPU scene on seek");
  Check(w.m_dvPlusGl.resets == 1, "discard old GPU callbacks on seek");
  Check(w.m_dvPlusMeasuredPts == DVD_NOPTS_VALUE && w.m_dvPlusStartPts == DVD_NOPTS_VALUE,
        "a timestamp can be measured again");
  Check(!w.m_dvPlusProvisional && w.m_dvPlusProvisionalFrames == 0,
        "discard the old provisional metadata and its age");
  Check(w.m_dvPlusCopied == 42, "a failed reconstruction may still show the last copy");
  Check(w.DVPlusBeginPicture(10, 1), "a seek takes precedence over repeated identity");
  Check(!w.DVPlusBeginPicture(11, 2) && w.m_dvPlusGl.resets == 1,
        "ordinary progress preserves the scene");
  Check(w.DVPlusBeginPicture(11, 3), "new picture at the same time");
  Check(w.DVPlusBeginPicture(10, 4), "time goes back without a queue flush");
  w.ResetVideoMeasurements(false);
  Check(w.DVPlusBeginPicture(10, 4), "a stream change also starts a fresh scene");
}

void TrackAndSeek()
{
  CRenderManager r;
  auto& w = r.display;
  CServiceBroker::context = &w;
  const auto& dv = w.m_dvMeasure;
  const auto& scene = w.m_sceneMeasure;
  r.Open();
  r.Add(0, 100, 3700);
  r.Add(1, 101, 3700);
  r.Render(true);
  Check(dv.jobs == 2 && scene.jobs == 2, "measure both pictures once");
  r.Render(false);
  Check(dv.jobs == 2 && scene.jobs == 2, "pause reuses the same queue");

  // A second discard can come from the synchronized seek after opening the track.
  r.Open();
  r.DiscardBuffer();
  r.Add(2, 100, 2400);
  r.Add(3, 101, 2400);
  w.m_scenePts = w.m_dvMeasuredPts = w.m_dvFillPts = 100;
  w.m_dvFillHaveLast = true;
  const auto epoch = w.m_dvMeasureEpoch;
  r.Render(false);
  Check(w.m_dvMeasureEpoch == epoch && w.m_dvFillHaveLast,
        "a held picture cannot consume the new track reset");
  r.Render(true);
  Check(dv.jobs == 4 && dv.peak == 2400, "measure the new track despite identical PTS");
  Check(scene.jobs == 4 && scene.peak == 2400, "measure the new scene despite identical PTS");
  Check(!w.m_dvFillHaveLast && w.m_dvFillPts == DVD_NOPTS_VALUE,
        "do not repeat the previous HDR10+ reading");
  Check(!w.m_sceneMeasured.retained && !w.m_dvMeasured.retained, "new track clears its area");
  Check(w.m_scenePts == DVD_NOPTS_VALUE && w.m_dvMeasuredPts == DVD_NOPTS_VALUE,
        "do not reset a second time on a timestamp jump");
  Check(dv.tag == w.m_dvMeasureEpoch && scene.tag == w.m_sceneEpoch,
        "new measurements carry the current epoch");

  r.Render(true);
  r.DiscardBuffer();
  r.Add(0, 900, 2700);
  r.Add(1, 901, 2700);
  r.Render(false);
  Check(dv.jobs == 4 && scene.jobs == 4, "never measure future frames under the old picture");
  r.Render(true);
  Check(w.m_sceneMeasured.retained && w.m_dvMeasured.retained, "a seek keeps the stream's area");
  Check(dv.jobs == 6 && scene.jobs == 6, "measure only the new queue");
  Check(dv.first == 900 && scene.first == 900, "the picture shown now is measured before the ones after it");
  r.Render(true);
  r.Render(false);
  Check(dv.jobs == 6 && scene.jobs == 6, "advance and pause reuse the queued work");
}
} // namespace

int main()
{
  TrackAndSeek();
  Rebuilt();
  std::printf("MEASUREMENT-QUEUE %s (%d checks, %d failures)\n",
              failures == 0 ? "PASSED" : "FAILED", checks, failures);
  return failures != 0;
}
