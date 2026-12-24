// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Hold the first fill with a condition variable. No assumption about thread
// speeds: an early first picture cannot wait for a different table.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <pthread.h>
#include <time.h>

enum { DVBRIDGE_GAMUT_TABLE_FINE = 1, PL_COLOR_PRIM_BT_2020, PL_COLOR_TRC_PQ };
static const int GAMUT_FINE[] = {12}, GAMUT_STANDARD[] = {6};
struct dvbridge_gamut_made {
    unsigned serial;
    bool ahead, ahead_other;
    double make_ms, lead_ms, wait_ms;
};
struct pl_fmt_t { int type, component_depth[4]; };
struct pl_gamut_map_params { int width, height, seed; };
struct pl_gamut_table {
    struct pl_gamut_map_params params;
    const struct pl_fmt_t *fmt;
    uint64_t signature;
    size_t bytes;
};
struct pl_color_space { int primaries, transfer; };
struct dvbridge_hdr10_mapping { bool enabled; struct pl_gamut_table table; };
struct pl_color_map_params { struct pl_gamut_table table; };

static pthread_mutex_t test_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t test_update = PTHREAD_COND_INITIALIZER;
static int fills, active, peak, workers, threads_started, calls[256], checks, failed;
static bool hold, deny_thread;
static int waiters;
static int observe_wait(pthread_cond_t *cond, pthread_mutex_t *lock)
{
    pthread_mutex_lock(&test_lock);
    ++waiters;
    pthread_cond_broadcast(&test_update);
    pthread_mutex_unlock(&test_lock);
    int ret = pthread_cond_wait(cond, lock);
    pthread_mutex_lock(&test_lock);
    --waiters;
    pthread_mutex_unlock(&test_lock);
    return ret;
}
static atomic_bool deny_buffer, deny_job;
static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}
static void check(bool ok, const char *what)
{
    ++checks;
    if (!ok) {
        ++failed;
        printf("FAIL: %s\n", what);
    }
}
static bool dvbridge_hdr10_mapping_valid(const struct dvbridge_hdr10_mapping *m)
{
    return m->table.bytes > 0;
}
static void dvbridge_display_mapping(const struct dvbridge_hdr10_mapping *m, const int *dims,
                                     struct pl_color_space *src, struct pl_color_space *dst,
                                     struct pl_color_map_params *p, void *level1)
{
    (void)src; (void)level1;
    *dst = (struct pl_color_space){0};
    p->table = m->table;
    p->table.bytes *= dims[0];
}
static bool pl_color_map_gamut_table(void *gpu, const struct pl_color_map_params *p,
                                     struct pl_color_space src, struct pl_color_space dst,
                                     struct pl_gamut_table *table)
{
    (void)src; (void)dst;
    *table = p->table;
    return gpu && table->signature;
}
static inline bool pl_gamut_map_params_equal(const struct pl_gamut_map_params *a,
                                             const struct pl_gamut_map_params *b)
{
    return a->width == b->width && a->height == b->height && a->seed == b->seed;
}
static int code(const struct pl_gamut_table *table)
{
    return table->params.seed + table->params.width + table->fmt->component_depth[0] +
           table->fmt->type;
}
static void pl_gamut_table_fill(void *dst, const struct pl_gamut_table *table)
{
    pthread_mutex_lock(&test_lock);
    ++fills;
    ++calls[table->signature];
    if (++active > peak)
        peak = active;
    pthread_cond_broadcast(&test_update);
    while (hold)
        pthread_cond_wait(&test_update, &test_lock);
    memset(dst, code(table), table->bytes);
    --active;
    pthread_mutex_unlock(&test_lock);
}
struct invocation { void *(*fn)(void *); void *arg; };
static void *invoke(void *p)
{
    const struct invocation call = *(struct invocation *)p;
    free(p);
    call.fn(call.arg);
    pthread_mutex_lock(&test_lock);
    --workers;
    pthread_cond_broadcast(&test_update);
    pthread_mutex_unlock(&test_lock);
    return NULL;
}
static int begin(pthread_t *t, const pthread_attr_t *attr, void *(*fn)(void *), void *arg)
{
    if (deny_thread)
        return EAGAIN;
    struct invocation *call = malloc(sizeof(*call));
    if (!call)
        abort();
    *call = (struct invocation){fn, arg};
    pthread_mutex_lock(&test_lock);
    ++workers;
    ++threads_started;
    pthread_mutex_unlock(&test_lock);
    const int ret = pthread_create(t, attr, invoke, call);
    if (ret)
        abort();
    return ret;
}
static uintptr_t watched;
static _Thread_local int locked;
static atomic_int slow_frees;
static void *reserve(size_t n)
{
    if (locked)
        abort();
    return atomic_load(&deny_buffer) ? NULL : malloc(n);
}
static void release(void *p)
{
    /* Watch the ready buffer while its only reader takes the result. */
    if (p && locked && (uintptr_t)p == watched)
        ++slow_frees;
    free(p);
}
static void *blank(size_t n, size_t s) { return atomic_load(&deny_job) ? NULL : calloc(n,s); }
#define pthread_mutex_lock(m) (++locked, pthread_mutex_lock(m))
#define pthread_mutex_unlock(m) (--locked, pthread_mutex_unlock(m))
#define free release
#define malloc reserve
#define calloc blank
#define pthread_create begin
#define pthread_cond_wait observe_wait
#include "gamut.inc"
#undef pthread_cond_wait
#undef pthread_create
#undef calloc
#undef malloc
#undef free
#undef pthread_mutex_lock
#undef pthread_mutex_unlock

