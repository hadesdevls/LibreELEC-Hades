/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2027 LibreELEC Hades
 *
 * tracks_apart: the tracks that nobody plays (AVStream.discard) where each track is in a place of its own, made here in
 * memory: an AVI whose streams are not interleaved (ffmpeg-9999-02), HLS whose languages are playlists of their own
 * (ffmpeg-9999-03) and DASH whose languages are representations (ffmpeg-9999-04); and an MP4 in fragments that is read
 * from several places by turns (ffmpeg-9999-05), which is what each of the last ones is inside. What must be:
 *  - what is not played is not read: not a byte of its part of the file, no segment after the one being read;
 *  - what is played comes as if everything was read, packet by packet;
 *  - a track that is played again goes on from where the others are, also after a jump made without it;
 *  - after a jump back, what follows follows, up to what was read before and through it;
 *  - what is read through the functions of an application is read with the buffer that it gave (ffmpeg-9999-07).
 * Prints "FAIL: ..." lines, then "TRACKS-APART PASSED|FAILED: <n> checks, <n> failed".
 */
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/intreadwrite.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failed;
static char scene[96];
static void check(int ok, const char *what, long long got, long long want)
{
	++checks;
	if (!ok && ++failed <= 200)
		printf("FAIL: %s: %s: %lld, not %lld\n", scene, what, got, want);
}
static void must(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL: %s: %s\n", scene, what);
		exit(2);
	}
}

/* ---- files in memory */
typedef struct File {
	char name[40];
	uint8_t *b;
	size_t n, room;
	int opened;
	int64_t from, to, bytes; /* what was read of it within [from, to) */
	int64_t begins; /* a segment: its first packet, in 1/48000 s */
} File;
static File files[400];
static int nb_files;

static void put(File *f, const void *data, size_t n)
{
	if (f->n + n > f->room) {
		f->room = (f->n + n) * 2;
		f->b = realloc(f->b, f->room);
		if (!f->b)
			exit(2);
	}
	memcpy(f->b + f->n, data, n);
	f->n += n;
}
static void le(File *f, uint32_t v, int n)
{
	for (; n--; v >>= 8)
		put(f, &(uint8_t){ v }, 1);
}
static File *file(const char *name)
{
	File *f = &files[nb_files++];

	snprintf(f->name, sizeof(f->name), "%s", name);
	return f;
}
static void text(File *f, const char *s)
{
	put(f, s, strlen(s));
}
static void forget(void)
{
	while (nb_files)
		free(files[--nb_files].b);
	memset(files, 0, sizeof(files));
}

typedef struct Reader {
	File *f;
	int64_t at, end;
	int moves;
} Reader;
static int give(void *opaque, uint8_t *buf, int n)
{
	Reader *r = opaque;

	n = (int)FFMIN(n, FFMIN(r->end, (int64_t)r->f->n) - r->at);
	if (n <= 0)
		return AVERROR_EOF;
	memcpy(buf, r->f->b + r->at, n);
	r->f->bytes += FFMAX(0, FFMIN(r->at + n, r->f->to) - FFMAX(r->at, r->f->from));
	r->at += n;
	return n;
}
static int64_t go(void *opaque, int64_t to, int whence)
{
	Reader *r = opaque;

	if (whence & AVSEEK_SIZE)
		return r->f->n;
	r->moves += to != r->at;
	return r->at = to;
}
static AVIOContext *reader(File *f, int size)
{
	Reader *r = calloc(1, sizeof(*r));

	r->f = f;
	r->end = INT64_MAX;
	f->opened++;
	return avio_alloc_context(av_malloc(size), size, 0, r, give, NULL, go);
}
static int close_reader(AVFormatContext *s, AVIOContext *pb)
{
	(void)s;
	if (pb) {
		free(pb->opaque);
		av_freep(&pb->buffer);
		avio_context_free(&pb);
	}
	return 0;
}
static int open_reader(AVFormatContext *s, AVIOContext **pb, const char *url, int flags, AVDictionary **options)
{
	const char *name = strrchr(url, '/') ? strrchr(url, '/') + 1 : url;

	(void)s, (void)flags, (void)options;
	for (int i = 0; i < nb_files; i++)
		if (!strcmp(files[i].name, name)) {
			*pb = reader(&files[i], 4096);
			return 0;
		}
	return AVERROR(ENOENT);
}
/* how many times the files whose name begins so were opened; TRACKS_LOG=1 in the environment says which */
static int opened(const char *begin)
{
	int n = 0;

	for (int i = 0; i < nb_files; i++)
		if (!strncmp(files[i].name, begin, strlen(begin))) {
			n += files[i].opened;
			if (getenv("TRACKS_LOG") && files[i].opened)
				printf("%s: %s opened %d\n", scene, files[i].name, files[i].opened);
		}
	return n;
}

/* ---- AVI */
enum { VIDEO, SOUND, OTHER, WORDS, TRACKS };
#define SECONDS 120
/* the chunks of each track: pictures of 1/25 s; sound of 16 bits, two channels, in chunks of half a second; the other
 * language the same; and a track of chunks that count one each, 2 s long */
