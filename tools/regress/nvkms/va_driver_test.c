/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * nvidia-vaapi-driver of the image (vabackend.c, the codecs and the copy of its direct backend, as they
 * are compiled for it), over a CUDA and an NVDEC made here. That NVDEC knows what picture each of its
 * surfaces holds, so it sees what a card would only show as a broken image: a picture decoded from a
 * surface that no longer holds its reference, one written over before it was copied, a decoder destroyed
 * with a picture mapped. A client asks for surfaces, keeps references and shows pictures as Kodi and
 * FFmpeg do, and checks the number of the picture it is going to show.
 *
 * usage: va_driver_test missing|blit|grain|all|policy|fit|grow|stuck
 */
#include "vabackend.c"

#include <signal.h>

extern const NVBackend DIRECT_BACKEND;

static unsigned checks, failed;
static void check(bool ok, const char *what, long a, long b) {
    checks++;
    if (!ok && ++failed <= 20) {
        printf("FAILED %s (%ld, %ld)\n", what, a, b);
    }
}

static unsigned seed = 1;
static unsigned dice(unsigned n) {
    seed = seed * 1103515245u + 12345u;
    return (seed >> 16) % n;
}

/* ------------------------------------------------------------------ the card */
typedef enum { GOOD, LUMA, CHROMA, MAP, REALISE, DECODE, POP, KINDS } Fault;
#ifdef BEFORE
// the driver as published: the last kind left the surface waiting for good, and the test with it
#define FAULTS POP
#else
#define FAULTS KINDS
#endif
typedef struct {
    int surfaces;
    int content[32];
    bool waiting[32]; // decoded, and not copied yet
    bool alive;
} Decoder;
typedef struct {
    int picture;
} Plane;

static pthread_mutex_t card = PTHREAD_MUTEX_INITIALIZER;
static Decoder decoders[64];
static int created, room = 1000, lastCreated;
static int decodersAlive, mapped, mappedPicture, planeCopies;
static int wrongReferences, overwritten, badIndexes, mappedAtDestroy, decodedPictures;
static unsigned slowMap;
static bool stopMap;
static int faultEvery;

static Fault faultOf(int picture) {
    if (faultEvery == 0 || picture % faultEvery != 0) {
        return GOOD;
    }
    return (Fault) (picture / faultEvery % FAULTS);
}

