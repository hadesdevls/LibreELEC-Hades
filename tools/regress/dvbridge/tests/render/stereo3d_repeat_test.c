// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the refreshes of a 3D video drawn by the Dolby
// Vision bridge a view at a time (KODI::UTILS::STEREO3D in Kodi, RenderStereoParts()), on the software OpenGL ES (zink
// on lavapipe), with the bridge of a tree and the libplacebo of the build. Kodi draws its frame at every refresh of
// the display, so a picture of a video slower than the display is drawn again at the refreshes that have no new one
// (a 24p video in a 60 Hz mode: 3 of 5), and the pause draws the same one for as long as it lasts; each eye is a view
// copied out of the picture (dvbridge_gl_part_copy()) and drawn into its place of the window, the left one and then
// the right one, at every refresh.
//
// Each refresh is drawn two ways, into two windows, and the windows are compared byte for byte after every refresh:
//
//   - A, every eye drawn at every refresh, as before (no picture named);
//   - B, as Kodi draws them now: each picture named by its serial (dvbridge_render_set_picture(), and its views
//     copied out by dvbridge_gl_part_copy_of()), so that a view drawn before from the same inputs is taken from the
//     texture that holds it (where the tree has that; built against a tree without it, B draws as A).
//
// The pictures: views cut from two pictures of profile 5 (rebuilt as SDR and as HDR10) and from two HDR10 pictures
// (mapped to SDR), a different window of each for every picture of the video, packed in the ways Kodi gets them:
// MV-HEVC and MVC (two whole views side by side), a side-by-side (half) file and a top-and-bottom (half) one, in the
// textures of 10-bit 4:2:0 of three buffers that are uploaded again for each new picture, as Kodi's renderer does; the
// window of 10 bits (the picture kept as its codes) or of 8 bits (kept as floats), the eyes side by side or one above
// the other. The cases:
//
//   - each packing at 24, 25, 30, 48 and 60 fps on 60 Hz: every refresh the same bytes, and B draws each view once
//     per picture (twice the pictures shown), and takes the rest;
//   - a sequence with, while a picture is shown again: the mapping changed (SDR to HDR10 and back), the step-down
//     level changed, the 3D mode changed (side by side to top and bottom), the size of the window changed, a pause, a
//     seek back to a picture shown before (decoded again: a new serial) and one forward;
//   - with "timing": an MV-HEVC film as ht2tweak's (two 3840x2160 views, side by side (half) at 1080p, as SDR) at 48
//     and 24 fps on 60 Hz, the time of each way (glFinish() at the end of each refresh).
//
// Usage: stereo3d_repeat_test <p5 RPU (AVDOVIMetadata)> <p5 base A> <p5 base B> <HDR10 A> <HDR10 B> [timing]
//        (each yuv420p10le, 3840x2160; the HDR10 ones limited range, BT.2020, mastered at 4000 cd/m2)
// Prints "ok:"/"FAIL:" lines, a "sum:" line for each refresh (FNV-1a of each window) and "PASSED|FAILED: <n> failed".
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_gl_pack.h"
#include "dvbridge_gl_part.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"

#define W 3840
#define H 2160
#define N ((size_t)W * H)
#define BUFFERS 3

static int g_failures;
static pl_opengl g_gl;

static void Check(int ok, const char* what)
{
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  fflush(stdout);
  if (!ok)
    ++g_failures;
}

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN)
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
}

static void* ReadAll(const char* path, size_t* size)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  void* p = malloc((size_t)n);
  if (p && fread(p, 1, (size_t)n, f) != (size_t)n)
  {
    free(p);
    p = NULL;
  }
  fclose(f);
  *size = (size_t)n;
  return p;
}

