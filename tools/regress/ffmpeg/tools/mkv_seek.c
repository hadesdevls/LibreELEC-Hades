/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * mkv_seek: jumps in Matroska files that have no cues (ffmpeg-9965), made here in memory, as Kodi asks for them
 * (av_seek_frame() on the video), one after another in the same open file, forwards and backwards: far, near, the same
 * again, exactly at a key frame and a millisecond to each side of it, before the start and after the end; the first
 * thing that is asked is a jump, or some packets are read before. What must come out of each:
 *  - the key frame before the time (AVSEEK_FLAG_BACKWARD), or after it, of those that the file has, whole;
 *  - then the packets that follow it;
 *  - at most so many MB read, with that picture, and so few moves to another part of the file: over a network each one
 *    is a request;
 *  - with two video tracks (Dolby Vision, 3D), the key frame of the second one for the same picture, which here is in
 *    the cluster before.
 * The files: "film", ten minutes whose bytes go up and down with the time, a key frame every 1 to 9 s, and sound; "crc",
 * a CRC-32 at the head of each cluster, the pictures in block groups, each size written in 8 bytes; "live", of unknown
 * size and no duration, as what is recorded; "cut", ended in the middle of a cluster, its head naming cues that are not
 * there; "traps", with the ID of a cluster in its pictures, and heads of clusters of other times that are not one;
 * "rare", a key frame a minute; "layers", two video tracks; "sound", no video; "short", two clusters; "cues", a file
 * that has them, where nothing is to be looked for; "lost", which cannot be read from its middle on.
 *
 * With MKV_KEYS (mkv_keys.c), films that only mark their first picture as a key frame instead (ffmpeg-9999-06), where the
 * stream itself says which the others are: "unmarked", one of each codec, without cues or with those of the sound; "one",
 * with no other key frame than that one; and two that do mark them, with cues or without, and have pictures that the
 * stream calls a place to start at and the file does not: "marked", where what the file says goes on counting. (Without
 * cues, where the first jump goes one of the others can be found before a second mark is; it is as good to start at, and
 * nearer.)
 */
#include <libavformat/avformat.h>
#include <libavutil/bswap.h>
#include <libavutil/crc.h>
#include <libavutil/mem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CRC = 1, LIVE = 2, CUT = 4, TRAPS = 8, LAYERS = 16, SOUND = 32, CUES = 64, LOST = 128, UNMARKED = 256,
	SOUND_CUES = 512, ONE = 1024, MORE = 2048 };
/* how the first bytes of a picture that can be started at are, and of one that cannot, and what the head of the file
 * says of its codec; in H.264 and HEVC the length of the last NAL unit is written over its first bytes */
