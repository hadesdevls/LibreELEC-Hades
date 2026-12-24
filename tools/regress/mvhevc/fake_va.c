/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * A libva that decodes nothing: in place of the library, for the tests of MV-HEVC with the base view by the graphics
 * card's decoder (run-mvhevc.sh, stage ahead) on a computer without one. FFmpeg's own VAAPI code runs on it (the
 * hwaccel of HEVC, its pool of surfaces, its copies to memory); a "decoded" surface takes, when its time comes, the
 * picture that mvhevc_frames wrote for the same slice data (its option dump), and each step takes the time asked for:
 *
 *   FAKE_VA_PICTURES   the file of the pictures (needed)
 *   FAKE_VA_DECODE_US  how long the decoder of the card takes for a picture; it takes one after the other
 *   FAKE_VA_COPY_US    how long a picture takes out of the card (vaGetImage); the driver is taken by it meanwhile, as
 *                      Mesa's is (vlVaGetImage() holds the lock that vlVaEndPicture() needs)
 *   FAKE_VA_FAULT      end:<n>, sync:<n>, get:<n>: the n-th vaEndPicture, vaSyncSurface or vaGetImage fails;
 *                      die:<n>: the n-th vaEndPicture fails and all that follows, the pictures given before too;
 *                      flip:<n>: a bit of the n-th picture is wrong; low:<n>: a bit under its ten is set (P010);
 *                      two of them with a comma between
 *   FAKE_VA_SAY        on stderr at the end: "fake-va decoded <n> copied <n> ahead <n> together <n>": the pictures, the
 *                      most of them given to the decoder and not out of the card at once, and the most copies at once
 *
 * What a driver may not stand ends the program (abort): the decoder destroyed while a picture is waited for or copied.
 */
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <va/va.h>
#include <va/va_drm.h>

#define MAX_IDS 4096

enum { NONE = 0, SURFACE, BUFFER, IMAGE };

struct thing
{
  int kind;
  // a surface
  int width, height, ten, failed;
  int64_t ready;
  int given; // to the decoder, and not copied yet
  // a buffer
  VABufferType type;
  size_t size;
  // both
  uint8_t* data;
  const uint8_t* shown; // a surface: where its picture is, its own data or the file's (no copy that a card would not make)
  VAImage image;
};

struct record
{
  uint64_t hash;
  uint32_t width, height, ten, pad;
};

static pthread_mutex_t driver = PTHREAD_MUTEX_INITIALIZER; // what Mesa calls drv->mutex
static pthread_mutex_t books = PTHREAD_MUTEX_INITIALIZER;
static struct thing* things[MAX_IDS];
static int64_t card_free; // when the decoder of the card has finished what it was given
static int decoded, copied, ahead, most_ahead, together, most_together, waiting, ends, syncs, gets;
static uint8_t* pictures;
static size_t pictures_size;
static long decode_us, copy_us;
static struct
{
  char what[16];
  int at;
} faults[2];
static int say;
static VASurfaceID target = VA_INVALID_SURFACE;
static int slice_seen;
static uint64_t slice_hash;

static int64_t now_us(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static void sleep_until(int64_t us)
{
  const struct timespec t = {us / 1000000, us % 1000000 * 1000};
  while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL))
    ;
}

static int faulty(const char* what, int n)
{
  return (n == faults[0].at && !strcmp(faults[0].what, what)) || (n == faults[1].at && !strcmp(faults[1].what, what));
}

static int dead(void) // (with the driver taken)
{
  return !strcmp(faults[0].what, "die") && ends >= faults[0].at;
}

static struct thing* get(unsigned id, int kind)
{
  struct thing* t = NULL;
  pthread_mutex_lock(&books);
  if (id > 0 && id < MAX_IDS && things[id] && things[id]->kind == kind)
    t = things[id];
  pthread_mutex_unlock(&books);
  return t;
}

static unsigned add(int kind, size_t size, struct thing** out)
{
  struct thing* t = calloc(1, sizeof(*t));
  unsigned id = 0;
  t->kind = kind;
  t->size = size;
  t->data = size ? malloc(size) : NULL;
  pthread_mutex_lock(&books);
  for (id = 1; id < MAX_IDS && things[id]; id++)
    ;
  if (id == MAX_IDS)
    abort();
  things[id] = t;
  pthread_mutex_unlock(&books);
  *out = t;
  return id;
}