static CUresult CUDAAPI pushCurrent(CUcontext c) { return CUDA_SUCCESS; }
static __thread Fault popFault;
static CUresult CUDAAPI popCurrent(CUcontext *c) {
    const Fault now = popFault;
    popFault = GOOD;
    return now == POP ? CUDA_ERROR_UNKNOWN : CUDA_SUCCESS;
}
static CUresult CUDAAPI errorString(CUresult r, const char **s) {
    *s = "made here";
    return CUDA_SUCCESS;
}
static CUresult CUDAAPI createDecoder(CUvideodecoder *d, CUVIDDECODECREATEINFO *info) {
    pthread_mutex_lock(&card);
    CUresult result = (CUresult) 2; // out of memory: the header has no name for it
    if ((int) info->ulNumDecodeSurfaces <= room) {
        Decoder *made = &decoders[created++];
        memset(made, 0, sizeof(*made));
        memset(made->content, 0xff, sizeof(made->content));
        made->surfaces = lastCreated = (int) info->ulNumDecodeSurfaces;
        made->alive = true;
        decodersAlive++;
        *d = made;
        result = CUDA_SUCCESS;
    }
    pthread_mutex_unlock(&card);
    return result;
}
static CUresult CUDAAPI destroyDecoder(CUvideodecoder d) {
    pthread_mutex_lock(&card);
    Decoder *dec = d;
    mappedAtDestroy += mapped != 0;
    for (int i = 0; i < 32; i++) {
        overwritten += dec->waiting[i];
    }
    dec->alive = false;
    decodersAlive--;
    pthread_mutex_unlock(&card);
    return CUDA_SUCCESS;
}
static void reference(const Decoder *dec, int idx, int picture) {
    if (idx < 0 || idx >= dec->surfaces) {
        badIndexes += idx >= dec->surfaces;
        // (no reference, whose number is 0; or one that lost its index)
        wrongReferences += picture != 0;
        return;
    }
    wrongReferences += dec->content[idx] != picture;
}
static int referenceNumbers[16]; // AV1: the parameters do not carry the number of a reference
static bool av1;
static CUresult CUDAAPI decodePicture(CUvideodecoder d, CUVIDPICPARAMS *p) {
    pthread_mutex_lock(&card);
    Decoder *dec = d;
    int picture;
    if (av1) {
        picture = p->CodecSpecific.av1.base_qindex;
        for (int i = 0; i < 8; i++) {
            // (one byte: 255 is none)
            const int idx = p->CodecSpecific.av1.ref_frame_map[i];
            reference(dec, idx == 255 ? -1 : idx, referenceNumbers[i]);
        }
    } else if (p->CodecSpecific.h264.num_ref_frames == -1) {
        picture = 0;
    } else {
        picture = p->CodecSpecific.hevc.CurrPicOrderCntVal;
        for (int i = 1; i < 16; i++) {
            reference(dec, p->CodecSpecific.hevc.RefPicIdx[i], p->CodecSpecific.hevc.PicOrderCntVal[i]);
        }
    }
    const Fault fault = faultOf(picture);
    const int idx = p->CurrPicIdx;
    if (!dec->alive || idx < 0 || idx >= dec->surfaces) {
        badIndexes++;
    } else if (fault != DECODE) {
        overwritten += dec->waiting[idx];
        dec->content[idx] = picture;
        dec->waiting[idx] = fault != POP;
        if (av1 && p->CodecSpecific.av1.apply_grain) {
            // the clean picture, which is the reference
            const int clean = p->CodecSpecific.av1.decodePicIdx;
            overwritten += dec->waiting[clean];
            dec->content[clean] = picture;
        }
    }
    decodedPictures++;
    popFault = fault;
    pthread_mutex_unlock(&card);
    return fault == DECODE ? CUDA_ERROR_INVALID_VALUE : CUDA_SUCCESS;
}
static CUresult CUDAAPI mapFrame(CUvideodecoder d, int idx, CUdeviceptr *ptr, unsigned int *pitch, CUVIDPROCPARAMS *p) {
    while (__atomic_load_n(&stopMap, __ATOMIC_ACQUIRE)) {
        usleep(200);
    }
    if (slowMap != 0) {
        usleep(slowMap);
    }
    pthread_mutex_lock(&card);
    Decoder *dec = d;
    CUresult result = CUDA_SUCCESS;
    if (idx < 0 || idx >= dec->surfaces || !dec->alive) {
        badIndexes++;
        result = CUDA_ERROR_INVALID_VALUE;
    } else if (faultOf(dec->content[idx]) == MAP) {
        dec->waiting[idx] = false;
        result = CUDA_ERROR_UNKNOWN;
    } else {
        // (what is mapped is a copy of its own: the surface can be decoded into again from here on)
        mapped++;
        mappedPicture = dec->content[idx];
        dec->waiting[idx] = false;
        planeCopies = 0;
        *ptr = (CUdeviceptr) (0x1000 + idx);
        *pitch = 3840 * 2;
    }
    pthread_mutex_unlock(&card);
    return result;
}
static CUresult CUDAAPI unmapFrame(CUvideodecoder d, CUdeviceptr ptr) {
    // (late, as it can be: the surface has been told that its picture is there by now)
    if (slowMap != 0) {
        usleep(slowMap);
    }
    pthread_mutex_lock(&card);
    mapped--;
    pthread_mutex_unlock(&card);
    return CUDA_SUCCESS;
}
static int blitFault = -1; // the plane that a copy between surfaces loses
static CUresult copyPlane(const CUDA_MEMCPY2D *c) {
    if (c->dstMemoryType != CU_MEMORYTYPE_ARRAY) {
        return CUDA_SUCCESS; // (read by the client)
    }
    pthread_mutex_lock(&card);
    if (c->srcMemoryType == CU_MEMORYTYPE_ARRAY) {
        const bool lost = blitFault-- == 0;
        if (!lost) {
            ((Plane *) c->dstArray)->picture = ((const Plane *) c->srcArray)->picture;
        }
        pthread_mutex_unlock(&card);
        return lost ? CUDA_ERROR_UNKNOWN : CUDA_SUCCESS;
    }
    const Fault fault = faultOf(mappedPicture);
    const int plane = planeCopies++;
    const bool bad = (fault == LUMA && plane == 0) || (fault == CHROMA && plane == 1);
    if (!bad) {
        ((Plane *) c->dstArray)->picture = mappedPicture;
    }
    pthread_mutex_unlock(&card);
    return bad ? CUDA_ERROR_UNKNOWN : CUDA_SUCCESS;
}
static CUresult CUDAAPI copy2D(const CUDA_MEMCPY2D *c) { return copyPlane(c); }
static CUresult CUDAAPI copy2DAsync(const CUDA_MEMCPY2D *c, CUstream s) { return copyPlane(c); }

static CudaFunctions cudaTable = {.cuCtxPushCurrent = pushCurrent,
                                  .cuCtxPopCurrent = popCurrent,
                                  .cuGetErrorString = errorString,
                                  .cuMemcpy2D = copy2D,
                                  .cuMemcpy2DAsync = copy2DAsync};
static CuvidFunctions cuvidTable = {.cuvidCreateDecoder = createDecoder,
                                    .cuvidDestroyDecoder = destroyDecoder,
                                    .cuvidDecodePicture = decodePicture,
                                    .cuvidMapVideoFrame = mapFrame,
                                    .cuvidUnmapVideoFrame = unmapFrame};

