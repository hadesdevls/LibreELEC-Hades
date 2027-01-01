// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test: which pictures before the target of a seek are left undecoded
// (xbmc/cores/VideoPlayer/DVDCodecs/Video/SparePicture.h). With the real header, packets of H.264 and HEVC in both
// framings, the parameter sets in the header of the file or in the stream, of every unit type and temporal sub-layer:
// only one that no other picture is made from. -DOLD_RULE: any of a "sub-layer non-reference" type, as FFmpeg takes
// them: must fail. And in the source (KODI_TREE): the decoder leaves out only those, and only when it is asked.
// (Measured beside this with FFmpeg 9.1 on real files: up to half of the pictures before the target, a third less time,
// and the pictures from the target on the same to the bit.)
#include "SparePicture.h"

#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <string>
#include <vector>

namespace
{
int g_checks = 0, g_failures = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok && ++g_failures <= 20)
    std::printf("FAIL: %s\n", what.c_str());
}

using Bytes = std::vector<uint8_t>;

Bytes Hevc(int type, int subLayer, int layer = 0, int subLayers = 0)
{
  return {static_cast<uint8_t>(type << 1 | layer >> 5), static_cast<uint8_t>((layer & 31) << 3 | (subLayer + 1)),
          static_cast<uint8_t>(subLayers ? (subLayers - 1) << 1 | 1 : 0x80), 0x55};
}
Bytes Avc(int type, int ref) { return {static_cast<uint8_t>(ref << 5 | type), 0x88, 0x84}; }

Bytes Packet(int lengthSize, std::initializer_list<Bytes> units)
{
  Bytes packet;
  for (const Bytes& unit : units)
  {
    if (lengthSize)
      for (int i = lengthSize - 1; i >= 0; --i)
        packet.push_back(static_cast<uint8_t>(i > 1 ? 0 : unit.size() >> 8 * i));
    else
      packet.insert(packet.end(), {0, 0, 0, 1});
    packet.insert(packet.end(), unit.begin(), unit.end());
  }
  return packet;
}

Bytes Hvcc(int lengthSize, std::initializer_list<Bytes> units)
{
  Bytes record(23, 0);
  record[0] = 1;
  record[21] = static_cast<uint8_t>(0xc | (lengthSize - 1));
  record[22] = static_cast<uint8_t>(units.size());
  for (const Bytes& unit : units)
  {
    record.insert(record.end(), {static_cast<uint8_t>(unit[0] >> 1), 0, 1, 0, static_cast<uint8_t>(unit.size())});
    record.insert(record.end(), unit.begin(), unit.end());
  }
  return record;
}

bool Is(CSparePicture& spare, const Bytes& packet)
{
#ifdef OLD_RULE
  // (the first unit of a packet with start codes or lengths of four)
  static_cast<void>(spare);
  const int type = packet[4] >> 1 & 0x3f;
  return type <= 14 && type % 2 == 0;
#else
  return spare.Is(packet.data(), packet.size());
#endif
}
} // namespace

