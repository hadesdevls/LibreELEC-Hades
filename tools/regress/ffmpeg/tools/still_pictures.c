/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * still_pictures [<stream type> <file with one picture>]: transport streams made here, as a Blu-ray of music has them:
 * sound all the time and one picture for all of it, or one every few seconds, read by the MPEG-TS demuxer with its
 * option still_pictures (ffmpeg-9963) and without it. The pictures: MPEG-2 (FFmpeg's encoder), H.264 made by hand (all
 * its macroblocks uncompressed), or the one of the file. What must come out:
 *  - with the option, each picture whole, byte by byte, with its times, at most 0.62 s after its decoding time: one
 *    alone, slides, in PES packets with a length and without it, larger than what the demuxer gives at once, with a
 *    clock that wraps at 33 bits, after a seek, and to a player that asks for no parser;
 *  - none before it is whole: pictures whose last bytes come just before their time or 0.2 s after it, also with the clock of another programme two
 *    seconds ahead in the stream;
 *  - without it, as before: the picture when the next one begins, or at the end;
 *  - a film: the same packets in the same order with the option and without it.
 * Prints "FAIL: ..." lines, then "STILL-PICTURES PASSED|FAILED: <n> checks, <n> failed".
 */
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/adler32.h>
#include <libavutil/bswap.h>
#include <libavutil/crc.h>
#include <libavutil/mem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VID 0x1011
#define SND 0x1100
#define PCR 0x1001
#define PMT 0x0100
#define STEP 450          /* 5 ms, 90 kHz: the sound of a packet */
#define SOON 18000        /* the sound comes 0.2 s before it is heard */
#define WRAP (1LL << 33)
#define LATEST 55800      /* 0.62 s: the half second, 0.1 s between two clocks, and 20 ms */

static int checks, failed;
static char scene[96];
static void check(int ok, const char *what, long long got, long long want)
{
	++checks;
	if (!ok) {
		++failed;
		printf("FAIL: %s: %s: %lld, not %lld\n", scene, what, got, want);
	}
}
static void must(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL: %s\n", what);
		exit(2);
	}
}

