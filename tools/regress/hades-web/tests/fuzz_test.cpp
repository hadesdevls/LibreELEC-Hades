// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Anything at all against the channel of the page for a phone (xbmc/network/hadesweb/Channel.h), built with the address
// and undefined behaviour sanitizers: the packets of real phones, whole, changed, cut, longer, twice, in another order
// and mixed with noise, while windows open and close, phones come, go and are taken off, and time passes. What has to
// hold after each one: only an order that a phone that is in sealed itself, once, and that its permission allows, or a
// line of a key for home automation that it signed, once, reaches Kodi; nobody is let in but by an answer at the TV; and what is kept does not grow.
// The same numbers each time. Usage: fuzz_test <rounds> [<seed>]. "FAIL: ..." for what does not hold.
#include "network/hadesweb/Actions.h"
#include "network/hadesweb/Channel.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>

using namespace HADESWEB;

static int g_failed = 0;
static long g_checks = 0;
static void Check(bool good, const std::string& what)
{
  ++g_checks;
  if (!good && ++g_failed <= 20)
    std::printf("FAIL: %s\n", what.c_str());
}

template<typename T>
static void Put(Bytes& out, T v)
{
  for (size_t i = 0; i < sizeof(T); ++i)
    out.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

struct FakePhone
{
  KeyPair own;
  Key kodi{};
  bool in{false};
  std::optional<CHandshake> handshake;
  std::optional<CHandshake::Keys> keys;
  SessionId sid{};
  uint64_t n{0};
  uint32_t waits{0}; //!< the exchange of its handshake
  uint32_t uploaded{0};
  int step{0}; //!< 1: hello sent, 2: first message of a meeting sent, 3: in a session
};

class CFuzz : private IHost
{
public:
  explicit CFuzz(unsigned seed) : m_random(seed)
  {
    for (FakePhone& p : m_fakes)
      p.own.Make();
  }

  void Round()
  {
    m_now += Pick(200);
    if (One(400))
      m_now += Pick(100000);
    if (One(2000))
      m_time += Pick(100) * 86400;
    if (One(50))
      m_watching = One(2) ? 0 : m_time - Pick(7200);
    switch (Pick(15))
    {
      case 0:
        if (const auto secret = One(3) ? m_channel.OpenWindow(m_now) : std::nullopt)
        {
          m_secret = *secret;
          m_asked.reset();
        }
        break;
      case 1:
        if (One(6))
        {
          m_channel.CloseWindow();
          m_asked.reset();
        }
        else if (One(6)) // (of a key that was made on another computer: whoever comes with it asks when it listens)
        {
          CRYPTO::Random(m_secret);
          m_channel.OpenWindow(m_secret);
          m_asked.reset();
        }
        break;
      case 2:
        AnswerAtTv();
        break;
      case 3:
        Noise();
        break;
      case 4:
        if (!m_phones.All().empty() && One(20))
        {
          const PhoneId id = m_phones.All()[Pick(m_phones.All().size())].id;
          m_channel.Remove(id);
          Check(!m_phones.Find(id), "a phone that was taken off is still there");
        }
        else if (!m_phones.All().empty() && One(5))
          m_channel.SetLevel(m_phones.All()[Pick(m_phones.All().size())].id, static_cast<Level>(1 + Pick(4)));
        break;
      case 5:
        m_channel.Tell(One(2) ? "now" : "focus", static_cast<Level>(1 + Pick(4)), std::string(1 + Pick(300), '1'));
        m_channel.Flush(m_now);
        break;
      case 6:
        if (!m_carried.empty())
        {
          const size_t i = Pick(m_carried.size());
          Bytes given(One(4) ? Pick(One(3) ? 300000 : 70000) : 0, 7);
          m_channel.Done(m_carried[i], static_cast<Result>(Pick(7)), std::move(given),
                         One(2) ? CChannel::What::DATA : CChannel::What::PICTURE);
          m_carried.erase(m_carried.begin() + static_cast<long>(i));
        }
        break;
      case 7:
        if (One(300))
          m_channel.PorterGone();
        else if (One(3))
          Line();
        break;
      default:
        Act(m_fakes[Pick(m_fakes.size())]);
    }
    m_channel.Tick(m_now);
    const auto next = m_channel.NextTick(m_now);
    Check(!next || *next >= 0, "a time that is gone");
    Check(m_phones.All().size() == m_let, "a phone was let in without an answer, or went without a reason");
    Check(m_packets < 40, "one packet makes " + std::to_string(m_packets));
    m_packets = 0;
  }

  bool Enough() const { return m_orders > 200 && m_in > 20 && m_refused > 1000 && m_lines > 200; }
  void Print() const
  {
    std::printf("%ld orders reached Kodi, %ld phones were let in, %ld messages were refused, %ld lines of keys\n", m_orders, m_in,
                m_refused, m_lines);
  }

private:
  size_t Pick(size_t n) { return std::uniform_int_distribution<size_t>(0, n - 1)(m_random); }
  bool One(size_t of) { return Pick(of) == 0; }

  void Noise()
  {
    Bytes b(One(20) ? Pick(70000) : Pick(200));
    for (uint8_t& c : b)
      c = static_cast<uint8_t>(m_random());
    if (!b.empty() && One(2))
      b[0] = static_cast<uint8_t>(1 + Pick(4));
    if (b.size() > 5 && One(2))
      b[5] = static_cast<uint8_t>(1 + Pick(6));
    m_channel.FromPorter(b, m_now);
  }

  //! A line of a key for home automation: good, played back, changed, or of a key that was taken off
  void Line()
  {
    if (One(20))
    {
      ActionKey key;
      key.id = std::string(8, static_cast<char>('a' + Pick(12)));
      key.name = "a key";
      for (uint8_t& c : key.secret)
        c = static_cast<uint8_t>(m_random());
      for (const Action& action : ACTIONS)
        if (One(2))
          key.may.emplace_back(action.name);
      if (m_channel.AddKey(key))
        m_keys[key.id] = key;
      Check(m_phones.Keys().size() <= CPhones::MOST_KEYS, "too many keys");
    }
    if (m_keys.empty())
      return;
    const auto at = std::next(m_keys.begin(), static_cast<long>(Pick(m_keys.size())));
    if (One(60))
    {
      m_channel.RemoveKey(at->first);
      m_keys.erase(at);
      return;
    }
    const ActionKey& key = at->second;
    const std::string action(One(6) ? "moment-3" : ACTIONS[Pick(ACTIONS.size())].name);
    const int64_t when = One(8) ? m_time - 300 + static_cast<int64_t>(Pick(600)) : m_time;
    const std::string of = key.id + " " + std::to_string(when) + " w" + std::to_string(++m_word) + " " + action;
    Key mac{};
    CRYPTO::HmacSha256(key.secret, {AsView(of)}, mac);
    std::string line = of + " " + Hex(mac);
    const bool good = std::ranges::find(key.may, action) != key.may.end() && std::abs(when - m_time) <= 60;
    m_line = good ? static_cast<int>(FindAction(action)->op) : 0;
    Say(line);
    Check(!m_line, "a line that is good does nothing");
    m_line = 0;
    if (One(3))
      Say(line); // (again)
    if (One(3))
      line[Pick(line.size())] ^= static_cast<char>(1 << Pick(7));
    else
      line.resize(Pick(line.size()));
    Say(line);
    ++m_lines;
  }
  void Say(const std::string& line)
  {
    Bytes b{4};
    Put(b, ++m_exchange);
    b.insert(b.end(), line.begin(), line.end());
    m_channel.FromPorter(b, m_now);
  }

  uint32_t Packet(uint8_t kind, const Bytes& box)
  {
    Bytes b{kind};
    const uint32_t exchange = ++m_exchange;
    Put(b, exchange);
    b.insert(b.end(), box.begin(), box.end());
    m_old.push_back(b);
    if (m_old.size() > 64)
      m_old.erase(m_old.begin() + static_cast<long>(Pick(64)));
    if (One(4))
    {
      // changed, cut or longer before it, as whoever is in the middle can
      Bytes bad = One(2) ? b : m_old[Pick(m_old.size())];
      if (One(3) && bad.size() > 6)
        bad.resize(5 + Pick(bad.size() - 5));
      else if (One(3))
        bad.resize(bad.size() + 1 + Pick(100));
      else if (bad.size() > 5)
        bad[5 + Pick(bad.size() - 5)] ^= static_cast<uint8_t>(1 << Pick(8));
      m_channel.FromPorter(bad, m_now);
    }
    m_sent = exchange;
    m_channel.FromPorter(b, m_now);
    if (One(4)) // and played back
      m_channel.FromPorter(One(2) ? b : m_old[Pick(m_old.size())], m_now);
    return exchange;
  }

  Bytes Sealed(FakePhone& p, uint8_t type, const Bytes& message)
  {
    Bytes plain;
    Put(plain, static_cast<uint16_t>(message.size()));
    plain.insert(plain.end(), message.begin(), message.end());
    plain.resize((plain.size() + 63) / 64 * 64);
    Bytes box{type};
    box.insert(box.end(), p.sid.begin(), p.sid.end());
    const Bytes ad = box;
    p.n += One(10) ? Pick(5) : 0;
    Put(box, p.n);
    CRYPTO::Seal(p.keys->toResponder, p.n, ad, plain, box);
    ++p.n;
    return box;
  }

  void Act(FakePhone& p)
  {
    const Bytes none;
    if (p.step == 3 && !One(30))
    {
      if (One(6))
      {
        Packet(2, Sealed(p, 6, One(10) ? Bytes{1} : none));
        return;
      }
      Bytes message;
      if (One(8))
      {
        message.resize(Pick(100));
        for (uint8_t& c : message)
          c = static_cast<uint8_t>(m_random());
      }
      else
      {
        const Rule& rule = RULES[Pick(std::size(RULES))];
        message = {static_cast<uint8_t>(rule.op)};
        if (rule.arg == Arg::NUMBER)
          Put(message, static_cast<uint32_t>(Pick(120)));
        else if (rule.arg == Arg::WORDS)
          message.insert(message.end(), Pick(60), 'a');
        else if (rule.arg == Arg::NAMED)
        {
          const size_t size = One(10) ? Pick(90) : 1 + Pick(20);
          message.push_back(static_cast<uint8_t>(One(20) ? Pick(256) : size));
          message.insert(message.end(), size, 'n');
          message.insert(message.end(), Pick(60), 'a');
        }
        else if (rule.arg == Arg::PIECE)
        {
          // (mostly where the one before ended)
          Put(message, static_cast<uint32_t>(One(4) ? Pick(3u << 20) : One(3) ? 0 : p.uploaded));
          const size_t size = One(3) ? MOST_PIECE + Pick(2) : 1 + Pick(200);
          message.insert(message.end(), size, static_cast<uint8_t>(m_random()));
          if (const auto piece = ParseOrder(message))
            p.uploaded = static_cast<uint32_t>(piece->number) + static_cast<uint32_t>(piece->piece.size());
        }
      }
      if (const auto order = ParseOrder(message))
        ++m_given[{static_cast<int>(order->op), order->number, order->name + "/" + order->text}];
      Packet(1, Sealed(p, 5, message));
      // (it was carried out at once, or it never is)
      m_given.clear();
      return;
    }
    Bytes message;
    p.step = 0;
    if (p.in && !One(10))
    {
      const PhoneId id = IdOf(p.own.pub);
      Bytes prologue;
      for (const char c : std::string_view("hades-web 1"))
        prologue.push_back(static_cast<uint8_t>(c));
      prologue.insert(prologue.end(), id.begin(), id.end());
      p.handshake.emplace(CHandshake::Pattern::KK, true, prologue, p.own, &p.kodi, nullptr);
      p.handshake->Write({}, message);
      message.insert(message.begin(), id.begin(), id.end());
      message.insert(message.begin(), 1);
      p.step = 1;
    }
    else
    {
      const bool scanned = One(2);
      Key psk{};
      SecretKey(m_secret, psk);
      p.handshake.emplace(scanned ? CHandshake::Pattern::XXPSK0 : CHandshake::Pattern::XX, true, AsView("hades-web 1"), p.own,
                          nullptr, scanned ? &psk : nullptr);
      p.handshake->Write({}, message);
      message.insert(message.begin(), scanned ? 2 : 3);
      p.step = 2;
    }
    p.waits = m_exchange + 1;
    Packet(1, message);
  }

  void AnswerAtTv()
  {
    if (!m_asked)
      return;
    const auto level = One(3) ? std::nullopt : std::optional(static_cast<Level>(1 + Pick(4)));
    const uint64_t serial = One(5) ? m_asked->serial + 1 : m_asked->serial;
    const size_t before = m_phones.All().size();
    // (whose phone it is that asks is known here by its number of the exchange: the last that met Kodi)
    m_answering = true;
    m_channel.Answer(serial, level);
    m_answering = false;
    m_let = m_phones.All().size();
    Check(m_let <= before + (serial == m_asked->serial && level ? 1 : 0), "let in by an answer that is not one");
    m_in += m_let > before;
    for (FakePhone& p : m_fakes)
      p.in = m_phones.Find(IdOf(p.own.pub)) != nullptr;
    if (serial == m_asked->serial)
      m_asked.reset();
  }

  // IHost
  void ToPorter(Bytes&& b) override
  {
    ++m_packets;
    Check(b.size() >= 5 && b.size() <= CChannel::MOST_PACKET + 5 + 100, "a packet of " + std::to_string(b.size()));
    uint32_t exchange = 0;
    for (int i = 0; i < 4; ++i)
      exchange |= static_cast<uint32_t>(b[1 + i]) << (8 * i);
    if (b.size() == 7 && b[5] == 31)
      ++m_refused;
    for (FakePhone& p : m_fakes)
    {
      if (p.waits != exchange || !p.handshake || b[0] != 1 || b.size() < 5 + 17)
        continue;
      p.waits = 0;
      Bytes payload;
      if (b[5] == 17 && p.step == 1 && p.handshake->Read(View(b).subspan(22), payload) && (p.keys = p.handshake->Split()))
      {
        std::copy_n(b.begin() + 6, 16, p.sid.begin());
        p.n = 0;
        p.step = 3;
      }
      else if (b[5] == 18 && p.step == 2 && p.handshake->Read(View(b).subspan(22), payload))
      {
        std::copy_n(b.begin() + 6, 16, p.sid.begin());
        p.kodi = p.handshake->Remote();
        Bytes third{4};
        third.insert(third.end(), p.sid.begin(), p.sid.end());
        Bytes message;
        const Bytes name(1 + m_exchange % 40, 'n');
        p.handshake->Write(name, message);
        third.insert(third.end(), message.begin(), message.end());
        p.keys = p.handshake->Split();
        p.n = 0;
        p.step = 3;
        m_next.push_back({&p, third});
      }
      else
        p.step = 0;
      p.handshake.reset();
    }
  }
  void Carry(uint64_t ticket, Level level, const Order& order) override
  {
    ++m_orders;
    m_carried.push_back(ticket);
    Check(May(level, order.op), "an order that the permission does not allow");
    if (order.from == PhoneId{})
    {
      Check(m_line && static_cast<int>(order.op) == m_line, "a line that nobody gave, or twice");
      m_line = 0;
      return;
    }
    Check(order.File().size() <= FindRule(static_cast<uint8_t>(order.op))->takes, "a file with an order that takes none, or not that much");
    int& given = m_given[{static_cast<int>(order.op), order.number, order.name + "/" + order.text}];
    Check(given > 0, "an order that nobody gave, or twice");
    --given;
  }
  void Ask(const Candidate& c) override { m_asked = c; }
  void CandidateGone() override { m_asked.reset(); }
  void PhonesChanged() override
  {
    if (!m_answering && m_phones.All().size() < m_let) // (taken off, ended or left)
      m_let = m_phones.All().size();
    CPhones again;
    Check(again.Read(m_phones.Text()), "the phones are not read as they are written");
  }
  int64_t Time() override { return m_time; }
  int64_t Watching() override { return m_watching; }

public:
  //! What a phone does as soon as it has its answer
  void Follow()
  {
    std::vector<std::pair<FakePhone*, Bytes>> next;
    next.swap(m_next);
    for (auto& [p, box] : next)
    {
      Packet(1, box);
      Bytes nonce(33, 1);
      nonce[0] = 0xF0;
      Packet(1, Sealed(*p, 5, nonce));
      if (!One(5))
        Packet(2, Sealed(*p, 6, {}));
    }
  }

private:
  std::mt19937 m_random;
  CPhones m_phones;
  CChannel m_channel{*this, m_phones};
  std::array<FakePhone, 6> m_fakes;
  std::vector<std::pair<FakePhone*, Bytes>> m_next;
  std::vector<Bytes> m_old;
  std::map<std::tuple<int, int32_t, std::string>, int> m_given;
  std::vector<uint64_t> m_carried;
  std::optional<Candidate> m_asked;
  std::array<uint8_t, 16> m_secret{};
  uint32_t m_exchange{0}, m_sent{0};
  int64_t m_now{1000}, m_time{1768000000}, m_watching{0};
  size_t m_let{0};
  bool m_answering{false};
  int m_packets{0};
  std::map<std::string, ActionKey> m_keys;
  int m_line{0}; //!< the order that a line of a key is for
  long m_orders{0}, m_in{0}, m_refused{0}, m_lines{0}, m_word{0};
};

int main(int argc, char** argv)
{
  const long rounds = argc > 1 ? std::atol(argv[1]) : 0;
  CFuzz fuzz(argc > 2 ? static_cast<unsigned>(std::atol(argv[2])) : 1);
  for (long i = 0; i < rounds; ++i)
  {
    fuzz.Round();
    fuzz.Follow();
  }
  fuzz.Print();
  Check(fuzz.Enough(), "it did not get far enough to say anything");
  std::printf(g_failed ? "FAILED: %d failed of %ld checks\n" : "PASSED: %d failed of %ld checks\n", g_failed, g_checks);
  return g_failed != 0;
}
