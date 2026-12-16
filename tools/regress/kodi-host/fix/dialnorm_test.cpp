/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * dialnorm_test.cpp: the dialogue normalisation of passed-through DTS (DialnormOverride.h of the tree), on core
 * frames made here as ETSI TS 102 114 V1.6.1 5.4.2 lays them out. The gain is carried by VERNUM and DIALNORM
 * together (table 5-20: -DIALNORM dB with VERNUM 7, -(16 + DIALNORM) dB with VERNUM 6); with the setting on, every
 * core of VERNUM 6 or 7 whose gain is not 0 dB goes out as VERNUM 7 and DIALNORM 0, and nothing else of it changes:
 * every other bit of the frame, and a DTS-HD extension substream after it, byte for byte. The gain is read again by
 * the player information's own reader (AudioPresentation.h). Left as they come: a core with a header CRC, one whose
 * Rev2 auxiliary data chunk carries the dialogue normalisation, one of another VERNUM, and DTS in 14-bit or
 * little-endian words or without a core. Prints FAIL lines and "ALL PASSED: n of n" last.
 */
#include "cores/AudioEngine/Utils/DialnormOverride.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
using namespace KODI::AE;

int g_checks = 0, g_failed = 0;

void Need(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

struct Writer
{
  std::vector<uint8_t>& d;
  size_t pos = 0;
  void Put(unsigned int n, uint32_t v)
  {
    for (unsigned int i = 0; i < n; ++i, ++pos)
    {
      const uint8_t mask = static_cast<uint8_t>(0x80 >> (pos & 7));
      if ((v >> (n - 1 - i)) & 1)
        d[pos >> 3] |= mask;
      else
        d[pos >> 3] &= static_cast<uint8_t>(~mask);
    }
  }
};

struct Core
{
  unsigned int vernum = 7;
  unsigned int dialnorm = 0;
  bool cpf = false;
  bool rev2auxDialnorm = false;
  size_t bytes = 1006;
};

// a DTS core frame (16-bit big-endian words): the header of table 5-1, then data that is not a sync of anything
std::vector<uint8_t> MakeCore(const Core& c)
{
  std::vector<uint8_t> d(c.bytes);
  uint32_t seed = 0x2468ACE1u ^ (c.vernum << 8) ^ c.dialnorm;
  for (auto& b : d)
  {
    seed = seed * 1103515245u + 12345u;
    b = static_cast<uint8_t>(seed >> 16);
  }
  Writer w{d};
  w.Put(32, 0x7FFE8001); // SYNC
  w.Put(1, 1); // FTYPE: normal
  w.Put(5, 31); // SHORT
  w.Put(1, c.cpf); // CPF
  w.Put(7, 15); // NBLKS: 16 blocks of 32 samples
  w.Put(14, static_cast<uint32_t>(c.bytes - 1)); // FSIZE
  w.Put(6, 9); // AMODE: C, L, R, SL, SR
  w.Put(4, 13); // SFREQ: 48 kHz
  w.Put(5, 24); // RATE
  w.Put(1, 0); // FixedBit
  w.Put(1, 0); // DYNF
  w.Put(1, 0); // TIMEF
  w.Put(1, 0); // AUXF
  w.Put(1, 0); // HDCD
  w.Put(3, 0); // EXT_AUDIO_ID
  w.Put(1, 0); // EXT_AUDIO
  w.Put(1, 1); // ASPF
  w.Put(2, 1); // LFF
  w.Put(1, 0); // HFLAG
  if (c.cpf)
    w.Put(16, 0xA55A); // HCRC
  w.Put(1, 0); // FILTS
  w.Put(4, c.vernum); // VERNUM
  w.Put(2, 0); // CHIST
  w.Put(3, 6); // PCMR
  w.Put(1, 0); // SUMF
  w.Put(1, 0); // SUMS
  w.Put(4, c.dialnorm); // DIALNORM / UNSPEC
  // nothing after the header that reads as a Rev2 auxiliary data chunk
  for (size_t at = 16; at + 4 <= d.size(); at += 4)
    if (d[at] == 0x70 && d[at + 1] == 0x04 && d[at + 2] == 0xC0 && d[at + 3] == 0x70)
      d[at + 3] = 0x71;
  if (c.rev2auxDialnorm)
  {
    // a chunk of 8 bytes near the end (5.8.3): broadcast metadata with the dialogue normalisation, -20 dB
    const size_t at = ((d.size() - 4) & ~size_t{3}) - 16;
    Writer a{d, at * 8};
    a.Put(32, 0x7004C070);
    a.Put(7, 8 - 1); // nRev2AUXDataByteSize
    a.Put(1, 0); // bESMetaDataFlag
    a.Put(1, 1); // bBroadcastMetadataPresent
    a.Put(1, 0); // bDRCMetadataPresent
    a.Put(1, 1); // bDialnormMetadata
    a.Put(5, 0); // nByteAlign0
    a.Put(5, 20); // DIALNORM_rev2aux
  }
  return d;
}

// the bits of a core frame without HCRC that may change: VERNUM (89 to 92) and DIALNORM (100 to 103)
bool OnlyGainBitsDiffer(const std::vector<uint8_t>& before, const std::vector<uint8_t>& after)
{
  if (before.size() != after.size())
    return false;
  for (size_t i = 0; i < before.size(); ++i)
  {
    uint8_t mask = 0;
    if (i == 11)
      mask = 0x78;
    else if (i == 12)
      mask = 0x0F;
    if ((before[i] ^ after[i]) & ~mask)
      return false;
  }
  return true;
}

unsigned int Field(const std::vector<uint8_t>& d, size_t bit)
{
  return DIALNORM::DETAIL::ReadBits(d.data(), d.size(), bit, 4);
}

// the gain as the player information reads it
std::string GainOf(const std::vector<uint8_t>& d)
{
  size_t bytes = 0;
  const std::optional<int> g = PRESENTATION::DETAIL::ReadDTSCore(d.data(), d.size(), &bytes);
  return g ? std::to_string(*g) : "none";
}

std::string Name(const Core& c)
{
  return "VERNUM " + std::to_string(c.vernum) + " DIALNORM " + std::to_string(c.dialnorm) +
         (c.cpf ? " with HCRC" : "") + (c.rev2auxDialnorm ? " with Rev2AUX dialnorm" : "");
}
} // namespace