/* The backend: the images are made here, the copy is the one of the driver. */
static bool realise(NVDriver *drv, NVSurface *surface) {
    if (faultOf(mappedPicture) == REALISE) {
        return false;
    }
    if (surface->backingImage == NULL) {
        BackingImage *img = calloc(1, sizeof(*img));
        img->format = NV_FORMAT_P010;
        img->surface = surface;
        pthread_mutex_init(&img->mutex, NULL);
        pthread_cond_init(&img->cond, NULL);
        img->syncInitialized = true;
        for (int i = 0; i < 2; i++) {
            Plane *plane = malloc(sizeof(*plane));
            plane->picture = -3; // (nothing yet)
            img->arrays[i] = (CUarray) plane;
        }
        surface->backingImage = img;
    }
    return true;
}
static bool exportPicture(NVDriver *drv, CUdeviceptr ptr, NVSurface *surface, uint32_t pitch) {
    if (!realise(drv, surface)) {
#ifdef BEFORE
        nvSetSurfaceResolving(surface, false); // (its direct backend did; the other one did not)
#endif
        return false;
    }
    return DIRECT_BACKEND.exportCudaPtr(drv, ptr, surface, pitch);
}
static void detach(NVDriver *drv, NVSurface *surface) {
    BackingImage *img = surface->backingImage;
    if (img != NULL) {
        // (as the driver, which keeps an image that is being copied into)
        pthread_mutex_lock(&img->mutex);
        while (img->resolving) {
            pthread_cond_wait(&img->cond, &img->mutex);
        }
        pthread_mutex_unlock(&img->mutex);
        free(img->arrays[0]);
        free(img->arrays[1]);
        free(img);
        surface->backingImage = NULL;
    }
}
static const NVBackend madeHere = {.name = "test",
                                   .exportCudaPtr = exportPicture,
                                   .detachBackingImageFromSurface = detach,
                                   .realiseSurface = realise};

/* ---------------------------------------------------------------- the client */
enum { SURFACES = 40 };
typedef struct {
    struct VADriverContext va;
    NVDriver drv;
    VAConfigID config;
    VAContextID context;
    VASurfaceID surface[SURFACES];
    int count;
    int users[SURFACES]; // references and pictures on their way to the screen
    int freed[SURFACES], numFreed;
} Client;

static void take(Client *c, int s) { c->users[s]++; }
static void drop(Client *c, int s) {
    if (--c->users[s] == 0) {
        c->freed[c->numFreed++] = s;
    }
}
// the last one that came back, waited for, as Kodi does with this driver
static int get(Client *c) {
    check(c->numFreed > 0, "the client runs out of surfaces", c->count, 0);
    if (c->numFreed == 0) {
        exit(1);
    }
    const int s = c->freed[--c->numFreed];
    nvSyncSurface(&c->va, c->surface[s]);
    c->users[s] = 1;
    return s;
}

static VAStatus openClient(Client *c, cudaVideoCodec codec, VAProfile profile, int asked) {
    memset(c, 0, sizeof(*c));
    NVDriver *drv = &c->drv;
    c->va.pDriverData = drv;
    drv->cu = cu = &cudaTable;
    drv->cv = cv = &cuvidTable;
    drv->backend = &madeHere;
    drv->cudaGpuId = -1;
#ifndef BEFORE
    drv->fitDecodeSurfaces = defaultFitDecodeSurfaces(deviceTotalMemory(-1));
#endif
    pthread_mutexattr_t attrib;
    pthread_mutexattr_init(&attrib);
    pthread_mutexattr_settype(&attrib, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&drv->objectCreationMutex, &attrib);
    pthread_mutex_init(&drv->imagesMutex, &attrib);
    pthread_mutex_init(&drv->exportMutex, NULL);
    created = 0;
    av1 = codec == cudaVideoCodec_AV1;

    Object cfgObject = allocateObject(drv, OBJECT_TYPE_CONFIG, sizeof(NVConfig));
    c->config = cfgObject->id;
    *(NVConfig *) cfgObject->obj = (NVConfig) {.profile = profile,
                                               .entrypoint = VAEntrypointVLD,
                                               .surfaceFormat = cudaVideoSurfaceFormat_P016,
                                               .chromaFormat = cudaVideoChromaFormat_420,
                                               .bitDepth = 10,
                                               .cudaCodec = codec};
    c->count = asked;
    VAStatus status = nvCreateSurfaces2(&c->va, VA_RT_FORMAT_YUV420_10, 3840, 2160, c->surface, asked, NULL, 0);
    check(status == VA_STATUS_SUCCESS, "surfaces", status, asked);
    for (int i = 0; i < asked; i++) {
        c->freed[c->numFreed++] = asked - 1 - i;
    }
    return nvCreateContext(&c->va, c->config, 3840, 2160, VA_PROGRESSIVE, c->surface, asked, &c->context);
}
static void closeClient(Client *c) {
    for (int i = 0; i < c->count; i++) {
        nvDestroySurfaces(&c->va, &c->surface[i], 1);
    }
    nvDestroyContext(&c->va, c->context);
    check(decodersAlive == 0, "a decoder is left", decodersAlive, 0);
    check(mapped == 0, "a picture is left mapped", mapped, 0);
    deleteObject(&c->drv, c->config);
    free(c->drv.objects.buf);
}

static VAStatus submit(Client *c, int target, const void *params, size_t size) {
    VABufferID id;
    VAStatus status = nvBeginPicture(&c->va, c->context, c->surface[target]);
    if (status != VA_STATUS_SUCCESS) {
        return status;
    }
    nvCreateBuffer(&c->va, c->context, VAPictureParameterBufferType, size, 1, (void *) params, &id);
    nvRenderPicture(&c->va, c->context, &id, 1);
    status = nvEndPicture(&c->va, c->context);
    nvDestroyBuffer(&c->va, id);
    return status;
}

