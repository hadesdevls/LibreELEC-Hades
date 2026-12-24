// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// fel_order_test: the pairing by picture order of Kodi's enhancement-layer module (tools/dvbridge/dvbridge_fel.c, the
// file itself) in streams of one track whose layers do not have the same number of pictures: a file that joined two
// clips, the layer of the first one with a picture more, or fewer, than its base.
//
// The streams are made here, from the packets of samples/one_track_swap.mkv: the enhancement access unit of a packet is
// a base access unit wrapped as Dolby Vision wraps one (every unit in one of type 63), with the RPU of its packet. So the
// two layers are coded together, as those of a disc are, and what is right is read from the pictures: the enhancement
// picture of a base picture is the same picture, sample for sample. The driver is Kodi's (DVDVideoCodecFFmpeg.cpp:
// SendPacket(), GetPairedPicture(), Reset()): six pictures wait at most, three late ones in a row or a failure start the
// layer again.
// usage: fel_order_test <one_track_swap.mkv> [<case>...]
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libavformat/avformat.h>

// (the module takes VAAPI surfaces from its decoder, which runs in software here)
#define AV_PIX_FMT_VAAPI AV_PIX_FMT_YUV420P10LE
#include "dvbridge_fel.c"
#undef AV_PIX_FMT_VAAPI

enum
{
  SOURCE_MAX = 440,
  PLAN_MAX = 640,
  PENDING = 6, // DV_EL_LATE_PENDING
  LATE_ROW = 3 // DV_EL_LATE_RESYNC
};

struct source
{
  AVPacket* packet;
  int type, order; // unit type and picture order count of its base picture
};
static struct source g_source[SOURCE_MAX + 1]; // from 1
static unsigned g_sources;
static AVCodecParameters* g_par;
static AVRational g_base;
static int g_length;

// a stream: the source packet of the base picture and of the enhancement access unit of each packet (0: none)
struct plan
{
  unsigned base[PLAN_MAX], layer[PLAN_MAX];
  unsigned n;
};

enum
{
  NONE,
  RIGHT,
  WRONG
};
struct result
{
  uint8_t how[PLAN_MAX]; // of the base picture of each packet, the last time it went out
  unsigned out, resyncs, late; // (resyncs: before the end of the stream)
  struct dvbridge_fel_lateness lateness;
  int packets_late;
  char reason[160];
};

static int g_failures;
static void Check(int ok, const char* what)
{
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  g_failures += !ok;
}

static uint64_t FrameHash(const AVFrame* f)
{
  uint64_t h = UINT64_C(14695981039346656037);
  for (int c = 0; c < 3; ++c)
    for (int y = 0; y < (c ? (f->height + 1) / 2 : f->height); ++y)
    {
      const uint8_t* line = f->data[c] + (ptrdiff_t)y * f->linesize[c];
      const int bytes = (c ? (f->width + 1) / 2 : f->width) * 2;
      for (int x = 0; x + 8 <= bytes; x += 8)
      {
        uint64_t v;
        memcpy(&v, line + x, 8);
        h = (h ^ v) * UINT64_C(1099511628211);
      }
    }
  return h;
}

static int Load(const char* file)
{
  AVFormatContext* fc = NULL;
  if (avformat_open_input(&fc, file, NULL, NULL) < 0 || avformat_find_stream_info(fc, NULL) < 0)
    return 0;
  const int index = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
  if (index < 0)
    return 0;
  g_par = avcodec_parameters_alloc();
  avcodec_parameters_copy(g_par, fc->streams[index]->codecpar);
  g_base = fc->streams[index]->time_base;
  g_length = unit_length_size(g_par->extradata, g_par->extradata_size);
  struct picture_order order = {av_parser_init(AV_CODEC_ID_HEVC), avcodec_alloc_context3(NULL), 0, 0, false};
  avcodec_parameters_to_context(order.context, g_par);
  order.parser->flags = PARSER_FLAG_COMPLETE_FRAMES;
  AVPacket* p = av_packet_alloc();
  while (g_sources < SOURCE_MAX && av_read_frame(fc, p) >= 0)
  {
    int64_t identity;
    if (p->stream_index != index)
    {
      av_packet_unref(p);
      continue;
    }
    struct source* s = &g_source[++g_sources];
    s->type = picture_type(p->data, p->size, g_length);
    if (!picture_identity(&order, p, &identity))
      return 0;
    s->order = order.parser->output_picture_number;
    s->packet = av_packet_clone(p);
    av_packet_unref(p);
  }
  av_packet_free(&p);
  av_parser_close(order.parser);
  avcodec_free_context(&order.context);
  avformat_close_input(&fc);
  return g_length == 4 && g_sources == SOURCE_MAX;
}