int main()
{
  // HEVC: every type, in streams of one to seven sub-layers
  for (const int lengthSize : {0, 1, 2, 4})
    for (int subLayers = 1; subLayers <= 7; ++subLayers)
      for (const bool inHeader : {true, false})
      {
        CSparePicture spare;
        const Bytes sps = Hevc(33, 0, 0, subLayers), vps = Hevc(32, 0), pps = Hevc(34, 0);
        const Bytes header = lengthSize ? inHeader ? Hvcc(lengthSize, {vps, sps, pps}) : Hvcc(lengthSize, {})
                             : inHeader ? Packet(0, {vps, sps, pps})
                                        : Bytes();
        spare.Configure(true, header.data(), header.size());
        int wrong = 0;
        if (!inHeader)
        {
#ifndef OLD_RULE
          // (before the first parameter set: none)
          wrong += Is(spare, Packet(lengthSize, {Hevc(0, subLayers - 1)}));
#endif
          wrong += Is(spare, Packet(lengthSize, {Hevc(35, 0), vps, sps, pps, Hevc(39, 0), Hevc(20, 0)})) ? 1 : 0;
        }
        for (int type = 0; type < 32; ++type)
          for (int subLayer = 0; subLayer < subLayers; ++subLayer)
          {
            const bool expected = type <= 14 && type % 2 == 0 && subLayer == subLayers - 1;
#ifdef OLD_RULE
            wrong += Is(spare, Packet(lengthSize == 0 ? 0 : 4, {Hevc(type, subLayer)})) != expected;
#else
            wrong += Is(spare, Packet(lengthSize, {Hevc(type, subLayer)})) != expected;
            // with a delimiter and a message before it, and the units of the enhancement layer around it
            wrong += Is(spare, Packet(lengthSize, {Hevc(35, subLayer), Hevc(39, subLayer), Hevc(1, 0, 1), Hevc(type, subLayer),
                                                   Hevc(63, 0), Hevc(62, 0)})) != expected;
#endif
          }
        Check(wrong == 0, std::to_string(wrong) + " packets wrong of HEVC with " + std::to_string(subLayers) +
                              " sub-layers, lengths of " + std::to_string(lengthSize) + ", the parameter sets in the " +
                              (inHeader ? "header" : "stream"));
      }
  {
    // a second parameter set that allows more sub-layers, in the stream: any of them may be the one in use
    CSparePicture spare;
    const Bytes header = Hvcc(4, {Hevc(33, 0, 0, 1)});
    spare.Configure(true, header.data(), header.size());
    const bool before = Is(spare, Packet(4, {Hevc(0, 0)}));
    Is(spare, Packet(4, {Hevc(33, 0, 0, 3), Hevc(19, 0)}));
    Check(before && !Is(spare, Packet(4, {Hevc(0, 0)})) && !Is(spare, Packet(4, {Hevc(0, 1)})) &&
              Is(spare, Packet(4, {Hevc(0, 2)})),
          "the most sub-layers of the parameter sets seen");
    // that of the second view says nothing of the first
    spare.Configure(true, header.data(), header.size());
    Is(spare, Packet(4, {Hevc(33, 0, 1, 5), Hevc(19, 0)}));
    Check(Is(spare, Packet(4, {Hevc(0, 0)})), "the parameter set of another layer is not read");
  }

  // H.264: a picture of the first view with nal_ref_idc 0
  for (const int lengthSize : {0, 1, 2, 4})
  {
    CSparePicture spare;
    Bytes header;
    if (lengthSize)
      header = {1, 100, 0, 40, static_cast<uint8_t>(0xfc | (lengthSize - 1)), 0xe0, 0};
    spare.Configure(false, header.data(), header.size());
    int wrong = 0;
#ifndef OLD_RULE
    for (int type = 1; type <= 5; ++type)
      for (int ref = 0; ref < 4; ++ref)
      {
        wrong += Is(spare, Packet(lengthSize, {Avc(type, ref)})) != (ref == 0);
        wrong += Is(spare, Packet(lengthSize, {Avc(9, 0), Avc(7, 3), Avc(8, 3), Avc(6, 0), Avc(14, 0), Avc(type, ref), Avc(20, 0)})) !=
                 (ref == 0);
      }
#endif
    Check(wrong == 0, std::to_string(wrong) + " packets wrong of H.264, lengths of " + std::to_string(lengthSize));
  }

#ifndef OLD_RULE
  // damaged and short ones: none, and nothing read past their end
  {
    CSparePicture spare;
    const Bytes header = Hvcc(4, {Hevc(33, 0, 0, 1)});
    for (size_t size = 0; size <= header.size(); ++size)
    {
      const Bytes part(header.begin(), header.begin() + static_cast<long>(size));
      spare.Configure(true, part.data(), part.size());
    }
    int wrong = 0;
    const Bytes whole = Packet(4, {Hevc(35, 0), Hevc(0, 0)});
    for (size_t size = 0; size < whole.size(); ++size)
    {
      const Bytes part(whole.begin(), whole.begin() + static_cast<long>(size));
      wrong += Is(spare, part);
    }
    Check(wrong == 0 && Is(spare, whole) && !spare.Is(nullptr, 0), "a packet that is cut short is decoded");
    CSparePicture start;
    start.Configure(true, nullptr, 0);
    const Bytes stream = Packet(0, {Hevc(33, 0, 0, 1), Hevc(0, 0)});
    for (size_t size = 0; size < stream.size() - 1; ++size)
    {
      const Bytes part(stream.begin(), stream.begin() + static_cast<long>(size));
      wrong += Is(start, part);
    }
    Check(wrong == 0 && Is(start, stream), "... with start codes too");
  }
#endif

  std::ifstream in(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp");
  std::string text;
  for (char c; in.get(c);)
    if (c != ' ' && c != '\n')
      text += c;
  Check(text.find("if(!(m_codecControlFlags&DVD_CODEC_CTRL_SPARE)||!m_spareAllowed)return;") != std::string::npos &&
            text.find("m_pCodecContext->skip_frame=spare?AVDISCARD_NONREF:AVDISCARD_DEFAULT;") != std::string::npos &&
            text.find("!m_interlaced&&packet.pts!=AV_NOPTS_VALUE&&m_spareInRow<IN_ROW_MOST;") != std::string::npos,
        "the decoder leaves out only what this says, when it is asked");
  Check(text.find("!m_multiview&&hints.dovi.dv_md_compression==0;") != std::string::npos,
        "... and not of two views, nor where the metadata refers to that of an earlier picture");
  const size_t pass = text.find("PassOverSpare(*avpkt);constboolsendAgain=SendPacket(");
  Check(pass != std::string::npos && text.find("if(!SendPacket(again.packet,again.info))") < pass,
        "... and not of a packet given again after a drain");
  std::printf("SPARE-PICTURE %s: %d checks, %d failed\n", g_failures ? "FAILED" : "PASSED", g_checks, g_failures);
  return g_failures ? 1 : 0;
}
