/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 */

// Exercise the actual property methods, dialog actions and publication gates.
// Simulate the graphics lock, player, GPU sampler and the observations of the output.
#include "cores/VideoPlayer/VideoRenderers/FilmShape.h"
#include "utils/PlaybackSummary.h"
#include "utils/PlayerInfoPublishing.h"

#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <strings.h>
#include <utility>
#include <vector>

#define HAVE_DVBRIDGE 1
namespace
{
namespace info = KODI::UTILS::PLAYERINFO;
namespace playback = KODI::UTILS::PLAYBACK_SUMMARY;
using Clock = info::CPolledFlag::Clock;
using namespace std::chrono_literals;
using String = std::string;
struct CVariant
{
  enum Type
  {
    VariantTypeNull
  };
  CVariant(Type) {}
  CVariant() = default;
  CVariant(const char* s) : value(s) {}
  CVariant(const String& s) : value(s) {}
  std::string asString() const { return value; }
  String value;
};
struct StringUtils
{
  static void ToLower(std::string& s)
  {
    for (auto& c : s)
      c = std::tolower((unsigned char)c);
  }
};
using CCriticalSection = std::mutex;
struct icompare
{
  bool operator()(const String& a, const String& b) const
  {
    return strcasecmp(a.c_str(), b.c_str()) < 0;
  }
};
Clock::time_point inputTime;
enum
{
  WINDOW_HOME,
  WINDOW_DIALOG_PLAYER_PROCESS_INFO,
  WINDOW_DIALOG_HADES_PLAYER_INFO,
  ACTION_PLAYER_PROCESS_INFO
};
struct CGUIWindow : CCriticalSection
{

  explicit CGUIWindow(int id = WINDOW_HOME);
  int windowId{};
  void SetID(int id) { windowId = id; }
  int GetID() const { return windowId; }
  std::unique_ptr<info::CReaders> m_playerInfoReaders;

