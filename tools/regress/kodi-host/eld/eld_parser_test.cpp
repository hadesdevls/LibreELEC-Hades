/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
// eld_parser_test.cpp: CAEELDParser::Parse() (cores/AudioEngine/Utils/AEELDParser.cpp of the tree, built with
// AddressSanitizer and UndefinedBehaviorSanitizer) reads nothing past the length of the ELD that it is given:
//  - well-formed ELDs (version 2 and 31, HDMI and DisplayPort, names of 0 to 16 bytes, with spaces at the end and
//    bytes above 127, every kind of descriptor) give what they gave before this change (WANT: the output of the
//    parser before it, for these same ELDs);
//  - each of them cut at every length, in a buffer of exactly that size: nothing below 20 bytes, no name that does
//    not fit, no descriptors that do not all fit;
//  - a name length field above 16 and more descriptors than the ELD holds: left out, nothing read past it.
// A read past the buffer stops the test (AddressSanitizer). "print" prints what the parser gives for each ELD.
#include "cores/AudioEngine/Utils/AEDeviceInfo.h"
#include "cores/AudioEngine/Utils/AEELDParser.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace
{
int g_checks = 0;
int g_failed = 0;

void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

using Sad = std::array<uint8_t, 3>;

std::vector<uint8_t> MakeEld(unsigned int version, const std::string& monitor, bool dp, uint8_t speakers,
                             uint16_t maker, uint16_t product, const std::vector<Sad>& sads)
{
  std::vector<uint8_t> e(20, 0);
  e[0] = static_cast<uint8_t>(version << 3);
  e[2] = static_cast<uint8_t>((16 + monitor.size() + 3 * sads.size() + 3) / 4);
  e[4] = static_cast<uint8_t>((3 << 5) | (monitor.size() & 0x1F));
  e[5] = static_cast<uint8_t>((sads.size() << 4) | ((dp ? 1 : 0) << 2));
  e[6] = 0;
  e[7] = speakers;
  for (int i = 0; i < 8; ++i)
    e[8 + i] = static_cast<uint8_t>(0x10 + i);
  e[16] = static_cast<uint8_t>(maker >> 8);
  e[17] = static_cast<uint8_t>(maker & 0xFF);
  e[18] = static_cast<uint8_t>(product & 0xFF);
  e[19] = static_cast<uint8_t>(product >> 8);
  e.insert(e.end(), monitor.begin(), monitor.end());
  for (const Sad& s : sads)
    e.insert(e.end(), s.begin(), s.end());
  return e;
}

// a text of the ELD with each byte outside printable ASCII written as <hex>
std::string Printable(const std::string& text)
{
  std::string s;
  for (unsigned char c : text)
  {
    if (c >= 0x20 && c < 0x7F && c != '<' && c != '"' && c != '\\')
      s += static_cast<char>(c);
    else
    {
      char hex[8];
      std::snprintf(hex, sizeof(hex), "<%02x>", c);
      s += hex;
    }
  }
  return s;
}

std::string Describe(const CAEDeviceInfo& i)
{
  std::string s = "type=" + std::to_string(static_cast<int>(i.m_deviceType)) + " name='" +
                  Printable(i.m_displayNameExtra) + "' channels='" + static_cast<std::string>(i.m_channels) +
                  "' formats=";
  for (AEDataFormat f : i.m_dataFormats)
    s += std::to_string(static_cast<int>(f)) + ",";
  s += " pcm=" + std::to_string(i.m_maxPcmChannels) + " ac3=" + std::to_string(i.m_maxAc3Channels) +
       " eac3=" + std::to_string(i.m_maxEac3Channels) + " bits=" + std::to_string(i.m_maxPcmBits) +
       " rates=" + std::to_string(i.m_maxPcmRates) + " id=" + std::to_string(i.m_displayIdentity.maker) + "/" +
       std::to_string(i.m_displayIdentity.product) + "/'" + Printable(i.m_displayIdentity.model) + "'";
  return s;
}

// what Parse() gives for the first n bytes of an ELD, in a buffer of exactly n bytes
std::string ParseCut(const std::vector<uint8_t>& eld, size_t n)
{
  std::unique_ptr<uint8_t[]> buffer(new uint8_t[n]);
  if (n)
    std::memcpy(buffer.get(), eld.data(), n);
  CAEDeviceInfo info;
  info.m_deviceType = AE_DEVTYPE_PCM;
  CAEELDParser::Parse(buffer.get(), n, info);
  return Describe(info);
}

struct Sample
{
  const char* name;
  std::vector<uint8_t> eld;
  size_t nameLength;
  size_t sads;
};

const Sad LPCM8{0x0F, 0x7F, 0x07}, LPCM2{0x09, 0x07, 0x07}, AC3{0x15, 0x07, 0x50}, EAC3{0x57, 0x06, 0x00},
    MLP{0x67, 0x54, 0x00}, DTS{0x3D, 0x07, 0xC0}, DTSHD{0x5F, 0x7E, 0x01}, AAC{0x35, 0x07, 0x28}, ATRAC{0x45, 0x07, 0x00};

std::vector<Sample> Samples()
{
  return {
      {"tv", MakeEld(2, "LG TV SSCR2", false, 0x7F, 0x1E6D, 0xC0C0, {LPCM8, AC3, EAC3, MLP, DTS, DTSHD}), 11, 6},
      {"soundbar", MakeEld(2, "TCL BAR", false, 0x4F, 0x5079, 0x0101, {LPCM8, EAC3, MLP, DTSHD, LPCM2}), 7, 5},
      {"dp-16", MakeEld(2, "DELL U2720Q     ", true, 0x01, 0x10AC, 0xA0F1, {LPCM2}), 16, 1},
      {"high-bytes", MakeEld(2, std::string("Caf\xe9 \xa0TV  ", 10), false, 0x03, 0x4C2D, 0x0F00, {LPCM2, AC3}), 10, 2},
      {"partial-no-name", MakeEld(31, "", false, 0x01, 0x04D9, 0x0001, {}), 0, 0},
      {"other-formats", MakeEld(2, "AVR", false, 0x0B, 0x3E8B, 0x1234, {AAC, ATRAC, LPCM2, DTS}), 3, 4},
      {"fifteen-sads", MakeEld(2, "Many", false, 0x7F, 0x1E6D, 0x0002,
                               {LPCM8, AC3, EAC3, MLP, DTS, DTSHD, AAC, ATRAC, LPCM2, LPCM8, AC3, EAC3, MLP, DTS, DTSHD}),
       4, 15},
  };
}

// what the parser before this change gave for each sample, whole (made with "print" against it)
const char* const WANT[] = {
#include "eld_parser_want.inc"
};
} // namespace