static double NowMs(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static uint64_t Fnv(const uint8_t* p, size_t n)
{
  uint64_t h = 1469598103934665603ULL;
  for (size_t i = 0; i < n; ++i)
    h = (h ^ p[i]) * 1099511628211ULL;
  return h;
}

// ------------------------------------------------------------------------------------------------- the pictures
// one of the planes (0 Y, 1 U, 2 V) of a yuv420p10le picture of width x height
static const uint16_t* PlaneOf(const uint16_t* p, int width, int height, int i)
{
  return i == 0 ? p : i == 1 ? p + (size_t)width * height : p + (size_t)width * height * 5 / 4;
}

// a window of a picture (x, y, w, h; even) into out (w x h)
static void CutInto(uint16_t* out, const uint16_t* p, int width, int height, int x, int y, int w, int h)
{
  for (int i = 0; i < 3; ++i)
  {
    const int d = i ? 2 : 1;
    const uint16_t* src = PlaneOf(p, width, height, i);
    uint16_t* dst = (uint16_t*)PlaneOf(out, w, h, i);
    for (int r = 0; r < h / d; ++r)
      memcpy(dst + (size_t)r * (w / d), src + (size_t)(y / d + r) * (width / d) + x / d, (size_t)(w / d) * 2);
  }
}

// two pictures of width x height side by side (sbs) or one above the other, into out
static void PackInto(uint16_t* out, const uint16_t* a, const uint16_t* b, int width, int height, int sbs)
{
  const int pw = sbs ? 2 * width : width;
  const int ph = sbs ? height : 2 * height;
  for (int i = 0; i < 3; ++i)
  {
    const int d = i ? 2 : 1;
    const int w = width / d, h = height / d;
    uint16_t* dst = (uint16_t*)PlaneOf(out, pw, ph, i);
    for (int v = 0; v < 2; ++v)
    {
      const uint16_t* src = PlaneOf(v ? b : a, width, height, i);
      for (int r = 0; r < h; ++r)
      {
        const size_t to = sbs ? (size_t)r * (pw / d) + (size_t)v * w : (size_t)(v * h + r) * (pw / d);
        memcpy(dst + to, src + (size_t)r * w, (size_t)w * 2);
      }
    }
  }
}

// the three R16 textures of a picture, as Kodi's renderer has them (CLinuxRendererGLES::CreatePlanarYUVTexture())
struct buffer
{
  GLuint tex[3];
  int w, h;
};

static void BufferMake(struct buffer* b, int w, int h)
{
  b->w = w;
  b->h = h;
  glGenTextures(3, b->tex);
  for (int i = 0; i < 3; ++i)
  {
    glBindTexture(GL_TEXTURE_2D, b->tex[i]);
    glTexStorage2D(GL_TEXTURE_2D, 1, 0x822A /* R16 */, i ? w / 2 : w, i ? h / 2 : h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
}

static void BufferUpload(struct buffer* b, const uint16_t* p)
{
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  for (int i = 0; i < 3; ++i)
  {
    glBindTexture(GL_TEXTURE_2D, b->tex[i]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, i ? b->w / 2 : b->w, i ? b->h / 2 : b->h, GL_RED, GL_UNSIGNED_SHORT,
                    PlaneOf(p, b->w, b->h, i));
  }
  glBindTexture(GL_TEXTURE_2D, 0);
}

static void BufferFree(struct buffer* b)
{
  glDeleteTextures(3, b->tex);
  memset(b, 0, sizeof(*b));
}

// ------------------------------------------------------------------------------------------------- the two ways
struct way
{
  struct dvbridge_renderer* r;
  struct dvbridge_gl_copier* copier;
  struct dvbridge_gl_part part[2];
  GLuint winTex, fb;
  int ow, oh, deep;
  uint8_t* read;
  int named;
  long drawn, taken, copied, copySkipped;
  int composer[2];
  double ms;
};

static int WayWindow(struct way* w, int ow, int oh, int deep)
{
  if (w->fb)
  {
    glDeleteFramebuffers(1, &w->fb);
    glDeleteTextures(1, &w->winTex);
  }
  free(w->read);
  w->ow = ow;
  w->oh = oh;
  w->deep = deep;
  glGenTextures(1, &w->winTex);
  glBindTexture(GL_TEXTURE_2D, w->winTex);
  glTexStorage2D(GL_TEXTURE_2D, 1, deep ? GL_RGB10_A2 : GL_RGBA8, ow, oh);
  glBindTexture(GL_TEXTURE_2D, 0);
  glGenFramebuffers(1, &w->fb);
  glBindFramebuffer(GL_FRAMEBUFFER, w->fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, w->winTex, 0);
  const int ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  w->read = malloc((size_t)ow * oh * 4);
  return ok && w->read;
}

// what a case draws
struct look
{
  int dv;           // Dolby Vision (profile 5) rebuilt; else HDR10 mapped
  int sdr;          // mapped to SDR (else HDR10 as it is: rebuilt, not mapped)
  int step;         // the step-down level
  int tab;          // the eyes one above the other (else side by side)
  int ow, oh, deep; // the window
};

struct src
{
  const void* meta;
  size_t bytes;
  struct dvbridge_plain plain;
};

static int WayLook(struct way* w, const struct look* l)
{
  int ok = 1;
  if (l->sdr)
  {
    const struct dvbridge_hdr10_mapping m = dvbridge_sdr_mapping(NULL);
    ok = dvbridge_render_hdr10_mapping(w->r, &m);
  }
  else
    ok = dvbridge_render_hdr10_mapping(w->r, NULL);
  dvbridge_render_set_step(w->r, l->step);
  if (w->ow != l->ow || w->oh != l->oh || w->deep != l->deep)
    ok = WayWindow(w, l->ow, l->oh, l->deep) && ok;
  return ok;
}

// one refresh drawn one way: the window cleared, each eye's view of the picture in buf (packed: views of vw x vh,
// side by side or one above the other) copied out, drawn into its eye and copied into the window; read back. 0 where
// any of it failed.
static int Refresh(struct way* w, const struct src* s, const struct look* l, const struct buffer* buf, int vw,
                   int vh, int packedSbs, uint64_t serial, double pts)
{
  const double t0 = NowMs();
  glBindFramebuffer(GL_FRAMEBUFFER, w->fb);
  glViewport(0, 0, w->ow, w->oh);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  struct dvbridge_gl_plane all[3];
  for (int i = 0; i < 3; ++i)
    all[i] = (struct dvbridge_gl_plane){buf->tex[i], i ? buf->w / 2 : buf->w, i ? buf->h / 2 : buf->h};
  int ok = 1;
  for (int v = 0; v < 2 && ok; ++v)
  {
    const int x = packedSbs ? v * vw : 0, y = packedSbs ? 0 : v * vh;
    struct dvbridge_gl_plane mine[3];
    int copied;
#ifdef DVBRIDGE_GL_PART_COPY_OF
    if (w->named)
    {
      const struct dvbridge_gl_part* p = &w->part[v];
      if (p->picture == serial && p->x == x && p->y == y && p->w == vw && p->h == vh)
        ++w->copySkipped;
      copied = dvbridge_gl_part_copy_of(&w->part[v], serial, DVBRIDGE_YUV420P10, buf->w, buf->h, all, x, y, vw,
                                        vh, mine);
    }
    else
#endif
      copied = dvbridge_gl_part_copy(&w->part[v], DVBRIDGE_YUV420P10, buf->w, buf->h, all, x, y, vw, vh, mine);
    ++w->copied;
    if (!copied)
    {
      ok = 0;
      break;
    }
    // the eye's place in the window (Kodi: half of it each), the whole view drawn into it
    const int ew = l->tab ? w->ow : w->ow / 2, eh = l->tab ? w->oh / 2 : w->oh;
    const struct dvbridge_view view = {0, 0, (float)vw, (float)vh, l->tab ? 0 : v * ew, l->tab ? v * eh : 0, ew, eh};
    struct dvbridge_gl_frame f = {0};
    if (!dvbridge_gl_frame_import(&f, g_gl->gpu, DVBRIDGE_YUV420P10, vw, vh, mine, AVCHROMA_LOC_LEFT))
    {
      ok = 0;
      break;
    }
    (void)serial;
#ifdef DVBRIDGE_RENDER_PICTURE
    if (w->named)
      dvbridge_render_set_picture(w->r, serial);
#endif
    dvbridge_render_hdr10_store(w->r, dvbridge_gl_copy_levels(w->fb), false);
    const int drawn = l->dv ? dvbridge_render_hdr10(w->r, &f.frame, s->meta, s->bytes, pts, NAN, view, w->ow, w->oh)
                            : dvbridge_render_plain(w->r, &f.frame, &s->plain, view, w->ow, w->oh);
    dvbridge_gl_frame_release(&f);
    if (!drawn)
    {
      ok = 0;
      break;
    }
    w->composer[v] = dvbridge_render_composed(w->r);
    if (dvbridge_render_reused(w->r))
      ++w->taken;
    else
      ++w->drawn;
    pl_tex last = dvbridge_render_hdr10_last(w->r);
    const GLuint t = last ? pl_opengl_unwrap(g_gl->gpu, last, NULL, NULL, NULL) : 0;
    const struct dvbridge_gl_rect place = {view.dst_x, view.dst_y, view.dst_width, view.dst_height};
    if (!t || !dvbridge_gl_copy_area(w->copier, t, w->fb, w->ow, w->oh, &place, &place, true, false))
      ok = 0;
  }
  glBindFramebuffer(GL_FRAMEBUFFER, w->fb);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  glReadPixels(0, 0, w->ow, w->oh, GL_RGBA, w->deep ? GL_UNSIGNED_INT_2_10_10_10_REV : GL_UNSIGNED_BYTE, w->read);
  ok = ok && glGetError() == GL_NO_ERROR;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glFinish();
  w->ms += NowMs() - t0;
  return ok;
}

static void WayMake(struct way* w, pl_log log, int named)
{
  memset(w, 0, sizeof(*w));
  w->r = dvbridge_renderer_create_hdr10(g_gl->gpu, log);
  w->copier = dvbridge_gl_copier_create();
  w->named = named;
}

static void WayReset(struct way* w)
{
  w->drawn = w->taken = w->copied = w->copySkipped = 0;
  w->ms = 0;
}

static void WayFree(struct way* w)
{
  dvbridge_gl_part_free(&w->part[0]);
  dvbridge_gl_part_free(&w->part[1]);
  if (w->fb)
  {
    glDeleteFramebuffers(1, &w->fb);
    glDeleteTextures(1, &w->winTex);
  }
  free(w->read);
  dvbridge_gl_copier_destroy(w->copier);
  dvbridge_renderer_destroy(w->r);
}

// ------------------------------------------------------------------------------------------------- the video
struct packing
{
  const char* name;
  int dv, sdr, deep;
  int vw, vh, packedSbs; // the views and how they lie in the picture
  int tab;               // the eyes in the window
};

// the views of picture k of the video: a different window of each source for every picture (of the size of a view,
// cut from 3840x2160), packed into the buffer of the picture
static void Picture(uint16_t* packed, uint16_t* va, uint16_t* vb, uint16_t* const in[4], const struct packing* p,
                    int k)
{
  const uint16_t* a = p->dv ? in[0] : in[2];
  const uint16_t* b = p->dv ? in[1] : in[3];
  if (p->vw == W && p->vh == H)
  {
    // whole views (the timing case): the two pictures in turn
    PackInto(packed, k & 1 ? b : a, k & 1 ? a : b, W, H, p->packedSbs);
    return;
  }
  const int x = (k * 64) % (W - p->vw + 1) & ~1, y = (k * 36) % (H - p->vh + 1) & ~1;
  const int x2 = (k * 64 + 1024) % (W - p->vw + 1) & ~1;
  CutInto(va, a, W, H, x, y, p->vw, p->vh);
  CutInto(vb, b, W, H, x2, y, p->vw, p->vh);
  PackInto(packed, va, vb, p->vw, p->vh, p->packedSbs);
}

// an event of a sequence, at a refresh
enum
{
  EV_NONE,
  EV_SDR,   // the mapping: arg 1 SDR, 0 HDR10
  EV_STEP,  // the step-down level arg
  EV_MODE,  // the eyes: arg 1 one above the other, 0 side by side
  EV_SIZE,  // the window: arg 1 1280x720, 0 1920x1080
  EV_PAUSE, // arg refreshes
  EV_SEEK,  // to picture arg (decoded again: a new serial)
};
struct event
{
  int at, kind, arg;
};

static uint64_t g_serial;

// a run of refreshes of a video at fps on 60 Hz, both ways; the checks of the case. expectDraws: B draws each view
// once a picture (no event changes how one is drawn)
static void Run(struct way* a, struct way* b, struct src* s, uint16_t* const in[4], const struct packing* p, double fps,
                int refreshes, const struct event* events, int expectDraws, const char* what)
{
  const int pw = p->packedSbs ? 2 * p->vw : p->vw, ph = p->packedSbs ? p->vh : 2 * p->vh;
  struct buffer bufs[BUFFERS];
  for (int i = 0; i < BUFFERS; ++i)
    BufferMake(&bufs[i], pw, ph);
  uint16_t* packed = malloc((size_t)pw * ph * 3);
  uint16_t* va = malloc((size_t)p->vw * p->vh * 3);
  uint16_t* vb = malloc((size_t)p->vw * p->vh * 3);
  struct look l = {p->dv, p->sdr, 0, p->tab, 1920, 1080, p->deep};
  WayReset(a);
  WayReset(b);
  int ok = WayLook(a, &l) && WayLook(b, &l);
  int wrongComposer = 0;
  double t = 0.0; // the time of the video, in pictures
  int shown = -1, buffer = -1, pictures = 0, apart = 0, failed = 0, paused = 0, seekTo = -1;
  uint64_t serial = 0;
  for (int r = 0; r < refreshes; ++r)
  {
    for (const struct event* e = events; e && e->kind != EV_NONE; ++e)
      if (e->at == r)
      {
        switch (e->kind)
        {
          case EV_SDR: l.sdr = e->arg; break;
          case EV_STEP: l.step = e->arg; break;
          case EV_MODE: l.tab = e->arg; break;
          case EV_SIZE: l.ow = e->arg ? 1280 : 1920; l.oh = e->arg ? 720 : 1080; break;
          case EV_PAUSE: paused = e->arg; break;
          case EV_SEEK: seekTo = e->arg; break;
        }
        ok = WayLook(a, &l) && WayLook(b, &l) && ok;
      }
    if (seekTo >= 0)
    {
      t = seekTo;
      shown = -1; // decoded again
      seekTo = -1;
    }
    const int k = (int)floor(t + 1e-9);
    if (k != shown)
    {
      shown = k;
      buffer = (buffer + 1) % BUFFERS;
      Picture(packed, va, vb, in, p, k);
      BufferUpload(&bufs[buffer], packed);
      // (uploaded before either way is timed)
      glFinish();
      serial = ++g_serial;
      ++pictures;
    }
    const double pts = k / fps;
    // (each way first at every other refresh: what the first one leaves warm for the second is not counted for one)
    int da, db;
    if (r & 1)
    {
      db = Refresh(b, s, &l, &bufs[buffer], p->vw, p->vh, p->packedSbs, serial, pts);
      da = Refresh(a, s, &l, &bufs[buffer], p->vw, p->vh, p->packedSbs, serial, pts);
    }
    else
    {
      da = Refresh(a, s, &l, &bufs[buffer], p->vw, p->vh, p->packedSbs, serial, pts);
      db = Refresh(b, s, &l, &bufs[buffer], p->vw, p->vh, p->packedSbs, serial, pts);
    }
    const size_t n = (size_t)l.ow * l.oh * 4;
    const int same = da && db && !memcmp(a->read, b->read, n);
    if (da && db)
    {
      for (int v = 0; v < 2; ++v)
        if (a->composer[v] != b->composer[v] || (a->composer[v] != DVBRIDGE_COMPOSED_NONE) != l.dv)
          ++wrongComposer;
    }
    if (!da || !db)
      ++failed;
    else if (!same)
      ++apart;
    printf("sum: %s r%d p%d %016llx %016llx%s\n", what, r, k, (unsigned long long)Fnv(a->read, n),
           (unsigned long long)Fnv(b->read, n), same ? "" : " APART");
    if (paused > 0)
      --paused;
    else
      t += fps / 60.0;
  }
  char line[700];
  snprintf(line, sizeof(line),
           "%s: %d refreshes, %d pictures: %d windows apart, %d not drawn; every eye drawn (A): %ld views drawn, "
           "%.0f ms; named (B): %ld drawn, %ld taken as held, %ld of %ld views copied out again, %.0f ms",
           what, refreshes, pictures, apart, failed, a->drawn, a->ms, b->drawn, b->taken, b->copied - b->copySkipped,
           b->copied, b->ms);
  Check(ok && apart == 0 && failed == 0 && a->drawn == 2L * refreshes, line);
  snprintf(line, sizeof(line), "%s: %d of %d views with the wrong composer", what, wrongComposer, 2 * refreshes);
  Check(wrongComposer == 0, line);
  if (expectDraws)
  {
    snprintf(line, sizeof(line),
             "%s: B drew each view once a picture (%ld of %d) and took the other %ld of %d as held, and copied each "
             "view out once a picture (%ld of %d)",
             what, b->drawn, 2 * pictures, b->taken, 2 * (refreshes - pictures), b->copied - b->copySkipped,
             2 * pictures);
    Check(b->drawn == 2L * pictures && b->taken == 2L * (refreshes - pictures) &&
              b->copied - b->copySkipped == 2L * pictures,
          line);
  }
  else
  {
    snprintf(line, sizeof(line), "%s: B took views as held (%ld) and drew fewer than A (%ld of %ld)", what, b->taken,
             b->drawn, a->drawn);
    Check(b->taken > 0 && b->drawn < a->drawn, line);
  }
  for (int i = 0; i < BUFFERS; ++i)
    BufferFree(&bufs[i]);
  free(packed);
  free(va);
  free(vb);
}

// A saved texture did not run a composer on this refresh. It must report the one
// that made it, even when the other texture was composed a different way.
static void CheckComposers(pl_log log, const struct src* s, const uint16_t* p)
{
  struct dvbridge_renderer* r = dvbridge_renderer_create(g_gl->gpu, log);
  struct buffer buf;
  BufferMake(&buf, W, H);
  BufferUpload(&buf, p);
  struct dvbridge_gl_plane planes[3];
  for (int i = 0; i < 3; ++i)
    planes[i] = (struct dvbridge_gl_plane){buf.tex[i], i ? W / 2 : W, i ? H / 2 : H};
  struct dvbridge_gl_frame f = {0};
  const int ready = r && dvbridge_gl_frame_import(&f, g_gl->gpu, DVBRIDGE_YUV420P10, W, H, planes, AVCHROMA_LOC_LEFT);
  Check(ready, "composer test frame and renderer");
  if (ready)
  {
    const struct dvbridge_view view = {0, 0, W, H, 0, 0, 960, 540};
    for (int tunnel = 0; tunnel < 2; ++tunnel)
    {
      const int on = dvbridge_render_set_tunnel(r, tunnel);
      const int width = tunnel ? W : 960, height = tunnel ? H : 540;
      int match = on;
      for (int i = 0; i < 4; ++i)
      {
        // The two textures alternate. The tunnel keeps just the most recent frame.
        const int legacy = tunnel ? i / 2 : i % 2;
        const int held = tunnel ? i % 2 : i / 2;
        dvbridge_render_use_ccm_composer(r, !legacy);
        dvbridge_render_set_picture(r, 1 + legacy);
        const int drawn = dvbridge_render_hdr10(r, &f.frame, s->meta, s->bytes, legacy, NAN, view, width, height);
        match &= drawn && dvbridge_render_reused(r) == held &&
                 dvbridge_render_composed(r) == (legacy ? DVBRIDGE_COMPOSED_RESHAPING : DVBRIDGE_COMPOSED_CCM);
      }
      Check(match, tunnel ? "tunnel repeats keep the composer" : "each texture keeps its own composer");
      Check(!dvbridge_render_hdr10(r, &f.frame, s->meta, s->bytes, NAN, NAN, view, width, height) &&
                dvbridge_render_composed(r) == DVBRIDGE_COMPOSED_NONE,
            "a rejected conversion has no composer");
    }
    const struct dvbridge_geometry geometry = {.source_width = W, .source_height = H, .width = W, .height = H};
    dvbridge_render_use_ccm_composer(r, true);
    Check(dvbridge_render_set_tunnel(r, false) &&
              dvbridge_render_hdr10(r, &f.frame, s->meta, s->bytes, 0, NAN, view, 960, 540) &&
              dvbridge_render_composed(r) == DVBRIDGE_COMPOSED_CCM &&
              !dvbridge_render_rgb(r, &f.frame, s->meta, s->bytes, NAN, NAN, geometry) &&
              dvbridge_render_composed(r) == DVBRIDGE_COMPOSED_NONE,
          "a rejected native frame does not inherit the previous composer");
    dvbridge_gl_frame_release(&f);
  }
  BufferFree(&buf);
  dvbridge_renderer_destroy(r);
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  if (argc != 6 && argc != 7)
    return 2;
  const int timing = argc == 7 && !strcmp(argv[6], "timing");
  size_t metaBytes = 0, sz[4] = {0};
  void* meta = ReadAll(argv[1], &metaBytes);
  uint16_t* in[4];
  for (int i = 0; i < 4; ++i)
    in[i] = ReadAll(argv[2 + i], &sz[i]);
  for (int i = 0; i < 4; ++i)
    if (!in[i] || sz[i] != N * 3)
    {
      fprintf(stderr, "inputs\n");
      return 1;
    }
  if (!meta)
    return 1;

  EGLDisplay dpy = EGL_NO_DISPLAY;
  PFNEGLGETPLATFORMDISPLAYEXTPROC get =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  if (get)
    dpy = get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, n = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 1;
  EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                      EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
  EGLConfig cfg;
  if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n)
    return 1;
  EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;
  printf("renderer: %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
#ifdef DVBRIDGE_RENDER_PICTURE
  printf("the tree names pictures (dvbridge_render_set_picture()): B takes what is held\n");
#else
  printf("the tree does not name pictures: B draws as A\n");
#endif

  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  g_gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!g_gl)
    return 1;
  struct way a, b;
  WayMake(&a, log, 0);
  WayMake(&b, log, 1);
  Check(a.r && b.r && a.copier && b.copier && dvbridge_gl_part_available(), "libplacebo, the renderers, the copiers");
  if (!a.r || !b.r || !a.copier || !b.copier)
    return 1;
  struct src s = {meta, metaBytes,
                  {.hlg = false, .full_range = false, .max_luma = 4000.0f, .min_luma = 0.005f, .max_cll = 4000.0f,
                   .max_fall = 400.0f}};

  if (timing)
  {
    const struct packing mv = {"MV-HEVC of two 3840x2160 views (profile 5) as SDR, side by side (half) at 1080p", 1,
                               1, 1, W, H, 1, 0};
    const double rates[2] = {48000.0 / 1001.0, 24000.0 / 1001.0};
    for (int i = 0; i < 2; ++i)
    {
      char what[200];
      snprintf(what, sizeof(what), "%s, %.3f fps on 60 Hz", mv.name, rates[i]);
      Run(&a, &b, &s, in, &mv, rates[i], 20, NULL, 1, what);
    }
  }
  else
  {
    const struct packing packings[4] = {
        {"MV-HEVC (profile 5, two whole views side by side) as SDR, eyes side by side, 10-bit window", 1, 1, 1, 960,
         540, 1, 0},
        {"MVC (two whole views side by side; HDR10 mapped to SDR), eyes top and bottom, 8-bit window", 0, 1, 0, 960,
         540, 1, 1},
        {"side by side (half; HDR10 mapped to SDR), eyes side by side, 10-bit window", 0, 1, 1, 960, 1080, 1, 0},
        {"top and bottom (half; profile 5 rebuilt as HDR10), eyes top and bottom, 8-bit window", 1, 0, 0, 1920, 540,
         0, 1},
    };
    const double rates[5] = {24, 25, 30, 48, 60};
    for (int p = 0; p < 4; ++p)
      for (int i = 0; i < 5; ++i)
      {
        char what[300];
        snprintf(what, sizeof(what), "%s, %g fps on 60 Hz", packings[p].name, rates[i]);
        Run(&a, &b, &s, in, &packings[p], rates[i], 30, NULL, 1, what);
      }
    // a sequence: each change while a picture is shown again (24 fps on 60 Hz: refreshes 10 and 11 show the same one)
    const struct event events[] = {
        {11, EV_SDR, 0},  {16, EV_SDR, 1},   {21, EV_STEP, 3},  {26, EV_MODE, 1}, {31, EV_SIZE, 1},
        {36, EV_PAUSE, 12}, {48, EV_SEEK, 2}, {54, EV_STEP, 0}, {58, EV_SEEK, 30}, {63, EV_MODE, 0},
        {66, EV_SIZE, 0}, {0, EV_NONE, 0},
    };
    for (int p = 0; p < 4; p += 3)
    {
      char what[400];
      snprintf(what, sizeof(what),
               "%s, 24 fps on 60 Hz: the mapping, the level, the 3D mode and the window changed, a pause, seeks",
               packings[p].name);
      Run(&a, &b, &s, in, &packings[p], 24, 72, events, 0, what);
    }
  }

  WayFree(&a);
  WayFree(&b);
  if (!timing)
    CheckComposers(log, &s, in[0]);
  pl_opengl_destroy(&g_gl);
  pl_log_destroy(&log);
  printf("%s: %d failed\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
