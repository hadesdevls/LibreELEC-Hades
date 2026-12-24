// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The two byte arrays stand for the coded RPU and the decoder's opaque
// reading. The cache must preserve the association, without interpreting either.
#include "dvbridge_fel.c"

static unsigned checks, failures;
static void check(bool ok, const char *s)
{
    ++checks;
    printf("%s: %s\n", ok ? "ok" : "FAIL", s);
    failures += !ok;
}

static void put(struct dvbridge_fel *f, int64_t carrier, uint8_t unit, uint8_t value)
{
    const uint8_t bytes[] = {25, 8, unit, 0x80, 0, 0};
    const uint8_t data[] = {25, 0x42, value};
    dvbridge_fel_base_picture(f, carrier);
    dvbridge_fel_base_metadata(f, carrier, bytes, sizeof(bytes), data, sizeof(data));
}

static struct dvbridge_fel_rpu unit_rpu(uint8_t id)
{
    const uint8_t bytes[] = {25, 8, id, 0x80};
    uint8_t *data = av_memdup(bytes, sizeof(bytes));
    if (!data)
        abort();
    return (struct dvbridge_fel_rpu){data, sizeof(bytes)};
}

static void queue_own(struct dvbridge_fel *f, int64_t pts, int64_t carrier, uint8_t unit)
{
    struct dvbridge_fel_rpu rpu = unit_rpu(unit);
    own_add(f, pts, carrier, &rpu);
    if (rpu.data)
        abort();
}

static bool equals(AVFrame *frame, uint8_t unit, uint8_t value)
{
    if (!frame)
        return false;
    const AVFrameSideData *c = av_frame_get_side_data(frame, AV_FRAME_DATA_DOVI_RPU_BUFFER);
    const AVFrameSideData *p = av_frame_get_side_data(frame, AV_FRAME_DATA_DOVI_METADATA);
    const uint8_t bytes[] = {25, 8, unit, 0x80}, data[] = {25, 0x42, value};
    return c && p && c->size == sizeof(bytes) && !memcmp(c->data, bytes, sizeof(bytes)) &&
           p->size == sizeof(data) && !memcmp(p->data, data, sizeof(data));
}

static bool get_own(struct dvbridge_fel *f, int64_t pts, uint8_t unit, uint8_t value)
{
    AVFrame *out = NULL;
    const int result = dvbridge_fel_layer_rpu(f, pts, &out);
    const bool ok = result == 1 && out && out->pts == pts && equals(out, unit, value);
    av_frame_free(&out);
    return ok;
}

static void sequence(struct dvbridge_fel *f)
{
    put(f, 10, 'A', 1);
    put(f, 20, 'R', 1);
    put(f, 30, 'B', 2);
    queue_own(f, 100, 40, 'R');
    AVFrame *out = NULL;
    check(!dvbridge_fel_layer_rpu(f, 100, &out) && !out, "wait for R under B");
    av_frame_free(&out);
    put(f, 40, 'R', 2);
    queue_own(f, 110, 20, 'R');
    check(get_own(f, 100, 'R', 2), "later R uses B");
    check(get_own(f, 110, 'R', 1), "reordered earlier R still uses A");
    struct dvbridge_fel_rpu rpu = unit_rpu('R');
    add_mark(f, 120, 40, DVBRIDGE_LAYER_WANTED, &rpu);
    check(take_mark(f, 0, 120, &out) == 4 && equals(out, 'R', 2), "undecoded layer uses B");
    av_frame_free(&out);
    queue_own(f, 130, 40, 'R');
    check(without_layer(f, 130, 0, false, &out) == 4 && equals(out, 'R', 2), "missing layer uses B");
    av_frame_free(&out);
    queue_own(f, 140, 40, 'R');
    out = av_frame_alloc();
    if (!out)
        abort();
    own_metadata(f, out, 0);
    check(equals(out, 'R', 2), "restarted layer uses B");
    av_frame_free(&out);
    /* the next clip of a disc: its times come after all of those before (dvbridge_fel_time_zero()) */
    queue_own(f, 145, 20, 'R');
    dvbridge_fel_time_zero(f, 90000);
    check(get_own(f, 145, 'R', 1), "an RPU known before a join is still the one of its picture");
    queue_own(f, 150, 40, 'R');
    check(get_own(f, 150, 'R', 2), "a reading from before a join is still had by its time");
    queue_own(f, 90100, 90020, 'R');
    check(!dvbridge_fel_layer_rpu(f, 90100, &out) && !out, "the time of a packet after a join is not that of one before it");
    av_frame_free(&out);
    put(f, 90020, 'R', 3);
    check(get_own(f, 90100, 'R', 3), "and it is had when that packet comes");
    dvbridge_fel_base_flushed(f);
    queue_own(f, 160, 40, 'R');
    check(!dvbridge_fel_layer_rpu(f, 160, &out) && !out, "a seek forgets previous readings");
    av_frame_free(&out);
    dvbridge_fel_base_flushed(f);
}

