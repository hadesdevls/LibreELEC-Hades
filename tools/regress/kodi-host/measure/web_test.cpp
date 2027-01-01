// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The room measured from the page: WebMeasure.cpp of Kodi, over a CMeasuring that is made up here (that one is tested
// with the engine, in ../audio/engine_measure.cpp, and by itself in measure_test.cpp). What a phone asks for is what is
// done, and what is answered is what was done: the file of the microphone that comes and goes, a recording, the choices,
// and who is told of the microphones.
#include "Parts.h"
#include "cores/AudioEngine/Utils/AEChannelInfo.h"
#include "settings/HadesMeasure.h"
#include "settings/HadesPcmMenu.h"
#include "utils/Variant.h"

#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace HADESWEB;

namespace
{
int g_failed = 0;
int g_total = 0;
void Check(bool good, const std::string& what)
{
  ++g_total;
  if (good)
    return;
  ++g_failed;
  std::printf("FAIL: %s\n", what.c_str());
}
std::optional<Result> g_result;
std::optional<CVariant> g_data;

// ---- the one that measures
constexpr auto GOOD = "20 1.5\n1000 0\n20000 -2\n";
bool g_engine = true;
bool g_busy = false;
bool g_waits{false};
size_t g_chosen = 0; //!< how many times something was chosen
size_t g_curves = 0; //!< ... and how many a curve was asked for
size_t g_plugged = 0; //!< ... and how many the microphones were looked for
std::vector<std::string> g_did;
std::optional<AE::MEASURE::Recording> g_recorded;
} // namespace

namespace HADESWEB::PARTS
{
struct CAnswer::State
{
  Give give;
};
CAnswer::CAnswer(Give give) : m_state(std::make_shared<State>(std::move(give))) {}
void CAnswer::operator()(Result result) const { m_state->give(result, {}, {}); }
void CAnswer::operator()(const CVariant& data) const { g_data = data; }
} // namespace HADESWEB::PARTS

namespace AE::SOUND::MENU
{
ActiveAE::CActiveAE* Engine() { return g_engine ? reinterpret_cast<ActiveAE::CActiveAE*>(&g_engine) : nullptr; }
} // namespace AE::SOUND::MENU

namespace AE::MEASURE
{
class CMeasuring::Worker
{
};
CMeasuring::CMeasuring() { m_ways.emplace(); }
CMeasuring::~CMeasuring() = default;
CMeasuring& CMeasuring::Get()
{
  static CMeasuring one;
  return one;
}
const CMeasuring::Ways& CMeasuring::Chosen() { return *m_ways; }
void CMeasuring::Choose(Ways ways)
{
  ++g_chosen;
  m_ways = std::move(ways);
}
// (as the real one: with nothing in it, the one that there is goes out)
bool CMeasuring::ChooseCurve(const std::string& name, std::string_view text)
{
  ++g_curves;
  if (!text.empty() && text != GOOD)
    return false;
  m_ways->file = text.empty() ? "" : name;
  m_ways->text = text;
  return true;
}
CMeasuring::Now CMeasuring::How() const
{
  Now now;
  now.phase = g_busy ? Phase::PLAYING : g_recorded ? Phase::WORKING : Phase::READY;
  now.waits = g_waits;
  return now;
}
bool CMeasuring::Busy() const { return g_busy; }
std::optional<Microphone> CMeasuring::Which() { return Plugged().front(); }
void CMeasuring::Recorded(Recording recording) { g_recorded = std::move(recording); }
void CMeasuring::Measure() { g_did.emplace_back("measure"); }
void CMeasuring::Finish() { g_did.emplace_back("finish"); }
void CMeasuring::Again() { g_did.emplace_back("again"); }
void CMeasuring::Check() { g_did.emplace_back("check"); }
void CMeasuring::Compare(bool with) { g_did.emplace_back(with ? "with" : "without"); }
void CMeasuring::PlayForPhone() { g_did.emplace_back("phone"); }
void CMeasuring::Stop() { g_did.emplace_back("stop"); }
void CMeasuring::Forget() { g_did.emplace_back("forget"); }
void CMeasuring::Here(Who who) { g_did.emplace_back(who == Who::PHONE ? "here" : "tv"); }
void CMeasuring::Leave(Who who) { g_did.emplace_back(who == Who::PHONE ? "leave" : "tv"); }
bool CMeasuring::Use() { return false; }
bool CMeasuring::InUse() const { return false; }
bool CMeasuring::Undo() { return false; }
const std::vector<Microphone>& Plugged()
{
  ++g_plugged;
  static const std::vector<Microphone> all{{.device = "hw:1,0", .name = "UMIK-1", .usb = true}, {.device = "hw:2,0", .name = "Webcam"}};
  return all;
}
Why Of(Trouble) { return Why::NOISE; }
Lines Drawn(const Found&, AEChannel) { return {}; }
std::optional<std::pair<AEChannel, Verdict>> Found::Wrong() const { return {}; }
} // namespace AE::MEASURE