static void reset(void)
{
    pthread_mutex_lock(&test_lock);
    if (workers || active || waiters)
        abort();
    fills = peak = threads_started = 0;
    memset(calls, 0, sizeof(calls));
    hold = true;
    pthread_mutex_unlock(&test_lock);
}
static void wait_for(int n)
{
    pthread_mutex_lock(&test_lock);
    while (active < n)
        pthread_cond_wait(&test_update, &test_lock);
    pthread_mutex_unlock(&test_lock);
}
static void finish(void)
{
    pthread_mutex_lock(&test_lock);
    hold = false;
    pthread_cond_broadcast(&test_update);
    while (workers)
        pthread_cond_wait(&test_update, &test_lock);
    pthread_mutex_unlock(&test_lock);
}
static int devices[2];
static struct pl_fmt_t base = {.component_depth = {16}};
static struct dvbridge_hdr10_mapping mapping(int id)
{
    return (struct dvbridge_hdr10_mapping){true, {{2, 3, id}, &base, (uint64_t)id, 8}};
}
static struct dvbridge_renderer renderer(int device)
{
    return (struct dvbridge_renderer){.gpu = &devices[device]};
}
static bool ask(struct dvbridge_renderer *r, int id)
{
    const struct dvbridge_hdr10_mapping m = mapping(id);
    return gamut_ahead_start(r, &m);
}
static bool read_table(struct dvbridge_renderer *r, int id, int expected, size_t bytes)
{
    unsigned char b[98] = {0};
    if (!gamut_take(r, id, b+1, bytes) || b[0] || b[bytes+1])
        return false;
    for (unsigned i = 1; i <= bytes; ++i)
        if (b[i] != expected)
            return false;
    return true;
}
static void rapid(void)
{
    struct dvbridge_renderer r = renderer(0);
    reset();
    check(ask(&r,1), "start");
    wait_for(1);
    for (int i=2; i<=12; ++i)
        check(ask(&r,i), "replace");
    finish();
    printf("12 targets, %d workers, %d fills, %d peak\n", threads_started, fills, peak);
    check(threads_started==1 && peak==1, "one worker per device");
    check(fills==2 && calls[1]==1 && calls[12]==1, "only first and last");
    watched = r.ahead.job ? (uintptr_t)r.ahead.job->data : 0;
    check(read_table(&r,12,30,48), "latest bytes");
    watched = 0;
    check(!atomic_load(&slow_frees), "release table outside lock");
    struct dvbridge_gamut_made made;
    check(dvbridge_render_gamut_made(&r,&made) && made.serial==1 && made.ahead &&
          made.make_ms>=0 && made.wait_ms>=0 && made.lead_ms>=0, "timings");
    check(!ask(&r,12), "already in the shader");
    gamut_ahead_forget(&r);
}