int main()
{
  // ---- VERNUM 6 and 7, every DIALNORM: 0 dB out, nothing else changed, the same again leaves it
  for (unsigned int vernum : {6u, 7u})
    for (unsigned int dialnorm = 0; dialnorm < 16; ++dialnorm)
    {
      const Core c{vernum, dialnorm};
      const int gain = static_cast<int>(dialnorm + (vernum == 6 ? 16 : 0));
      const std::vector<uint8_t> before = MakeCore(c);
      std::vector<uint8_t> frame = before;
      DIALNORM::CRewriter rewriter;
      const DIALNORM::SResult r = rewriter.Rewrite(frame.data(), frame.size());
      const bool gainRead = GainOf(before) == std::to_string(-gain);
      if (gain == 0)
      {
        Need(gainRead && r.codec == DIALNORM::Codec::DTS && r.skip == DIALNORM::Skip::NONE && !r.changed &&
                 r.attenuation == 0 && frame == before,
             Name(c) + ": already 0 dB, left byte for byte");
        continue;
      }
      Need(gainRead && r.codec == DIALNORM::Codec::DTS && r.skip == DIALNORM::Skip::NONE && r.changed &&
               r.syncframes == 1 && r.attenuation == gain && r.dtsVersion6 == (vernum == 6),
           Name(c) + ": rewritten, a gain of -" + std::to_string(gain) + " dB told");
      Need(Field(frame, DIALNORM::DETAIL::DTS_VERNUM_BIT) == 7 &&
               Field(frame, DIALNORM::DETAIL::DTS_DIALNORM_BIT) == 0 && GainOf(frame) == "0" &&
               OnlyGainBitsDiffer(before, frame),
           Name(c) + ": out as VERNUM 7 and DIALNORM 0 (0 dB to the player information's reader), every other bit "
                     "as it came");
      std::vector<uint8_t> again = frame;
      const DIALNORM::SResult r2 = rewriter.Rewrite(again.data(), again.size());
      Need(!r2.changed && r2.skip == DIALNORM::Skip::NONE && r2.attenuation == 0 && again == frame,
           Name(c) + ": rewritten again, nothing changes");
    }

  // ---- what the log says and what the player information is told is sent
  {
    std::vector<uint8_t> six = MakeCore({6, 4});
    DIALNORM::CStream stream;
    const std::optional<std::string> line = stream.Apply(six.data(), six.size());
    Need(line && line->find("gain -20 dB, sent as 0 dB") != std::string::npos &&
             line->find("encoder version 6") != std::string::npos && stream.Sent() == 0 &&
             stream.Rewritten() == 1,
         "VERNUM 6 DIALNORM 4: the log says -20 dB sent as 0 dB and the version, and 0 dB is told as sent: " +
             line.value_or("(no line)"));
    std::vector<uint8_t> seven = MakeCore({7, 4});
    DIALNORM::CStream other;
    const std::optional<std::string> line7 = other.Apply(seven.data(), seven.size());
    Need(line7 && line7->find("gain -4 dB, sent as 0 dB") != std::string::npos &&
             line7->find("version") == std::string::npos && other.Sent() == 0,
         "VERNUM 7 DIALNORM 4: the log says -4 dB sent as 0 dB, nothing of a version: " + line7.value_or("(no line)"));
  }

  // ---- left as they came
  for (const Core& c : {Core{6, 5, true}, Core{7, 5, true}})
  {
    const std::vector<uint8_t> before = MakeCore(c);
    std::vector<uint8_t> frame = before;
    const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
    Need(r.skip == DIALNORM::Skip::DTS_HEADER_CRC && !r.changed && frame == before,
         Name(c) + ": left as it came (a header CRC)");
  }
  for (const Core& c : {Core{6, 5, false, true}, Core{7, 5, false, true}})
  {
    const std::vector<uint8_t> before = MakeCore(c);
    std::vector<uint8_t> frame = before;
    const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
    Need(GainOf(before) == "-20" && r.skip == DIALNORM::Skip::DTS_REV2AUX && !r.changed && frame == before,
         Name(c) + ": left as it came (the Rev2 auxiliary data chunk's dialogue normalisation takes priority)");
  }
  for (unsigned int vernum : {0u, 5u, 8u, 15u})
  {
    const Core c{vernum, 9};
    const std::vector<uint8_t> before = MakeCore(c);
    std::vector<uint8_t> frame = before;
    const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
    Need(r.skip == DIALNORM::Skip::DTS_NO_DIALNORM && !r.changed && frame == before,
         Name(c) + ": left as it came (no gain in that VERNUM)");
  }

  // ---- DTS-HD: the core rewritten, the extension substream after it byte for byte
  {
    std::vector<uint8_t> core = MakeCore({6, 11});
    std::vector<uint8_t> frame = core;
    std::vector<uint8_t> exss(2048);
    for (size_t i = 0; i < exss.size(); ++i)
      exss[i] = static_cast<uint8_t>(i * 7 + 3);
    exss[0] = 0x64, exss[1] = 0x58, exss[2] = 0x20, exss[3] = 0x25;
    frame.insert(frame.end(), exss.begin(), exss.end());
    const std::vector<uint8_t> before = frame;
    const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
    Need(r.changed && r.attenuation == 27 &&
             std::equal(frame.begin() + core.size(), frame.end(), before.begin() + core.size()) &&
             OnlyGainBitsDiffer(std::vector<uint8_t>(before.begin(), before.begin() + core.size()),
                                std::vector<uint8_t>(frame.begin(), frame.begin() + core.size())),
         "DTS-HD of a VERNUM 6 core: the core at 0 dB, the extension substream byte for byte");
  }

  // ---- other forms of DTS: left as they came
  {
    struct Form
    {
      const char* name;
      uint8_t sync[4];
    };
    for (const Form& f : {Form{"14-bit big-endian", {0x1F, 0xFF, 0xE8, 0x00}},
                          Form{"16-bit little-endian", {0xFE, 0x7F, 0x01, 0x80}},
                          Form{"DTS-HD without a core", {0x64, 0x58, 0x20, 0x25}}})
    {
      std::vector<uint8_t> frame = MakeCore({6, 3});
      std::copy(f.sync, f.sync + 4, frame.begin());
      const std::vector<uint8_t> before = frame;
      const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
      Need(r.skip == DIALNORM::Skip::DTS_FORM && !r.changed && frame == before,
           std::string(f.name) + ": left as it came");
    }
  }

  if (g_failed)
    std::printf("NOT ALL PASSED: %d of %d failed\n", g_failed, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failed ? 1 : 0;
}
