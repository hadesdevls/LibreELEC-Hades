/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Kodi's CAudioDecoder with the songs of a cue sheet, on a codec that only has the format and the tags of its file:
// which ReplayGain a song gets, and whether the next one has the same (document_build.py).

#include "CueDocument.h"
#include "FileItem.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "Util.h"
#include "application/ApplicationComponents.h"
#include "application/ApplicationVolumeHandling.h"
#include "cores/paplayer/AudioDecoder.h"
#include "cores/paplayer/CodecFactory.h"
#include "cores/paplayer/ICodec.h"
#include "filesystem/IFile.h"
#include "settings/Settings.h"
#include "utils/BitstreamStats.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <new>
#include <string>

#include <gtest/gtest.h>

XFILE::CFile::CFile() = default;
XFILE::CFile::~CFile() = default;
XFILE::CFileStreamBuffer::~CFileStreamBuffer() = default;
std::string CUtil::ValidatePath(std::string path, bool)
{
  return path;
}
int CSettingsBase::GetInt(const std::string&) const
{
  return 0;
}

namespace
{
//! An album in one file, whose tags have the gain of the file as a whole
class Album : public ICodec
{
public:
  Album()
  {
    m_format.m_dataFormat = AE_FMT_FLOAT;
    m_format.m_sampleRate = 44100;
    m_format.m_channelLayout = AE_CH_LAYOUT_2_0;
    m_bitsPerSample = 32;
    ReplayGain gain;
    gain.SetGain(ReplayGain::TRACK, -9.0f);
    gain.SetPeak(ReplayGain::TRACK, 1.0f);
    m_tag.SetReplayGain(gain);
  }
  bool Init(const CFileItem&, unsigned int) override { return true; }
  bool Seek(int64_t) override { return true; }
  int ReadPCM(uint8_t*, size_t, size_t*) override { return READ_EOF; }
  bool CanInit() override { return true; }
};

struct Components : CApplicationComponents
{
  using CApplicationComponents::RegisterComponent;
};
} // namespace

ICodec* CodecFactory::CreateCodecDemux(const CFileItem&, unsigned int)
{
  return new Album;
}

TEST(SongGain, EachSongOfACueSheet)
{
  const auto volume = std::make_shared<CApplicationVolumeHandling>();
  // (the constructor of the application is left out)
  (new (&CServiceBroker::GetAppComponents()) Components)->RegisterComponent(volume);
  auto& type = const_cast<ReplayGain::Type&>(volume->GetReplayGainSettings().m_type);

  CCueDocument sheet;
  ASSERT_TRUE(sheet.ParseTag(R"(FILE "disc.flac" WAVE
  TRACK 01 AUDIO
    REM REPLAYGAIN_TRACK_GAIN -3.50 dB
    REM REPLAYGAIN_TRACK_PEAK 0.750000
    INDEX 01 00:00:00
  TRACK 02 AUDIO
    REM REPLAYGAIN_TRACK_GAIN -8.25 dB
    REM REPLAYGAIN_TRACK_PEAK 0.950000
    INDEX 01 01:00:00
  TRACK 03 AUDIO
    REM REPLAYGAIN_TRACK_GAIN -8.25 dB
    REM REPLAYGAIN_TRACK_PEAK 0.950000
    INDEX 01 02:00:00
  TRACK 04 AUDIO
    REM REPLAYGAIN_TRACK_GAIN -8.25 dB
    REM REPLAYGAIN_TRACK_PEAK 0.500000
    INDEX 01 03:00:00)"));
  CFileItemList songs;
  ASSERT_TRUE(sheet.LoadTracks(songs, CFileItem("disc.flac", false)));
  ASSERT_EQ(songs.Size(), 4);

  CAudioDecoder decoder;
  EXPECT_FALSE(decoder.HasSameReplayGain(*songs[0]));
  const auto expect = [&decoder](double db, double top)
  {
    float peak{};
    EXPECT_NEAR(20 * std::log10(decoder.GetReplayGain(peak)), db, 0.001);
    EXPECT_FLOAT_EQ(peak, top);
  };
  type = ReplayGain::TRACK;
  ASSERT_TRUE(decoder.Create(*songs[0], 0, 0));
  expect(-3.5, 0.75);
  EXPECT_FALSE(decoder.HasSameReplayGain(*songs[1]));
  int64_t remaining{};
  decoder.ContinueCue(*songs[1], remaining);
  expect(-8.25, 0.95);
  EXPECT_TRUE(decoder.HasSameReplayGain(*songs[2]));
  EXPECT_FALSE(decoder.HasSameReplayGain(*songs[3])); // (of its peak)

  // By album, the level of the file for all of them, and without ReplayGain none.
  type = ReplayGain::ALBUM;
  expect(-9, 1);
  EXPECT_TRUE(decoder.HasSameReplayGain(*songs[0]));
  type = ReplayGain::NONE;
  expect(0, 1);
  EXPECT_TRUE(decoder.HasSameReplayGain(*songs[0]));
}