static uint32_t Read32(const uint8_t* p)
{
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void Write32(uint8_t* p, uint32_t v)
{
  for (int i = 0; i < 4; ++i)
    p[i] = (uint8_t)(v >> (24 - 8 * i));
}

// The packet i of a plan: the base units of one source packet, then the units of another one as the enhancement layer,
// and its RPU
static AVPacket* Make(const struct plan* plan, unsigned i)
{
  const AVPacket* base = g_source[plan->base[i]].packet;
  const AVPacket* layer = plan->layer[i] ? g_source[plan->layer[i]].packet : NULL;
  AVPacket* made = av_packet_alloc();
  if (av_new_packet(made, base->size + (layer ? layer->size + 64 * 4 : 0)) < 0)
    exit(2);
  int size = 0;
  for (int pass = 0; pass < (layer ? 3 : 1); ++pass)
  {
    const AVPacket* from = pass ? layer : base;
    int rpus = 0; // (a packet of the source has two)
    for (int at = 0; at + 4 < from->size;)
    {
      const uint32_t length = Read32(from->data + at);
      const uint8_t* unit = from->data + at + 4;
      const int type = unit[0] >> 1 & 0x3f;
      at += 4 + (int)length;
      if (pass < 2 ? type >= 62 : type != 62 || rpus++)
        continue;
      const int wrap = pass == 1 ? 2 : 0;
      if (size + 4 + wrap + (int)length > made->size)
        exit(2);
      Write32(made->data + size, length + (uint32_t)wrap);
      if (wrap)
      {
        made->data[size + 4] = 63 << 1;
        made->data[size + 5] = 1;
      }
      memcpy(made->data + size + 4 + wrap, unit, length);
      size += 4 + wrap + (int)length;
    }
  }
  av_shrink_packet(made, size);
  made->opaque = (void*)(uintptr_t)(i + 1);
  return made;
}

// The time of the picture of packet i: pictures are presented in the order of their numbers from the last IDR picture on
static int64_t Time(const struct plan* plan, unsigned i)
{
  unsigned first = i;
  while (first && !(g_source[plan->base[first]].type >= 19 && g_source[plan->base[first]].type <= 20))
    --first;
  // (the sequence takes as many places as it has pictures, or numbers)
  int64_t start = 0;
  for (unsigned k = 0, from = 0; k <= first; ++k)
    if (k && g_source[plan->base[k]].type >= 19 && g_source[plan->base[k]].type <= 20)
    {
      int most = 0;
      for (unsigned j = from; j < k; ++j)
        most = FFMAX(most, g_source[plan->base[j]].order);
      start += most + 1;
      from = k;
    }
  return (start + g_source[plan->base[i]].order) * 41 + 1000;
}

struct player
{
  AVCodecContext* base;
  struct dvbridge_fel* fel;
  struct
  {
    int64_t pts;
    uint64_t hash;
    unsigned packet;
  } pending[64];
  unsigned waiting, late_row;
  int over; // the stream ended
};

static void Resync(struct player* p, struct result* r)
{
  if (!p->over)
  {
    ++r->resyncs;
    snprintf(r->reason, sizeof(r->reason), "%s", dvbridge_fel_failed(p->fel) ? dvbridge_fel_reason(p->fel) : "late");
  }
  dvbridge_fel_reset(p->fel);
  p->late_row = 0;
}

static void Emit(struct player* p, struct result* r, int ended)
{
  while (p->waiting)
  {
    AVFrame* layer = NULL;
    int result = dvbridge_fel_take(p->fel, p->pending[0].pts, &layer);
    if (result == 0 && !ended && p->waiting < PENDING)
      return;
    if (result == 0 && !ended)
    {
      ++r->late;
      if (++p->late_row >= LATE_ROW)
        Resync(p, r);
    }
    else if (result < 0 && !dvbridge_fel_exhausted(p->fel))
      Resync(p, r);
    if (result == 1)
      p->late_row = 0;
    const unsigned i = p->pending[0].packet;
    r->how[i] = result != 1 ? NONE : FrameHash(layer) == p->pending[0].hash ? RIGHT : WRONG;
    ++r->out;
    av_frame_free(&layer);
    memmove(p->pending, p->pending + 1, --p->waiting * sizeof(*p->pending));
  }
}

static int Play(const struct plan* plan, unsigned from, unsigned to, struct player* p, struct result* r)
{
  // Kodi's seek (CDVDVideoCodecFFmpeg::Reset()), also before the first packet
  avcodec_flush_buffers(p->base);
  p->waiting = p->late_row = 0;
  p->over = 0;
  dvbridge_fel_reset(p->fel);
  dvbridge_fel_base_flushed(p->fel);
  AVFrame* frame = av_frame_alloc();
  for (unsigned i = from; i <= to; ++i)
  {
    if (i < to)
    {
      AVPacket* packet = Make(plan, i);
      packet->pts = Time(plan, i);
      if (avcodec_send_packet(p->base, packet) < 0)
        return 0;
      if (!dvbridge_fel_submit(p->fel, packet))
        Resync(p, r);
      av_packet_free(&packet);
    }
    else
    {
      p->over = 1;
      avcodec_send_packet(p->base, NULL);
      dvbridge_fel_drain(p->fel);
    }
    while (avcodec_receive_frame(p->base, frame) >= 0)
    {
      if (p->waiting == 64)
        return 0;
      p->pending[p->waiting].pts = frame->pts;
      p->pending[p->waiting].hash = FrameHash(frame);
      p->pending[p->waiting++].packet = (unsigned)(uintptr_t)frame->opaque - 1;
      av_frame_unref(frame);
      Emit(p, r, 0);
    }
  }
  for (int i = 0; i < 64 && p->waiting; ++i)
    Emit(p, r, i == 63);
  av_frame_free(&frame);
  r->packets_late = dvbridge_fel_late(p->fel, &r->lateness);
  return 1;
}

// The sequence parameter set in a configuration made useless: its first bytes after the unit's header (the profile and
// the sizes) are all ones, which no decoder takes. False when there is none.
static int BreakSets(uint8_t* data, size_t size)
{
  int broken = 0;
  size_t at = 23;
  for (int array = 0; array < data[22] && at + 3 <= size; ++array)
  {
    const int type = data[at] & 0x3f;
    const int units = data[at + 1] << 8 | data[at + 2];
    at += 3;
    for (int i = 0; i < units && at + 2 <= size; ++i)
    {
      const size_t length = (size_t)(data[at] << 8 | data[at + 1]);
      if (type == 33 && at + 2 + length <= size)
      {
        memset(data + at + 5, 0xff, length - 3);
        broken = 1;
      }
      at += 2 + length;
    }
  }
  return broken;
}

static int g_brokenSets; // the configuration of the layer has a parameter set that cannot be read
static struct player Open(void)
{
  struct player p = {0};
  const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_HEVC);
  p.base = avcodec_alloc_context3(codec);
  avcodec_parameters_to_context(p.base, g_par);
  p.base->pkt_timebase = g_base;
  p.base->thread_count = 1;
  p.base->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
  // the configuration of the layer, as Kodi's demuxer gives it: here that of the base layer
  AVCodecParameters* par = avcodec_parameters_alloc();
  avcodec_parameters_copy(par, g_par);
  AVPacketSideData* side = av_packet_side_data_new(&par->coded_side_data, &par->nb_coded_side_data,
                                                   AV_PKT_DATA_HEVC_CONF, (size_t)par->extradata_size, 0);
  memcpy(side->data, par->extradata, (size_t)par->extradata_size);
  if (g_brokenSets && !BreakSets(side->data, side->size))
    exit(2);
  p.fel = dvbridge_fel_create(par, g_base);
  avcodec_parameters_free(&par);
  if (!p.fel || avcodec_open2(p.base, codec, NULL) < 0)
    exit(2);
  p.fel->decoder->get_format = avcodec_default_get_format;
  if (avcodec_open2(p.fel->decoder, codec, NULL) < 0)
    exit(2);
  p.fel->opened = true;
  return p;
}

