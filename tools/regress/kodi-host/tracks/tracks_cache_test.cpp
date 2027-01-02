/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2027 LibreELEC Hades
 *
 * tracks_cache_test.cpp: an MP4 of many tracks read over the network (issue #51), by the code that reads it in Kodi:
 * FFmpeg's demuxer of MP4 (the FFmpeg of the tree), the tracks that UnusedTracks.h lets go, and CFileCache with its
 * threads over the network of netcache_test.cpp, which this file includes: its clock, its player, its films. The head of
 * the film (moov) is real, its samples are bytes made up, each checked against its place.
 *
 * usage: t <scenario> [debug]      TRACKS_BEFORE=1: every track is read, as before
 * It prints what netcache_test.cpp prints, and
 *   TRACKS  the tracks let go, the packets and the bytes of those that are played and of the others, and the bytes that
 *           FFmpeg asked for and the places of the file that it went to
 *   SWITCH  how long each change of track took, from the choice to its first sample that shows
 */
#define NETCACHE_DEMUXER
// (its own films are not played here)
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../fix/netcache_test.cpp"

#include "cores/VideoPlayer/DVDDemuxers/UnusedTracks.h"

namespace
{
constexpr uint32_t SCALE = 48000;

class Bytes
{
public:
  std::vector<uint8_t> data;
  void U(uint64_t value, int size)
  {
    for (int i = size - 1; i >= 0; --i)
      data.push_back(i < 8 ? static_cast<uint8_t>(value >> (8 * i)) : 0);
  }
  void Zeros(size_t n) { data.resize(data.size() + n); }
  void Box(const char* type, const std::function<void()>& content)
  {
    const size_t at = data.size();
    U(0, 4);
    data.insert(data.end(), type, type + 4);
    content();
    const size_t size = data.size() - at;
    for (int i = 0; i < 4; ++i)
      data[at + i] = static_cast<uint8_t>(size >> (8 * (3 - i)));
  }
};

std::vector<uint8_t> Head(const Layout& l)
{
  Bytes b;
  const auto duration = [](const std::vector<Sample>& track)
  { return static_cast<uint32_t>(std::llround((track.back().dts + track.back().dur) * SCALE)); };
  b.Box("ftyp", [&] { b.data.insert(b.data.end(), {'i', 's', 'o', 'm', 0, 0, 2, 0, 'i', 's', 'o', 'm'}); });
  b.Box("moov", [&] {
    b.Box("mvhd", [&] {
      b.U(0, 12);
      b.U(SCALE, 4);
      b.U(duration(l.tracks[0]), 4);
      b.Zeros(76);
      b.U(l.tracks.size() + 1, 4);
    });
    for (size_t k = 0; k < l.tracks.size(); ++k)
    {
      const auto& track = l.tracks[k];
      const TrackKind kind = l.kinds[k];
      const bool video = kind == TrackKind::VIDEO, audio = kind == TrackKind::AUDIO;
      b.Box("trak", [&] {
        b.Box("tkhd", [&] {
          b.U(k < 2 ? 3 : 2, 4);
          b.U(0, 8);
          b.U(k + 1, 4);
          b.U(0, 4);
          b.U(duration(track), 4);
          b.Zeros(52);
          b.U(video ? 3840u << 16 : 0, 4);
          b.U(video ? 2160u << 16 : 0, 4);
        });
        b.Box("mdia", [&] {
          b.Box("mdhd", [&] {
            b.U(0, 12);
            b.U(SCALE, 4);
            b.U(duration(track), 4);
            b.U(0x15c7, 2); // eng
            b.U(0, 2);
          });
          b.Box("hdlr", [&] {
            b.U(0, 8);
            const char* type = video ? "vide" : audio ? "soun" : "sbtl";
            b.data.insert(b.data.end(), type, type + 4);
            b.Zeros(13);
          });
          b.Box("minf", [&] {
            b.Box("dinf", [&] { b.Box("dref", [&] { b.U(0, 4); b.U(1, 4); b.Box("url ", [&] { b.U(1, 4); }); }); });
            b.Box("stbl", [&] {
              b.Box("stsd", [&] {
                b.U(0, 4);
                b.U(1, 4);
                // (ProRes, ALAC and text: no parser looks into what is made up)
                b.Box(video ? "apch" : audio ? "alac" : "tx3g", [&] {
                  b.U(0, 6);
                  b.U(1, 2);
                  if (video)
                  {
                    b.Zeros(16);
                    b.U(3840, 2);
                    b.U(2160, 2);
                    b.Zeros(50);
                  }
                  else if (audio)
                  {
                    b.Zeros(8);
                    b.U(2, 2);
                    b.U(16, 2);
                    b.U(0, 4);
                    b.U(static_cast<uint64_t>(SCALE) << 16, 4);
                  }
                  else
                    b.Zeros(30);
                });
              });
              b.Box("stts", [&] {
                b.U(0, 4);
                b.U(1, 4);
                b.U(track.size(), 4);
                b.U(static_cast<uint64_t>(std::llround(track[0].dur * SCALE)), 4);
              });
              if (video)
                b.Box("stss", [&] {
                  b.U(0, 4);
                  b.U((track.size() + 23) / 24, 4);
                  for (size_t i = 0; i < track.size(); i += 24)
                    b.U(i + 1, 4);
                });
              b.Box("stsc", [&] { b.U(0, 4); b.U(1, 4); b.U(1, 4); b.U(1, 4); b.U(1, 4); });
              b.Box("stsz", [&] {
                b.U(0, 8);
                b.U(track.size(), 4);
                for (const Sample& s : track)
                  b.U(static_cast<uint64_t>(s.size), 4);
              });
              b.Box("co64", [&] {
                b.U(0, 4);
                b.U(track.size(), 4);
                for (const Sample& s : track)
                  b.U(static_cast<uint64_t>(s.pos), 8);
              });
            });
          });
        });
      });
    }
  });
  b.U(1, 4);
  b.data.insert(b.data.end(), {'m', 'd', 'a', 't'});
  b.U(static_cast<uint64_t>(l.size - static_cast<int64_t>(b.data.size()) + 8), 8);
  return b.data;
}

void PlaceHead(Layout& layout)
{
  const int64_t by = static_cast<int64_t>(Head(layout).size()) - layout.first;
  for (auto& track : layout.tracks)
    for (Sample& sample : track)
      sample.pos += by;
  layout.first += by;
  layout.size += by;
  layout.headerSize = layout.first;
  layout.rate = static_cast<double>(layout.size) / layout.duration;
  g_head = Head(layout);
}

class LavfDemuxer : public Demuxer
{
public:
  LavfDemuxer(const Layout& layout, CFileCache& file) : m_l(layout), m_file(file)
  {
    for (size_t k = 0; k < m_l.tracks.size(); ++k)
      for (size_t i = 0; i < m_l.tracks[k].size(); ++i)
        m_places[m_l.tracks[k][i].pos] = {k, i};
    m_played[0] = m_played[1] = m_played[2] = SIZE_MAX;
    for (size_t k = m_l.kinds.size(); k-- > 0;)
      m_played[static_cast<size_t>(m_l.kinds[k])] = k;
    m_packet = av_packet_alloc();
  }
  ~LavfDemuxer() override
  {
    av_packet_free(&m_packet);
    avformat_close_input(&m_context);
    if (m_io)
      av_freep(&m_io->buffer);
    avio_context_free(&m_io);
  }

  bool Open() override
  {
    m_context = avformat_alloc_context();
    // (as CDVDDemuxFFmpeg: the buffer of CDVDInputStreamFile::GetBlockSize())
    m_io = avio_alloc_context(static_cast<unsigned char*>(av_malloc(AVIO_BUFFER)), AVIO_BUFFER, 0, this, Read, nullptr, Seek);
    m_context->pb = m_io;
    const double from = Now();
    if (avformat_open_input(&m_context, "smb://host/film.mp4", nullptr, nullptr) < 0)
      return false;
    const double head = Now();
    if (avformat_find_stream_info(m_context, nullptr) < 0 || m_context->nb_streams != m_l.tracks.size())
      return false;
    std::printf("OPENED head=%.3f analysis=%.3f buffer=%d\n", head - from, Now() - head, m_io->buffer_size);
    if (std::getenv("TRACKS_BEFORE"))
      return true;
    for (size_t k = 0; k < m_l.tracks.size(); ++k)
      if (Plays(k))
        m_tracks.Play(m_context, static_cast<int>(k), AVDISCARD_NONE);
    for (size_t k = 0; k < m_l.tracks.size(); ++k)
      if (!Plays(k))
        m_tracks.LetGo(m_context, static_cast<int>(k));
    return true;
  }

  bool Next(size_t& track, size_t& index, std::string& wrong) override
  {
    const int result = av_read_frame(m_context, m_packet);
    if (result < 0)
    {
      m_end = true;
      if (result != AVERROR_EOF)
        wrong = "the demuxer failed: " + std::to_string(result);
      return false;
    }
    const auto place = m_places.find(m_packet->pos);
    if (place == m_places.end())
      wrong = "a packet from " + std::to_string(m_packet->pos) + ", where no sample is";
    else
    {
      track = place->second.first;
      index = place->second.second;
      const Sample& s = m_l.tracks[track][index];
      if (static_cast<size_t>(m_packet->stream_index) != track || m_packet->size != s.size)
        wrong = "a packet that is not the sample of its place";
      for (int i = 0; wrong.empty() && i < m_packet->size; i += std::max(1, m_packet->size / 64))
        if (m_packet->data[i] != ByteAt(s.pos + i))
          wrong = "a byte of a packet is not the file's";
      ++packets[Plays(track)];
      bytes[Plays(track)] += m_packet->size;
    }
    av_packet_unref(m_packet);
    return wrong.empty();
  }
  bool Seek(double seconds) override
  {
    m_end = false;
    return av_seek_frame(m_context, -1, std::llround(seconds * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD) >= 0;
  }
  bool Switch(size_t from, size_t to) override
  {
    m_played[static_cast<size_t>(m_l.kinds[to])] = to;
    if (!std::getenv("TRACKS_BEFORE"))
    {
      m_tracks.LetGo(m_context, static_cast<int>(from));
      m_tracks.Play(m_context, static_cast<int>(to), AVDISCARD_NONE);
    }
    return m_l.kinds[to] != TrackKind::SUBTITLE;
  }
  bool Plays(size_t track) const override { return std::ranges::find(m_played, track) != m_played.end(); }
  bool IsEnd() const override { return m_end; }

  size_t Off() const { return m_tracks.Off(); }
  int64_t packets[2] = {}, bytes[2] = {};
  int64_t asked = 0, places = 0;

private:
  static int Read(void* opaque, uint8_t* buffer, int size)
  {
    auto* self = static_cast<LavfDemuxer*>(opaque);
    self->m_file.IoControl(IOControl::READ_WAIT, &self->m_wait);
    const ssize_t read = self->m_file.Read(buffer, static_cast<size_t>(size));
    self->m_file.IoControl(IOControl::READ_WAIT, nullptr);
    self->asked += std::max<ssize_t>(read, 0);
    return read == 0 ? AVERROR_EOF : static_cast<int>(read);
  }
  static int64_t Seek(void* opaque, int64_t position, int whence)
  {
    auto* self = static_cast<LavfDemuxer*>(opaque);
    if (whence == AVSEEK_SIZE)
      return self->m_file.GetLength();
    ++self->places;
    return self->m_file.Seek(position, whence & ~AVSEEK_FORCE);
  }

  const Layout& m_l;
  CFileCache& m_file;
  std::map<int64_t, std::pair<size_t, size_t>> m_places;
  std::array<size_t, 3> m_played;
  std::function<void(std::chrono::milliseconds)> m_wait = [](std::chrono::milliseconds) {};
  AVFormatContext* m_context = nullptr;
  AVIOContext* m_io = nullptr;
  AVPacket* m_packet = nullptr;
  KODI::UNUSEDTRACKS::CTracks m_tracks;
  bool m_end = false;
};

std::unique_ptr<Demuxer> MakeDemuxer(const Scenario&, const Layout& layout, CFileCache& file)
{
  return std::make_unique<LavfDemuxer>(layout, file);
}

void Report(Demuxer& demuxer, const Player& player)
{
  const auto& d = static_cast<LavfDemuxer&>(demuxer);
  std::printf("TRACKS off=%zu played=%lld playedbytes=%lld others=%lld othersbytes=%lld asked=%lld places=%lld\n", d.Off(),
              static_cast<long long>(d.packets[1]), static_cast<long long>(d.bytes[1]),
              static_cast<long long>(d.packets[0]), static_cast<long long>(d.bytes[0]),
              static_cast<long long>(d.asked), static_cast<long long>(d.places));
  for (const double s : player.switches)
    std::printf("SWITCH %.3f\n", s);
  std::printf("SEEKWAITS");
  for (const double w : player.seekWaits)
    std::printf(" %.3f", w);
  std::printf("\n");
}

// The film of the report of #51: 42.6 Mbit/s at 48 pictures a second, sound, and the same words in many languages, each
// track in its own place of the file, `gap` seconds of the film after the one before it. The words come every `every`
// seconds, in all the tracks at once
std::vector<TrackSpec> Film(int words, int dubs, double gap, double every)
{
  std::vector<TrackSpec> film = {{5.2e6, 1.0 / 48, 0, TrackKind::VIDEO, 0.5}, {96000, 0.032, gap, TrackKind::AUDIO, 0.5}};
  double at = gap;
  for (int i = 0; i < dubs; ++i)
    film.push_back({96000, 0.032, at += gap, TrackKind::AUDIO, 0.5});
  for (int i = 0; i < words; ++i)
    film.push_back({60, every, at += gap, TrackKind::SUBTITLE, 0.5});
  return film;
}

std::vector<Scenario> Films()
{
  using K = Step::Kind;
  const auto play = [](double s) { return Step{K::PLAY, s}; };
  const auto seek = [](double t) { return Step{K::SEEK, t}; };
  const auto change = [](int from, int to) { return Step{K::SWITCH, 0, from, to}; };
  const std::vector<Step> jumps = {play(4), seek(650), play(2), seek(470), play(23)};
  std::vector<Scenario> s;
  const auto add = [&s](const std::string& name, std::vector<TrackSpec> film, double seconds, std::vector<Step> steps,
                        double roundTrip, double rate)
  { s.push_back({name, false, 1024, true, std::move(film), seconds, false, std::move(steps), 200, 0, roundTrip, rate, true}); };
  for (const int words : {1, 8, 20, 40})
    for (const int gap : {3, 9})
      add("words-" + std::to_string(words) + "-" + std::to_string(gap), Film(words, 0, gap, 1.5), 1100, jumps, 0.0025, 43e6);
  // ... with dubs, on a server whose disk takes its time at each move
  add("dubs", Film(30, 4, 9, 2.0), 1100, jumps, 0.0025, 43e6);
  add("dubs-disk", Film(30, 4, 9, 2.0), 1100, jumps, 0.012, 30e6);
  add("dubs-slow", Film(30, 4, 9, 2.0), 1100, jumps, 0.004, 13e6);
  // another language of the sound (track 2), and other words (tracks 6 to 8), in the middle of the film
  add("change", Film(30, 4, 9, 2.0), 600,
      {play(4), seek(200), play(6), change(1, 2), play(6), change(6, 7), play(4), change(7, 8), play(4)}, 0.0025, 43e6);
  // ... and the film interleaved as usual: nothing is let go
  add("usual", Film(30, 4, 0, 2.0), 600, {play(4), seek(200), play(6), change(1, 2), play(6)}, 0.0025, 43e6);
  return s;
}
} // namespace

int main(int argc, char** argv)
{
  av_log_set_level(AV_LOG_ERROR);
  CLogStub::Start();
  CLogStub::Debug() = argc > 2 && std::string(argv[2]) == "debug";
  for (const Scenario& s : Films())
  {
    if (argc < 2 || std::string(argv[1]) == "list")
      std::printf("%s\n", s.name.c_str());
    else if (s.name == argv[1])
      return RunScenario(s);
  }
  return argc < 2 || std::string(argv[1]) == "list" ? 0 : 2;
}
