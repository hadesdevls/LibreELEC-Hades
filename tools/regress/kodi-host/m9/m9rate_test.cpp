/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  m9rate_test <folder of the samples>: the frame rate that Kodi takes for a file of interlaced video
 *  (and for a film in one), and so the refresh rate it asks the display for, read with FFmpeg of the
 *  LibreELEC tree (its patches, -F0) built for the host. FFmpeg gives the rate of the fields of a stream
 *  of such codecs as its r_frame_rate (libavformat/demux.c) and av_guess_frame_rate() gives the rate of
 *  its frames back only where the average rate is known and FFmpeg's own codec context has read the
 *  header; VideoPlayer then doubles the rate of an interlaced stream for the mode it chooses: a field
 *  rate taken for the frame rate would ask for twice the rate the video needs (100 Hz for 1080i25).
 *
 *  Each file is read as CDVDDemuxFFmpeg reads a file (the steps transcribed from the tree: m9_src.py
 *  checks that each one is still there):
 *    - Open(): the input probed through an I/O context of 4096 bytes as Kodi's; a transport stream with
 *      a probe size of 10 MB and, where none of its streams needs the full analysis (HEVC, VVC, DTS,
 *      TrueHD, the HD audio stream types), analysed for half a second, its video extradata dropped
 *      (ResetVideoStreams()), what the analysis found saved, the file opened again without analysis and
 *      the saved parameters put back where the new opening does not know them
 *      (Save/RestoreProbedStreamParameters()); the streams made (CreateStreams(), AddStream(): the rate of
 *      a video stream from av_guess_frame_rate(), the average for Matroska, the rule of BlurayVc1Rate.h,
 *      interlaced from field_order);
 *    - Read(): the packets of a transport stream until its first video packet is given to the player:
 *      ParsePacket() (the extradata of a video packet, by FFmpeg's extract_extradata filter as
 *      GetPacketExtradata() takes it), IsProgramChange() (each change makes the streams again: the
 *      player then has the stream's new parameters), IsTransportStreamReady();
 *    - PrefetchForSoftTelecine() for the MPEG-2 video of a file that is not a transport stream (the
 *      real Mpeg2SoftTelecine.h, and the film in the fields, FieldCadenceProbe.h, whose setting is on by
 *      default), with the points of the file further on read as Kodi reads them.
 *  The first pictures are decoded too (FFmpeg's decoder marks the interlaced ones, which the renderer
 *  takes as the stream's: CVideoPlayerVideo::OutputPicture()).
 *  Then what the player does with it (transcribed, checked by m9_src.py too; the real
 *  CDVDCodecUtils::NormalizeFrameduration() of the tree, m9_kodi.h):
 *    - CVideoPlayer::OpenVideoStream(): the rate asked for when the first video stream of a file opens,
 *      the stream's rate, doubled for an interlaced stream;
 *    - CVideoPlayerVideo::OutputPicture(): the rate the renderer is configured with, the stream's rate as
 *      the player has it when its first picture is out, 25 taken as 50 and 29.97 as 59.94 for an
 *      interlaced picture;
 *    - CRenderManager::UpdateResolution(): a mode whose refresh rate is twice that rate stays.
 *  Each file is played twice: with the rule of the rate that the tree had before H.264 and MPEG-2 were
 *  looked at (VC-1 only, kept here as it was: what Kodi did before) and with the tree's (the real
 *  BlurayVc1Rate.h); the rules of that header are checked first for each codec, container and field
 *  order. Prints the rules, a line for each file with what FFmpeg says and the rates of each, then "ok:"
 *  or "FAIL:" for each check of the table of m9_expect.h (the rates of each rule, and whether the
 *  tree's rule changes the stream at all), and "ALL PASSED: n of n" at the end. The files are those
 *  named after the folders, and those made of them.
 */

#include "cores/VideoPlayer/DVDDemuxers/BlurayVc1Rate.h"
#include "cores/VideoPlayer/DVDDemuxers/FieldCadenceProbe.h"
#include "cores/VideoPlayer/DVDDemuxers/Mpeg2SoftTelecine.h"
#include "m9_kodi.h"

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
}

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{
constexpr double TB = DVD_TIME_BASE;

std::string Q(AVRational r)
{
  return std::to_string(r.num) + "/" + std::to_string(r.den);
}

const char* FieldOrderName(int order)
{
  switch (order)
  {
    case AV_FIELD_PROGRESSIVE:
      return "progressive";
    case AV_FIELD_TT:
      return "tt";
    case AV_FIELD_BB:
      return "bb";
    case AV_FIELD_TB:
      return "tb";
    case AV_FIELD_BT:
      return "bt";
    default:
      return "unknown";
  }
}

// ------------------------------------------------------------------------------------- the input
// (Kodi's dvd_file_read() and dvd_file_seek() over its input stream, here over the file)
struct FileIo
{
  FILE* f = nullptr;
  int64_t size = 0;
};
int IoRead(void* opaque, uint8_t* buf, int size)
{
  auto* io = static_cast<FileIo*>(opaque);
  const size_t got = std::fread(buf, 1, static_cast<size_t>(size), io->f);
  return got > 0 ? static_cast<int>(got) : AVERROR_EOF;
}
int64_t IoSeek(void* opaque, int64_t offset, int whence)
{
  auto* io = static_cast<FileIo*>(opaque);
  whence &= ~AVSEEK_FORCE;
  if (whence == AVSEEK_SIZE)
    return io->size;
  if (fseeko(io->f, offset, whence) != 0)
    return -1;
  return ftello(io->f);
}

// ------------------------------------------------------------------------------------- a video stream as the player has it
struct Hint
{
  bool have = false;
  int rate = 0; //!< iFpsRate
  int scale = 0; //!< iFpsScale
  bool interlaced = false;
  AVRational r{0, 1}; //!< r_frame_rate
  AVRational avg{0, 1}; //!< avg_frame_rate
  AVRational codec{0, 1}; //!< codecpar->framerate
  AVRational guess{0, 1}; //!< av_guess_frame_rate()
  int fieldOrder = AV_FIELD_UNKNOWN;
  bool declaredTaken = false; //!< BlurayVc1Rate.h gave the declared rate
  bool softTelecine = false;
  bool filmCadence = false;
  std::string Text() const
  {
    if (!have)
      return "none";
    return "r " + Q(r) + " avg " + Q(avg) + " codec " + Q(codec) + " guess " + Q(guess) + " field " +
           FieldOrderName(fieldOrder) + " -> " + std::to_string(rate) + "/" + std::to_string(scale) +
           (interlaced ? " interlaced" : " progressive") + (declaredTaken ? " (declared rate taken)" : "") +
           (softTelecine ? " (soft telecine)" : "") + (filmCadence ? " (film in fields)" : "");
  }
};

// ------------------------------------------------------------------------------------- GetPacketExtradata() (cores/FFmpeg.cpp)
std::vector<uint8_t> PacketExtradata(const AVPacket* pkt, const AVCodecParameters* par)
{
  constexpr size_t FF_MAX_EXTRADATA_SIZE = ((1 << 28) - AV_INPUT_BUFFER_PADDING_SIZE);
  const AVCodecID id = par->codec_id;
  if (id != AV_CODEC_ID_MPEG1VIDEO && id != AV_CODEC_ID_MPEG2VIDEO && id != AV_CODEC_ID_H264 &&
      id != AV_CODEC_ID_HEVC && id != AV_CODEC_ID_MPEG4 && id != AV_CODEC_ID_VC1 &&
      id != AV_CODEC_ID_AV1 && id != AV_CODEC_ID_AVS2 && id != AV_CODEC_ID_AVS3 &&
      id != AV_CODEC_ID_CAVS)
    return {};
  const AVBitStreamFilter* f = av_bsf_get_by_name("extract_extradata");
  if (!f)
    return {};
  AVBSFContext* bsf = nullptr;
  if (av_bsf_alloc(f, &bsf) < 0)
    return {};
  std::vector<uint8_t> out;
  AVPacket* ref = av_packet_alloc();
  if (avcodec_parameters_copy(bsf->par_in, par) >= 0 && av_bsf_init(bsf) >= 0 && ref &&
      av_packet_ref(ref, pkt) >= 0 && av_bsf_send_packet(bsf, ref) >= 0)
  {
    int ret = 0;
    while (ret >= 0)
    {
      ret = av_bsf_receive_packet(bsf, ref);
      if (ret < 0)
      {
        if (ret != AVERROR(EAGAIN) && ret != AVERROR_EOF)
          break;
        continue;
      }
      size_t size = 0;
      const uint8_t* data = av_packet_get_side_data(ref, AV_PKT_DATA_NEW_EXTRADATA, &size);
      if (data && size > 0 && size < FF_MAX_EXTRADATA_SIZE)
      {
        out.assign(data, data + size);
        av_packet_unref(ref);
        break;
      }
      av_packet_unref(ref);
    }
  }
  av_packet_free(&ref);
  av_bsf_free(&bsf);
  return out;
}

// ------------------------------------------------------------------------------------- FieldRateCodecOf() (DVDDemuxFFmpeg.cpp)
KODI::BLURAYVC1::Codec FieldRateCodecOf(AVCodecID codec)
{
  switch (codec)
  {
    case AV_CODEC_ID_VC1:
      return KODI::BLURAYVC1::Codec::VC1;
    case AV_CODEC_ID_H264:
      return KODI::BLURAYVC1::Codec::H264;
    case AV_CODEC_ID_MPEG2VIDEO:
      return KODI::BLURAYVC1::Codec::MPEG2;
    default:
      return KODI::BLURAYVC1::Codec::OTHER;
  }
}

// ------------------------------------------------------------------------------------- CDVDDemuxFFmpeg
class CDemux
{
public:
  //! \param before With the rule of the rate before H.264 and MPEG-2 were looked at (VC-1 only, as
  //!        the tree had it): what Kodi did before, kept here as it was
  CDemux(std::string path, bool before) : m_path(std::move(path)), m_before(before)
  {
    m_pkt = av_packet_alloc();
  }
  ~CDemux()
  {
    Dispose();
    av_packet_free(&m_pkt);
  }

  std::string format;
  Hint probe; //!< the video stream after the analysis of the first opening
  Hint open; //!< as the player opens its video stream (its mode is chosen with it)
  Hint first; //!< as the player has it when the first video packet is given to it
  int changes = 0; //!< stream changes before the first video packet
  int videoIndex = -1;
  std::string notes;

  bool Open(bool reopen)
  {
    m_program = UINT_MAX;
    m_streaminfo = !reopen; // !pInput->IsRealtime() && !m_reopen
    m_checkTransportStream = false;
    m_io.f = std::fopen(m_path.c_str(), "rb");
    if (!m_io.f)
      return false;
    fseeko(m_io.f, 0, SEEK_END);
    m_io.size = ftello(m_io.f);
    fseeko(m_io.f, 0, SEEK_SET);

    m_fc = avformat_alloc_context();
    auto* buffer = static_cast<unsigned char*>(av_malloc(4096));
    m_pb = avio_alloc_context(buffer, 4096, 0, &m_io, IoRead, nullptr, IoSeek);
    const AVInputFormat* iformat = nullptr;
    av_probe_input_buffer(m_pb, &iformat, m_path.c_str(), nullptr, 0, 0);
    m_fc->pb = m_pb;
    if (avformat_open_input(&m_fc, m_path.c_str(), iformat, nullptr) < 0)
    {
      m_fc = nullptr;
      return false;
    }
    format = m_fc->iformat->name;

    bool skipCreateStreams = false;
    const bool isMpegTs = format == "mpegts";
    if (isMpegTs)
      av_opt_set_int(m_fc, "probesize", 10000000, 0);
    bool skipTsOptimization = false;
    const bool isMpegTsWithStreams = isMpegTs && m_fc->nb_streams > 0;
    if (isMpegTsWithStreams)
    {
      static constexpr int kHdAudioStreamTypes[] = {0x82, 0x83, 0x85, 0x86, 0xA2};
      for (unsigned int i = 0; i < m_fc->nb_streams; i++)
      {
        const AVCodecParameters* par = m_fc->streams[i]->codecpar;
        if (par->codec_id == AV_CODEC_ID_HEVC || par->codec_id == AV_CODEC_ID_VVC ||
            par->codec_id == AV_CODEC_ID_DTS || par->codec_id == AV_CODEC_ID_TRUEHD)
        {
          skipTsOptimization = true;
          break;
        }
        if (par->codec_id == AV_CODEC_ID_NONE && par->codec_type != AVMEDIA_TYPE_VIDEO &&
            std::find(std::begin(kHdAudioStreamTypes), std::end(kHdAudioStreamTypes),
                      static_cast<int>(par->codec_tag)) != std::end(kHdAudioStreamTypes))
        {
          skipTsOptimization = true;
          break;
        }
      }
    }
    const bool forceFullAnalysis = skipTsOptimization;
    if (isMpegTsWithStreams && !forceFullAnalysis)
    {
      av_opt_set_int(m_fc, "analyzeduration", 500000, 0);
      m_checkTransportStream = true;
      skipCreateStreams = true;
    }
    else if (!isMpegTs || forceFullAnalysis)
      m_streaminfo = true;
    m_matroska = format.compare(0, 8, "matroska") == 0;

    if (m_streaminfo)
    {
      if (avformat_find_stream_info(m_fc, nullptr) < 0 && !m_checkTransportStream)
        notes += " find_stream_info failed;";
      for (unsigned int i = 0; i < m_fc->nb_streams; ++i)
        if (m_fc->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !probe.have)
          probe = HintOf(m_fc->streams[i], false);
      if (m_checkTransportStream)
        ResetVideoStreams();
    }
    else
    {
      m_program = 0;
      m_checkTransportStream = true;
      skipCreateStreams = true;
    }

    RestoreProbedStreamParameters();

    if (!skipCreateStreams || m_fc->nb_programs > 0)
    {
      unsigned int nProgram = UINT_MAX;
      for (unsigned int i = 0; nProgram == UINT_MAX && i < m_fc->nb_programs; i++)
      {
        for (unsigned int j = 0; j < m_fc->programs[i]->nb_stream_indexes; j++)
        {
          const AVStream* st = m_fc->streams[m_fc->programs[i]->stream_index[j]];
          if ((st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO &&
               (st->event_flags & AVSTREAM_EVENT_FLAG_NEW_PACKETS)) ||
              (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && st->codecpar->sample_rate > 0))
          {
            nProgram = i;
            break;
          }
        }
      }
      CreateStreams(nProgram);
    }
    m_newProgram = m_program;
    if (skipCreateStreams && m_streams.empty())
      m_program = 0;
    m_startTime = 0;

    if (m_checkTransportStream && m_streaminfo)
    {
      SaveProbedStreamParameters();
      Dispose();
      if (!Open(true))
        return false;
      m_probed.clear();
      return true;
    }

    // (fileinfo is false for playback)
    PrefetchForSoftTelecine();
    return true;
  }

  //! Read() until the first packet of the video stream is given to the player
  void ReadToFirstVideo()
  {
    open = m_hint;
    bool retained = false;
    for (int n = 0; n < 100000; ++n)
    {
      if (!m_prefetched.empty() && !retained)
      {
        av_packet_unref(m_pkt);
        av_packet_move_ref(m_pkt, m_prefetched.front());
        av_packet_free(&m_prefetched.front());
        m_prefetched.pop_front();
      }
      else if (!retained)
      {
        av_packet_unref(m_pkt);
        if (av_read_frame(m_fc, m_pkt) < 0)
        {
          notes += " no video packet given;";
          break;
        }
      }
      retained = false;
      ParsePacket(m_pkt);
      if (IsProgramChange())
      {
        CreateStreams(m_program);
        ++changes;
        retained = true; // (the packet is read again after the change)
        continue;
      }
      if (!IsTransportStreamReady())
        continue;
      if (m_program != UINT_MAX)
      {
        bool in = false;
        for (unsigned int i = 0; i < m_fc->programs[m_program]->nb_stream_indexes; i++)
          in = in || m_pkt->stream_index == static_cast<int>(m_fc->programs[m_program]->stream_index[i]);
        if (!in)
          continue;
      }
      if (m_pkt->stream_index == videoIndex)
        break;
    }
    first = m_hint;
  }

private:
  struct Stream
  {
    AVMediaType type;
    AVCodecID codec;
    int channels;
    size_t extra;
  };
  struct Probed
  {
    AVCodecParameters* par = nullptr;
    AVRational r{0, 1}, avg{0, 1}, sar{0, 1};
  };

  std::string m_path;
  bool m_before = false;
  FileIo m_io;
  AVIOContext* m_pb = nullptr;
  AVFormatContext* m_fc = nullptr;
  AVPacket* m_pkt = nullptr;
  bool m_streaminfo = true;
  bool m_checkTransportStream = false;
  bool m_matroska = false;
  unsigned int m_program = UINT_MAX;
  unsigned int m_newProgram = UINT_MAX;
  unsigned int m_streamsInProgram = 0;
  double m_startTime = 0;
  std::map<int, Stream> m_streams;
  std::map<int, Probed> m_probed;
  std::map<int, AVCodecParserContext*> m_parsers;
  std::deque<AVPacket*> m_prefetched;
  Hint m_hint;

  void Dispose()
  {
    for (auto& [i, p] : m_parsers)
      if (p)
        av_parser_close(p);
    m_parsers.clear();
    for (AVPacket*& p : m_prefetched)
      av_packet_free(&p);
    m_prefetched.clear();
    if (m_fc)
      avformat_close_input(&m_fc);
    if (m_pb)
    {
      av_freep(&m_pb->buffer);
      avio_context_free(&m_pb);
    }
    if (m_io.f)
      std::fclose(m_io.f);
    m_io.f = nullptr;
    m_streams.clear();
  }

  void ResetVideoStreams()
  {
    for (unsigned int i = 0; i < m_fc->nb_streams; i++)
    {
      AVStream* st = m_fc->streams[i];
      if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
      {
        av_freep(&st->codecpar->extradata);
        st->codecpar->extradata_size = 0;
      }
    }
  }

  void SaveProbedStreamParameters()
  {
    m_probed.clear();
    for (unsigned int i = 0; i < m_fc->nb_streams; i++)
    {
      const AVStream* st = m_fc->streams[i];
      Probed p;
      p.par = avcodec_parameters_alloc();
      if (!p.par || avcodec_parameters_copy(p.par, st->codecpar) < 0)
        continue;
      p.r = st->r_frame_rate;
      p.avg = st->avg_frame_rate;
      p.sar = st->sample_aspect_ratio;
      m_probed[static_cast<int>(i)] = p;
    }
  }

  void RestoreProbedStreamParameters()
  {
    for (unsigned int i = 0; i < m_fc->nb_streams && !m_probed.empty(); i++)
    {
      const auto it = m_probed.find(static_cast<int>(i));
      if (it == m_probed.end())
        continue;
      AVStream* st = m_fc->streams[i];
      const AVCodecParameters* probed = it->second.par;
      if (st->codecpar->codec_type != probed->codec_type || st->codecpar->codec_id != probed->codec_id)
        continue;
      if (probed->codec_type == AVMEDIA_TYPE_VIDEO && (probed->width == 0 || probed->height == 0))
        continue;
      AVCodecParameters* cur = st->codecpar;
      if (cur->profile == AV_PROFILE_UNKNOWN)
        cur->profile = probed->profile;
      if (cur->level == AV_LEVEL_UNKNOWN)
        cur->level = probed->level;
      if (cur->format < 0)
        cur->format = probed->format;
      if (cur->bit_rate == 0)
        cur->bit_rate = probed->bit_rate;
      if (cur->bits_per_coded_sample == 0)
        cur->bits_per_coded_sample = probed->bits_per_coded_sample;
      if (cur->bits_per_raw_sample == 0)
        cur->bits_per_raw_sample = probed->bits_per_raw_sample;
      if (cur->codec_type == AVMEDIA_TYPE_VIDEO)
      {
        if (cur->width == 0 || cur->height == 0)
        {
          cur->width = probed->width;
          cur->height = probed->height;
        }
        if (cur->sample_aspect_ratio.num == 0)
          cur->sample_aspect_ratio = probed->sample_aspect_ratio;
        if (cur->field_order == AV_FIELD_UNKNOWN)
          cur->field_order = probed->field_order;
        if (cur->color_range == AVCOL_RANGE_UNSPECIFIED)
          cur->color_range = probed->color_range;
        if (cur->color_primaries == AVCOL_PRI_UNSPECIFIED)
          cur->color_primaries = probed->color_primaries;
        if (cur->color_trc == AVCOL_TRC_UNSPECIFIED)
          cur->color_trc = probed->color_trc;
        if (cur->color_space == AVCOL_SPC_UNSPECIFIED)
          cur->color_space = probed->color_space;
        if (cur->chroma_location == AVCHROMA_LOC_UNSPECIFIED)
          cur->chroma_location = probed->chroma_location;
        // (before: the rate of VC-1 only)
        if ((m_before ? cur->codec_id == AV_CODEC_ID_VC1
                      : KODI::BLURAYVC1::DeclaredRateKept(FieldRateCodecOf(cur->codec_id))) &&
            (cur->framerate.num == 0 || cur->framerate.den == 0))
          cur->framerate = probed->framerate;
        if (st->r_frame_rate.num == 0 || st->r_frame_rate.den == 0)
          st->r_frame_rate = it->second.r;
        if (st->avg_frame_rate.num == 0 || st->avg_frame_rate.den == 0)
          st->avg_frame_rate = it->second.avg;
        if (st->sample_aspect_ratio.num == 0)
          st->sample_aspect_ratio = it->second.sar;
      }
      else if (cur->codec_type == AVMEDIA_TYPE_AUDIO)
      {
        if (cur->sample_rate == 0)
          cur->sample_rate = probed->sample_rate;
        if (cur->block_align == 0)
          cur->block_align = probed->block_align;
        if (cur->frame_size == 0)
          cur->frame_size = probed->frame_size;
      }
    }
    for (auto& [i, p] : m_probed)
      if (p.par)
        avcodec_parameters_free(&p.par);
  }

  // AddStream() for a video stream: its rate and whether it is interlaced
  Hint HintOf(AVStream* pStream, bool player)
  {
    Hint h;
    h.have = true;
    h.r = pStream->r_frame_rate;
    h.avg = pStream->avg_frame_rate;
    h.codec = pStream->codecpar->framerate;
    h.fieldOrder = pStream->codecpar->field_order;
    AVRational frameRate = av_guess_frame_rate(m_fc, pStream, nullptr);
    h.guess = frameRate;
    if (!player)
      return h;
    if (m_matroska && pStream->avg_frame_rate.num > 0 && pStream->avg_frame_rate.den > 0)
      frameRate = pStream->avg_frame_rate;
    // (the files here are not a disc's: no playlist)
    const KODI::BLURAYVC1::Codec fieldRateCodec = FieldRateCodecOf(pStream->codecpar->codec_id);
    const bool disc = false;
    const bool transportStream =
        KODI::BLURAYVC1::IsTransportStream(m_fc->iformat ? m_fc->iformat->name : nullptr);
    const AVFieldOrder fieldOrder = pStream->codecpar->field_order;
    // (before: VC-1 only, of a disc or of a file of MPEG-TS)
    if (m_before ? fieldRateCodec == KODI::BLURAYVC1::Codec::VC1 && (disc || transportStream)
                 : KODI::BLURAYVC1::Looked(fieldRateCodec, disc, transportStream,
                                           fieldOrder == AV_FIELD_TT || fieldOrder == AV_FIELD_BB ||
                                               fieldOrder == AV_FIELD_TB || fieldOrder == AV_FIELD_BT))
    {
      const AVRational declared = pStream->codecpar->framerate;
      KODI::BLURAYVC1::Rate stated;
      const char* by = nullptr;
      if (!disc && transportStream)
      {
        stated = {declared.num, declared.den};
        by = "its header declares";
      }
      if (by && KODI::BLURAYVC1::IsFieldRate({frameRate.num, frameRate.den},
                                            {pStream->avg_frame_rate.num, pStream->avg_frame_rate.den},
                                            {declared.num, declared.den}, stated))
      {
        frameRate = declared;
        h.declaredTaken = true;
      }
    }
    if (frameRate.num > 0 && frameRate.den > 0)
    {
      h.rate = frameRate.num;
      h.scale = frameRate.den;
    }
    h.interlaced = pStream->codecpar->field_order == AV_FIELD_TT ||
                   pStream->codecpar->field_order == AV_FIELD_BB ||
                   pStream->codecpar->field_order == AV_FIELD_TB ||
                   pStream->codecpar->field_order == AV_FIELD_BT;
    return h;
  }

  void AddStream(int idx)
  {
    AVStream* pStream = m_fc->streams[idx];
    if (pStream->discard == AVDISCARD_ALL)
      return;
    if (pStream->codecpar->codec_tag == MKTAG('f', 'd', 's', 'c') ||
        (pStream->disposition & AV_DISPOSITION_ATTACHED_PIC) != 0)
    {
      pStream->discard = AVDISCARD_ALL;
      return;
    }
    Stream s{pStream->codecpar->codec_type, pStream->codecpar->codec_id, 0, 0};
    switch (pStream->codecpar->codec_type)
    {
      case AVMEDIA_TYPE_AUDIO:
        s.channels = pStream->codecpar->ch_layout.nb_channels;
        break;
      case AVMEDIA_TYPE_VIDEO:
        if (videoIndex < 0 || videoIndex == idx)
        {
          videoIndex = idx;
          m_hint = HintOf(pStream, true);
        }
        break;
      case AVMEDIA_TYPE_DATA:
      case AVMEDIA_TYPE_SUBTITLE:
      case AVMEDIA_TYPE_ATTACHMENT:
        break;
      default:
        if (m_streaminfo && IsTransportStreamReady())
        {
          pStream->discard = AVDISCARD_ALL;
          return;
        }
        s.type = AVMEDIA_TYPE_UNKNOWN; // (StreamType::NONE: no extradata kept)
        break;
    }
    if (s.type != AVMEDIA_TYPE_UNKNOWN && s.type != AVMEDIA_TYPE_ATTACHMENT &&
        pStream->codecpar->extradata && pStream->codecpar->extradata_size > 0)
      s.extra = static_cast<size_t>(pStream->codecpar->extradata_size);
    m_streams[idx] = s;
  }

  void CreateStreams(unsigned int program)
  {
    m_streams.clear();
    if (m_fc->nb_programs)
    {
      if (program < m_fc->nb_programs)
      {
        m_program = program;
        m_streamsInProgram = m_fc->programs[program]->nb_stream_indexes;
        m_fc->programs[program]->discard = AVDISCARD_NONE;
      }
      else
        m_program = UINT_MAX;
      for (unsigned int i = 0; i < m_fc->nb_programs; i++)
      {
        if (m_program == UINT_MAX && m_fc->programs[i]->nb_stream_indexes > 0)
          m_program = i;
        if (i != m_program)
          m_fc->programs[i]->discard = AVDISCARD_ALL;
      }
      if (m_program != UINT_MAX)
      {
        m_fc->programs[m_program]->discard = AVDISCARD_NONE;
        for (unsigned int i = 0; i < m_fc->programs[m_program]->nb_stream_indexes; i++)
        {
          const int idx = static_cast<int>(m_fc->programs[m_program]->stream_index[i]);
          m_fc->streams[idx]->discard = AVDISCARD_NONE;
          AddStream(idx);
        }
        for (unsigned int i = 0; i < m_fc->nb_streams; i++)
        {
          m_fc->streams[i]->discard = AVDISCARD_NONE;
          if (m_streams.find(static_cast<int>(i)) == m_streams.end())
            m_fc->streams[i]->discard = AVDISCARD_ALL;
        }
      }
    }
    else
      m_program = UINT_MAX;
    if (m_program == UINT_MAX)
      for (unsigned int i = 0; i < m_fc->nb_streams; i++)
        AddStream(static_cast<int>(i));
  }

  void ParsePacket(AVPacket* pkt)
  {
    AVStream* st = m_fc->streams[pkt->stream_index];
    if (st->codecpar->codec_type != AVMEDIA_TYPE_VIDEO)
      return;
    auto parser = m_parsers.find(st->index);
    if (parser == m_parsers.end())
    {
      if (!avcodec_find_decoder(st->codecpar->codec_id))
        return;
      parser = m_parsers.emplace(st->index, av_parser_init(st->codecpar->codec_id)).first;
    }
    if (m_streams.find(st->index) == m_streams.end())
      return;
    if (parser->second && parser->second->parser && !st->codecpar->extradata)
    {
      const std::vector<uint8_t> extra = PacketExtradata(pkt, st->codecpar);
      if (!extra.empty())
      {
        st->codecpar->extradata =
            static_cast<uint8_t*>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(st->codecpar->extradata, extra.data(), extra.size());
        st->codecpar->extradata_size = static_cast<int>(extra.size());
      }
    }
  }

  bool IsProgramChange()
  {
    if (m_program == UINT_MAX)
      return false;
    if (m_program == 0 && !m_fc->nb_programs)
      return false;
    if (m_program != m_newProgram)
    {
      m_program = m_newProgram;
      return true;
    }
    if (m_fc->programs[m_program]->nb_stream_indexes != m_streamsInProgram)
      return true;
    if (m_program >= m_fc->nb_programs)
      return true;
    for (unsigned int i = 0; i < m_fc->programs[m_program]->nb_stream_indexes; i++)
    {
      const int idx = static_cast<int>(m_fc->programs[m_program]->stream_index[i]);
      if (m_fc->streams[idx]->discard >= AVDISCARD_ALL)
        continue;
      const auto s = m_streams.find(idx);
      if (s == m_streams.end())
        return true;
      if (m_fc->streams[idx]->codecpar->codec_id != s->second.codec)
        return true;
      if (m_fc->streams[idx]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO &&
          m_fc->streams[idx]->codecpar->ch_layout.nb_channels != s->second.channels)
        return true;
      if (static_cast<size_t>(m_fc->streams[idx]->codecpar->extradata_size) != s->second.extra)
        return true;
    }
    return false;
  }

  // TransportStreamVideoState(), TransportStreamAudioState()
  int StreamState(AVMediaType type)
  {
    bool has = false;
    if (m_program == 0 && !m_fc->nb_programs)
      return 0;
    const auto look = [&](int idx) -> bool
    {
      const AVStream* st = m_fc->streams[idx];
      if (st->codecpar->codec_type != type)
        return false;
      if (idx == m_pkt->stream_index && m_pkt->dts != AV_NOPTS_VALUE &&
          (type != AVMEDIA_TYPE_VIDEO || st->codecpar->extradata))
      {
        if (!m_startTime)
          m_startTime = static_cast<double>(av_rescale(m_pkt->dts, st->time_base.num, st->time_base.den)) - 0.000001;
        return true;
      }
      has = true;
      return false;
    };
    if (m_program != UINT_MAX)
    {
      for (unsigned int i = 0; i < m_fc->programs[m_program]->nb_stream_indexes; i++)
        if (look(static_cast<int>(m_fc->programs[m_program]->stream_index[i])))
          return 2;
    }
    else
    {
      for (unsigned int i = 0; i < m_fc->nb_streams; i++)
        if (look(static_cast<int>(i)))
          return 2;
    }
    if (has && m_startTime)
      return 2;
    return has ? 1 : 0;
  }
  bool IsTransportStreamReady()
  {
    if (!m_checkTransportStream)
      return true;
    if (m_program == 0 && !m_fc->nb_programs)
      return false;
    int state = StreamState(AVMEDIA_TYPE_VIDEO);
    if (state == 0)
      state = StreamState(AVMEDIA_TYPE_AUDIO);
    return state == 2;
  }

  // ----------------------------------------------------------------------------------- PrefetchForSoftTelecine()
  void PrefetchForSoftTelecine()
  {
    using namespace KODI::MPEG2;
    static constexpr size_t MAX_PACKETS = 600;
    static constexpr size_t MAX_BYTES = 4 * 1024 * 1024;
    static constexpr auto MAX_TIME = std::chrono::milliseconds(1500);
    if (m_checkTransportStream || !m_prefetched.empty())
      return;
    int index = -1;
    for (unsigned int i = 0; i < m_fc->nb_streams; ++i)
    {
      const AVStream* st = m_fc->streams[i];
      if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO &&
          st->codecpar->codec_id == AV_CODEC_ID_MPEG2VIDEO &&
          !(st->disposition & AV_DISPOSITION_ATTACHED_PIC))
      {
        index = static_cast<int>(i);
        break;
      }
    }
    if (index < 0 || m_streams.find(index) == m_streams.end() || index != videoIndex)
      return;
    CSoftTelecineDetector detector;
    const AVRational containerRate = m_fc->streams[index]->codecpar->framerate;
    detector.SetFrameRateCode(containerRate.num == 30000 && containerRate.den == 1001 ? 4
                              : containerRate.num == 30 && containerRate.den == 1     ? 5
                                                                                      : 0);
    bool progressiveSequence = false;
    std::vector<PictureFlags> pictures;
    size_t bytes = 0;
    const bool wantFields = true; // videoplayer.hadesfilmfields: on by default
    const auto fieldRate = [&detector]
    {
      const int code = detector.FrameRateCode();
      return code == 0 || (code >= 3 && code <= 5);
    };
    std::unique_ptr<KODI::FIELDCADENCE::CProbe> fields;
    if (wantFields)
      fields = std::make_unique<KODI::FIELDCADENCE::CProbe>();
    const auto begin = std::chrono::steady_clock::now();
    while (m_prefetched.size() < MAX_PACKETS && bytes < MAX_BYTES &&
           std::chrono::steady_clock::now() - begin < MAX_TIME)
    {
      AVPacket* packet = av_packet_alloc();
      if (!packet)
        break;
      if (av_read_frame(m_fc, packet) < 0)
      {
        av_packet_free(&packet);
        break;
      }
      bytes += static_cast<size_t>(std::max(packet->size, 0));
      m_prefetched.push_back(packet);
      if (packet->stream_index != index)
        continue;
      pictures.clear();
      ParsePictures(packet->data, static_cast<size_t>(packet->size), progressiveSequence, pictures);
      CSoftTelecineDetector::Verdict verdict = detector.GetVerdict();
      for (const PictureFlags& picture : pictures)
        verdict = detector.Add(picture);
      const bool decoding = fields && fields->IsOpen() && fieldRate();
      if (decoding && !fields->Enough())
        fields->AddPacket(packet->data, static_cast<size_t>(std::max(packet->size, 0)));
      if (verdict != CSoftTelecineDetector::Verdict::UNKNOWN &&
          (verdict == CSoftTelecineDetector::Verdict::FILM || !decoding || fields->Enough()))
        break;
    }
    const CSoftTelecineDetector::Verdict start = detector.GetVerdict();
    int filmRateCode = detector.FilmFrameRateCode();
    CSoftTelecineDetector::Verdict verdict = start;
    int rate = 0;
    int scale = 0;
    if (FilmRateOf(detector.FrameRateCode(), rate, scale) && !progressiveSequence)
      verdict = SampleForSoftTelecine(format == "mpeg", start, detector.FrameRateCode(), filmRateCode);
    notes += " soft telecine: start " + std::string(VerdictName(start)) + " after " +
             std::to_string(detector.Count()) + " pictures, then " + VerdictName(verdict) + ";";
    if (verdict == CSoftTelecineDetector::Verdict::FILM && FilmRateOf(filmRateCode, rate, scale))
    {
      m_hint.rate = rate;
      m_hint.scale = scale;
      m_hint.interlaced = false;
      m_hint.softTelecine = true;
    }
    else
      PrefetchForFieldCadence(fields.get(), fieldRate());
  }

  static const char* VerdictName(KODI::MPEG2::CSoftTelecineDetector::Verdict v)
  {
    using V = KODI::MPEG2::CSoftTelecineDetector::Verdict;
    return v == V::FILM ? "film" : v == V::NOT_FILM ? "not film" : "not told";
  }

  // (SampleForSoftTelecine(): KODI::MPEG2::SampleFile() with a handle of its own)
  KODI::MPEG2::CSoftTelecineDetector::Verdict SampleForSoftTelecine(
      bool programStream,
      KODI::MPEG2::CSoftTelecineDetector::Verdict start,
      int frameRateCode,
      int& filmRateCode)
  {
    using namespace KODI::MPEG2;
    static constexpr auto MAX_TIME = std::chrono::milliseconds(1500);
    FILE* file = std::fopen(m_path.c_str(), "rb");
    if (!file)
      return start;
    fseeko(file, 0, SEEK_END);
    const int64_t length = ftello(file);
    const auto begin = std::chrono::steady_clock::now();
    const FileSamples samples = SampleFile(
        length, programStream, frameRateCode, start,
        [file](int64_t offset, size_t size, std::vector<uint8_t>& out)
        {
          if (fseeko(file, offset, SEEK_SET) != 0)
            return false;
          const size_t before = out.size();
          out.resize(before + size);
          const size_t got = std::fread(out.data() + before, 1, size, file);
          out.resize(before + got);
          return got > 0;
        },
        [begin] { return std::chrono::steady_clock::now() - begin > MAX_TIME; });
    std::fclose(file);
    const CSoftTelecineDetector::Verdict verdict = MajorityOf(start, samples.verdicts);
    if (verdict == CSoftTelecineDetector::Verdict::FILM && samples.filmFrameRateCode &&
        start != CSoftTelecineDetector::Verdict::FILM)
      filmRateCode = samples.filmFrameRateCode;
    for (size_t i = 0; i < samples.verdicts.size(); ++i)
      notes += " at " + std::to_string(static_cast<int>(SAMPLE_POINTS[i] * 100.0)) + " %: " +
               VerdictName(samples.verdicts[i]) + ";";
    return verdict;
  }

  // ----------------------------------------------------------------------------------- PrefetchForFieldCadence()
  void PrefetchForFieldCadence(KODI::FIELDCADENCE::CProbe* fields, bool rateOfFields)
  {
    using namespace KODI::FIELDCADENCE;
    if (!fields || !rateOfFields || !fields->IsOpen())
      return;
    const Cadence start = fields->Finish();
    int codedRate = 0;
    int codedScale = 0;
    if (!fields->CodedRate(codedRate, codedScale))
      return;
    const std::vector<Cadence> points = SampleForFieldCadence();
    const Cadence cadence = Decide(start, points);
    notes += std::string(" fields: start ") + NameOf(start) + ", decided " + NameOf(cadence) + ";";
    int rate = 0;
    int scale = 0;
    if (cadence != Cadence::UNKNOWN && FilmRateOf(cadence, codedRate, codedScale, rate, scale))
    {
      m_hint.rate = rate;
      m_hint.scale = scale;
      m_hint.interlaced = false;
      m_hint.filmCadence = true;
    }
  }

  std::vector<KODI::FIELDCADENCE::Cadence> SampleForFieldCadence()
  {
    using namespace KODI::FIELDCADENCE;
    static constexpr auto MAX_TIME = std::chrono::milliseconds(1500);
    static constexpr size_t POINT_BYTES = 2 * 1024 * 1024;
    std::vector<Cadence> points;
    FILE* file = std::fopen(m_path.c_str(), "rb");
    if (!file)
      return points;
    fseeko(file, 0, SEEK_END);
    const int64_t length = ftello(file);
    const auto begin = std::chrono::steady_clock::now();
    for (const double point : KODI::MPEG2::SAMPLE_POINTS)
    {
      Cadence verdict = Cadence::UNKNOWN;
      const int64_t offset = static_cast<int64_t>(static_cast<double>(length) * point);
      std::vector<uint8_t> raw(POINT_BYTES);
      size_t got = 0;
      if (length > 0 && fseeko(file, offset, SEEK_SET) == 0)
      {
        while (got < raw.size() && std::chrono::steady_clock::now() - begin < MAX_TIME)
        {
          const size_t r = std::fread(raw.data() + got, 1, std::min<size_t>(256 * 1024, raw.size() - got), file);
          if (r == 0)
            break;
          got += r;
        }
      }
      raw.resize(got);
      if (!raw.empty() && std::chrono::steady_clock::now() - begin < MAX_TIME)
      {
        CProbe stretch;
        if (format == "mpeg")
          stretch.AddStretch(KODI::MPEG2::ProgramStreamVideo(raw.data(), raw.size()));
        else if (format == "mpegts")
          stretch.AddStretch(TransportStreamVideo(raw.data(), raw.size()));
        else if (format.compare(0, 8, "matroska") == 0)
          stretch.AddStretch(MatroskaVideo(raw.data(), raw.size()));
        else
          stretch.AddStretch(raw);
        verdict = stretch.Finish();
      }
      points.push_back(verdict);
    }
    std::fclose(file);
    return points;
  }
};

// ------------------------------------------------------------------------------------- the decoded pictures
struct Pictures
{
  int decoded = 0;
  int interlaced = 0;
  int topFirst = 0;
  int repeat = 0;
};
Pictures Decode(const std::string& path, int want)
{
  Pictures p;
  AVFormatContext* fc = nullptr;
  if (avformat_open_input(&fc, path.c_str(), nullptr, nullptr) < 0)
    return p;
  if (avformat_find_stream_info(fc, nullptr) < 0)
  {
    avformat_close_input(&fc);
    return p;
  }
  const int v = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  const AVCodec* codec = v >= 0 ? avcodec_find_decoder(fc->streams[v]->codecpar->codec_id) : nullptr;
  AVCodecContext* ctx = codec ? avcodec_alloc_context3(codec) : nullptr;
  if (ctx && avcodec_parameters_to_context(ctx, fc->streams[v]->codecpar) >= 0)
  {
    ctx->thread_count = 1;
    if (avcodec_open2(ctx, codec, nullptr) >= 0)
    {
      AVPacket* pkt = av_packet_alloc();
      AVFrame* frame = av_frame_alloc();
      const auto take = [&]
      {
        while (avcodec_receive_frame(ctx, frame) >= 0)
        {
          ++p.decoded;
          p.interlaced += (frame->flags & AV_FRAME_FLAG_INTERLACED) ? 1 : 0;
          p.topFirst += (frame->flags & AV_FRAME_FLAG_TOP_FIELD_FIRST) ? 1 : 0;
          p.repeat += frame->repeat_pict > 0 ? 1 : 0;
          av_frame_unref(frame);
        }
      };
      for (int n = 0; n < 20000 && p.decoded < want && av_read_frame(fc, pkt) >= 0; ++n)
      {
        if (pkt->stream_index == v)
        {
          avcodec_send_packet(ctx, pkt);
          take();
        }
        av_packet_unref(pkt);
      }
      if (p.decoded < want)
      {
        avcodec_send_packet(ctx, nullptr);
        take();
      }
      av_frame_free(&frame);
      av_packet_free(&pkt);
    }
  }
  avcodec_free_context(&ctx);
  avformat_close_input(&fc);
  return p;
}

// ------------------------------------------------------------------------------------- the player
double Normalized(int rate, int scale, bool doubled)
{
  return TB / CDVDCodecUtils::NormalizeFrameduration(TB * scale / (rate * (doubled ? 2 : 1)));
}
// CVideoPlayer::OpenVideoStream(): the rate the mode is chosen for when the video of a file opens
double AskedFirst(const Hint& h)
{
  return h.rate != 0 && h.scale != 0 ? Normalized(h.rate, h.scale, h.interlaced) : 0.0;
}
// CVideoPlayerVideo::OpenStream() and OutputPicture(): the rate the renderer is configured with
double Configured(const Hint& h, bool pictureInterlaced)
{
  double rate = h.rate != 0 && h.scale != 0 ? Normalized(h.rate, h.scale, false) : 0.0;
  if (pictureInterlaced && !h.filmCadence)
  {
    if (std::abs(25.0 - rate) < 0.02)
      rate = 50.0;
    else if (std::abs(29.97 - rate) < 0.02)
      rate = 59.94;
  }
  return rate;
}

// what the player does with a file, with one rule of the rate
struct Played
{
  bool opened = false;
  std::string format; //!< FFmpeg's demuxer, as Kodi's input finds it
  Hint probe, open, first;
  int changes = 0;
  double asked = 0; //!< the rate of the first choice of a mode
  double configured = 0; //!< the rate the renderer has with the first picture
  bool kept = false; //!< the first mode stays (its rate is twice the configured one)
  double display = 0; //!< the refresh rate the display ends at, on one that has a mode at each rate
  std::string notes;
};

struct Result
{
  std::string name;
  std::string codec;
  int width = 0;
  int height = 0;
  Pictures pictures;
  Played before; //!< with the rule before H.264 and MPEG-2 were looked at
  Played now; //!< with the rule of the tree
};

bool SameStream(const Hint& a, const Hint& b)
{
  return a.have == b.have && a.rate == b.rate && a.scale == b.scale && a.interlaced == b.interlaced &&
         a.softTelecine == b.softTelecine && a.filmCadence == b.filmCadence;
}

// A file made of another by FFmpeg's muxer, its audio and video copied as they are (as "ffmpeg -fflags
// +genpts -i <in> -map 0:v -map 0:a -c copy -fflags +bitexact <out>"): the same video in another
// container, which Kodi reads another way
bool Remux(const std::string& in, const std::string& out, const char* format)
{
  AVFormatContext* ic = nullptr;
  AVFormatContext* oc = nullptr;
  if (avformat_open_input(&ic, in.c_str(), nullptr, nullptr) < 0)
    return false;
  ic->flags |= AVFMT_FLAG_GENPTS;
  bool ok = avformat_find_stream_info(ic, nullptr) >= 0 &&
            avformat_alloc_output_context2(&oc, nullptr, format, out.c_str()) >= 0;
  std::vector<int> map(ic->nb_streams, -1);
  for (unsigned int i = 0; ok && i < ic->nb_streams; ++i)
  {
    const AVCodecParameters* par = ic->streams[i]->codecpar;
    if (par->codec_type != AVMEDIA_TYPE_VIDEO && par->codec_type != AVMEDIA_TYPE_AUDIO)
      continue;
    AVStream* st = avformat_new_stream(oc, nullptr);
    ok = st && avcodec_parameters_copy(st->codecpar, par) >= 0;
    if (!ok)
      break;
    st->codecpar->codec_tag = 0;
    st->time_base = ic->streams[i]->time_base;
    // (as ffmpeg copies them: Matroska's muxer writes the duration of each picture from the average)
    st->avg_frame_rate = ic->streams[i]->avg_frame_rate;
    st->r_frame_rate = ic->streams[i]->r_frame_rate;
    map[i] = st->index;
  }
  if (ok)
  {
    oc->flags |= AVFMT_FLAG_BITEXACT;
    ok = avio_open(&oc->pb, out.c_str(), AVIO_FLAG_WRITE) >= 0 && avformat_write_header(oc, nullptr) >= 0;
  }
  AVPacket* pkt = av_packet_alloc();
  int written = 0;
  while (ok && pkt && av_read_frame(ic, pkt) >= 0)
  {
    const int to = map[static_cast<size_t>(pkt->stream_index)];
    if (to < 0)
    {
      av_packet_unref(pkt);
      continue;
    }
    av_packet_rescale_ts(pkt, ic->streams[pkt->stream_index]->time_base, oc->streams[to]->time_base);
    pkt->stream_index = to;
    pkt->pos = -1;
    if (av_interleaved_write_frame(oc, pkt) >= 0)
      ++written;
  }
  av_packet_free(&pkt);
  if (ok)
    ok = av_write_trailer(oc) >= 0 && written > 0;
  if (oc)
  {
    if (oc->pb)
      avio_closep(&oc->pb);
    avformat_free_context(oc);
  }
  avformat_close_input(&ic);
  return ok;
}

// the files made of the samples: name, sample, FFmpeg's muxer (the MPEG-2 video of a program stream in
// a transport stream and in Matroska; a stream of H.264 without a container has no times, which
// FFmpeg's muxer of MPEG-TS needs: h264_intra_first-small.ts is H.264 in a transport stream)
struct Made
{
  const char* name;
  const char* of;
  const char* format;
};
const Made MADE[] = {
    {"a-r-p.ts", "a-r-p.mpg", "mpegts"},
    {"a-r-p.mkv", "a-r-p.mpg", "matroska"},
};

Played Play(const std::string& path, bool before, bool pictureInterlaced)
{
  Played p;
  CDemux d(path, before);
  if (!d.Open(false))
  {
    p.notes = " does not open";
    return p;
  }
  d.ReadToFirstVideo();
  p.opened = true;
  p.format = d.format;
  p.probe = d.probe;
  p.open = d.open;
  p.first = d.first;
  p.changes = d.changes;
  p.notes = d.notes;
  p.asked = AskedFirst(p.open);
  p.configured = Configured(p.first, pictureInterlaced);
  // CRenderManager::UpdateResolution(): the first mode (its rate p.asked, on a display with a mode at
  // each rate) stays where its rate is twice the configured one; otherwise the configured rate's
  p.kept = p.asked > 0 && std::abs(p.asked - p.configured * 2) < 0.01;
  p.display = p.kept || std::abs(p.asked - p.configured) < 0.01 ? p.asked : p.configured;
  return p;
}

Result Measure(const std::string& path, const std::string& name)
{
  Result r;
  r.name = name;
  {
    AVFormatContext* fc = nullptr;
    if (avformat_open_input(&fc, path.c_str(), nullptr, nullptr) >= 0 &&
        avformat_find_stream_info(fc, nullptr) >= 0)
    {
      const int v = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
      if (v >= 0)
      {
        r.codec = avcodec_get_name(fc->streams[v]->codecpar->codec_id);
        r.width = fc->streams[v]->codecpar->width;
        r.height = fc->streams[v]->codecpar->height;
      }
    }
    avformat_close_input(&fc);
  }
  r.pictures = Decode(path, 48);
  const bool pictureInterlaced = r.pictures.interlaced > 0;
  r.before = Play(path, true, pictureInterlaced);
  r.now = Play(path, false, pictureInterlaced);
  return r;
}

std::string Num(double v)
{
  char b[32];
  std::snprintf(b, sizeof(b), "%.3f", v);
  return b;
}

std::string Text(const Played& p)
{
  return "opened: " + p.open.Text() + " | first picture: " + p.first.Text() + " | " +
         std::to_string(p.changes) + " changes | asked " + Num(p.asked) + ", configured " +
         Num(p.configured) + ", " + (p.kept ? "kept" : "not kept") + ", display " + Num(p.display) +
         " Hz" + p.notes;
}

int g_checks = 0;
int g_failures = 0;
void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
    ++g_failures;
  std::printf("%s %s\n", ok ? "ok:" : "FAIL:", what.c_str());
}

