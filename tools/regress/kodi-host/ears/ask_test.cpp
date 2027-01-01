// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// "Help me choose", from the first question to the head that stays: HadesEars.cpp and WebEars.cpp of Kodi over its real heads,
// store and questions, with the rest of Kodi in ask_stand_ins.h. What a phone asks for is what is heard, sample by sample;
// what it is told is what is so; and nothing changes until the end, nor where it is left half way, however it is left.
#include "Parts.h"
#include "ask_stand_ins.h"
#include "settings/HadesEars.h"
#include "utils/Variant.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <unistd.h>

using namespace HADESWEB;
using namespace AE::EARS;
using namespace std::chrono_literals;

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
  std::fflush(stdout);
}

// ---- the output: all that it was given since the last sound began
std::mutex g_lock;
std::vector<float> g_heard;
bool g_user = true;
size_t g_not_saved = 0;
std::filesystem::path g_folder;
std::deque<std::function<void()>> g_application;

size_t Heard()
{
  std::lock_guard lock(g_lock);
  return g_heard.size() / 2;
}
template<class Until>
bool Waits(Until until)
{
  static int patience = 4000; // (what did not come once is not waited for so long again)
  for (int i = 0; i < patience; ++i)
  {
    if (until())
      return true;
    std::this_thread::sleep_for(5ms);
  }
  patience = 100;
  return false;
}
bool WaitsFor(size_t more)
{
  const size_t from = Heard();
  return Waits([&] { return Heard() >= from + more; });
}
//! The last `frames` that were heard are those of this sound, each in its place: it did not begin again
bool Is(const Walk& sound, size_t frames)
{
  std::lock_guard lock(g_lock);
  const size_t all = g_heard.size() / 2;
  const size_t round = sound.samples.size() / 2;
  if (all < frames)
    return false;
  for (size_t n = all - frames; n < all; ++n)
    for (size_t ear = 0; ear < 2; ++ear)
      if (std::abs(g_heard[2 * n + ear] - static_cast<float>(sound.samples[2 * (n % round) + ear]) / 32768.0f) > 1e-6f)
        return false;
  return true;
}
Choice Of(size_t number) { return {Ours(number), 1.0}; }

// ---- a phone
std::optional<Result> g_result;
CVariant g_told;
Result Asks(const std::string& what, const std::string& text = {})
{
  Order order;
  order.op = Op::EARS_DO;
  order.name = what;
  order.text = text;
  g_result.reset();
  PARTS::Ears(order, PARTS::CAnswer([](Result result, auto&&...) { g_result = result; }));
  return g_result.value_or(Result::BUSY);
}
const CVariant& Told()
{
  PARTS::TellEars([](const char*, Level, const CVariant& data) { g_told = data; });
  return g_told;
}
std::string File()
{
  std::ifstream file(g_folder / "hades-ears.txt");
  return {std::istreambuf_iterator<char>(file), {}};
}
size_t InUseNow()
{
  const auto now = InUse::Get().Now();
  return now.head ? now.head->number : 0;
}
} // namespace

std::shared_ptr<IAEStream> IAE::MakeStream(AEAudioFormat&)
{
  std::lock_guard lock(g_lock);
  g_heard.clear();
  return std::make_shared<IAEStream>();
}
unsigned int IAEStream::AddData(const uint8_t* const* data, unsigned int offset, unsigned int frames, const void*)
{
  const auto* from = reinterpret_cast<const float*>(data[0]) + 2 * offset;
  std::lock_guard lock(g_lock);
  g_heard.insert(g_heard.end(), from, from + 2 * frames);
  return frames;
}
namespace AE::SOUND::MENU
{
std::string Label(uint32_t id) { return std::to_string(id); }
bool UserNow() { return g_user; }
void TellNotSaved(const std::string&) { ++g_not_saved; }
} // namespace AE::SOUND::MENU
namespace HADESWEB
{
std::string CleanName(std::string_view name, size_t) { return std::string(name); }
namespace PARTS
{
struct CAnswer::State
{
  Give give;
};
CAnswer::CAnswer(Give give) : m_state(std::make_shared<State>(std::move(give))) {}
void CAnswer::operator()(Result result) const { m_state->give(result, {}, {}); }
void CAnswer::operator()(const CVariant&) const { m_state->give(Result::DONE, {}, {}); }
void OnApplication(std::function<void()> does) { does(); }
} // namespace PARTS
} // namespace HADESWEB