static int chunks(int track)
{
	return track == VIDEO ? SECONDS * 25 : track == WORDS ? SECONDS / 2 : SECONDS * 2;
}
static int chunk_size(int track, int i)
{
	return track == VIDEO ? 3000 + i * 7919 % 9000 : track == WORDS ? 200 + i % 50 : 96000;
}
static void list(File *f, const char *type, const File *in)
{
	text(f, "LIST");
	le(f, in->n + 4, 4);
	text(f, type);
	put(f, in->b, in->n);
}
/* apart: track after track; if not, all of them in order of time; text: and subtitles, which are a chunk with a file */
static File *avi(int apart, int text_)
{
	static const char gab2[] = "GAB2\0\2\0\2\0\0\0\0\0\4\0\0\0\0";
	static const char srt[] = "1\n00:00:10,000 --> 00:00:11,000\nOne\n\n2\n00:00:35,000 --> 00:00:36,000\nTwo\n\n"
				  "3\n00:00:45,000 --> 00:00:46,000\nThree\n\n";
	static File strl, hdrl, movi, idx, all;
	File *f = file("film.avi");
	int at[TRACKS] = { 0 };
	char name[16];

	strl.n = hdrl.n = movi.n = idx.n = all.n = 0;
	text(&hdrl, "avih");
	le(&hdrl, 56, 4);
	le(&hdrl, 40000, 4);
	le(&hdrl, 0, 4);
	le(&hdrl, 0, 4);
	le(&hdrl, 0x10 | (apart ? 0x20 : 0x100), 4); /* an index, which must be used */
	le(&hdrl, chunks(VIDEO), 4);
	le(&hdrl, 0, 4);
	le(&hdrl, TRACKS + text_, 4);
	le(&hdrl, 0, 4);
	le(&hdrl, 640, 4);
	le(&hdrl, 480, 4);
	for (int i = 0; i < 4; i++)
		le(&hdrl, 0, 4);
	for (int t = 0; t < TRACKS; t++) {
		const int sound = t == SOUND || t == OTHER;

		strl.n = 0;
		text(&strl, "strh");
		le(&strl, 56, 4);
		text(&strl, t == VIDEO ? "vids" : sound ? "auds" : "vids");
		text(&strl, sound ? "\1\1\1\1" : "apch");
		for (int i = 0; i < 3; i++)
			le(&strl, 0, 4);
		le(&strl, t == WORDS ? 2 : 1, 4);
		le(&strl, sound ? 48000 : t == VIDEO ? 25 : 1, 4);
		le(&strl, 0, 4);
		le(&strl, sound ? SECONDS * 48000 : chunks(t), 4);
		le(&strl, 0, 4);
		le(&strl, 0, 4);
		le(&strl, sound ? 4 : 0, 4);
		le(&strl, 0, 4);
		le(&strl, 0, 4);
		text(&strl, "strf");
		if (sound) {
			le(&strl, 16, 4);
			le(&strl, 1, 2);
			le(&strl, 2, 2);
			le(&strl, 48000, 4);
			le(&strl, 192000, 4);
			le(&strl, 4, 2);
			le(&strl, 16, 2);
		} else {
			le(&strl, 40, 4);
			le(&strl, 40, 4);
			le(&strl, 640, 4);
			le(&strl, 480, 4);
			le(&strl, 1, 2);
			le(&strl, 24, 2);
			text(&strl, "apch");
			for (int i = 0; i < 5; i++)
				le(&strl, 0, 4);
		}
		list(&hdrl, "strl", &strl);
	}
	if (text_) {
		strl.n = 0;
		text(&strl, "strh");
		le(&strl, 56, 4);
		text(&strl, "txts");
		for (int i = 0; i < 13; i++)
			le(&strl, i == 4 || i == 5 || i == 7, 4);
		text(&strl, "strf");
		le(&strl, 0, 4);
		list(&hdrl, "strl", &strl);
	}
	list(&all, "hdrl", &hdrl);
	f->from = 0;
	while (1) {
		int next = -1;
		double low = 1e9;

		for (int t = 0; t < TRACKS; t++) {
			const double time = at[t] * (double)SECONDS / chunks(t);

			if (at[t] < chunks(t) && (apart ? next < 0 : time < low)) {
				next = t;
				low = time;
			}
		}
		if (next < 0)
			break;
		/* (the part of the file of the other language, where it is apart) */
		if (next == OTHER && !at[next])
			f->from = movi.n;
		snprintf(name, sizeof(name), "%02d%s", next, next == SOUND || next == OTHER ? "wb" : "dc");
		text(&idx, name);
		le(&idx, 0x10, 4);
		le(&idx, movi.n + 4, 4);
		le(&idx, chunk_size(next, at[next]), 4);
		text(&movi, name);
		le(&movi, chunk_size(next, at[next]), 4);
		for (int i = 0; i < chunk_size(next, at[next]); i++)
			put(&movi, &(uint8_t){ next * 50 + at[next] + i / 100 }, 1);
		if (movi.n & 1)
			put(&movi, "", 1);
		if (next == OTHER)
			f->to = movi.n;
		at[next]++;
	}
	if (text_) {
		const int size = sizeof(gab2) + sizeof(srt) - 1;

		snprintf(name, sizeof(name), "%02dtx", TRACKS);
		text(&idx, name);
		le(&idx, 0x10, 4);
		le(&idx, movi.n + 4, 4);
		le(&idx, size, 4);
		text(&movi, name);
		le(&movi, size, 4);
		put(&movi, gab2, sizeof(gab2)); /* (its last 0 too) */
		put(&movi, srt, sizeof(srt) - 1);
		if (movi.n & 1)
			put(&movi, "", 1);
	}
	f->from += 12 + all.n + 12;
	f->to += 12 + all.n + 12;
	list(&all, "movi", &movi);
	text(&all, "idx1");
	le(&all, idx.n, 4);
	put(&all, idx.b, idx.n);
	text(f, "RIFF");
	le(f, all.n + 4, 4);
	text(f, "AVI ");
	put(f, all.b, all.n);
	return f;
}