static int drop(unsigned id, int kind)
{
  struct thing* t = NULL;
  pthread_mutex_lock(&books);
  if (id > 0 && id < MAX_IDS && things[id] && things[id]->kind == kind)
  {
    t = things[id];
    things[id] = NULL;
    if (t->given)
      ahead--;
  }
  pthread_mutex_unlock(&books);
  if (!t)
    return 0;
  free(t->data);
  free(t);
  return 1;
}

static size_t bytes_of(int width, int height, int ten)
{
  return (size_t)width * height * 3 / 2 * (ten ? 2 : 1);
}

VADisplay vaGetDisplayDRM(int fd)
{
  (void)fd;
  return &driver;
}

VAStatus vaInitialize(VADisplay dpy, int* major, int* minor)
{
  const char *e, *p = getenv("FAKE_VA_PICTURES");
  const int fd = p ? open(p, O_RDONLY) : -1;
  struct stat st;
  (void)dpy;
  *major = VA_MAJOR_VERSION;
  *minor = VA_MINOR_VERSION;
  if (fd < 0 || fstat(fd, &st) < 0 || !st.st_size)
    return VA_STATUS_ERROR_OPERATION_FAILED;
  pictures_size = (size_t)st.st_size;
  pictures = mmap(NULL, pictures_size, PROT_READ, MAP_SHARED, fd, 0);
  close(fd);
  if (pictures == MAP_FAILED)
    abort();
  decode_us = (e = getenv("FAKE_VA_DECODE_US")) ? atol(e) : 0;
  copy_us = (e = getenv("FAKE_VA_COPY_US")) ? atol(e) : 0;
  if ((e = getenv("FAKE_VA_FAULT")) && sscanf(e, "%15[a-z]:%d,%15[a-z]:%d", faults[0].what, &faults[0].at, faults[1].what,
                                                  &faults[1].at) % 2)
    abort();
  say = getenv("FAKE_VA_SAY") != NULL;
  return VA_STATUS_SUCCESS;
}

VAStatus vaTerminate(VADisplay dpy)
{
  (void)dpy;
  if (say)
    fprintf(stderr, "fake-va decoded %d copied %d ahead %d together %d\n", decoded, copied, most_ahead, most_together);
  for (unsigned i = 1; i < MAX_IDS; i++)
    if (things[i])
    {
      fprintf(stderr, "fake-va: %s %u was never given back\n",
              things[i]->kind == SURFACE ? "surface" : things[i]->kind == BUFFER ? "buffer" : "image", i);
      abort();
    }
  munmap(pictures, pictures_size);
  pictures = NULL;
  return VA_STATUS_SUCCESS;
}

const char* vaErrorStr(VAStatus s)
{
  return s == VA_STATUS_SUCCESS ? "success" : "a fault of the test";
}

const char* vaQueryVendorString(VADisplay dpy)
{
  (void)dpy;
  return "fake-va of LibreELEC Hades' tests";
}

VAMessageCallback vaSetErrorCallback(VADisplay dpy, VAMessageCallback cb, void* user)
{
  (void)dpy, (void)cb, (void)user;
  return NULL;
}

VAMessageCallback vaSetInfoCallback(VADisplay dpy, VAMessageCallback cb, void* user)
{
  (void)dpy, (void)cb, (void)user;
  return NULL;
}

VAStatus vaSetDriverName(VADisplay dpy, char* name)
{
  (void)dpy, (void)name;
  return VA_STATUS_SUCCESS;
}

int vaMaxNumImageFormats(VADisplay dpy)
{
  (void)dpy;
  return 2;
}

VAStatus vaQueryImageFormats(VADisplay dpy, VAImageFormat* list, int* n)
{
  (void)dpy;
  memset(list, 0, 2 * sizeof(*list));
  list[0].fourcc = VA_FOURCC_NV12;
  list[0].byte_order = VA_LSB_FIRST;
  list[0].bits_per_pixel = 12;
  list[1].fourcc = VA_FOURCC_P010;
  list[1].byte_order = VA_LSB_FIRST;
  list[1].bits_per_pixel = 24;
  *n = 2;
  return VA_STATUS_SUCCESS;
}

int vaMaxNumProfiles(VADisplay dpy)
{
  (void)dpy;
  return 2;
}

VAStatus vaQueryConfigProfiles(VADisplay dpy, VAProfile* list, int* n)
{
  (void)dpy;
  list[0] = VAProfileHEVCMain;
  list[1] = VAProfileHEVCMain10;
  *n = 2;
  return VA_STATUS_SUCCESS;
}

