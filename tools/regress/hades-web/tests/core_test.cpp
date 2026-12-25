// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The rules of the page for a phone that need nothing else of Kodi (xbmc/network/hadesweb): the key agreement of RFC
// 7748, the handshakes, the list of orders, which phone may give which one in which window, when what a phone is
// allowed ends, the file of the phones, and the names that they give themselves; the keys for home automation; the hours
// of the moments; a title of what comes next that is moved; what is undone; what is kept of the settings while the safe
// picture is on, and the names that screens give themselves; and which settings a phone may see and change, against those
// that Kodi has.
// Usage: core_test <WindowIDs.h> <table of settings_table.py>. Prints "FAIL: ..." for each check that fails, and "PASSED: 0 failed" at the end.
#include "network/hadesweb/Actions.h"
#include "network/hadesweb/CalibrationFiles.h"
#include "network/hadesweb/Channel.h"
#include "network/hadesweb/Displays.h"
#include "network/hadesweb/History.h"
#include "network/hadesweb/InputLevel.h"
#include "network/hadesweb/rescue/Key.h"
#include "network/hadesweb/Moments.h"
#include "network/hadesweb/NextUp.h"
#include "network/hadesweb/SentFiles.h"
#include "network/hadesweb/SettingsList.h"
#include "network/hadesweb/SoundCurve.h"
#include "network/hadesweb/Windows.h"
#include "settings/HadesSafeSignal.h"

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
    Check(ParseOrder(m).has_value() == (rule.arg == Arg::NONE || rule.arg == Arg::WORDS), "orders: " + std::to_string(op) + " alone");
    m.resize(5);
    Check(ParseOrder(m).has_value() == (rule.arg == Arg::NUMBER && rule.least <= 0 && rule.most >= 0),
          "orders: " + std::to_string(op) + " and zeros");
    m.push_back('a');
    Check(ParseOrder(m).has_value() == (rule.arg == Arg::PIECE), "orders: " + std::to_string(op) + " with too much");
    Check(!rule.takes || rule.level >= Level::PICTURE, "orders: " + std::to_string(op) + " takes a file of a phone that may not send one");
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

  const auto named = [](std::string name, std::string value)
  { return ParseOrder(Of("\x51" + std::string(1, static_cast<char>(name.size())) + name + value)); };
  Check(named("a.b-c_9", "x y") && named("a.b-c_9", "x y")->name == "a.b-c_9" && named("a", "")->text.empty(), "orders: a name");
  for (const char* bad : {"", "A", "a b", "a/b", "a\\b", "\xC3\xA9", "a:b", "a\n"})
    Check(!named(bad, "x"), std::string("orders: a name that is not one: ") + bad);
  Check(named(std::string(MOST_NAME_OF, 'a'), "") && !named(std::string(MOST_NAME_OF + 1, 'a'), ""), "orders: the length of a name");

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
  for (const Op op : {Op::TYPED, Op::TEXT_DONE})
  {
    Check(may(GUEST, op, {home, keyboard}, false, true) == LEVEL && may(REMOTE, op, {videos, keyboard}, false, true) == DONE &&
              may(REMOTE, op, {videos}) == NOTHING && may(REMOTE, op, {settings, keyboard}, false, true) == WINDOW &&
              may(ADMINISTER, op, {settings, keyboard}, false, true) == DONE && may(REMOTE, op, {home, keyboard}, true, true) == WINDOW,
          "table: writing");
  }
  for (const Op op : {Op::PLAY_PAUSE, Op::PAUSE_TO, Op::VOLUME_BY, Op::VOLUME_TO, Op::MUTE, Op::COVER})
    Check(may(GUEST, op, {settings}) == DONE && may(GUEST, op, {home, ask}) == DONE, "table: what a guest may do");
  for (const Op op : {Op::STOP, Op::SEEK_BY, Op::SEEK_TO, Op::CHAPTER})
    Check(may(GUEST, op, {film}) == LEVEL && may(REMOTE, op, {film}) == DONE, "table: what a guest may not do");
  // a question that Kodi asks because of a phone is for the remote control of the TV, whoever has the phone
  for (const Op op : {Op::OK, Op::LEFT, Op::RIGHT, Op::BACK, Op::HOME, Op::OPTIONS})
  {
    const std::vector<InFront> asked{home, yesno};
    Check(HADESWEB::Check(ADMINISTER, op, Front{asked, false, false, true}) == QUESTION, "table: a phone answers what only the TV may");
  }
  // what needs no window works in all of them, and asks for no more than its permission
  for (const Rule& rule : RULES)
    if (rule.needs == Needs::NOTHING)
      Check(may(rule.level, rule.op, {settings, yesno}, true) == DONE &&
                (rule.level == GUEST || may(static_cast<Level>(static_cast<int>(rule.level) - 1), rule.op, {home}) == LEVEL),
            "table: order " + std::to_string(static_cast<int>(rule.op)) + " by its permission");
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
  ActionKey lamps{"lamps123", a.pub, "Lamps of the room", {"pause", "moment-2"}};
  Check(phones.AddKey(lamps) && !phones.AddKey(lamps), "file: a key for home automation, once");
  for (const auto& [id, name, may] : std::vector<std::tuple<std::string, std::string, std::vector<std::string>>>{
           {"short", "x", {"pause"}}, {"UPPER123", "x", {"pause"}}, {"other123", "x", {}}, {"other123", "x", {"nothing"}},
           {"other123", "", {"pause"}}, {"other123", "x", {"pause", "pause"}}})
    Check(!phones.AddKey({id, b.pub, name, may}), "file: a key that is not one: " + id + " " + name);
  CPhones back;
  Check(back.Read(phones.Text()) && back.Text() == phones.Text() && back.Own().pub == phones.Own().pub &&
            back.All()[0].id == IdOf(a.pub) && back.All()[0].level == Level::REMOTE && back.Keys().size() == 1 &&
            back.FindKey("lamps123")->secret == a.pub && back.FindKey("lamps123")->may == lamps.may &&
            back.FindKey("lamps123")->name == "Lamps of the room",
        "file: read as it was written");
  const std::string whole = phones.Text();
  const auto [first, second] = InTwo(whole);
  CPhones without;
  Check(without.Read(first) && without.All().size() == 2 && without.HasKey() && without.Keys().empty() && second.starts_with("action lamps123 ") &&
            std::string(first) + std::string(second) == phones.Text() && !without.Read(second),
        "file: the phones and the keys for home automation, apart");
  Check(InTwo(first) == std::pair(first, std::string_view()), "file: phones with no such key, apart");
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
  Check(phones.All()[0].name == "Ana" && phones.SetName(IdOf(b.pub), "Ana") && phones.Find(IdOf(b.pub))->name == "Ana 2" &&
            phones.SetName(IdOf(b.pub), "Ana 2") && phones.Find(IdOf(b.pub))->name == "Ana 2",
        "names: a phone keeps the name that is its own");
  while (phones.All().size() < CPhones::MOST)
  {
    KeyPair more;
    more.Make();
    phones.Add(more.pub, "Android phone, Chrome abc", Level::REMOTE, t);
  }
  std::set<std::string> own;
  for (const Phone& phone : phones.All())
    own.insert(phone.name);
  Check(own.size() == phones.All().size() && own.contains("Android phone, Chrome ab") && own.contains("Android phone, Chrome 2") &&
            own.contains("Android phone, Chrome 14"),
        "names: phones of the same name are told apart");
  KeyPair last;
  last.Make();
  Check(!phones.Add(last.pub, "x", Level::REMOTE, t) && back.Read(phones.Text()), "file: more phones than there may be");
  Check(phones.Used(IdOf(b.pub), t) && phones.Find(IdOf(b.pub))->since == t && !phones.Used(IdOf(b.pub), t + 3599) &&
            phones.Find(IdOf(b.pub))->used == t + 3599 && phones.Used(IdOf(b.pub), t + 3600) && !phones.Used(IdOf(b.pub), 5),
        "file: the last use is known at once, and written once an hour");
  Check(phones.SetLevel(IdOf(a.pub), Level::GUEST, t + 777) && phones.Find(IdOf(a.pub))->since == t + 777,
        "file: a guest from now on is one until the next day");
  Check(phones.Remove(IdOf(a.pub)) && !phones.Find(IdOf(a.pub)) && !phones.Remove(IdOf(a.pub)), "file: a phone removed");
  CNewKeys made;
  constexpr int64_t minutes = 60 * 1000;
  made.Made("lamps123", IdOf(a.pub), 5000);
  Check(made.Tells("lamps123", IdOf(a.pub), 5000) && made.Tells("lamps123", IdOf(a.pub), 4999 + 10 * minutes) &&
            !made.Tells("lamps123", IdOf(a.pub), 5000 + 10 * minutes),
        "secret: of a new key, for ten minutes");
  Check(!made.Tells("lamps123", IdOf(b.pub), 5000) && !made.Tells("other456", IdOf(a.pub), 5000),
        "secret: only of that key, and to the phone that made it");
  made.Made("other456", IdOf(b.pub), 5000 + 3 * minutes);
  Check(made.Tells("lamps123", IdOf(a.pub), 5000 + 4 * minutes) && made.Tells("other456", IdOf(b.pub), 5000 + 12 * minutes) &&
            !made.Tells("other456", IdOf(a.pub), 5000 + 4 * minutes),
        "secret: another one does not take its time away");

  const std::map<std::string, std::string> names{
      {"[COLOR red]Kodi[/COLOR]", "COLOR redKodi/COLOR"}, {"$LOCALIZE[13]", "LOCALIZE13"}, {"a\nphone 00 4 0 0 b", "aphone 00 4 0 0 b"},
      {"\xE2\x80\xAE" "abc", "abc"}, {"   ", ""}, {"\xFF", ""}, {"\xE2\x80\x8B", ""}, {"a\xE3\x80\x80" "b", "a b"},
      {"A\xCD\x8Fna\xE2\xA0\x80", "Ana"}, {"\xEF\xBE\xA0", ""}, {"\xE1\xA0\x8E" "Ana\xEF\xB8\x8F", "Ana"},
      {"123456789012345678901234567890", "123456789012345678901234"}, {"\xF0\x9F\x93\xB1 Ana", "\xF0\x9F\x93\xB1 Ana"}};
  for (const auto& [from, to] : names)
    Check(CleanName(from) == to, "names: \"" + from + "\" is \"" + CleanName(from) + "\"");
  Check(JsonString("a\"\\\n\x01") == "\"a\\\"\\\\\\u000a\\u0001\"", "json: " + JsonString("a\"\\\n\x01"));
}