typedef struct Got {
	int64_t time, place; /* in milliseconds, in the file */
	int track, size;
} Got;
/* what comes out from here on, up to a time */
static int collect(AVFormatContext *f, Got *got, int most, double until)
{
	AVPacket *p = av_packet_alloc();
	int n = 0;

	while (n < most && av_read_frame(f, p) >= 0) {
		const AVStream *st = f->streams[p->stream_index];

		got[n].time = p->dts == AV_NOPTS_VALUE ? -1 : av_rescale_q(p->dts, st->time_base, (AVRational){ 1, 1000 });
		got[n].track = p->stream_index;
		got[n].size = p->size;
		got[n].place = p->pos;
		av_packet_unref(p);
		if (got[n++].time >= until * 1000)
			break;
	}
	av_packet_free(&p);
	return n;
}
static int64_t first(const Got *got, int n, int track)
{
	for (int i = 0; i < n; i++)
		if (got[i].track == track)
			return got[i].time;
	return -1;
}
static int count(const Got *got, int n, int track)
{
	int found = 0;

	for (int i = 0; i < n; i++)
		found += got[i].track == track;
	return found;
}
static void near(const char *what, int64_t got, int64_t want, int64_t by)
{
	check(got >= want - by && got <= want + by, what, got, want);
}

static Got all_of_it[200000], got[200000];
static AVFormatContext *open_avi(File *f)
{
	AVFormatContext *s = avformat_alloc_context();

	s->pb = reader(f, 4096);
	must(avformat_open_input(&s, NULL, NULL, NULL) >= 0, "it does not open");
	must(s->nb_streams >= TRACKS, "its tracks are not these");
	return s;
}
static void close_avi(AVFormatContext *s)
{
	AVIOContext *pb = s->pb;

	avformat_close_input(&s);
	close_reader(NULL, pb);
}
static void test_avi(void)
{
	AVFormatContext *s;
	int64_t apart = -1;
	int n, every, left = 0, moves;
	File *f;

	snprintf(scene, sizeof(scene), "AVI in order of time");
	s = open_avi(avi(0, 0));
	must(av_opt_get_int(s, "non_interleaved", AV_OPT_SEARCH_CHILDREN, &apart) >= 0, "it does not say how it is read");
	check(apart == 0, "non_interleaved", apart, 0);
	close_avi(s);
	forget();

	snprintf(scene, sizeof(scene), "AVI, its tracks apart");
	f = avi(1, 0);
	s = open_avi(f);
	must(av_opt_get_int(s, "non_interleaved", AV_OPT_SEARCH_CHILDREN, &apart) >= 0, "it does not say how it is read");
	check(apart == 1, "non_interleaved", apart, 1);
	check(av_opt_set_int(s, "non_interleaved", 0, AV_OPT_SEARCH_CHILDREN) < 0, "it can be set", 1, 0);
	every = collect(s, all_of_it, FF_ARRAY_ELEMS(all_of_it), 1e9);
	moves = ((Reader *)s->pb->opaque)->moves;
	check(count(all_of_it, every, VIDEO) == chunks(VIDEO), "the pictures", count(all_of_it, every, VIDEO), chunks(VIDEO));
	check(count(all_of_it, every, OTHER) == SECONDS * 2 * 24, "the other language", count(all_of_it, every, OTHER), SECONDS * 48);
	close_avi(s);

	/* without the other language: the rest is the same, and it is not read */
	snprintf(scene, sizeof(scene), "AVI, a track that nobody plays");
	s = open_avi(f);
	f->bytes = 0;
	s->streams[OTHER]->discard = AVDISCARD_ALL;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 1e9);
	for (int i = 0; i < every; i++)
		if (all_of_it[i].track != OTHER) {
			if (left >= n || memcmp(&all_of_it[i], &got[left], sizeof(Got)))
				break;
			left++;
		}
	check(left == n && n == every - SECONDS * 48, "the packets of the others, the same", left, every - SECONDS * 48);
	/* (the end of the track before it is read with what is after it, once) */
	check(f->bytes <= 4096, "the bytes read of it", f->bytes, 4096);
	check(((Reader *)s->pb->opaque)->moves < moves * 3 / 4, "the moves in the file", ((Reader *)s->pb->opaque)->moves, moves * 3 / 4);

	/* ... after a jump, and played again from there, in step */
	must(av_seek_frame(s, -1, 30 * AV_TIME_BASE, AVSEEK_FLAG_BACKWARD) >= 0, "no jump");
	n = collect(s, got, FF_ARRAY_ELEMS(got), 40);
	near("the jump", got[0].time, 30000, 500);
	check(f->bytes <= 4096, "the bytes read of it after a jump", f->bytes, 4096);
	s->streams[OTHER]->discard = AVDISCARD_DEFAULT;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 50);
	near("where it goes on", first(got, n, OTHER), 40000, 500);
	check(count(got, n, OTHER) >= 24 * 19, "its packets", count(got, n, OTHER), 24 * 19);
	/* ... and let go in the middle of a chunk of its, of 24 packets */
	while (n = collect(s, got, 1, 1e9), got[0].track != OTHER)
		;
	n = collect(s, got, 30, 1e9);
	s->streams[OTHER]->discard = AVDISCARD_ALL;
	f->bytes = 0;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 60);
	check(!f->bytes && !count(got, n, OTHER), "what comes of it, let go in the middle of a chunk", f->bytes, 0);
	s->streams[OTHER]->discard = AVDISCARD_DEFAULT;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 70);
	near("where it goes on then", first(got, n, OTHER), 60000, 500);
	for (int i = 1, last = -1; i < n; i++)
		if (got[i].track == OTHER) {
			if (last >= 0 && got[i].time < got[last].time)
				check(0, "its packets in order", got[i].time, got[last].time);
			last = i;
		}
	/* the one whose chunks count one each */
	s->streams[WORDS]->discard = AVDISCARD_ALL;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 90);
	check(!count(got, n, WORDS), "the packets of the other kind", count(got, n, WORDS), 0);
	s->streams[WORDS]->discard = AVDISCARD_DEFAULT;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 100);
	near("where the other kind goes on", first(got, n, WORDS), 91000, 2000);
	/* nothing at all: the end, and not an endless loop */
	for (int t = 0; t < TRACKS; t++)
		s->streams[t]->discard = AVDISCARD_ALL;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 1e9);
	check(!n, "the packets with nothing played", n, 0);
	close_avi(s);
	forget();

	/* its subtitles come whole in the first chunk, whoever wants them then */
	snprintf(scene, sizeof(scene), "AVI, its subtitles wanted later");
	s = open_avi(avi(1, 1));
	must(s->nb_streams == TRACKS + 1 && s->streams[TRACKS]->codecpar->codec_type == AVMEDIA_TYPE_SUBTITLE, "no subtitles");
	s->streams[TRACKS]->discard = AVDISCARD_ALL;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 30);
	check(!count(got, n, TRACKS), "the subtitles that nobody wants", count(got, n, TRACKS), 0);
	s->streams[TRACKS]->discard = AVDISCARD_DEFAULT;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 50);
	check(count(got, n, TRACKS) >= 2, "the subtitles that are wanted", count(got, n, TRACKS), 2);
	close_avi(s);
	forget();
}

