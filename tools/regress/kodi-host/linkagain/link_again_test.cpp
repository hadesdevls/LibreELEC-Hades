/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The signal sent to the display again because somebody asks for it (LinkAgain.h, the action resendsignal): the code of the
 * window system itself (link_again_gen.py), on an output that only remembers when it was off, with a clock of the test.
 * What it has to be: the output off for half a second, once, with any driver; the film told of it as of a change of mode;
 * native output left and entered around it, two seconds apart, with its last entry after half a second off too where the
 * driver sets the output up again for it anyway; and nothing at all while nobody asks. Asked for twice in a minute, Dolby
 * Vision Standard gives way to Low-Latency where the display takes both, for that video, until somebody says that it shows.
 */
#define HAVE_DVBRIDGE 1
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct TestClock
{
  using duration = std::chrono::nanoseconds;
  using rep = duration::rep;
  using period = duration::period;
  using time_point = std::chrono::time_point<TestClock>;
  static constexpr bool is_steady = true;
  static inline time_point at{std::chrono::hours(1)};
  static time_point now() { return at; }
};
static int64_t Ms()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(TestClock::at.time_since_epoch()).count();
}
namespace KODI::TIME
{
static void Sleep(std::chrono::milliseconds time) { TestClock::at += time; }
}

#include "windowing/gbm/HotplugRelink.h"
#include "windowing/gbm/drm/NvidiaDualMode.h"
#include "LinkAgain.inc"
namespace DVBRIDGE { constexpr int TRANSPORT_WIDTH = 3840; }

using namespace KODI::WINDOWING::GBM;
using namespace std::chrono_literals;

static unsigned checks = 0, errors = 0;
static void Check(bool ok, const std::string& what)
{
  ++checks;
  errors += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
}

enum { LOGINFO, LOGWARNING, LOGERROR, LOGDEBUG };
struct CLog
{
  static inline std::vector<std::string> lines;
  static void Log(int, std::string_view text, const auto&...) { lines.emplace_back(text); }
};
struct StringUtils
{
  static std::string Format(std::string_view text, const auto&...) { return std::string(text); }
};
#include "HdrMoreBits.inc"
struct CModeChangeHold { enum class Kind { NONE, START }; Kind kind = Kind::NONE; Kind Holding() const { return kind; } };

struct drmModeModeInfo { int hdisplay = 3840, vdisplay = 2160, vrefresh = 24, clock = 297000; };
struct CDRMConnector
{
  uint32_t id = 55;
  const uint32_t* GetConnectorId() const { return &id; }
  std::string GetName() const { return "HDMI-A-1"; }
};
struct CDRMAtomic;
struct CDRMCrtc
{
  bool on = true;
  std::optional<uint64_t> ReadPropertyValue(std::string_view) const { return on; }
};
struct CDRMUtils
{
  virtual ~CDRMUtils() = default;
  CDRMConnector connector;
  CDRMConnector* GetConnector() { return &connector; }
};
struct CDRMLegacy : CDRMUtils {};
// The output: when it went off and came on, and what it carried
struct CDRMAtomic : CDRMUtils
{
  CDRMCrtc crtc;
  drmModeModeInfo mode;
  bool active = true, transport = false, staged = false, pending = false, refusedLast = false;
  int refuseOff = 0, refuseOn = 0, refuseAll = 0, modesetsAllowed = 0;
  std::optional<TestClock::time_point> modesetAt;
  struct Off { int64_t from, ms; bool transportAfter; };
  std::vector<Off> offs;
  int64_t offAt = 0;
  unsigned inPlace = 0; // changes of the signal with the output on

  bool IsActive() const { return active; }
  bool ModesetPending() const { return pending; }
  std::optional<TestClock::time_point> LastModesetAt() const { return modesetAt; }
  const drmModeModeInfo* GetSelectedMode() const { return &mode; }
  CDRMCrtc* GetCrtc() { return &crtc; }
  bool LastCommitRefused() const { return refusedLast; }
  void AllowModeset() { ++modesetsAllowed; }
  bool SetActive(bool on) { active = on; return true; }
  bool FlipPageTransactional(void* bo, bool modeset)
  {
    refusedLast = !bo || (refuseAll && refuseAll--) || (!active && refuseOff && refuseOff--) ||
                  (active && !crtc.on && refuseOn && refuseOn--);
    if (refusedLast)
      return false;
    if (modeset)
      modesetAt = TestClock::now();
    if (crtc.on && !active)
      offAt = Ms();
    else if (!crtc.on && active)
      offs.push_back({offAt, Ms() - offAt, staged});
    else if (crtc.on && transport != staged)
      ++inPlace;
    crtc.on = active;
    transport = staged;
    return true;
  }
};