/* ---- the pictures */
typedef struct Bytes {
	uint8_t *b;
	int n, bits;
} Bytes;
static void byte(Bytes *o, int v)
{
	if (!(o->n & (o->n - 1)) && (!o->n || o->n >= 4096))
		must((o->b = av_realloc(o->b, FFMAX(2 * (size_t)o->n, 4096))) != NULL, "memory");
	o->b[o->n++] = v;
}
static void u(Bytes *o, int n, unsigned v)
{
	while (n--) {
		if (!(o->bits & 7))
			byte(o, 0);
		o->b[o->n - 1] |= (v >> n & 1) << (7 - (o->bits++ & 7));
	}
}
static void ue(Bytes *o, unsigned v)
{
	int n = av_log2(v + 1);
	u(o, n, 0);
	u(o, n + 1, v + 1);
}
/* its NAL unit, with the end of its bits and the bytes that keep start codes out of it */
static void nal(Bytes *out, int type, Bytes *in)
{
	int zeros = 0;
	u(in, 1, 1);
	while (in->bits & 7)
		u(in, 1, 0);
	byte(out, 0);
	byte(out, 0);
	byte(out, 0);
	byte(out, 1);
	byte(out, type);
	for (int i = 0; i < in->n; i++) {
		if (zeros >= 2 && in->b[i] <= 3) {
			byte(out, 3);
			zeros = 0;
		}
		zeros = in->b[i] ? 0 : zeros + 1;
		byte(out, in->b[i]);
	}
	av_freep(&in->b);
	memset(in, 0, sizeof(*in));
}
/* one IDR picture of w x h macroblocks, each I_PCM */
static Bytes h264(int number, int w, int h)
{
	Bytes out = { 0 }, r = { 0 };

	u(&r, 3, 7);                                            /* the delimiter: any picture */
	nal(&out, 9, &r);

	u(&r, 24, 66 << 16 | 40);                               /* baseline, level 4.0 */
	ue(&r, 0), ue(&r, 0), ue(&r, 2), ue(&r, 1), u(&r, 1, 0); /* its number, frame_num, order type 2, 1 reference */
	ue(&r, w - 1), ue(&r, h - 1), u(&r, 3, 6);              /* the size; frames, direct 8x8, not cropped */
	u(&r, 6, 0x21), u(&r, 32, 1001), u(&r, 32, 48000);      /* VUI: only its timing */
	u(&r, 1, 1), u(&r, 4, 0);
	nal(&out, 0x67, &r);

	ue(&r, 0), ue(&r, 0), u(&r, 2, 0), ue(&r, 0);           /* PPS: CAVLC, one slice group */
	ue(&r, 0), ue(&r, 0), u(&r, 3, 0), ue(&r, 0), ue(&r, 0), ue(&r, 0), u(&r, 3, 0);
	nal(&out, 0x68, &r);

	ue(&r, 0), ue(&r, 7), ue(&r, 0), u(&r, 4, 0);           /* the slice: I, frame 0 */
	ue(&r, number & 1), u(&r, 2, 0), ue(&r, 0);
	for (int i = 0; i < w * h; i++) {
		ue(&r, 25);
		while (r.bits & 7)
			u(&r, 1, 0);
		for (int k = 0; k < 384; k++)
			u(&r, 8, 16 + (number * 31 + i + k * 7) % 200);
	}
	nal(&out, 0x65, &r);
	return out;
}
static Bytes mpeg2(int number)
{
	const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_MPEG2VIDEO);
	AVCodecContext *c = avcodec_alloc_context3(codec);
	AVFrame *f = av_frame_alloc();
	AVPacket *p = av_packet_alloc();
	Bytes out = { 0 };

	must(codec && c && f && p, "no MPEG-2 encoder");
	c->width = f->width = 320;
	c->height = f->height = 176;
	c->pix_fmt = f->format = AV_PIX_FMT_YUV420P;
	c->time_base = (AVRational){ 1001, 24000 };
	c->framerate = (AVRational){ 24000, 1001 };
	c->gop_size = 1;
	c->bit_rate = 8000000;
	must(avcodec_open2(c, codec, NULL) >= 0 && av_frame_get_buffer(f, 0) >= 0, "the encoder does not open");
	for (int k = 0; k < 3; k++)
		for (int y = 0; y < (k ? 88 : 176); y++)
			for (int x = 0; x < (k ? 160 : 320); x++)
				f->data[k][y * f->linesize[k] + x] = 40 + (x * 3 + y * 5 + number * 17 + (x * y) % 13) % 160;
	f->pts = 0;
	must(avcodec_send_frame(c, f) >= 0 && avcodec_send_frame(c, NULL) >= 0 && avcodec_receive_packet(c, p) >= 0,
	     "the encoder gives no picture");
	for (int i = 0; i < p->size; i++)
		byte(&out, p->data[i]);
	av_packet_free(&p);
	av_frame_free(&f);
	avcodec_free_context(&c);
	return out;
}
static int type;
static const char *file;
static Bytes picture(int number, int large)
{
	Bytes out = { 0 };
	FILE *f;

	if (!file)
		return type == 2 ? mpeg2(number) : large ? h264(number, 40, 30) : h264(number, 8, 6);
	must((f = fopen(file, "rb")) != NULL, "no file");
	for (int c; (c = fgetc(f)) != EOF;)
		byte(&out, c);
	fclose(f);
	return out;
}