/* ---- the streams of HLS and DASH: real ones, of a picture that changes and a tone */
typedef struct Coded {
	AVPacket *p[4000];
	int n;
	AVCodecContext *c;
} Coded;
static Coded picture, sound;
static void encode(Coded *to, enum AVCodecID id)
{
	const AVCodec *codec = avcodec_find_encoder(id);
	AVCodecContext *c = avcodec_alloc_context3(codec);
	AVFrame *f = av_frame_alloc();
	const int video = codec && codec->type == AVMEDIA_TYPE_VIDEO;
	int more = 1;

	must(codec && c && f, "no encoder");
	if (video) {
		c->width = f->width = 64;
		c->height = f->height = 64;
		c->pix_fmt = f->format = AV_PIX_FMT_YUV420P;
		c->time_base = (AVRational){ 1, 25 };
		c->framerate = (AVRational){ 25, 1 };
		c->gop_size = 25;
	} else {
		c->sample_rate = f->sample_rate = 48000;
		c->sample_fmt = f->format = AV_SAMPLE_FMT_S16;
		av_channel_layout_default(&c->ch_layout, 1);
		av_channel_layout_default(&f->ch_layout, 1);
		c->time_base = (AVRational){ 1, 48000 };
		c->bit_rate = 64000;
	}
	c->flags |= AV_CODEC_FLAG_GLOBAL_HEADER | AV_CODEC_FLAG_BITEXACT;
	must(avcodec_open2(c, codec, NULL) >= 0, "the encoder does not open");
	f->nb_samples = c->frame_size;
	must(av_frame_get_buffer(f, 0) >= 0, "no frame");
	for (int i = 0; more; i++) {
		const int samples = video ? 1 : c->frame_size;

		more = (int64_t)i * samples < (int64_t)60 * (video ? 25 : 48000);
		must(av_frame_make_writable(f) >= 0, "no frame");
		f->pts = (int64_t)i * samples;
		if (video) {
			for (int y = 0; y < 64; y++)
				memset(f->data[0] + y * f->linesize[0], 16 + (i * 3 + y) % 200, 64);
			for (int y = 0; y < 32; y++) {
				memset(f->data[1] + y * f->linesize[1], 128, 32);
				memset(f->data[2] + y * f->linesize[2], 128, 32);
			}
		} else
			for (int k = 0; k < samples; k++)
				((int16_t *)f->data[0])[k] = ((i * samples + k) % 100) * 200 - 10000;
		must(avcodec_send_frame(c, more ? f : NULL) >= 0, "it does not encode");
		while (1) {
			AVPacket *p = av_packet_alloc();

			if (avcodec_receive_packet(c, p) < 0) {
				av_packet_free(&p);
				break;
			}
			if (!p->duration)
				p->duration = samples;
			to->p[to->n++] = p;
		}
	}
	to->c = c;
	av_frame_free(&f);
}

