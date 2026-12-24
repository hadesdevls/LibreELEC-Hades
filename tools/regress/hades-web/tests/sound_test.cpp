// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The room and the speakers of the page: WebRoom.cpp and WebSpeakers.cpp of Kodi, over its real engine (AERoomFile,
// AERoomDesign, AESpeakers and the control of what plays), with the rest of Kodi in sound/ and here: whose the files are,
// how much of them is kept and for how long, what a page is told of what is wrong with them, files made to do harm, a
// change that is of another output, and what one finger does to a level.
#include "Parts.h"
#include "ServiceBroker.h"
#include "cores/AudioEngine/Utils/AESpeakers.h"
#include "settings/HadesRoom.h"
#include "settings/HadesSpeakers.h"
#include "threads/Timer.h"
#include "utils/Variant.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <thread>

using namespace HADESWEB;
using namespace std::chrono_literals;

namespace
{
int g_failed = 0, g_total = 0;
void Check(bool good, const std::string& what)
{
  ++g_total;
  if (!good)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

constexpr auto TV = "LG TV";
const std::vector<AEChannel> SEVEN{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_SL, AE_CH_SR, AE_CH_BL, AE_CH_BR};
AE::ROOM::Control g_room;
AE::SPEAKERS::Control g_speakers;
bool g_engine = true;
std::deque<std::function<void()>> g_application;
std::atomic<int64_t> g_clock{1000};

template<class Control>
void Opens(Control& control, const std::vector<AEChannel>& speakers, const char* key, const char* name)
{
  std::unique_ptr<typename Control::Processor> active;
  control.Open(AE::SOUND::Output{48000, speakers}, active, AE::SOUND::Place{key, name});
}

//! As settings/HadesSoundMenu does it: only what is on this output, by its name
template<class Control, class Choice>
bool Puts(Control& control, const std::string& name, Choice choice, bool further)
{
  const auto state = control.Get();
  return state.place.name == name && !state.place.key.empty() &&
         control.Set(state.session, state.place.key, std::move(choice), further).has_value();
}

// ---- what a phone does
struct Said
{
  std::optional<Result> result;
  CVariant data;
};
PhoneId Of(uint8_t phone)
{
  PhoneId id{};
  id[0] = phone;
  return id;
}
void Works()
{
  auto& waiting = CServiceBroker::GetJobManager()->waiting;
  while (!waiting.empty() || !g_application.empty())
  {
    auto& next = waiting.empty() ? g_application : waiting;
    const auto job = std::move(next.front());
    next.pop_front();
    job();
  }
}
Said g_last;
template<class Part>
Said Does(Part part, Op op, const std::string& name, const std::string& text, uint8_t phone = 1, int number = 0,
          std::shared_ptr<const Bytes> file = nullptr)
{
  g_last = {};
  Order order;
  order.op = op;
  order.name = name;
  order.text = text;
  order.number = number;
  order.from = Of(phone);
  order.file = std::move(file);
  part(order, PARTS::CAnswer([](Result result, Bytes&&, CChannel::What) { g_last.result = result; }));
  return g_last;
}
Said Brings(const std::string& name, std::string bytes, bool first = true, uint8_t phone = 1)
{
  return Does(PARTS::Room, Op::ROOM_FILE, first ? "first" : "next", name, phone, 0, std::make_shared<const Bytes>(bytes.begin(), bytes.end()));
}
Said Looks(const std::string& name, uint8_t phone = 1) { return Does(PARTS::Room, Op::ROOM_LOOK, "", name, phone); }
Said Room(const std::string& what, const std::string& place = TV, uint8_t phone = 1) { return Does(PARTS::Room, Op::ROOM_DO, what, place, phone); }
//! What comes of a file that was brought
CVariant Read(const std::string& name, uint8_t phone = 1)
{
  if (Looks(name, phone).result != Result::DONE)
    return {};
  Works();
  return Looks("", phone).data;
}
std::string Why(const CVariant& said) { return said["why"].asString() + ":" + std::to_string(said["line"].asInteger()) + ":" + said["name"].asString(); }

std::map<std::string, CVariant> Told()
{
  std::map<std::string, CVariant> all;
  const PARTS::Tell tell = [&all](const char* name, Level least, const CVariant& what)
  {
    Check(least == Level::PICTURE, std::string("told: who may hear of ") + name);
    all[name] = what;
  };
  PARTS::TellRoom(tell);
  PARTS::TellSpeakers(tell);
  return all;
}

// ---- files
void Put(std::string& out, uint32_t value, int bytes)
{
  for (int i = 0; i < bytes; ++i)
    out += static_cast<char>(value >> 8 * i);
}
//! A WAV file of 32 bit float: in each channel an echo of what it hears
std::string Wav(int channels, uint32_t rate, uint32_t points, float level = 1)
{
  std::string out = "RIFF";
  const uint32_t size = 4u * channels * points;
  Put(out, 36 + size, 4);
  out += "WAVEfmt ";
  Put(out, 16, 4), Put(out, 3, 2), Put(out, channels, 2), Put(out, rate, 4), Put(out, rate * 4 * channels, 4), Put(out, 4 * channels, 2), Put(out, 32, 2);
  out += "data";
  Put(out, size, 4);
  std::vector<float> samples(static_cast<size_t>(channels) * points);
  for (int c = 0; c < channels && points; ++c)
    samples[c] = level, samples[static_cast<size_t>(points / 2) * channels + c] += level * .25f;
  out.append(reinterpret_cast<const char*>(samples.data()), size);
  return out;
}
const std::string STEREO = "48000 2 2 3\n0 0\n0 0\nL.wav\n0\n0.0\n0.0\nR.wav\n0\n1.0\n1.0\n";
} // namespace

// ---- Kodi
namespace HADESWEB::PARTS
{
struct CAnswer::State
{
  Give give;
};
CAnswer::CAnswer(Give give) : m_state(std::make_shared<State>(std::move(give))) {}
void CAnswer::operator()(Result result) const { m_state->give(result, {}, {}); }
void CAnswer::operator()(const CVariant& data) const
{
  g_last.data = data;
}
int64_t Clock() { return g_clock; }
void OnApplication(std::function<void()> what) { g_application.push_back(std::move(what)); }
} // namespace HADESWEB::PARTS

namespace AE::ROOM
{
std::optional<Control::State> StateNow() { return g_engine ? std::optional(g_room.Get()) : std::nullopt; }
SOUND::Output OutputOf(const Control::State& state) { return state.output.value_or(SOUND::Output{48000, SEVEN}); }
Look LookAt(const Room& room, const SOUND::Output& output)
{
  if (!Listen(room, output.speakers, output.sampleRate))
    return {};
  return {true, false, 1.5};
}
bool Choose(const std::string& name, Choice choice) { return Puts(g_room, name, std::move(choice), false); }
bool Undo(const std::string& name)
{
  const auto state = g_room.Get();
  return state.place.name == name && g_room.Undo(state.session, state.place.key).has_value();
}
} // namespace AE::ROOM

namespace
{
std::mutex g_testMutex;
std::vector<AEChannel> g_heard; //!< each time that the test passes to another speaker
std::atomic<int> g_tests{0};
} // namespace

namespace AE::SPEAKERS
{
std::optional<Control::State> StateNow() { return g_engine ? std::optional(g_speakers.Get()) : std::nullopt; }
bool Choose(const std::string& name, Choice choice, bool further) { return Puts(g_speakers, name, std::move(choice), further); }
bool Undo(const std::string& name)
{
  const auto state = g_speakers.Get();
  return state.place.name == name && g_speakers.Undo(state.session, state.place.key).has_value();
}
std::vector<AEChannel> Present()
{
  const auto state = g_speakers.Get();
  return state.output ? state.output->speakers : std::vector<AEChannel>{};
}
void PlayTest(const std::vector<AEChannel>&, bool, const std::function<std::optional<AEChannel>()>& wanted)
{
  ++g_tests;
  while (const auto speaker = wanted())
  {
    {
      const std::lock_guard lock(g_testMutex);
      if (g_heard.empty() || g_heard.back() != *speaker)
        g_heard.push_back(*speaker);
    }
    std::this_thread::sleep_for(1ms);
  }
}
} // namespace AE::SPEAKERS

namespace
{
void OfTheRoom()
{
  Check(Does(PARTS::Room, Op::ROOM, "", "").data.isObject() && !g_last.data.isMember("now"), "room: none in use");
  Check(!Told()["room"].isMember("name") && Told()["room"]["can"].asBoolean() && Told()["room"]["place"].asString() == TV, "room: told");
  Check(Looks("").result == Result::NOTHING && Looks("A.wav").result == Result::NOTHING && Room("use").result == Result::NOTHING,
        "room: nothing was brought");

  // one file
  Check(Brings("C:\\REW\\Sala.wav", Wav(2, 48000, 512)).result == Result::DONE, "room: a file, by its name alone");
  Check(Looks("Sala.wav").result == Result::DONE && Looks("").result == Result::BUSY && Room("use").result == Result::NOTHING,
        "room: while it is read, it waits and is not used");
  Works();
  const CVariant seen = Looks("").data["now"];
  Check(seen["name"].asString() == "Sala.wav" && seen["fits"].asBoolean() && seen["rate"].asInteger() == 48000 && seen["lowered"].asDouble() > 1,
        "room: what it does: " + seen["name"].asString());
  bool drawn = seen["speakers"].size() == 2;
  for (auto one = seen["speakers"].begin_array(); one != seen["speakers"].end_array(); ++one)
    if (one->isMember("curve"))
    {
      drawn = drawn && (*one)["n"].asString() == "FL FR" && (*one)["points"].asInteger() == 512 && (*one)["curve"].size() == 97;
      for (auto db = (*one)["curve"].begin_array(); db != (*one)["curve"].end_array(); ++db)
        drawn = drawn && db->asDouble() <= .05 && db->asDouble() > -12;
    }
    else
      drawn = drawn && (*one)["n"].asString() == "FC LFE SL SR BL BR";
  Check(drawn, "room: its curves, and who has none; the same ones once, and none over 0");
  Check(!g_room.Get().choice.filters, "room: nothing changes until it is used");
  Check(Looks("", 2).result == Result::NOTHING && Room("use", TV, 2).result == Result::NOTHING, "room: of another phone");
  Check(Room("use", "Another").result == Result::NOTHING && !g_room.Get().choice.filters, "room: for another output");
  Check(Room("use").result == Result::DONE && g_room.Get().choice.on && Told()["room"]["name"].asString() == "Sala.wav", "room: used");
  Check(Room("use").result == Result::NOTHING && Looks("").result == Result::NOTHING, "room: once");

  // the one in use
  Does(PARTS::Room, Op::ROOM, "", "");
  Check(!g_last.result && g_last.data.isNull() && CServiceBroker::GetJobManager()->waiting.size() == 1, "room: worked out away from the application");
  const auto version = Told()["room"]["v"].asInteger();
  Works();
  Check(g_last.data["now"]["name"].asString() == "Sala.wav", "room: the one in use");
  Does(PARTS::Room, Op::ROOM, "", "");
  Check(g_last.data["now"]["name"].asString() == "Sala.wav" && CServiceBroker::GetJobManager()->waiting.empty(), "room: worked out once");
  Check(Room("off").result == Result::DONE && !g_room.Get().choice.on && Told()["room"]["v"].asInteger() == version, "room: off, it is the same one");
  Check(Room("on").result == Result::DONE && Room("out").result == Result::DONE && !g_room.Get().choice.filters &&
            Told()["room"]["v"].asInteger() != version && !Told()["room"].isMember("name"), "room: taken off");
  Check(Room("on").result == Result::NOTHING && Room("undo").result == Result::DONE && g_room.Get().choice.filters, "room: undone");
  Check(Room("undo", "Another").result == Result::NOTHING && Room("else").result == Result::NOT_THAT, "room: what is not an order");
  Room("out");
  // (one that somebody chose on the TV, from a disk with a name in the letters of Windows)
  std::atomic<bool> stop{false};
  auto chosen = AE::ROOM::LoadRoom("Sal\xF3n.wav", [](const std::string&) -> std::variant<AE::ROOM::Problem, std::string> { return Wav(2, 48000, 64); }, stop);
  AE::ROOM::Choose(TV, {std::make_shared<const AE::ROOM::Room>(std::get<AE::ROOM::Room>(chosen)), true});
  Does(PARTS::Room, Op::ROOM, "", "");
  Works();
  Check(Told()["room"]["name"].asString() == "Sal\xC3\xB3n.wav" && g_last.data["now"]["name"].asString() == "Sal\xC3\xB3n.wav",
        "room: a name of a disk that is not in UTF-8");
  Room("out");

  // the sound of one in another
  Brings("Mix.cfg", "48000 2 2 3\n0 0\n0 0\nL.wav\n0\n0.0 1.5\n0.0\nL.wav\n0\n1.0\n1.0\n");
  Brings("L.wav", Wav(1, 48000, 64), false);
  const CVariant mix = Read("Mix.cfg")["now"]["speakers"];
  Check(mix[0]["n"].asString() == "FL" && mix[0]["from"].size() == 2 && mix[0]["from"][1].asString() == "FR" && mix[1]["n"].asString() == "FR" && !mix[1].isMember("from"),
        "room: which ones it hears");

  // a text with its files
  Brings("Room.cfg", STEREO);
  Check(Why(Read("Room.cfg")) == "missing:4:L.wav", "room: a file that is missing, with its line: " + Why(g_last.data));
  Check(Brings("l.WAV", Wav(1, 48000, 64), false).result == Result::DONE && Why(Read("Room.cfg")) == "missing:8:R.wav", "room: the next one");
  Brings("R.wav", "RIFF", false);
  Check(Read("Room.cfg")["why"].asString() == "missing", "room: one of them that is not a WAV file: " + Why(g_last.data));
  Brings("R.wav", Wav(1, 48000, 64), false);
  Check(Read("Room.cfg")["now"]["name"].asString() == "Room.cfg", "room: with all of them: " + Why(g_last.data));
  Brings("Room.cfg", STEREO);
  Check(Why(Read("Room.cfg")) == "missing:4:L.wav", "room: another one begins with nothing of the one before");
  Brings("L.wav", Wav(1, 48000, 64), false, 2);
  Check(Looks("Room.cfg", 1).result == Result::NOTHING && Why(Read("Room.cfg", 2)) == "missing:0:", "room: the files of two phones are not mixed");
  // (a name in the letters of Windows)
  Brings("Sal\xC3\xB3n.wav", Wav(2, 48000, 64));
  Brings("Room.cfg", "48000 2 2 3\n0 0\n0 0\nD:\\Sal\xF3n.wav\n0\n0.0\n0.0\n", false);
  Check(Read("Room.cfg")["now"].isObject(), "room: a name that is not in UTF-8: " + Why(g_last.data));
  Brings("Room.cfg", "48000 2 2 3\n0 0\n0 0\n\x1B[31m[COLOR red].wav\n0\n0.0\n0.0\n");
  Check(Why(Read("Room.cfg")) == "missing:4:", "room: a name with what nobody types is not told: " + Why(g_last.data));
  Brings("[B]Loud$INFO[x]\xE2\x80\xAE.wav", Wav(2, 48000, 64));
  const std::string shown = Read("[B]Loud$INFO[x]\xE2\x80\xAE.wav")["now"]["name"].asString();
  Check(!shown.empty() && shown.find_first_of("[]$") == std::string::npos && shown.find("\xE2\x80\xAE") == std::string::npos, "room: its name has no marks for the TV: " + shown);

  // what is wrong with one
  const std::pair<std::string, const char*> wrong[]{
      {"hello", "line:1:"}, {"RIFF", "wave:0:"}, {Wav(2, 48000, 64).substr(0, 300), "damaged:0:"}, {Wav(2, 48000, 64, 0), "silent:0:"},
      {Wav(1, 8000, 24001), "long:0:"}, {Wav(2, 48000, 64, std::nanf("")), "damaged:0:"}, {"48000 2 2 3\n0 0\n0 0\nL.wav\n9\n0.0\n0.0\n", "missing:4:L.wav"}};
  for (const auto& [bytes, why] : wrong)
  {
    Brings("One.txt", bytes);
    Read("One.txt");
    Check(Why(g_last.data) == why, std::string("room: wrong: ") + why + " and not " + Why(g_last.data));
  }

  // how much of them is kept
  Check(Brings("", Wav(1, 48000, 4)).result == Result::NOT_THAT && Brings("a/", "x").result == Result::NOT_THAT &&
            Brings(std::string(256, 'a'), "x").result == Result::NOT_THAT && Brings("empty.wav", "").result == Result::NOT_THAT &&
            Does(PARTS::Room, Op::ROOM_FILE, "last", "a.wav", 1, 0, std::make_shared<const Bytes>(4)).result == Result::NOT_THAT,
        "room: names and files that are none");
  Brings("0", "x");
  for (int i = 1; i < 64; ++i)
    Brings(std::to_string(i), "x", false);
  Check(g_last.result == Result::DONE && Brings("64", "x", false).result == Result::BUSY && Brings("63", "yy", false).result == Result::DONE,
        "room: 64 files, and one of them again");
  const auto large = std::make_shared<const Bytes>(64 << 20);
  const auto large_ = [&large](const char* how, const char* name) { return Does(PARTS::Room, Op::ROOM_FILE, how, name, 1, 0, large).result; };
  Check(large_("first", "A") == Result::DONE && large_("next", "B") == Result::DONE && Brings("C", "x", false).result == Result::BUSY &&
            large_("next", "B") == Result::DONE,
        "room: 128 MB of all of them");
  Check(large.use_count() == 3, "room: none of them is copied");
  Check(large_("first", "A") == Result::DONE && large.use_count() == 2, "room: the ones before are let go");
  Check(CTimer::last && CTimer::last->ms == 300000, "room: for five minutes");
  CTimer::last->End();
  Works();
  Check(large.use_count() == 1 && Looks("A").result == Result::NOTHING, "room: and then they are forgotten");
  // (a while after it was seen, the correction is still there: what was read of the files)
  Brings("Sala.wav", Wav(2, 48000, 64));
  Read("Sala.wav");
  CTimer::last->End();
  Works();
  Check(Room("use").result == Result::NOTHING, "room: a correction that nobody used is forgotten too");

  // one that comes while another is read: only the last one counts
  Brings("Old.wav", Wav(2, 48000, 64));
  Looks("Old.wav");
  Brings("New.wav", Wav(2, 48000, 64));
  Works();
  Check(Looks("").result == Result::NOTHING, "room: what was read of the one before does not count");
  Looks("New.wav");
  Brings("More.wav", Wav(2, 48000, 64), false);
  Works();
  Check(Looks("").result == Result::NOTHING, "room: nor when another file comes for it");
  Looks("New.wav");
  Looks("More.wav");
  Works();
  Check(Looks("").data["now"]["name"].asString() == "More.wav", "room: asked twice, the last one");
  Brings("New.wav", Wav(2, 48000, 64));
  Looks("New.wav");
  PARTS::StopRoom();
  Works();
  Check(Looks("").result == Result::NOTHING && !CTimer::last, "room: closed, nothing is left");

  // texts made to do harm. (the files themselves: TestAERoomFile)
  std::string bomb;
  for (int i = 0; i < 64; ++i)
    bomb += "list.txt\n";
  Brings("list.txt", bomb);
  Check(!Read("list.txt").isMember("now"), "room: a list that names itself");
  Brings("a.txt", "b.txt\nb.txt\n");
  Brings("b.txt", "a.txt\na.txt\n", false);
  Check(!Read("a.txt").isMember("now"), "room: two lists that name each other");
  std::mt19937 dice(20261222);
  const std::string good = STEREO, wav = Wav(1, 48000, 64);
  const char* const words[]{"-1", "0", "9999999999999999999999", "1e400", "nan", "-0.0", "2.0", "0.0.0", "L.wav", "\n\n", " ", "FFFFFFFF", "\xFF", "384000", "8 8 63F"};
  int read = 0;
  for (int i = 0; i < 1500; ++i)
  {
    std::string text = good, l = wav;
    for (int n = 1 + dice() % 3; n--;)
      switch (dice() % 4)
      {
        case 0:
          text.replace(dice() % text.size(), dice() % 6, words[dice() % std::size(words)]);
          break;
        case 1:
          text.erase(dice() % text.size(), 1 + dice() % 9), text += " ";
          break;
        case 2:
          l[dice() % 60] = static_cast<char>(dice());
          break;
        default:
          text[dice() % text.size()] = static_cast<char>(dice());
      }
    Brings("Room.cfg", text);
    Brings("L.wav", l, false);
    Brings("R.wav", wav, false);
    const CVariant said = Read("Room.cfg");
    Check(said.isMember("now") != said.isMember("why"), "room: something is said of any text");
    read += said.isMember("now");
  }
  Check(read > 50 && read < 1450, "room: some of those can be read: " + std::to_string(read));
  PARTS::StopRoom();

  g_engine = false;
  Brings("Sala.wav", wav);
  Check(Looks("Sala.wav").result == Result::NOTHING && Room("on").result == Result::NOTHING && !Told()["room"]["can"].asBoolean(), "room: with no sound at all");
  g_engine = true;
  PARTS::StopRoom();
}

Said Sets(const std::string& name, const std::string& text, uint8_t phone = 1) { return Does(PARTS::Speakers, Op::SPEAKERS_PUT, name, text, phone); }
Said Speakers(const std::string& what, const std::string& place = TV) { return Does(PARTS::Speakers, Op::SPEAKERS_DO, what, place); }
Said Sounds(int which) { return Does(PARTS::Speakers, Op::SPEAKER, "", "", 1, which); }
AE::SPEAKERS::SpeakerSet Set()
{
  const auto state = g_speakers.Get();
  return state.choice.filters ? *state.choice.filters : AE::SPEAKERS::SpeakerSet{};
}

void OfTheSpeakers()
{
  const std::string at = std::string(" 0 ") + TV, more = std::string(" 1 ") + TV;
  CApplicationPlayer::plays = true;
  const auto told = Told()["speakers"];
  Check(told["at"].size() == 8 && told["at"][0]["n"].asString() == "FL" && told["at"][0]["g"].asString() == "front" && told["at"][4]["g"].asString() == "side" &&
            told["at"][7]["g"].asString() == "back" && !told["at"][3].isMember("g") && told["sub"].asBoolean() && told["louder"].asBoolean() &&
            told["speaks"].asInteger() == -1 && !told["any"].asBoolean() && told["cuts"].size() == 4 && told["at"][2]["m"].asDouble() == 3,
        "speakers: told");
  Check(Sets("fc.db", "2.3" + at).result == Result::DONE && Set().Of(AE_CH_FC).db == 2.5 && g_speakers.Get().choice.on, "speakers: a level, by its steps");
  Check(Sets("fc.metres", "2.94" + at).result == Result::DONE && std::abs(Set().Of(AE_CH_FC).metres - 2.9) < 1e-9 && Set().Of(AE_CH_FC).db == 2.5, "speakers: and how far, with it");
  // one finger
  for (const char* db : {"1", "0.5", "-3"})
    Sets("sl.db", std::string(db) + (std::string(db) == "1" ? at : more));
  Check(Set().Of(AE_CH_SL).db == -3 && Speakers("undo").result == Result::DONE && Set().Of(AE_CH_SL).db == 0 && Set().Of(AE_CH_FC).db == 2.5,
        "speakers: undone, all that one finger did, and nothing else");
  Sets("sl.db", "1" + at);
  Sets("sr.db", "2" + more);
  Speakers("undo");
  Check(Set().Of(AE_CH_SL).db == 1 && Set().Of(AE_CH_SR).db == 0, "speakers: a further step of another value is its own change");
  Sets("sl.db", "4" + at);
  Sets("sl.db", "5" + more, 2);
  Speakers("undo");
  Check(Set().Of(AE_CH_SL).db == 4, "speakers: nor of another phone");
  Sets("sl.db", "6" + at);
  auto other = Set();
  other.Put(AE_CH_SR, {3, 3});
  AE::SPEAKERS::Choose(TV, {std::make_shared<const AE::SPEAKERS::SpeakerSet>(other), true});
  Sets("sl.db", "7" + more);
  Speakers("undo");
  Check(Set().Of(AE_CH_SL).db == 6 && Set().Of(AE_CH_SR).db == 3, "speakers: nor over what somebody did on the TV meanwhile");
  // the bass
  Check(Sets("front.cut", "80" + at).result == Result::DONE && Set().cuts[0] == 80 && Told()["speakers"]["bass"].asBoolean() && Told()["speakers"]["cuts"][0].asInteger() == 80,
        "speakers: small ones");
  Check(Sets("louder", "0" + at).result == Result::DONE && !Set().louder, "speakers: the channel of the subwoofer");
  for (const auto& [name, text] : std::vector<std::pair<std::string, std::string>>{
           {"fc.db", "12.5" + at}, {"fc.db", "nan" + at}, {"fc.db", "inf" + at}, {"fc.db", "1e999" + at}, {"fc.db", "" + at}, {"fc.db", "1"}, {"fc.db", "1 2 LG TV"},
           {"fc.db", "+1" + at}, {"fc.db", "1x" + at}, {"fc.metres", "0.2" + at}, {"fc.metres", "20.1" + at}, {"fc.gain", "1" + at}, {"fc", "1" + at}, {".db", "1" + at},
           {"tfl.db", "1" + at}, {"zz.db", "1" + at}, {"front.cut", "39" + at}, {"front.cut", "201" + at}, {"front.cut", "80.5" + at}, {"front.cut", "-80" + at},
           {"front.cut", "nan" + at}, {"floor.cut", "80" + at}, {"louder", "2" + at}, {"louder", "nan" + at}, {"louder.db", "1" + at}})
  {
    const auto before = Set();
    Check(Sets(name, text).result == Result::NOT_THAT && Set() == before, "speakers: refused: " + name + " " + text);
  }
  Check(Sets("fc.db", "1 0 Another").result == Result::NOTHING && Set().Of(AE_CH_FC).db == 2.5 && Speakers("off", "Another").result == Result::NOTHING &&
            Speakers("else").result == Result::NOT_THAT, "speakers: of another output");
  Check(Speakers("normal").result == Result::DONE && !g_speakers.Get().choice.filters && Speakers("on").result == Result::NOTHING, "speakers: back to normal");
  Sets("fc.db", "1" + at);
  Sets("fc.db", "0" + more);
  Check(!g_speakers.Get().choice.filters && !Told()["speakers"]["any"].asBoolean(), "speakers: all as usual is nothing at all");
  Sets("fc.db", "2" + more);
  Speakers("undo");
  Check(!g_speakers.Get().choice.filters, "speakers: and a finger that passes over it is still one change");
  g_speakers.Leave();
  Opens(g_speakers, {AE_CH_FL, AE_CH_FR}, "tv", TV);
  Check(Sets("front.cut", "80" + at).result == Result::NOTHING && Sets("front.cut", "0" + at).result == Result::DONE && !Told()["speakers"]["sub"].asBoolean(),
        "speakers: without a subwoofer their bass has nowhere to go");
  Check(Sets("fc.db", "1" + at).result == Result::NOT_THAT, "speakers: one that is not there");

  // the sound
  Opens(g_speakers, SEVEN, "tv", TV);
  Check(Sounds(2).result == Result::NOTHING && Sounds(8).result == Result::NOT_THAT && !g_tests, "speakers: over a film none of them sounds");
  CApplicationPlayer::plays = false;
  const auto until = [](auto what)
  {
    for (int i = 0; i < 2000 && !what(); ++i)
      std::this_thread::sleep_for(1ms);
    return what();
  };
  const auto heard = []
  {
    const std::lock_guard lock(g_testMutex);
    return g_heard;
  };
  Check(Sounds(2).result == Result::DONE && Told()["speakers"]["speaks"].asInteger() == 2 && until([&] { return heard().size() == 1; }), "speakers: one sounds");
  Sounds(4);
  Check(until([&] { return heard() == std::vector{AE_CH_FC, AE_CH_SL}; }) && g_tests == 1, "speakers: passed to another one, without a cut");
  g_clock += 2000;
  Sets("sl.db", "3" + at);
  g_clock += 2000;
  Check(Told()["speakers"]["speaks"].asInteger() == 4, "speakers: a level that is moved is heard while it is moved");
  g_clock += 600;
  Check(Told()["speakers"]["speaks"].asInteger() == -1, "speakers: and it ends by itself");
  Sounds(0);
  Check(until([&] { return heard().size() == 3; }) && Sounds(-1).result == Result::DONE && Told()["speakers"]["speaks"].asInteger() == -1, "speakers: silence");
  Sounds(1);
  Check(until([&] { return heard().size() == 4; }), "speakers: again");
  CApplicationPlayer::plays = true;
  Check(until([] { return Told()["speakers"]["speaks"].asInteger() == -1; }), "speakers: a film that starts has the output for itself");
  PARTS::StopSpeakers();
  CServiceBroker::GetJobManager()->threads.clear();
}
} // namespace

int main()
{
  Opens(g_room, SEVEN, "tv", TV);
  Opens(g_speakers, SEVEN, "tv", TV);
  OfTheRoom();
  OfTheSpeakers();
  std::printf("%s: %d failed of %d checks\n", g_failed ? "FAILED" : "PASSED", g_failed, g_total);
  return g_failed ? 1 : 0;
}
