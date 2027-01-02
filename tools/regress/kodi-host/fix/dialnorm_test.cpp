/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * dialnorm_test.cpp: the dialogue normalisation of passed-through sound at 0 dB (DialnormOverride.h of the tree).
 *
 * AC-3 and E-AC-3, on syncframes made here as ATSC A/52 lays them out, with CRCs computed here bit by bit: dialnorm
 * (and dialnorm2 of 1+1) goes out as 31 in every syncframe of the unit, its CRCs hold as a receiver checks them
 * (AC-3: the first 5/8 and the whole; E-AC-3: the whole, and a crc2 that is not the syncword), and every other bit is
 * as it came. Left as they come: a unit with a syncframe that fails its CRC, and Dolby Atmos in any of its
 * substreams, and from then on the rest of the stream.
 *
 * DTS, on core frames made here as ETSI TS 102 114 V1.6.1 5.4.2 lays them out. The gain is carried by VERNUM and DIALNORM
 * together (table 5-20: -DIALNORM dB with VERNUM 7, -(16 + DIALNORM) dB with VERNUM 6); with the setting on, every
 * core of VERNUM 6 or 7 whose gain is not 0 dB goes out as VERNUM 7 and DIALNORM 0, and nothing else of it changes:
 * every other bit of the frame, and a DTS-HD extension substream after it, byte for byte. The gain is read again by
 * the player information's own reader (AudioPresentation.h). Left as they come: a core with a header CRC, one whose
 * Rev2 auxiliary data chunk carries the dialogue normalisation, one of another VERNUM, and DTS in 14-bit or
 * little-endian words or without a core. Prints FAIL lines and "ALL PASSED: n of n" last.
 */
#include "cores/AudioEngine/Utils/DialnormOverride.h"
#include "cores/AudioEngine/Utils/EAC3Burst.h"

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

using Bytes = std::vector<uint8_t>;

// the remainder of data by x^16 + x^15 + x^2 + 1, one bit at a time (A/52 7.10.1)
uint16_t Crc(const uint8_t* data, size_t size, uint16_t crc = 0)
{
  for (size_t bit = 0; bit < size * 8; ++bit)
  {
    const bool in = (data[bit >> 3] >> (7 - (bit & 7))) & 1;
    crc = static_cast<uint16_t>((crc << 1) ^ ((in != (crc >> 15 != 0)) ? 0x8005 : 0));
  }
  return crc;
}

void PutWord(Bytes& d, size_t at, uint16_t word)
{
  d[at] = static_cast<uint8_t>(word >> 8);
  d[at + 1] = static_cast<uint8_t>(word);
}

// the word that, at the front of a stretch, makes its remainder 0
uint16_t FrontWord(const uint8_t* rest, size_t size)
{
  const uint16_t wanted = Crc(rest, size);
  uint16_t bits[16];
  for (int i = 0; i < 16; ++i)
  {
    const uint8_t zero[2] = {static_cast<uint8_t>(1 << i >> 8), static_cast<uint8_t>(1 << i)};
    bits[i] = Crc(zero, 2);
    for (size_t k = 0; k < size; ++k)
    {
      const uint8_t none = 0;
      bits[i] = Crc(&none, 1, bits[i]);
    }
  }
  for (uint32_t word = 0; word < 0x10000; ++word)
  {
    uint16_t sum = 0;
    for (int i = 0; i < 16; ++i)
      if (word >> i & 1)
        sum ^= bits[i];
    if (sum == wanted)
      return static_cast<uint16_t>(word);
  }
  return 0;
}

struct Dolby
{
  unsigned int dialnorm = 27;
  unsigned int acmod = 7; // 3/2; 0: 1+1
  unsigned int fscod = 0;
  unsigned int frmsizecod = 0; // AC-3
  size_t bytes = 128; // E-AC-3
  unsigned int strmtyp = 0;
  unsigned int numblkscod = 3;
  bool compr = false;
  bool typeA = false; // joint object coding
  int oamd = 0; // object audio metadata: 1, nothing said of its payload; 2, all that TS 103 420 table 56 says
};