/* what is on the screen, or about to be */
static struct {
    int surface, picture;
} screen[16];
static int onScreen, shownWrong, notShown, refused;
static void showOldest(Client *c) {
    const int s = screen[0].surface, picture = screen[0].picture;
    memmove(screen, screen + 1, --onScreen * sizeof(screen[0]));
    const VAStatus status = nvSyncSurface(&c->va, c->surface[s]);
    const NVSurface *surface = nvSurfaceFromSurfaceId(&c->drv, c->surface[s]);
    if (status == VA_STATUS_SUCCESS) {
        const BackingImage *img = surface->backingImage;
        shownWrong += img == NULL || ((const Plane *) img->arrays[0])->picture != picture ||
                      ((const Plane *) img->arrays[1])->picture != picture;
    } else {
        refused += status != VA_STATUS_ERROR_DECODING_ERROR;
        notShown++;
    }
    drop(c, s);
}
static void show(Client *c, int s, int picture, int ahead) {
    screen[onScreen].surface = s;
    screen[onScreen++].picture = picture;
    take(c, s);
    while (onScreen > ahead) {
        showOldest(c);
    }
}

typedef struct {
    int surface, picture;
} Reference;
static Reference dpb[16];
static int held;
static void forget(Client *c, int i) {
    drop(c, dpb[i].surface);
    dpb[i] = dpb[--held];
}

// a stretch of an HEVC stream that holds up to <size> pictures, from a picture that refers to no other
static bool goesOn; // (or to the ones before)
static int keepsOne = 1; // (one of so many is a reference; the others are only shown)
static int hevc(Client *c, int first, int pictures, int size, int ahead) {
    int lost = 0;
    while (held > 0 && !goesOn) {
        forget(c, 0);
    }
    for (int n = first; n < first + pictures; n++) {
        const int s = get(c);
        VAPictureParameterBufferHEVC p = {.pic_width_in_luma_samples = 3840,
                                          .pic_height_in_luma_samples = 2160,
                                          .sps_max_dec_pic_buffering_minus1 = size - 1};
        p.CurrPic = (VAPictureHEVC) {.picture_id = c->surface[s], .pic_order_cnt = n};
        for (int i = 0; i < 15; i++) {
            p.ReferenceFrames[i] = i < held
                ? (VAPictureHEVC) {.picture_id = c->surface[dpb[i].surface],
                                   .pic_order_cnt = dpb[i].picture,
                                   .flags = i < 8 ? VA_PICTURE_HEVC_RPS_ST_CURR_BEFORE : 0}
                : (VAPictureHEVC) {.picture_id = VA_INVALID_SURFACE, .flags = VA_PICTURE_HEVC_INVALID};
        }
        const VAStatus status = submit(c, s, &p, sizeof(p));
        if (status == VA_STATUS_SUCCESS) {
            show(c, s, n, ahead);
            const bool reference = n % keepsOne == 0;
            if (reference && held == size - 1) {
                forget(c, dice(held));
            }
            if (reference && held < size - 1) {
                dpb[held++] = (Reference) {s, n};
                take(c, s);
            }
        } else {
            // FFmpeg drops it; whoever asks for the surface is not left waiting, nor told that it is there
            const VAStatus after = nvSyncSurface(&c->va, c->surface[s]);
            check(after == VA_STATUS_ERROR_DECODING_ERROR || faultOf(n) == GOOD, "the end of a picture refused",
                  after, n);
            lost++;
        }
        drop(c, s);
    }
    return lost;
}
static void finish(Client *c) {
    while (onScreen > 0) {
        showOldest(c);
    }
    while (held > 0) {
        forget(c, 0);
    }
}
static void reset(void) {
    wrongReferences = overwritten = badIndexes = mappedAtDestroy = decodedPictures = 0;
    shownWrong = notShown = refused = 0;
    faultEvery = 0;
    slowMap = 0;
    room = 1000;
}
static void sound(const char *of) {
    check(wrongReferences == 0, of, 1, wrongReferences);
    check(overwritten == 0, of, 2, overwritten);
    check(badIndexes == 0, of, 3, badIndexes);
    check(mappedAtDestroy == 0, of, 4, mappedAtDestroy);
    check(refused == 0, of, 5, refused);
}

/* A picture that does not reach its surface, in each of the ways it can happen, is not taken for the
 * one there was: the wait ends, and says it. The others are not touched by it. */