static const struct Codec {
	const char *name, *id, *extra, *key, *other;
	uint8_t extra_size, key_size, other_size, nal_size;
} codecs[] = {
	{ "ProRes", "V_PRORES", NULL, NULL, NULL, 0, 0, 0, 0 },
	/* (an access unit delimiter before each) */
	{ "H.264, IDR", "V_MPEG4/ISO/AVC", "\1\x64\0\x28\xFF\xE0\0", "\0\0\0\2\x09\x10" "\0\0\0\0\x65\x88",
	  "\0\0\0\2\x09\x30" "\0\0\0\0\x41\x9A", 7, 12, 12, 4 },
	{ "H.264, recovery points", "V_MPEG4/ISO/AVC", "\1\x64\0\x28\xFF\xE0\0",
	  "\0\0\0\x0A\6\0\1\x80\1\1\x04\6\1\xC4" "\0\0\0\0\x41\x9A",
	  "\0\0\0\x0A\6\0\1\x80\1\1\x04\5\1\xC4" "\0\0\0\0\x41\x9A", 7, 20, 20, 4 },
	{ "H.264, lengths of 2 bytes", "V_MPEG4/ISO/AVC", "\1\x64\0\x28\xFD\xE0\0", "\0\0\x65\x88", "\0\0\x41\x9A", 7, 4, 4, 2 },
	/* (a CRA picture after its parameter sets, and a picture of each of the other sublayers) */
	{ "HEVC", "V_MPEGH/ISO/HEVC",
	  "\1\2\x20\0\0\0\x90\0\0\0\0\0\x99\xF0\0\xFC\xFD\xFA\xFA\0\0\x0F\0",
	  "\0\0\0\3\x40\1\x0C" "\0\0\0\0\x2A\1", "\0\0\0\3\x46\1\x50" "\0\0\0\0\x02\1", 23, 13, 13, 4 },
	{ "MPEG-2", "V_MPEG2", NULL, "\0\0\1\xB3\x78\4\x38", "\0\0\1\0\0\x57", 0, 7, 6, 0 },
	{ "VC-1", "V_MS/VFW/FOURCC",
	  "\x28\0\0\0\x80\7\0\0\x38\4\0\0\1\0\x18\0WVC1\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0",
	  "\0\0\1\x0E\x48\0\0\1\x0D\0", "\0\0\1\x0D\0", 40, 10, 5, 0 },
	{ "MPEG-4", "V_MPEG4/ISO/ASP", NULL, "\0\0\1\xB6\x10\x60", "\0\0\1\xB6\x50\x60", 0, 6, 6, 0 },
	{ "VP8", "V_VP8", NULL, "\x10\2\0\x9D", "\x11\2\0\x9D", 0, 4, 4, 0 },
	{ "VP9", "V_VP9", NULL, "\x82\x49\x83", "\x86\0\x40", 0, 3, 3, 0 },
	{ "VP9 of profile 2", "V_VP9", NULL, "\x92\x49\x83", "\x96\0\x40", 0, 3, 3, 0 },
	{ "VP9 of profile 3", "V_VP9", NULL, "\xB1\x24\xC1", "\xB2\0\x40", 0, 3, 3, 0 },
	/* (a temporal delimiter; a sequence header, or a metadata OBU; a frame) */
	{ "AV1", "V_AV1", NULL, "\x12\0\x0A\3\0\0\0\x32\1\0", "\x12\0\x2A\3\0\0\0\x32\1\0", 0, 10, 10, 0 },
};
static const struct Codec *codec = codecs;

static int checks, failed;
static char scene[192];
static void check(int ok, const char *what, long long got, long long want)
{
	++checks;
	if (!ok && ++failed <= 200)
		printf("FAIL: %s: %s: %lld, not %lld\n", scene, what, got, want);
}

static uint32_t seed;
static int any(int from, int to)
{
	seed = seed * 1664525 + 1013904223;
	return from + (int)((seed >> 8) % (uint32_t)(to - from + 1));
}

/* ---- the files */
typedef struct Bytes {
	uint8_t *b;
	size_t n, room;
} Bytes;
static int long_sizes;

static void put(Bytes *o, const void *data, size_t n)
{
	if (o->n + n > o->room) {
		o->room = (o->n + n) * 2;
		o->b = realloc(o->b, o->room);
		if (!o->b)
			exit(2);
	}
	memcpy(o->b + o->n, data, n);
	o->n += n;
}
static void number(Bytes *o, uint64_t v, int length)
{
	for (int i = length - 1; i >= 0; i--) {
		const uint8_t c = v >> 8 * i;

		put(o, &c, 1);
	}
}
static void id(Bytes *o, uint32_t v)
{
	number(o, v, v >> 24 ? 4 : v >> 16 ? 3 : v >> 8 ? 2 : 1);
}
/* A size as short as it goes, as most write it, or in 8 bytes, which is as right */
static void size(Bytes *o, uint64_t n)
{
	int length = 1;

	while (length < 8 && (long_sizes || n >= (1ULL << 7 * length) - 1))
		length++;
	number(o, n | 1ULL << 7 * length, length);
}
static void element(Bytes *o, uint32_t name, const void *data, size_t n)
{
	id(o, name);
	size(o, n);
	put(o, data, n);
}
static void uint(Bytes *o, uint32_t name, uint64_t v)
{
	int length = 1;

	while (length < 8 && v >> 8 * length)
		length++;
	id(o, name);
	size(o, length);
	number(o, v, length);
}
static void real(Bytes *o, uint32_t name, double v)
{
	uint64_t bits;

	memcpy(&bits, &v, 8);
	id(o, name);
	size(o, 8);
	number(o, bits, 8);
}
/* An element with what is in the other one, which is left empty */
static void with(Bytes *o, uint32_t name, Bytes *in)
{
	element(o, name, in->b, in->n);
	in->n = 0;
}
static void unknown(Bytes *o, uint32_t name)
{
	id(o, name);
	number(o, 0x01FFFFFFFFFFFFFF, 8);
}

