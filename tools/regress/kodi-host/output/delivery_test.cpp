// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
#include <algorithm>
#include <cstdint>
#include <deque>
#include <cstdio>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <utility>

namespace
{
int checks, failed;
void Check(bool value, const char* name)
{
  ++checks;
  if (!value)
  {
    ++failed;
    std::printf("FAIL: %s\n", name);
  }
}

struct Engine
{
  int counts{}, abandoned{};
  bool success{true};
  uint64_t Id() const { return 42; }
  bool Count(double) { ++counts; return success; }
  void Abandon() { ++abandoned; }
};

struct Service
{
  struct Taken
  {
    int context{99};
    double cpuUs{};
    std::optional<uint64_t> counted{};
  };
  Engine* engine{};
  std::optional<Taken> taken;
  std::map<uint64_t, int> contexts;
  double cpuSum{};
} service;

bool active;
bool IsActive() { return active; }
Service& Get() { return service; }
int64_t NowUs() { return 1; }

#include "delivery.inc"

void Scopes()
{
  for (bool early : {false, true})
    for (bool accepted : {false, true})
      for (bool counted : {false, true})
      {
        Engine engine;
        engine.success = counted;
        service = {};
        service.engine = &engine;
        service.contexts[41] = 98;
        service.taken.emplace();
        active = false;
        CountForCommit();
        Delivered(true);
        Check(!engine.counts && service.taken, "closed analyzer does no work");
        active = true;
        if (early)
        {
          CountForCommit();
          CountForCommit();
          Check(engine.counts == 1 && !service.contexts.contains(42), "provisional pass");
        }
        Delivered(accepted);
        Delivered(accepted);
        Check(!service.taken && engine.counts == int(early || accepted), "at most one submission");
        Check(service.contexts.at(41) == 98 &&
                  service.contexts.contains(42) == (accepted && counted),
              "publish only matching accepted frames");
        Check(engine.abandoned == int(!early && !accepted), "release unsent work");
      }
  service = {};
}

constexpr int NUM_BUFFERS = 1, FIELD_FULL = 0, VA_FOURCC_P010 = 1, VA_FOURCC_NV12 = 2,
              GL_TEXTURE_2D = 3, DVBRIDGE_P010 = 4, DVBRIDGE_NV12 = 5, DVD_NOPTS_VALUE = -1;
namespace DVBRIDGE
{
constexpr int BASE_LAYER_HLG_TO_PQ = 6;
unsigned VideoNumber() { return 71; }
}

struct CDVBridgeGLES
{
  struct Layer
  {
    int layout{}, width{}, height{}, chroma{}, baseTransfer{}, video{};
    double pts{}, duration{};
    struct Plane { int texture, width, height; } planes[2]{};
  };
};
struct Meter
{
  bool accept{};
  int calls{};
  double pts{};
  uint64_t tag{};
  bool live{true};
  int clears{}, drains{};
  bool full{}, completed{};
  Meter* get() { return live ? this : nullptr; }
  explicit operator bool() const { return live; }
  void reset(bool ready = false) { live = ready; }
};
constexpr int LOGINFO = 1, LOGWARNING = 2;
struct CLog { template<class... T> static void Log(T&&...) {} };
struct Map { int scenes{}, rises{}, ramps{}, bounded{}; };
struct dvbridge_measured_params
{
  int avg_floor{};
  float leave_out{};
  bool leave_burnt{};
} dvbridge_measured_default_params;
bool dvbridge_measured_create(dvbridge_measured_params*) { return true; }
bool dvbridge_measure_create() { return true; }
void dvbridge_measure_reset(Meter* m) { if (m) ++m->clears; }
void dvbridge_measured_reset(Meter*, bool) {}
void dvbridge_scene_map_reset(Map*) {}
void dvbridge_measured_window(Meter*, int, int*) {}
bool dvbridge_measure_full(const Meter* m) { return m->full; }
bool dvbridge_measure_submit(Meter* m, int, int, int, int, int*, double pts, uint64_t tag)
{
  ++m->calls;
  m->pts = pts;
  m->tag = tag;
  return m->accept && !m->full;
}
struct CWinSystemGbmGLESContext
{
  uint64_t epoch{8};
  int calls{}, transfer{}, video{};
  bool accept{};
  uint64_t DVMeasurementEpoch() const { return epoch; }
  Meter m_sceneMeasure, m_sceneMeasured;
  std::optional<uint64_t> m_sceneDrainEpoch;
  struct
  {
    struct { unsigned int attempted{}, accepted{}; } ahead, atDraw;
  } m_sceneTiming;
  void SceneCollectMeasurements()
  {
    ++m_sceneMeasure.drains;
    if (m_sceneMeasure.completed)
      m_sceneMeasure.full = false;
  }
  std::deque<double> m_sceneSubmitted;
  uint64_t m_sceneEpoch{7};
  struct Restart
  {
    bool pending{};
    bool exchange(bool next) { return std::exchange(pending, next); }
  } m_sceneRestart;
  struct Film { bool leaveBurnt{true}; } film;
  Film FilmNow(unsigned) const { return film; }
  float SceneLeaveOut() const { return 0; }
  Map m_sceneMap;
  bool m_sceneMeasureFailed{}, m_sceneTold{}, m_sceneBurntTold{}, m_sceneMeasuredBurnt{true};
  float m_sceneMeasuredLeaveOut{};
  double m_scenePts{DVD_NOPTS_VALUE};
  int m_sceneFrames{}, m_sceneLate{};
  void ResetScene() { ++m_sceneEpoch; m_sceneSubmitted.clear(); }
  uint64_t SceneMeasurementEpoch() const { return m_sceneEpoch; }
  bool SceneMeasureReady();
  bool SceneMeasurePicture(const CDVBridgeGLES::Layer&, bool = false);
  bool DVMeasurePicture(const CDVBridgeGLES::Layer& layer)
  {
    ++calls;
    transfer = layer.baseTransfer;
    video = layer.video;
    return accept;
  }
} windowStub;
#include "scene.inc"
namespace KODI::WINDOWING::GBM { using ::CWinSystemGbmGLESContext; }
struct CServiceBroker
{
  static auto* GetWinSystem() { return &windowStub; }
};
struct CRendererVAAPIGLES
{
  struct Buffer
  {
    bool sceneMeasured{}, sceneMeasureQueued{}, videoBuffer{true}, doviMeasured{true}, doviMeasureQueued{};
    int doviChroma{}, doviBaseTransfer{}, doviVideo{71};
    double scenePts{}, doviPts{42}, doviDuration{};
    unsigned doviMeasureAttempts{}, sceneMeasureAttempts{};
    uint64_t doviMeasureEpoch{}, sceneMeasureEpoch{};
    struct Plane { int id{}, texwidth{}, texheight{}; } fields[1][2];
  } m_buffers[1];
  bool m_isVAAPIBuffer{true}, upload{true}, widen{true};
  int m_vaapiFourcc{VA_FOURCC_P010}, m_textureTarget{GL_TEXTURE_2D};
  int m_sourceWidth{3840}, m_sourceHeight{2160}, fences{};
  bool UploadTexture(int) const { return upload; }
  void AfterRenderHook(int) { ++fences; }
  bool WidenForBridge(int, CDVBridgeGLES::Layer&) const { return widen; }
  void MeasureAhead(int idx);
};

#include "advance.inc"

void Ahead()
{
  for (int format : {VA_FOURCC_P010, VA_FOURCC_NV12})
    for (int transfer : {0, DVBRIDGE::BASE_LAYER_HLG_TO_PQ})
    {
      CRendererVAAPIGLES r;
      auto& b = r.m_buffers[0];
      b.doviBaseTransfer = transfer;
      r.m_vaapiFourcc = format;
      windowStub = {};
      r.MeasureAhead(0);
      if (format == VA_FOURCC_NV12 && !transfer)
      {
        Check(!windowStub.calls && !r.fences, "unsupported 8-bit PQ");
        continue;
      }
      Check(!b.doviMeasureQueued && r.fences == 1, "refused measurement still fenced");
      windowStub.accept = true;
      r.MeasureAhead(0);
      r.MeasureAhead(0);
      Check(b.doviMeasureQueued && r.fences == 2 && windowStub.calls == 2,
            "retry once, never duplicate success");
      Check(windowStub.transfer == transfer && windowStub.video == 71,
            "same transfer and video as presentation");
      ++windowStub.epoch;
      windowStub.accept = false;
      for (int i = 0; i < 120; ++i)
        r.MeasureAhead(0);
      Check(!b.doviMeasureQueued && windowStub.calls == 4 && r.fences == 4,
            "discard invalidates success, persistent failure stays bounded");
      ++windowStub.epoch;
      windowStub.accept = true;
      r.MeasureAhead(0);
      Check(b.doviMeasureQueued && windowStub.calls == 5, "new epoch can recover");
    }
}

void SceneAhead()
{
  CRendererVAAPIGLES r;
  auto& b = r.m_buffers[0];
  b.doviMeasured = false;
  b.sceneMeasured = true;
  b.scenePts = 11000;
  windowStub = {};
  auto& meter = windowStub.m_sceneMeasure;
  r.MeasureAhead(-1);
  r.MeasureAhead(NUM_BUFFERS);
  r.m_vaapiFourcc = VA_FOURCC_NV12;
  r.MeasureAhead(0);
  r.m_vaapiFourcc = VA_FOURCC_P010;
  b.scenePts = DVD_NOPTS_VALUE;
  r.MeasureAhead(0);
  b.scenePts = 11000;
  b.videoBuffer = false;
  r.MeasureAhead(0);
  b.videoBuffer = true;
  Check(!r.fences && !b.sceneMeasureAttempts && !meter.calls, "only timed P010 pictures");

  r.MeasureAhead(0);
  Check(!b.sceneMeasureQueued && r.fences == 1 && meter.calls == 1 &&
            windowStub.m_sceneSubmitted.empty(),
        "refused scene submission is fenced but not recorded");
  meter.accept = true;
  r.MeasureAhead(0);
  r.MeasureAhead(0);
  Check(b.sceneMeasureQueued && r.fences == 2 && meter.calls == 2 &&
            meter.pts == b.scenePts && meter.tag == windowStub.m_sceneEpoch,
        "accepted scene retry uses presentation time and is not repeated");

  // Another buffer can carry the same timestamp.
  b.sceneMeasureQueued = false;
  b.sceneMeasureAttempts = 0;
  r.MeasureAhead(0);
  Check(b.sceneMeasureQueued && meter.calls == 2 && r.fences == 3,
        "an accepted timestamp in this epoch needs no new GPU job");

  windowStub.ResetScene();
  r.upload = false;
  r.MeasureAhead(0);
  Check(!b.sceneMeasureQueued && b.sceneMeasureAttempts == 1 && r.fences == 3,
        "discard clears success, failed texture upload does not create a fence");
  r.upload = true;
  meter.full = meter.completed = true;
  r.MeasureAhead(0);
  Check(b.sceneMeasureQueued && meter.calls == 3 && r.fences == 4 &&
            meter.tag == windowStub.m_sceneEpoch && meter.drains == 1,
        "a completed job makes room for the queued picture after a seek");

  windowStub.ResetScene();
  meter.full = true;
  meter.completed = false;
  meter.accept = false;
  for (int i = 0; i < 120; ++i)
    r.MeasureAhead(0);
  Check(!b.sceneMeasureQueued && r.fences == 6 && meter.calls == 5 && meter.drains == 2,
        "persistent scene failure has one retry and only one early poll in this epoch");
  meter.full = false;
  meter.accept = true;
  CDVBridgeGLES::Layer layer;
  layer.layout = DVBRIDGE_P010;
  layer.pts = b.scenePts;
  const auto& timing = windowStub.m_sceneTiming;
  Check(windowStub.SceneMeasurePicture(layer, true) && meter.calls == 6 &&
            timing.ahead.attempted == 5 && timing.ahead.accepted == 2 &&
            timing.atDraw.attempted == 1 && timing.atDraw.accepted == 1,
        "presentation keeps its own attempt");

  windowStub.ResetScene();
  windowStub.m_sceneRestart.pending = true;
  r.MeasureAhead(0);
  r.MeasureAhead(0);
  Check(b.sceneMeasureQueued && b.sceneMeasureEpoch == windowStub.m_sceneEpoch &&
            meter.calls == 7 && r.fences == 7 && timing.ahead.attempted == 1 &&
            timing.ahead.accepted == 1 && !timing.atDraw.attempted && !timing.atDraw.accepted,
        "the first submission can restart the measurement");
  Check(!windowStub.calls, "scene measurements never use the Dolby Vision meter");
}


void SceneSettings()
{
  // A paused picture can be shown repeatedly after the measurements of
  // the whole queue have been consumed by the previous reducer.
  for (bool previous : {false, true})
    for (bool current : {false, true})
      for (bool restarting : {false, true})
      {
        windowStub = {};
        auto& w = windowStub;
        auto& meter = w.m_sceneMeasure;
        meter.accept = true;
        w.m_sceneMeasured.reset();
        w.film.leaveBurnt = previous;
        CDVBridgeGLES::Layer layer;
        layer.layout = DVBRIDGE_P010;
        layer.pts = 20000;
        const bool submitted = w.SceneMeasurePicture(layer);
        w.m_sceneFrames = 29;
        w.m_sceneLate = 2;
        const auto epoch = w.m_sceneEpoch;
        w.m_sceneRestart.pending = restarting;
        w.film.leaveBurnt = current;
        const bool accepted = w.SceneMeasurePicture(layer);
        const bool changed = restarting || previous != current;
        Check(submitted && accepted && w.m_sceneMeasuredBurnt == current &&
                  w.m_sceneEpoch == epoch + changed && meter.tag == w.m_sceneEpoch &&
                  meter.clears == int(changed) && meter.calls == 1 + int(changed) &&
                  w.m_sceneSubmitted.size() == 1 && w.m_sceneFrames == (restarting ? 0 : 29) &&
                  w.m_sceneLate == (restarting ? 0 : 2),
              "replace a paused measurement only when its interpretation changes or playback restarts");
      }
}

namespace Reading
{
enum class State { WAITING, MEASURED };
struct Shown
{
  State state{State::MEASURED};
  struct { bool valid{true}; } outStats;
  unsigned int measuredVideo{91};
  double measuredSeconds{24.125};
};
unsigned int VideoNow() { return 91; }
struct CServiceBroker
{
  static CServiceBroker* GetGUI() { static CServiceBroker gui; return &gui; }
  CServiceBroker& GetWindowManager() { return *this; }
  bool HasModalDialog(bool) const { return modal; }
  bool modal{};
};
struct Playback
{
  int64_t GetTotalTime() const { return 7200000; }
  int64_t GetTime() const { return 24500; }
  bool IsInMenu() const { return menu; }
  bool menu{};
} movie;
struct CGUIDialogHadesScopes
{
  static CGUIDialogHadesScopes* Current() { static CGUIDialogHadesScopes dialog; return &dialog; }
  static Playback* Player() { return &movie; }
  static bool Allowed() { return true; }
  static void Hold();
  bool HoldReading(int64_t length);
  bool NextReading();
  void DropReadings();
  enum class View { PICTURE, SOUND };
  bool SoundHold() { return false; }
  void SoundGoesOn() {}
  bool IsDialogRunning() const { return true; }
  void Changed() { ++changes; }
  bool m_closing{};
  int changes{}, m_hintUntil{1};
  int64_t m_heldAt{-1}, m_heldLength{};
  unsigned int m_wordsAt{5};
  bool m_wordsDue{true};
  Shown m_shown;
  struct { bool made{true}; bool Made() const { return made; } void Drop() { made = false; } } m_marks;
  View m_view{View::PICTURE};
  // what goes with the reading that another one is compared with
  struct Other
  {
    int64_t at;
    Shown shown;
    int film, display, wave, cells, sound, heard, brought;
  };
  std::unique_ptr<Other> m_other;
  int m_film{}, m_display{}, m_wave{}, m_cells{}, m_fall{}, m_fallIn{};
  std::optional<int> m_soundHeld;
};
#include "hold.inc"

void Test()
{
  using Dialog = CGUIDialogHadesScopes;
  auto& d = *Dialog::Current();
  for (int test = 0; test < 10; ++test)
  {
    d = {};
    movie.menu = test == 1;
    CServiceBroker::GetGUI()->modal = test == 2;
    switch (test)
    {
      case 0: d.m_closing = true; break;
      case 3: d.m_shown.state = State::WAITING; break;
      case 4: d.m_shown.outStats.valid = false; break;
      case 5: ++d.m_shown.measuredVideo; break;
      case 6: d.m_shown.measuredSeconds = -1.0; break;
      case 7: d.m_shown.measuredSeconds = std::numeric_limits<double>::infinity(); break;
      case 8: d.m_shown.measuredSeconds = std::numeric_limits<double>::quiet_NaN(); break;
      case 9: d.m_shown.measuredSeconds = 1e20; break;
    }
    Dialog::Hold();
    Check(d.m_heldAt < 0 && d.changes == 0 && d.m_marks.Made(), "invalid reading or focus");
  }
  for (double seconds : {0.0, 24.125})
  {
    d = {};
    d.m_shown.measuredSeconds = seconds;
    Dialog::Hold();
    Check(d.m_heldAt == (seconds == 0.0 ? 0 : 24125) && d.m_heldLength == 7200000,
          "freeze the measured position, not the later key press");
    Check(d.changes == 1 && !d.m_hintUntil && !d.m_marks.Made(), "never freeze a clipping mask");
    Check(!d.m_wordsDue && d.m_wordsAt == 0, "the next live plot writes its own labels");
    Dialog::Hold();
    Check(d.m_heldAt < 0 && d.changes == 2, "release held reading");
    Check(d.m_other && d.m_other->at == (seconds == 0.0 ? 0 : 24125) && d.m_other->shown.measuredSeconds == seconds,
          "which stays, to be compared with what comes");
    d.m_shown.state = State::WAITING;
    Dialog::Hold();
    Check(d.m_heldAt < 0 && d.m_other && d.changes == 2, "nothing to compare it with yet");
    d.m_shown = {};
    Dialog::Hold();
    Check(d.m_heldAt == 24125 && d.m_other && d.changes == 3, "two moments, both held");
    Dialog::Hold();
    Check(d.m_heldAt < 0 && !d.m_other && d.changes == 4, "and none again");
  }
}
} // namespace Reading
} // namespace

int main()
{
  Scopes();
  Ahead();
  SceneAhead();
  SceneSettings();
  Reading::Test();
  std::printf("DELIVERY %s (%d checks, %d failures)\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed != 0;
}