//! The names of the files of calibration that come from a phone
static void Calibrations()
{
  const std::map<std::string, std::string> names{
      {"LG C5 2026-12-22 2.4.cube", "LG C5 2026-12-22 2.4.cube"}, {"/home/ana/luts/a.CUBE", "a.cube"}, {"C:\\luts\\b.3dl", "b.cube"},
      {"../../../etc/passwd", "passwd.cube"}, {"..", "Calibration.cube"}, {"", "Calibration.cube"}, {".hidden.cube", "hidden.cube"},
      {"  a   b .cube", "a b.cube"}, {"a:b*c?d\"e<f>g|h.cube", "a b c d e f g h.cube"}, {"CON.", "CON.cube"}, {"x\n\ty.cal", "x y.cube"},
      {"\xC3\xA1.cube", "\xC3\xA1.cube"}, {"\xFF\xFE.cube", "Calibration.cube"}, {".cube", "cube.cube"}};
  for (const auto& [from, to] : names)
  {
    const std::string got = CleanFileName(from, ".cube");
    Check(got == to && IsFileName(got), "calibration: \"" + from + "\" is \"" + got + "\"");
  }
  for (size_t n = 60; n < 90; ++n)
  {
    std::string longer(n, 'a');
    for (int i = 0; i < 20; ++i)
      longer += "\xE2\x82\xAC";
    const std::string got = CleanFileName(longer, ".3dlut");
    Check(got.size() <= MOST_FILE_NAME && IsUtf8(got) && IsFileName(got), "calibration: a long name is \"" + got + "\"");
  }
  for (const char* bad : {"", ".cube", "a/b.cube", "a\\b.cube", "../b.cube", ".b.cube", "b.txt", "b", "b.cube\n", "b.cube/", "\xFF.cube"})
    Check(!IsFileName(bad), std::string("calibration: \"") + bad + "\" is the name of a file of the folder");
  Check(IsFileName("a.CUBE") && IsFileName("a b.3dl") && IsFileName("\xC3\xA1.3dlut") && IsFileName("a.cal") && IsFileName("a.clf"), "calibration: a good name");
  Check(EndOfCorrection("CCSS\n\nDESCRIPTOR") == ".ccss" && EndOfCorrection("\r\n CCMX \nORIGINATOR") == ".ccmx" && EndOfCorrection("CCSS").empty() &&
            EndOfCorrection("CCSSX\n").empty() && EndOfCorrection("ccss\n").empty() && EndOfCorrection("").empty() && EndOfCorrection("  \n").empty() &&
            EndOfCorrection(std::string_view("CCSS\n\0", 6)).empty() && EndOfCorrection("LUT_3D_SIZE 33").empty(),
        "calibration: a correction for a meter is told by what it begins with");
  Check(CleanFileName("../OLED LG.CCSS", ".ccss") == "OLED LG.ccss" && CleanFileName("mine.ccss", ".ccmx") == "mine.ccmx" &&
            CleanFileName("a.ccmx.cube", ".cube") == "a.ccmx.cube",
        "calibration: the name of a correction for a meter");
  std::set<std::string> there{"a.cube", "a 2.cube"};
  const auto taken = [&there](const std::string& name) { return there.contains(name); };
  Check(FreeName("a.cube", taken) == "a 3.cube" && FreeName("b.cube", taken) == "b.cube", "calibration: a name that another one has");
  Check(EndOf(1) == ".cube" && EndOf(2) == ".3dl" && EndOf(3) == ".3dlut" && EndOf(4) == ".cal" && EndOf(5) == ".clf", "calibration: what a name ends in");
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

static void Lines()
{
  const std::string mac(64, 'a');
  const std::string good = "lamps123 1768000000 w0rd pause " + mac + "\n";
  const auto line = ParseLine(good);
  Check(line && line->key == "lamps123" && line->time == 1768000000 && line->word == "w0rd" && line->action == "pause" &&
            line->mac == mac && line->of == "lamps123 1768000000 w0rd pause",
        "line: its parts");
  for (const std::string& bad :
       {std::string(), std::string(" "), std::string("lamps123 1768000000 w0rd pause"), "lamps123 1768000000 w0rd pause " + mac + " x",
        "lamps123 1768000000  pause " + mac, " lamps123 1768000000 w0rd pause " + mac, "lamps123 x w0rd pause " + mac,
        "lamps123 17680000000000000000000 w0rd pause " + mac, "lamps123 1768000000 " + std::string(33, 'w') + " pause " + mac,
        "lamps123 1768000000 w0rd pause " + mac + "a", "lamps123 1768000000 w0rd pause " + mac + "\n\n",
        "LAMPS123 1768000000 w0rd pause " + mac, "lamps123 1768000000 w_rd pause " + mac, std::string(300, 'a')})
    Check(!ParseLine(bad), "line: that is not one: " + bad);
  Check(FindAction("off")->op == Op::REST && FindAction("off")->number == 2 && FindAction("moment-12")->op == Op::MOMENT &&
            FindAction("moment-12")->number == 12,
        "line: actions");
  for (const char* bad : {"", "of", "OFF", "moment-", "moment-0", "moment-01", "moment--1", "moment-1x", "moment-99999999999"})
    Check(!FindAction(bad), std::string("line: an action that is not one: ") + bad);
  for (const Action& action : ACTIONS)
    Check(May(Level::REMOTE, action.op), "line: " + std::string(action.name) + " needs more than a remote control has");
}

static void Hours()
{
  setenv("TZ", "Europe/Madrid", 1);
  tzset();
  Check(MinuteOf("22:30") == 22 * 60 + 30 && MinuteOf("00:00") == 0 && MinuteOf("23:59") == 1439, "hours: read");
  for (const char* bad : {"", "24:00", "12:60", "1:30", "012:3", "12-30", "-1:30", "12:3 ", "ab:cd", "12:300"})
    Check(!MinuteOf(bad), std::string("hours: one that is not: ") + bad);
  const int64_t day = 1781560800; // (a Tuesday of June, midnight in Madrid)
  Check(LastTime(22 * 60, day + 23 * 3600) == day + 22 * 3600 && LastTime(22 * 60, day + 21 * 3600) == day - 2 * 3600 &&
            LastTime(0, day) == day,
        "hours: the last time that it was");
  // (the clocks go back on 25 October 2026, at 3:00: that day has 25 hours)
  const int64_t longer = 1792879200;
  Check(LastTime(22 * 60, longer + 24 * 3600) == longer + 23 * 3600 && LastTime(60, longer + 24 * 3600) == longer + 3600,
        "hours: on the day that the clocks change");
  const std::vector<std::optional<int>> at{22 * 60, std::nullopt, 22 * 60 + 5, 8 * 60};
  Check(!DueNow(at, day + 21 * 3600, day + 22 * 3600 - 1), "hours: before it");
  Check(DueNow(at, day + 21 * 3600, day + 22 * 3600) == 0u, "hours: at it");
  Check(!DueNow(at, day + 22 * 3600, day + 22 * 3600 + 60), "hours: once");
  Check(DueNow(at, day + 21 * 3600, day + 22 * 3600 + 360) == 2u, "hours: of two that went by, the last one");
  Check(!DueNow(at, day + 21 * 3600, day + 30 * 3600), "hours: a PC that was asleep then does nothing hours later");
  Check(DueNow(at, day + 31 * 3600, day + 32 * 3600 + 14 * 60) == 3u && !DueNow(at, day + 31 * 3600, day + 32 * 3600 + 16 * 60),
        "hours: a little late, not much");
  Check(NewNumber({}, 0) == 1 && NewNumber({1, 5, 2}, 0) == 6 && NewNumber({1}, 6) == 7 && NewNumber({}, 7) == 8,
        "hours: a new moment takes the number of one that is gone, and the keys for it");
}

//! The files of subtitles that came from the phones, in memory
//! The list after a move, as Kodi carries it out: one title after another one changes its place with the next
static std::string Moved(const std::string& text, std::vector<int> next, int watched)
{
  const auto move = ParseQueueMove(text);
  const auto places = move ? PlacesOf(*move, next, watched) : std::nullopt;
  if (!places)
    return move ? "nothing" : "not one";
  if (places->first < 0 || places->second < 0 || std::max(places->first, places->second) >= static_cast<int>(next.size()))
    return "outside";
  const int title = next[places->first];
  next.erase(next.begin() + places->first);
  next.insert(next.begin() + places->second, title);
  std::string is;
  for (const int one : next)
    is += std::to_string(one) + ' ';
  return is;
}

static void NextUp()
{
  for (const char* bad : {"", "7", "7 0", "7 0 8", "7 0 8 1 ", "7 0 8 1 2", " 7 0 8 1", "7  0 8 1", "7 0 8 x", "7,0,8,1", "-7 0 8 1", "7 -1 8 1", "+7 0 8 1",
                          "0 0 8 1", "7 0 7 0", "7 0 8 99999999999", "7 0 8 1\n"})
    Check(!ParseQueueMove(bad), std::string("queue: that is not one: ") + bad);
  const auto move = ParseQueueMove("7 2 8 1");
  Check(move && move->title == 7 && move->place == 2 && move->after == 8 && move->afterPlace == 1, "queue: its parts");

  struct
  {
    const char* what;
    const char* order;
    std::vector<int> next;
    int watched;
    const char* is;
  } const TABLE[] = {
      {"down by one", "1 0 2 1", {1, 2, 3, 4}, 9, "2 1 3 4 "},
      {"up by one", "3 2 1 0", {1, 2, 3, 4}, 9, "1 3 2 4 "},
      {"up to the first", "2 1 0 0", {1, 2, 3, 4}, 9, "2 1 3 4 "},
      {"the last to the first", "4 3 0 0", {1, 2, 3, 4}, 9, "4 1 2 3 "},
      {"the first to the last", "1 0 4 3", {1, 2, 3, 4}, 9, "2 3 4 1 "},
      {"where it is", "2 1 1 0", {1, 2, 3, 4}, 9, "1 2 3 4 "},
      {"the only one", "1 0 0 0", {1}, 9, "1 "},
      // the list is another one by now
      {"one was added before them", "3 2 1 0", {5, 1, 2, 3, 4}, 9, "5 1 3 2 4 "},
      {"one was added after them", "3 2 0 0", {1, 2, 3, 4, 5}, 9, "3 1 2 4 5 "},
      {"another one was taken off", "4 3 2 1", {2, 3, 4}, 9, "2 4 3 "},
      {"the first one began", "4 3 2 1", {2, 3, 4}, 1, "2 4 3 "},
      {"the one it goes after began", "4 3 1 0", {2, 3, 4}, 1, "4 2 3 "},
      {"the one it goes after was taken off", "4 3 1 0", {2, 3, 4}, 9, "nothing"},
      {"it was taken off itself", "1 0 3 2", {2, 3, 4}, 9, "nothing"},
      {"it began itself", "1 0 3 2", {2, 3, 4}, 1, "nothing"},
      {"nothing comes next", "1 0 0 0", {}, 1, "nothing"},
      // the same film twice
      {"the first of two", "1 0 3 2", {1, 2, 3, 1}, 9, "2 3 1 1 "},
      {"the second of two", "1 3 0 0", {1, 2, 3, 1}, 9, "1 1 2 3 "},
      {"after the first of two", "3 2 1 0", {1, 2, 3, 1}, 9, "1 3 2 1 "},
      {"after the second of two", "2 1 1 3", {1, 2, 3, 1}, 9, "1 3 1 2 "},
      {"one of two after the other", "1 3 1 0", {1, 2, 3, 1}, 9, "1 1 2 3 "},
      {"after a film that is watched and is there again", "3 2 1 1", {2, 1, 3}, 1, "2 1 3 "},
      // (no title has the number 0: a phone cannot name one that it was not told of)
      {"after one that no phone knows", "3 2 0 0", {0, 0, 3}, 0, "3 0 0 "},
  };
  for (const auto& [what, order, next, watched, is] : TABLE)
    if (const std::string got = Moved(order, next, watched); got != is)
      Check(false, std::string("queue: ") + what + ": " + got);
    else
      Check(true, "");
}

static void Sent()
{
  char folder[] = "/tmp/hades-web-sent-XXXXXX";
  Check(mkdtemp(folder), "sent: no folder");
  const auto name = [&folder](int i) { return std::string(folder) + "/" + std::to_string(i); };
  CSentFiles sent;
  for (int i = 0; i < 100; ++i)
  {
    std::ofstream(name(i)) << "1";
    sent.Add(name(i));
  }
  int there = 0;
  for (int i = 0; i < 100; ++i)
  {
    const bool is = std::ifstream(name(i)).good();
    there += is;
    Check(is == (i >= 84), "sent: the file " + std::to_string(i) + (is ? " is still there" : " is gone"));
    unlink(name(i).c_str());
  }
  Check(there == 16, "sent: " + std::to_string(there) + " files are there");
  rmdir(folder);
}

static void Undo()
{
  CHistory h;
  const auto did = [&h](std::string id, std::string before, std::string after, int64_t now, int batch = 0, bool tried = false)
  { h.Did({batch, tried, std::move(id), std::move(before), std::move(after)}, now); };
  did("a", "1", "2", 0);
  did("a", "2", "3", 100);
  Check(h.Backs() == 1, "undo: what is moved with a finger is one step");
  did("a", "3", "4", 10000);
  did("b", "x", "y", 10100);
  Check(h.Backs() == 3 && h.Agains() == 0, "undo: others are not");
  auto back = h.Back();
  Check(back.size() == 1 && back[0].id == "b" && back[0].before == "x" && h.Agains() == 1, "undo: the last one first");
  back = h.Back();
  Check(back.size() == 1 && back[0].before == "3", "undo: the one before");
  const auto again = h.Again();
  Check(again.size() == 1 && again[0].after == "4" && h.Agains() == 1 && h.Backs() == 2, "undo: again");
  did("c", "0", "1", 20000);
  Check(h.Agains() == 0, "undo: something new after going back leaves what was undone");
  did("c", "1", "0", 20100);
  Check(h.Backs() == 2 && h.Again().empty(), "undo: back where it was is no change");
  const int batch = h.Batch();
  for (const char* id : {"d", "e", "f"})
    did(id, "0", "1", 30000, batch);
  did("d", "0", "1", 30001, h.Batch());
  Check(h.Backs() == 4, "undo: what is changed together is one step");
  Check(h.Back().size() == 1 && h.Back().size() == 3 && h.Again().size() == 3, "undo: and goes back together");
  h.Clear();
  did("a", "1", "2", 0, 0, true);
  did("b", "1", "2", 1, 0, false);
  did("a", "2", "3", 2, 0, true);
  h.Back();
  h.ForgetTried();
  Check(h.Backs() == 1 && h.Agains() == 0 && h.Back()[0].id == "b", "undo: what was tried is gone with its film");
  h.Clear();
  for (int i = 0; i < 100; ++i)
    did("a" + std::to_string(i), "0", "1", i * 10000, i < 50 ? 1000 : 0);
  Check(h.Backs() == 50, "undo: never half of what was changed together: " + std::to_string(h.Backs()));
}

// Two values of one finger, and what is kept apart
static void UndoTogether()
{
  CHistory h;
  using Two = std::vector<Change>;
  const auto wheel = [](const char* hue, const char* to, const char* strength, const char* more, const char* of = "blue")
  { return Two{{0, true, std::string("hue") + of, hue, to}, {0, true, std::string("sat") + of, strength, more}}; };
  h.DidTogether(wheel("0", "3", "0", "5"), 0);
  h.DidTogether(wheel("3", "8", "5", "9"), 100);
  h.DidTogether(wheel("8", "12", "9", "9"), 200);
  Check(h.Backs() == 1, "together: a finger that goes on is one step");
  auto back = h.Back();
  Check(back.size() == 2 && back[0].before == "0" && back[0].after == "9" && back[1].before == "0" && back[1].after == "12" && back[0].tried,
        "together: and both go back to where they were");
  Check(h.Again().size() == 2 && h.Backs() == 1, "together: and again");
  h.DidTogether(wheel("12", "14", "9", "9"), 300);
  Check(h.Backs() == 2, "together: after a step back and again, it is another");
  h.DidTogether(wheel("14", "20", "9", "9"), 90000);
  Check(h.Backs() == 3, "together: later, it is another");
  h.DidTogether(wheel("20", "25", "9", "9"), 90100);
  h.Apart();
  h.DidTogether(wheel("25", "30", "9", "9"), 90200);
  Check(h.Backs() == 4, "together: and where the finger came down again");
  h.DidTogether(wheel("0", "1", "0", "1", "red"), 90300);
  Check(h.Backs() == 5, "together: those of another colour are another");
  h.DidTogether(wheel("1", "0", "1", "0", "red"), 90400);
  Check(h.Backs() == 4 && h.Agains() == 0, "together: back where they were is no change");
  h.DidTogether(wheel("5", "5", "6", "6"), 99999);
  Check(h.Backs() == 4, "together: nothing that changes is no step");
  h.Clear();
  // the last ones of more that were changed together are not a step of their own
  const int batch = h.Batch();
  for (const char* id : {"other", "hueblue", "satblue"})
    h.Did({batch, true, id, "0", "1"}, 0);
  h.DidTogether(wheel("1", "2", "1", "2"), 100);
  Check(h.Backs() == 2 && h.Back().size() == 2 && h.Back().size() == 3, "together: nor half of another step");
  h.Clear();
  h.DidTogether(wheel("0", "1", "0", "1"), 0);
  h.Did({0, true, "satblue", "1", "2"}, 100);
  Check(h.Backs() == 2, "together: one of them by itself is another step");
  h.Clear();
  // a curve that is drawn in several strokes
  h.Apart();
  h.Did({0, true, "curve", "0", "999"}, 0);
  h.Did({0, true, "curve", "999", "998"}, 50);
  h.Apart();
  h.Did({0, true, "curve", "998", "997"}, 100);
  Check(h.Backs() == 2, "apart: each stroke is a step");
  Check(h.Names("curve", "0") && !h.Names("curve", "999") && h.Names("curve", "998") && h.Names("curve", "997") && !h.Names("curve", "996") && !h.Names("other", "998"),
        "names: what a step goes to or comes from, and nothing else");
  h.Back();
  Check(h.Names("curve", "997"), "names: also what was undone, that can come again");
  h.Did({0, true, "curve", "998", "5"}, 90000);
  Check(!h.Names("curve", "997"), "names: until it cannot");
}

static void Curve()
{
  AE::PEQ::Path path;
  Check(std::abs(CurveDb(path, 1000, 48000)) < 1e-9, "curve: flat without filters");
  path.gain = 0.5;
  Check(std::abs(CurveDb(path, 1000, 48000) + 6.0206) < 1e-3, "curve: the gain of the whole");
  // a peak of 6 dB at 1 kHz, Q 1, as the cookbook of Bristow-Johnson has it
  const double A = std::pow(10.0, 6.0 / 40), w = 2 * std::numbers::pi * 1000 / 48000, alpha = std::sin(w) / 2, a0 = 1 + alpha / A;
  path.gain = 1;
  AE::PEQ::Biquad s{};
  s.b0 = (1 + alpha * A) / a0;
  s.b1 = s.a1 = -2 * std::cos(w) / a0;
  s.b2 = (1 - alpha * A) / a0;
  s.a2 = (1 - alpha / A) / a0;
  path.sections = {s};
  Check(std::abs(CurveDb(path, 1000, 48000) - 6) < 1e-6 && std::abs(CurveDb(path, 20, 48000)) < 0.05 &&
            CurveDb(path, 500, 48000) > 1 && CurveDb(path, 500, 48000) < 5,
        "curve: a peak");
  Check(CurveHertz(0) == 20 && std::abs(CurveHertz(CURVE_POINTS - 1) - 20000) < 1e-6, "curve: from 20 Hz to 20 kHz");
}

static void Addresses()
{
  Check(IsHttps("https://github.com/hadesdevls/LibreELEC-Hades/releases/tag/v3.0.1"), "address: the one of the notes of a version");
  for (const char* no : {"", "https://", "http://example.org/", "HTTPS://example.org/", "javascript:alert(1)", " https://example.org/",
                         "https://example.org/a b", "https://example.org/\"onclick=x", "https://example.org/<b>", "https://example.org\\@a.org/",
                         "https://example.org/\n", "https://example.org/\xC3\xB1", "https://example.org/\x7F"})
    Check(!IsHttps(no), "address: \"" + std::string(no) + "\" is offered");
  Check(IsHttps("https://" + std::string(2040, 'a')) && !IsHttps("https://" + std::string(2041, 'a')), "address: of any length");
}

static void Settings(const char* table)
{
  // Those of Hades that the TV shows and the page has not, and why. One that is neither here nor in the page fails.
  const std::map<std::string, std::string> NOT_HERE{
      {"videoplayer.hadesupscaleranimefolder", "a folder: files are not for a phone"},
      {"bluray.hadesbdlive", "it lets a disc reach the Internet: of the network"},
      {"bluray.hadesbdliveclear", "it opens a question on the TV"},
      {"bluray.hadessimulate3d", "of the menus of a disc"},
      {"disc.secondaryvideo", "of the discs, whose settings are at the TV; what turns a commentary on is there too"},
      {"disc.secondaryaudiodecode", "of the discs"},
      {"pictures.hadesmotionphotos", "of the photographs"},
      {"network.hadesaddonlookup", "of the network"},
      {"network.hadesminimaluseragent", "of the network"},
      {"services.hadesweb", "this very page: it is turned on and off at the TV"},
      {"services.hadeswebadd", "it lets a phone in, at the TV"},
      {"services.hadeswebphones", "the page has the phones apart (Op::PHONES)"},
      {"videoscreen.hadesreset", "the page has it for each category (Op::SETTINGS_NORMAL)"},
      {"videoscreen.hadesdvconvertertest", "it asks what is seen on the TV"},
      {"videoscreen.hadesprofilesedit", "the page has the profiles apart (Op::PROFILES)"},
      {"videoscreen.hadespeakcopy", "it opens a list on the TV; the three settings that it copies are in the page"},
      {"videoscreen.hadespatterns", "the page has them apart (Op::PATTERN)"},
      {"videoscreen.hadesprojectoraddress", "an address of the network"},
      {"videoscreen.hadesprojectorpassword", "a password"},
      {"videoscreen.hadesprojectortest", "it says on the TV what came of it"},
      {"videoscreen.hadesprojectorcontrols", "a dialog of the TV: the page has its own"},
      {"videoscreen.hadesprojectorkinds", "what the page's own controls write"},
      {"videoscreen.hadeslut3dsdr", "a file"},
      {"videoscreen.hadeslut3dhdr", "a file"},
      {"videoscreen.hadesgreysdr", "a file"},
      {"videoscreen.hadesgreyhdr", "a file"},
      {"videoscreen.hadesfinesdr", "eleven values in one text: the TV has a window of sliders for them"},
      {"videoscreen.hadesfinehdr", "eleven values in one text: the TV has a window of sliders for them"},
      {"videoscreen.hadesdisplaycolours", "eight numbers in one text: the TV has a window for them"},
      {"videoscreen.hadesmeter", "it opens a window on the TV: the page has the same guide (Op::METER)"},
      {"videoscreen.hadesscreenadjust", "it opens a window on the TV: the page has its values"},
      {"audiooutput.hadesequalizer", "the page has the equalizer apart (Op::EQUALIZER)"},
  };
  std::ifstream file(table);
  std::set<std::string> ids, offered, tried;
  std::map<std::string, int> categories;
  size_t hades = 0;
  for (std::string category, id, type, control, level, label; file >> category >> id >> type >> control >> level >> label;)
  {
    if (category == "tried")
    {
      tried.insert(id);
      continue;
    }
    ids.insert(id);
    const About about{type, control, std::stoi(level), std::stoi(label)};
    const bool has = IsCategory(category) && IsOffered(about);
    if (has)
    {
      offered.insert(id);
      ++categories[category];
    }
    // (without a text, or of level 4: Kodi's own notes, that the TV does not show either)
    if ((id.find("hades") != std::string::npos || NOT_HERE.contains(id)) && about.label > 0 && about.level < 4)
    {
      ++hades;
      Check(has != NOT_HERE.contains(id), "settings: " + id + " (" + category + ", " + type + ", " + control + ") " +
                                              (has ? "is in the page, and in the list of those that are not"
                                                   : "is not in the page: put its category in SettingsList.h, or say here why"));
    }
    // what is never offered, whatever its category is
    const auto of = [&id](std::initializer_list<const char*> words)
    { return std::ranges::any_of(words, [&id](const char* word) { return id.find(word) != std::string::npos; }); };
    if (has)
      Check(!id.starts_with("services.") && !id.starts_with("addons.") && !id.starts_with("network.") && !id.starts_with("smb.") &&
                !id.starts_with("masterlock.") && !id.starts_with("debug.") && !of({"password", "username", "folder", "proxy", "address"}),
            "settings: " + id + " is not for a phone");
  }
  Check(ids.size() > 300 && hades > 100, "settings: " + std::to_string(ids.size()) + " read, " + std::to_string(hades) + " of Hades");
  for (const std::string_view category : CATEGORIES)
    Check(categories[std::string(category)] > 0, "settings: nothing in " + std::string(category));
  for (const std::string_view id : MAY_GO_BLACK)
    Check(ids.contains(std::string(id)), "settings: " + std::string(id) + " can leave the screen black, and there is none");
  Check(tried == std::set<std::string>(TRIED_AT_THE_TV.begin(), TRIED_AT_THE_TV.end()) &&
            std::ranges::none_of(TRIED_AT_THE_TV, MayGoBlack) && std::ranges::includes(offered, tried),
        "settings: those that Kodi tries with the display by itself, and no question of the page over its own");
  for (const auto& [id, why] : NOT_HERE)
    Check(ids.contains(id), "settings: " + id + " is said not to be in the page, and there is none");
  std::printf("%zu settings are offered, %zu of the %zu of Hades\n", offered.size(), hades - NOT_HERE.size(), hades);
}

static void Safe()
{
  using namespace KODI::SETTINGS::SAFE_SIGNAL;
  KeptAll all;
  for (const Value& one : VALUES)
    all.push_back({std::string(one.id), all.size() % 3 ? std::optional<std::string>("a value: \"\\ \xC3\xB1") : std::nullopt});
  all[1].value = "";
  const std::string text = Text(all);
  Check(Parse(text) == all, "safe: what the settings had, written and read");
  Check(Parse(Text({})) == KeptAll{}, "safe: nothing to keep, written and read");
  for (size_t i = 0; i < text.size(); ++i)
    if (Parse(text.substr(0, i)))
      Check(false, "safe: a file cut at " + std::to_string(i) + " is read");
  const std::string head = std::string(FIRST_LINE) + "\n", end = std::string(LAST_LINE) + "\n";
  for (const auto& [what, bad] : std::map<std::string, std::string>{{"more after the end", text + "x\n"},
                                                                    {"another version", "hades-signal 2\n" + end},
                                                                    {"a setting that is not of it", head + "services.webserver\ttrue\n" + end},
                                                                    {"one twice", head + "videoscreen.hadesmaxbpc\t8\nvideoscreen.hadesmaxbpc\n" + end},
                                                                    {"a value of two parts", head + "videoscreen.hadesmaxbpc\t8\t9\n" + end},
                                                                    {"what is not text", head + "videoscreen.hadesmaxbpc\t8\r\n" + end}})
    Check(!Parse(bad), "safe: " + what + " is read");
  Check(Text({{"services.webserver", "true"}, {"videoscreen.hadesmaxbpc", "8\nx"}}) == head + end, "safe: what is written that would not be read");
  // the name of a screen
  std::string edid = std::string("\x00\xff\xff\xff\xff\xff\xff\x00", 8) + std::string(120, '\0');
  const auto with = [&edid](const std::string& name)
  {
    std::string out = edid;
    out.replace(108, 18, (std::string("\0\0\0\xfc\0", 5) + name + std::string(13, ' ')).substr(0, 18));
    return NameOfEdid(out);
  };
  Check(with("LG TV SSCR2\n") == "LG TV SSCR2" && with("ABCDEFGHIJKLM") == "ABCDEFGHIJKLM", "edid: a name");
  Check(with("a\x1b[1m<b>\xff\n") == "a 1m<b>", "edid: a name that is not letters: " + with("a\x1b[1m<b>\xff\n"));
  Check(with("\n").empty() && NameOfEdid(edid).empty() && NameOfEdid(edid.substr(0, 127)).empty() && NameOfEdid(std::string(256, '\0')).empty(),
        "edid: a name where there is none");
}

//! A phone that came with a key made on another computer: what it may, and the file of the key (rescue/Key.h)
void ByKey()
{
  const std::set<int> may{65, 67, 87, 162, 163, 187};
  for (int op = 0; op < 256; ++op)
    Check(May(Level::RESCUE, static_cast<Op>(op)) == may.contains(op), "key: a phone with a key and the order " + std::to_string(op));
  for (const Action& action : ACTIONS)
    Check(!May(Level::RESCUE, action.op), "key: a phone with a key does what a key for home automation does: " + std::string(action.name));
  Check(!AsLevel(0), "key: its permission is one that Kodi gives");

  const std::string first(KEY::FIRST_LINE), good = "ABCDEFGHIJKLMNOPQRSTUV";
  const auto secret = KEY::SecretOf(good);
  const std::array<uint8_t, 16> is{0x00, 0x10, 0x83, 0x10, 0x51, 0x87, 0x20, 0x92, 0x8B, 0x30, 0xD3, 0x8F, 0x41, 0x14, 0x93, 0x51};
  Check(secret && *secret == is, "key: the bytes of its letters");
  Check(KEY::SecretOf("ABCDEFGHIJ" + std::string(12, 'A')) && !KEY::SecretOf("ABCDEFGHI" + std::string(13, 'A')) && !KEY::SecretOf(std::string(22, 'x')),
        "key: one that nobody made at random");
  for (const std::string& bad : {std::string(), good.substr(1), good + "A", good.substr(1) + "+", good.substr(1) + "/", good.substr(1) + " ", good.substr(1) + "\xC3",
                                 good.substr(1) + '\0'})
    Check(!KEY::SecretOf(bad), "key: \"" + bad + "\" is one");
  const auto waits = KEY::Read(first + "key " + good + "\n");
  Check(waits && waits->secret == secret && waits->phones.All().empty(), "key: one that waits");

  CPhones phones, other;
  KeyPair a, b;
  a.Make();
  b.Make();
  Check(phones.MakeKey() && phones.Add(a.pub, "Ana", Level::RESCUE, 5), "key: a phone that came with it");
  const std::string text = KEY::Text(phones.Text());
  const auto in = KEY::Read(text);
  Check(in && !in->secret && in->phones.All().size() == 1 && in->phones.All()[0].level == Level::RESCUE && in->phones.All()[0].name == "Ana" &&
            KEY::Text(in->phones.Text()) == text,
        "key: read as it was written");
  Check(!other.Read(phones.Text()) && !other.HasKey() && other.All().empty(), "key: its phone in the list of Kodi");
  for (const Level level : {Level::GUEST, Level::REMOTE, Level::PICTURE, Level::ADMINISTER})
  {
    CPhones kodis;
    kodis.MakeKey();
    kodis.Add(a.pub, "Ana", level, 5);
    Check(other.Read(kodis.Text()) && !KEY::Read(KEY::Text(kodis.Text())), "key: a phone of Kodi of level " + std::to_string(static_cast<int>(level)));
  }
  int taken = 0;
  for (size_t i = 0; i < text.size(); ++i)
  {
    if (const auto cut = KEY::Read(text.substr(0, i)); cut && !cut->phones.All().empty())
      ++taken;
    for (const char c : {'\n', ' ', 'x', '9', '4', '\0'})
    {
      std::string changed = text;
      changed[i] = c;
      if (const auto read = KEY::Read(changed); read && (read->secret || KEY::Text(read->phones.Text()) != changed))
        ++taken;
    }
  }
  Check(taken == 0, "key: " + std::to_string(taken) + " files that are not whole are taken");
  Check(phones.Add(b.pub, "Bea", Level::RESCUE, 5) && !KEY::Read(KEY::Text(phones.Text())), "key: two phones");
  Check(!KEY::Read(text + std::string(KEY::MOST_BYTES, 'x')) && !KEY::Read(phones.Text()) && !KEY::Read(""), "key: a file that is not one");
}

int main(int argc, char** argv)
{
  if (argc != 3)
    return 2;
  Keys();
  Handshakes();
  Orders();
  Windows(argv[1]);
  Lasts();
  File();
  Calibrations();
  Hands();
  ByKey();
  Lines();
  Hours();
  NextUp();
  Sent();
  Undo();
  UndoTogether();
  Curve();
  Safe();
  Addresses();
  Settings(argv[2]);
  std::printf(g_failed ? "FAILED: %d failed of %d checks\n" : "PASSED: %d failed of %d checks\n", g_failed, g_checks);
  return g_failed != 0;
}