static void Close(struct player* p)
{
  avcodec_free_context(&p->base);
  dvbridge_fel_destroy(p->fel);
}

static void Add(struct plan* p, unsigned base, unsigned layer)
{
  p->base[p->n] = base;
  p->layer[p->n++] = layer;
}

// the packets from..to of the source, their layer `late` packets late
static void AddLate(struct plan* p, unsigned from, unsigned to, unsigned* held)
{
  for (unsigned i = from; i <= to; ++i)
  {
    Add(p, i, *held);
    *held = i;
  }
}

static unsigned Count(const struct result* r, unsigned from, unsigned to, int how)
{
  unsigned n = 0;
  for (unsigned i = from; i < to; ++i)
    n += r->how[i] == how;
  return n;
}

static void Print(const char* name, const struct plan* plan, const struct result* r)
{
  printf("%s: %u packets, %u pictures out;", name, plan->n, r->out);
  for (unsigned i = 0; i < plan->n;)
  {
    unsigned k = i;
    while (k < plan->n && r->how[k] == r->how[i])
      ++k;
    printf(" %u-%u %s", i, k - 1, r->how[i] == RIGHT ? "right" : r->how[i] == WRONG ? "WRONG" : "none");
    i = k;
  }
  printf("; %u resyncs%s%s, %u late, %u places, %d packets late, %u repeated\n", r->resyncs, r->resyncs ? ": " : "",
         r->reason, r->late, r->lateness.places, r->packets_late, r->lateness.repeated);
}

