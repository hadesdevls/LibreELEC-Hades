/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The level that ReplayGain gives an Opus file: Kodi's own reader of tags with its TagLib, on files made here, and
// the decoder of the image's FFmpeg on the same files (document_build.py).

#include "ServiceManager.h"
#include "filesystem/File.h"
#include "filesystem/IFile.h"
#include "music/tags/MusicInfoTag.h"
#include "music/tags/ReplayGain.h"
#include "music/tags/TagLoaderTagLib.h"
#include "settings/AdvancedSettings.h"
#include "settings/SettingsComponent.h"
#include "utils/BitstreamStats.h"
#include "utils/FileExtensionProvider.h"
#include "utils/log.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <unistd.h>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

// ---- What surrounds the reader: files of the disk, the settings as they come, no log

extern "C" void LeftOut()
{
}
namespace
{
std::map<const XFILE::CFile*, std::FILE*> handles;
}
XFILE::CFile::CFile() = default;
XFILE::CFile::~CFile() = default;
XFILE::CFileStreamBuffer::~CFileStreamBuffer() = default;
bool XFILE::CFile::Open(const std::string& name, const unsigned int)
{
  handles[this] = std::fopen(name.c_str(), "rb");
  return handles[this] != nullptr;
}
void XFILE::CFile::Close()
{
  if (handles[this])
    std::fclose(handles[this]);
  handles.erase(this);
}
ssize_t XFILE::CFile::Read(void* data, size_t size)
{
  return std::fread(data, 1, size, handles[this]);
}
int64_t XFILE::CFile::Seek(int64_t position, int whence)
{
  return std::fseek(handles[this], position, whence) ? -1 : std::ftell(handles[this]);
}
int64_t XFILE::CFile::GetPosition() const
{
  return std::ftell(handles[this]);
}
int64_t XFILE::CFile::GetLength()
{
  const long now = std::ftell(handles[this]);
  std::fseek(handles[this], 0, SEEK_END);
  const long length = std::ftell(handles[this]);
  std::fseek(handles[this], now, SEEK_SET);
  return length;
}
CFileExtensionProvider& CServiceManager::GetFileExtensionProvider()
{
  static auto& provider = *new CFileExtensionProvider;
  return provider;
}
std::string CFileExtensionProvider::GetCompoundArchiveExtensions() const
{
  return {};
}
bool CFileExtensionProvider::EncodedHostName(const std::string&) const
{
  return false;
}
std::shared_ptr<CAdvancedSettings> CSettingsComponent::GetAdvancedSettings() const
{
  static const auto settings = std::make_shared<CAdvancedSettings>();
  return settings;
}
CLog& CLog::GetInstance()
{
  alignas(CLog) static std::byte unused[sizeof(CLog)];
  return reinterpret_cast<CLog&>(unused);
}
bool CLog::CanLogComponent(uint32_t) const
{
  return false;
}
spdlog::level::level_enum CLog::MapLogLevel(int)
{
  return spdlog::level::off;
}
void CLog::FormatAndLogInternal(spdlog::level::level_enum, uint32_t, fmt::string_view, fmt::format_args)
{
}