static bool final_choice(struct dvbridge_fel *f, const AVFrame *frame, uint8_t unit, uint8_t value)
{
    const uint8_t bytes[] = {25, 8, unit, 0x80, 0}, data[] = {25, 0x42, value};
    const AVFrameSideData *c, *p;
    return dvbridge_fel_picture_metadata(f, frame, bytes, sizeof(bytes), data, sizeof(data), &c, &p);
}

static void handover(struct dvbridge_fel *f)
{
    put(f, 10, 'R', 1);
    put(f, 20, 'R', 2);
    queue_own(f, 30, 20, 'R');
    AVFrame *out = NULL;
    check(dvbridge_fel_layer_rpu(f, 30, &out) && equals(out, 'R', 2), "second interpretation is available");
    check(final_choice(f, out, 'S', 2), "different bytes still select the layer");
    check(!final_choice(f, out, 'R', 2), "equal readings keep the base picture");
    f->rpu.use_prev = 1;
    check(final_choice(f, out, 'R', 1), "different inherited mapping selects the layer");
    check(!final_choice(f, out, 'R', 2), "the same inherited mapping keeps the base picture");
    f->rpu.use_prev = 0;
    f->rpu.compressed = 1;
    check(final_choice(f, out, 'R', 1), "different compressed metadata selects the layer");
    check(!final_choice(f, out, 'R', 2), "the same compressed metadata keeps the base picture");
    const AVFrameSideData *c, *p;
    const uint8_t coded[] = {25, 8, 'R', 0x80};
    const uint8_t shorter[] = {25, 0x42};
    check(dvbridge_fel_picture_metadata(f, out, coded, sizeof(coded), shorter, sizeof(shorter), &c, &p),
          "a common prefix is not enough");
    if (out)
        av_frame_remove_side_data(out, AV_FRAME_DATA_DOVI_RPU_BUFFER);
    check(!final_choice(f, out, 'R', 1), "a repeated reading without its own RPU cannot replace the base");
    av_frame_free(&out);
    f->rpu.compressed = 0;
    dvbridge_fel_base_flushed(f);
}

static void lifetime(struct dvbridge_fel *f)
{
    AVFrame *out = NULL;
    for (unsigned i = 0; i < 3 * RING_MAX; ++i)
        put(f, i, 'R', 7);
    bool shared = f->ring[0].reading && f->ring[0].reading->users == RING_MAX;
    for (unsigned i = 1; i < RING_MAX; ++i)
        shared &= f->ring[0].reading == f->ring[i].reading;
    check(shared, "identical readings share storage across wraparound");
    queue_own(f, 200, 2 * RING_MAX - 1, 'R');
    check(!dvbridge_fel_layer_rpu(f, 200, &out) && !out, "no reuse of an evicted carrier");
    av_frame_free(&out);
    queue_own(f, 201, 2 * RING_MAX, 'R');
    check(dvbridge_fel_layer_rpu(f, 201, &out) && equals(out, 'R', 7), "oldest retained carrier");
    for (unsigned i = 0; i < RING_MAX; ++i)
        put(f, 300 + i, 'R', i + 10);
    check(equals(out, 'R', 7), "a returned frame outlives the last cache reference");
    queue_own(f, 400, 300, 'R');
    check(get_own(f, 400, 'R', 10), "distinct readings fill the whole window");
    queue_own(f, 401, 300 + RING_MAX - 1, 'R');
    check(get_own(f, 401, 'R', RING_MAX + 9), "newest distinct reading");
    dvbridge_fel_base_flushed(f);
    check(equals(out, 'R', 7), "a returned frame outlives a seek");
    av_frame_free(&out);
}