  std::shared_ptr<const KODI::UTILS::PLAYERINFO::ScopedRequest> PlayerInfoLifetime() const;
  std::shared_ptr<const KODI::UTILS::PLAYERINFO::ScopedRequest> AcquirePlayerInfo();
  void SetPlayerInfoRequest(const std::string& key, bool enable);
  std::string GetPlayerInfoRequest(const std::string& key, const info::DetailAudio* audio = nullptr);
  bool PlayerInfoRequested(std::chrono::steady_clock::time_point now);
  uint64_t PlayerInfoEpoch() const;
  uint64_t BeginPlayerInfo();
  uint64_t PausePlayerInfo();
  void FinishPlayerInfo(uint64_t epoch, bool settled, const info::DetailAudio* audio = nullptr);
  std::map<String, CVariant, icompare> m_mapProperties;
  void SetProperty(const String&, const CVariant&);
  CVariant GetProperty(const String&) const;
  void ClearProperties();
};
struct Windows
{
  bool page{}, other{};
  std::unique_ptr<CGUIWindow> root = std::make_unique<CGUIWindow>();
  CGUIWindow* GetWindow(int id) { return id == WINDOW_HOME ? root.get() : nullptr; }
  template<class T>
  T* GetWindow(int) const
  {
    return nullptr;
  }
  bool IsWindowVisible(int id) const
  {
    return id == WINDOW_DIALOG_PLAYER_PROCESS_INFO ? page : other;
  }
  void ActivateWindow(int id)
  {
    if (id == WINDOW_DIALOG_HADES_PLAYER_INFO)
      other = true;
    else if (id == WINDOW_DIALOG_PLAYER_PROCESS_INFO)
      page = true;
  }
} manager;
using CGUIWindowManager = Windows;
struct CApplicationPlayer
{
  bool playingVideo{true};
  bool IsPlayingVideo() const { return playingVideo; }
} playerOne;
struct CServiceBroker
{
  static CServiceBroker* GetWinSystem()
  {
    static CServiceBroker b;
    return &b;
  }
  static CServiceBroker* GetGUI() { return GetWinSystem(); }
  static const CServiceBroker& GetAppComponents() { return *GetWinSystem(); }
  template <class T>
  T* GetComponent() const
  {
    return &playerOne;
  }
  std::mutex& GetGfxContext()
  {
    static std::mutex g;
    return g;
  }
  Windows& GetWindowManager() { return manager; }
  static CServiceBroker* GetSettingsComponent() { return GetWinSystem(); }
  CServiceBroker* GetSettings() { return this; }
  bool GetBool(int) const { return false; } // the pages of Hades first: ux/panel_test.cpp
};
struct CSettings
{
  static constexpr int SETTING_VIDEOSCREEN_HADESPLAYERINFOFIRST = 1;
};
#define XBMC_TRACE                                                                                 \
  do                                                                                               \
  {                                                                                                \
  } while (false)
struct SingleLockWithDelayGuard : std::lock_guard<std::mutex>
{
  SingleLockWithDelayGuard(std::mutex& m, int) : std::lock_guard<std::mutex>(m) {}
};
struct Window
{
  explicit Window(CGUIWindow* target = manager.root.get());
  CGUIWindow* window;
  CGUIWindow* get() const { return window; }
  CGUIWindow* ref(CGUIWindow* p) { return p; }
  int languageHook = 0, iWindowId = WINDOW_HOME;
  std::shared_ptr<const info::ScopedRequest> m_homeLifetime;
  std::shared_ptr<const info::ScopedRequest> m_playerInfoRequest;
  void setProperty(const char*, const String&);
  void clearProperty(const char*);
  void clearProperties();
  String getProperty(const char*);
};
struct CAction
{
  int GetID() const { return ACTION_PLAYER_PROCESS_INFO; }
};
struct CGUIDialog
{
  bool OnAction(const CAction&) { return false; }
  struct Refresh
  {
    int calls{};
    void Now() { ++calls; }
  } m_refresh;
};
struct CGUIDialogPlayerProcessInfo : CGUIDialog
{
  bool m_showsHades{};
  bool m_afterHades{};
  void OpenAfterHades() { std::abort(); }
  void Close() { manager.page = false; }
  bool OnAction(const CAction&);
};
struct CGUIDialogHadesPlayerInfo : CGUIDialog
{
  void Close() { manager.other = false; }
  bool OnAction(const CAction&);
};
playback::Facts film{true, 12, "native", "pcm"};
struct DVBRIDGE
{
  static unsigned int VideoNumber() { return film.video; }
};
struct Sensors
{
  int sampling{}, released{};
  bool on{};
  void Release()
  {
    ++released;
    on = false;
  }
  void Request()
  {
    ++sampling;
    on = true;
  }
};
struct CGUIDialogHadesBadges
{
  static void Update(std::optional<unsigned int>, bool, int) {}
};
struct CHadesPanelActions
{
  static void Published() {}
};
struct Track
{
  uint64_t playback{10};
  uint64_t stream{5};
  bool playing{true};
  uint64_t PlaybackGeneration() const { return playback; }
  bool IsPlayingVideo() const { return film.playing; }
  bool IsPlayingAudio() const { return playing && !IsPlayingVideo(); }
  uint64_t StartedPlayerAudio() const { return stream; }
};

struct Output
{
  Track track;
  int reads{}, flashes{};
  bool interrupt{};
  String level;
  std::chrono::microseconds detailLag{};
  std::unique_ptr<Sensors> m_gpuSensors = std::make_unique<Sensors>();
  info::CPolledFlag m_checkRunning;
  bool m_playerInfoPage{}, m_playerInfoShown{};
  Clock::time_point m_playerInfoTime{}, m_dvPublishTime{};
  playback::CSummary m_playSummary;
  String m_playStatePublished, m_playIdPublished, m_readerPicture;
  uint64_t m_outputHomeEpoch{}, m_detailsHomeEpoch{};
  std::map<String, String> m_dvPublished, m_playerInfoPublished;
  std::atomic<unsigned int> m_displayDeclaresGen{1};
  unsigned int m_declaresPublishedGen{};
  struct Declared
  {
    bool SupportsLowLatencyDolbyVisionOnly() const { return true; }
  };
  std::shared_ptr<const Declared> m_declaresPublishedDisplay;
  std::shared_ptr<const Declared> DeclaredDisplay() { return nullptr; }
  std::map<String, String> DeclaresOf(const Declared*) { return {{"hades.tv.hdr", "hdr10"}}; }
  // (what goes through the converter depends on the form that the display takes)
  std::pair<String, String> DVConverterSeen(bool lowLatencyOnly)
  {
    return {"active", lowLatencyOnly ? "ask" : "ok"};
  }
  struct Flash
  {
    int* count;
    void Observe(const String&, const String&, const String&, Clock::time_point) { ++*count; }
  } m_infoFlash{&flashes};
  bool InfoFlashKey(const String&) { return true; }
  void UpdateMiniInfo(unsigned int, bool, int, Clock::time_point) {} // playpage/playpage_test.cpp
  // The beat asks what the output sends only when it is another one; the open page asks again
  unsigned int OutputSaid(bool again) { return again ? std::abort(), 0 : 0; }
  void PublishDisplayDeclares();
  void PublishPlayerInfo(bool summary = false, std::optional<bool> visible = std::nullopt,
                         bool opens = false, std::optional<Clock::time_point> previousOutput = std::nullopt);
  void Beat(bool force);
  void Tick(int64_t ms, bool force = false)
  {
    inputTime = Clock::time_point{} + std::chrono::milliseconds(ms);
    Beat(force);
  }
};
#include <readers.inc>
} // namespace