namespace
{
std::string folder;

void Put(std::string& out, uint64_t value, int bytes)
{
  for (int i = 0; i < bytes; ++i)
    out += static_cast<char>(value >> 8 * i);
}

//! one page of an Ogg stream with one packet (RFC 3533)
std::string Page(const std::string& packet, int number, int64_t position, int flags)
{
  std::string page = "OggS";
  Put(page, 0, 1);
  Put(page, flags, 1);
  Put(page, position, 8);
  Put(page, 0x1234, 4);
  Put(page, number, 4);
  Put(page, 0, 4); // (the checksum, below)
  Put(page, packet.size() / 255 + 1, 1);
  page.append(packet.size() / 255, '\xff');
  Put(page, packet.size() % 255, 1);
  page += packet;
  uint32_t sum = 0;
  for (const unsigned char byte : page)
  {
    sum ^= uint32_t{byte} << 24;
    for (int bit = 0; bit < 8; ++bit)
      sum = sum << 1 ^ (sum & 0x80000000 ? 0x04c11db7 : 0);
  }
  for (int i = 0; i < 4; ++i)
    page[22 + i] = static_cast<char>(sum >> 8 * i);
  return page;
}

//! an Opus file (RFC 7845) of half a second, whose header has a gain, in 1/256 dB
std::string OpusFile(const std::string& name, int headerGain, const std::vector<std::string>& tags)
{
  std::string head = "OpusHead";
  Put(head, 1, 1);
  Put(head, 2, 1);
  Put(head, 312, 2);
  Put(head, 48000, 4);
  Put(head, static_cast<uint16_t>(headerGain), 2);
  Put(head, 0, 1);
  std::string comments = "OpusTags";
  Put(comments, 4, 4);
  comments += "test";
  Put(comments, tags.size(), 4);
  for (const std::string& tag : tags)
  {
    Put(comments, tag.size(), 4);
    comments += tag;
  }
  std::string file = Page(head, 0, 0, 2) + Page(comments, 1, 0, 0);
  std::srand(7);
  for (int frame = 1; frame <= 25; ++frame)
  {
    std::string packet = "\xfc"; // 20 ms of CELT over the whole band in stereo; its bits, any: they are a noise
    for (int i = 0; i < 160; ++i)
      packet += static_cast<char>(std::rand() >> 8);
    file += Page(packet, frame + 1, frame * 960, frame == 25 ? 4 : 0);
  }
  const std::string path = folder + "/" + name;
  std::FILE* out = std::fopen(path.c_str(), "wb");
  std::fwrite(file.data(), 1, file.size(), out);
  std::fclose(out);
  return path;
}

//! the level of what FFmpeg decodes, in dB
double Decoded(const std::string& path)
{
  AVFormatContext* input = nullptr;
  if (avformat_open_input(&input, path.c_str(), nullptr, nullptr) < 0 || avformat_find_stream_info(input, nullptr) < 0)
    return NAN;
  const AVCodec* codec = avcodec_find_decoder(input->streams[0]->codecpar->codec_id);
  AVCodecContext* context = avcodec_alloc_context3(codec);
  avcodec_parameters_to_context(context, input->streams[0]->codecpar);
  if (!codec || avcodec_open2(context, codec, nullptr) < 0 || context->sample_fmt != AV_SAMPLE_FMT_FLTP)
    return NAN;
  AVPacket* packet = av_packet_alloc();
  AVFrame* frame = av_frame_alloc();
  double sum = 0;
  long count = 0;
  while (av_read_frame(input, packet) >= 0)
  {
    avcodec_send_packet(context, packet);
    av_packet_unref(packet);
    while (avcodec_receive_frame(context, frame) >= 0)
    {
      const auto* samples = reinterpret_cast<const float*>(frame->extended_data[0]);
      for (int i = 0; i < frame->nb_samples; ++i, ++count)
        sum += samples[i] * samples[i];
    }
  }
  av_frame_free(&frame);
  av_packet_free(&packet);
  avcodec_free_context(&context);
  avformat_close_input(&input);
  return 10 * std::log10(sum / static_cast<double>(count));
}

ReplayGain Read(const std::string& path)
{
  MUSIC_INFO::CMusicInfoTag tag;
  CTagLoaderTagLib loader;
  EXPECT_TRUE(loader.Load(path, tag));
  return tag.GetReplayGain();
}

//! what plays with ReplayGain by album and by track: a gain, or "no gain"
std::string Played(const std::vector<std::string>& tags, int headerGain = 0, const std::string& name = "song.opus")
{
  const ReplayGain gain = Read(OpusFile(name, headerGain, tags));
  std::string out;
  for (const auto type : {ReplayGain::ALBUM, ReplayGain::TRACK})
  {
    const auto& chosen = gain.GetOrOther(type);
    char text[32]{};
    std::snprintf(text, sizeof(text), "%.3f", chosen.Gain());
    out += (out.empty() ? "" : " ") + (chosen.HasGain() ? std::string(text) : "none");
  }
  return out;
}
} // namespace

// 1/256 dB to -23 LUFS, which is 5 dB under the -18 of ReplayGain (RFC 7845, section 5.2.1)
TEST(OpusGain, TheTagsOfOpus)
{
  EXPECT_EQ(Played({"R128_TRACK_GAIN=-573", "R128_ALBUM_GAIN=111"}), "5.434 2.762");
  EXPECT_EQ(Played({"R128_TRACK_GAIN=0", "R128_ALBUM_GAIN=+0"}), "5.000 5.000");
  EXPECT_EQ(Played({"r128_track_gain=-3584"}), "-9.000 -9.000");
  EXPECT_EQ(Played({"R128_ALBUM_GAIN=-02560"}), "-5.000 -5.000");
  EXPECT_EQ(Played({"R128_TRACK_GAIN=-32768", "R128_ALBUM_GAIN=32767"}), "132.996 -123.000");
  EXPECT_EQ(Played({"TITLE=Song"}), "none none");
  EXPECT_EQ(Played({}), "none none");
}

