// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: Dolby Vision through a DisplayPort to HDMI converter or a passive dual-mode adaptor
// (issue #57). DV_CONVERTER of DVConverter.h: what Automatic, On and Off offer for each verdict of the
// kernel (DVBRIDGE_DV_CONVERTER) and each result of the user's test, what the log and the skins are told,
// who the converter is (DVBRIDGE_DV_CONVERTER_ID, linux-9830, with the capabilities of its DPCD since
// linux-9887: read, said in words, and two converters that say the same of themselves told apart), the
// tests that are
// kept (one per converter, display and form, at most KEPT_LIMIT, the file read and written), when the test may
// start and what counts as a Yes. Low-Latency through a converter (3.1): a question of its own, which neither a list nor
// a test of Standard answers. DV_DUAL_MODE of DVDualMode.h: a DisplayPort connector of amdgpu, which
// has both properties since linux-9831, offered through either way in, and why not where neither is there.
// Build: g++ -std=c++20 -Wall -Wextra -Wshadow -fsanitize=address,undefined -I <tree>/xbmc/windowing/gbm/drm
//        dvconverter_test.cpp
// Nothing of DRM: the values are those the kernel writes (drm_dvbridge_pcon.h of linux-9830).
#include "DVConverter.h"
#include "DVDualMode.h"

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace C = KODI::WINDOWING::GBM::DV_CONVERTER;
namespace D = KODI::WINDOWING::GBM::DV_DUAL_MODE;

static int checks = 0;
static int failures = 0;

static void Check(const std::string& what, bool ok)
{
  ++checks;
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what.c_str());
  if (!ok)
    ++failures;
}

static bool Has(std::string_view text, std::string_view part)
{
  return text.find(part) != std::string_view::npos;
}

static std::string Str(const char* s)
{
  return s ? s : "(null)";
}

// the verdicts of DVBRIDGE_DV_CONVERTER
static const std::optional<uint64_t> NO_PROPERTY;
static const std::optional<uint64_t> NONE{0}, UNLISTED{1}, LISTED{2}, FORCED{3}, UNKNOWN{7};