static uint8_t noise[1 << 19];
static int64_t keys[20000];
static int nb_keys;

/* marked: what the file says of it; key: what the stream says */
static void picture(Bytes *o, int track, int at, int marked, int key, int length, int group, int trap)
{
	static Bytes data, block;
	const int from = any(0, (int)sizeof(noise) - 1 - length);

	data.n = block.n = 0;
	number(&data, 0x80 | track, 1);
	number(&data, at, 2);
	number(&data, marked && !group ? 0x80 : 0, 1);
	if (track == 1 && codec->key) {
		const int n = key ? codec->key_size : codec->other_size;

		put(&data, key ? codec->key : codec->other, n);
		for (int i = 0; i < codec->nal_size; i++)
			data.b[data.n - 3 - i] = (uint64_t)(length + 2) >> 8 * i;
	}
	put(&data, noise + from, length / 2);
	if (trap) {
		static const uint8_t alone[12] = { 0x1F, 0x43, 0xB6, 0x75 };

		if (trap == 1)
			put(&data, alone, sizeof(alone));
		else {
			uint(&block, 0xE7, trap == 2 ? 5 : any(0, 600000));
			put(&block, noise, 9);
			with(&data, 0x1F43B675, &block);
		}
	}
	put(&data, noise + from + length / 2, length - length / 2);
	if (!group) {
		with(o, 0xA3, &data);
		return;
	}
	element(&block, 0xA1, data.b, data.n);
	if (!marked)
		element(&block, 0xFB, "\xD8", 1);
	with(o, 0xA0, &block);
}

static void track(Bytes *o, int number_, int video)
{
	static Bytes t, in;

	uint(&t, 0xD7, number_);
	uint(&t, 0x73C5, number_);
	uint(&t, 0x83, video ? 1 : 2);
	if (video) {
		element(&t, 0x86, codec->id, strlen(codec->id));
		if (codec->extra)
			element(&t, 0x63A2, codec->extra, codec->extra_size);
		else if (!codec->key)
			element(&t, 0x63A2, "apch", 4);
		uint(&in, 0xB0, 1920);
		uint(&in, 0xBA, 1080);
		with(&t, 0xE0, &in);
	} else {
		element(&t, 0x86, "A_PCM/INT/LIT", 13);
		real(&in, 0xB5, 48000);
		uint(&in, 0x9F, 2);
		uint(&in, 0x6264, 16);
		with(&t, 0xE1, &in);
	}
	with(o, 0xAE, &t);
}

static void cluster(Bytes *o, Bytes *body, int64_t time, int kind)
{
	static Bytes in;

	in.n = 0;
	uint(&in, 0xE7, time);
	put(&in, body->b, body->n);
	body->n = 0;
	if (kind & CRC) {
		const uint32_t sum = ~av_crc(av_crc_get_table(AV_CRC_32_IEEE_LE), UINT32_MAX, in.b, in.n);
		Bytes crc = { 0 };

		id(&crc, 0xBF);
		size(&crc, 4);
		number(&crc, av_bswap32(sum), 4);
		id(o, 0x1F43B675);
		size(o, crc.n + in.n);
		put(o, crc.b, crc.n);
		put(o, in.b, in.n);
		free(crc.b);
	} else if (kind & LIVE) {
		unknown(o, 0x1F43B675);
		put(o, in.b, in.n);
	} else
		element(o, 0x1F43B675, in.b, in.n);
}

