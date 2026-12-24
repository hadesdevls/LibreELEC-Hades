// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// filebitrate_test.cpp (1.3, point 98: the average bitrate of the whole file in the player information): the rule of
// the tree (KODI::VIDEOPLAYER::FileBitRate()): the size over the length, in bits a second, for films of a few sizes
// and lengths, a size of more than 1 PB with no overflow, and nothing (0) where the size or the length is not known
// or the source is read as it comes; and, in the source of the tree, that it is used so: set with each demuxer in
// CVideoPlayer::OpenDemuxStream() (also to "not known"), kept in CDataCacheCore and cleared with the rest of the
// video's information by Reset(), published as hades.video.avgbitrate in Mb/s (in the three places of the GLES
// context, and not lit when it changes), and shown by Estuary after the bitrate now, in its row, with its words
// in en_gb, es_es, es_ar and es_mx.
// Built with -DOLD_RULE (no average: what the player information had), which must fail.
// Prints a FAIL line for each failed check, then "FILE-BITRATE PASSED|FAILED (<n> failed)".
#ifndef OLD_RULE
#include "cores/VideoPlayer/FileBitRate.h"
#endif

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

namespace
{
int failures = 0;
int checks = 0;
void check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
  }
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
int Count(const std::string& text, const std::string& what)
{
  int n = 0;
  for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1))
    ++n;
  return n;
}
std::string Body(const std::string& text, const std::string& signature)
{
  const size_t at = text.find(signature);
  if (at == std::string::npos)
    return {};
  const size_t end = text.find("\n}\n", at);
  return text.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

// The rule under test: the tree's, or none with -DOLD_RULE
int64_t Average(int64_t bytes, int64_t ms, bool realtime)
{
#ifdef OLD_RULE
  (void)bytes, (void)ms, (void)realtime;
  return 0;
#else
  return KODI::VIDEOPLAYER::FileBitRate(bytes, ms, realtime);
#endif
}
} // namespace