namespace
{
using AE::MEASURE::CMeasuring;

std::optional<Result> Does(Op op, const std::string& name, const std::string& text, std::optional<std::string> bytes = {})
{
  g_result.reset();
  g_data.reset();
  g_did.clear();
  Order order;
  order.op = op;
  order.name = name;
  order.text = text;
  if (bytes)
    order.file = std::make_shared<const Bytes>(bytes->begin(), bytes->end());
  PARTS::Measure(order, PARTS::CAnswer([](Result result, Bytes&&, CChannel::What) { g_result = result; }));
  return g_result;
}
std::optional<Result> Brings(const std::string& name, const std::string& text, const std::string& bytes)
{
  return Does(Op::MEASURE_IN, name, text, bytes);
}
std::optional<Result> Asks(const std::string& name, const std::string& text = {}) { return Does(Op::MEASURE_DO, name, text); }
const CMeasuring::Ways& Ways() { return CMeasuring::Get().Chosen(); }

void OfTheMicrophone()
{
  Check(Brings("curve", "7012345_90deg.txt", GOOD) == Result::DONE && Ways().file == "7012345_90deg.txt" && Ways().text == GOOD,
        "curve: that of the microphone is in use");
  Check(Brings("curve", "other.txt", "") == Result::NOT_THAT && Ways().file == "7012345_90deg.txt", "curve: a file with nothing in it is not one");
  Check(Brings("curve", "", GOOD) == Result::NOT_THAT && Ways().file == "7012345_90deg.txt", "curve: nor is one that has no name");
  Check(Brings("curve", "other.txt", "hello") == Result::NOT_THAT && Ways().text == GOOD, "curve: nor one that is something else");
  g_busy = true;
  Check(Brings("curve", "", "") == Result::BUSY && Ways().text == GOOD, "curve: not while it measures");
  g_busy = false;
  Check(Brings("curve", "", "") == Result::DONE && Ways().file.empty() && Ways().text.empty(), "curve: out, and it is out");
  Check(Does(Op::MEASURE_IN, "curve", "") == Result::DONE && g_curves == 4, "curve: also when nothing was sent");
  Check(Brings("curve", "D:\\mics\\mic.txt", GOOD) == Result::DONE && Ways().file == "mic.txt", "curve: its name, and not where it was");
  Check(Brings("curves", "a.txt", GOOD) == Result::NOT_THAT, "in: nothing else comes in");
}

void OfARecording()
{
  Check(Brings("recorded", "48000", std::string("\x00\x40\x00\xc0", 4)) == Result::DONE && g_recorded && g_recorded->rate == 48000 &&
            g_recorded->samples == std::vector{.5f, -.5f},
        "recorded: what the phone heard, as numbers");
  g_recorded.reset();
  const std::string four(4, '\1');
  for (const char* rate : {"", "7999", "192001", "48000 ", "48000.5", "-48000", "4800000000000"})
    Check(Brings("recorded", rate, four) == Result::NOT_THAT, std::string("recorded: at no rate of a recorder: ") + rate);
  Check(Brings("recorded", "48000", "") == Result::NOT_THAT && Brings("recorded", "48000", "abc") == Result::NOT_THAT, "recorded: half a number");
  Check(Brings("recorded", "8000", std::string(2 * 8000 * 180 + 2, '\0')) == Result::NOT_THAT && !g_recorded, "recorded: more than three minutes");
  g_busy = true;
  Check(Brings("recorded", "48000", four) == Result::BUSY && !g_recorded, "recorded: not while it measures");
  g_busy = false;
}

void OfTheChoices()
{
  const auto before = g_chosen;
  Check(Asks("places", "6") == Result::DONE && Ways().places == 6, "places: six");
  for (const char* no : {"", "0", "2", "06", "7"})
    Check(Asks("places", no) == Result::NOT_THAT && Ways().places == 6, std::string("places: never ") + no);
  Check(Asks("microphone", "Webcam") == Result::DONE && Ways().microphone == "Webcam", "microphone: the other one");
  Check(Asks("microphone", "hw:1,0") == Result::NOTHING && Ways().microphone == "Webcam", "microphone: only one that is there, by its name");
  Check(Asks("aim", "own") == Result::NOT_THAT, "aim: nobody has drawn a curve");
  Check(Asks("own", "20 6 40 6 90 4.5 20000 -3") == Result::DONE && Ways().own.size() == 4 && Ways().own[2] == std::pair(90., 4.5) &&
            Ways().aim == AE::MEASURE::Aim::OWN,
        "own: a curve that is drawn");
  for (const char* no : {"", "20", "20 6 40", "40 6 20 6", "20 nan", "20 inf", "20 25", "5 1", "30000 1", "20 6,40 6", "20  6"})
    Check(Asks("own", no) == Result::NOT_THAT && Ways().own.size() == 4, std::string("own: never ") + no);
  std::string many;
  for (int i = 0; i < 33; ++i)
    many += (i ? " " : "") + std::to_string(20 + i) + " 0";
  Check(Asks("own", many) == Result::NOT_THAT, "own: more points than any hand puts");
  Check(Asks("aim", "flat") == Result::DONE && Ways().aim == AE::MEASURE::Aim::FLAT && Asks("aim", "loud") == Result::NOT_THAT, "aim: another one, and no other");
  Check(g_chosen - before == 4, "and what is not taken changes nothing");
}

void OfWhatItDoes()
{
  for (const char* what : {"measure", "finish", "again", "check", "phone", "forget"})
    Check(Asks(what) == Result::DONE && g_did == std::vector<std::string>{"here", what}, std::string("does: ") + what);
  Check(Asks("with") == Result::NOTHING && Asks("use") == Result::NOTHING && Asks("undo") == Result::NOTHING, "does: nothing, without a result");
  Check(Asks("format") == Result::NOT_THAT, "does: nothing else");
  g_busy = true;
  Check(Asks("measure") == Result::BUSY && g_did.empty() && Asks("places", "1") == Result::BUSY, "does: one thing at a time");
  Check(Asks("stop") == Result::DONE && g_did == std::vector<std::string>{"stop"}, "does: it always stops");
  g_busy = false;
  g_engine = false;
  Check(Asks("measure") == Result::NOTHING && g_did.empty(), "does: nothing without sound");
  g_engine = true;
}

// A phone goes to its recorder while the TV plays, and its page says nothing meanwhile
void OfWhoeverGoes()
{
  using Job = CMeasuring::Job;
  for (const Job job : {Job::PLACE, Job::CHECK, Job::COMPARE, Job::PHONE})
    Check(CMeasuring::GoesOn(job, false, true) && !CMeasuring::GoesOn(job, true, true) && !CMeasuring::GoesOn(job, true, false),
          "goes on: while somebody looks, until somebody stops it");
  Check(!CMeasuring::GoesOn(Job::PLACE, false, false) && !CMeasuring::GoesOn(Job::CHECK, false, false) && !CMeasuring::GoesOn(Job::COMPARE, false, false),
        "goes on: with nobody there it stops");
  Check(CMeasuring::GoesOn(Job::PHONE, false, false), "goes on: what a phone records, to its end");
}

void OfWhoIsTold()
{
  std::map<std::string, CVariant> told;
  const PARTS::Tell tell = [&told](const char* name, Level least, const CVariant& what)
  {
    Check(least == Level::PICTURE, "told: who may hear of it");
    told[name] = what;
  };
  PARTS::StopMeasure();
  g_plugged = 0;
  PARTS::TellMeasure(tell);
  Check(told["measure"]["can"].asBoolean() && !told["measure"].isMember("phase") && g_plugged == 0, "told: nobody looks, and nothing is looked for");
  Asks("here");
  PARTS::TellMeasure(tell);
  Check(told["measure"]["microphones"].size() == 2 && told["measure"]["phase"].asString() == "ready" && told["measure"]["aim"].asString() == "flat",
        "told: whoever looks is told all of it");
  Check(!told["measure"]["waits"].asBoolean(true), "told: it waits for no recording");
  g_waits = true;
  PARTS::TellMeasure(tell);
  Check(told["measure"]["waits"].asBoolean(), "told: ... and that it does, once its sounds have ended");
  g_waits = false;
  Asks("leave");
  g_plugged = 0;
  PARTS::TellMeasure(tell);
  Check(!told["measure"].isMember("phase") && g_plugged == 0, "told: and no more when they leave");
}
} // namespace

int main()
{
  OfTheMicrophone();
  OfARecording();
  OfTheChoices();
  OfWhatItDoes();
  OfWhoeverGoes();
  OfWhoIsTold();
  std::printf("%s: %d checks, %d failed\n", g_failed ? "FAILED" : "WEB PASSED", g_total, g_failed);
  return g_failed ? 1 : 0;
}
