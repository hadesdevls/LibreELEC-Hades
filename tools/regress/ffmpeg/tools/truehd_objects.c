// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
/* The objects of Dolby Atmos in TrueHD (ffmpeg-9998-52): what the decoder gives beside each frame for streams made by
 * truehd_objects.py, whose matrices move, against what they were made of; the one real stream there is here (atmos.thd
 * of FATE); and damage, which has to leave the sound of the frames as it is without them, and no object that is not
 * right. TRUEHD_DIR has the streams, ATMOS is the real one. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libavcodec/avcodec.h>
#include <libavutil/attributes.h>
#include <libavutil/intreadwrite.h>
#include <libavutil/md5.h>
#include <libavutil/mem.h>
#include <libavutil/object_audio.h>

#define UNITS 800

static int checks, failed, errors;

static void need(int ok, const char *what, const char *stream, int at)
{
    checks++;
    if (!ok && ++failed <= 40)
        printf("FAIL: %s (%s, %d)\n", what, stream, at);
}

static void count_errors(av_unused void *avcl, int level, av_unused const char *fmt, av_unused va_list vl)
{
    if (level <= AV_LOG_WARNING)
        errors++;
}

typedef struct Stream {
    char     name[64];
    uint8_t *data, *out;
    size_t   size, out_size;
    int      nb_units;
    size_t   unit[UNITS + 1];    // where each access unit starts
    size_t   wanted[UNITS + 1];  // and what it has to give
} Stream;

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *data;

    if (!f) {
        printf("FAIL: no %s\n", path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    *size = ftell(f);
    rewind(f);
    data = av_mallocz(*size + AV_INPUT_BUFFER_PADDING_SIZE);
    if (fread(data, 1, *size, f) != *size)
        exit(2);
    fclose(f);
    return data;
}

static void find_units(Stream *s)
{
    size_t at = 0;

    s->nb_units = 0;
    while (at + 4 <= s->size && s->nb_units < UNITS) {
        s->unit[s->nb_units++] = at;
        at += (AV_RB16(s->data + at) & 0xfff) * 2;
    }
    s->unit[s->nb_units] = at;
    need(at == s->size, "a whole number of access units", s->name, s->nb_units);
}

static Stream *load(const char *name)
{
    Stream *s = av_mallocz(sizeof(*s));
    char path[1024];
    size_t at = 0;

    snprintf(s->name, sizeof(s->name), "%s", name);
    snprintf(path, sizeof(path), "%s/%s.thd", getenv("TRUEHD_DIR"), name);
    s->data = read_file(path, &s->size);
    snprintf(path, sizeof(path), "%s/%s.out", getenv("TRUEHD_DIR"), name);
    s->out = read_file(path, &s->out_size);
    find_units(s);
    for (int n = 0; n < s->nb_units; n++) {
        s->wanted[n] = at;
        at += 16 + (size_t)AV_RL32(s->out + at) * AV_RL32(s->out + at + 4) * 4 + AV_RL32(s->out + at + 12);
    }
    need(at == s->out_size, "the same units in what is wanted", name, (int)at);
    return s;
}

static void unload(Stream *s)
{
    av_free(s->data);
    av_free(s->out);
    av_free(s);
}

static AVCodecContext *open_decoder(const char *objects, const char *downmix)
{
    AVCodecContext *avctx = avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_TRUEHD));
    AVDictionary *opts = NULL;

    if (objects)
        av_dict_set(&opts, "object_audio", objects, 0);
    if (downmix)
        av_dict_set(&opts, "downmix", downmix, 0);
    if (avcodec_open2(avctx, NULL, &opts) < 0) {
        printf("FAIL: the decoder does not open\n");
        exit(2);
    }
    av_dict_free(&opts);
    return avctx;
}

// 1 if the unit gave a frame
static int decode(AVCodecContext *avctx, const uint8_t *data, size_t size, AVFrame *frame)
{
    AVPacket *pkt = av_packet_alloc();
    int ret;

    av_frame_unref(frame);
    av_new_packet(pkt, size);
    memcpy(pkt->data, data, size);
    ret = avcodec_send_packet(avctx, pkt);
    av_packet_free(&pkt);
    return ret >= 0 && avcodec_receive_frame(avctx, frame) >= 0;
}

static const AVObjectAudio *objects(const AVFrame *frame)
{
    const AVFrameSideData *sd = av_frame_get_side_data(frame, AV_FRAME_DATA_OBJECT_AUDIO);
    return sd ? (const AVObjectAudio *)sd->data : NULL;
}

// what the unit has to give; since: the times checked up to where it was started
static int as_wanted(const Stream *s, int n, const AVFrame *frame, int since)
{
    const uint8_t *w = s->out + s->wanted[n];
    const int channels = AV_RL32(w), samples = AV_RL32(w + 4), metadata = AV_RL32(w + 12);
    const AVObjectAudio *o = objects(frame);
    int checked = (int)AV_RL32(w + 8);

    if (!channels || !o)
        return !channels && !o;
    if (checked > 0)
        checked -= since;
    return o->nb_channels == channels && o->nb_samples == samples && frame->nb_samples == samples &&
           o->nb_checked == checked && o->metadata_size == (size_t)metadata &&
           !memcmp((const uint8_t *)o + o->samples_offset, w + 16, 4 * channels * samples) &&
           !memcmp((const uint8_t *)o + o->metadata_offset, w + 16 + 4 * channels * samples, metadata);
}

static int same_sound(const AVFrame *a, const AVFrame *b)
{
    return a->nb_samples == b->nb_samples && a->format == b->format &&
           !av_channel_layout_compare(&a->ch_layout, &b->ch_layout) &&
           !memcmp(a->data[0], b->data[0], a->nb_samples * 4 * a->ch_layout.nb_channels);
}

static void whole(const char *name)
{
    Stream *s = load(name);
    AVCodecContext *with = open_decoder("1", NULL), *without = open_decoder(NULL, NULL);
    AVFrame *a = av_frame_alloc(), *b = av_frame_alloc();
    int frames = 0, wrong = 0, other = 0, given = 0;

    errors = 0;
    for (int n = 0; n < s->nb_units; n++) {
        const size_t size = s->unit[n + 1] - s->unit[n];

        frames += decode(with, s->data + s->unit[n], size, a);
        decode(without, s->data + s->unit[n], size, b);
        wrong += !as_wanted(s, n, a, 0);
        other += !same_sound(a, b);
        given += !!objects(b);
    }
    need(frames == s->nb_units, "a frame for each access unit", name, frames);
    need(!wrong, "units whose objects are not what they were made of", name, wrong);
    need(!other, "units whose own sound is another", name, other);
    need(!given, "units with objects that nobody asked for", name, given);
    need(!errors, "messages of error", name, errors);

    // from any place, and after a seek to any other
    wrong = frames = 0;
    for (int from = 1; from < s->nb_units; from += 7) {
        int since = 0, started = 0;

        avcodec_flush_buffers(with);
        for (int n = from; n < s->nb_units && n < from + 40; n++) {
            if (!decode(with, s->data + s->unit[n], s->unit[n + 1] - s->unit[n], a)) {
                wrong += started;
                continue;
            }
            if (!started) {
                started = 1;
                since = (int)AV_RL32(s->out + s->wanted[n] + 8);
                wrong += n % 16;
            }
            // (their counts start again in the middle)
            if (strcmp(name, "wrong") && strcmp(name, "loud"))
                wrong += !as_wanted(s, n, a, since);
            frames++;
        }
    }
    need(!wrong && frames, "units that are not right after a seek", name, wrong);

    // fewer channels asked for: only a presentation that is whole in its substream has objects
    avcodec_free_context(&with);
    avcodec_free_context(&without);
    with = open_decoder("1", "stereo");
    without = open_decoder("0", "stereo");
    wrong = other = 0;
    for (int n = 0; n < s->nb_units; n++) {
        const size_t size = s->unit[n + 1] - s->unit[n];

        decode(with, s->data + s->unit[n], size, a);
        decode(without, s->data + s->unit[n], size, b);
        other += !same_sound(a, b) || a->ch_layout.nb_channels != 2;
        wrong += strcmp(name, "own") ? !!objects(a) : !as_wanted(s, n, a, 0);
    }
    need(!wrong, "objects beside two channels", name, wrong);
    need(!other, "units of two channels with another sound", name, other);

    av_frame_free(&a);
    av_frame_free(&b);
    avcodec_free_context(&with);
    avcodec_free_context(&without);
    unload(s);
}

static uint8_t parity(const uint8_t *p, int size)
{
    uint8_t value = 0;
    while (size-- > 0)
        value ^= *p++;
    return value;
}

static uint8_t checksum(const uint8_t *p, int size)
{
    uint8_t value = 0x3c;
    for (int i = 0; i < size - 1; i++) {
        value ^= p[i];
        for (int bit = 0; bit < 8; bit++)
            value = value << 1 ^ (value & 0x80 ? 0x63 : 0);
    }
    return value ^ p[size - 1];
}

// where the substreams of a unit start, and the end of the last: [5]
static void find_substreams(const Stream *s, int n, size_t *at)
{
    const uint8_t *p = s->data + s->unit[n];
    size_t directory = s->unit[n] + 4;

    if (AV_RB32(p + 4) == 0xf8726fba)
        directory += 28 + 2 + (p[4 + 26] >> 4) * 2;
    at[0] = directory + 8;
    for (int i = 0; i < 4; i++)
        at[i + 1] = directory + 8 + (AV_RB16(s->data + directory + 2 * i) & 0xfff) * 2;
}

/* One bit of a unit is another. In a substream that the objects are made of (from the first one that is): none from
 * there until they start anew, and all that there are are right; in another one: they are right, or there are none.
 * After them, in the metadata: the objects are right, and there is no metadata. */