struct COutputHandover
{
  enum class Driver { NVIDIA_DRM, KMS_PROPERTIES };
  Driver driver = Driver::KMS_PROPERTIES;
  bool holds = false, on = false, tunnel = false, low = false, hdmi14b = false;
  bool HeldLowLatency() const { return low; }
  bool HeldHdmi14b() const { return hdmi14b; }
  Driver HeldDriver() const { return driver; }
  bool HoldsOutput() const { return holds; }
  bool TransportOn() const { return holds && on; }
  bool HeldHdr10Tunnel() const { return tunnel; }
  bool HeldLinkFromScratch() const { return false; }
  bool TakeRefusalNotice() { return true; }
};
struct DVFlip { bool entryReady = true; };

static int g_modeChangeOutput = 0;

struct CWinSystemGbmGLESContext
{
  std::shared_ptr<CDRMUtils> m_DRM = std::make_shared<CDRMAtomic>();
  CDRMAtomic& D() { return *std::dynamic_pointer_cast<CDRMAtomic>(m_DRM); }
  LINK_AGAIN::CLinkAgain m_linkAgain;
  HOTPLUG_RELINK::CNativeRelink m_dvNativeRelink;
  COutputHandover m_outputHandover;
  CModeChangeHold m_modeHold;
  struct { bool retry = false; bool RetryNeeded() const { return retry; } } m_hdr10Plus;
  bool m_dvEndDeferred = false, m_dvMovePending = false, m_dvHandOver = false, m_dvStartWaits = false;
  bool m_dvRendererNative = false, m_dvMenus = false, m_flipOutputOff = false, m_dispReset = false;
  bool m_relinkDone = false, switching = false;
  uint64_t m_hdrLockEpoch = 0;
  HDR_MORE_BITS::COutputCheck m_hdrCheck;
  TestClock::time_point m_relinkAt{}, m_hdrLockAt{}, m_wokeAt{};
  int64_t backAt = 0, retryAt = 0;
  unsigned lost = 0, back = 0, menusEnded = 0, leftOff = 0, frames = 0;
  LINK_AGAIN::COtherForm m_otherForm;
  bool m_dvOtherForm = false, both = false, playing = true, lowRefused = false, lowChosen = false;
  int m_nWidth = 3840;
  int64_t reopenAt = 0; // the video stream is opened again then
  unsigned asked = 0;
  std::vector<void (CWinSystemGbmGLESContext::*)()> posted;

  void LookForOtherForm();
  void TakeOtherForm();
  void LeaveOtherForm();
  void AskOtherForm() { ++asked; }
  void BetweenFrames(void (CWinSystemGbmGLESContext::*step)()) { posted.push_back(step); }
  bool DVTakesBothForms() const { return both; }
  bool OtherForm(bool on)
  {
    if (on && !playing)
      return false;
    if (m_dvOtherForm != on)
      reopenAt = Ms() + 300;
    m_dvOtherForm = on;
    return true;
  }
  // What nobody saw is over: another video starts (DVNewVideo())
  void AnotherVideo()
  {
    m_dvOtherForm = false;
    reopenAt = Ms() + 300;
  }

  void ResendSignal();
  void LookForLinkAgain();
  HOTPLUG_RELINK::CRefusals<TestClock> m_relinkRefusals;
  void RelinkOffResult(bool off);
  bool LinkAgainBusy() const;

  std::string DriverName() { return "driver"; }
  bool DisplaySwitching() const { return switching; }
  static int64_t NowMs() { return Ms(); }
  bool ModeFromScratch() { return false; }
  void OnLostDevice() { lost += !m_dispReset; m_dispReset = true; }
  void StartDisplayReset() { backAt = Ms() + 1000; }
  void OutputLeftOff() { m_flipOutputOff = true; ++leftOff; }
  bool Commit(bool transport, bool modeset) { D().staged = transport; return D().FlipPageTransactional(this, modeset); }
  void Hide() { D().SetActive(false); if (!Commit(D().transport, true)) {} }
  void Show(bool) { D().SetActive(true); Commit(D().transport, true); }
  void DVMenusStop(const char*)
  {
    if (!m_dvMenus)
      return;
    ++menusEnded;
    EndDVBridge();
    m_dvMenus = false;
  }
  bool EndDVBridge()
  {
    if (!m_outputHandover.holds)
      return true;
    OnLostDevice();
    StartDisplayReset();
    if (!FlipDVBridgePage(m_outputHandover, true, nullptr, false))
      return false;
    m_outputHandover.holds = m_outputHandover.on = false;
    m_dvNativeRelink.Ended();
    return true;
  }
  void DVRelinkTried(bool restored) { m_dvNativeRelink.Tried(restored, Ms()); retryAt = Ms() + 1000; }