// a converter on the board, as linux-9887 gives it: format 2, a branch device of the HDMI type, DPCD 1.4,
// OUI 00-1C-F8, "PS186", hardware 2.1, firmware 3.7, the port an HDMI one in the firmware's tables; the
// receiver capabilities of the port (HBR3, four lanes, a downstream port of the HDMI type with detailed
// capabilities, one port) and the four bytes of that port
static std::vector<uint8_t> Blob()
{
  return {0x02, 0x01, 0x14, 0x00, 0x1c, 0xf8, 'P', 'S', '1', '8', '6', 0x00, 0x21, 0x03, 0x07, 0x01,
          0x14, 0x1e, 0xc4, 0x81, 0x01, 0x15, 0x01, 0x81, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
          0x0b, 0x78, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
}
static const std::string BLOB_KEY = "020114001cf850533138360021030701"
                                    "141ec4810115018100000000000000"
                                    "0b780200000000000000000000000000";
static const std::string DISPLAY = "0123456789abcdef";
constexpr auto LL = C::Form::LOW_LATENCY;

static void TestDecide()
{
  // where it does not apply: an HDMI connector, a kernel without the property
  for (const auto use : {C::Use::AUTO, C::Use::ON, C::Use::OFF})
  {
    const auto hdmi = C::Decide(use, false, LISTED, C::Tested::WORKS);
    Check("an HDMI connector: the policy does not apply", !hdmi.applies && !hdmi.offered);
    const auto old = C::Decide(use, true, NO_PROPERTY, C::Tested::WORKS);
    Check("a kernel without DVBRIDGE_DV_CONVERTER: the policy does not apply", !old.applies && !old.offered);
  }
  // no converter that the kernel takes, or a value this Kodi does not know: never, whatever was tested
  for (const auto& v : {NONE, UNKNOWN})
    for (const auto use : {C::Use::AUTO, C::Use::ON})
    {
      const auto o = C::Decide(use, true, v, C::Tested::WORKS);
      Check("verdict " + std::to_string(*v) + ", use " + std::to_string(static_cast<int>(use)) +
                ": not offered, code converter",
            o.applies && !o.offered && Str(o.code) == "converter" && Has(o.reason, "no DisplayPort to HDMI"));
    }
  // Off: never, also a listed or a tested converter
  for (const auto& v : {UNLISTED, LISTED, FORCED})
  {
    const auto o = C::Decide(C::Use::OFF, true, v, C::Tested::WORKS);
    Check("Off, verdict " + std::to_string(*v) + ": not offered, code converteroff",
          o.applies && !o.offered && Str(o.code) == "converteroff" && Has(o.reason, "System > Dolby Vision"));
  }
  // Automatic: listed and forced yes; unlisted only when its test said Yes
  for (const auto t : {C::Tested::NONE, C::Tested::WORKS, C::Tested::FAILS})
  {
    Check("Automatic, listed: offered (test " + std::to_string(static_cast<int>(t)) + ")",
          C::Decide(C::Use::AUTO, true, LISTED, t).offered);
    Check("Automatic, forced: offered (test " + std::to_string(static_cast<int>(t)) + ")",
          C::Decide(C::Use::AUTO, true, FORCED, t).offered);
    Check("On, unlisted: offered (test " + std::to_string(static_cast<int>(t)) + ")",
          C::Decide(C::Use::ON, true, UNLISTED, t).offered);
  }
  const auto untested = C::Decide(C::Use::AUTO, true, UNLISTED, C::Tested::NONE);
  Check("Automatic, unlisted, untested: not offered, code converterunlisted, the test named",
        untested.applies && !untested.offered && Str(untested.code) == "converterunlisted" &&
            Has(untested.reason, "\"Test Dolby Vision through this converter\""));
  const auto untested2 = C::Decide(C::Use::AUTO, true, UNLISTED);
  Check("Automatic, unlisted, no test given: not offered", untested2.applies && !untested2.offered);
  const auto tested = C::Decide(C::Use::AUTO, true, UNLISTED, C::Tested::WORKS);
  Check("Automatic, unlisted, its test said Yes: offered", tested.applies && tested.offered &&
                                                              Str(tested.code).empty());
  const auto failed = C::Decide(C::Use::AUTO, true, UNLISTED, C::Tested::FAILS);
  Check("Automatic, unlisted, its test did not say Yes: not offered, the reason says so",
        failed.applies && !failed.offered && Str(failed.code) == "converterunlisted" &&
            Has(failed.reason, "was not confirmed"));
  Check("the setting: 0 Automatic, 1 On, 2 Off, anything else Automatic",
        C::UseOf(0) == C::Use::AUTO && C::UseOf(1) == C::Use::ON && C::UseOf(2) == C::Use::OFF &&
            C::UseOf(5) == C::Use::AUTO && C::UseOf(-1) == C::Use::AUTO);
}

// (3.1) Low-Latency through a converter: the setting as for Standard, but on Automatic only what a test of
// Low-Latency itself confirmed
static void TestLowLatency()
{
  for (const auto use : {C::Use::AUTO, C::Use::ON, C::Use::OFF})
    for (const auto& v : {NO_PROPERTY, NONE, UNLISTED, LISTED, FORCED, UNKNOWN})
      for (const auto t : {C::Tested::NONE, C::Tested::WORKS, C::Tested::FAILS})
      {
        const std::string what = "Low-Latency, use " + std::to_string(static_cast<int>(use)) + ", verdict " +
                                 (v ? std::to_string(*v) : "-") + ", test " + std::to_string(static_cast<int>(t));
        const auto o = C::Decide(use, true, v, t, LL), standard = C::Decide(use, true, v, t);
        const bool one = v == UNLISTED || v == LISTED;
        const bool expected = use != C::Use::OFF && (v == FORCED || (one && (use == C::Use::ON || t == C::Tested::WORKS)));
        Check(what + ": offered " + std::to_string(expected), o.offered == expected && o.applies == standard.applies);
        Check(what + ": never where Standard would not be with that test", !o.offered || standard.offered);
        Check(what + ": a reason where not, and none where it is",
              !o.applies ? Str(o.code).empty()
              : o.offered ? Str(o.code).empty() && Str(o.reason).empty()
              : use == C::Use::OFF ? Str(o.code) == "converteroff"
              : v == NONE || v == UNKNOWN ? Str(o.code) == "converter"
                                   : Str(o.code) == "converterunlisted" && Has(o.reason, "Low-Latency") &&
                                         Has(o.reason, "Dolby Vision through this converter"));
        Check(what + ": the reason says a test that was not confirmed",
              Str(o.code) != "converterunlisted" || Has(o.reason, "was not confirmed") == (t == C::Tested::FAILS));
        const std::string way = C::Way(use, v, t, LL);
        // (taken as verified by a parameter, it says so whatever the setting; it is asked where it goes)
        Check(what + ": the way told where it goes, and nothing where it does not",
              v == FORCED ? !way.empty() : way.empty() == !o.offered);
        Check(what + ": the way says that the test is what it goes by, or that nobody confirmed it",
              !o.offered || v == FORCED ||
                  (Has(way, "its test of Low-Latency with this display was confirmed") == (t == C::Tested::WORKS) &&
                   Has(way, "nobody has confirmed Low-Latency") == (t != C::Tested::WORKS)));
        Check(what + ": of a list, not a word", !Has(way, "list") && !Has(way, "seen working"));
        const std::string text = C::UseText(v, t, LL);
        Check(what + ": the word for the skins", text == (v == FORCED ? "forced"
                                                          : !one     ? ""
                                                          : t == C::Tested::WORKS ? "tested"
                                                          : t == C::Tested::FAILS ? "failed"
                                                                                  : "untested"));
      }
  Check("Low-Latency: an HDMI connector: the policy does not apply",
        !C::Decide(C::Use::AUTO, false, LISTED, C::Tested::NONE, LL).applies);
  // ... and what is sent through one
  Check("Low-Latency: plain RGB through every converter that the kernel takes",
        C::LowLatencyAsRgb(UNLISTED) && C::LowLatencyAsRgb(LISTED) && C::LowLatencyAsRgb(FORCED));
  Check("Low-Latency: its bytes without one",
        !C::LowLatencyAsRgb(NO_PROPERTY) && !C::LowLatencyAsRgb(NONE) && !C::LowLatencyAsRgb(UNKNOWN));

  // the tests: each form has its own, in memory and in the file
  const auto key = C::IdentityOf(Blob()).key;
  auto kept = C::Remember({}, {key, DISPLAY, true, 10});
  Check("kept: a Yes in Standard says nothing of Low-Latency",
        C::Recall(kept, key, DISPLAY) == C::Tested::WORKS && C::Recall(kept, key, DISPLAY, LL) == C::Tested::NONE);
  kept = C::Remember(kept, {key, DISPLAY, false, 11, LL});
  Check("kept: a No in Low-Latency leaves the Yes in Standard",
        kept.size() == 2 && C::Recall(kept, key, DISPLAY) == C::Tested::WORKS &&
            C::Recall(kept, key, DISPLAY, LL) == C::Tested::FAILS);
  const std::string text = C::WriteKept(kept);
  Check("kept: the file, with its own words for Low-Latency",
        text == key + " " + DISPLAY + " works 10\n" + key + " " + DISPLAY + " ll-fails 11\n");
  kept = C::Remember(C::ReadKept(text), {key, DISPLAY, true, 12, LL});
  Check("kept: read back, and the later test of Low-Latency in the place of the one before",
        C::WriteKept(kept) == key + " " + DISPLAY + " works 10\n" + key + " " + DISPLAY + " ll-works 12\n" &&
            C::Recall(kept, key, DISPLAY, LL) == C::Tested::WORKS);
  kept = C::Remember(kept, {key, DISPLAY, false, 13});
  Check("kept: a No in Standard leaves the Yes in Low-Latency",
        C::Recall(kept, key, DISPLAY) == C::Tested::FAILS && C::Recall(kept, key, DISPLAY, LL) == C::Tested::WORKS);
  for (const char* wrong : {"ll-", "ll-maybe", "LL-works", "ll-ll-works", "ll_works"})
    Check(std::string("kept: \"") + wrong + "\" is no answer",
          C::ReadKept(key + " " + DISPLAY + " " + wrong + " 5\n").empty());
}

static void TestWayAndUseText()
{
  Check("Way: listed", Has(C::Way(C::Use::AUTO, LISTED), "one that it was seen working through"));
  Check("Way: forced names both parameters",
        Has(C::Way(C::Use::AUTO, FORCED), "i915.dv_pcon=1, amdgpu.dvbridge_pcon=1 or nvidia-drm.dvbridge_pcon=1"));
  Check("Way: unlisted, On (or its test running)",
        Has(C::Way(C::Use::ON, UNLISTED), "the setting is On, or its test is running"));
  Check("Way: unlisted, Automatic, tested",
        Has(C::Way(C::Use::AUTO, UNLISTED, C::Tested::WORKS), "its test with this display was confirmed"));
  Check("Way: unlisted, Automatic, untested or failed: nothing (not offered)",
        C::Way(C::Use::AUTO, UNLISTED).empty() && C::Way(C::Use::AUTO, UNLISTED, C::Tested::FAILS).empty());
  Check("Way: no property, no converter, an unknown value: nothing",
        C::Way(C::Use::ON, NO_PROPERTY).empty() && C::Way(C::Use::ON, NONE).empty() &&
            C::Way(C::Use::ON, UNKNOWN).empty());

  Check("UseText: no property, none, unknown: empty",
        C::UseText(NO_PROPERTY, C::Tested::WORKS).empty() && C::UseText(NONE, C::Tested::WORKS).empty() &&
            C::UseText(UNKNOWN, C::Tested::WORKS).empty());
  Check("UseText: listed", C::UseText(LISTED, C::Tested::FAILS) == "listed");
  Check("UseText: forced", C::UseText(FORCED, C::Tested::NONE) == "forced");
  Check("UseText: unlisted, untested", C::UseText(UNLISTED, C::Tested::NONE) == "untested");
  Check("UseText: unlisted, tested", C::UseText(UNLISTED, C::Tested::WORKS) == "tested");
  Check("UseText: unlisted, failed", C::UseText(UNLISTED, C::Tested::FAILS) == "failed");
}

static void TestIdentity()
{
  const auto id = C::IdentityOf(Blob());
  Check("IdentityOf: a converter on the board", id.valid && id.where == 1 && id.onBoard);
  Check("IdentityOf: DPCD, OUI, device, revisions",
        id.dpcdRevision == 0x14 && id.oui[0] == 0x00 && id.oui[1] == 0x1c && id.oui[2] == 0xf8 &&
            id.device[0] == 'P' && id.device[4] == '6' && id.device[5] == 0 && id.hardware == 0x21 &&
            id.firmwareMajor == 3 && id.firmwareMinor == 7);
  Check("IdentityOf: the key is the 47 bytes in lower-case hexadecimal (" + id.key + ")",
        id.key == BLOB_KEY && C::IsLowerHex(id.key, 94));
  // the capabilities: two converters that say the same of themselves are two where they declare other
  // things, and the same bytes are the same converter
  auto caps = Blob();
  caps[17] = 0x14; // HBR2, not HBR3
  const auto otherCaps = C::IdentityOf(caps);
  Check("IdentityOf: other receiver capabilities, another key, the same words",
        otherCaps.valid && otherCaps.key != id.key && C::Describe(otherCaps) == C::Describe(id));
  caps = Blob();
  caps[32] = 0x3c; // another TMDS clock in the detailed capabilities of the port
  const auto otherPort = C::IdentityOf(caps);
  Check("IdentityOf: other capabilities of the port, another key", otherPort.valid && otherPort.key != id.key);
  Check("IdentityOf: the same bytes, the same key", C::IdentityOf(Blob()).key == id.key);
  Check("Describe: on the board",
        C::Describe(id) == "PS186 (OUI 00-1C-F8, hardware 2.1, firmware 3.7, DPCD 1.4, on the board)");

  auto b = Blob();
  b[15] = 0x00;
  Check("Describe: in an adapter, a hub or a dock",
        Has(C::Describe(C::IdentityOf(b)), ", in an adapter, a hub or a dock)"));
  b[15] = 0xfe;
  Check("IdentityOf: only bit 0 of the flags says on the board", !C::IdentityOf(b).onBoard);
  b = Blob();
  b[1] = 2;
  Check("Describe: not declared by the port", Has(C::Describe(C::IdentityOf(b)), ", not declared by the port)"));
  b[1] = 3;
  Check("Describe: the LSPCON of the board", Has(C::Describe(C::IdentityOf(b)), ", the LSPCON of the board)"));

  b = Blob();
  for (size_t i = 6; i < 12; ++i)
    b[i] = 0;
  Check("Describe: no name", C::Describe(C::IdentityOf(b)).rfind("no name (OUI", 0) == 0);
  b = Blob();
  b[7] = 0x07;
  b[9] = 0xc3;
  Check("Describe: what is not printable is '?'", C::Describe(C::IdentityOf(b)).rfind("P?1?6 (", 0) == 0);
  b = Blob();
  b[11] = 'X';
  Check("Describe: six characters without a zero", C::Describe(C::IdentityOf(b)).rfind("PS186X (", 0) == 0);
  b = Blob();
  b[8] = 0;
  Check("Describe: the name ends at the first zero",
        C::Describe(C::IdentityOf(b)).rfind("PS (OUI", 0) == 0);
  b = Blob();
  b[12] = 0xa0;
  b[2] = 0x12;
  Check("Describe: hardware a.0, DPCD 1.2",
        Has(C::Describe(C::IdentityOf(b)), "hardware 10.0, firmware 3.7, DPCD 1.2,"));

  // what is not of this format: nothing
  std::vector<std::pair<std::string, std::vector<uint8_t>>> bad;
  bad.push_back({"empty", {}});
  b = Blob();
  b.pop_back();
  bad.push_back({"46 bytes", b});
  b = Blob();
  b.push_back(0);
  bad.push_back({"48 bytes", b});
  // the first format: 16 bytes, without the capabilities; nothing is kept or found by it
  b = Blob();
  b.resize(16);
  b[0] = 1;
  bad.push_back({"the first format, 16 bytes", b});
  for (const uint8_t format : {0, 1, 3, 0xff})
  {
    b = Blob();
    b[0] = format;
    bad.push_back({"format " + std::to_string(format), b});
  }
  for (const uint8_t where : {0, 4, 0xff})
  {
    b = Blob();
    b[1] = where;
    bad.push_back({"where " + std::to_string(where), b});
  }
  for (const auto& [what, x] : bad)
  {
    const auto i = C::IdentityOf(x);
    Check("IdentityOf: " + what + ": not valid, no key, no words", !i.valid && i.key.empty() && C::Describe(i).empty());
  }
}

static C::Kept K(int converter, int display, bool works, int64_t when)
{
  char key[2 * C::ID_SIZE + 1], disp[17];
  std::snprintf(key, sizeof(key), "%0*x", static_cast<int>(2 * C::ID_SIZE), static_cast<unsigned int>(converter));
  std::snprintf(disp, sizeof(disp), "%016x", static_cast<unsigned int>(display));
  return {key, disp, works, when};
}

static void TestKept()
{
  // what the guided test keeps is found by the identity with its capabilities: the same converter
  // again, its answer; one that says the same of itself but declares other capabilities, none
  {
    auto b = Blob();
    b[17] = 0x14;
    const auto other = C::IdentityOf(b);
    const auto file = C::ReadKept(C::WriteKept(C::Remember({}, {C::IdentityOf(Blob()).key, DISPLAY, true, 1765432100})));
    Check("Recall: the same converter again, through the file: its test",
          file.size() == 1 && C::Recall(file, C::IdentityOf(Blob()).key, DISPLAY) == C::Tested::WORKS);
    Check("Recall: another converter that says the same of itself: not tested",
          other.valid && C::Recall(file, other.key, DISPLAY) == C::Tested::NONE);
  }

  std::vector<C::Kept> kept;
  kept = C::Remember(kept, K(1, 1, false, 100));
  kept = C::Remember(kept, K(2, 1, true, 101));
  kept = C::Remember(kept, K(1, 1, true, 102));
  Check("Remember: the same converter and display once, the latest last",
        kept.size() == 2 && kept[1].key == K(1, 1, true, 0).key && kept[1].works && kept[1].when == 102 &&
            kept[0].key == K(2, 1, true, 0).key);
  kept = C::Remember(kept, K(1, 2, false, 103));
  Check("Remember: another display is another test", kept.size() == 3);
  Check("Recall: converter 1 with display 1 works",
        C::Recall(kept, K(1, 1, true, 0).key, K(1, 1, true, 0).display) == C::Tested::WORKS);
  Check("Recall: converter 1 with display 2 fails",
        C::Recall(kept, K(1, 2, true, 0).key, K(1, 2, true, 0).display) == C::Tested::FAILS);
  Check("Recall: converter 2 with display 2: not tested",
        C::Recall(kept, K(2, 2, true, 0).key, K(2, 2, true, 0).display) == C::Tested::NONE);
  Check("Recall: nothing that says who: not tested",
        C::Recall(kept, "", K(1, 1, true, 0).display) == C::Tested::NONE &&
            C::Recall(kept, K(1, 1, true, 0).key, "") == C::Tested::NONE);
  // a list that someone else made, with the same pair twice: the latest of it
  const std::vector<C::Kept> twice = {K(5, 5, true, 1), K(5, 5, false, 2)};
  Check("Recall: the latest of the same pair", C::Recall(twice, K(5, 5, true, 0).key,
                                                         K(5, 5, true, 0).display) == C::Tested::FAILS);
  const std::vector<C::Kept> empty = {{"", "", true, 1}};
  Check("Recall: an empty key or display is never found", C::Recall(empty, "", "") == C::Tested::NONE);

  // the limit: the oldest go
  std::vector<C::Kept> many;
  for (int i = 0; i < 40; ++i)
    many = C::Remember(many, K(i, 7, true, i));
  Check("Remember: at most KEPT_LIMIT (" + std::to_string(C::KEPT_LIMIT) + ")",
        C::KEPT_LIMIT == 32 && many.size() == C::KEPT_LIMIT);
  Check("Remember: the oldest are the ones that went",
        many.front().when == 8 && many.back().when == 39 &&
            C::Recall(many, K(7, 7, true, 0).key, K(7, 7, true, 0).display) == C::Tested::NONE &&
            C::Recall(many, K(8, 7, true, 0).key, K(8, 7, true, 0).display) == C::Tested::WORKS);
  many = C::Remember(many, K(8, 7, false, 99));
  Check("Remember: a test again of a kept pair does not drop another",
        many.size() == C::KEPT_LIMIT && many.front().when == 9 && many.back().when == 99);

  // the file
  const std::string text = C::WriteKept(kept);
  Check("WriteKept: one line each, \"<key> <display> works|fails <when>\"",
        text == K(2, 1, true, 0).key + " " + K(2, 1, true, 0).display + " works 101\n" + K(1, 1, true, 0).key + " " +
                    K(1, 1, true, 0).display + " works 102\n" + K(1, 2, true, 0).key + " " +
                    K(1, 2, true, 0).display + " fails 103\n");
  const auto back = C::ReadKept(text);
  bool same = back.size() == kept.size();
  for (size_t i = 0; same && i < back.size(); ++i)
    same = back[i].key == kept[i].key && back[i].display == kept[i].display && back[i].works == kept[i].works &&
           back[i].when == kept[i].when;
  Check("ReadKept: what WriteKept wrote, the same", same);
  Check("ReadKept: an empty file, nothing", C::ReadKept("").empty() && C::ReadKept("\n\n").empty());

  const std::string good = K(3, 3, true, 0).key + " " + K(3, 3, true, 0).display + " works 1765432100";
  const std::string k = K(4, 4, true, 0).key, d = K(4, 4, true, 0).display;
  std::string upper = k;
  upper[31] = 'A';
  upper[30] = 'B';
  const std::vector<std::string> wrong = {
      upper + " " + d + " works 5",           // upper-case hexadecimal
      k.substr(1) + " " + d + " works 5",     // a key too short
      k.substr(0, 32) + " " + d + " works 5", // a key of the first format (16 bytes)
      k + "0 " + d + " works 5",              // a key too long
      k + " " + d.substr(1) + " works 5",     // a display too short
      k + " " + d + " maybe 5",               // neither works nor fails
      k + " " + d + " Works 5",               // nor in another case
      k + " " + d + " works 5x",              // a time that is not a number
      k + " " + d + " works -5",              // nor a negative one
      k + " " + d + " works",                 // no time
      k + " " + d + " works ",                // an empty time
      k + " " + d + " works 5 more",          // a field more
      k + "  " + d + " works 5",              // two spaces
      k + " " + d + " works 1234567890123456789", // a time of 19 digits
      k + " " + d + " works 5\r",             // the end of a line of another system
  };
  for (size_t i = 0; i < wrong.size(); ++i)
  {
    const auto r = C::ReadKept(good + "\n" + wrong[i] + "\n" + good);
    Check("ReadKept: a line of another form is left out (" + std::to_string(i) + ")",
          r.size() == 1 && r[0].key == K(3, 3, true, 0).key && r[0].when == 1765432100 && r[0].works);
  }
  const auto last = C::ReadKept(good + "\n" + k + " " + d + " fails 7");
  Check("ReadKept: a last line without its end is read",
        last.size() == 2 && last[1].key == k && last[1].display == d && !last[1].works && last[1].when == 7);
  const auto dup = C::ReadKept(k + " " + d + " works 1\n" + good + "\n" + k + " " + d + " fails 2\n");
  Check("ReadKept: the same pair twice, the later one", dup.size() == 2 && dup[1].key == k && !dup[1].works &&
                                                            dup[1].when == 2 && dup[0].key == K(3, 3, true, 0).key);
  std::string big;
  for (int i = 0; i < 50; ++i)
    big += K(i, 9, i % 2 == 0, 1000 + i).key + " " + K(i, 9, true, 0).display + (i % 2 ? " fails " : " works ") +
           std::to_string(1000 + i) + "\n";
  const auto capped = C::ReadKept(big);
  Check("ReadKept: a longer file, the latest KEPT_LIMIT",
        capped.size() == C::KEPT_LIMIT && capped.front().when == 1018 && capped.back().when == 1049 &&
            !capped.back().works && capped[capped.size() - 2].works);
}

static void TestStartAndAnswer()
{
  const auto id = C::IdentityOf(Blob());
  const C::Identity none;
  Check("TestRefused: no property", Str(C::TestRefused(NO_PROPERTY, id, true, true, false, false, false)) == "noconverter");
  Check("TestRefused: no converter", Str(C::TestRefused(NONE, id, true, true, false, false, false)) == "noconverter");
  Check("TestRefused: an unknown verdict", Str(C::TestRefused(UNKNOWN, id, true, true, false, false, false)) == "noconverter");
  Check("TestRefused: nothing says who the converter is",
        Str(C::TestRefused(UNLISTED, none, true, true, false, false, false)) == "noconverter");
  Check("TestRefused: no EDID", Str(C::TestRefused(UNLISTED, id, false, true, false, false, false)) == "nodisplay");
  Check("TestRefused: a display without Dolby Vision, whatever the setting of Low-Latency",
        Str(C::TestRefused(UNLISTED, id, true, false, false, false, false)) == "nodv" &&
            Str(C::TestRefused(UNLISTED, id, true, false, false, true, false)) == "nodv");
  Check("TestRefused: a display of Low-Latency only: with it off, it says to turn it on; with it on, it starts",
        Str(C::TestRefused(UNLISTED, id, true, false, true, false, false)) == "lloff" &&
            Str(C::TestRefused(UNLISTED, id, true, false, true, true, false)).empty() &&
            Str(C::TestRefused(UNLISTED, id, true, false, true, true, true)) == "playing");
  Check("TestRefused: a display that takes Standard: the setting of Low-Latency does not count",
        Str(C::TestRefused(UNLISTED, id, true, true, false, false, false)).empty() &&
            Str(C::TestRefused(UNLISTED, id, true, true, false, true, false)).empty());
  Check("TestRefused: something plays", Str(C::TestRefused(UNLISTED, id, true, true, false, false, true)) == "playing");
  Check("TestRefused: the order: converter, display, Dolby Vision, playing",
        Str(C::TestRefused(NONE, none, false, false, true, false, true)) == "noconverter" &&
            Str(C::TestRefused(UNLISTED, id, false, false, true, false, true)) == "nodisplay" &&
            Str(C::TestRefused(UNLISTED, id, true, false, false, false, true)) == "nodv" &&
            Str(C::TestRefused(UNLISTED, id, true, false, true, false, true)) == "lloff");
  for (const auto& v : {UNLISTED, LISTED, FORCED})
    Check("TestRefused: verdict " + std::to_string(*v) + ", all there: it starts",
          Str(C::TestRefused(v, id, true, true, false, false, false)).empty());
  for (int m = 0; m < 8; ++m)
  {
    const bool native = m & 1, yes = m & 2, canceled = m & 4;
    Check("TestConfirmed: native " + std::to_string(native) + ", yes " + std::to_string(yes) + ", canceled " +
              std::to_string(canceled),
          C::TestConfirmed(native, yes, canceled) == (native && yes && !canceled));
  }
}

// amdgpu's DisplayPort connector since linux-9831: both policies, as OutputHandover.cpp joins them
struct Result
{
  bool offered;
  std::string code;
  std::string reason;
};
static Result Amdgpu(C::Use use,
                  const std::optional<uint64_t>& verdict,
                  C::Tested tested,
                  const std::optional<uint64_t>& adaptor)
{
  const auto c = C::Decide(use, true, verdict, tested);
  const auto a = D::Decide(true, adaptor);
  if (D::KernelOffered(c.applies, c.offered, a))
    return {true, "", ""};
  const auto why = D::WhyNotOffered(c.applies, c.code, c.reason, verdict && *verdict != 0, a);
  return {false, Str(why.code), Str(why.reason)};
}

static void TestDualMode()
{
  const auto hdmi = D::Decide(true, 1), none = D::Decide(true, 0), other = D::Decide(true, 2),
             unknown = D::Decide(true, 5), notDp = D::Decide(false, 1), old = D::Decide(true, std::nullopt);
  Check("DV_DUAL_MODE::Decide: an HDMI adaptor is offered", hdmi.applies && hdmi.offered && !hdmi.other);
  Check("DV_DUAL_MODE::Decide: none, not offered", none.applies && !none.offered && !none.other);
  Check("DV_DUAL_MODE::Decide: another adaptor, not offered, other",
        other.applies && !other.offered && other.other);
  Check("DV_DUAL_MODE::Decide: an unknown value is none", unknown.applies && !unknown.offered && !unknown.other);
  Check("DV_DUAL_MODE::Decide: not DisplayPort, or no property: does not apply",
        !notDp.applies && !old.applies && !notDp.other && !old.other);

  // KernelOffered
  const D::Offer no;
  Check("KernelOffered: neither policy (HDMI, or a kernel without them): yes", D::KernelOffered(false, false, no));
  Check("KernelOffered: i915, converter offered", D::KernelOffered(true, true, no));
  Check("KernelOffered: i915, converter not offered", !D::KernelOffered(true, false, no));
  Check("KernelOffered: amdgpu before linux-9831, an HDMI adaptor", D::KernelOffered(false, false, hdmi));
  Check("KernelOffered: amdgpu before linux-9831, no adaptor", !D::KernelOffered(false, false, none));
  Check("KernelOffered: amdgpu, an HDMI adaptor and no converter", D::KernelOffered(true, false, hdmi));
  Check("KernelOffered: amdgpu, a converter offered and no adaptor", D::KernelOffered(true, true, none));
  Check("KernelOffered: amdgpu, neither", !D::KernelOffered(true, false, none) &&
                                              !D::KernelOffered(true, false, other));

  // amdgpu end to end
  Check("amdgpu: a DP++ HDMI adaptor, no converter: offered, also with converters Off",
        Amdgpu(C::Use::AUTO, NONE, C::Tested::NONE, 1).offered &&
            Amdgpu(C::Use::OFF, NONE, C::Tested::NONE, 1).offered);
  Check("amdgpu: a listed converter: offered", Amdgpu(C::Use::AUTO, LISTED, C::Tested::NONE, 0).offered);
  const auto untested = Amdgpu(C::Use::AUTO, UNLISTED, C::Tested::NONE, 0);
  Check("amdgpu: an unlisted converter, untested: not offered, the converter's reason",
        !untested.offered && untested.code == "converterunlisted");
  Check("amdgpu: an unlisted converter, tested: offered", Amdgpu(C::Use::AUTO, UNLISTED, C::Tested::WORKS, 0).offered);
  const auto off = Amdgpu(C::Use::OFF, LISTED, C::Tested::NONE, 0);
  Check("amdgpu: a converter, Off: the converter's reason", !off.offered && off.code == "converteroff");
  const auto neither = Amdgpu(C::Use::AUTO, NONE, C::Tested::NONE, 0);
  Check("amdgpu: neither adaptor nor converter: one reason that names both",
        !neither.offered && neither.code == "converter" &&
            Has(neither.reason, "neither a passive dual-mode (DP++) adaptor that says it is an HDMI one nor a "
                                "DisplayPort to HDMI converter"));
  const auto dvi = Amdgpu(C::Use::AUTO, NONE, C::Tested::NONE, 2);
  Check("amdgpu: another adaptor (DVI, or no HDMI signature): the adaptor's reason",
        !dvi.offered && dvi.code == "converter" && Has(dvi.reason, "does not identify itself as an HDMI one"));
  const auto offNone = Amdgpu(C::Use::OFF, NONE, C::Tested::NONE, 0);
  Check("amdgpu: Off and nothing behind the port: the reason that names both",
        !offNone.offered && Has(offNone.reason, "neither a passive dual-mode"));

  // WhyNotOffered alone
  const auto i915 = D::WhyNotOffered(true, "converterunlisted", "R", false, no);
  Check("WhyNotOffered: i915: the converter's", Str(i915.code) == "converterunlisted" && Str(i915.reason) == "R");
  const auto adaptorOnly = D::WhyNotOffered(false, "", "", false, none);
  Check("WhyNotOffered: amdgpu before linux-9831: the adaptor's",
        Str(adaptorOnly.code) == "converter" && Has(Str(adaptorOnly.reason), "no passive dual-mode (DP++) adaptor"));
  const auto nothing = D::WhyNotOffered(false, "x", "y", true, no);
  Check("WhyNotOffered: neither policy: nothing", Str(nothing.code).empty() && Str(nothing.reason).empty());
}

// The HDMI 1.4b signalling and HDR over the tunnel through a converter (Behind(),
// HdrTunnelThrough()): the kernel refuses both through every converter but HDR over the tunnel
// through the LSPCON of the board, and Kodi does not ask for them there
static void TestSignalsThrough()
{
  Check("Behind: no property: no converter", !C::Behind(NO_PROPERTY));
  Check("Behind: none: no converter", !C::Behind(NONE));
  Check("Behind: unlisted, listed and taken as verified: a converter",
        C::Behind(UNLISTED) && C::Behind(LISTED) && C::Behind(FORCED));
  Check("Behind: a value the enum does not have: no converter", !C::Behind(UNKNOWN));

  int reads = 0;
  const auto identityOf = [&reads](std::vector<uint8_t> blob)
  {
    return [&reads, blob]
    {
      ++reads;
      return C::IdentityOf(blob);
    };
  };
  auto lspcon = Blob();
  lspcon[1] = 3;
  auto hidden = Blob();
  hidden[1] = 2;
  Check("HDR over the tunnel: no property, none: asked for, the identity not read",
        C::HdrTunnelThrough(NO_PROPERTY, identityOf(Blob())) &&
            C::HdrTunnelThrough(NONE, identityOf(Blob())) && reads == 0);
  Check("HDR over the tunnel: a converter that the port declares (listed): not asked for",
        !C::HdrTunnelThrough(LISTED, identityOf(Blob())) && reads == 1);
  Check("HDR over the tunnel: a converter that the port does not declare: not asked for",
        !C::HdrTunnelThrough(FORCED, identityOf(hidden)));
  Check("HDR over the tunnel: the LSPCON of the board, unlisted or taken as verified: asked for",
        C::HdrTunnelThrough(UNLISTED, identityOf(lspcon)) &&
            C::HdrTunnelThrough(FORCED, identityOf(lspcon)));
  auto unread = lspcon;
  unread[0] = 1; // the first format
  Check("HDR over the tunnel: an identity of another format: not asked for",
        !C::HdrTunnelThrough(UNLISTED, identityOf(unread)));
  Check("HDR over the tunnel: no identity at all: not asked for",
        !C::HdrTunnelThrough(LISTED, identityOf({})));
}

int main()
{
  TestDecide();
  TestLowLatency();
  TestWayAndUseText();
  TestIdentity();
  TestKept();
  TestStartAndAnswer();
  TestDualMode();
  TestSignalsThrough();
  if (failures)
    std::printf("FAILED: %d of %d checks\n", failures, checks);
  else
    std::printf("ALL PASSED: %d checks\n", checks);
  return failures ? 1 : 0;
}