Bytes Noise(size_t bytes, uint32_t seed)
{
  Bytes d(bytes);
  for (auto& b : d)
  {
    seed = seed * 1103515245u + 12345u;
    b = static_cast<uint8_t>(seed >> 16);
  }
  return d;
}

// where the fields are, for the comparison: the bits that may change
struct Unit
{
  Bytes d;
  Bytes mask;
};

void Allow(Unit& u, size_t bit, unsigned int n)
{
  Writer{u.mask, bit}.Put(n, 0xFFFFFFFFu >> (32 - n));
}

Unit MakeAC3(const Dolby& c)
{
  static constexpr unsigned int kbps[19] = {32,  40,  48,  56,  64,  80,  96,  112, 128, 160,
                                            192, 224, 256, 320, 384, 448, 512, 576, 640};
  // A/52 table 5.18: 1536 samples of that rate in 16-bit words
  const unsigned int rate = kbps[c.frmsizecod / 2];
  const size_t words = c.fscod == 0   ? 2 * rate
                       : c.fscod == 1 ? 96000 * rate / 44100 + (c.frmsizecod & 1)
                                      : 3 * rate;
  Unit u{Noise(words * 2, 77 + c.frmsizecod), Bytes(words * 2)};
  Writer w{u.d};
  w.Put(16, 0x0B77);
  Allow(u, w.pos, 16); // crc1
  w.Put(16, 0);
  w.Put(2, c.fscod);
  w.Put(6, c.frmsizecod);
  w.Put(5, 8); // bsid
  w.Put(3, 0); // bsmod
  w.Put(3, c.acmod);
  if ((c.acmod & 1) && c.acmod != 1)
    w.Put(2, 1); // cmixlev
  if (c.acmod & 4)
    w.Put(2, 1); // surmixlev
  if (c.acmod == 2)
    w.Put(2, 2); // dsurmod
  w.Put(1, 1); // lfeon
  for (int program = 0; program < (c.acmod ? 1 : 2); ++program)
  {
    Allow(u, w.pos, 5);
    w.Put(5, program ? 20 : c.dialnorm);
    w.Put(1, c.compr);
    if (c.compr)
      w.Put(8, 0x5A);
    w.Put(1, c.compr); // langcode
    if (c.compr)
      w.Put(8, 0xFF);
    w.Put(1, c.compr); // audprodie
    if (c.compr)
      w.Put(7, 0x2A);
  }
  const size_t first = (words / 2 + words / 8) * 2;
  PutWord(u.d, 2, FrontWord(u.d.data() + 4, first - 4));
  PutWord(u.d, words * 2 - 2, Crc(u.d.data() + 2, words * 2 - 4));
  return u;
}

void SealEAC3(Bytes& d)
{
  PutWord(d, d.size() - 2, Crc(d.data() + 2, d.size() - 4));
}