int main()
{
  // --- 1. The rule ------------------------------------------------------------------------------------------------
  // a film of 2 h at 24 Mb/s in all; one of 1 h 47 min 13.5 s of 62.4 GB; a short clip
  check(Average(int64_t{21600000000}, 7200000, false) == 24000000, "2 h, 21.6 GB: 24 Mb/s");
  {
    const int64_t bytes = int64_t{62400000000};
    const int64_t ms = (107 * 60 + 13) * 1000 + 500;
    const int64_t want = bytes * 8000 / ms;
    check(Average(bytes, ms, false) == want && want > 77000000 && want < 78000000,
          "1 h 47 min 13.5 s, 62.4 GB: " + std::to_string(want) + " b/s (77.6 Mb/s)");
  }
  check(Average(1250000, 1000, false) == 10000000, "1 s, 1.25 MB: 10 Mb/s");
  // more than 1 PB over 1 s: exact, with no overflow; a rate beyond 64 bits saturates
  {
    const int64_t big = std::numeric_limits<int64_t>::max() / 4000;
    check(Average(big, 1000, false) == big * 8, "a size beyond 1 PB over 1 s: exact, no overflow");
    check(Average(big, 1001, false) == big / 1001 * 8000 + big % 1001 * 8000 / 1001,
          "a size beyond 1 PB over 1.001 s: exact, no overflow");
    check(Average(std::numeric_limits<int64_t>::max(), 1, false) == std::numeric_limits<int64_t>::max(),
          "a rate beyond 64 bits: the largest");
  }
  // not known
  check(Average(0, 7200000, false) == 0, "no size (HTTP without a length): not known");
  check(Average(-1, 7200000, false) == 0, "size -1: not known");
  check(Average(21600000000, 0, false) == 0, "no length: not known");
  check(Average(21600000000, -1, false) == 0, "length -1: not known");
  check(Average(21600000000, 7200000, true) == 0, "a live stream: not known");
#ifdef OLD_RULE
  check(false, "the player information has an average of the file");
#endif

  // --- 2. The source ----------------------------------------------------------------------------------------------
  const std::string vp = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const std::string open = Body(vp, "bool CVideoPlayer::OpenDemuxStream()");
  const size_t read = open.find("int64_t tim = m_pDemuxer->GetStreamLength();");
  const size_t set = open.find("CServiceBroker::GetDataCacheCore().SetFileBitRate(");
  check(read != std::string::npos && set != std::string::npos && set > read &&
            Count(open, "KODI::VIDEOPLAYER::FileBitRate(len, tim, m_pInputStream->IsRealtime())") == 1 &&
            open.find("return true;", set) != std::string::npos &&
            open.rfind("return false;") < set,
        "OpenDemuxStream(): set with each demuxer, once both are read, before it returns");
  check(Count(vp, "#include \"FileBitRate.h\"") == 1, "VideoPlayer.cpp includes FileBitRate.h");
  const std::string dcH = Read("xbmc/cores/DataCacheCore.h");
  const std::string dc = Read("xbmc/cores/DataCacheCore.cpp");
  check(Count(dcH, "void SetFileBitRate(int64_t bitRate);") == 1 && Count(dcH, "int64_t GetFileBitRate();") == 1 &&
            Count(dcH, "int64_t fileBitRate;") == 1,
        "CDataCacheCore: the average, 64 bits");
  const size_t videoInfo = dcH.find("struct SPlayerVideoInfo");
  const size_t field = dcH.find("int64_t fileBitRate;");
  const size_t videoEnd = dcH.find("} m_playerVideoInfo;");
  check(videoInfo < field && field < videoEnd, "CDataCacheCore: in the video's information");
  check(Count(Body(dc, "void CDataCacheCore::Reset()"), "ResetForPlayer(nullptr);") == 1 &&
            Count(Body(dc, "bool CDataCacheCore::ResetForPlayer(const IPlayer* player)"), "m_playerVideoInfo = {};") == 1,
        "CDataCacheCore::Reset(): the video's information cleared, the average with it");
  check(Count(Body(dc, "void CDataCacheCore::SetFileBitRate(int64_t bitRate)"),
              "m_playerVideoInfo.fileBitRate = bitRate;") == 1 &&
            Count(Body(dc, "int64_t CDataCacheCore::GetFileBitRate()"), "return m_playerVideoInfo.fileBitRate;") == 1,
        "CDataCacheCore: set and read under the lock of the video");
  const std::string gles = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  check(Count(gles, "key == \"hades.video.avgbitrate\"") == 1, "GLES: not lit when it changes, as the bitrate now");
  check(Count(gles, "{\"hades.video.avgbitrate\", \"\"},") == 1, "GLES: cleared with the other properties");
  check(Count(gles, "if (const int64_t bitrate = cache.GetFileBitRate(); bitrate > 0)\n      "
                    "info[\"hades.video.avgbitrate\"] = StringUtils::Format(\"{:.1f}\", bitrate / 1000000.0);") == 1,
        "GLES: published in Mb/s with one decimal, as the bitrate now, only where known");
  const std::string xml = Read("addons/skin.estuary/xml/DialogPlayerProcessInfo.xml");
  check(Count(xml, "<param name=\"value\" value=\"$INFO[Window(Home).Property(hades.video.bitrate),, Mb/s]"
                   "$INFO[Window(Home).Property(hades.video.avgbitrate),$COMMA $ADDON[skin.estuary 55533] , "
                   "Mb/s]\"/>") == 1,
        "Estuary: the average after the bitrate now, in its row, only where known");
  check(Count(xml, "$ADDON[skin.estuary 55533]") == 1, "Estuary: no row of its own");
  for (const char* lang : {"en_gb", "es_es", "es_ar", "es_mx"})
  {
    const std::string po =
        Read(std::string("addons/skin.estuary/language/resource.language.") + lang + "/strings.po");
    const std::string want = std::string(lang) == "en_gb" ? "msgid \"file average\"\nmsgstr \"\""
                                                          : "msgid \"file average\"\nmsgstr \"media\"";
    check(Count(po, "msgctxt \"#55533\"\n" + want) == 1, std::string("string 55533 in ") + lang);
  }

  std::printf("%d checks\n", checks);
  std::printf("FILE-BITRATE %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