static void testMissing(void) {
    Client c;
    reset();
    check(openClient(&c, cudaVideoCodec_HEVC, VAProfileHEVCMain10, 14) == VA_STATUS_SUCCESS, "context", 0, 0);
    faultEvery = 5;
    const int pictures = 5 * FAULTS * 12;
    const int lost = hevc(&c, 1, pictures, 5, 2);
    finish(&c);
    // of each kind twelve: decode and pop are told at the end of the picture, the others when it is shown
    check(lost == 24, "pictures refused when they are decoded", lost, 24);
    check(notShown == 48, "pictures told to be missing", notShown, 48);
    check(shownWrong == 0, "an old picture passed for the one to show", shownWrong, 0);
    check(refused == 0, "the status of a missing picture", refused, 0);
    // a surface that lost a picture holds the next one that is decoded into it
    reset();
    hevc(&c, pictures + 1, 60, 5, 1);
    finish(&c);
    check(shownWrong == 0 && notShown == 0, "after them", shownWrong, notShown);
#ifndef BEFORE
    // its content can be read only if it is there
    VAImageFormat format = {.fourcc = VA_FOURCC_P010};
    VAImage image;
    if (nvCreateImage(&c.va, &format, 3840, 2160, &image) == VA_STATUS_SUCCESS) {
        faultEvery = 1000;
        const int s = get(&c);
        VAPictureParameterBufferHEVC p = {.pic_width_in_luma_samples = 3840, .pic_height_in_luma_samples = 2160};
        p.CurrPic = (VAPictureHEVC) {.picture_id = c.surface[s], .pic_order_cnt = 1000 * LUMA};
        for (int i = 0; i < 15; i++) {
            p.ReferenceFrames[i] = (VAPictureHEVC) {.picture_id = VA_INVALID_SURFACE};
        }
        submit(&c, s, &p, sizeof(p));
        const VAStatus read = nvGetImage(&c.va, c.surface[s], 0, 0, 3840, 2160, image.image_id);
        check(read == VA_STATUS_ERROR_DECODING_ERROR, "a missing picture is not read", read, 0);
        drop(&c, s);
        nvDestroyImage(&c.va, image.image_id);
    }
#endif
    closeClient(&c);
}

#ifndef BEFORE
static VAStatus blit(Client *c, VAContextID context, int from, int to) {
    VAProcPipelineParameterBuffer p = {.surface = c->surface[from]};
    VABufferID id;
    nvCreateBuffer(&c->va, context, VAProcPipelineParameterBufferType, sizeof(p), 1, &p, &id);
    check(nvBeginPicture(&c->va, context, c->surface[to]) == VA_STATUS_SUCCESS, "a copy begins", from, to);
    const VAStatus status = nvRenderPicture(&c->va, context, &id, 1);
    nvEndPicture(&c->va, context);
    nvDestroyBuffer(&c->va, id);
    return status;
}
static int shownIn(Client *c, int s) {
    if (nvSyncSurface(&c->va, c->surface[s]) != VA_STATUS_SUCCESS) {
        return -1;
    }
    const BackingImage *img = nvSurfaceFromSurfaceId(&c->drv, c->surface[s])->backingImage;
    const int luma = ((const Plane *) img->arrays[0])->picture;
    return luma == ((const Plane *) img->arrays[1])->picture ? luma : -2;
}

/* From one surface to another: a copy that fails is not a picture, nor is the copy of a missing one. */
static void testBlit(void) {
    Client c;
    reset();
    check(openClient(&c, cudaVideoCodec_HEVC, VAProfileHEVCMain10, 14) == VA_STATUS_SUCCESS, "context", 0, 0);
    Object cfgObject = allocateObject(&c.drv, OBJECT_TYPE_CONFIG, sizeof(NVConfig));
    const VAConfigID config = cfgObject->id;
    *(NVConfig *) cfgObject->obj = (NVConfig) {.profile = VAProfileNone, .entrypoint = VAEntrypointVideoProc};
    VAContextID context;
    check(nvCreateContext(&c.va, config, 3840, 2160, 0, NULL, 0, &context) == VA_STATUS_SUCCESS, "its context", 0, 0);
    faultEvery = 7;
    hevc(&c, 1, 6, 3, 8); // 1 to 6 are there
    const int to = get(&c), good = screen[0].surface, later = screen[1].surface;
    VAStatus status = blit(&c, context, good, to);
    int seen = shownIn(&c, to);
    check(status == VA_STATUS_SUCCESS && seen == 1, "a copy", seen, 1);
    for (int plane = 0; plane < 2; plane++) {
        blitFault = plane;
        status = blit(&c, context, later, to);
        blitFault = -1;
        seen = shownIn(&c, to);
        check(status != VA_STATUS_SUCCESS && seen == -1, "a copy that fails, and is told", seen, plane);
    }
    status = blit(&c, context, later, to);
    seen = shownIn(&c, to);
    check(status == VA_STATUS_SUCCESS && seen == 2, "the next", seen, 2);
    hevc(&c, 7 * MAP, 1, 3, 8); // and this one is not
    const int missing = screen[onScreen - 1].surface;
    check(shownIn(&c, missing) == -1, "a missing picture", 0, 0);
    blit(&c, context, missing, to);
    seen = shownIn(&c, to);
    check(seen == -1, "and its copy", seen, 0);
    drop(&c, to);
    finish(&c);
    nvDestroyContext(&c.va, context);
    deleteObject(&c.drv, config);
    closeClient(&c);
}
#endif

