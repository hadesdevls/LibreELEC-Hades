/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Exercise the enhancement decoder's real surface callback and retained reference.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define vaSyncSurface TestVaSyncSurface
#include <va/va.h>
#include "va_sync_fel_api.inc"

extern void Check(int, const char *);
extern void CheckFelLog(struct dvbridge_fel *, int);
enum { AV_HWDEVICE_TYPE_VAAPI = 1, AV_PIX_FMT_VAAPI = 2 };
typedef struct {
    uint8_t *data;
    size_t size;
    void (*release)(void *, uint8_t *);
    void *opaque;
} AVBufferRef;
typedef struct { int type; void *hwctx; } AVHWDeviceContext;
typedef struct { VADisplay display; } AVVAAPIDeviceContext;
typedef struct { AVBufferRef *hw_device_ctx; void *opaque; } AVCodecContext;
typedef struct { uint8_t *data[4]; int format; AVBufferRef *opaque_ref; } AVFrame;
static int allocation, calls, fail_ref;
static VAStatus driver_status;
static int64_t ns, driver_elapsed;
static int display;

static int TestClock(clockid_t clock, struct timespec *time_value)
{
    if (clock != CLOCK_MONOTONIC)
        abort();
    time_value->tv_sec = ns / 1000000000;
    time_value->tv_nsec = ns % 1000000000;
    return 0;
}
#define clock_gettime TestClock

static VAStatus TestVaSyncSurface(VADisplay dpy, VASurfaceID id)
{
    if (dpy != &display || id != 37)
        abort();
    ++calls;
    ns += driver_elapsed;
    return driver_status;
}
static int avcodec_default_get_buffer2(AVCodecContext *ctx, AVFrame *p, int flags)
{
    (void)ctx;
    (void)flags;
    p->data[3] = (uint8_t *)(uintptr_t)37;
    return allocation;
}
static AVBufferRef *av_buffer_ref(AVBufferRef *src)
{
    AVBufferRef *p = malloc(sizeof(*p));
    if (!p)
        abort();
    *p = *src;
    return p;
}
static AVBufferRef *av_buffer_create(uint8_t *data, size_t size, void (*release)(void *, uint8_t *),
                                    void *opaque, int flags)
{
    (void)flags;
    AVBufferRef ref = {data, size, release, opaque};
    return fail_ref ? NULL : av_buffer_ref(&ref);
}
static void av_buffer_unref(AVBufferRef **p)
{
    if (!*p)
        return;
    if ((*p)->release)
        (*p)->release((*p)->opaque, (*p)->data);
    free(*p);
    *p = NULL;
}

#include "va_sync_fel.inc"

void TestFel(void)
{
    struct surface_count count = {0};
    AVBufferRef surfaces = {(uint8_t *)&count, sizeof(count), NULL, NULL};
    struct dvbridge_fel f = {.surfaces = &surfaces, .sync_reused = true, .surface_limit = 32};
    AVVAAPIDeviceContext va = {&display};
    AVHWDeviceContext hw = {AV_HWDEVICE_TYPE_VAAPI, &va};
    AVBufferRef device = {(uint8_t *)&hw, sizeof(hw), NULL, NULL};
    AVCodecContext ctx = {&device, &f};
    struct dvbridge_fel_surfaces stats;
    struct dvbridge_fel_sync errors;
    Check(fixed_pool_vendor(NULL) && fixed_pool_vendor("VA-API NVDEC driver [direct backend]") &&
              !fixed_pool_vendor("Mesa") && !fixed_pool_vendor("Intel iHD"),
          "the fixed enhancement pool retains its driver selection");
    AVFrame held[6] = {0};
    const VAStatus result[] = {VA_STATUS_SUCCESS, VA_STATUS_ERROR_DECODING_ERROR,
                               -9, -10, VA_STATUS_ERROR_DECODING_ERROR, -11};
    const int duration[] = {100001, 100000, 0, 1, 100001, 99999};
    ns = 999950000;
    bool handed = true;
    for (int i = 0; i < 6; ++i)
    {
        held[i].format = AV_PIX_FMT_VAAPI;
        driver_status = result[i];
        driver_elapsed = duration[i];
        handed &= counted_buffer(&ctx, &held[i], 0) == 0 && held[i].opaque_ref != NULL &&
                  held[i].data[3] == (uint8_t *)(uintptr_t)37;
    }
    dvbridge_fel_surface_counts(&f, &stats);
    dvbridge_fel_sync_counts(&f, &errors);
    Check(handed && calls == 6 && stats.live == 6 && stats.peak == 6 && !stats.none_free,
          "all enhancement pictures keep their references, including reported errors");
    Check(stats.synced == 2, "only waits above 100 us counted across a second boundary");
    Check(errors.decode_errors == 2, "two enhancement decode errors despite different durations");
    Check(errors.other_errors == 3 && errors.last_other == -11,
          "other enhancement results counted separately with last status");
    CheckFelLog(&f, 0);
    for (int i = 5; i >= 0; --i)
        av_buffer_unref(&held[i].opaque_ref);
    Check(surfaces_live(&f) == 0, "last enhancement reference returns its surface");
    AVFrame tmp = {.format = AV_PIX_FMT_VAAPI};
    allocation = -12;
    Check(counted_buffer(&ctx, &tmp, 0) == -12 && calls == 6 && f.surface_failed &&
              f.surfaces_none_free == 1 && !tmp.opaque_ref, "starvation returns the allocation error before waiting");
    allocation = 0;
    for (int i = 0; i < 5; ++i)
    {
        f.sync_reused = i != 0;
        tmp.format = i == 1 ? 0 : AV_PIX_FMT_VAAPI;
        va.display = i == 2 ? NULL : &display;
        hw.type = i == 3 ? 0 : AV_HWDEVICE_TYPE_VAAPI;
        ctx.hw_device_ctx = i == 4 ? NULL : &device;
        if (counted_buffer(&ctx, &tmp, 0) != 0 || !tmp.opaque_ref)
            abort();
        av_buffer_unref(&tmp.opaque_ref);
    }
    Check(calls == 6 && !surfaces_live(&f), "no extra waits for growing, software or missing devices");
    ctx.hw_device_ctx = &device;
    fail_ref = 1;
    driver_status = VA_STATUS_SUCCESS;
    Check(!counted_buffer(&ctx, &tmp, 0) && !tmp.opaque_ref && !surfaces_live(&f) &&
              calls == 7 && f.surfaces_uncounted == 1, "failed reference does not consume another surface");
    dvbridge_fel_sync_counts(&f, &errors);
    Check(errors.decode_errors == 2 && errors.other_errors == 3 && errors.last_other == -11,
          "reading the error totals leaves them intact");
    CheckFelLog(&f, 1);
    dvbridge_fel_sync_counts(&f, NULL);
    dvbridge_fel_sync_counts(NULL, &errors);
    Check(!errors.decode_errors && !errors.other_errors && !errors.last_other, "absent layer has no errors");
}