#define FRAGMENTED "empty_moov+frag_custom+default_base_moof"
static File *out;
/* a file in one piece is gone back in, to write how long its samples are; the others are only written on */
static int goes_back;
static size_t at;
static int take(void *opaque, const uint8_t *buf, int n)
{
	const size_t over = goes_back ? FFMIN(out->n - at, (size_t)n) : 0;

	(void)opaque;
	if (over)
		memcpy(out->b + at, buf, over);
	put(out, buf + over, n - over);
	at += n;
	return n;
}
static int64_t to_place(void *opaque, int64_t to, int whence)
{
	(void)opaque;
	if (whence & AVSEEK_SIZE)
		return (int64_t)out->n;
	if (to != (int64_t)out->n && (!goes_back || to < 0 || to > (int64_t)out->n))
		return AVERROR(ENOSYS);
	return at = to;
}
/* <name>.<extension>, or a file for each segment of 4 seconds, <name><number>.<extension> (-1: the head of an MP4) */
static File *segment_file(const char *name, int number, const char *extension, int segments)
{
	char path[40];

	if (segments)
		snprintf(path, sizeof(path), "%s%d.%s", name, number, extension);
	else
		snprintf(path, sizeof(path), "%s.%s", name, extension);
	return file(path);
}
/* ONE_PIECE: an MP4 as most are, one track after the other */
enum { ONE_FILE, SEGMENTS, ONE_PIECE };
static void write_track(const Coded *from, const Coded *with, const char *format, const char *flags, const char *name,
			const char *extension, int segments)
{
	const int cut = segments != ONE_PIECE;
	const Coded *const all[2] = { from, with };
	AVFormatContext *s = NULL;
	AVDictionary *options = NULL;
	int segment = 0, next[2] = { 0 };

	segments = segments == SEGMENTS;
	goes_back = !cut;
	at = 0;
	must(avformat_alloc_output_context2(&s, NULL, format, NULL) >= 0, "no muxer");
	s->flags |= AVFMT_FLAG_BITEXACT;
	for (int k = 0; k < 2 && all[k]; k++) {
		AVStream *st = avformat_new_stream(s, NULL);

		avcodec_parameters_from_context(st->codecpar, all[k]->c);
		st->time_base = all[k]->c->time_base;
	}
	s->pb = avio_alloc_context(av_malloc(4096), 4096, 1, NULL, NULL, take, to_place);
	if (flags)
		av_dict_set(&options, "movflags", flags, 0);
	out = segment_file(name, flags ? -1 : 0, extension, segments);
	must(avformat_write_header(s, &options) >= 0, "no head");
	av_dict_free(&options);
	if (segments && flags) {
		avio_flush(s->pb);
		out = segment_file(name, 0, extension, segments);
	}
	while (1) {
		AVPacket *p;
		int k = next[0] < from->n ? 0 : 1;

		if (cut && with && next[0] < from->n && next[1] < with->n &&
		    av_compare_ts(with->p[next[1]]->pts, with->c->time_base, from->p[next[0]]->pts, from->c->time_base) < 0)
			k = 1;
		if (!all[k] || next[k] >= all[k]->n)
			break;
		p = av_packet_clone(all[k]->p[next[k]++]);
		if (cut && !k && p->pts * av_q2d(from->c->time_base) >= 4 * (segment + 1) && p->flags & AV_PKT_FLAG_KEY) {
			segment++;
			av_write_frame(s, NULL);
			avio_flush(s->pb);
			if (segments) {
				out = segment_file(name, segment, extension, segments);
				out->begins = av_rescale_q(p->pts, from->c->time_base, (AVRational){ 1, 48000 });
			}
		}
		av_packet_rescale_ts(p, all[k]->c->time_base, s->streams[k]->time_base);
		p->stream_index = k;
		must(av_write_frame(s, p) >= 0, "it does not write");
		av_packet_free(&p);
	}
	must(av_write_trailer(s) >= 0, "no end");
	av_freep(&s->pb->buffer);
	avio_context_free(&s->pb);
	avformat_free_context(s);
}

static void playlist(const char *name, const char *segment, int head, const char *extension)
{
	File *f = file(name);
	char line[120];

	text(f, "#EXTM3U\n#EXT-X-VERSION:7\n#EXT-X-TARGETDURATION:4\n#EXT-X-MEDIA-SEQUENCE:0\n#EXT-X-PLAYLIST-TYPE:VOD\n");
	if (head) {
		snprintf(line, sizeof(line), "#EXT-X-MAP:URI=\"%s-1.%s\"\n", segment, extension);
		text(f, line);
	}
	for (int i = 0; i < 15; i++) {
		snprintf(line, sizeof(line), "#EXTINF:4.0,\n%s%d.%s\n", segment, i, extension);
		text(f, line);
	}
	text(f, "#EXT-X-ENDLIST\n");
}

static AVFormatContext *open_list(const char *name)
{
	AVFormatContext *s = avformat_alloc_context();

	s->io_open = open_reader;
	s->io_close2 = close_reader;
	must(avformat_open_input(&s, name, NULL, NULL) >= 0, "it does not open");
	must(avformat_find_stream_info(s, NULL) >= 0, "its tracks are not known");
	return s;
}