  bool FlipDVBridgePage(COutputHandover& state, bool restore, DVFlip* flip, bool withMode)
  {
    auto* drm = &D();
    void* bo = this;
    const bool valid = true;
    bool accepted = false, inPlace = true;
    const auto stage = [&](bool restoring) { drm->staged = !restoring; return true; };
#include "link_again_leave.inc"
#include "link_again_enter.inc"
    if (!accepted && inPlace)
      accepted = drm->FlipPageTransactional(stage(restore) ? bo : nullptr, restore || !state.TransportOn());
#include "link_again_left.inc"
    if (accepted && !restore)
      state.on = true;
    return accepted;
  }

  // One pass of the thread that draws (PresentRender()): the film goes on with it, a frame each 40 ms
  void Frame()
  {
    LookForLinkAgain();
    LookForOtherForm();
    for (const auto step : std::exchange(posted, {}))
      (this->*step)();
    if (reopenAt && Ms() >= reopenAt)
    {
      reopenAt = 0;
      EndDVBridge();
    }
    if (m_outputHandover.holds && m_dvNativeRelink.Leaves() && Ms() >= retryAt)
    {
      retryAt = Ms() + 1000;
      if (EndDVBridge())
        DVRelinkTried(true);
    }
    if (m_dvRendererNative && !m_dvNativeRelink.Holds(Ms(), m_dispReset) && !(m_dvOtherForm && lowRefused))
    {
      if (!m_outputHandover.holds)
      {
        m_outputHandover.holds = true;
        m_outputHandover.low = m_dvOtherForm || lowChosen;
      }
      const bool entry = !m_outputHandover.on;
      if (entry)
      {
        OnLostDevice(); // (its first frame is told of as a change of mode)
        StartDisplayReset();
      }
      DVFlip flip;
      if (FlipDVBridgePage(m_outputHandover, false, &flip, false))
      {
        ++frames;
        if (entry)
          m_dvNativeRelink.Ended();
      }
    }
    if (m_dispReset && Ms() >= backAt)
    {
      m_dispReset = false;
      ++back;
    }
    TestClock::at += 40ms;
  }
  void Run(std::chrono::milliseconds time)
  {
    for (const auto end = TestClock::at + time; TestClock::at < end;)
      Frame();
  }
};

#include "link_again_look.inc"

static std::string Offs(CWinSystemGbmGLESContext& w)
{
  std::string text;
  for (const auto& off : w.D().offs)
    text += " " + std::to_string(off.ms) + (off.transportAfter ? "t" : "");
  return text.empty() ? " none" : text;
}
static bool Half(const CDRMAtomic::Off& off) { return off.ms >= 500 && off.ms < 700; }

static CWinSystemGbmGLESContext Film(COutputHandover::Driver driver, bool native, bool tunnel = false)
{
  CWinSystemGbmGLESContext w;
  w.m_outputHandover.driver = driver;
  w.m_outputHandover.tunnel = tunnel;
  w.m_dvRendererNative = native;
  w.Run(5s);
  w.lost = w.back = 0;
  return w;
}