static void pending(struct dvbridge_fel *f)
{
    AVFrame *out = NULL;
    put(f, 10, 'R', 2);
    struct dvbridge_fel_rpu rpu = unit_rpu('R');
    add_mark(f, 40, 12, DVBRIDGE_LAYER_WANTED, &rpu);
    check(!take_mark(f, 0, 40, &out) && !out && f->num_skipped == 1, "an undecoded layer waits for its carrier");
    av_frame_free(&out);
    dvbridge_fel_base_picture(f, 12);
    check(f->num_skipped == 1 && take_mark(f, 0, 40, &out) == 4 && out && !out->nb_side_data && !f->num_skipped,
          "an unreadable carrier cannot stall the layer or borrow a reading");
    av_frame_free(&out);
    put(f, AV_NOPTS_VALUE, 'R', 3);
    queue_own(f, 41, AV_NOPTS_VALUE, 'R');
    check(!dvbridge_fel_layer_rpu(f, 41, &out) && !out, "no guessed carrier");
    av_frame_free(&out);
    queue_own(f, 42, 10, 'S');
    check(without_layer(f, 42, 0, false, &out) == 2 && !out, "carrier alone is not a match");
    queue_own(f, 43, 14, 'R');
    check(without_layer(f, 43, 0, false, &out) == 0 && !out, "a missing layer waits for its carrier");
    av_frame_free(&out);
    put(f, 14, 'R', 4);
    check(without_layer(f, 43, 0, false, &out) == 4 && equals(out, 'R', 4), "a late carrier satisfies the wait");
    av_frame_free(&out);
    queue_own(f, 44, 19, 'R');
    out = av_frame_alloc();
    if (!out)
        abort();
    const int i = own_find(f, 44, 0);
    if (i < 0)
        abort();
    check(own_rpu_pending(f, out, i), "an unparsed picture waits for the correct reading");
    put(f, 19, 'R', 5);
    check(!own_rpu_pending(f, out, i), "an unparsed picture stops waiting at its carrier");
    own_metadata(f, out, i);
    check(equals(out, 'R', 5), "a restarted decoder receives the late interpretation");
    av_frame_free(&out);
    dvbridge_fel_base_flushed(f);
    put(f, INT64_MIN + 1, 'R', 1);
    put(f, INT64_MAX, 'R', 2);
    queue_own(f, 45, INT64_MIN + 1, 'R');
    queue_own(f, 46, INT64_MAX, 'R');
    check(get_own(f, 45, 'R', 1) && get_own(f, 46, 'R', 2), "timestamps at both limits");
    dvbridge_fel_base_flushed(f);
}

static void ambiguous(struct dvbridge_fel *f)
{
    f->timed = true;
    f->tolerance = 1;
    f->rpu.use_prev = 1;
    AVFrame *out = NULL;
    put(f, f->zero, 'R', 1);
    queue_own(f, 20, f->zero, 'R');
    check(get_own(f, 20, 'R', 1), "a unique zero is a valid carrier");
    note_base_time(f, f->zero);
    note_base_time(f, f->zero + 1);
    put(f, f->zero, 'R', 2);
    queue_own(f, 21, f->zero, 'R');
    check(!dvbridge_fel_layer_rpu(f, 21, &out) && !out, "a clamped carrier cannot select a dependent reading");
    av_frame_free(&out);
    /* after a join another time stands for 0: the one before is still that of no picture */
    const int64_t before = f->zero;
    dvbridge_fel_time_zero(f, before + 500000);
    queue_own(f, 30, before, 'R');
    check(!dvbridge_fel_layer_rpu(f, 30, &out) && !out, "nor can it after a join");
    av_frame_free(&out);
    put(f, f->zero, 'R', 4);
    queue_own(f, 40, f->zero, 'R');
    check(get_own(f, 40, 'R', 4), "the zero after a join is unique until two packets have it");
    dvbridge_fel_base_flushed(f);
    put(f, before, 'R', 5);
    queue_own(f, 50, before, 'R');
    check(get_own(f, 50, 'R', 5), "a seek forgets the zero from before a join as well");
    dvbridge_fel_base_flushed(f);
    put(f, f->zero, 'R', 3);
    queue_own(f, 22, f->zero, 'R');
    check(get_own(f, 22, 'R', 3), "zero becomes unique again after a seek");
    dvbridge_fel_base_flushed(f);
    f->rpu.use_prev = 0;
    f->timed = false;
    f->tolerance = 0;
}

int main(void)
{
    struct dvbridge_fel f = {0};
    f.last_base = f.zero_before = AV_NOPTS_VALUE; /* (as dvbridge_fel_create()) */
    sequence(&f);
    ambiguous(&f);
    handover(&f);
    lifetime(&f);
    pending(&f);
    printf("RPU CONTEXT %s (%u failed)\n", failures ? "FAILED" : "PASSED", failures);
    return failures != 0;
}