// what each sample must give with the rule before and with the tree's: the rate of the first choice of
// a mode, the configured rate, where the display ends; and whether the tree's rule changes its streams
struct Expect
{
  const char* name;
  bool changed;
  double askedBefore;
  double configuredBefore;
  double displayBefore;
  double asked;
  double configured;
  double display;
};
const std::vector<Expect> EXPECT = {
#include "m9_expect.h"
};

void CheckPlayed(const std::string& name, const char* rule, const Played& p, double asked, double configured,
                 double display)
{
  Check(std::abs(p.asked - asked) < 0.01,
        name + ", " + rule + ": the first choice of a mode is for " + Num(asked) + " Hz (" + Num(p.asked) + ")");
  Check(std::abs(p.configured - configured) < 0.01,
        name + ", " + rule + ": the renderer is configured for " + Num(configured) + " (" + Num(p.configured) +
            ")");
  Check(std::abs(p.display - display) < 0.01,
        name + ", " + rule + ": the display ends at " + Num(display) + " Hz (" + Num(p.display) + ")");
}

// BlurayVc1Rate.h for each codec, each container and each field order: whether it is looked at (in the
// order without a disc and not a transport stream, progressive then interlaced; not a disc's transport
// stream; a disc not of MPEG-TS; a disc's transport stream) and whether its declared rate is kept
void CheckRules()
{
  using KODI::BLURAYVC1::Codec;
  struct Row
  {
    Codec codec;
    const char* name;
    const char* looked;
    bool kept;
  };
  const Row rows[] = {
      // VC-1 as before: of a disc or of a file of MPEG-TS
      {Codec::VC1, "VC-1", "00111111", true},
      // H.264 and MPEG-2: only interlaced, of a file of MPEG-TS that is not a disc's
      {Codec::H264, "H.264", "00010000", true},
      {Codec::MPEG2, "MPEG-2", "00010000", true},
      {Codec::OTHER, "another codec", "00000000", false},
  };
  for (const Row& row : rows)
  {
    std::string got;
    for (int i = 0; i < 8; ++i)
      got += KODI::BLURAYVC1::Looked(row.codec, (i & 4) != 0, (i & 2) != 0, (i & 1) != 0) ? '1' : '0';
    Check(got == row.looked, std::string("rule: ") + row.name + " looked at " + row.looked + " (" + got + ")");
    Check(KODI::BLURAYVC1::DeclaredRateKept(row.codec) == row.kept,
          std::string("rule: the declared rate of ") + row.name + (row.kept ? " kept" : " not kept"));
  }
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 3)
  {
    std::fprintf(stderr, "usage: m9rate_test <folder of the samples> <folder for the files made of them> "
                         "[<name>...]\n");
    return 2;
  }
  av_log_set_level(AV_LOG_QUIET);
  CheckRules();
  const std::string dir = argv[1];
  const std::string made = argv[2];
  std::vector<std::pair<std::string, std::string>> files; // name, path
  for (int i = 3; i < argc; ++i)
    files.emplace_back(argv[i], dir + "/" + argv[i]);
  for (const Made& m : MADE)
  {
    if (std::none_of(files.begin(), files.end(), [&m](const auto& f) { return f.first == m.of; }))
      continue;
    const std::string path = made + "/" + m.name;
    Check(Remux(dir + "/" + m.of, path, m.format),
          std::string(m.name) + ": made of " + m.of + " by FFmpeg's " + m.format + " muxer");
    files.emplace_back(m.name, path);
  }
  for (const auto& [name, path] : files)
  {
    const Result r = Measure(path, name);
    std::printf("FILE %s | %s %s %dx%d | decoded %d, interlaced %d, top first %d, repeat %d | probe: %s\n"
                "  before: %s\n  now:    %s\n",
                r.name.c_str(), r.now.format.c_str(), r.codec.c_str(), r.width, r.height, r.pictures.decoded,
                r.pictures.interlaced, r.pictures.topFirst, r.pictures.repeat, r.now.probe.Text().c_str(),
                Text(r.before).c_str(), Text(r.now).c_str());
    Check(r.before.opened && r.now.opened, name + ": opened");
    Check(std::any_of(EXPECT.begin(), EXPECT.end(), [&name](const Expect& e) { return name == e.name; }),
          name + ": its rates are in the table");
    for (const Expect& e : EXPECT)
    {
      if (name != e.name)
        continue;
      CheckPlayed(name, "before", r.before, e.askedBefore, e.configuredBefore, e.displayBefore);
      CheckPlayed(name, "now", r.now, e.asked, e.configured, e.display);
      const bool same = SameStream(r.before.open, r.now.open) && SameStream(r.before.first, r.now.first) &&
                        r.before.changes == r.now.changes;
      Check(same != e.changed, name + (e.changed ? ": the rule of the tree changes its video stream"
                                                 : ": the rule of the tree leaves its video stream as it was"));
    }
  }
  if (g_failures == 0)
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  else
    std::printf("NOT PASSED: %d of %d failed\n", g_failures, g_checks);
  return g_failures == 0 ? 0 : 1;
}