static Bytes make(int kind, int seconds, int gop)
{
	Bytes o = { 0 }, all = { 0 }, in = { 0 }, body = { 0 }, cues = { 0 }, seek = { 0 };
	int64_t began = 0, cut_time = 0;
	size_t head, cut = 0;
	int next = 0;

	seed = kind * 1000 + gop;
	nb_keys = 0;
	long_sizes = !!(kind & CRC);

	/* the head: what it says of itself, and of its cues */
	uint(&in, 0x2AD7B1, 1000000);
	element(&in, 0x4D80, "t", 1);
	element(&in, 0x5741, "t", 1);
	if (!(kind & LIVE))
		real(&in, 0x4489, seconds * 1000.0);
	with(&body, 0x1549A966, &in);
	if (!(kind & SOUND))
		track(&in, 1, 1);
	track(&in, 2, 0);
	if (kind & LAYERS)
		track(&in, 3, 1);
	with(&body, 0x1654AE6B, &in);
	head = body.n + 64;

	/* the clusters: of two seconds, or with two video tracks from each key frame */
	for (int t = 0; t < seconds * 1000; t += 100) {
		static Bytes blocks;
		const int key = !(kind & SOUND) && t / 100 >= next;
		/* (MORE: the stream can be started at every third picture, and the file does not say so) */
		const int marked = key && (!(kind & (UNMARKED | ONE)) || !t);
		const int starts = (key && !(kind & ONE)) || !t || ((kind & MORE) && nb_keys > 1 && !(t % 300));
		const int length = (12 + t / 40000 % 5 * 10) * any(200, 800) * (kind & LAYERS ? 6 : 1);

		if (!t)
			blocks.n = 0;
		if (key && (kind & LAYERS) && t)
			picture(&blocks, 3, (int)(t - began), 1, 1, length / 4, 0, 0);
		if (t && ((kind & LAYERS) ? key || t - began >= 2000 : t - began >= 2000)) {
			if (t - began >= 1000 && t <= seconds * 667) {
				cut = all.n + blocks.n / 2;
				cut_time = began;
			}
			cluster(&all, &blocks, began, kind);
			began = t;
		}
		if (key) {
			next = t / 100 + (gop ? gop : any(10, 90));
			if (!(kind & ONE) || !t)
				keys[nb_keys++] = t;
			if (kind & CUES && (!(kind & SOUND_CUES) || !t)) {
				uint(&in, 0xF7, 1);
				uint(&in, 0xF1, head + all.n);
				uint(&seek, 0xB3, t);
				with(&seek, 0xB7, &in);
				with(&cues, 0xBB, &seek);
			}
		}
		if (!(kind & SOUND))
			picture(&blocks, 1, (int)(t - began), marked, starts, length, !!(kind & CRC),
				(kind & TRAPS) && !(t % 300) ? any(1, 3) : 0);
		if ((kind & LAYERS) && !(key && t))
			picture(&blocks, 3, (int)(t - began), key, key, length / 4, 0, 0);
		if (t % 200 == 100 || (kind & SOUND)) {
			picture(&blocks, 2, (int)(t - began), 1, 1, 3840, 0, 0);
			if (kind & SOUND_CUES) {
				uint(&in, 0xF7, 2);
				uint(&in, 0xF1, head + all.n);
				uint(&seek, 0xB3, t);
				with(&seek, 0xB7, &in);
				with(&cues, 0xBB, &seek);
			}
			if (kind & SOUND)
				keys[nb_keys++] = t;
		}
		if (t + 100 == seconds * 1000)
			cluster(&all, &blocks, began, kind);
	}

	/* the file */
	uint(&in, 0x4286, 1);
	uint(&in, 0x42F7, 1);
	uint(&in, 0x42F2, 4);
	uint(&in, 0x42F3, 8);
	element(&in, 0x4282, "matroska", 8);
	uint(&in, 0x4287, 4);
	uint(&in, 0x4285, 2);
	with(&o, 0x1A45DFA3, &in);
	if (kind & LIVE)
		unknown(&o, 0x18538067);
	else {
		id(&o, 0x18538067);
		number(&o, (head + all.n + (kind & CUES ? cues.n + 12 : 0)) | 1ULL << 56, 8);
	}
	if (kind & (CUES | CUT)) {
		id(&in, 0x53AB);
		size(&in, 4);
		number(&in, 0x1C53BB6B, 4);
		id(&in, 0x53AC);
		size(&in, 8);
		number(&in, kind & CUT ? 1ULL << 33 : head + all.n, 8);
		with(&seek, 0x4DBB, &in);
		with(&in, 0x114D9B74, &seek);
	}
	/* (filled up to the 64 bytes that were counted for it) */
	id(&in, 0xEC);
	number(&in, 0x4000 | (64 - in.n - 2), 2);
	while (in.n < 64)
		number(&in, 0, 1);
	put(&o, in.b, in.n);
	put(&o, body.b, body.n);
	cut += o.n;
	put(&o, all.b, all.n);
	if (kind & CUES) {
		id(&o, 0x1C53BB6B);
		number(&o, cues.n | 1ULL << 56, 8);
		put(&o, cues.b, cues.n);
	}
	if (kind & CUT) {
		o.n = cut;
		while (keys[nb_keys - 1] >= cut_time)
			nb_keys--;
	}
	free(all.b);
	free(in.b);
	free(body.b);
	free(cues.b);
	free(seek.b);
	return o;
}