VAStatus vaCreateConfig(VADisplay dpy, VAProfile profile, VAEntrypoint entry, VAConfigAttrib* attribs, int n,
                        VAConfigID* id)
{
  (void)dpy, (void)entry, (void)attribs, (void)n;
  *id = profile == VAProfileHEVCMain10 ? 2 : 1;
  return VA_STATUS_SUCCESS;
}

VAStatus vaDestroyConfig(VADisplay dpy, VAConfigID id)
{
  (void)dpy, (void)id;
  return VA_STATUS_SUCCESS;
}

VAStatus vaQuerySurfaceAttributes(VADisplay dpy, VAConfigID config, VASurfaceAttrib* list, unsigned int* n)
{
  (void)dpy;
  if (list)
  {
    memset(list, 0, sizeof(*list));
    list[0].type = VASurfaceAttribPixelFormat;
    list[0].flags = VA_SURFACE_ATTRIB_GETTABLE | VA_SURFACE_ATTRIB_SETTABLE;
    list[0].value.type = VAGenericValueTypeInteger;
    list[0].value.value.i = config == 2 ? VA_FOURCC_P010 : VA_FOURCC_NV12;
  }
  *n = 1;
  return VA_STATUS_SUCCESS;
}

VAStatus vaCreateSurfaces(VADisplay dpy, unsigned int format, unsigned int width, unsigned int height,
                          VASurfaceID* ids, unsigned int n, VASurfaceAttrib* attribs, unsigned int nb_attribs)
{
  (void)dpy, (void)attribs, (void)nb_attribs;
  for (unsigned i = 0; i < n; i++)
  {
    struct thing* t;
    const int ten = format == VA_RT_FORMAT_YUV420_10BPP;
    ids[i] = add(SURFACE, bytes_of((int)width, (int)height, ten), &t);
    // (what no picture was decoded into is not black, so that it is seen)
    memset(t->data, 0x55, t->size);
    t->width = (int)width;
    t->height = (int)height;
    t->ten = ten;
  }
  return VA_STATUS_SUCCESS;
}

VAStatus vaDestroySurfaces(VADisplay dpy, VASurfaceID* ids, int n)
{
  (void)dpy;
  for (int i = 0; i < n; i++)
    if (!drop(ids[i], SURFACE))
      return VA_STATUS_ERROR_INVALID_SURFACE;
  return VA_STATUS_SUCCESS;
}

VAStatus vaCreateContext(VADisplay dpy, VAConfigID config, int width, int height, int flag, VASurfaceID* targets,
                         int n, VAContextID* id)
{
  (void)dpy, (void)config, (void)width, (void)height, (void)flag, (void)targets, (void)n;
  *id = 1;
  return VA_STATUS_SUCCESS;
}

VAStatus vaDestroyContext(VADisplay dpy, VAContextID id)
{
  (void)dpy, (void)id;
  pthread_mutex_lock(&books);
  if (waiting)
  {
    fprintf(stderr, "fake-va: the decoder is destroyed while a picture of it is waited for\n");
    abort();
  }
  pthread_mutex_unlock(&books);
  return VA_STATUS_SUCCESS;
}

VAStatus vaCreateBuffer(VADisplay dpy, VAContextID context, VABufferType type, unsigned int size, unsigned int n,
                        void* data, VABufferID* id)
{
  struct thing* t;
  (void)dpy, (void)context;
  *id = add(BUFFER, (size_t)size * n, &t);
  t->type = type;
  if (data)
    memcpy(t->data, data, t->size);
  return VA_STATUS_SUCCESS;
}

VAStatus vaDestroyBuffer(VADisplay dpy, VABufferID id)
{
  (void)dpy;
  return drop(id, BUFFER) ? VA_STATUS_SUCCESS : VA_STATUS_ERROR_INVALID_BUFFER;
}

VAStatus vaBeginPicture(VADisplay dpy, VAContextID context, VASurfaceID surface)
{
  (void)dpy, (void)context;
  target = surface;
  slice_seen = 0;
  return get(surface, SURFACE) ? VA_STATUS_SUCCESS : VA_STATUS_ERROR_INVALID_SURFACE;
}