/* AV1 with film grain: the picture with its grain goes to a surface that is not the one decoded into. */
static void testGrain(int asked, bool grain) {
    Client c;
    reset();
    check(openClient(&c, cudaVideoCodec_AV1, VAProfileAV1Profile0, asked) == VA_STATUS_SUCCESS, "context", 0, 0);
    slowMap = 100;
    Reference refs[8];
    for (int n = 1; n <= 250; n++) {
        // (FFmpeg takes the one to show first)
        const int shown = get(&c), target = grain ? get(&c) : shown;
        VADecPictureParameterBufferAV1 p = {.current_frame = c.surface[target],
                                            .current_display_picture = c.surface[shown],
                                            .frame_width_minus1 = 3839,
                                            .frame_height_minus1 = 2159,
                                            .bit_depth_idx = 1,
                                            .tile_cols = 1,
                                            .tile_rows = 1,
                                            .superres_scale_denominator = 8,
                                            .base_qindex = (uint8_t) n,
                                            .primary_ref_frame = 7};
        p.pic_info_fields.bits.uniform_tile_spacing_flag = 1;
        p.film_grain_info.film_grain_info_fields.bits.apply_grain = grain;
        for (int i = 0; i < 8; i++) {
            p.ref_frame_map[i] = n > 1 ? c.surface[refs[i].surface] : VA_INVALID_SURFACE;
            referenceNumbers[i] = n > 1 ? refs[i].picture : 0;
        }
        const VAStatus status = submit(&c, target, &p, sizeof(p));
        check(status == VA_STATUS_SUCCESS, "an AV1 picture is decoded", status, n);
        // (the clean one is a reference of the decoder: nothing was to be copied to its surface)
        const VAStatus clean = nvSyncSurface(&c.va, c.surface[target]);
        check(clean == VA_STATUS_SUCCESS, "the clean picture is not missed", clean, n);
        show(&c, shown, n, 1);
        for (int i = 0; i < 8; i++) {
            if (n == 1 || i == n % 8) {
                if (n > 1) {
                    drop(&c, refs[i].surface);
                }
                refs[i] = (Reference) {target, n};
                take(&c, target);
            }
        }
        if (grain) {
            drop(&c, target);
        }
        drop(&c, shown);
    }
    finish(&c);
    check(shownWrong == 0, grain ? "the picture shown has its grain" : "the picture shown", shownWrong, asked);
    check(notShown == 0, "no picture is missing", notShown, asked);
    sound(grain ? "AV1 with grain" : "AV1");
    for (int i = 0; i < 8; i++) {
        drop(&c, refs[i].surface);
    }
    closeClient(&c);
}

/* As many surfaces as the client asks for: what every card had, and has where there is memory. */
static void testAll(void) {
    const int asked[] = {8, 14, 20, 32};
    for (unsigned i = 0; i < ARRAY_SIZE(asked); i++) {
        Client c;
        reset();
        openClient(&c, cudaVideoCodec_HEVC, VAProfileHEVCMain10, asked[i]);
        check(created == 1 && lastCreated == asked[i], "surfaces of the decoder", lastCreated, asked[i]);
        slowMap = 50;
        hevc(&c, 1, 200, asked[i] < 14 ? 4 : 7, 1);
        hevc(&c, 201, 200, 4, 1);
        finish(&c);
        check(created == 1, "the decoder is not touched", created, asked[i]);
        check(shownWrong == 0 && notShown == 0, "pictures", shownWrong, notShown);
        sound("all the surfaces");
        closeClient(&c);
    }
}

#ifndef BEFORE
/* Only where there is little memory, unless it is asked for. */
static void testPolicy(void) {
    const uint64_t GiB = 1024ULL * 1024 * 1024;
    unsetenv("NVD_DECODE_SURFACES");
    check(!defaultFitDecodeSurfaces(0), "memory not known", 0, 0);
    check(defaultFitDecodeSurfaces(2 * GiB - 1), "2 GB", 0, 0);
    check(defaultFitDecodeSurfaces(3 * GiB), "3 GB", 0, 0);
    check(!defaultFitDecodeSurfaces(4 * GiB - 200 * 1024 * 1024), "4 GB, less what it keeps", 0, 0);
    check(!defaultFitDecodeSurfaces(16 * GiB), "16 GB", 0, 0);
    setenv("NVD_DECODE_SURFACES", "all", 1);
    check(!defaultFitDecodeSurfaces(2 * GiB), "all, asked for", 0, 0);
    setenv("NVD_DECODE_SURFACES", "fit", 1);
    check(defaultFitDecodeSurfaces(16 * GiB), "fit, asked for", 0, 0);
    setenv("NVD_DECODE_SURFACES", "some", 1);
    check(!defaultFitDecodeSurfaces(16 * GiB) && defaultFitDecodeSurfaces(2 * GiB), "a word it does not know", 0, 0);
    setenv("NVD_DECODE_SURFACES", "", 1);
    check(!defaultFitDecodeSurfaces(16 * GiB) && defaultFitDecodeSurfaces(2 * GiB), "nothing", 0, 0);
    // the cache of images keeps its size
    check(defaultMaxDetachedBackingImageBytes(0) == DEFAULT_MAX_DETACHED_BACKING_IMAGE_BYTES &&
          defaultMaxDetachedBackingImageBytes(2 * GiB) == 64ULL << 20 &&
          defaultMaxDetachedBackingImageBytes(16 * GiB) == 256ULL << 20 &&
          defaultMaxDetachedBackingImageBytes(64 * GiB) == 512ULL << 20, "the cache of images", 0, 0);
}

/* The surfaces a stream needs, with no reference lost and nothing written over before it is copied,
 * however late the copies come. */