/* ---- reading them */
static struct {
	Bytes f;
	int64_t at, read, readable;
	int moves, refused;
} file;

static int give(void *opaque, uint8_t *buf, int n)
{
	const int64_t left = FFMIN(file.readable, (int64_t)file.f.n) - file.at;

	(void)opaque;
	if (left <= 0 && file.at < (int64_t)file.f.n) {
		file.refused++;
		return AVERROR(EIO);
	}
	if (left <= 0)
		return AVERROR_EOF;
	n = (int)FFMIN(n, left);
	memcpy(buf, file.f.b + file.at, n);
	file.at += n;
	file.read += n;
	return n;
}
static int64_t go(void *opaque, int64_t to, int whence)
{
	(void)opaque;
	if (whence & AVSEEK_SIZE)
		return file.f.n;
	if (to < 0 || (whence & ~AVSEEK_FORCE) != SEEK_SET)
		return AVERROR(EINVAL);
	if (llabs(to - file.at) > 1 << 18)
		file.moves++;
	return file.at = to;
}

/* most, moves: the bytes and the moves of a jump at most */
static void jumps(const char *name, int kind, int seconds, int gop, double most, int moves, int read_first)
{
	AVFormatContext *f = avformat_alloc_context();
	AVPacket *p = av_packet_alloc();
	int64_t at = 0, end, most_read = 0;
	const int video = 0;
	int second = -1, most_moves = 0, others = 0;
	char label[64];

	if (codec->key) {
		snprintf(label, sizeof(label), "%s, %s", name, codec->name);
		name = label;
	}
	snprintf(scene, sizeof(scene), "%s%s", name, read_first ? ", some of it read before" : "");
	file.f = make(kind, seconds, gop);
	file.at = 0;
	file.readable = INT64_MAX;
	end = keys[nb_keys - 1];
	f->pb = avio_alloc_context(av_malloc(32768), 32768, 0, NULL, give, NULL, go);
	if (avformat_open_input(&f, NULL, NULL, NULL) < 0) {
		printf("FAIL: %s does not open\n", scene);
		exit(2);
	}
	/* the tracks in the order of the file: the film, its sound, and the second video track */
	if (f->nb_streams != (kind & SOUND ? 1 : kind & LAYERS ? 3 : 2)) {
		printf("FAIL: %s has %u tracks\n", scene, f->nb_streams);
		exit(2);
	}
	if (kind & LAYERS)
		second = 2;
	for (int i = 0; read_first && i < 100 && av_read_frame(f, p) >= 0; i++)
		av_packet_unref(p);
	if (kind & LOST)
		file.readable = file.f.n / 2;

	seed = 7;
	for (int i = 0; i < 160; i++) {
		const int64_t before = file.read;
		const int moved = file.moves, refused = file.refused, key = any(0, nb_keys - 1), backward = i % 4 != 3;
		int64_t want = -1, got = -1, got2 = -1, next = -1;
		int ret, n = 0, other;

		switch (i % 8) {
		case 0: at = end * 4 / 5; break;
		case 1: at = keys[key]; break;
		case 2: at = keys[key] - 1; break;
		case 3: at = keys[key] + 1; break;
		case 4: at += 10000; break;
		case 5: at -= 30000; break;
		case 6: at = (int64_t)any(0, 10000) * end / 10000; break;
		default: at = i == 7 ? 0 : i == 15 ? end : i == 23 ? 100 : at; break;
		}
		if (i == 150)
			at = end + 5000;
		at = FFMAX(at, 0);
		for (int k = 0; k < nb_keys; k++)
			if (backward ? keys[k] <= at : keys[k] >= at && want < 0)
				want = keys[k];
		snprintf(scene, sizeof(scene), "%s%s: jump %d, to %lld %s", name, read_first ? ", some of it read before" : "",
			 i, (long long)at, backward ? "back" : "on");
		ret = av_seek_frame(f, video, at, backward ? AVSEEK_FLAG_BACKWARD : 0);
		if (want < 0)
			continue; /* (no key frame after it: nothing was asked for that there is) */
		while (ret >= 0 && n < 60 && av_read_frame(f, p) >= 0) {
			n++;
			if (p->stream_index == video && got < 0) {
				got = p->pts;
				most_read = FFMAX(most_read, file.read - before);
			} else if (got >= 0 && next < 0)
				next = p->pts;
			if (p->stream_index == second && got2 < 0)
				got2 = p->pts;
			av_packet_unref(p);
			if (got >= 0 && next >= 0 && (second < 0 || got2 >= 0))
				break;
		}
		if (kind & LOST) {
			/* where it can be read, the same; where not, one that can be: no more is read than before the patch */
			check(want < end * 45 / 100 ? got == want : got <= want, "the picture", got, want);
			check(file.read - before <= 60e6, "the bytes of a jump", file.read - before, 60000000);
			/* (each one can take as long as the network lets it) */
			check(file.refused - refused <= 6, "the reads that fail in a jump", file.refused - refused, 6);
			continue;
		}
		other = (kind & MORE) && !(kind & CUES) && !(got % 300) &&
			(backward ? got > want && got <= at : got >= at && got < want);
		others += other;
		check(got == want || other, "the picture", got, want);
		if (want < end)
			check(next >= got - 100 && next <= got + 200, "what follows it", next, got);
		if (second >= 0)
			check(got2 == want, "the second video track", got2, want);
		most_moves = FFMAX(most_moves, file.moves - moved);
	}
	if (!(kind & LOST)) {
		check(most_read <= most * 1e6, "the most bytes that a jump reads", most_read, (long long)(most * 1e6));
		check(most_moves <= moves, "the most moves of a jump", most_moves, moves);
		if (kind & MORE)
			check(others <= 5, "the jumps to what the file does not mark", others, 5);
	}
	printf("%s: %.1f MB; a jump reads at most %.1f MB and moves %d times\n", name, file.f.n / 1e6, most_read / 1e6, most_moves);
	av_packet_free(&p);
	av_freep(&f->pb->buffer);
	avio_context_free(&f->pb);
	avformat_close_input(&f);
	free(file.f.b);
}