namespace
{
//! Goes through the questions, with what each one says of the last one: where the light is, and both sounds
size_t Answers(const std::vector<Answer>& says, bool listens)
{
  CHeadGuide guide;
  for (const Answer say : says)
  {
    const Question* asks = guide.Asks();
    if (!asks)
      break;
    const std::string which = "question " + std::to_string(guide.Number());
    const auto told = Told()["guide"];
    Check(told["question"].asUnsignedInteger() == guide.Number() && told["of"].asUnsignedInteger() == CHeadGuide::MOST &&
              told["hears"].asUnsignedInteger() == 0,
          which + ": the page has it, from the first of its two sounds");
    if (listens)
    {
      const std::array two{MakeLoop(Of(asks->heads[0]), asks->way, 48000), MakeLoop(Of(asks->heads[1]), asks->way, 48000)};
      const size_t round = two[0].samples.size() / 2;
      Check(WaitsFor(round + 9600) && Is(two[0], round), which + ": the first one sounds, and again");
      const auto now = Told()["guide"];
      const auto places = PlacesOf(asks->way);
      Check(std::ranges::any_of(places, [&now](const Direction& one)
                                { return one.azimuth == now["side"].asInteger(999) && one.elevation == now["up"].asInteger(999); }),
            which + ": the light is in one of its places");
      Check(Asks("hear", "1") == Result::DONE && Told()["guide"]["hears"].asUnsignedInteger() == 1 && WaitsFor(9600 + 4800) &&
                Is(two[1], 4800),
            which + ": the second one goes on where the first one was");
      Check(Asks("hear", "0") == Result::DONE && WaitsFor(9600 + 4800) && Is(two[0], 4800), which + ": and back");
      Check(Asks("hear", "1") == Result::DONE && WaitsFor(9600 + 4800) && Is(two[1], 4800), which + ": as many times as one likes");
    }
    Check(Asks("say", std::to_string(static_cast<int>(say))) == Result::DONE, which + ": it is answered");
    guide.Say(say);
  }
  return guide.Found();
}
//! It is over: nothing sounds, nothing is asked, and all is as it was
void Over(const std::string& what, const std::string& file, size_t inUse)
{
  Check(!Told().isMember("guide") && !CListening::Get().On(), what + ": the questions are over, and it is quiet");
  Check(File() == file && InUseNow() == inUse, what + ": and nothing has changed");
}
} // namespace