/* ---- the transport stream */
typedef struct Stream {
	Bytes o;
	int cc[0x2000];
} Stream;
/* one packet, with the clock pcr where it is not -1, and what goes in it of the left bytes of data */
static void packet(Stream *s, int pid, int start, int64_t pcr, const uint8_t *data, int *left)
{
	uint8_t p[188] = { 0x47, start << 6 | pid >> 8, pid & 0xff };
	int room = pcr >= 0 ? 176 : 184, n = FFMIN(*left, room), field = 184 - n;

	p[3] = (field ? 0x20 : 0) | (n ? 0x10 : 0) | s->cc[pid];
	if (n)
		s->cc[pid] = (s->cc[pid] + 1) & 15;
	if (field) {
		p[4] = field - 1;
		if (field > 1)
			memset(p + 6, 0xff, field - 2);
		if (pcr >= 0) {
			uint64_t v = (uint64_t)(pcr & (WRAP - 1)) << 15 | 0x7e00;
			p[5] = 0x10;
			for (int i = 0; i < 6; i++)
				p[6 + i] = v >> (40 - 8 * i);
		}
	}
	if (n)
		memcpy(p + 4 + field, data, n);
	*left -= n;
	for (int i = 0; i < 188; i++)
		byte(&s->o, p[i]);
}
static void section(Stream *s, int pid, const uint8_t *t, int n)
{
	uint8_t p[184];
	int left = sizeof(p);
	uint32_t crc = av_bswap32(av_crc(av_crc_get_table(AV_CRC_32_IEEE), -1, t, n));

	memset(p, 0xff, sizeof(p));
	p[0] = 0;
	memcpy(p + 1, t, n);
	for (int i = 0; i < 4; i++)
		p[1 + n + i] = crc >> (24 - 8 * i);
	packet(s, pid, 1, -1, p, &left);
}
static void tables(Stream *s)
{
	const uint8_t pat[] = { 0, 0xb0, 13, 0, 1, 0xc1, 0, 0, 0, 1, 0xe0 | PMT >> 8, PMT & 0xff };
	const uint8_t pmt[] = { 2, 0xb0, 29, 0, 1, 0xc1, 0, 0, 0xe0 | PCR >> 8, PCR & 0xff, 0xf0, 6, 5, 4, 'H', 'D', 'M', 'V',
				type, 0xe0 | VID >> 8, VID & 0xff, 0xf0, 0, 0x80, 0xe0 | SND >> 8, SND & 0xff, 0xf0, 0 };
	section(s, 0, pat, sizeof(pat));
	section(s, PMT, pmt, sizeof(pmt));
}
#define HEADER 14
static void header(uint8_t *h, int id, int64_t pts, int length)
{
	const uint8_t head[HEADER] = { 0, 0, 1, id, length >> 8, length & 0xff, 0x84, 0x80, 5,
				       0x21 | (pts >> 29 & 0xe), pts >> 22 & 0xff, (pts >> 14 & 0xff) | 1, pts >> 7 & 0xff,
				       (pts << 1 & 0xff) | 1 };
	memcpy(h, head, HEADER);
}

/* how the pictures come */
typedef struct Shape {
	const char *name;
	int count;           /* pictures */
	int every;           /* from one to the next, 90 kHz */
	int first, last;     /* their bytes come from so long before their time to so long before it */
	int seconds;
	int bounded;         /* the PES packets have a length */
	int large;
	int other;           /* the packets of the sound have a clock that is 2 s ahead */
	int64_t start;
} Shape;
#define MAX 128
typedef struct Given {
	int64_t pts, dts, late;
	int size, key;
	uint32_t sum;
} Given;
typedef struct Got {
	Given v[MAX * 4];
	int pictures, sounds, empty;
	uint32_t order;      /* of all the packets, in their order */
} Got;

static Stream stream(const Shape *h, Given *want)
{
	Stream s = { 0 };
	uint8_t *pes[MAX];
	int len[MAX], left[MAX];
	int64_t time[MAX];

	for (int i = 0; i < h->count; i++) {
		Bytes b = picture(i, h->large);
		must((pes[i] = av_malloc(b.n + HEADER)) != NULL, "memory");
		time[i] = h->start + 90000 + (int64_t)i * h->every;
		must(!h->bounded || b.n < 65000, "too large for a PES packet with a length");
		header(pes[i], 0xe0, time[i] & (WRAP - 1), h->bounded ? b.n + HEADER - 6 : 0);
		memcpy(pes[i] + HEADER, b.b, b.n);
		len[i] = left[i] = b.n + HEADER;
		want[i] = (Given){ .pts = time[i] & (WRAP - 1), .size = b.n, .key = 1, .sum = av_adler32_update(1, b.b, b.n) };
		av_free(b.b);
	}
	for (int64_t t = h->start; t < h->start + h->seconds * 90000LL; t += STEP) {
		uint8_t sound[HEADER + 4 + 960], none = 0;
		int n = sizeof(sound), zero = 0;

		if (!((t - h->start) / STEP % 20)) {
			tables(&s);
			packet(&s, PCR, 0, t, &none, &zero);
		}
		header(sound, 0xbd, (t + SOON) & (WRAP - 1), sizeof(sound) - 6);
		sound[HEADER] = 960 >> 8;                       /* LPCM of a Blu-ray: 48 kHz, 16 bits, stereo */
		sound[HEADER + 1] = 960 & 0xff;
		sound[HEADER + 2] = 3 << 4 | 1;
		sound[HEADER + 3] = 1 << 6;
		for (int i = 0; i < 960; i++)
			sound[HEADER + 4 + i] = (t / STEP + i * 11) & 0xff;
		for (uint8_t *p = sound; n > 0;) {
			int before = n;
			packet(&s, SND, p == sound, h->other && p == sound ? t + 180000 : -1, p, &n);
			p += before - n;
		}
		for (int i = 0; i < h->count; i++) {
			int64_t from = time[i] - h->first, to = time[i] - h->last;
			int upto = t < from ? len[i] : t >= to ? 0 : len[i] - (int)(len[i] * (t - from) / (to - from));
			while (left[i] > upto)
				packet(&s, VID, left[i] == len[i], -1, pes[i] + len[i] - left[i], &left[i]);
		}
	}
	for (int i = 0; i < h->count; i++) {
		must(!left[i], "a picture is not whole in the stream");
		av_free(pes[i]);
	}
	return s;
}