Unit MakeEAC3(const Dolby& c)
{
  Unit u{Noise(c.bytes, 99 + c.dialnorm), Bytes(c.bytes)};
  Writer w{u.d};
  w.Put(16, 0x0B77);
  w.Put(2, c.strmtyp);
  w.Put(3, 0); // substreamid
  w.Put(11, static_cast<uint32_t>(c.bytes / 2 - 1));
  w.Put(2, c.fscod);
  w.Put(2, c.numblkscod);
  w.Put(3, c.acmod);
  w.Put(1, 1); // lfeon
  w.Put(5, 16); // bsid
  for (int program = 0; program < (c.acmod ? 1 : 2); ++program)
  {
    Allow(u, w.pos, 5);
    w.Put(5, program ? 20 : c.dialnorm);
    w.Put(1, c.compr);
    if (c.compr)
      w.Put(8, 0x5A);
  }
  if (c.strmtyp == 1)
  {
    w.Put(1, 1); // chanmape: the back pair
    w.Put(16, 0x0200);
  }
  w.Put(1, 0); // mixmdate
  w.Put(1, 0); // infomdate
  if (c.strmtyp == 0 && c.numblkscod != 3)
    w.Put(1, 1); // convsync
  w.Put(1, c.typeA); // addbsie
  if (c.typeA)
  {
    w.Put(6, 1); // addbsil: 2 bytes
    w.Put(7, 0);
    w.Put(1, 1); // flag_ec3_extension_type_a
    w.Put(8, 16); // complexity_index_type_a
  }
  if (c.oamd)
  {
    // an EMDF container at an odd bit, with object audio metadata of 16 objects and an LFE bed
    w.pos = 60 * 8 + 3;
    w.Put(16, 0x5838);
    const size_t length = c.oamd == 2 ? 10 : 8;
    w.Put(16, static_cast<unsigned int>(length));
    const size_t start = w.pos;
    w.Put(5, 0); // version, key_id
    w.Put(5, 11); // payload: OAMD
    if (c.oamd == 2)
    {
      w.Put(2, 0); // no offset or duration
      w.Put(4, 8); // group 0
      w.Put(9, 0x1A5); // codec data, whatever it is
      w.Put(2, 1); // not to be discarded, of this frame
      w.Put(9, 0); // no duplicate, priority 0, no processing
    }
    else
    {
      w.Put(4, 0); // no offset, duration, group or codec data
      w.Put(1, 1); // discard_unknown_payload
    }
    w.Put(9, 2 << 1); // 2 bytes
    w.Put(2, 0); // its version
    w.Put(5, 15); // 16 objects
    w.Put(2, 3); // only dynamic ones, and an LFE bed
    w.Put(7, 0);
    w.Put(5, 0); // the last payload
    w.Put(2, 1); // protection
    w.Put(static_cast<unsigned int>(start + length * 8 - w.pos), 0);
  }
  Allow(u, (c.bytes - 2) * 8 - 1, 17); // crcrsv and crc2
  SealEAC3(u.d);
  return u;
}

Unit Join(const Unit& a, const Unit& b)
{
  Unit u = a;
  u.d.insert(u.d.end(), b.d.begin(), b.d.end());
  u.mask.insert(u.mask.end(), b.mask.begin(), b.mask.end());
  return u;
}

// what a receiver checks and reads of the syncframe of size bytes at d: its CRCs, and -31 dB
bool Reads0dB(const uint8_t* d, size_t size, const Dolby& c, bool eac3)
{
  if (Crc(d + 2, size - 2) != 0 || (d[size - 2] == 0x0B && d[size - 1] == 0x77 && eac3))
    return false;
  if (!eac3 && Crc(d + 2, (size / 2 / 2 + size / 2 / 8) * 2 - 2) != 0)
    return false;
  const Bytes frame(d, d + size);
  size_t at = 45;
  if (!eac3)
    at = 51 + 1 + ((c.acmod & 1) && c.acmod != 1 ? 2 : 0) + (c.acmod & 4 ? 2 : 0) + (c.acmod == 2 ? 2 : 0);
  const auto read = [&](size_t bit) { return DIALNORM::DETAIL::ReadBits(frame.data(), size, bit, 5); };
  if (read(at) != 31)
    return false;
  if (c.acmod)
    return true;
  const size_t extra = eac3 ? (c.compr ? 9 : 1) : (c.compr ? 26 : 3);
  return read(at + 5 + extra) == 31;
}

bool OnlyMaskDiffers(const Unit& before, const Bytes& after)
{
  if (before.d.size() != after.size())
    return false;
  for (size_t i = 0; i < after.size(); ++i)
    if ((before.d[i] ^ after[i]) & ~before.mask[i])
      return false;
  return true;
}