static void testFit(void) {
    setenv("NVD_DECODE_SURFACES", "fit", 1);
    static const struct {
        int asked, size, first, then, ahead, keeps;
    } streams[] = {
        {14, 5, 10, 10, 2, 1},  // a film in 2160p
        {20, 6, 10, 10, 6, 1},  // its two layers
        {14, 7, 10, 11, 1, 1},  // one more than expected
        {24, 16, 10, 20, 2, 1}, // everything a small picture may hold
        {18, 16, 10, 18, 0, 1}, // the client had no more
        {8, 5, 8, 8, 1, 1},     // it asked for fewer
        {24, 5, 10, 10, 12, 4}, // decoded far ahead of the copies, and few are references
    };
    for (unsigned i = 0; i < ARRAY_SIZE(streams); i++) {
        for (int slow = 0; slow < 3; slow++) {
            Client c;
            reset();
            check(openClient(&c, cudaVideoCodec_HEVC, VAProfileHEVCMain10, streams[i].asked) == VA_STATUS_SUCCESS,
                  "context", i, slow);
            check(lastCreated == streams[i].first, "surfaces to begin with", lastCreated, streams[i].first);
            slowMap = slow * 150;
            keepsOne = streams[i].keeps;
            int lost = hevc(&c, 1, 150, streams[i].size, streams[i].ahead);
            check(lastCreated == streams[i].then, "surfaces of the stream", lastCreated, streams[i].then);
            check(created == 1 + (streams[i].first != streams[i].then), "decoders", created, i);
            lost += hevc(&c, 151, 100, streams[i].size, streams[i].ahead);
            finish(&c);
            check(lost == 0, "pictures without a place", lost, i);
            check(created == 1 + (streams[i].first != streams[i].then), "decoders later", created, i);
            check(shownWrong == 0 && notShown == 0, "pictures", shownWrong, notShown);
            sound("fitted");
            keepsOne = 1;
            closeClient(&c);
        }
    }
    static const struct {
        cudaVideoCodec codec;
        VAProfile profile;
        int asked, first;
    } others[] = {{cudaVideoCodec_H264, VAProfileH264High, 26, 10},  {cudaVideoCodec_AV1, VAProfileAV1Profile0, 27, 14},
                  {cudaVideoCodec_MPEG2, VAProfileMPEG2Main, 11, 11}, {cudaVideoCodec_VC1, VAProfileVC1Advanced, 11, 11}};
    for (unsigned i = 0; i < ARRAY_SIZE(others); i++) {
        reset();
        check(initialSurfaceCount(&(NVDriver) {.fitDecodeSurfaces = true}, others[i].codec, others[i].asked) ==
                  others[i].first, "surfaces of another codec", i, others[i].first);
        check(initialSurfaceCount(&(NVDriver) {.fitDecodeSurfaces = false}, others[i].codec, others[i].asked) ==
                  others[i].asked, "all of another codec", i, others[i].asked);
    }
    for (int grain = 0; grain < 2; grain++) {
        testGrain(27, grain);
        check(lastCreated == 14 && created == 1, "surfaces of AV1", lastCreated, created);
    }
    // H.264 says it in another field
    Client c;
    reset();
    check(openClient(&c, cudaVideoCodec_H264, VAProfileH264High, 26) == VA_STATUS_SUCCESS, "context", 0, 0);
    VAPictureParameterBufferH264 h = {.num_ref_frames = 16, .picture_width_in_mbs_minus1 = 239,
                                      .picture_height_in_mbs_minus1 = 134};
    NVContext *nvCtx = getObjectPtr(&c.drv, OBJECT_TYPE_CONTEXT, c.context);
    NVBuffer buffer = {.ptr = &h, .size = sizeof(h), .elements = 1};
    h.CurrPic.picture_id = c.surface[0];
    for (int i = 0; i < 16; i++) {
        h.ReferenceFrames[i].flags = VA_PICTURE_H264_INVALID;
    }
    nvCtx->renderTarget = nvCtx->displayTarget = nvSurfaceFromSurfaceId(&c.drv, c.surface[0]);
    nvCtx->codec->handlers[VAPictureParameterBufferType](nvCtx, &buffer, &nvCtx->pPicParams);
    check(nvCtx->dpbSize == 17 && !nvCtx->pictureHasReferences, "what H.264 says", nvCtx->dpbSize, 17);
    nvSurfaceFromSurfaceId(&c.drv, c.surface[3])->pictureIdx = 2;
    h.ReferenceFrames[4] = (VAPictureH264) {.picture_id = c.surface[3], .flags = VA_PICTURE_H264_SHORT_TERM_REFERENCE};
    nvCtx->codec->handlers[VAPictureParameterBufferType](nvCtx, &buffer, &nvCtx->pPicParams);
    check(nvCtx->pictureHasReferences, "a reference of H.264", 0, 0);
    nvSurfaceFromSurfaceId(&c.drv, c.surface[3])->pictureIdx = -1;
    closeClient(&c);
}