static void one_bit(const char *name, int first, uint32_t seed)
{
    Stream *s = load(name);
    AVCodecContext *with = open_decoder("1", NULL), *without = open_decoder(NULL, NULL);
    AVFrame *a = av_frame_alloc(), *b = av_frame_alloc();
    int wrong = 0, other = 0, late = 0, places = 0;

    for (int round = 0; round < 240; round++) {
        const int unit = round % 3 ? 16 + (int)(seed % 24) : 24;
        const int next = (unit / 16 + 1) * 16;
        size_t at[5], byte, end = s->unit[unit + 1];
        uint8_t was;
        int extra, without_it, since = (int)AV_RL32(s->out + s->wanted[next] + 8);

        find_substreams(s, unit, at);
        seed = seed * 1103515245 + 12345;
        byte = at[0] + (seed >> 8) % (end - at[0]);
        if (round % 3 == 0 && end > at[4])
            byte = at[4] + (seed >> 8) % (end - at[4]);
        extra = byte >= at[4];
        without_it = byte < at[first];
        was = s->data[byte];
        seed = seed * 1103515245 + 12345;
        s->data[byte] ^= 1 << (seed >> 16) % 8;
        avcodec_flush_buffers(with);
        avcodec_flush_buffers(without);
        for (int n = 0; n < next + 20; n++) {
            const size_t size = s->unit[n + 1] - s->unit[n];
            const int one = decode(with, s->data + s->unit[n], size, a);
            const int two = decode(without, s->data + s->unit[n], size, b);

            other += one != two || (one && !same_sound(a, b));
            if (n < unit || (extra && n > unit))
                wrong += !as_wanted(s, n, a, 0);
            else if (extra) {
                const AVObjectAudio *o = objects(a);
                const uint8_t *w = s->out + s->wanted[n];

                // (the byte that fills an even number of them is in the parity too)
                places++;
                wrong += !o || o->metadata_size ||
                         memcmp((const uint8_t *)o + o->samples_offset, w + 16, 4 * o->nb_channels * o->nb_samples);
            } else if (n < next) {
                if (without_it && objects(a))
                    since = 0;
                wrong += objects(a) && !(without_it && as_wanted(s, n, a, 0));
            } else
                late += !as_wanted(s, n, a, since);
        }
        s->data[byte] = was;
    }
    need(places > 20, "damage in the metadata", name, places);
    need(!wrong, "objects of a damaged unit, or none of a good one", name, wrong);
    need(!late, "objects that are not right when they start anew", name, late);
    need(!other, "damaged units whose own sound is another", name, other);
    av_frame_free(&a);
    av_frame_free(&b);
    avcodec_free_context(&with);
    avcodec_free_context(&without);
    unload(s);
}