struct client {
    struct dvbridge_renderer r;
    int id;
    bool ok;
};
static void *receive(void *arg)
{
    struct client *c = arg;
    c->ok = read_table(&c->r, c->id, c->id + 18, 48);
    return NULL;
}
static void wait_readers(int n)
{
    pthread_mutex_lock(&test_lock);
    while (waiters < n)
        pthread_cond_wait(&test_update, &test_lock);
    pthread_mutex_unlock(&test_lock);
}
static void simultaneous(void)
{
    struct client a = {renderer(0), 21, false}, b = {renderer(0), 21, false};
    pthread_t x, y;
    reset();
    check(ask(&a.r, 21) && ask(&b.r, 21), "shared initial request");
    wait_for(1);
    if (pthread_create(&x, NULL, receive, &a) || pthread_create(&y, NULL, receive, &b))
        abort();
    wait_readers(2);
    finish();
    pthread_join(x, NULL);
    pthread_join(y, NULL);
    check(a.ok && b.ok && calls[21] == 1, "two waiters, one fill");
    struct dvbridge_renderer other = renderer(0);
    reset();
    check(ask(&other, 22), "unrelated calculation");
    wait_for(1);
    a.id = b.id = 23;
    check(ask(&a.r, 23) && ask(&b.r, 23), "shared pending request");
    if (pthread_create(&x, NULL, receive, &a))
        abort();
    wait_for(2);
    if (pthread_create(&y, NULL, receive, &b))
        abort();
    wait_readers(1);
    check(ask(&other, 24), "another replacement queued");
    finish();
    pthread_join(x, NULL);
    pthread_join(y, NULL);
    check(a.ok && b.ok && calls[23] == 1 && calls[24] == 1 && threads_started == 1,
          "share the foreground fill without taking over the queue");
    check(!a.r.gamut_made.ahead && b.r.gamut_made.ahead, "foreground and shared delivery");
    check(read_table(&other, 24, 42, 48), "latest worker result");
}
static void *change(void *arg)
{
    struct client *c = arg;
    c->ok = true;
    for (int i = 0; i < 200; ++i) {
        const int id = 30 + (i + c->id) % 9;
        if (!ask(&c->r, id)) {
            c->ok &= c->r.gamut_held == (uint64_t)id;
            continue;
        }
        if (i % 4 == 0) {
            gamut_ahead_forget(&c->r);
        } else if (i % 4 == 1) {
            unsigned char buf[48] = {0};
            const bool got = gamut_take(&c->r, id, buf, sizeof(buf));
            for (unsigned k = 0; k < sizeof(buf); ++k)
                c->ok &= buf[k] == (got ? id + 18 : 0);
            if (!got)
                gamut_made_here(&c->r, id, buf, sizeof(buf), 1.0);
        }
    }
    gamut_ahead_forget(&c->r);
    return NULL;
}
static void churn(void)
{
    struct client readers[6];
    pthread_t threads[6];
    reset();
    finish();
    for (int j = 0; j < 6; ++j) {
        readers[j] = (struct client){renderer(j % 2), j, false};
        if (pthread_create(&threads[j], NULL, change, &readers[j]))
            abort();
    }
    for (int j = 0; j < 6; ++j) {
        pthread_join(threads[j], NULL);
        check(readers[j].ok, "concurrent changes and destruction");
    }
    finish();
}
static void shared(void)
{
    struct dvbridge_renderer a=renderer(0), b=renderer(0), c=renderer(1);
    reset();
    check(ask(&a,1), "share start");
    wait_for(1);
    check(ask(&a,2) && ask(&a,1) && ask(&b,1), "A, B, A and another reader");
    check(ask(&c,1), "another device");
    wait_for(2);
    finish();
    check(threads_started==2 && peak==2 && fills==2 && calls[1]==2, "share only within a device");
    check(read_table(&a,1,19,48) && read_table(&b,1,19,48) && read_table(&c,1,19,48), "shared bytes");
    reset();
    check(ask(&a,3), "request");
    wait_for(1);
    check(ask(&b,4) && ask(&a,5), "replace another renderer's pending request");
    finish();
    const bool skipped = !read_table(&b,4,22,48);
    check(read_table(&a,5,23,48) && skipped, "skip obsolete request");
    check(fills==2 && !calls[4], "no superseded calculation");
}
static void early(void)
{
    struct dvbridge_renderer a=renderer(0), b=renderer(0);
    unsigned char buf[96]={0};
    reset();
    check(ask(&a,1), "first starts");
    wait_for(1);
    check(ask(&b,2) && !gamut_take(&b,2,buf,48), "foreground cannot wait behind another request");
    gamut_made_here(&b,2,buf,48,2.5);
    check(!b.gamut_made.ahead && !b.gamut_made.ahead_other && b.gamut_made.make_ms==2.5,
          "foreground timing");
    check(ask(&a,3), "before destruction");
    dvbridge_render_use_gamut_ahead(&a,false);
    check(!ask(&a,4) && !a.ahead.job, "disabled drops pending");
    dvbridge_render_use_gamut_ahead(&a,true);
    check(ask(&a,5), "replacement");
    gamut_ahead_forget(&a);
    finish();
    check(fills==1, "no abandoned work");
    reset();
    check(ask(&a,7), "other target");
    wait_for(1);
    check(!gamut_take(&a,8,buf,48), "reject other signature");
    gamut_made_here(&a,8,buf,48,1);
    check(a.gamut_made.ahead_other && !a.gamut_made.ahead, "mismatch recorded");
    finish();
    reset();
    check(ask(&a,9), "different size");
    finish();
    check(!gamut_take(&a,9,buf,96) && buf[0]==0, "reject other size");
    gamut_ahead_forget(&a);
}
static void variants(void)
{
    for (int i=0;i<5;i++) {
        struct dvbridge_renderer r=renderer(0);
        struct dvbridge_hdr10_mapping request=mapping(6);
        struct pl_fmt_t format=base;
        reset();
        check(ask(&r,6),"reference format");
        wait_for(1);
        switch(i) {
        case 0: request.table.params.width=3;request.table.params.height=2;break;
        case 1: ++request.table.params.seed;break;
        case 2: format.component_depth[0]=32;break;
        case 3: format.type=1;break;
        default: r.gamut_asked=DVBRIDGE_GAMUT_TABLE_FINE;break;
        }
        request.table.fmt=&format;
        const int expected=code(&request.table);
        check(gamut_ahead_start(&r,&request),"change request");
        format.component_depth[0]=0;
        finish();
        check(fills==2 && read_table(&r,6,expected,i==4?96:48), "different form, copied format");
        gamut_ahead_forget(&r);
    }
}
static void errors(void)
{
    struct dvbridge_renderer a=renderer(0);
    reset();
    deny_thread=true;
    check(!ask(&a,1) && !a.ahead.job, "no worker");
    deny_thread=false;
    atomic_store(&deny_job,true);
    check(!ask(&a,1) && !a.ahead.job, "no job");
    atomic_store(&deny_job,false);
    atomic_store(&deny_buffer,true);
    check(ask(&a,1),"worker accepted");
    finish();
    check(!read_table(&a,1,19,48) && !a.ahead.job, "no buffer, use normal fill");
    atomic_store(&deny_buffer,false);
    reset();
    check(ask(&a,2), "recovery");
    wait_for(1);
    check(ask(&a,3) && !ask(&a,0), "no table needed");
    finish();
    check(fills==1 && !a.ahead.job, "drop obsolete table on no-op");
    reset();
    check(ask(&a,4), "reuse");
    wait_for(1);
    check(ask(&a,5) && !ask(&a,1), "use the held table");
    finish();
    check(fills==1 && !a.ahead.job, "drop work when the shader has the table");
}

int main(void)
{
    rapid();
    shared();
    early();
    variants();
    errors();
    simultaneous();
    churn();
    check(gamut_jobs==NULL, "all jobs released");
    printf("%d checks, %d failures\n",checks,failed);
    return failed!=0;
}