/* video, three languages of the sound, and two of words if there are; in_one: each of them in one file */
static void test_lists(const char *name, const char *main_name, int nb_words, int in_one)
{
	AVFormatContext *s;
	const int nb = 4 + nb_words;
	int n, before, words_before, was, V = -1, S[3], W[2], sounds = 0, texts = 0;

	snprintf(scene, sizeof(scene), "%s", name);
	for (int i = 0; i < nb_files; i++) {
		files[i].opened = 0;
		files[i].from = files[i].bytes = 0;
		files[i].to = INT64_MAX;
	}
	s = open_list(main_name);
	must((int)s->nb_streams == nb, "its tracks are not these");
	for (int i = 0; i < nb; i++)
		switch (s->streams[i]->codecpar->codec_type) {
		case AVMEDIA_TYPE_VIDEO: V = i; break;
		case AVMEDIA_TYPE_AUDIO: S[sounds++] = i; break;
		default: W[texts++] = i; break;
		}
	must(V >= 0 && sounds == 3 && texts == nb_words, "its tracks are not these");
	/* the words read from the start, and the three languages; then only the first one */
	for (int i = 0; i < nb_words; i++)
		s->streams[W[i]]->discard = AVDISCARD_DEFAULT;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 9);
	for (int i = 0; i < nb_words; i++)
		check(count(got, n, W[i]) >= 2, "the words", count(got, n, W[i]), 2);
	for (int i = 0; i < 3; i++)
		check(count(got, n, S[i]) > 150, "each language", count(got, n, S[i]), 150);
	for (int i = 0; i < nb; i++)
		if (i != V && i != S[0])
			s->streams[i]->discard = AVDISCARD_ALL;
	/* (to the end of the segment that was being read) */
	n = collect(s, got, FF_ARRAY_ELEMS(got), 13);
	before = opened("b") + opened("c");
	words_before = opened("w");
	n = collect(s, got, FF_ARRAY_ELEMS(got), 30);
	check(count(got, n, V) > 400 && count(got, n, S[0]) > 680, "what is played", count(got, n, V), 425);
	check(count(got, n, V) + count(got, n, S[0]) == n, "the packets of what is not played",
	      n - count(got, n, V) - count(got, n, S[0]), 0);
	check(opened("b") + opened("c") == before, "the segments opened of what is not played", opened("b") + opened("c"), before);
	check(opened("w") == words_before, "the segments opened of the words", opened("w"), words_before);
	/* (each list, and what is read ahead of 9 s) */
	check(words_before <= nb_words * 5, "the segments of the words, up to where they were let go", words_before, nb_words * 5);

	/* played again without a jump: from here */
	s->streams[S[1]]->discard = AVDISCARD_DEFAULT;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 40);
	near("where the second language goes on", first(got, n, S[1]), 30000, in_one ? 1500 : 4200);
	check(count(got, n, S[1]) > 380, "its packets", count(got, n, S[1]), 380);
	for (int i = 0, last = -1; i < n; i++)
		if (got[i].track == S[1]) {
			if (last >= 0 && got[i].time <= got[last].time)
				check(0, "its packets in order", got[i].time, got[last].time);
			last = i;
		}

	/* a jump, with what is not played left alone, and the third language from there */
	was = opened("c");
	must(av_seek_frame(s, -1, 12 * AV_TIME_BASE, AVSEEK_FLAG_BACKWARD) >= 0, "no jump");
	n = collect(s, got, FF_ARRAY_ELEMS(got), 16);
	near("the jump", first(got, n, V), 12000, 4200);
	check(opened("c") == was, "the segments opened by a jump of what is not played", opened("c"), was);
	s->streams[S[0]]->discard = AVDISCARD_ALL;
	s->streams[S[2]]->discard = AVDISCARD_DEFAULT;
	n = collect(s, got, FF_ARRAY_ELEMS(got), 24);
	near("where the third language goes on", first(got, n, S[2]), 16000, in_one ? 1500 : 4200);
	/* and as Kodi does it: the choice, and then a jump to where it is */
	s->streams[S[2]]->discard = AVDISCARD_ALL;
	s->streams[S[0]]->discard = AVDISCARD_DEFAULT;
	must(av_seek_frame(s, -1, 24 * AV_TIME_BASE, AVSEEK_FLAG_BACKWARD) >= 0, "no jump");
	n = collect(s, got, FF_ARRAY_ELEMS(got), 32);
	near("the first language after a jump", first(got, n, S[0]), 24000, 4200);
	/* the words again */
	if (nb_words) {
		s->streams[W[1]]->discard = AVDISCARD_DEFAULT;
		n = collect(s, got, FF_ARRAY_ELEMS(got), 44);
		near("where the words go on", first(got, n, W[1]), 33000, 2000);
		check(count(got, n, W[1]) >= 5, "the words", count(got, n, W[1]), 5);
		must(av_seek_frame(s, -1, 8 * AV_TIME_BASE, AVSEEK_FLAG_BACKWARD) >= 0, "no jump");
		n = collect(s, got, FF_ARRAY_ELEMS(got), 20);
		near("the words after a jump", first(got, n, W[1]), 8000, 2000);
	}
	avformat_close_input(&s);
}

static void master(int words)
{
	File *f = file("film.m3u8");

	text(f, "#EXTM3U\n#EXT-X-VERSION:7\n"
		"#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"s\",NAME=\"a\",LANGUAGE=\"en\",DEFAULT=YES,AUTOSELECT=YES,URI=\"a.m3u8\"\n"
		"#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"s\",NAME=\"b\",LANGUAGE=\"es\",AUTOSELECT=YES,URI=\"b.m3u8\"\n"
		"#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"s\",NAME=\"c\",LANGUAGE=\"fr\",AUTOSELECT=YES,URI=\"c.m3u8\"\n");
	if (words)
		text(f, "#EXT-X-MEDIA:TYPE=SUBTITLES,GROUP-ID=\"w\",NAME=\"w\",LANGUAGE=\"en\",AUTOSELECT=YES,URI=\"w.m3u8\"\n"
			"#EXT-X-MEDIA:TYPE=SUBTITLES,GROUP-ID=\"w\",NAME=\"x\",LANGUAGE=\"es\",AUTOSELECT=YES,URI=\"wx.m3u8\"\n");
	text(f, "#EXT-X-STREAM-INF:BANDWIDTH=1000000,RESOLUTION=64x64,AUDIO=\"s\"");
	text(f, words ? ",SUBTITLES=\"w\"\nv.m3u8\n" : "\nv.m3u8\n");
}
static void words(const char *name)
{
	char path[40], line[120];

	for (int i = 0; i < 15; i++) {
		snprintf(path, sizeof(path), "%s%d.vtt", name, i);
		File *f = file(path);

		text(f, "WEBVTT\n\n");
		for (int t = i * 4; t < i * 4 + 4; t += 2) {
			snprintf(line, sizeof(line), "00:00:%02d.000 --> 00:00:%02d.900\nwords %d\n\n", t, t + 1, t);
			text(f, line);
		}
	}
}