VAStatus vaRenderPicture(VADisplay dpy, VAContextID context, VABufferID* ids, int n)
{
  (void)dpy, (void)context;
  for (int i = 0; i < n; i++)
  {
    const struct thing* t = get(ids[i], BUFFER);
    if (!t)
      return VA_STATUS_ERROR_INVALID_BUFFER;
    if (t->type == VASliceDataBufferType && !slice_seen)
    {
      size_t size = t->size;
      slice_seen = 1;
      slice_hash = 0xcbf29ce484222325u; // as mvhevc_frames has it (slice_hash())
      while (size && !t->data[size - 1])
        size--;
      for (size_t k = 0; k < size; k++)
        slice_hash = (slice_hash ^ t->data[k]) * 0x100000001b3u;
    }
  }
  return VA_STATUS_SUCCESS;
}

VAStatus vaEndPicture(VADisplay dpy, VAContextID context)
{
  struct thing* s = get(target, SURFACE);
  int64_t now;
  int n;
  (void)dpy, (void)context;
  pthread_mutex_lock(&driver);
  n = ++ends;
  if (!s || !slice_seen || faulty("end", n) || dead())
  {
    pthread_mutex_unlock(&driver);
    return VA_STATUS_ERROR_DECODING_ERROR;
  }
  s->failed = 1;
  for (size_t at = 0; at + sizeof(struct record) <= pictures_size;)
  {
    struct record r;
    const uint8_t* data = pictures + at + sizeof(r);
    memcpy(&r, pictures + at, sizeof(r));
    at += sizeof(r) + bytes_of((int)r.width, (int)r.height, (int)r.ten);
    if (r.hash != slice_hash)
      continue;
    if ((int)r.width > s->width || (int)r.height > s->height || (int)r.ten != s->ten)
      break;
    const size_t row = (size_t)s->width * (s->ten ? 2 : 1), have = (size_t)r.width * (s->ten ? 2 : 1);
    s->failed = 0;
    s->shown = data;
    if (row == have && (int)r.height == s->height && !faulty("flip", n) && !faulty("low", n))
      break;
    s->shown = s->data;
    for (uint32_t y = 0; y < r.height * 3 / 2; y++)
      memcpy(s->data + (y < r.height ? y : y - r.height + s->height) * row, data + y * have, have);
    if (faulty("flip", n))
      s->data[row * (r.height / 2) + 100] ^= s->ten ? 0x40 : 1;
    if (faulty("low", n))
      s->data[row * (r.height / 2) + 100] ^= 1;
    break;
  }
  now = now_us();
  card_free = (card_free > now ? card_free : now) + decode_us;
  pthread_mutex_lock(&books);
  s->ready = card_free;
  if (!s->given)
  {
    s->given = 1;
    if (++ahead > most_ahead)
      most_ahead = ahead;
  }
  decoded++;
  pthread_mutex_unlock(&books);
  pthread_mutex_unlock(&driver);
  return VA_STATUS_SUCCESS;
}

VAStatus vaSyncSurface(VADisplay dpy, VASurfaceID id)
{
  struct thing* s = get(id, SURFACE);
  int64_t ready;
  int n, gone;
  (void)dpy;
  if (!s)
    return VA_STATUS_ERROR_INVALID_SURFACE;
  pthread_mutex_lock(&books);
  waiting++;
  n = ++syncs;
  ready = s->ready;
  pthread_mutex_unlock(&books);
  sleep_until(ready);
  pthread_mutex_lock(&driver);
  gone = dead();
  pthread_mutex_unlock(&driver);
  pthread_mutex_lock(&books);
  waiting--;
  pthread_mutex_unlock(&books);
  return s->failed || gone || faulty("sync", n) ? VA_STATUS_ERROR_DECODING_ERROR : VA_STATUS_SUCCESS;
}

VAStatus vaCreateImage(VADisplay dpy, VAImageFormat* format, int width, int height, VAImage* image)
{
  struct thing *t, *b;
  const int ten = format->fourcc == VA_FOURCC_P010;
  // (a pitch that is not the picture's width)
  const unsigned pitch = ((unsigned)width * (ten ? 2 : 1) + 255) & ~255u;
  (void)dpy;
  memset(image, 0, sizeof(*image));
  image->format = *format;
  image->width = (uint16_t)width;
  image->height = (uint16_t)height;
  image->data_size = pitch * (unsigned)height * 3 / 2;
  image->num_planes = 2;
  image->pitches[0] = image->pitches[1] = pitch;
  image->offsets[1] = pitch * (unsigned)height;
  image->buf = add(BUFFER, image->data_size, &b);
  b->type = VAImageBufferType;
  image->image_id = add(IMAGE, 0, &t);
  t->image = *image;
  return VA_STATUS_SUCCESS;
}