// A value that is no whole number of 1/256 dB is no gain at all
TEST(OpusGain, WhatIsNoGain)
{
  for (const char* value : {"", " ", "-6.20 dB", "-1587 ", " -1587", "0x10", "+-5", "+", "-", "32768", "-32769", "-000573",
                            "1e3", "none"})
    EXPECT_EQ(Played({std::string("R128_TRACK_GAIN=") + value}), "none none") << '"' << value << '"';
  EXPECT_EQ(Played({"R128_TRACK_GAIN=-6.20 dB", "R128_ALBUM_GAIN=-2560"}), "-5.000 -5.000");
}

// An Opus file with a ReplayGain, as many programs write it, plays as it did
TEST(OpusGain, ItsReplayGainGoesFirst)
{
  const std::vector<std::string> both{"R128_TRACK_GAIN=-2560", "R128_ALBUM_GAIN=-5120"};
  const auto with = [&both](std::vector<std::string> tags)
  {
    tags.insert(tags.end(), both.begin(), both.end());
    return Played(tags);
  };
  EXPECT_EQ(with({}), "-15.000 -5.000");
  EXPECT_EQ(with({"REPLAYGAIN_TRACK_GAIN=-7.25 dB", "REPLAYGAIN_ALBUM_GAIN=-8.50 dB"}), "-8.500 -7.250");
  EXPECT_EQ(with({"REPLAYGAIN_TRACK_GAIN=-7.25 dB"}), "-7.250 -7.250");
  EXPECT_EQ(with({"REPLAYGAIN_ALBUM_GAIN=-8.50 dB"}), "-8.500 -8.500");

  // A peak is not a gain, and goes with the one that there is
  const ReplayGain gain = Read(OpusFile("peak.opus", 0, {"REPLAYGAIN_TRACK_PEAK=0.500000", "R128_TRACK_GAIN=-2560"}));
  EXPECT_FLOAT_EQ(gain.Get(ReplayGain::TRACK).Gain(), -5.0f);
  EXPECT_FLOAT_EQ(gain.Get(ReplayGain::TRACK).Peak(), 0.5f);
}

// The gain of the header is in the samples, once, and the tags count from there
TEST(OpusGain, TheHeaderCountsOnce)
{
  const std::vector<std::string> tags{"R128_TRACK_GAIN=-573", "R128_ALBUM_GAIN=111"};
  const double plain = Decoded(OpusFile("plain.opus", 0, tags));
  ASSERT_GT(plain, -40);
  for (const int header : {-2560, -573, 512})
  {
    EXPECT_NEAR(Decoded(OpusFile("header.opus", header, tags)) - plain, header / 256.0, 0.001);
    EXPECT_EQ(Played(tags, header), "5.434 2.762") << header;
  }
  // The tags alone change no sample
  EXPECT_EQ(Decoded(OpusFile("untagged.opus", 0, {})), plain);
}

// The level of an album in the header and only the difference of its songs in the tags: by album, that of the header
TEST(OpusGain, AnAlbumInTheHeader)
{
  EXPECT_EQ(Played({"R128_TRACK_GAIN=-573"}, -2560), "5.000 2.762");
  EXPECT_EQ(Played({"R128_TRACK_GAIN=320"}, -2560), "5.000 6.250");
  EXPECT_EQ(Played({"R128_TRACK_GAIN=-573"}, 0), "2.762 2.762");
  EXPECT_EQ(Played({"R128_TRACK_GAIN=-573", "R128_ALBUM_GAIN=256"}, -2560), "6.000 2.762");
  EXPECT_EQ(Played({}, -2560), "none none");
  EXPECT_EQ(Played({"R128_TRACK_GAIN=x"}, -2560), "none none");
}

// Opus also comes in a .ogg or .oga file
TEST(OpusGain, InAnyOggFile)
{
  for (const std::string name : {"song.ogg", "song.oga"})
  {
    EXPECT_EQ(Played({"R128_TRACK_GAIN=-573", "R128_ALBUM_GAIN=111"}, 0, name), "5.434 2.762") << name;
    MUSIC_INFO::CMusicInfoTag tag;
    EXPECT_TRUE(CTagLoaderTagLib().Load(OpusFile(name, 0, {"TITLE=Song", "ARTIST=Singer"}), tag));
    EXPECT_EQ(tag.GetTitle(), "Song");
    EXPECT_EQ(tag.GetArtistString(), "Singer");
    EXPECT_EQ(tag.GetSampleRate(), 48000);
  }
}

int main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  char name[] = "/tmp/opusgain.XXXXXX";
  if (const char* temporary = std::getenv("TMPDIR"))
    folder = std::string(temporary) + "/opusgain.XXXXXX";
  else
    folder = name;
  if (!mkdtemp(folder.data()))
    return 1;
  const int result = RUN_ALL_TESTS();
  std::filesystem::remove_all(folder);
  std::fflush(nullptr);
  _exit(result); // (nor the destructors of globals whose constructor was left out)
}