int main()
{
  g_folder = std::filesystem::temp_directory_path() / ("ask-" + std::to_string(::getpid()));
  std::filesystem::create_directories(g_folder / "other");
  CSpecialProtocol::profile = g_folder.string() + "/";
  auto& plays = CServiceBroker::GetAppComponents().GetComponent<CApplicationPlayer>()->plays;

  // ---- nobody, or a film
  g_user = false;
  Check(Asks("find") == Result::NOTHING && !Told()["can"].asBoolean() && !Told().isMember("guide"), "nobody has signed in: nothing is asked");
  g_user = true;
  EnterProfile();
  plays = true;
  Check(Asks("find") == Result::NOTHING && Told()["film"].asBoolean() && !Told().isMember("guide"), "nor over a film");
  plays = false;
  Check(Asks("hear", "1") == Result::NOTHING && Asks("say", "0") == Result::NOTHING && Asks("back") == Result::NOTHING,
        "nothing is answered before it is asked");
  Check(Told()["now"].asString() == "0" && Told()["ours"].asUnsignedInteger() == OURS, "the page has how many there are, and the one in use");

  // ---- the whole way, heard, and then another one kept
  const std::vector<Answer> some{Answer::SECOND, Answer::SAME, Answer::SECOND, Answer::SECOND};
  Check(Asks("find") == Result::DONE, "it begins");
  Check(Asks("hear", "2") == Result::NOT_THAT && Asks("say", "3") == Result::NOT_THAT && Asks("say", "") == Result::NOT_THAT &&
            Asks("say", "10") == Result::NOT_THAT,
        "what is not an answer is not taken for one");
  size_t found = Answers(some, true);
  Check(found == 2, "these answers are those of the second one");
  auto told = Told()["guide"];
  Check(told["question"].asUnsignedInteger() == 0 && told["found"].asString() == IdOf(found) && told["had"].asString() == "0" &&
            !told["none"].asBoolean(true) && told["hears"].asUnsignedInteger() == 0,
        "the end: the one that was found, beside the one in use");
  Check(File().empty() && InUseNow() == 0, "and nothing has changed yet");
  Check(WaitsFor(48000) && Is(MakeWalk(Of(found), 48000), 24000) && Told()["at"].asDouble() > 0, "it goes around with the one that was found");
  Check(Asks("hear", "1") == Result::DONE && WaitsFor(14400) && Is(MakeWalk({}, 48000), 4800), "and with the one in use");
  Check(Asks("say", "1") == Result::DONE, "that one is kept");
  Over("the one that there was", {}, 0);
  Check(Asks("find") == Result::DONE && Answers(some, false) == found && Asks("say", "0") == Result::DONE, "the other time, the one that was found");
  Over("the one that was found", File(), found);
  Check(File().find(IdOf(found)) != std::string::npos && Told()["now"].asString() == IdOf(found), "it is written, and the page has it");
  const std::string kept = File();

  // ---- somebody who hears nothing of all that
  Check(Asks("find") == Result::DONE && Answers(std::vector(4, Answer::SAME), false) == 1, "no difference in any");
  told = Told()["guide"];
  Check(told["none"].asBoolean() && told["found"].asString() == IdOf(1) && told["had"].asString() == IdOf(found) &&
            told["hears"].asUnsignedInteger() == (found == 1 ? 0 : 1),
        "there is no reason to change: what sounds is the one that there was");
  Check(WaitsFor(48000) && Is(MakeWalk(Of(found), 48000), 24000), "and it is that one");
  Check(Asks("say", "2") == Result::DONE, "it ends");
  Over("no difference", kept, found);

  // ---- back, and out of it in every way
  Check(Asks("find") == Result::DONE && Asks("say", "0") == Result::DONE && Told()["guide"]["question"].asUnsignedInteger() == 2 &&
            Asks("back") == Result::DONE && Told()["guide"]["question"].asUnsignedInteger() == 1,
        "back to the question before");
  Check(Asks("back") == Result::DONE, "and from the first one, out");
  Over("back", kept, found);
  Asks("find");
  Asks("stop");
  Over("stopped", kept, found);
  Asks("find");
  plays = true;
  Check(!Told().isMember("guide") && File() == kept, "a film that begins ends it");
  plays = false;
  Asks("find");
  CSpecialProtocol::profile = (g_folder / "other").string() + "/";
  Check(!Told().isMember("guide") && !CListening::Get().On(), "and so does another user, with nothing of the first one");
  Check(Asks("say", "0") == Result::NOTHING && !std::filesystem::exists(g_folder / "other" / "hades-ears.txt"), "who is not given it");
  CSpecialProtocol::profile = g_folder.string() + "/";
  Asks("find");
  PARTS::StopEars();
  Over("the page has gone", kept, found);
  Asks("find");
  Check(Asks("listen") == Result::DONE && !Told().isMember("guide") && CListening::Get().On(), "listening to the one in use ends it");
  Asks("find");
  Check(Asks("use", IdOf(OURS)) == Result::DONE && !Told().isMember("guide") && !CListening::Get().On() && InUseNow() == OURS,
        "and one that is chosen by hand, that is there at once");

  // ---- by hand, and what was chosen before there were others
  Check(Asks("use", IdOf(OURS + 1)) == Result::NOTHING && Asks("use", "hades-0") == Result::NOTHING && Asks("out", IdOf(1)) == Result::NOTHING &&
            InUseNow() == OURS,
        "there is no other one, and those of Hades do not go");
  Check(Asks("use", "2") == Result::DONE && Told()["now"].asString() == "2" && InUse::Get().Now().size == SIZES[2] && InUseNow() == 0,
        "the sizes that there were go on");
  auto all = OfHades(Look()->now);
  Check(all.size() == OURS + 2 && all[0] == Chosen{} && all[1].size == SIZES[2] && all[2].id == IdOf(1) && all.back().id == IdOf(OURS),
        "whoever has one of them sees it");
  Check(OfHades({}).size() == OURS + 1 && OfHades({IdOf(2), 1.0}).size() == OURS + 1, "and nobody else");
  Asks("find");
  const size_t other = Answers({Answer::FIRST, Answer::FIRST, Answer::FIRST, Answer::FIRST}, false);
  Check(Told()["guide"]["had"].asString() == "2" && Asks("say", "0") == Result::DONE && InUseNow() == other && InUse::Get().Now().size == 1.0,
        "with one of them, the one that is found takes its place as it was measured");
  LeaveProfile();
  Check(InUseNow() == 0, "who signs out leaves none");
  EnterProfile();
  Check(InUseNow() == other && NameNow() == "66178:" + std::to_string(other), "who signs in again has it, by its name");
  Check(NameOf({}, {}) == "67814" && NameOf({}, {{}, SIZES[1]}) == "67815" && NameOf({}, {IdOf(3), 1.0}) == "66178:3", "each by its name");
  Check(AboutOurs({}) == "66181" && AboutOurs({IdOf(1), 1.0}).starts_with("66180\n67839:") && AboutOurs({IdOf(2), 1.0}).starts_with("66179\n67839:") &&
            AboutOurs({IdOf(2), 1.0}).find("HUTUBS") != std::string::npos,
        "what is said of each one, and whose measurements they are");
  Check(g_not_saved == 0, "and all of it was written");

  std::filesystem::remove_all(g_folder);
  std::printf("ASK %s: %d checks, %d failed\n", g_failed ? "FAILED" : "PASSED", g_total, g_failed);
  return g_failed ? 1 : 0;
}