VAStatus vaDestroyImage(VADisplay dpy, VAImageID id)
{
  const struct thing* t = get(id, IMAGE);
  (void)dpy;
  if (!t || !drop(t->image.buf, BUFFER) || !drop(id, IMAGE))
    return VA_STATUS_ERROR_INVALID_IMAGE;
  return VA_STATUS_SUCCESS;
}

VAStatus vaDeriveImage(VADisplay dpy, VASurfaceID surface, VAImage* image)
{
  (void)dpy, (void)surface, (void)image;
  return VA_STATUS_ERROR_OPERATION_FAILED;
}

VAStatus vaGetImage(VADisplay dpy, VASurfaceID surface, int x, int y, unsigned int width, unsigned int height,
                    VAImageID image)
{
  struct thing *s = get(surface, SURFACE), *i = get(image, IMAGE), *b = i ? get(i->image.buf, BUFFER) : NULL;
  int n;
  (void)dpy, (void)x, (void)y;
  if (!s || !b)
    return VA_STATUS_ERROR_INVALID_SURFACE;
  pthread_mutex_lock(&books);
  waiting++;
  if (++together > most_together)
    most_together = together;
  pthread_mutex_unlock(&books);
  pthread_mutex_lock(&driver);
  n = ++gets;
  if (now_us() < s->ready)
    sleep_until(s->ready);
  if (copy_us)
    sleep_until(now_us() + copy_us);
  const size_t row = (size_t)s->width * (s->ten ? 2 : 1), want = (size_t)width * (s->ten ? 2 : 1);
  for (unsigned r = 0; r < height * 3 / 2; r++)
    memcpy(b->data + (size_t)r * i->image.pitches[0],
           (s->shown ? s->shown : s->data) + (r < height ? r : r - height + (unsigned)s->height) * row, want);
  pthread_mutex_lock(&books);
  waiting--;
  together--;
  copied++;
  if (s->given)
  {
    s->given = 0;
    ahead--;
  }
  pthread_mutex_unlock(&books);
  pthread_mutex_unlock(&driver);
  return faulty("get", n) ? VA_STATUS_ERROR_OPERATION_FAILED : VA_STATUS_SUCCESS;
}

VAStatus vaMapBuffer(VADisplay dpy, VABufferID id, void** data)
{
  struct thing* b = get(id, BUFFER);
  (void)dpy;
  if (!b)
    return VA_STATUS_ERROR_INVALID_BUFFER;
  *data = b->data;
  return VA_STATUS_SUCCESS;
}

VAStatus vaMapBuffer2(VADisplay dpy, VABufferID id, void** data, uint32_t flags)
{
  (void)flags;
  return vaMapBuffer(dpy, id, data);
}

VAStatus vaUnmapBuffer(VADisplay dpy, VABufferID id)
{
  (void)dpy;
  return get(id, BUFFER) ? VA_STATUS_SUCCESS : VA_STATUS_ERROR_INVALID_BUFFER;
}

VAStatus vaPutImage(VADisplay dpy, VASurfaceID surface, VAImageID image, int sx, int sy, unsigned int sw,
                    unsigned int sh, int dx, int dy, unsigned int dw, unsigned int dh)
{
  (void)dpy, (void)surface, (void)image, (void)sx, (void)sy, (void)sw, (void)sh, (void)dx, (void)dy, (void)dw, (void)dh;
  return VA_STATUS_ERROR_UNIMPLEMENTED;
}

VAStatus vaAcquireBufferHandle(VADisplay dpy, VABufferID id, VABufferInfo* info)
{
  (void)dpy, (void)id, (void)info;
  return VA_STATUS_ERROR_UNIMPLEMENTED;
}

VAStatus vaReleaseBufferHandle(VADisplay dpy, VABufferID id)
{
  (void)dpy, (void)id;
  return VA_STATUS_ERROR_UNIMPLEMENTED;
}

VAStatus vaExportSurfaceHandle(VADisplay dpy, VASurfaceID id, uint32_t type, uint32_t flags, void* descriptor)
{
  (void)dpy, (void)id, (void)type, (void)flags, (void)descriptor;
  return VA_STATUS_ERROR_UNIMPLEMENTED;
}