static void hls(int mp4)
{
	const char *const extension = mp4 ? "m4s" : "ts", *const names[] = { "v", "a", "b", "c" };
	const char *const flags = mp4 ? FRAGMENTED : NULL;
	char path[40];

	for (int i = 0; i < 4; i++) {
		write_track(i ? &sound : &picture, NULL, mp4 ? "mp4" : "mpegts", flags, names[i], extension, 1);
		snprintf(path, sizeof(path), "%s.m3u8", names[i]);
		playlist(path, names[i], mp4, extension);
	}
	playlist("w.m3u8", "w", 0, "vtt");
	playlist("wx.m3u8", "wx", 0, "vtt");
	words("w");
	words("wx");
	master(1);
	test_lists(mp4 ? "HLS of MP4" : "HLS of MPEG-TS", "film.m3u8", 2, 0);
	forget();
}

/* The segments of a track as one file: its head, a 'sidx' that says where each one is, and they */
static File *join(const char *name)
{
	File one = { 0 }, *f;
	char path[40];
	int head = -1, first_one = -1, nb = 0;

	snprintf(path, sizeof(path), "%s-1.m4s", name);
	for (int i = 0; i < nb_files; i++)
		if (!strcmp(files[i].name, path))
			head = i;
	must(head >= 0, "no head");
	first_one = head + 1;
	while (first_one + nb < nb_files && !strncmp(files[first_one + nb].name, name, 1))
		nb++;
	put(&one, files[head].b, files[head].n);
#define BE(v, n) for (int k = (n); k--;) put(&one, &(uint8_t){ (uint32_t)(v) >> 8 * k }, 1)
	BE(32 + 12 * nb, 4);
	text(&one, "sidx");
	BE(0, 4);
	BE(1, 4);
	BE(48000, 4);
	BE(0, 4);
	BE(0, 4);
	BE(0, 2);
	BE(nb, 2);
	for (int i = 0; i < nb; i++) {
		const int64_t ends = i + 1 < nb ? files[first_one + i + 1].begins : 60 * 48000;

		BE(files[first_one + i].n, 4);
		BE(ends - files[first_one + i].begins, 4);
		BE(0x90000000, 4);
	}
#undef BE
	for (int i = 0; i < nb; i++)
		put(&one, files[first_one + i].b, files[first_one + i].n);
	snprintf(path, sizeof(path), "%s.mp4", name);
	f = file(path);
	f->b = one.b;
	f->n = one.n;
	f->room = one.room;
	return f;
}