void DolbyFrames()
{
  // ---- AC-3: every size of the three rates, every arrangement of channels, with and without what is optional
  {
    int wrong = 0;
    std::string first;
    for (unsigned int fscod = 0; fscod < 3; ++fscod)
      for (unsigned int size = 0; size < 38; ++size)
        for (bool compr : {false, true})
        {
          Dolby c;
          c.fscod = fscod;
          c.frmsizecod = size;
          c.compr = compr;
          c.acmod = size % 8;
          c.dialnorm = 1 + size % 30;
          const Unit before = MakeAC3(c);
          Bytes frame = before.d;
          const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
          if (r.codec != DIALNORM::Codec::AC3 || !r.changed || r.syncframes != 1 ||
              r.attenuation != 31 - static_cast<int>(c.dialnorm) || !OnlyMaskDiffers(before, frame) ||
              !Reads0dB(frame.data(), frame.size(), c, false))
          {
            ++wrong;
            if (first.empty())
              first = " (fscod " + std::to_string(fscod) + ", frmsizecod " + std::to_string(size) + ")";
          }
        }
    Need(wrong == 0, "AC-3 at 0 dB with valid CRCs and nothing else changed, 228 frames: " + std::to_string(wrong) +
                         " wrong" + first);
  }
  // ---- E-AC-3: the same, in frames of 1, 2, 3 and 6 blocks
  {
    int wrong = 0;
    for (unsigned int acmod = 0; acmod < 8; ++acmod)
      for (unsigned int blocks = 0; blocks < 4; ++blocks)
        for (bool compr : {false, true})
        {
          Dolby c;
          c.acmod = acmod;
          c.numblkscod = blocks;
          c.compr = compr;
          c.dialnorm = 5 + acmod;
          const Unit before = MakeEAC3(c);
          Bytes frame = before.d;
          const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
          wrong += r.codec != DIALNORM::Codec::EAC3 || !r.changed || r.syncframes != 1 ||
                   r.attenuation != 26 - static_cast<int>(acmod) || !OnlyMaskDiffers(before, frame) ||
                   !Reads0dB(frame.data(), frame.size(), c, true);
        }
    Need(wrong == 0, "E-AC-3 at 0 dB with a valid CRC and nothing else changed, 64 frames: " + std::to_string(wrong) +
                         " wrong");
  }
  // ---- a crc2 that would be the syncword: crcrsv flipped with it, as an encoder does
  {
    Dolby c;
    c.dialnorm = 31;
    Unit before = MakeEAC3(c);
    const size_t n = before.d.size();
    const uint16_t front = Crc(before.d.data() + 2, n - 6);
    for (uint32_t word = 0; word < 0x10000; ++word)
    {
      PutWord(before.d, n - 4, static_cast<uint16_t>(word));
      if (Crc(before.d.data() + n - 4, 2, front) == 0x0B77)
        break;
    }
    Writer{before.d, 45}.Put(5, 27);
    SealEAC3(before.d);
    Bytes frame = before.d;
    const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
    Need(r.changed && Reads0dB(frame.data(), n, c, true) && OnlyMaskDiffers(before, frame) &&
             (frame[n - 3] ^ before.d[n - 3]) == 1,
         "E-AC-3 whose new crc2 would be the syncword: crcrsv flipped, the CRC holds");
  }
  // ---- 7.1: the independent substream (E-AC-3, or the AC-3 of a Blu-ray) and its dependent one, both at 0 dB
  Dolby dependent;
  dependent.strmtyp = 1;
  dependent.acmod = 6;
  dependent.dialnorm = 24;
  for (bool ac3 : {false, true})
  {
    Dolby c;
    c.frmsizecod = 30;
    const Unit front = ac3 ? MakeAC3(c) : MakeEAC3(c);
    const Unit before = Join(front, MakeEAC3(dependent));
    Bytes frame = before.d;
    const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
    const size_t at = front.d.size();
    Need(r.codec == DIALNORM::Codec::EAC3 && r.changed && r.syncframes == 2 && r.attenuation == 4 &&
             OnlyMaskDiffers(before, frame) && Reads0dB(frame.data(), at, c, !ac3) &&
             Reads0dB(frame.data() + at, frame.size() - at, dependent, true),
         std::string(ac3 ? "AC-3" : "E-AC-3") + " with a dependent substream (7.1): both at 0 dB");
  }
  // ---- already at -31 dB, and the reserved code
  for (unsigned int code : {31u, 0u})
  {
    Dolby c;
    c.dialnorm = code;
    const Unit before = MakeEAC3(c);
    Bytes frame = before.d;
    const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
    Need(r.attenuation == 0 && r.skip == DIALNORM::Skip::NONE && r.changed == (code == 0) &&
             r.reservedCode == (code == 0) && Reads0dB(frame.data(), frame.size(), c, true) &&
             (code == 0 || frame == before.d),
         "E-AC-3 of dialnorm code " + std::to_string(code) + ": no attenuation");
  }
  // ---- left as they came: a syncframe that fails its CRC, alone or behind a good one
  for (bool second : {false, true})
  {
    Unit before = Join(MakeEAC3({}), MakeEAC3(dependent));
    before.d[second ? 200 : 100] ^= 0x10;
    Bytes frame = before.d;
    const DIALNORM::SResult r = DIALNORM::CRewriter().Rewrite(frame.data(), frame.size());
    Need(r.skip == DIALNORM::Skip::BAD_CRC && !r.changed && frame == before.d,
         std::string("E-AC-3 with a CRC that fails in its ") + (second ? "dependent" : "independent") +
             " substream: left as it came");
  }
  // ---- Dolby Atmos: told by the flag or by the metadata, in either substream; then the rest of the stream is left
  for (int form = 0; form < 6; ++form)
  {
    Dolby c, d = dependent;
    ((form & 1) ? d : c).typeA = form < 2;
    ((form & 1) ? d : c).oamd = form / 2;
    const Unit plain = Join(MakeEAC3({}), MakeEAC3(dependent));
    const Unit objects = Join(MakeEAC3(c), MakeEAC3(d));
    const std::string name = std::string("E-AC-3 with objects told by ") + (form < 2   ? "the flag"
                                                                            : form < 4 ? "the metadata"
                                                                                       : "the metadata, with codec data,") +
                             " of its " + ((form & 1) ? "dependent" : "independent") + " substream: ";
    PRESENTATION::CReader reader;
    reader.Reset(PRESENTATION::Codec::EAC3);
    reader.Feed(objects.d.data(), objects.d.size());
    Need(form < 2 ? !reader.Get().objects
                  : reader.Get().objects == PRESENTATION::Objects{{0, 1, 0}, 15},
         name + "the player information says 15 objects and an LFE");
    DIALNORM::CStream stream;
    Bytes frame = plain.d;
    stream.Apply(frame.data(), frame.size());
    Need(stream.Rewritten() == 1 && stream.Sent() == -31 && frame != plain.d, name + "at 0 dB before them");
    frame = objects.d;
    const std::optional<std::string> line = stream.Apply(frame.data(), frame.size());
    Need(frame == objects.d && !stream.Sent() && line && line->find("Dolby Atmos") != std::string::npos,
         name + "left as it came, and the log says it");
    frame = plain.d;
    Need(!stream.Apply(frame.data(), frame.size()) && frame == plain.d && !stream.Sent(),
         name + "a frame without them after it is left too, and the volume stays");
    stream.Reset();
    frame = plain.d;
    stream.Apply(frame.data(), frame.size());
    Need(stream.Rewritten() == 1 && frame != plain.d, name + "another stream is at 0 dB again");
  }
}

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
  DolbyFrames();

  for (unsigned int count : {2u, 3u, 6u})
  {
    using Burst = ::AE::CEAC3Burst;
    Burst burst;
    DIALNORM::CStream stream;
    auto feed = [&](unsigned int level, bool starts) {
      Dolby settings;
      settings.numblkscod = count == 2 ? 2 : count == 3 ? 1 : 0;
      settings.dialnorm = level;
      Bytes frame = MakeEAC3(settings).d;
      stream.Apply(frame.data(), frame.size());
      return burst.Add(frame.data(), frame.size(), count, std::nullopt, 32.0 / count,
                       starts, stream.LastChange());
    };
    for (unsigned int first : {25u, 27u, 31u})
    {
      burst.Reset();
      Need(feed(20, false) == Burst::Result::BEFORE_SET, "keep a candidate before the first set");
      for (unsigned int frame = 0; frame < count; ++frame)
        Need(feed(frame ? 27 : first, frame == 0) ==
                 (frame + 1 == count ? Burst::Result::BURST : Burst::Result::PART),
             "only the frames of the set contribute");
      Need(burst.Size() == 128 * count &&
               (first == 27 ? burst.Change() == DialnormChange{-27, -31} : !burst.Change()),
           "report only a uniform change, ignoring the abandoned candidate");
    }
  }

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