/* A stream that asks for more in the middle, and a card without room for them. */
static void testGrow(void) {
    setenv("NVD_DECODE_SURFACES", "fit", 1);
    Client c;
    reset();
    openClient(&c, cudaVideoCodec_HEVC, VAProfileHEVCMain10, 24);
    slowMap = 300;
    hevc(&c, 1, 100, 5, 3);
    check(created == 1, "decoders before", created, 1);
    hevc(&c, 101, 100, 9, 3);
    check(created == 2 && lastCreated == 13, "it asks for more", created, lastCreated);
    hevc(&c, 201, 100, 4, 3);
    check(created == 2, "and for fewer", created, lastCreated);
    finish(&c);
    check(shownWrong == 0 && notShown == 0, "pictures", shownWrong, notShown);
    sound("in the middle");
    closeClient(&c);

    // it asks for more where it still needs what it holds: not then, but where it does not
    reset();
    openClient(&c, cudaVideoCodec_HEVC, VAProfileHEVCMain10, 24);
    slowMap = 100;
    hevc(&c, 1, 50, 5, 3);
    goesOn = true;
    hevc(&c, 51, 50, 8, 3);
    check(created == 1, "not in the middle of its references", created, lastCreated);
    goesOn = false;
    hevc(&c, 101, 50, 8, 3);
    check(created == 2 && lastCreated == 12, "at the next picture without them", created, lastCreated);
    finish(&c);
    check(shownWrong == 0 && notShown == 0, "pictures", shownWrong, notShown);
    sound("a late word");
    closeClient(&c);

    // no room for more, and those there are do: it goes on with them, and does not try at each picture
    reset();
    openClient(&c, cudaVideoCodec_HEVC, VAProfileHEVCMain10, 24);
    room = 10;
    slowMap = 100;
    int lost = hevc(&c, 1, 100, 8, 2);
    lost += hevc(&c, 101, 100, 8, 2);
    finish(&c);
    check(lost == 0 && created == 2 && lastCreated == 10, "no room for more", created, lastCreated);
    check(shownWrong == 0 && notShown == 0, "pictures without room", shownWrong, notShown);
    sound("without room");
    closeClient(&c);

    // nor for the stream: it is told, and nothing is shown wrong
    reset();
    openClient(&c, cudaVideoCodec_HEVC, VAProfileHEVCMain10, 24);
    room = 10;
    faultEvery = 1; // (the check of a refused picture: every one of them is)
    check(hevc(&c, DECODE, 1, 16, 2) == 1, "no room for the stream", created, 0);
    check(decodersAlive == 0 && decodedPictures == 0, "and no decoder", decodersAlive, decodedPictures);
    finish(&c);
    closeClient(&c);
}

/* A picture that never comes does not stop the film for good, nor again at each picture. */
static void testStuck(void) {
    setenv("NVD_DECODE_SURFACES", "fit", 1);
    Client c;
    reset();
    openClient(&c, cudaVideoCodec_HEVC, VAProfileHEVCMain10, 20);
    hevc(&c, 1, 3, 3, 0);
    finish(&c);
    // begun, and never ended
    const int stuck = get(&c);
    check(nvBeginPicture(&c.va, c.context, c.surface[stuck]) == VA_STATUS_SUCCESS, "it begins", 0, 0);
    struct timespec from, to;
    clock_gettime(CLOCK_MONOTONIC, &from);
    // (on their way to the screen there are enough for the indexes to go round)
    hevc(&c, 4, 200, 4, 11);
    finish(&c);
    clock_gettime(CLOCK_MONOTONIC, &to);
    const long ms = (to.tv_sec - from.tv_sec) * 1000 + (to.tv_nsec - from.tv_nsec) / 1000000;
    check(ms >= 900, "it is waited for", ms, 900);
    check(ms < 4000, "and left alone", ms, 4000);
    check(shownWrong == 0 && notShown == 0, "the others", shownWrong, notShown);
    sound("beside it");
    nvSetSurfaceResolving(nvSurfaceFromSurfaceId(&c.drv, c.surface[stuck]), false);
    closeClient(&c);
}
#endif

static void hung(int sig) {
    static const char said[] = "FAILED it hangs\n";
    if (write(1, said, sizeof(said) - 1) < 0) {
        _exit(3);
    }
    _exit(1);
}

int main(int argc, char **argv) {
    const char *part = argc > 1 ? argv[1] : "";
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGALRM, hung);
    alarm(30);
    if (strcmp(part, "missing") == 0) {
        testMissing();
#ifndef BEFORE
    } else if (strcmp(part, "blit") == 0) {
        testBlit();
#endif
    } else if (strcmp(part, "grain") == 0) {
        testGrain(27, true);
        testGrain(27, false);
    } else if (strcmp(part, "all") == 0) {
        testAll();
#ifndef BEFORE
    } else if (strcmp(part, "policy") == 0) {
        testPolicy();
    } else if (strcmp(part, "fit") == 0) {
        testFit();
    } else if (strcmp(part, "grow") == 0) {
        testGrow();
    } else if (strcmp(part, "stuck") == 0) {
        testStuck();
#endif
    } else {
        printf("usage: va_driver_test missing|blit|grain|all|policy|fit|grow|stuck\n");
        return 2;
    }
    printf("driver %s: %u checks, %u failed\n", part, checks, failed);
    cu = NULL;
    cv = NULL;
    return failed != 0;
}