static int Wanted(int argc, char** argv, const char* name)
{
  for (int i = 2; i < argc; ++i)
    if (!strcmp(argv[i], name))
      return 1;
  return argc < 3;
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (argc < 2 || !Load(argv[1]))
  {
    printf("FAIL: the stream could not be read\n");
    return 2;
  }
  av_log_set_level(getenv("FEL_ORDER_LOG") ? AV_LOG_VERBOSE : AV_LOG_FATAL);
  // (the sequences of the source: 1-53, 54-341, 342, and from 343 on; its random-access pictures 21 packets apart in
  // each of them, but the second one of the first)
  Check(g_source[1].type == 19 && g_source[54].type == 19 && g_source[342].type == 19 && g_source[343].type == 19 &&
            g_source[73].type == 21 && g_source[94].type == 21 && g_source[362].type == 21,
        "the random-access pictures of the source are where the cases take them");

  if (Wanted(argc, argv, "whole"))
  {
    struct plan plan = {0};
    struct result r = {0};
    for (unsigned i = 1; i <= 120; ++i)
      Add(&plan, i, i);
    for (unsigned i = 342; i <= 400; ++i)
      Add(&plan, i, i);
    struct player p = Open();
    Play(&plan, 0, plan.n, &p, &r);
    Print("whole", &plan, &r);
    Check(Count(&r, 0, plan.n, RIGHT) == plan.n && !r.resyncs, "layers of the same pictures: every one is paired with its own");
    Check(!r.lateness.places && !r.packets_late, "and nothing is taken for late, two sequences in a row included");
    Close(&p);
  }

  // the first clip 1-53, its layer with a picture more (the last one again); the second one 1-53 and 54-200
  struct plan join = {0};
  unsigned held = 53;
  for (unsigned i = 1; i <= 53; ++i)
    Add(&join, i, i);
  AddLate(&join, 1, 200, &held);
  const unsigned at = 53, second = at + 53; // the packets of the join, and of the sequence after it
  if (Wanted(argc, argv, "join"))
  {
    struct result r = {0};
    struct player p = Open();
    Play(&join, 0, join.n, &p, &r);
    Print("join", &join, &r);
    Check(Count(&r, 0, join.n, WRONG) == 0, "a picture more in the layer of the first clip: no picture is paired with another's");
    // (the layer of the last base picture is not in the file, nor are those that refer to it)
    Check(Count(&r, 0, join.n - 3, RIGHT) == join.n - 3 && !r.resyncs,
          "and every one of both clips has its own, with no start in between");
    Check(r.packets_late == 1 && r.lateness.places == 1 && r.lateness.repeated == 1 && r.lateness.first_pts == Time(&join, at),
          "the layer is known to come a packet late from the join on");

    // seeks, as Kodi makes them: to random-access pictures of the base layer
    const unsigned cra = second + 19; // 73 of the source
    memset(&r, 0, sizeof(r));
    Play(&join, cra, join.n, &p, &r);
    Print("join, then a seek after it", &join, &r);
    Check(Count(&r, cra, join.n, WRONG) == 0 && Count(&r, cra + 3, join.n - 3, RIGHT) == join.n - 6 - cra && !r.resyncs,
          "after a seek past the join each picture has its own, from the ones after the first");
    memset(&r, 0, sizeof(r));
    Play(&join, 19, join.n, &p, &r);
    Print("join, then a seek before it", &join, &r);
    Check(Count(&r, 19, join.n, WRONG) == 0 && Count(&r, 22, join.n - 3, RIGHT) == join.n - 3 - 22 && !r.resyncs,
          "after a seek to before the join too, on both sides of it");
    Check(r.packets_late == 1 && r.lateness.places == 1, "and the join is known once");

    // the player moves the times of the stream (dvbridge_fel_time_zero())
    dvbridge_fel_time_zero(p.fel, p.fel->zero + 100000);
    Check(late_at(p.fel, Time(&join, at) + 100000) == 1 && late_at(p.fel, Time(&join, at) + 99999) == 0,
          "the place of the join moves with the times of the stream");
    Close(&p);
  }

  if (Wanted(argc, argv, "resume"))
  {
    // the film is taken up again after the join, which the module never saw
    struct result r = {0};
    struct player p = Open();
    Play(&join, second, join.n, &p, &r);
    Print("resume", &join, &r);
    Check(r.resyncs == 1 && r.packets_late == 1, "taken up after the join, the layer is found to come late");
    Check(Count(&r, second + 85, join.n, WRONG) == 0 && Count(&r, second + 85, join.n - 3, RIGHT) == join.n - 3 - second - 85,
          "and from the next random-access picture on every picture has its own");
    memset(&r, 0, sizeof(r));
    Play(&join, 0, join.n, &p, &r);
    Print("resume, then from the start", &join, &r);
    Check(Count(&r, 0, join.n, WRONG) == 0 && Count(&r, 0, join.n - 3, RIGHT) == join.n - 3 && !r.resyncs,
          "from the start afterwards, each one has its own before the join and after it");
    Check(r.packets_late == 1 && r.lateness.places == 1 && r.lateness.first_pts == Time(&join, at),
          "and the place where it comes late is that of the join");
    Close(&p);
  }

  if (Wanted(argc, argv, "even"))
  {
    // random-access pictures all as far from each other say nothing
    struct result r = {0};
    struct player p = Open();
    Play(&join, second + 40, join.n, &p, &r);
    Print("even", &join, &r);
    Check(!r.resyncs && !r.lateness.places, "random-access pictures at one distance alone are no reason to pair otherwise");
    Close(&p);
  }

  if (Wanted(argc, argv, "fewer"))
  {
    // the layer of the first clip has a picture less, the one presented last
    unsigned last = 1;
    for (unsigned i = 1; i <= 53; ++i)
      if (g_source[i].order > g_source[last].order)
        last = i;
    struct plan plan = {0};
    unsigned layer = 1;
    for (unsigned i = 1; i <= 200; ++i, ++layer)
    {
      layer += layer == last;
      Add(&plan, i, layer);
    }
    struct result r = {0};
    struct player p = Open();
    Play(&plan, 0, plan.n, &p, &r);
    Print("fewer", &plan, &r);
    Check(r.packets_late == -1 && r.resyncs == 1, "a picture fewer in the layer of the first clip: it is found to come early");
    Check(Count(&r, 159, plan.n, WRONG) == 0 && Count(&r, 159, plan.n, RIGHT) == plan.n - 159,
          "and from the second random-access picture after that on every picture has its own");
    memset(&r, 0, sizeof(r));
    Play(&plan, 72, plan.n, &p, &r);
    Print("fewer, then a seek", &plan, &r);
    Check(Count(&r, 72, plan.n, WRONG) == 0 && Count(&r, 96, plan.n, RIGHT) == plan.n - 96 && !r.resyncs,
          "after a seek too");
    Close(&p);
  }

  if (Wanted(argc, argv, "twice"))
  {
    // two sequences that start in a row, where the layer comes late: in one packet, two pictures of the same number
    struct plan plan = {0};
    unsigned before = 53;
    for (unsigned i = 1; i <= 53; ++i)
      Add(&plan, i, i);
    AddLate(&plan, 1, 20, &before);
    AddLate(&plan, 342, 420, &before);
    struct result r = {0};
    struct player p = Open();
    Play(&plan, 0, plan.n, &p, &r);
    Print("twice", &plan, &r);
    Check(Count(&r, 0, plan.n, WRONG) == 0 && !r.resyncs, "two sequences that start in a row, late: none is paired with another's");
    memset(&r, 0, sizeof(r));
    Play(&plan, 73, plan.n, &p, &r);
    Print("twice, then a seek", &plan, &r);
    Check(Count(&r, 73, plan.n, WRONG) == 0 && Count(&r, 74, plan.n - 3, RIGHT) == plan.n - 3 - 74 && !r.resyncs,
          "nor after a seek to them");
    Close(&p);
  }

  if (Wanted(argc, argv, "not"))
  {
    // a stream whose layer does not come late, taken for one that does
    struct plan plan = {0};
    for (unsigned i = 54; i <= 200; ++i)
      Add(&plan, i, i);
    struct result r = {0};
    struct player p = Open();
    set_late(p.fel, 0, 1);
    Play(&plan, 0, plan.n, &p, &r);
    Print("not", &plan, &r);
    Check(Count(&r, 0, plan.n, WRONG) == 0 && Count(&r, 22, plan.n, RIGHT) == plan.n - 22 && !r.resyncs,
          "a layer taken for late that is not starts at the second random-access picture shared by a packet");
    Check(r.packets_late == 0, "and is late no more");
    Close(&p);
  }

  if (Wanted(argc, argv, "config"))
  {
    // a file whose configuration of the layer cannot be read, and whose access units bring its parameter sets
    struct plan plan = {0};
    for (unsigned i = 1; i <= 100; ++i)
      Add(&plan, i, i);
    struct result r = {0};
    g_brokenSets = 1;
    struct player p = Open();
    g_brokenSets = 0;
    Play(&plan, 0, plan.n, &p, &r);
    Print("config", &plan, &r);
    Check(Count(&r, 0, plan.n, RIGHT) == plan.n && !r.resyncs,
          "a configuration of the layer that cannot be read: its access units bring the parameter sets, and each picture has its own");
    Close(&p);
  }

  if (Wanted(argc, argv, "places"))
  {
    // what is kept of the places
    struct player p = Open();
    struct dvbridge_fel* f = p.fel;
    set_late(f, 100, 1);
    set_late(f, 300, 2);
    set_late(f, 200, 1);
    Check(f->num_places == 2 && late_at(f, 99) == 0 && late_at(f, 100) == 1 && late_at(f, 299) == 1 && late_at(f, 300) == 2,
          "a place of the same difference is no new one");
    set_late(f, 50, 1);
    Check(f->num_places == 2 && late_at(f, 49) == 0 && late_at(f, 50) == 1 && late_at(f, 300) == 2,
          "found from further back, a place takes the earlier time");
    set_late(f, 300, 0);
    Check(f->num_places == 2 && late_at(f, 300) == 0 && late_at(f, 299) == 1, "a place takes another difference");
    set_late(f, 250, 0);
    Check(f->num_places == 2 && late_at(f, 250) == 0 && late_at(f, 249) == 1, "and gives way to the same one before it");
    for (int i = 0; i < 40; ++i)
      set_late(f, 1000 + i, 1 + i % 3);
    Check(f->num_places == LATE_PLACES && late_at(f, 5000) == 1 + 39 % 3 && late_at(f, 1035) == 1 + 35 % 3,
          "the last places are kept when there are too many");
    Close(&p);
  }

  for (unsigned i = 1; i <= g_sources; ++i)
    av_packet_free(&g_source[i].packet);
  avcodec_parameters_free(&g_par);
  printf("FEL ORDER %s (%d failed)\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures != 0;
}