/* ---- and what comes out of it */
typedef struct Memory {
	const uint8_t *b;
	int64_t n, at;
} Memory;
static int get(void *o, uint8_t *buf, int n)
{
	Memory *m = o;

	n = FFMIN(n, m->n - m->at);
	if (n <= 0)
		return AVERROR_EOF;
	memcpy(buf, m->b + m->at, n);
	m->at += n;
	return n;
}
static int64_t seek(void *o, int64_t at, int whence)
{
	Memory *m = o;

	if (whence == AVSEEK_SIZE)
		return m->n;
	return m->at = whence == SEEK_CUR ? m->at + at : whence == SEEK_END ? m->n + at : at;
}
static void all(AVFormatContext *c, Got *g, int64_t start)
{
	AVPacket *p = av_packet_alloc();
	int64_t now = start;         /* the clock of the stream, by the packets of sound that came */

	memset(g, 0, sizeof(*g));
	g->order = 1;
	while (av_read_frame(c, p) >= 0) {
		int64_t id[4] = { p->stream_index, p->pts, p->dts, p->flags };
		g->order = av_adler32_update(av_adler32_update(g->order, (uint8_t *)id, sizeof(id)), p->data, p->size);
		if (!p->size)
			g->empty++;
		if (c->streams[p->stream_index]->id != VID) {
			now += STEP;
			g->sounds++;
		} else if (g->pictures < MAX * 4) {
			Given *v = &g->v[g->pictures++];
			v->pts = p->pts == AV_NOPTS_VALUE ? -1 : p->pts & (WRAP - 1);
			v->dts = p->dts == AV_NOPTS_VALUE ? -1 : p->dts & (WRAP - 1);
			v->late = v->pts < 0 ? 0 : ((now - v->pts + WRAP / 2) & (WRAP - 1)) - WRAP / 2;
			v->size = p->size;
			v->key = !!(p->flags & AV_PKT_FLAG_KEY);
			v->sum = av_adler32_update(1, p->data, p->size);
		}
		av_packet_unref(p);
	}
	av_packet_free(&p);
}
static void demux(const Stream *s, const Shape *h, int still, int noparse, Got *g, Got *again)
{
	Memory m = { s->o.b, s->o.n, 0 };
	AVFormatContext *c = avformat_alloc_context();
	AVDictionary *o = NULL;
	AVIOContext *io = avio_alloc_context(av_malloc(32768), 32768, 0, &m, get, NULL, seek);

	c->pb = io;
	if (noparse)
		c->flags |= AVFMT_FLAG_NOPARSE;
	if (still)
		av_dict_set(&o, "still_pictures", "1", 0);
	must(avformat_open_input(&c, NULL, av_find_input_format("mpegts"), &o) >= 0, "the stream does not open");
	check(!av_dict_count(o), "options that it does not know", av_dict_count(o), 0);
	av_dict_free(&o);
	avformat_find_stream_info(c, NULL);
	all(c, g, h->start);
	if (again) {
		check(av_seek_frame(c, -1, 0, AVSEEK_FLAG_BYTE) >= 0, "a seek", 0, 1);
		all(c, again, h->start);
	}
	avformat_close_input(&c);
	av_free(io->buffer);
	avio_context_free(&io);
}