/* One after another: to each time, and what is read from there on for so many seconds */
static void test_buffer(void)
{
	AVFormatContext *s = avformat_alloc_context();
	AVIOContext *pb;

	snprintf(scene, sizeof(scene), "MP4 whose tracks are one after the other");
	write_track(&picture, &sound, "mp4", NULL, "one", "mp4", ONE_PIECE);
	s->pb = pb = reader(out, 4096);
	must(avformat_open_input(&s, "smb://host/one.mp4", NULL, NULL) >= 0, "it does not open");
	check(avformat_index_get_entries_count(s->streams[1]) == sound.n, "the samples that are known",
	      avformat_index_get_entries_count(s->streams[1]), sound.n);
	check(pb->buffer_size == 4096, "its buffer", pb->buffer_size, 4096);
	avformat_close_input(&s);
	close_reader(NULL, pb);
	forget();
}
static void test_jumps(const char *what, File *f, const char *use_mfra)
{
	/* (in milliseconds; to half a second after a fragment begins, whose sound begins a moment after its picture) */
	static const int jumps[][2] = { { 0, 5000 }, { 48500, 3000 }, { 40000, 6000 }, { 40000, 3000 },
					 { 11000, 20000 }, { 25000, 25000 }, { 50000, 9000 }, { 2000, 50000 }, { 30000, 29000 } };
	AVFormatContext *s = avformat_alloc_context();
	AVDictionary *options = NULL;
	AVIOContext *pb;

	snprintf(scene, sizeof(scene), "%s", what);
	s->pb = pb = reader(f, 4096);
	av_dict_set(&options, "use_mfra_for", use_mfra, 0);
	must(avformat_open_input(&s, NULL, NULL, &options) >= 0, "it does not open");
	av_dict_free(&options);
	must(s->nb_streams == 2, "its tracks are not these");
	for (size_t i = 0; i < FF_ARRAY_ELEMS(jumps); i++) {
		const int from = jumps[i][0], to = from + jumps[i][1];
		int64_t last[2] = { -1, -1 };
		int n, gaps = 0;

		snprintf(scene, sizeof(scene), "%s, jump %zu, %d ms", what, i, from);
		must(av_seek_frame(s, 0, av_rescale_q(from, (AVRational){ 1, 1000 }, s->streams[0]->time_base),
				   AVSEEK_FLAG_BACKWARD) >= 0, "no jump");
		n = collect(s, got, FF_ARRAY_ELEMS(got), to / 1000.0);
		for (int k = 0; k < n; k++) {
			const int t = got[k].track;

			if (last[t] < 0)
				near(t ? "the sound" : "the picture", got[k].time, from, 1100);
			else if (got[k].time <= last[t] || got[k].time > last[t] + 60)
				gaps++;
			last[t] = got[k].time;
		}
		check(!gaps, "the packets that do not follow the one before", gaps, 0);
		near("the last picture", last[0], to, 200);
		/* (the demuxer takes up to a second of a track before the other) */
		near("the last sound", last[1], to, 1100);
	}
	avformat_close_input(&s);
	close_reader(NULL, pb);
	forget();
}
/* The sound of a segment `by` samples later */
static void later(File *f, int64_t by)
{
	static const uint8_t type[] = { 't', 'f', 'd', 't', 1, 0, 0, 0 };
	size_t i = 0;

	/* (the second one of its moof: the picture is the first track) */
	for (int k = 0; k < 2; k++)
		for (i += !!k; i + 16 <= f->n && memcmp(f->b + i, type, sizeof(type)); i++)
			;
	must(i + 16 <= f->n, "no time of the sound");
	AV_WB64(f->b + i + 8, AV_RB64(f->b + i + 8) + by);
}
static void test_fragments(void)
{
	AVFormatContext *s;
	AVIOContext *pb;

	/* with an index that says where each begins, and with one that says it of each track */
	write_track(&picture, &sound, "mp4", FRAGMENTED, "f", "m4s", SEGMENTS);
	test_jumps("MP4 in fragments", join("f"), NULL);
	write_track(&picture, &sound, "mp4", FRAGMENTED, "f", "mp4", ONE_FILE);
	test_jumps("MP4 in fragments, each track in its index", out, "pts");

	/* a moment without sound between two fragments that were read is no fragment that was not */
	snprintf(scene, sizeof(scene), "MP4 in fragments, without sound from 16 to 18 s");
	write_track(&picture, &sound, "mp4", FRAGMENTED, "f", "m4s", SEGMENTS);
	for (int i = 0; i < nb_files; i++)
		if (files[i].begins >= 16 * 48000)
			later(&files[i], 2 * 48000);
	s = avformat_alloc_context();
	s->pb = pb = reader(join("f"), 4096);
	must(avformat_open_input(&s, NULL, NULL, NULL) >= 0, "it does not open");
	collect(s, got, FF_ARRAY_ELEMS(got), 30);
	must(av_seek_frame(s, 0, av_rescale_q(35, (AVRational){ 1, 2 }, s->streams[0]->time_base), AVSEEK_FLAG_BACKWARD) >= 0,
	     "no jump");
	near("the sound at 17.5 s", first(got, collect(s, got, FF_ARRAY_ELEMS(got), 20), 1), 15990, 50);
	avformat_close_input(&s);
	close_reader(NULL, pb);
	forget();
}

static void dash(int in_one)
{
	static const char *const names[] = { "v", "a", "b", "c" };
	File *f = file("film.mpd");
	char line[500];

	text(f, "<?xml version=\"1.0\"?>\n<MPD xmlns=\"urn:mpeg:dash:schema:mpd:2011\" type=\"static\" "
		"mediaPresentationDuration=\"PT60S\" minBufferTime=\"PT2S\" profiles=\"urn:mpeg:dash:profile:isoff-main:2011\">\n"
		"<Period start=\"PT0S\" duration=\"PT60S\">\n");
	for (int i = 0; i < 4; i++) {
		snprintf(line, sizeof(line), "<AdaptationSet contentType=\"%s\" lang=\"%s\"><Representation id=\"%d\" "
			 "mimeType=\"%s/mp4\" codecs=\"%s\" bandwidth=\"%d\">", i ? "audio" : "video", names[i], i,
			 i ? "audio" : "video", i ? "mp4a.6B" : "mp4v.61", i ? 64000 : 500000);
		text(f, line);
		if (in_one)
			snprintf(line, sizeof(line), "<BaseURL>%s.mp4</BaseURL>", names[i]);
		else
			snprintf(line, sizeof(line), "<SegmentTemplate timescale=\"1\" duration=\"4\" startNumber=\"0\" "
				 "initialization=\"%s-1.m4s\" media=\"%s$Number$.m4s\"/>", names[i], names[i]);
		text(f, line);
		text(f, "</Representation></AdaptationSet>\n");
	}
	text(f, "</Period></MPD>\n");
	for (int i = 0; i < 4; i++) {
		write_track(i ? &sound : &picture, NULL, "mp4", FRAGMENTED, names[i], "m4s", 1);
		if (in_one)
			join(names[i]);
	}
	test_lists(in_one ? "DASH, a file for each language" : "DASH of segments", "film.mpd", 0, in_one);
	forget();
}

int main(void)
{
	av_log_set_level(getenv("TRACKS_LOG") ? AV_LOG_DEBUG : AV_LOG_QUIET);
	test_avi();
	encode(&picture, AV_CODEC_ID_MPEG2VIDEO);
	encode(&sound, AV_CODEC_ID_MP2);
	test_buffer();
	test_fragments();
	hls(0);
	hls(1);
	dash(0);
	dash(1);
	for (Coded *c = &picture; c; c = c == &picture ? &sound : NULL) {
		while (c->n)
			av_packet_free(&c->p[--c->n]);
		avcodec_free_context(&c->c);
	}
	printf("TRACKS-APART %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
	return !!failed;
}