/* The fourth substream is anything, with its checksums right: what comes out does not matter, only that the sound of the
 * frame is the same and that nothing is read or written out of its place (the sanitizers). */
static void anything(const char *name, uint32_t seed)
{
    Stream *s = load(name);
    AVCodecContext *with = open_decoder("1", NULL), *without = open_decoder(NULL, NULL);
    AVFrame *a = av_frame_alloc(), *b = av_frame_alloc();
    int other = 0, some = 0;

    for (int round = 0; round < 1500; round++) {
        const int unit = round % 3 ? round % 48 : round / 3 % 3 * 16;
        uint8_t keep[8192];
        size_t at[5];

        find_substreams(s, unit, at);
        memcpy(keep, s->data + at[3], at[4] - at[3]);
        for (int i = 0; i < 1 + round % 6; i++) {
            seed = seed * 1103515245 + 12345;
            // (most of them in the first bytes, where everything that is not sound is)
            s->data[at[3] + (seed >> 8) % (round % 4 ? FFMIN(120, at[4] - at[3] - 2) : at[4] - at[3] - 2)] ^= 1 << (seed >> 27) % 8;
        }
        if (AV_RB16(s->data + at[0] - 2) & 0x2000) {
            s->data[at[4] - 2] = parity(s->data + at[3], at[4] - at[3] - 2) ^ 0xa9;
            s->data[at[4] - 1] = checksum(s->data + at[3], at[4] - at[3] - 2);
        }
        avcodec_flush_buffers(with);
        avcodec_flush_buffers(without);
        for (int n = unit / 16 * 16; n < unit + 18 && n < s->nb_units; n++) {
            const size_t size = s->unit[n + 1] - s->unit[n];

            other += decode(with, s->data + s->unit[n], size, a) != decode(without, s->data + s->unit[n], size, b) ||
                     !same_sound(a, b);
            some += !!objects(a);
        }
        memcpy(s->data + at[3], keep, at[4] - at[3]);
    }
    need(!other, "units whose own sound is another beside anything", name, other);
    need(some > 1000, "objects beside anything", name, some);
    av_frame_free(&a);
    av_frame_free(&b);
    avcodec_free_context(&with);
    avcodec_free_context(&without);
    unload(s);
}

