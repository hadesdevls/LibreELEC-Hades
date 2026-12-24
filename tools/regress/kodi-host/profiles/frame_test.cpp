/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The actual reader, decisions and render hooks, with initial synthetic flip and clock.
namespace
{
struct Display : Output
{
  I::CProfileFrames m_dvProfileFrames;
  bool m_dvAheadPending{};
  std::atomic<bool> m_dvProfileChanged{};
  struct
  {
    bool valid{};
  } m_dvShown;
  struct
  {
    int TakeOutFenceFd() const { return 1; }
  } drm;
  const decltype(drm)* m_DRM = &drm;
  bool received{};
  static constexpr int DV_FLIP_WAIT_MS = 1000;

  bool WaitFence(int, int) const { return received; }

  int brighter{};

  // What native output takes from the profile of the current film, with either reading.
  void Take() { brighter = P::Override(setting, D::VideoNumber()).value_or(0); }
  void Start()
  {
    // PROFILE_LOAD
    Take();
  }
  void Reload()
  {
    // PROFILE_RELOAD
    Take();
  }
  void DVProfileReread(bool) { Reload(); }
  // The renderer of a film takes native output that is already held.
  void HandOver()
  {
    // PROFILE_HANDOVER
  }
  void Prepare(unsigned int decoded, bool measuredPicture = false, unsigned int hdr10Plus = 0)
  {
    struct
    {
      unsigned int video;
    } layer{decoded};
    // PROFILE_PREPARE
  }
  void Commit(bool accepted = true, bool pending = false)
  {
    m_dvShown.valid = accepted;
    m_dvAheadPending = pending;
    // PROFILE_COMMIT
  }
  void Flipped()
  {
    // PROFILE_FLIP
  }
  void Wait()
  {
    if (!m_dvAheadPending)
      return;
    // PROFILE_WAIT
  }
  void Stalled()
  {
    // PROFILE_TIMEOUT
  }
  bool checking{true};
  I::Publishing publishing{true, false, false};
  std::string hdrType{"dolbyvision"};
  struct
  {
    std::string signal{"dv"};
  } input;
  I::PictureProcessing processing{64566, 0, 64573, 0, 1};

  I::PresentedProfile Collect(unsigned int detailsVideo, uint64_t at)
  {
    const auto now = std::chrono::steady_clock::time_point{std::chrono::milliseconds{at}};
    const unsigned int video = D::VideoNumber();
    const auto decision = P::DecisionOf(video);
    I::PresentedProfile readerProfile;
    // PROFILE_OBSERVE
    return readerProfile;
  }
};

struct Viewer : Session
{
  Display display;
  uint64_t tick{5};

  Viewer()
  {
    pictureNow.shown.reset();
    display.Start();
  }

  bool Read(bool settled = true)
  {
    const I::PresentedProfile sample = display.Collect(video, ++tick);
    home.Finish(home.Begin(), settled, &sample);
    pictureNow.settled = settled;
    pictureNow.sample = std::stoull(home.Read(I::DETAIL_SAMPLE, {}));
    pictureNow.revision = settled ? std::stoull(home.Read(I::DETAIL_REVISION, {})) : 0;
    return pictureNow.Bind(home.Presented(pictureNow.revision));
  }

