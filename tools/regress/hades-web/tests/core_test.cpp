// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The rules of the page for a phone that need nothing else of Kodi (xbmc/network/hadesweb): the key agreement of RFC
// 7748, the handshakes, the list of orders, which phone may give which one in which window, when what a phone is
// allowed ends, the file of the phones, and the names that they give themselves.
// Usage: core_test <WindowIDs.h>. Prints "FAIL: ..." for each check that fails, and "PASSED: 0 failed" at the end.
#include "network/hadesweb/Channel.h"
#include "network/hadesweb/InputLevel.h"
#include "network/hadesweb/Windows.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>

using namespace HADESWEB;

static int g_failed = 0, g_checks = 0;
static void Check(bool good, const std::string& what)
{
  ++g_checks;
  if (!good)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

static Key AsKey(const std::string& hex)
{
  Key k{};
  for (size_t i = 0; i < k.size(); ++i)
    k[i] = static_cast<uint8_t>(std::stoi(hex.substr(i * 2, 2), nullptr, 16));
  return k;
}

static Bytes Of(std::string_view text)
{
  return Bytes(text.begin(), text.end());
}

static void Keys()
{
  // RFC 7748, 6.1
  const Key alice = AsKey("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
  const Key bobPub = AsKey("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f");
  Key out{};
  Check(CRYPTO::PublicKey(alice, out) && out == AsKey("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a"),
        "key: the public key of RFC 7748");
  Check(CRYPTO::SharedSecret(alice, bobPub, out) &&
            out == AsKey("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742"),
        "key: the shared secret of RFC 7748");
  Check(!CRYPTO::SharedSecret(alice, Key{}, out), "key: a public key of zeros gives a secret");
  Key one{};
  one[0] = 1;
  Check(!CRYPTO::SharedSecret(alice, one, out), "key: a public key of low order gives a secret");
}

struct Pair
{
  KeyPair phone, kodi;
  Pair()
  {
    phone.Make();
    kodi.Make();
  }
};

//! Both sides of a handshake to its end, with what is done to message `turn` on the way. \return what was found
static std::string Talk(CHandshake::Pattern pattern, int turn, int harm, bool otherPsk = false, bool otherKey = false)
{
  const Pair p, q;
  Key psk{}, psk2{};
  psk.fill(7);
  psk2.fill(otherPsk ? 8 : 7);
  const bool kk = pattern == CHandshake::Pattern::KK, coded = pattern == CHandshake::Pattern::XXPSK0;
  CHandshake phone(pattern, true, AsView("p"), p.phone, kk ? &p.kodi.pub : nullptr, coded ? &psk : nullptr);
  CHandshake kodi(pattern, false, AsView("p"), p.kodi, kk ? (otherKey ? &q.phone.pub : &p.phone.pub) : nullptr,
                  coded ? &psk2 : nullptr);
  for (int i = 0; i < (kk ? 2 : 3); ++i)
  {
    CHandshake& from = i % 2 ? kodi : phone;
    CHandshake& to = i % 2 ? phone : kodi;
    Bytes message, payload;
    const std::string said = "payload " + std::to_string(i);
    if (!from.Write(AsView(said), message))
      return "write " + std::to_string(i);
    if (i == turn && harm >= 0 && harm < static_cast<int>(message.size()))
      message[harm] ^= 0x20;
    if (i == turn && harm == -2)
      message.pop_back();
    if (i == turn && harm == -3)
      message.push_back(0);
    if (!to.Read(message, payload))
      return "read " + std::to_string(i);
    if (payload != Of(said))
      return "payload " + std::to_string(i);
  }
  const auto a = phone.Split(), b = kodi.Split();
  if (!a || !b || a->toResponder != b->toResponder || a->toInitiator != b->toInitiator || a->hash != b->hash ||
      a->toResponder == a->toInitiator)
    return "keys";
  if (!kk && (kodi.Remote() != p.phone.pub || phone.Remote() != p.kodi.pub))
    return "remote";
  if (phone.Split())
    return "split twice";
  return "";
}

static void Handshakes()
{
  using enum CHandshake::Pattern;
  const std::map<CHandshake::Pattern, std::pair<std::string, std::vector<int>>> sizes{
      {KK, {"KK", {32 + 25, 32 + 25}}}, {XX, {"XX", {32 + 9, 32 + 48 + 25, 48 + 25}}},
      {XXPSK0, {"XXpsk0", {32 + 25, 32 + 48 + 25, 48 + 25}}}};
  for (const auto& [pattern, about] : sizes)
  {
    Check(Talk(pattern, -1, -1).empty(), "handshake " + about.first + ": " + Talk(pattern, -1, -1));
    for (size_t turn = 0; turn < about.second.size(); ++turn)
    {
      // the first message of XX is in the clear: what is changed in it is found with the next one
      const bool clear = pattern == XX && turn == 0;
      for (int harm = clear ? 32 : 0; harm < about.second[turn]; ++harm)
      {
        const std::string found = Talk(pattern, static_cast<int>(turn), harm);
        Check(!found.empty() && found != "keys",
              "handshake " + about.first + ": byte " + std::to_string(harm) + " of message " + std::to_string(turn) +
                  " changed: " + (found.empty() ? "taken" : found));
      }
      Check(!Talk(pattern, static_cast<int>(turn), -2).empty(), "handshake " + about.first + ": a message cut short");
      Check(!Talk(pattern, static_cast<int>(turn), -3).empty(), "handshake " + about.first + ": a message with more");
    }
  }
  Check(Talk(XXPSK0, -1, -1, true) == "read 0", "handshake XXpsk0: another code is seen in the first message");
  Check(Talk(KK, -1, -1, false, true) == "read 0", "handshake KK: another phone is seen in the first message");
  const Pair p;
  CHandshake out(XX, true, {}, p.phone, nullptr, nullptr);
  Bytes m;
  Check(out.Write({}, m) && !out.Write({}, m), "handshake: two messages of the same side in a row");
  Check(!CHandshake(KK, true, {}, p.phone, nullptr, nullptr).Write({}, m), "handshake KK without the other's key");
}

static void Orders()
{
  std::set<int> ops;
  for (const Rule& rule : RULES)
  {
    const uint8_t op = static_cast<uint8_t>(rule.op);
    Check(ops.insert(op).second && op < 0xF0, "orders: " + std::to_string(op) + " twice, or in place of a message");
    Bytes m{op};
    Check(ParseOrder(m).has_value() == (rule.arg != Arg::NUMBER), "orders: " + std::to_string(op) + " alone");
    m.resize(5);
    Check(ParseOrder(m).has_value() == (rule.arg == Arg::NUMBER), "orders: " + std::to_string(op) + " and zeros");
    m.push_back('a');
    Check(!ParseOrder(m), "orders: " + std::to_string(op) + " with too much");
  }
  for (int op = 0; op < 256; ++op)
    if (!ops.contains(op))
      Check(!ParseOrder(Bytes{static_cast<uint8_t>(op)}) && !May(Level::ADMINISTER, static_cast<Op>(op)),
            "orders: " + std::to_string(op) + " is not one");
  Check(!ParseOrder({}), "orders: nothing");
  const auto number = [](Op op, int32_t n)
  {
    const uint32_t u = static_cast<uint32_t>(n);
    return ParseOrder(Bytes{static_cast<uint8_t>(op), static_cast<uint8_t>(u), static_cast<uint8_t>(u >> 8),
                            static_cast<uint8_t>(u >> 16), static_cast<uint8_t>(u >> 24)});
  };
  Check(number(Op::VOLUME_TO, 100) && !number(Op::VOLUME_TO, 101) && !number(Op::VOLUME_TO, -1), "orders: volume limits");
  Check(number(Op::SEEK_BY, -10)->number == -10 && !number(Op::SEEK_BY, INT32_MIN), "orders: seek limits");
  const auto text = [](std::string t) { return ParseOrder(Of("\x30" + t)); };
  Check(text("caf\xC3\xA9 \xF0\x9F\x8E\xAC") && text("")->text.empty(), "orders: text");
  Check(!text("a\nb") && !text("a\x7F") && !text(std::string("a\0b", 3)), "orders: text with controls");
  for (const char* bad : {"\xC0\x80", "\xE0\x80\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xF8\x88\x80\x80", "\xC3", "\x80",
                          "\xE2\x82", "\xF0\x80\x80\x80"})
    Check(!text(bad), "orders: text that is not UTF-8");
  Check(text(std::string(MOST_TEXT, 'a')) && !text(std::string(MOST_TEXT + 1, 'a')), "orders: the length of a text");

  CVolumeLimit limit;
  double v = limit.Allow(1000, 20, 100);
  Check(v == 28, "volume: the first jump up is " + std::to_string(v));
  for (int i = 1; i <= 10; ++i)
    v = limit.Allow(1000 + i * 100, v, 100);
  Check(v > 39.9 && v < 40.1, "volume: a second later it is " + std::to_string(v));
  Check(limit.Allow(2000, v, 5) == 5 && limit.Allow(2000, 5, -3) == 0, "volume: down at once");
  Check(limit.Allow(100000, 96, 100) == 100, "volume: up to the top");
}

static void Windows(const char* header)
{
  // every window of Kodi is classified, once
  std::ifstream file(header);
  std::stringstream all;
  all << file.rdbuf();
  const std::string text = all.str();
  std::map<std::string, long> ids;
  const std::regex line("\n#define (WINDOW_\\w+) +(?:(\\d+)|\\(?(WINDOW_\\w+) ?(?:\\+ ?(\\d+))?\\)?)");
  for (std::sregex_iterator m(text.begin(), text.end(), line), end; m != end; ++m)
    ids[(*m)[1]] = (*m)[2].matched ? std::stol((*m)[2]) : ids.at((*m)[3]) + ((*m)[4].matched ? std::stol((*m)[4]) : 0);
  Check(ids.size() > 150, "windows: " + std::to_string(ids.size()) + " read of WindowIDs.h");
  std::map<long, int> listed;
  for (const Window& w : WINDOWS)
    ++listed[w.id];
  for (const auto& [name, id] : ids)
  {
    const bool range = (id >= WINDOW_PYTHON_START && id <= WINDOW_PYTHON_END) || (id >= WINDOW_ADDON_START && id <= WINDOW_ADDON_END) ||
                       id == WINDOW_INVALID;
    Check(range || listed[id] == 1, "windows: " + name + " (" + std::to_string(id) + ") is in Windows.h " +
                                        std::to_string(listed[id]) + " times: say who may use it");
  }
  Check(PlaceOf(10099 + 12345, Owner::KODI) == Place::SETUP && PlaceOf(10205, Owner::KODI) == Place::SETUP,
        "windows: one that is not known is allowed");
  Check(PlaceOf(13000, Owner::ADDON) == Place::REMOTE && PlaceOf(13000, Owner::KODI) == Place::SETUP &&
            PlaceOf(13000, Owner::SYSTEM_ADDON) == Place::SETUP && PlaceOf(WINDOW_HOME, Owner::SYSTEM_ADDON) == Place::SETUP,
        "windows: those of add-ons");

  // the table of the design: who may do what, where
  const auto may = [](Level level, Op op, std::vector<InFront> windows, bool sys = false, bool keyboard = false)
  { return HADESWEB::Check(level, op, Front{windows, sys, keyboard}); };
  const InFront home{WINDOW_HOME}, settings{WINDOW_SETTINGS_MENU}, addons{WINDOW_ADDON_BROWSER}, videos{WINDOW_VIDEO_NAV},
      yesno{WINDOW_DIALOG_YES_NO}, keyboard{WINDOW_DIALOG_KEYBOARD}, picture{WINDOW_DIALOG_VIDEO_OSD_SETTINGS},
      film{WINDOW_FULLSCREEN_VIDEO}, toast{WINDOW_DIALOG_KAI_TOAST}, ask{WINDOW_DIALOG_HADES_PHONE}, info{WINDOW_DIALOG_ADDON_INFO},
      setup{WINDOW_DIALOG_ADDON_SETTINGS}, pov{13000, Owner::ADDON}, system{13001, Owner::SYSTEM_ADDON}, files{WINDOW_FILES};
  using enum Level;
  using enum Result;
  for (const Op op : {Op::UP, Op::DOWN, Op::LEFT, Op::RIGHT, Op::OK, Op::OPTIONS, Op::INFO})
  {
    const std::string o = " (" + std::to_string(static_cast<int>(op)) + ")";
    Check(may(GUEST, op, {home}) == LEVEL, "table: a guest moves about" + o);
    for (const Level level : {REMOTE, PICTURE})
    {
      Check(may(level, op, {home}) == DONE && may(level, op, {videos, yesno}) == DONE && may(level, op, {pov}) == DONE &&
                may(level, op, {film, toast}) == DONE,
            "table: a remote control uses Kodi and its add-ons" + o);
      for (const InFront& w : {settings, addons, info, setup, system, files})
        Check(may(level, op, {w}) == WINDOW && may(level, op, {videos, w}) == WINDOW && may(level, op, {w, yesno}) == WINDOW &&
                  may(level, op, {w, toast}) == WINDOW,
              "table: a remote control sets up window " + std::to_string(w.id) + o);
      Check(may(level, op, {home, yesno}, true) == WINDOW, "table: a remote control answers an add-on of the system" + o);
    }
    Check(may(REMOTE, op, {film, picture}) == WINDOW && may(PICTURE, op, {film, picture}) == DONE, "table: the picture" + o);
    for (const InFront& w : {home, settings, addons, info, setup, system, files, picture})
      Check(may(ADMINISTER, op, {w, yesno}, true) == DONE, "table: an administrator" + o);
    Check(may(ADMINISTER, op, {home, ask}) == QUESTION, "table: a phone answers for another one" + o);
  }
  for (const Op op : {Op::BACK, Op::HOME})
  {
    Check(may(GUEST, op, {home}) == LEVEL && may(REMOTE, op, {settings}) == DONE && may(REMOTE, op, {system}, true) == DONE,
          "table: the way out of a window");
    Check(may(ADMINISTER, op, {home, ask}) == QUESTION, "table: a phone closes the question about another one");
  }
  for (const Op op : {Op::TEXT, Op::TEXT_DONE})
  {
    Check(may(GUEST, op, {home, keyboard}, false, true) == LEVEL && may(REMOTE, op, {videos, keyboard}, false, true) == DONE &&
              may(REMOTE, op, {videos}) == NOTHING && may(REMOTE, op, {settings, keyboard}, false, true) == WINDOW &&
              may(ADMINISTER, op, {settings, keyboard}, false, true) == DONE && may(REMOTE, op, {home, keyboard}, true, true) == WINDOW,
          "table: writing");
  }
  for (const Op op : {Op::PLAY_PAUSE, Op::VOLUME_BY, Op::VOLUME_TO, Op::MUTE, Op::COVER})
    Check(may(GUEST, op, {settings}) == DONE && may(GUEST, op, {home, ask}) == DONE, "table: what a guest may do");
  for (const Op op : {Op::STOP, Op::SEEK_BY, Op::SEEK_TO, Op::CHAPTER})
    Check(may(GUEST, op, {film}) == LEVEL && may(REMOTE, op, {film}) == DONE, "table: what a guest may not do");
}

static void Lasts()
{
  const int64_t day = 24 * 60 * 60, t = CLOCK_IS_SET + 100 * day;
  Phone guest, other;
  guest.level = Level::GUEST;
  guest.since = guest.used = other.since = other.used = t;
  other.level = Level::REMOTE;
  guest.used = t + day; // (using it does not make it longer)
  Check(!HasEnded(guest, t + day - 1, 0) && HasEnded(guest, t + day, 0), "end: a guest, the next day");
  Check(!HasEnded(guest, t + day + 7000, t + day - 100), "end: a guest in the middle of a film");
  Check(HasEnded(guest, t + day + 7000, t + day + 10), "end: a guest, with a film that began later");
  for (const Level level : {Level::REMOTE, Level::PICTURE, Level::ADMINISTER})
  {
    other.level = level;
    Check(!HasEnded(other, t + 90 * day - 1, 0) && HasEnded(other, t + 90 * day, 0), "end: 90 days without use");
    Check(!HasEnded(other, t + 90 * day + 5000, t + 90 * day - 5), "end: 90 days, in the middle of a film");
  }
  other.used = t + 80 * day;
  Check(!HasEnded(other, t + 169 * day, 0) && HasEnded(other, t + 170 * day, 0), "end: counted from the last use");
  Check(!HasEnded(guest, 5000, 0) && !HasEnded(other, 5000, 0), "end: a clock that is not set");
  Check(!HasEnded(guest, t - day, 0), "end: a clock set back");
  guest.since = 0;
  Check(!HasEnded(guest, t + 9 * day, 0), "end: let in before the clock was set");
}

static void File()
{
  const int64_t t = CLOCK_IS_SET + 1000000;
  CPhones phones;
  Check(phones.MakeKey(), "file: a key");
  KeyPair a, b;
  a.Make();
  b.Make();
  Check(phones.Add(a.pub, "Ana's phone", Level::REMOTE, t) && phones.Add(b.pub, "  T\xC3\xA9l\xC3\xA9phone  de  Zo\xC3\xAB ", Level::GUEST, 0) &&
            phones.All().size() == 2 && phones.All()[1].name == "T\xC3\xA9l\xC3\xA9phone de Zo\xC3\xAB",
        "file: two phones");
  CPhones back;
  Check(back.Read(phones.Text()) && back.Text() == phones.Text() && back.Own().pub == phones.Own().pub &&
            back.All()[0].id == IdOf(a.pub) && back.All()[0].level == Level::REMOTE,
        "file: read as it was written");
  // cut or changed anywhere: nothing of it is used, or it is another file that is whole
  const std::string text = phones.Text();
  int taken = 0;
  for (size_t i = 0; i < text.size(); ++i)
  {
    CPhones cut;
    if (cut.Read(text.substr(0, i)) && cut.Text() != text.substr(0, i))
      ++taken;
    if (!cut.HasKey() && !cut.All().empty())
      ++taken;
    for (const char c : {'\n', ' ', 'x', '9', '\0', '['})
    {
      std::string other = text;
      other[i] = c;
      if (cut.Read(other) ? cut.Text() != other : cut.HasKey() || !cut.All().empty())
      {
        ++taken;
        std::printf("taken: byte %zu made %d: \"%s\"\n", i, c, other.substr(i - std::min<size_t>(i, 20), 40).c_str());
      }
    }
  }
  Check(taken == 0, "file: " + std::to_string(taken) + " files that are not whole are taken");
  Check(phones.Add(a.pub, "Ana", Level::ADMINISTER, t + 5) && phones.All().size() == 2 && phones.All()[0].level == Level::ADMINISTER,
        "file: the same phone again is the same phone");
  while (phones.All().size() < CPhones::MOST)
  {
    KeyPair more;
    more.Make();
    phones.Add(more.pub, "x", Level::REMOTE, t);
  }
  KeyPair last;
  last.Make();
  Check(!phones.Add(last.pub, "x", Level::REMOTE, t) && back.Read(phones.Text()), "file: more phones than there may be");
  Check(phones.Used(IdOf(b.pub), t) && phones.Find(IdOf(b.pub))->since == t && !phones.Used(IdOf(b.pub), t + 3599) &&
            phones.Used(IdOf(b.pub), t + 3600) && !phones.Used(IdOf(b.pub), 5),
        "file: the last use, once an hour");
  Check(phones.SetLevel(IdOf(a.pub), Level::GUEST, t + 777) && phones.Find(IdOf(a.pub))->since == t + 777,
        "file: a guest from now on is one until the next day");
  Check(phones.Remove(IdOf(a.pub)) && !phones.Find(IdOf(a.pub)) && !phones.Remove(IdOf(a.pub)), "file: a phone removed");

  const std::map<std::string, std::string> names{
      {"[COLOR red]Kodi[/COLOR]", "COLOR redKodi/COLOR"}, {"$LOCALIZE[13]", "LOCALIZE13"}, {"a\nphone 00 4 0 0 b", "aphone 00 4 0 0 b"},
      {"\xE2\x80\xAE" "abc", "abc"}, {"   ", ""}, {"\xFF", ""}, {"\xE2\x80\x8B", ""}, {"a\xE3\x80\x80" "b", "a b"},
      {"123456789012345678901234567890", "123456789012345678901234"}, {"\xF0\x9F\x93\xB1 Ana", "\xF0\x9F\x93\xB1 Ana"}};
  for (const auto& [from, to] : names)
    Check(CleanName(from) == to, "names: \"" + from + "\" is \"" + CleanName(from) + "\"");
  Check(JsonString("a\"\\\n\x01") == "\"a\\\"\\\\\\u000a\\u0001\"", "json: " + JsonString("a\"\\\n\x01"));
}

//! Who used the remote control last
void Hands()
{
  using Input = CInputLevel;
  Check(Input::MaySetUp() && !Input::FromPhone(), "hands: nobody yet: the TV is of who is in front of it");
  Input::Taken();
  Check(Input::MaySetUp() && !Input::FromPhone(), "hands: the remote control of the TV");
  for (const Level level : {Level::GUEST, Level::REMOTE, Level::PICTURE, Level::ADMINISTER})
  {
    Input::Next(level);
    Input::Taken();
    Check(Input::MaySetUp() == (level == Level::ADMINISTER) && Input::FromPhone(),
          "hands: a phone of level " + std::to_string(static_cast<int>(level)));
  }
  Input::Next(Level::REMOTE);
  Check(Input::MaySetUp(), "hands: what a phone has not done yet");
  Input::Taken();
  Input::Taken();
  Check(Input::MaySetUp() && !Input::FromPhone(), "hands: the remote control of the TV after a phone");

  {
    const Input::CSystemAsks mine(false);
    Check(!Input::SystemAsks(), "hands: a question of an add-on that somebody installed");
    const Input::CSystemAsks one(true);
    {
      const Input::CSystemAsks two(true);
      Check(Input::SystemAsks(), "hands: a question of the system over another");
    }
    Check(Input::SystemAsks(), "hands: the first of the two is still there");
  }
  Check(!Input::SystemAsks(), "hands: no question left");
  Input::Made(13000, true);
  Input::Made(13001, false);
  Check(Input::IsOfSystem(13000) && !Input::IsOfSystem(13001) && !Input::IsOfSystem(13002), "hands: the windows of the system");
  Input::Made(13000, false);
  Input::Made(13001, true);
  Check(!Input::IsOfSystem(13000) && Input::IsOfSystem(13001), "hands: a number that another add-on uses later");
}

int main(int argc, char** argv)
{
  if (argc != 2)
    return 2;
  Keys();
  Handshakes();
  Orders();
  Windows(argv[1]);
  Lasts();
  File();
  Hands();
  std::printf(g_failed ? "FAILED: %d failed of %d checks\n" : "PASSED: %d failed of %d checks\n", g_failed, g_checks);
  return g_failed != 0;
}