// one stream after another, which ends or is cut
static void after(const char *first, int cut, const char *second)
{
    Stream *s = load(first), *t = load(second);
    AVCodecContext *avctx = open_decoder("1", NULL);
    AVFrame *a = av_frame_alloc();
    int wrong = 0;

    for (int n = 0; n < (cut ? cut : s->nb_units); n++)
        decode(avctx, s->data + s->unit[n], s->unit[n + 1] - s->unit[n], a);
    for (int n = 0; n < t->nb_units; n++) {
        const AVObjectAudio *o;

        decode(avctx, t->data + t->unit[n], t->unit[n + 1] - t->unit[n], a);
        o = objects(a);
        // (what was cut is not what its next restart header would have said)
        if (cut && n < 16)
            wrong += !o || o->nb_checked != -1;
        else
            wrong += !as_wanted(t, n, a, 0);
    }
    need(!wrong, cut ? "units after a stream that was cut" : "units after the end of a stream", second, wrong);
    av_frame_free(&a);
    avcodec_free_context(&avctx);
    unload(s);
    unload(t);
}

static void real(void)
{
    static const uint8_t bed[16] = { 0x53, 0xda, 0x6c, 0xe3, 0x5c, 0x77, 0x8b, 0xcc,
                                     0x21, 0x82, 0xef, 0x21, 0x60, 0xbf, 0x16, 0xa2 };
    // the one of Massimo Eynard's decoder of it (ffmpeg-devel, 2025-03-22)
    static const uint8_t twelve[16] = { 0xf1, 0x9f, 0x6f, 0x8e, 0xc8, 0xb0, 0x40, 0x05,
                                        0x0a, 0xaa, 0x01, 0x9f, 0x01, 0x6f, 0x7d, 0xdc };
    Stream *s = av_mallocz(sizeof(*s));
    AVCodecContext *avctx = open_decoder("1", NULL);
    AVFrame *a = av_frame_alloc();
    struct AVMD5 *m = av_md5_alloc(), *k = av_md5_alloc();
    uint8_t md5[16];
    int places = 0;

    snprintf(s->name, sizeof(s->name), "atmos");
    s->data = read_file(getenv("ATMOS"), &s->size);
    find_units(s);
    need(s->nb_units == 128, "its access units", s->name, s->nb_units);
    av_md5_init(m);
    av_md5_init(k);
    errors = 0;
    for (int n = 0; n < s->nb_units; n++) {
        const AVObjectAudio *o;
        const int32_t *samples;

        decode(avctx, s->data + s->unit[n], s->unit[n + 1] - s->unit[n], a);
        av_md5_update(m, a->data[0], a->nb_samples * 4 * a->ch_layout.nb_channels);
        o = objects(a);
        if (!o)
            continue;
        samples = (const int32_t *)((const uint8_t *)o + o->samples_offset);
        for (int i = 0; i < o->nb_samples; i++)
            for (int ch = 0; ch < o->nb_channels; ch++)
                av_md5_update(k, (const uint8_t *)&samples[ch * o->nb_samples + i], 4);
        if (o->metadata_size) {
            need((n == 25 || n == 63 || n == 102) && o->metadata_size == 58, "where its metadata is", s->name, n);
            places++;
        }
    }
    av_md5_final(m, md5);
    need(!memcmp(md5, bed, 16), "its 7.1", s->name, 0);
    av_md5_final(k, md5);
    need(!memcmp(md5, twelve, 16), "its twelve channels", s->name, 0);
    need(places == 3, "its metadata", s->name, places);
    need(!errors, "messages of error", s->name, errors);
    av_free(m);
    av_free(k);
    av_frame_free(&a);
    avcodec_free_context(&avctx);
    av_free(s->data);
    av_free(s);
}

int main(void)
{
    static const char *const streams[] = { "all", "two", "one", "own", "wrong", "loud", "noplaces", "noobjects" };

    av_log_set_callback(count_errors);
    real();
    for (size_t i = 0; i < FF_ARRAY_ELEMS(streams); i++)
        whole(streams[i]);
    after("all", 0, "two");
    after("all", 37, "own");
    after("one", 20, "all");
    one_bit("all", 0, 5);
    one_bit("two", 1, 6);
    one_bit("one", 2, 9);
    anything("all", 7);
    anything("own", 8);
    printf("TRUEHD-OBJECTS %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
    return failed != 0;
}