  void Submit(bool queued = false)
  {
    display.Prepare(video);
    display.Commit(true, queued);
  }
};

void Switches()
{
  Viewer tv;
  auto& r = tv.pictureNow;
  auto& monitor = tv.display;
  const auto before = files;
  const int saved = writes;
  Check(!tv.Read() && !r.shown && !r.stamp, "reading the decision does not display it");
  monitor.Prepare(tv.video);
  Check(!tv.Read(), "preparing the picture is insufficient");
  monitor.Commit();
  Check(tv.Read() && r.shown == r.current && r.stamp == tv.tick, "the blocking commit completed");
  const auto initial = V::Begin(r, 2, tv.tick);
  const auto previewTicket = initial ? V::Switch(r, tv.tick, initial->action, true) : 0;
  const auto alternate = P::DecisionOf(tv.video);
  Check(previewTicket && alternate && alternate != r.current && !tv.Read() && !r.shown,
        "the requested profile cannot inherit the picture on screen");
  monitor.Reload();
  Check(!monitor.m_dvShown.valid, "redraw the paused picture after rereading settings");
  tv.Submit(true);
  Check(!tv.Read() && !r.shown, "an accepted queued frame has not flipped yet");
  monitor.Flipped();
  tv.Submit(true);
  const bool shown = tv.Read();
  const auto view = shown ? V::Observe(r, tv.tick) : std::optional<Trial::View>{};
  Check(shown && r.shown == alternate && view && view->preview && view->action == previewTicket,
        "only the confirmed frame lets the owner see the alternate");
  monitor.Flipped();
  const auto restoreTicket = V::Switch(r, tv.tick, previewTicket, false);
  monitor.Reload();
  tv.Submit(true);
  monitor.Wait();
  Check(restoreTicket && !tv.Read() && monitor.m_dvAheadPending, "a missing fence cannot confirm a restore");
  monitor.received = true;
  monitor.Wait();
  const bool back = tv.Read();
  const auto restored = back ? V::Observe(r, tv.tick) : std::optional<Trial::View>{};
  Check(back && !monitor.m_dvAheadPending && r.shown == r.current && restored &&
            !restored->preview && restored->action == restoreTicket && before == files && writes == saved,
        "the existing wait confirms the restore without a write");
  const auto secondPreview = V::Switch(r, tv.tick, restoreTicket, true);
  const auto secondRestore = V::Switch(r, tv.tick, secondPreview, false);
  Check(secondPreview && secondRestore && P::DecisionOf(tv.video) == r.current && !tv.Read(),
        "switching twice cannot reuse a receipt with the same pointer");
  monitor.Reload();
  tv.Submit();
  Check(tv.Read() && r.shown == r.current && V::Observe(r, tv.tick),
        "a new frame can confirm that same pointer");
}

void Receipts()
{
  Viewer tv;
  auto& r = tv.pictureNow;
  tv.Submit();
  Check(tv.Read(), "a scoped viewer receives a settled picture");
  const auto first = tv.home.Presented(r.sample);
  auto mismatch = [&](auto change)
  {
    auto copy = r;
    change(copy);
    return !copy.Bind(first) && !copy.shown && !copy.stamp;
  };
  Check(mismatch([](auto& x) { ++x.context.movie; }), "another movie");
  Check(mismatch([](auto& x) { ++x.context.rules; }), "another edition of the rules");
  Check(mismatch([](auto& x) { ++x.context.account; }), "another file choice");
  Check(mismatch([](auto& x) { ++x.context.display; }), "another display generation");
  Check(mismatch([](auto& x) { ++x.sample; }), "output interrupted a detail sample");
  Check(mismatch([](auto& x) { ++x.revision; ++x.sample; }), "another revision");
  Check(mismatch([](auto& x) { x.settled = false; }), "an unsettled picture");
  I::CReaders otherHome;
  auto otherReader = otherHome.Acquire();
  Check(mismatch([&](auto& x) { x.reader = otherReader; }), "another Home reader");
  const auto pause = tv.home.Pause();
  Check(!tv.home.Presented(r.sample).read.decision, "no access while output is changing");
  tv.home.Finish(pause, false);
  Check(!tv.home.Presented(r.revision).read.decision, "output alone cannot revive the record");
  Check(!tv.Read(false) && !r.shown, "a starting video cannot offer the comparison");
  Check(tv.Read() && !tv.home.Presented(first.revision).read.decision,
        "an earlier revision cannot return a newer picture");
  const auto late = tv.home.Begin();
  tv.home.Clear();
  tv.home.Finish(late, true, &first);
  Check(!r.Bind(first) && !tv.home.Presented(first.revision).read.decision,
        "clearing Home revokes the reader and the in-flight publication");
  tv.reader = tv.home.Acquire();
  r.reader = tv.reader;
  Check(tv.Read(), "the replacement reader gets a new receipt");
  tv.reader.reset();
  tv.reader = tv.home.Acquire();
  r.reader = tv.reader;
  Check(!r.Bind(tv.home.Presented(r.revision)), "a later viewer cannot inherit the old sample");
}

void OutputChecks()
{
  Viewer tv;
  auto& s = tv.display;
  s.Prepare(tv.video);
  s.Commit(false);
  Check(!tv.Read(), "a refused commit");
  tv.Submit();
  s.Stalled();
  Check(!tv.Read(), "a driver timeout after acceptance");
  s.Prepare(0);
  s.Commit();
  Check(!tv.Read(), "a decoded picture of unknown origin");
  s.Prepare(tv.video - 1);
  s.Commit();
  Check(!tv.Read(), "a late frame of the previous film");
  s.Prepare(tv.video, true);
  s.Commit();
  Check(!tv.Read(), "a measured HDR frame");
  s.Prepare(tv.video, false, 1);
  s.Commit();
  Check(!tv.Read(), "an HDR10+ conversion");
  s.m_outputHandover.low = true;
  tv.Submit();
  Check(!tv.Read(), "a low latency frame");
  s.m_outputHandover.low = false;
  s.m_outputHandover.tunnel = true;
  tv.Submit();
  Check(!tv.Read(), "a tunneled HDR10 frame");
  s.m_outputHandover.tunnel = false;
  s.m_dvMenus = true;
  tv.Submit();
  s.m_dvMenus = false;
  Check(!tv.Read(), "a frame of the menus");
  tv.Submit(true);
  s.Reload();
  s.Flipped();
  tv.Submit(true);
  Check(!tv.Read(), "a late flip cannot confirm the next read");
  s.Flipped();
  Check(tv.Read(), "the correct flip is observed");
  ++s.m_displayDeclaresGen;
  Check(!tv.Read(), "a frame prepared for the old display");
  tv.pictureNow.context.display = s.m_displayDeclaresGen.load();
  Check(!tv.Read(), "the display change also invalidates the renderer record");
  tv.Submit();
  Check(tv.Read(), "a frame for the replacement display");
  s.m_dvProfileChanged = true;
  Check(!tv.Read(), "another profile is pending");
  s.m_dvProfileChanged = false;
  s.m_displayAsleep = true;
  Check(!tv.Read(), "display asleep");
  s.m_displayAsleep = false;
  s.processing.transport = 2;
  Check(!tv.Read(), "only the TV-led transport");
  s.processing.transport = 1;
  s.hdrType = "hdr10";
  Check(!tv.Read(), "only a Dolby Vision source");
  s.hdrType = "dolbyvision";
  s.input.signal = "pq";
  Check(!tv.Read(), "only a Dolby Vision signal");
  s.input.signal = "dv";
  s.checking = false;
  Check(!tv.Read(), "the page alone does not produce a comparison");
  s.checking = true;
  s.publishing.values = false;
  Check(!tv.Read(), "a summary alone does not produce a comparison");
  s.publishing.values = true;
  Check(tv.Read(), "a matching detail publication");
  CSpecialProtocol::SetProfilePath("/test/");
  Check(!tv.Read(), "the same profile directory reopened");
  s.Start();
  Check(!s.m_dvProfileFrames.Tracking(), "no profile work for a retired file");
  Viewer off;
  P::enabled = false;
  P::DecideFor(off.video, {});
  off.display.Start();
  off.Submit();
  Check(!off.display.m_dvProfileFrames.Tracking() && !off.Read(), "profiles are off");
}

void NextFilm()
{
  Viewer tv;
  auto& s = tv.display;
  P::Facts facts;
  facts.kind = P::Kind::DV7;
  const auto profile = [&] { return P::DecisionOf(D::current); };
  const auto comparable = [&](uint64_t at)
  {
    s.Prepare(D::current);
    s.Commit();
    return s.Collect(D::current, at).read.decision == profile();
  };
  Check(s.brighter == 2, "the first film has its own profile");

  // Its signal goes out with the change of mode, before its first picture is decoded.
  D::current = tv.video + 1;
  Open(other, "/movies/");
  s.Start();
  Check(!s.brighter && !s.m_dvProfileFrames.Tracking(), "a film without a picture has no profile yet");
  P::DecideFor(D::current, facts);
  s.HandOver();
  Check(s.brighter == 2, "the profile reaches a signal set up before the first picture");
  Check(profile() && comparable(1), "that film can offer the comparison");

  // The film after it takes the output while it is still held.
  D::current = tv.video + 2;
  Open(std::string(64, 'c'), "/movies/");
  Choose(P::Chosen{false, "Night"});
  P::DecideFor(D::current, facts);
  s.m_dvShown.valid = true;
  s.m_dvProfileChanged = true;
  s.HandOver();
  Check(s.brighter == 1, "a film does not keep the profile of the one before it");
  Check(!s.m_dvShown.valid && !s.m_dvProfileChanged, "nothing of the film before it is pending");
  Check(profile() && comparable(2), "the comparison belongs to the new film");
}
} // namespace

int main()
{
  Switches();
  Receipts();
  OutputChecks();
  NextFilm();
  std::printf("PROFILE FRAME %s (%d failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