static void whole(const Shape *h, const Given *want, const Got *g, int64_t latest)
{
	check(g->pictures == h->count, "pictures", g->pictures, h->count);
	check(g->sounds == h->seconds * 200, "packets of sound", g->sounds, h->seconds * 200);
	check(!g->empty, "empty packets", g->empty, 0);
	for (int i = 0; i < h->count; i++) {
		const Given *v = &g->v[i];
		check(i < g->pictures && v->size == want[i].size && v->sum == want[i].sum, "the bytes of a picture", v->size,
		      want[i].size);
		check(v->pts == want[i].pts, "its time", v->pts, want[i].pts);
		if (type == 0x1b)    /* (FFmpeg has its own for MPEG-2 without a decoding time) */
			check(v->dts == want[i].pts, "its decoding time", v->dts, want[i].pts);
		check(v->key, "a key picture", v->key, 1);
		check(v->late <= latest, "how long after its time it came", v->late, latest);
	}
}

static void test(const Shape *h)
{
	Given want[MAX];
	Stream s = stream(h, want);
	Got *on = av_malloc(sizeof(Got)), *off = av_malloc(sizeof(Got)), *again = av_malloc(sizeof(Got));
	const char *codec = file ? "file" : type == 2 ? "MPEG-2" : "H.264";
	int film = h->every && h->every < 10000;

	must(on && off && again, "memory");
	snprintf(scene, sizeof(scene), "%s, %s", codec, h->name);
	demux(&s, h, 1, 0, on, again);
	whole(h, want, on, LATEST);
	snprintf(scene, sizeof(scene), "%s, %s, after a seek", codec, h->name);
	whole(h, want, again, LATEST);

	snprintf(scene, sizeof(scene), "%s, %s, without the option", codec, h->name);
	demux(&s, h, 0, 0, off, NULL);
	whole(h, want, off, INT64_MAX);
	if (film) {
		demux(&s, h, 1, 0, on, NULL);
		check(on->order == off->order, "the same packets as with it", on->order, off->order);
	} else {
		int64_t waits = h->count > 1 ? h->every - h->first - 9000 : (h->seconds - 2) * 90000LL;
		check(off->v[0].late > waits, "a picture waits for the next one, or the end", off->v[0].late, waits);
	}

	/* a player that puts the pictures together itself: the same bytes, and no packet without any */
	if (!film) {
		int64_t bytes = 0, expected = 0;
		snprintf(scene, sizeof(scene), "%s, %s, no parser", codec, h->name);
		demux(&s, h, 1, 1, on, NULL);
		for (int i = 0; i < on->pictures; i++)
			bytes += on->v[i].size;
		for (int i = 0; i < h->count; i++)
			expected += want[i].size;
		check(bytes == expected, "the bytes of its pictures", bytes, expected);
		check(!on->empty, "empty packets", on->empty, 0);
		check(on->v[0].late <= LATEST, "how long after its time it came", on->v[0].late, LATEST);
	}
	av_free(on);
	av_free(off);
	av_free(again);
	av_free(s.o.b);
}

int main(int argc, char **argv)
{
	static const Shape shapes[] = {
		{ "one picture", 1, 0, 45000, 27000, 8, 0, 0, 0, 0 },
		{ "a picture each second", 6, 90000, 45000, 27000, 8, 0, 0, 0, 0 },
		{ "slides", 3, 180000, 45000, 27000, 8, 0, 0, 0, 0 },
		{ "slides, with the length of each", 3, 180000, 45000, 27000, 8, 1, 0, 0, 0 },
		{ "large slides", 2, 270000, 60000, 9000, 8, 0, 1, 0, 0 },
		{ "slides that come late", 3, 180000, 72000, 900, 8, 0, 0, 0, 0 },
		{ "slides that come late, with another clock", 3, 180000, 72000, 900, 8, 0, 0, 1, 0 },
		{ "slides that come after their time", 3, 180000, 45000, -18000, 8, 0, 0, 0, 0 },
		{ "slides, over the wrap of the clock", 3, 180000, 45000, 27000, 8, 0, 0, 0, WRAP - 110000 },
		{ "a film", 120, 3754, 45000, 41500, 6, 0, 0, 0, 0 },
	};

	av_log_set_level(AV_LOG_QUIET);
	if (argc == 3) {
		type = strtol(argv[1], NULL, 0);
		file = argv[2];
	}
	for (int codec = 0; codec < (file ? 1 : 2); codec++) {
		if (!file)
			type = codec ? 0x1b : 2;
		for (unsigned i = 0; i < FF_ARRAY_ELEMS(shapes); i++)
			if (!shapes[i].large || (!file && type == 0x1b))
				test(&shapes[i]);
	}
	printf("STILL-PICTURES %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
	return failed != 0;
}