int main()
{
  using Driver = COutputHandover::Driver;
  {
    auto w = Film(Driver::KMS_PROPERTIES, false);
    Check(w.D().offs.empty() && !w.lost, "nobody asks: the output stays on, and nobody is told anything");
    w.ResendSignal();
    w.Run(5s);
    Check(w.D().offs.size() == 1 && Half(w.D().offs[0]), "an ordinary picture: off once, for half a second:" + Offs(w));
    Check(w.D().crtc.on && w.lost == 1 && w.back == 1, "... on again, and the film told that the display was lost and is back");
    Check(!w.m_linkAgain.Asked() && w.m_relinkDone, "... the request ends with it, and the display's hot-plug is its answer");
    using HDR_MORE_BITS::Made;
    auto& hdr = w.m_hdrCheck;
    hdr.Set(w.m_hdrLockEpoch, Made::RGB_DEEP);
    hdr.Reading();
    w.ResendSignal();
    w.Run(1s);
    Check(w.D().offs.size() == 2 && hdr.Pending(w.m_hdrLockEpoch) == Made::RGB_DEEP,
          "... and again when it is asked again, with HDR looked at after it");
    Check(!hdr.Accept(w.m_hdrLockEpoch), "a read from before the resend cannot lower the new output");
    hdr.Reading();
    Check(hdr.Accept(w.m_hdrLockEpoch), "a read after the resend counts");
    ++w.m_hdrLockEpoch;
    Check(!hdr.Accept(w.m_hdrLockEpoch) && hdr.Pending(w.m_hdrLockEpoch) == Made::NOTHING,
          "starting another video cancels a read still in flight");
    Check(!hdr.Rearm(w.m_hdrLockEpoch), "a resend cannot rearm the previous video");
    hdr.Set(w.m_hdrLockEpoch, Made::YCBCR422);
    Check(!hdr.Accept(w.m_hdrLockEpoch), "a fresh probe cannot adopt an old answer");
    hdr.Reading();
    Check(hdr.Accept(w.m_hdrLockEpoch), "a fresh probe can read the new output");
    hdr.Finish();
    Check(!hdr.Accept(w.m_hdrLockEpoch) && hdr.Rearm(w.m_hdrLockEpoch),
          "the check ends and can still be repeated");
    hdr.Reading();
    hdr.Set(w.m_hdrLockEpoch, Made::NOTHING);
    Check(!hdr.Accept(w.m_hdrLockEpoch) && !hdr.Rearm(w.m_hdrLockEpoch),
          "a mode without the deep HDR request never steps down");
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, false);
    for (int i = 0; i < 50; ++i) // (a key held for 2 s)
    {
      w.ResendSignal();
      w.Frame();
    }
    w.Run(5s);
    Check(w.D().offs.size() == 1, "a key that is held asks once:" + Offs(w));
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, false);
    w.Hide();
    w.ResendSignal();
    w.Run(5s);
    Check(!w.D().crtc.on && !w.m_linkAgain.Asked(), "a display that sleeps is not turned on, and the request ends");
    w.Show(true);
    w.Run(5s);
    Check(w.D().offs.size() == 1, "... nor turned off again once it is on");
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, false);
    w.D().pending = true;
    w.ResendSignal();
    w.Run(3s);
    Check(w.D().offs.empty() && w.D().crtc.on, "a change of mode on its way is not cut in two");
    w.D().pending = false;
    w.D().modesetAt = TestClock::now();
    const int64_t at = Ms();
    w.Run(5s);
    Check(w.D().offs.size() == 1 && w.D().offs[0].from - at >= 2000, "... the output goes off 2 s after it");
    w.D().pending = true;
    w.ResendSignal();
    w.Run(20s);
    w.D().pending = false;
    w.Run(5s);
    Check(w.D().offs.size() == 1 && !w.m_linkAgain.Asked(), "... and not at all where that takes too long: the request ends");
  }
  for (const char* what : {"hold", "end", "move", "video", "start", "told", "stalled", "switch"})
  {
    auto w = Film(Driver::KMS_PROPERTIES, false);
    const std::string_view name = what;
    const auto set = [&](bool on)
    {
      if (name == "hold")
        w.m_modeHold.kind = on ? CModeChangeHold::Kind::START : CModeChangeHold::Kind::NONE;
      (name == "end" ? w.m_dvEndDeferred : name == "move" ? w.m_dvMovePending : name == "video" ? w.m_dvHandOver
       : name == "start" ? w.m_dvStartWaits : name == "stalled" ? w.m_flipOutputOff : w.switching) =
          on && name != "hold" && name != "told";
      g_modeChangeOutput = on && name == "told";
    };
    set(true);
    w.ResendSignal();
    w.Run(1s);
    const bool waits = w.D().offs.empty() && w.m_linkAgain.Asked();
    set(false);
    w.Run(1s);
    Check(waits && w.D().offs.size() == 1, "a request waits for what the output is about to do: " + std::string(name));
  }
  for (const bool tunnel : {false, true})
  {
    const std::string who = tunnel ? "HDR over the tunnel" : "native Dolby Vision";
    auto w = Film(Driver::KMS_PROPERTIES, true, tunnel);
    Check(w.D().offs.empty() && w.D().transport && w.frames > 50, who + ": it enters as always while nobody asks");
    w.ResendSignal();
    const unsigned before = w.frames;
    w.Run(8s);
    const auto& offs = w.D().offs;
    Check(offs.size() == 2 && Half(offs[0]) && !offs[0].transportAfter, who + ": off for half a second as it leaves:" + Offs(w));
    Check(offs.size() == 2 && Half(offs[1]) && offs[1].transportAfter, "... and before it enters again");
    Check(offs.size() == 2 && offs[1].from - (offs[0].from + offs[0].ms) >= 2000, "... two seconds later");
    Check(w.D().transport && w.frames > before + 25 && !w.m_dispReset && w.lost == w.back,
          "... and the film goes on in it, with nobody left waiting for the display");
    w.m_dvRendererNative = false;
    w.EndDVBridge();
    w.Run(3s);
    w.m_dvRendererNative = true;
    w.Run(3s);
    Check(offs.size() == 2 && w.D().transport, "... the video after it leaves and enters as always");
  }
  {
    auto w = Film(Driver::NVIDIA_DRM, true);
    const unsigned inPlace = w.D().inPlace;
    w.ResendSignal();
    w.Run(8s);
    Check(w.D().offs.size() == 1 && Half(w.D().offs[0]) && w.D().inPlace == inPlace + 1 && w.D().transport,
          "nvidia-drm: off for half a second as it leaves, and it enters as in every video:" + Offs(w));
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, true);
    w.D().refuseAll = 4;
    w.ResendSignal();
    w.Run(500ms);
    Check(w.m_outputHandover.holds && w.m_dvNativeRelink.Leaves(), "a refusal to leave: asked for again");
    w.Run(8s);
    Check(w.D().offs.size() == 2 && Half(w.D().offs[0]) && Half(w.D().offs[1]) && w.D().transport,
          "... with the half second still in it:" + Offs(w));
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, false);
    w.m_dvMenus = true;
    w.m_outputHandover.holds = w.m_outputHandover.on = w.D().transport = true;
    w.ResendSignal();
    w.Run(1s);
    Check(w.menusEnded == 1 && w.D().offs.size() == 1 && Half(w.D().offs[0]) && !w.D().transport &&
              w.m_wokeAt != TestClock::time_point{},
          "the menus in Dolby Vision end, with the output off once, and start again later as after a sleep:" + Offs(w));
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, false);
    w.D().refuseOff = 1;
    w.ResendSignal();
    w.Run(3s);
    Check(w.D().crtc.on && w.D().offs.empty() && !w.lost, "the driver refuses to turn the output off: nothing changed, nobody told");
    Check(!w.m_relinkDone && w.m_relinkRefusals.Due(TestClock::now()),
          "a rejected manual OFF leaves the next link check available");
    Check(w.m_relinkRefusals.SameConnector(55) && !w.m_relinkRefusals.SameConnector(72),
          "a rejected manual OFF applies only to the connector in use");
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, false);
    w.D().refuseOn = 1;
    w.ResendSignal();
    w.Run(1s);
    Check(!w.D().crtc.on && w.leftOff == 1 && w.D().modesetsAllowed == 1, "it refuses to turn it on: that is asked again (FlipOutputOn())");
  }
  // Twice in a minute: Standard did not bring the picture back
  const auto twice = [](std::chrono::milliseconds apart, const auto& before)
  {
    auto w = Film(Driver::KMS_PROPERTIES, true);
    w.both = true;
    before(w);
    w.ResendSignal();
    w.Run(apart);
    w.ResendSignal();
    w.Run(7s);
    return w;
  };
  const auto asIs = [](CWinSystemGbmGLESContext&) {};
  {
    auto w = twice(10s, asIs);
    const auto& offs = w.D().offs;
    Check(w.m_dvOtherForm && w.m_outputHandover.low && w.D().transport,
          "asked for again 10 s later: Dolby Vision Standard goes out as Low-Latency");
    Check(offs.size() == 4 && Half(offs[2]) && !offs[2].transportAfter && Half(offs[3]) && offs[3].transportAfter,
          "... with the output off for half a second as Standard leaves, and before Low-Latency enters:" + Offs(w));
    Check(w.asked == 1, "... and the question whether it shows comes once, when the display has had it for a while");
    w.Run(30s);
    Check(w.asked == 1 && w.m_dvOtherForm, "... and waits for its answer");
    w.m_otherForm.Over();
    w.ResendSignal();
    w.Run(8s);
    Check(w.m_outputHandover.low && w.D().offs.size() == 6 && w.asked == 1, "... asked for once more, that form is sent again");
    w.ResendSignal();
    w.Run(8s);
    Check(w.m_outputHandover.low && w.D().offs.size() == 8 && w.asked == 1, "... and again: it never changes back by itself");
    w.LeaveOtherForm();
    w.Run(8s);
    Check(!w.m_dvOtherForm && !w.m_outputHandover.low && w.D().transport, "nobody sees it: Standard goes out again");
  }
  {
    auto w = twice(20ms, asIs);
    Check(!w.m_dvOtherForm && w.D().offs.size() == 2, "two presses in one are one:" + Offs(w));
    w = twice(61s, asIs);
    Check(!w.m_dvOtherForm && !w.asked && w.D().offs.size() == 4, "asked for again after more than a minute: Standard again:" + Offs(w));
    w = twice(10s, [](auto& w) { w.both = false; });
    Check(!w.m_dvOtherForm && !w.asked && w.D().offs.size() == 4, "a display that takes one form keeps it:" + Offs(w));
    w = twice(10s, [](auto& w) { w.m_nWidth = 1920; });
    Check(!w.m_dvOtherForm && w.D().offs.size() == 4, "... and so does Dolby Vision in 1920x1080, which has only one");
    w = twice(10s, [](auto& w) { w.m_outputHandover.hdmi14b = true; });
    Check(!w.m_dvOtherForm, "... and that of a television of 2016");
    w = twice(10s, [](auto& w) { w.m_outputHandover.tunnel = true; });
    Check(!w.m_dvOtherForm, "... and HDR over the tunnel");
    w = twice(10s, [](auto& w) { w.m_outputHandover.low = true; });
    Check(!w.m_dvOtherForm, "... and what goes out as Low-Latency already");
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, true);
    w.both = true;
    for (int i = 0; i < 500; ++i) // (a key held for 20 s)
    {
      w.ResendSignal();
      w.Frame();
    }
    w.Run(5s);
    Check(!w.m_dvOtherForm && w.D().offs.size() == 2, "a key that is held for long asks once too, and changes no form:" + Offs(w));
  }
  {
    auto w = twice(10s, [](auto& w) { w.lowRefused = true; });
    Check(w.m_dvOtherForm && !w.asked && !w.D().transport, "Low-Latency that does not go out: nothing is asked");
    w.Run(12s);
    Check(!w.m_dvOtherForm && !w.asked && w.D().transport && !w.m_outputHandover.low, "... and Standard comes back in 15 s");
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, true);
    w.both = true;
    w.ResendSignal();
    w.Run(10s);
    w.ResendSignal();
    w.Run(4s);
    const bool low = w.m_outputHandover.low && !w.asked;
    w.AnotherVideo();
    w.Run(20s);
    Check(low && !w.asked && !w.m_outputHandover.low && w.D().transport, "another video starts before the question: as the settings say, and nothing is asked");
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, true);
    w.both = true;
    w.ResendSignal();
    w.Run(10s);
    w.ResendSignal();
    w.Run(2s);
    w.lowChosen = true; // (that one goes out as Low-Latency by itself)
    w.AnotherVideo();
    w.Run(20s);
    Check(w.m_outputHandover.low && w.D().transport && !w.asked, "... also where that one is Low-Latency too: the question was about the other");
  }
  {
    auto w = Film(Driver::KMS_PROPERTIES, true);
    w.both = true;
    w.ResendSignal();
    w.Run(10s);
    w.playing = false;
    w.ResendSignal();
    w.Run(20s);
    Check(!w.m_dvOtherForm && !w.asked, "nothing plays by then: nothing changes");
  }
  {
    CWinSystemGbmGLESContext w;
    w.m_DRM = std::make_shared<CDRMLegacy>();
    w.ResendSignal();
    Check(!w.m_linkAgain.Asked(), "a driver without atomic commits: said, and nothing waits");
  }
  std::printf("%u checks, %u failures\n%s\n", checks, errors, errors ? "FAILED" : "PASSED");
  return errors != 0;
}