int main(void)
{
	av_log_set_level(AV_LOG_QUIET);
	seed = 1;
	for (size_t i = 0; i < sizeof(noise); i++)
		noise[i] = any(0, 255);
#ifdef MKV_KEYS
	for (size_t i = 1; i < FF_ARRAY_ELEMS(codecs); i++) {
		codec = codecs + i;
		jumps("unmarked", UNMARKED, 150, 0, 7, 8, i % 2);
	}
	codec = codecs + 1;
	jumps("unmarked, with the cues of the sound", UNMARKED | CUES | SOUND_CUES, 300, 0, 7, 8, 0);
	jumps("unmarked, in groups", UNMARKED | CRC, 300, 0, 7, 8, 1);
	jumps("unmarked, live", UNMARKED | LIVE, 300, 0, 7, 8, 0);
	/* (up to the time, as there is nowhere else to start; no more than twice what there is) */
	jumps("one", ONE, 100, 0, 30, 12, 0);
	codec = codecs + 2;
	jumps("marked, with cues", MORE | CUES, 300, 0, 1.5, 3, 0);
	jumps("marked", MORE, 300, 0, 7, 8, 1);
#else
	for (int first = 0; first < 2; first++) {
		jumps("film", 0, 600, 0, 7, 8, first);
		jumps("crc", CRC, 600, 0, 7, 8, first);
		jumps("live", LIVE, 600, 0, 7, 8, first);
		jumps("cut", CUT, 600, 0, 7, 10, first);
		/* (what a head of a cluster in a picture costs is reading more, and no wrong picture) */
		jumps("traps", TRAPS, 600, 0, 40, 20, first);
		jumps("rare", 0, 600, 600, 40, 16, first);
		jumps("layers", LAYERS, 150, 0, 30, 14, first);
		jumps("sound", SOUND, 600, 0, 2, 10, first);
		jumps("short", 0, 4, 0, 1, 3, first);
		jumps("cues", CUES, 600, 0, 1.5, 3, first);
		jumps("lost", LOST, 600, 0, 0, 0, first);
	}
#endif
	printf("MKV-SEEK %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
	return !!failed;
}