int main(int argc, char** argv)
{
  const std::vector<Sample> samples = Samples();
  if (argc > 1 && std::strcmp(argv[1], "print") == 0)
  {
    for (const Sample& s : samples)
      std::printf("\"%s\",\n", ParseCut(s.eld, s.eld.size()).c_str());
    return 0;
  }
  Check(sizeof(WANT) / sizeof(WANT[0]) == samples.size(), "a result of before for each ELD");
  const std::string nothing = ParseCut(samples[0].eld, 0);
  for (size_t k = 0; k < samples.size() && k < sizeof(WANT) / sizeof(WANT[0]); ++k)
  {
    const Sample& s = samples[k];
    const std::string whole = ParseCut(s.eld, s.eld.size());
    Check(whole == WANT[k], std::string(s.name) + ", whole: as before (" + whole + ")");
    for (size_t n = 0; n < s.eld.size(); ++n)
    {
      const std::string cut = ParseCut(s.eld, n);
      const std::string at = std::string(s.name) + " cut at " + std::to_string(n) + ": ";
      if (n < 20)
      {
        Check(cut == nothing, at + "nothing read (" + cut + ")");
        continue;
      }
      const bool nameFits = 20 + s.nameLength <= n;
      const bool sadsFit = 20 + s.nameLength + 3 * s.sads <= n;
      Check(nameFits || cut.find(" on ") == std::string::npos, at + "no name that does not fit (" + cut + ")");
      Check(sadsFit || cut.find("formats= ") != std::string::npos, at + "no descriptors that do not fit (" + cut + ")");
      if (sadsFit)
        Check(cut == whole, at + "all of it fits: as whole (" + cut + ")");
    }
  }
  // a name length above 16 (the field has 5 bits), in an ELD that has those bytes: no name, no descriptors
  std::vector<uint8_t> e = MakeEld(2, std::string(31, 'N'), false, 0x01, 0x1E6D, 0x0003, {LPCM2});
  e[4] = static_cast<uint8_t>((3 << 5) | 31);
  std::string got = ParseCut(e, e.size());
  Check(got.find(" on ") == std::string::npos && got.find("formats= ") != std::string::npos,
        "a name length of 31: no name, no descriptors (" + got + ")");
  for (size_t n = 20; n < e.size(); ++n)
    ParseCut(e, n);
  // fifteen descriptors declared, two there: none read
  e = MakeEld(2, "TV", false, 0x01, 0x1E6D, 0x0004, {LPCM8, AC3});
  e[5] = static_cast<uint8_t>((15 << 4) | (e[5] & 0x0F));
  got = ParseCut(e, e.size());
  Check(got.find("formats= ") != std::string::npos && got.find("TV on HDMI") != std::string::npos,
        "fifteen descriptors declared, two there: the name, no descriptors (" + got + ")");
  // an ELD of another version: nothing read
  e = MakeEld(3, "TV", false, 0x01, 0x1E6D, 0x0005, {LPCM8});
  Check(ParseCut(e, e.size()) == nothing, "version 3: nothing read");
  if (g_failed == 0)
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  else
    std::printf("FAILED: %d of %d\n", g_failed, g_checks);
  return g_failed == 0 ? 0 : 1;
}