int main()
{
  int failed = 0;
  auto verify = [&](const char* label, bool ok)
  {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", label);
    if (!ok)
      ++failed;
  };
  const char* check = "hades.check.running";
  const char* scope = "hades.info.request";
  const char* name = "hades.info.request.recorder.1";
  const char* rev = "hades.info.revision";
  const char* scale = "hades.video.scaling";
  const char* tone = "hades.video.tonemap";
  const char* state = "hades.play.state";
  const char* id = "hades.play.id";
  const char* mode = "hades.out.mode";
  auto read = [&](const char* key) { return manager.root->GetProperty(key).asString(); };
  Output out;
  Window a, b, old;
  CGUIDialogPlayerProcessInfo basic;
  CGUIDialogHadesPlayerInfo full;
  const char* api = "hades.info.api";
  verify("Home advertises the API before a request",
         a.getProperty(api) == "1" && a.getProperty(scope) == "");
  a.setProperty(api, "2");
  verify("the API version is read-only", b.getProperty(api) == "1" && read(api).empty());
  b.clearProperty(api);
  verify("clearing the API name has no effect", a.getProperty(api) == "1");
  out.Tick(2000);
  out.Tick(3500);
  verify("a settled video publishes only the summary when idle",
         read(mode) == "12/native" && read(scale) == "" && out.reads == 1 &&
             read(state) == "ready");
  const auto measures = [] { return KODI::FILM_SHAPE::CFilmShape::Get().Looked(); };
  verify("and nobody has the bars of its pictures measured", !measures());
  // Restore an unchanged summary and output even when nobody requested details.
  manager.root->ClearProperties();
  out.Tick(4000);
  verify("the summary returns after clearing Home",
         read(mode) == "12/native" && read(id) == "12" && read(state) == "ready");
  verify("display and source properties return after clearing Home",
         read("hades.tv.hdr") == "hdr10" && read("hades.src.hdrtype") == "pq");
  verify("clearing Home does not request details", read(scale).empty() && read(tone).empty());
  old.setProperty(check, "1");
  out.Tick(4500);
  const int initial = out.flashes;
  verify("the legacy flag publishes details without sampling the GPU",
         read(scale) == "12/native" && out.m_gpuSensors->sampling == 0);
  verify("who reads the details has the shape of the film too", measures());
  manager.ActivateWindow(WINDOW_DIALOG_PLAYER_PROCESS_INFO);
  out.Tick(5000);
  verify("O opens the original dialog", manager.page && !manager.other && out.m_gpuSensors->on);
  verify("the next O opens the Hades dialog", basic.OnAction({}) && !manager.page && manager.other);
  out.Tick(5030);
  verify("the handoff does not duplicate a GPU reading", out.m_gpuSensors->sampling == 1);
  out.Tick(5500);
  verify("the dialog and the reader agree",
         out.m_gpuSensors->sampling == 2 && read(tone) == "12/native" && read(mode) == read(scale));
  auto& gpu = *out.m_gpuSensors;
  const auto released = gpu.released;
  verify("O closes the Hades dialog", full.OnAction({}) && !manager.page && !manager.other);
  out.Tick(5510);
  verify("the sampler stops on close even with a reader",
         !gpu.on && gpu.released == released + 1 && read(scale) == "12/native");
  out.Tick(6000);
  out.Tick(6500);
  verify("the sampler stays off and no values flash",
         !gpu.on && gpu.released == released + 1 && out.flashes == initial);
  old.clearProperty(check);
  out.Tick(7000);
  verify("closing the last reader preserves the summary",
         read(scale) == "" && read(mode) == "12/native");
  verify("and ends the measurement of the bars", !measures());
  // Independent proxies, the shared request and a periodic reader overlap.
  basic.m_showsHades = true;
  manager.ActivateWindow(WINDOW_DIALOG_PLAYER_PROCESS_INFO);
  a.setProperty("HADES.INFO.REQUEST", "1");
  b.setProperty(scope, "1");
  verify("each proxy sees only its own scoped request", a.getProperty(scope) == "1" &&
                                                            b.getProperty(scope) == "1" &&
                                                            old.getProperty(scope) == "");
  out.Tick(7500);
  verify("a complete dialog closes with both readers active",
         basic.OnAction({}) && !manager.page && !manager.other);
  auto initialRevision = a.getProperty(rev);
  verify("a client cannot forge a revision",
         !initialRevision.empty() &&
             (a.setProperty(rev, "forged"), a.getProperty(rev) == initialRevision));
  verify("private requests and revisions stay out of the ordinary property map",
         read(scope) == "" && read(rev) == "");
  a.clearProperty(scope);
  old.setProperty(check, "1");
  a.setProperty(name, "1");
  old.clearProperty(check);
  out.Tick(8000);
  verify("the legacy flag does not own other requests",
         b.getProperty(scope) == "1" && a.getProperty(scope) == "" && a.getProperty(name) == "1" &&
             read(check) == "");
  inputTime = Clock::time_point{} + 9799ms;
  verify("a named request survives until its deadline", b.getProperty(name) == "1");
  inputTime = Clock::time_point{} + 10500ms;
  verify("the deadline applies even between frames", b.getProperty(name) == "");
  auto oldReads = out.reads;
  out.Tick(250000);
  verify("a scoped request survives a long pause",
         b.getProperty(scope) == "1" && out.reads == oldReads + 1 &&
             b.getProperty(rev) != initialRevision && !gpu.on);
  // A reader spanning two sets of values must be able to reject the sample.
  film.picture = "sdr";
  out.Tick(250500);
  verify("a change of output invalidates the revision",
         read(state) == "changing" && a.getProperty(rev).empty());
  out.Tick(252000);
  verify("a stable output gets fresh details",
         read(state) == "ready" && !b.getProperty(rev).empty() && read(scale) == "12/sdr");
  const auto oldRev = b.getProperty(rev);
  const auto firstScale = read(scale);
  film.video = 13;
  inputTime += 500ms;
  out.PublishPlayerInfo();
  verify("a new title cannot finish the old title's details",
         b.getProperty(rev).empty() && read(id) == "12" && firstScale != read(tone));
  out.Beat(false);
  verify("starting a title leaves no settled revision",
         read(id) == "13" && read(state) == "starting" && read(mode) == "" &&
             b.getProperty(rev).empty());
  out.Tick(254000);
  verify("a new title gets its own details",
         read(id) == "13" && read(state) == "ready" && read(mode) == "13/sdr" &&
             !b.getProperty(rev).empty() && b.getProperty(rev) != oldRev);
  out.interrupt = true;
  inputTime += 500ms;
  out.PublishPlayerInfo();
  verify("a switch during sampling prevents publication of the revision",
         b.getProperty(rev).empty());
  out.Beat(false);
  out.interrupt = false;
  verify("a title switch during sampling returns to starting",
         read(id) == "14" && read(state) == "starting" && b.getProperty(rev).empty());
  out.Tick(256000);
  verify("the next stable title recovers",
         read(id) == "14" && read(mode) == "14/sdr" && !a.getProperty(rev).empty());
  // Clear during publication. Then retire Home and try its old proxies.
  auto epoch = manager.root->BeginPlayerInfo();
  verify("no reader can accept a partial publication", a.getProperty(rev).empty());
  manager.root->ClearProperties();
  manager.root->FinishPlayerInfo(epoch, true);
  verify("a cleared window cannot finish an old publication",
         a.getProperty(rev).empty() && a.getProperty(name).empty() && b.getProperty(scope).empty());
  out.Tick(256500);
  verify("the summary returns without the abandoned requests",
         read(state) == "ready" && read(id) == "14" && read(mode) == "14/sdr" &&
             read(scale).empty());
  a.setProperty(scope, "1");
  a.setProperty(name, "1");
  out.Tick(257000);
  auto beforeReplace = b.getProperty(rev);
  manager.root.reset();
  verify("old requests expire with Home",
         a.getProperty(scope) == "" && a.getProperty(name) == "" && b.getProperty(rev) == "");
  verify("a retired Home stops advertising the API", b.getProperty(api).empty());
  verify("a retired Home gives no details", a.getProperty(scale).empty());
  a.clearProperty(scope);
  a.clearProperties();
  a.setProperty(check, "1");
  out.Tick(257500);
  manager.root = std::make_unique<CGUIWindow>();
  out.Tick(258000);
  verify("a replacement Home gets the current summary",
         read(id) == "14" && read(state) == "ready" && read(mode) == "14/sdr" &&
             read(scale).empty());
  a.clearProperties();
  a.setProperty(check, "1");
  a.setProperty(name, "1");
  verify("an old proxy cannot write to the replacement",
         read(id) == "14" && read(check).empty() && !manager.root->PlayerInfoRequested(inputTime) &&
             a.getProperty(id).empty());
  a = Window{};
  b = Window{};
  old = Window{};
  a.setProperty(scope, "1");
  out.Tick(258500);
  verify("replacing Home also changes the revision",
         !beforeReplace.empty() && a.getProperty(rev) != "" && a.getProperty(rev) != beforeReplace);
  old.setProperty(check, "1");
  b.setProperty(name, "1");
  a = Window{};
  old.clearProperty(check);
  out.Tick(259000);
  verify("the periodic reader survives the loss of the scoped and legacy readers",
         read(scale) == "14/sdr" && read(name) == "" && old.getProperty(name) == "1");
  b.clearProperty(name);
  out.Tick(259500);
  verify("the last reader leaves no details",
         read(scale) == "" && read(mode) == "14/sdr" && b.getProperty(rev) == "");
  {
    Window temporary;
    temporary.setProperty(scope, "1");
    out.Tick(260000);
    verify("a temporary proxy requests details", read(tone) == "14/sdr");
  }
  out.Tick(260500);
  verify("releasing the last proxy leaves the summary", read(tone) == "" && read(mode) == "14/sdr");
  a.setProperty(scope, "1");
  out.Tick(261000);
  film.playing = false;
  out.Tick(261500);
  verify("stopping invalidates the revision and the title",
         read(id).empty() && read(state).empty() && read(mode).empty() &&
             a.getProperty(rev).empty());
  a.clearProperty(scope);
  out.Tick(262000);
  verify("stopping and closing clears all values", read(scale).empty() && read(mode).empty());
  auto start = out.reads;
  for (int ms = 262001; ms < 272001; ms += 8)
    out.Tick(ms);
  verify("idle frames neither read details nor sample the GPU",
         start == out.reads && gpu.sampling == 3 && !gpu.on);
  // Reserve only a bounded set of periodic requests, separately from ordinary properties.
  const String prefix = "hades.info.request.";
  const auto normal = manager.root->m_mapProperties.size();
  bool invalid = true;
  for (const String& suffix : std::vector<String>{"", "!", "a b", "a:", String(65, 'a'), "/",
                                                  "!bad", "a\nb", String(1, '\x80')})
  {
    const String key = prefix + suffix;
    a.setProperty(key.c_str(), "1");
    invalid &= a.getProperty(key.c_str()).empty();
  }
  verify("invalid names consume no property entries",
         invalid && !manager.root->PlayerInfoRequested(inputTime) &&
             manager.root->m_mapProperties.size() == normal);
  const auto longest = prefix + String(64, 'z');
  a.setProperty(longest.c_str(), "1");
  verify("a 64-character reader name is accepted", b.getProperty(longest.c_str()) == "1");
  a.clearProperty(longest.c_str());
  int accepted = 0;
  for (int i = 0; i < 1024; ++i)
  {
    const String key = prefix + std::to_string(i);
    a.setProperty(key.c_str(), "1");
    accepted += b.getProperty(key.c_str()) == "1";
  }
  verify("at most 16 periodic readers can be active",
         accepted == 16 && manager.root->m_mapProperties.size() == normal);
  inputTime += 2s;
  a.setProperty("HADES.Info.Request.12", "1");
  inputTime += 1s;
  a.setProperty(name, "1");
  verify("existing readers can renew at capacity",
         a.getProperty("hades.info.request.12") == "1" &&
             a.getProperty("hades.info.request.11") == "" && a.getProperty(name) == "1");
  int renewed = 0;
  for (int i = 0; i < 40; ++i)
  {
    const auto key = prefix + "extra." + std::to_string(i);
    b.setProperty(key.c_str(), "1");
    renewed += b.getProperty(key.c_str()) == "1";
  }
  verify("expired readers free their slots", renewed == 14);
  inputTime += 3s;
  verify("the last expired request stops publication",
         !manager.root->PlayerInfoRequested(inputTime));
  CGUIWindow elsewhere(2121);
  Window foreign(&elsewhere);
  foreign.setProperty(api, "abc");
  verify("other windows retain ordinary API properties", foreign.getProperty(api) == "abc");
  foreign.setProperty(scope, "literal");
  foreign.setProperty(rev, "old");
  verify("other windows retain ordinary request and revision properties",
         foreign.getProperty(scope) == "literal" && foreign.getProperty(rev) == "old" &&
             !manager.root->PlayerInfoRequested(inputTime));
  foreign.clearProperty(scope);
  verify("ordinary properties can still be cleared",
         foreign.getProperty(scope) == "" && foreign.getProperty(rev) == "old");
  // Early video and audio have samples but no settled revision.
  manager.root = std::make_unique<CGUIWindow>();
  Window client;
  Output delivery;
  film = {false, 90, "audio", "pcm"};
  const char* sample = "hades.info.sample";
  client.setProperty("hades.info.request", "1");
  client.setProperty("hades.check.running", "1");
  client.setProperty(sample, "forged");
  verify("a client cannot insert a sample", client.getProperty(sample).empty() &&
                                              manager.root->GetProperty(sample).asString().empty());
  delivery.Tick(300000);
  const auto sound = client.getProperty(sample);
  verify("audio has a sample without a settled revision",
         !sound.empty() && client.getProperty("hades.info.revision").empty());
  const auto owned = [&](const Track& track)
  {
    const auto current = info::DetailAudio::Current(track, track);
    return manager.root->GetPlayerInfoRequest(sample, &current);
  };
  auto music = delivery.track;
  verify("an unchanged radio stream keeps its signal", owned(music) == sound);
  ++music.playback;
  verify("a new playback cannot inherit audio from the same output", owned(music).empty());
  music = delivery.track;
  ++music.stream;
  verify("a new stream cannot inherit a sample from the same player", owned(music).empty());
  music = delivery.track;
  music.playing = false;
  verify("the menu cannot inherit a song's audio", owned(music).empty());
  // No stream has reached the output yet. The absence of music is
  // distinct from a new track, even before either counter has advanced.
  CGUIWindow source;
  const info::DetailAudio quiet{0, 0, true}, idle{};
  source.FinishPlayerInfo(source.BeginPlayerInfo(), false, &quiet);
  verify("the first audio sample cannot stand in for idle",
         !source.GetPlayerInfoRequest(sample, &quiet).empty() &&
             source.GetPlayerInfoRequest(sample, &idle).empty());
  source.FinishPlayerInfo(source.PausePlayerInfo(), false);
  verify("an output refresh keeps the current audio owner",
         !source.GetPlayerInfoRequest(sample, &quiet).empty());
  source.FinishPlayerInfo(source.BeginPlayerInfo(), false, &idle);
  verify("a menu sample belongs only to the menu",
         !source.GetPlayerInfoRequest(sample, &idle).empty() &&
             source.GetPlayerInfoRequest(sample, &quiet).empty());
  source.FinishPlayerInfo(source.BeginPlayerInfo(), false);
  verify("a later delivery cannot reuse a retired audio owner",
         source.GetPlayerInfoRequest(sample, &idle).empty());
  client.clearProperty("HADES.INFO.SAMPLE");
  verify("a client cannot clear a sample", client.getProperty(sample) == sound);
  const auto partial = manager.root->BeginPlayerInfo();
  manager.root->SetProperty("hades.audio.rate", "44100");
  verify("there is no sample during a partial delivery", client.getProperty(sample).empty());
  manager.root->FinishPlayerInfo(partial, false);
  verify("a complete audio delivery gets a new sample", !client.getProperty(sample).empty() &&
                                                            client.getProperty(sample) != sound);
  film.playing = true;
  delivery.Tick(300500);
  delivery.Tick(301000);
  verify("a starting video has a sample without a settled revision",
         client.getProperty("hades.play.state") == "starting" &&
             !client.getProperty(sample).empty() && client.getProperty("hades.info.revision").empty());
  delivery.Tick(302000);
  const auto normalDetail = client.getProperty("hades.info.revision");
  const auto normalSample = client.getProperty(sample);
  verify("a settled video has a sample and a revision",
         !normalDetail.empty() && !normalSample.empty());
  delivery.Beat(true);
  verify("unchanged output keeps the same sample", client.getProperty(sample) == normalSample);
  delivery.m_dvPublished["hades.src.hdrtype"] = "sdr";
  delivery.Beat(true);
  verify("an output update changes the sample without advancing the detail revision",
         !client.getProperty(sample).empty() && client.getProperty(sample) != normalSample &&
             client.getProperty("hades.info.revision") == normalDetail);
  const auto pause = manager.root->PausePlayerInfo();
  verify("there is no sample during an output write", pause && client.getProperty(sample).empty());
  manager.root->FinishPlayerInfo(pause, false);
  film.picture = "hdr";
  delivery.Tick(302500);
  delivery.Tick(303000);
  verify("a changing video has a sample without a settled revision",
         client.getProperty("hades.play.state") == "changing" &&
             !client.getProperty(sample).empty() && client.getProperty("hades.info.revision").empty());
  delivery.Tick(304500);
  film.video = 91;
  inputTime += 500ms;
  delivery.PublishPlayerInfo();
  verify("new title before the next summary has no sample",
         client.getProperty(sample).empty() && client.getProperty("hades.info.revision").empty());
  film.video = 90;
  delivery.interrupt = true;
  inputTime += 500ms;
  delivery.PublishPlayerInfo();
  verify("new title within a pass has no sample",
         client.getProperty(sample).empty() && client.getProperty("hades.info.revision").empty());
  film.video = 90;
  delivery.interrupt = false;
  inputTime += 500ms;
  delivery.PublishPlayerInfo();
  const auto paused = manager.root->PausePlayerInfo();
  manager.root->ClearProperties();
  manager.root->FinishPlayerInfo(paused, false);
  verify("a clear discards the interrupted output sample", client.getProperty(sample).empty());
  client.setProperty("hades.check.running", "1");
  delivery.Tick(306500);
  const auto live = client.getProperty(sample);
  manager.root.reset();
  verify("a retired Home cannot return a sample", !live.empty() && client.getProperty(sample).empty());
  // The metadata may change at every output update. Let the cost of collecting it
  // vary between frames so that two independent timers would drift apart.
  manager.root = std::make_unique<CGUIWindow>();
  manager.page = manager.other = false;
  film = {true, 92, "native", "pcm"};
  Window mobile;
  mobile.setProperty(scope, "1");
  Output playbackInfo;
  playbackInfo.Tick(400000);
  playbackInfo.Tick(401500);
  const int beforeScenes = playbackInfo.reads;
  bool complete = true;
  bool steady = true;
  for (int i = 0; i < 6; ++i)
  {
    const int sceneTime = 402000 + i * 500;
    playbackInfo.level = std::to_string(i);
    playbackInfo.detailLag = i % 2 == 0 ? 300us : 0us;
    const auto previous = mobile.getProperty(rev);
    // The output sees one millisecond left. A later clock read in the
    // detail publisher reaches the deadline on the same frame.
    const auto lag = playbackInfo.detailLag;
    playbackInfo.detailLag = 1ms;
    playbackInfo.Tick(sceneTime - 1);
    steady &= mobile.getProperty(rev) == previous && mobile.getProperty(sample) == previous;
    playbackInfo.detailLag = lag;
    playbackInfo.Tick(sceneTime);
    const auto current = mobile.getProperty(rev);
    complete &= !current.empty() && current != previous && mobile.getProperty(sample) == current &&
                read("hades.dv.l1") == playbackInfo.level && read(state) == "ready";
    playbackInfo.Tick(sceneTime + 30);
    steady &= mobile.getProperty(rev) == current && mobile.getProperty(sample) == current;
  }
  verify("each scene has matching output and details on its first frame", complete);
  verify("the next frame needs no repair", steady && playbackInfo.reads == beforeScenes + 6);
  verify("a reader alone never samples the GPU", playbackInfo.m_gpuSensors->sampling == 0);
  const int beforeUpdate = playbackInfo.reads;
  const auto lastScene = mobile.getProperty(rev);
  playbackInfo.level = "6";
  playbackInfo.Tick(404600, true);
  verify("a forced update interrupts the current sample",
         !lastScene.empty() && mobile.getProperty(rev) == lastScene &&
             mobile.getProperty(sample) != lastScene && playbackInfo.reads == beforeUpdate);
  playbackInfo.Tick(405000);
  verify("details wait for the shifted output clock",
         mobile.getProperty(rev) == lastScene && playbackInfo.reads == beforeUpdate);
  playbackInfo.level = "7";
  playbackInfo.Tick(405100);
  const auto resumed = mobile.getProperty(rev);
  verify("the first regular update after an interruption is complete",
         !resumed.empty() && resumed != lastScene && mobile.getProperty(sample) == resumed &&
             playbackInfo.reads == beforeUpdate + 1);
  // A scene can start on exactly the frame that opens or closes the dialog.
  const int dark = playbackInfo.flashes;
  manager.page = true;
  playbackInfo.level = "8";
  playbackInfo.Tick(405600);
  verify("opening the dialog observes that frame's scene change",
         playbackInfo.flashes == dark + 1 && playbackInfo.m_gpuSensors->on);
  const int bright = playbackInfo.flashes;
  manager.page = false;
  playbackInfo.level = "9";
  playbackInfo.Tick(406100);
  verify("closing the dialog skips that frame's scene change",
         playbackInfo.flashes == bright && !playbackInfo.m_gpuSensors->on);
  mobile.clearProperty(scope);
  playbackInfo.Tick(406600);
  verify("the final reader releases all details after scene changes",
         mobile.getProperty(rev).empty() && mobile.getProperty(sample).empty() &&
             read(scale).empty() && read(mode) == "92/native");
  // The reader poll is due, but a forced output update just reset the output timer.
  playbackInfo.level = "10";
  playbackInfo.Tick(407000, true);
  const int beforeJoin = playbackInfo.reads;
  const int samplesBeforeJoin = playbackInfo.m_gpuSensors->sampling;
  mobile.setProperty(scope, "1");
  playbackInfo.level = "11";
  playbackInfo.Tick(407100);
  const auto joined = mobile.getProperty(rev);
  verify("the first reader gets fresh output on the request frame",
         !joined.empty() && joined == mobile.getProperty(sample) &&
             read("hades.dv.l1") == "11" && playbackInfo.reads == beforeJoin + 1);
  Window second;
  second.setProperty(scope, "1");
  playbackInfo.level = "12";
  playbackInfo.Tick(407500);
  verify("another reader does not advance the shared clock",
         mobile.getProperty(rev) == joined && read("hades.dv.l1") == "11" &&
             playbackInfo.reads == beforeJoin + 1);
  playbackInfo.Tick(407600);
  verify("both readers see the next scene together",
         second.getProperty(rev) != joined && second.getProperty(rev) == mobile.getProperty(sample) &&
             !second.getProperty(rev).empty() && read("hades.dv.l1") == "12" &&
             playbackInfo.reads == beforeJoin + 2 && samplesBeforeJoin == 1 &&
             playbackInfo.m_gpuSensors->sampling == samplesBeforeJoin && !playbackInfo.m_gpuSensors->on);
  std::printf("READERS %s (%d failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
