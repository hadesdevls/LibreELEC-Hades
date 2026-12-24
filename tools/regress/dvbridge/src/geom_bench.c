// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): the geometry bench.
//
// Draws a picture through Kodi's Dolby Vision bridge (tools/dvbridge of the tree under test) on a software OpenGL ES
// (zink on lavapipe) at a given place of the 3840x2160 raster, and writes what the bridge sends, so that the
// transports of a scaled picture can be compared with references outside the GPU (geom_measure.py).
//   <out>/<tag>-direct.rgba    the transport of the direct way (RGBA8 3840x2160, rows as read back)
//   <out>/<tag>-composed.rgba  the transport packed from the composed way (dvbridge_render_pack())
//   <out>/<tag>-ccm_{y,cb,cr}.u16  with the source transport: the composed planes (h of CCM 001 5.4.3.3, 4:2:0)
//   <out>/<tag>-info.txt       what the renderer said, and the colour metadata of the RPU (to decode the transports)
// The picture: fid:<dir> (a picture dir of ref_dump: both layers) or raw:<meta.bin>:<base layer yuv420p10le>:<w>:<h>
// :<chroma location> (base layer only). Settings: GB_STEP (1; 2: every second sample of the layers), GB_RECT
// x,y,w,h (the place in the raster; default: the picture's own size at 0,0 with GB_NATIVE=1, else the whole
// raster), GB_SOURCE (1: the source transport asked for), GB_CCM (1), GB_NOEL (0), GB_VIEW x0,y0,x1,y1 (the part of
// the picture shown, where the bridge under test takes it: DVBRIDGE_GEOMETRY_VIEW).
// GB_RASTER=1080, with GB_ORACLE defined: the picture, in its GB_RECT, in the converted transport of a raster of
// 1920x1080 (dvbridge_render_set_raster()) against the same place of the one of 3840x2160 (Raster1080()), and nothing
// else.
// GB_INSHAPE=1, with GB_ORACLE defined: the picture as it comes, in the middle of the raster, against it moved to its
// GB_RECT and GB_VIEW, at the same size; or, where those are of a smaller one, as it goes out made smaller (InShape()),
// and nothing else.
// Built with GB_ORACLE defined, every transport is also read by the independent reader of CCM 001
// (ccm001_oracle.h). Usage: geom_bench <out dir> <tag> <picture>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/pixfmt.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_gl_pack.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"
#include "dvbridge_source.h"
#include "layers.h"
#include "upload.h"

#include "pack_sources.h"
#ifdef GB_ORACLE
#include "ccm001_oracle.h"
#endif

#define W 3840
#define H 2160

static int envi(const char* name, int fallback)
{
  const char* v = getenv(name);
  return v && *v ? atoi(v) : fallback;
}

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN)
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
}

static int g_failures;

static int WriteFile(const char* dir, const char* tag, const char* what, const void* data, size_t size)
{
  char path[1024];
  snprintf(path, sizeof path, "%s/%s-%s", dir, tag, what);
  FILE* f = fopen(path, "wb");
  if (!f)
    return 0;
  const int ok = fwrite(data, 1, size, f) == size;
  return fclose(f) == 0 && ok;
}

static int ReadRgba8(GLuint fbo, uint8_t* into)
{
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, into);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return glGetError() == GL_NO_ERROR;
}

static int ReadFloatTexture(GLuint texture, int w, int h, float* into)
{
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  int ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  while (glGetError() != GL_NO_ERROR)
    ;
  if (ok)
    glReadPixels(0, 0, w, h, GL_RGBA, GL_FLOAT, into);
  ok = ok && glGetError() == GL_NO_ERROR;
  // (a 16-bit normalized texture, as the composed planes are with PL_DOVI_CCM_PLANES_UNORM16, is read as unsigned
  // shorts)
  if (!ok && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
  {
    unsigned short* s = malloc((size_t)w * h * 8);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_SHORT, s);
    ok = s && glGetError() == GL_NO_ERROR;
    for (size_t i = 0; ok && i < (size_t)w * h * 4; ++i)
      into[i] = s[i] / 65535.0f;
    free(s);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  while (glGetError() != GL_NO_ERROR)
    ;
  return ok;
}

static void Fill(GLuint fbo, float v)
{
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glDisable(GL_SCISSOR_TEST);
  glColorMask(1, 1, 1, 1);
  glClearColor(v, v, v, v);
  glClear(GL_COLOR_BUFFER_BIT);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// a raw base layer as a fid_picture (no enhancement layer)
static int LoadRaw(const char* spec, struct fid_picture* p)
{
  char buf[2048];
  snprintf(buf, sizeof buf, "%s", spec);
  char* parts[5];
  int n = 0;
  for (char* s = strtok(buf, ":"); s && n < 5; s = strtok(NULL, ":"))
    parts[n++] = s;
  if (n != 5)
    return 0;
  memset(p, 0, sizeof(*p));
  const int w = atoi(parts[2]), h = atoi(parts[3]);
  p->bl_loc = atoi(parts[4]);
  FILE* f = fopen(parts[1], "rb");
  if (!f)
    return 0;
  const size_t cw = (size_t)(w + 1) / 2, ch = (size_t)(h + 1) / 2;
  const size_t counts[3] = {(size_t)w * h, cw * ch, cw * ch};
  int ok = 1;
  for (int c = 0; c < 3; ++c)
  {
    p->bl[c].w = c ? (int)cw : w;
    p->bl[c].h = c ? (int)ch : h;
    p->bl[c].v = malloc(counts[c] * 2);
    ok = ok && p->bl[c].v && fread(p->bl[c].v, 2, counts[c], f) == counts[c];
  }
  fclose(f);
  void* m = NULL;
  f = fopen(parts[0], "rb");
  if (!ok || !f)
    return 0;
  fseek(f, 0, SEEK_END);
  p->meta_size = (size_t)ftell(f);
  fseek(f, 0, SEEK_SET);
  m = aligned_alloc(64, (p->meta_size + 63) / 64 * 64);
  ok = m && fread(m, 1, p->meta_size, f) == p->meta_size;
  fclose(f);
  p->meta = m;
  p->bl_pts = p->el_pts = 1000;
  return ok;
}

#ifdef DVBRIDGE_SOURCE_ENTRY
// --- GB_CHECK=1: the scaled picture of the source transport against a reference on the CPU: the composer's codes
// scaled with the tables of the bridge (dvbridge_source_axis(), the weights) but with this file's own integer
// arithmetic, then the transport read back compared code by code in the active picture. A part of the picture that is drawn
// at its own size goes out as the whole does: its chroma takes the filter of the whole (DVBRIDGE_SOURCE_LANCZOS).
static long long FloorDiv(long long a, long long b)
{
  long long q = a / b;
  if ((a % b) != 0 && ((a < 0) != (b < 0)))
    --q;
  return q;
}

static int Clampi(int v, int lo, int hi)
{
  return v < lo ? lo : v > hi ? hi : v;
}

// shift of the chroma planes (libplacebo's, luma samples) for an AVChromaLocation
static void ChromaShift(int loc, double* sx, double* sy)
{
  static const double s[7][2] = {{0, 0}, {-0.5, 0}, {0, 0}, {-0.5, -0.5}, {0, -0.5}, {-0.5, 0.5}, {0, 0.5}};
  *sx = s[loc >= 0 && loc < 7 ? loc : 0][0];
  *sy = s[loc >= 0 && loc < 7 ? loc : 0][1];
}

// one axis: in (n_in samples, stride between them, count lines of them) -> out, by a table of n_out positions
static void ColumnsPass(const int* in, int in_w, int in_h, int comps, const int* table, int n_out, long long* out)
{
  for (int y = 0; y < in_h; ++y)
    for (int o = 0; o < n_out; ++o)
    {
      const int* e = table + (size_t)o * DVBRIDGE_SOURCE_ENTRY;
      for (int c = 0; c < comps; ++c)
      {
        long long acc = 0;
        for (int i = 0; i < e[1]; ++i)
          acc += (long long)e[2 + i] * in[((size_t)y * in_w + Clampi(e[0] + i, 0, in_w - 1)) * comps + c];
        out[((size_t)y * n_out + o) * comps + c] = FloorDiv(acc + (1 << 11), 1 << 12);
      }
    }
}

static int RowsPass(const long long* in, int w, int in_h, int comps, const int* table, int n_out, int* out)
{
  for (int o = 0; o < n_out; ++o)
  {
    const int* e = table + (size_t)o * DVBRIDGE_SOURCE_ENTRY;
    for (int x = 0; x < w; ++x)
      for (int c = 0; c < comps; ++c)
      {
        long long acc = 0;
        for (int i = 0; i < e[1]; ++i)
          acc += (long long)e[2 + i] * in[((size_t)Clampi(e[0] + i, 0, in_h - 1) * w + x) * comps + c];
        out[((size_t)o * w + x) * comps + c] = Clampi((int)FloorDiv(acc + (1 << 15), 1 << 16), 0, 4095);
      }
  }
  return 1;
}

static long ScaleCheck(const char* what, const uint8_t* transport, const uint16_t* cy, const uint16_t* ccb,
                       const uint16_t* ccr, int sw, int sh, const float view[4], int x, int y, int w, int h, int loc,
                       const unsigned margins[4], unsigned count, char* text, size_t room)
{
  const int scw = (sw + 1) / 2, sch = (sh + 1) / 2;
  double shx, shy;
  ChromaShift(loc, &shx, &shy);
  int* t[4];
  const int n[4] = {w, h, w / 2, h};
  for (int i = 0; i < 4; ++i)
    t[i] = malloc((size_t)n[i] * DVBRIDGE_SOURCE_ENTRY * sizeof(int));
  const double sx = ((double)view[2] - view[0]) / w, sy = ((double)view[3] - view[1]) / h;
  const int whole = view[2] - view[0] == (float)w && view[3] - view[1] == (float)h && view[0] == rintf(view[0]) &&
                    view[1] == rintf(view[1]) && !((x - (int)view[0]) & 1);
  const int ca = whole ? DVBRIDGE_SOURCE_LANCZOS : DVBRIDGE_SOURCE_SCALE_CHROMA_LANCZOS;
  int ok = dvbridge_source_axis(t[0], w, view[0], sx, 1, 0.0, 1, DVBRIDGE_SOURCE_LUMA_LANCZOS) &&
           dvbridge_source_axis(t[1], h, view[1], sy, 1, 0.0, 1, DVBRIDGE_SOURCE_LUMA_LANCZOS) &&
           dvbridge_source_axis(t[2], w / 2, view[0], sx, 2, 0.5 + shx, 2, ca) &&
           dvbridge_source_axis(t[3], h, view[1], sy, 1, 0.5 + shy, 2, ca);
  int* ly = malloc((size_t)sw * sh * sizeof(int));
  int* lc = malloc((size_t)scw * sch * 2 * sizeof(int));
  for (size_t i = 0; i < (size_t)sw * sh; ++i)
    ly[i] = cy[i];
  for (size_t i = 0; i < (size_t)scw * sch; ++i)
    lc[i * 2] = ccb[i], lc[i * 2 + 1] = ccr[i];
  long long* cols = malloc((size_t)w * sh * sizeof(long long));
  long long* ccols = malloc((size_t)(w / 2) * sch * 2 * sizeof(long long));
  int* oy = malloc((size_t)w * h * sizeof(int));
  int* oc = malloc((size_t)(w / 2) * h * 2 * sizeof(int));
  ColumnsPass(ly, sw, sh, 1, t[0], w, cols);
  RowsPass(cols, w, sh, 1, t[1], h, oy);
  ColumnsPass(lc, scw, sch, 2, t[2], w / 2, ccols);
  RowsPass(ccols, w / 2, sch, 2, t[3], h, oc);
  long differ_y = 0, differ_c = 0, compared = 0, largest = 0;
  const int x0 = (int)margins[0], x1 = 3840 - (int)margins[1], y0 = (int)margins[2], y1 = 2160 - (int)margins[3];
  for (int r = y0; ok && r < y1; ++r)
    for (int px = x0; px < x1; ++px)
    {
      if (px < x || px >= x + w || r < y || r >= y + h)
        continue;
      // the transport as read back: rows from the bottom (packed with flip_y)
      const uint8_t* b = transport + ((size_t)(2159 - r) * 3840 + px) * 4;
      const int ty = (b[1] << 4) | (b[2] & 15), tc = (b[0] << 4) | (b[2] >> 4);
      const int ey = oy[(size_t)(r - y) * w + (px - x)];
      const int pair = (px - x) >> 1;
      int ec = oc[((size_t)(r - y) * (w / 2) + pair) * 2 + ((px - x) & 1)];
      // the metadata bit is in the LSB of the chroma of the first packets' pixels
      const int meta = (unsigned)(r * 3840 + px) < count * 3072u;
      const int dc = meta ? ((tc >> 1) != (ec >> 1)) : tc != ec;
      differ_y += ty != ey;
      differ_c += dc;
      if (abs(ty - ey) > largest)
        largest = abs(ty - ey);
      ++compared;
    }
  snprintf(text, room, "%s: scaled against the CPU reference: %ld pixels compared, luma differs in %ld (largest %ld), "
           "chroma in %ld%s\n", what, compared, differ_y, largest, differ_c, ok ? "" : " (TABLES FAILED)");
  for (int i = 0; i < 4; ++i)
    free(t[i]);
  free(ly), free(lc), free(cols), free(ccols), free(oy), free(oc);
  return ok ? differ_y + differ_c : -1;
}

#endif

#if defined(GB_ORACLE) && defined(DVBRIDGE_GL_PACKER_1080)
// GB_RASTER=1080: the pictures of a raster of 1920x1080. What goes out in it is what the raster of 3840x2160 has in its
// top left 1920x1080, code by code, and its metadata the same but for the level 5 block, whose offsets count from the
// edges of what is sent (ETSI GS CCM 001 V1.1.1 6.2.2); both are read by the independent reader of the clause.
static int ReadCodes(GLuint fbo, int w, int h, uint8_t* into)
{
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, into);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return glGetError() == GL_NO_ERROR;
}

static int OracleReads(const uint8_t* bytes, int w, int h, struct ccm_oracle_result* res, const char* what)
{
  struct ccm_oracle_opts o;
  ccm_oracle_defaults(&o);
  o.width = w;
  o.height = h;
  o.depth = 12;
  const int ok = ccm_oracle_read(bytes, &o, res);
  char line[512];
  ccm_oracle_describe(res, line, sizeof line);
  printf("%s: %s: %s\n", ok ? "ok" : "FAIL", what, line);
  return ok;
}

// the codes of the smaller raster against those of the same pixels of the larger one (both read from the bottom); the
// chroma's last bit is the metadata's where either has packets
static long RasterDiffers(const uint8_t* small, const uint8_t* large, unsigned small_packets, unsigned large_packets,
                          long* first)
{
  long differ = 0;
  for (int y = 0; y < 1080; ++y)
    for (int x = 0; x < 1920; ++x)
    {
      const uint8_t* a = small + ((size_t)(1079 - y) * 1920 + x) * 4;
      const uint8_t* b = large + ((size_t)(2159 - y) * 3840 + x) * 4;
      const int meta = (long)y * 1920 + x < small_packets * 3072L || (long)y * 3840 + x < large_packets * 3072L;
      const int ac = a[0] << 4 | a[2] >> 4, bc = b[0] << 4 | b[2] >> 4;
      if (a[1] != b[1] || (a[2] & 15) != (b[2] & 15) || (meta ? ac >> 1 != bc >> 1 : ac != bc))
      {
        if (!differ++)
          *first = (long)y * 1920 + x;
      }
    }
  return differ;
}

static int Raster1080(struct dvbridge_renderer* r, struct dvbridge_gl_packer* packer, const struct pl_frame* frame,
                      const void* meta, size_t size, double pts, double elPts, struct dvbridge_geometry g, GLuint fbo)
{
  int bad = 0;
#define RCHECK(cond, ...) \
  do \
  { \
    const int ok_ = (cond); \
    printf("%s: ", ok_ ? "ok" : "FAIL"); \
    printf(__VA_ARGS__); \
    printf("\n"); \
    bad += !ok_; \
  } while (0)
  struct dvbridge_gl_packer* small = dvbridge_gl_packer_create_1080(PACK_VERTEX, PACK_FRAGMENT);
  uint8_t* large_bytes = malloc((size_t)W * H * 4);
  uint8_t* again = malloc((size_t)W * H * 4);
  uint8_t* small_bytes = malloc((size_t)1920 * 1080 * 4);
  static struct ccm_oracle_result big, res;
  if (!small || !large_bytes || !small_bytes || !again)
    return 1;
  // the frame twice, so that the scene refresh of the first is no difference between them
  dvbridge_render_use_source_transport(r, false);
  Fill(fbo, 0.25f);
  int drawn = 1;
  for (int i = 0; i < 2; ++i)
    drawn = drawn && dvbridge_render_rgb(r, frame, meta, size, pts, elPts, g) &&
            dvbridge_render_pack(r, packer, fbo, W, H, true, DVBRIDGE_COVER_NONE) && dvbridge_render_commit(r);
  RCHECK(drawn && ReadCodes(fbo, W, H, large_bytes), "the picture in the raster of 3840x2160 (%s, %s)",
         dvbridge_render_refused(r) ? dvbridge_render_refused(r) : "not refused",
         dvbridge_render_not_drawn(r) ? dvbridge_render_not_drawn(r) : "drawn");
  bad += !OracleReads(large_bytes, W, H, &big, "raster 3840x2160");

  // the raster of 1920x1080: with everything asked for that it has not
  dvbridge_render_use_source_transport(r, true);
  RCHECK(!dvbridge_render_set_raster(r, 1280, 720) && dvbridge_render_set_raster(r, 1920, 1080),
         "a raster is 3840x2160 or 1920x1080");
  RCHECK(!dvbridge_render_direct_fits(r, g) && !dvbridge_render_source_scales(r, g),
         "nothing drawn into its target, nor scaled by the source transport");
  RCHECK(!dvbridge_render_set_tunnel(r, true), "no HDR over the tunnel");
  const struct dvbridge_hdr10_mapping map = {.enabled = true, .peak = 800.0f};
  RCHECK(!dvbridge_render_set_low_latency(r, &map), "no Low-Latency");
  Fill(fbo, 0.75f);
  RCHECK(dvbridge_render_rgb(r, frame, meta, size, pts, elPts, g), "the picture drawn for the raster of 1920x1080");
  const char* why = NULL;
  RCHECK(!dvbridge_render_source(r, &why) && why && strstr(why, "1920x1080"), "in the converted transport (%s)",
         why ? why : "-");
  RCHECK(!dvbridge_render_pack(r, packer, fbo, W, H, true, DVBRIDGE_COVER_NONE), "not packed for the other raster");
  int packed = dvbridge_render_pack(r, small, fbo, 1920, 1080, true, DVBRIDGE_COVER_NONE);
  // (its metadata are of its level 5 block's edges in both)
  dvbridge_render_commit(r);
  packed = packed && dvbridge_render_rgb(r, frame, meta, size, pts, elPts, g) &&
           dvbridge_render_pack(r, small, fbo, 1920, 1080, true, DVBRIDGE_COVER_NONE) && dvbridge_render_commit(r);
  RCHECK(packed && ReadCodes(fbo, 1920, 1080, small_bytes), "packed at 1920x1080");
  const int read = OracleReads(small_bytes, 1920, 1080, &res, "raster 1920x1080");
  bad += !read;
  long first = -1;
  const long differ = RasterDiffers(small_bytes, large_bytes, res.packets, big.packets, &first);
  RCHECK(read && !differ, "every code is that of the same pixel of the raster of 3840x2160: %ld differ (first at %ld)",
         differ, first);
  // the level 5 block: the larger raster's, counted from the nearer edges; none, or all 0, where the picture fills it
  const unsigned* a = res.l5_offsets;
  const unsigned* b = big.l5_offsets;
  const unsigned right = b[1] > 1920 ? b[1] - 1920 : 0, bottom = b[3] > 1080 ? b[3] - 1080 : 0;
  RCHECK(big.l5 == 1 && a[0] == b[0] && a[1] == right && a[2] == b[2] && a[3] == bottom &&
             (res.l5 == 1 || !(a[0] | right | a[2] | bottom)),
         "the active area counts from the edges of what is sent: %u %u %u %u of 1920x1080, %u %u %u %u of 3840x2160", a[0],
         a[1], a[2], a[3], b[0], b[1], b[2], b[3]);
  struct dvbridge_reading reading;
  RCHECK(dvbridge_candidate_reading(dvbridge_render_candidate(r), &reading) && reading.margins[0] == a[0] &&
             reading.margins[1] == right && reading.margins[2] == a[2] && reading.margins[3] == bottom,
         "and so they are said: %u %u %u %u", reading.margins[0], reading.margins[1], reading.margins[2],
         reading.margins[3]);
  // the rest of the metadata: the same blocks
  RCHECK(res.l1 == big.l1 && res.l2 == big.l2 && res.cm40 == big.cm40 && res.depth == big.depth &&
             res.color_space == big.color_space && !memcmp(res.black, big.black, sizeof(res.black)) &&
             !memcmp(res.structure + 2, big.structure + 2, 68),
         "the rest of the metadata are the same");
  // something drawn over the picture: what is measured over its bars (nothing), and the area taken out where it is not
  // measured
  static struct ccm_oracle_result cover[2];
  for (int i = 0; i < 2; ++i)
  {
    const int ok = dvbridge_render_rgb(r, frame, meta, size, pts, elPts, g) &&
                   dvbridge_render_pack(r, small, fbo, 1920, 1080, true, i ? DVBRIDGE_COVER_BARS : DVBRIDGE_COVER_MEASURE) &&
                   ReadCodes(fbo, 1920, 1080, small_bytes) &&
                   OracleReads(small_bytes, 1920, 1080, &cover[i], i ? "bars taken as covered" : "bars measured");
    const unsigned* c = cover[i].l5_offsets;
    RCHECK(ok && (i ? !(c[0] | c[1] | c[2] | c[3]) : !memcmp(c, res.l5_offsets, sizeof(res.l5_offsets))),
           "the active area with %s: %u %u %u %u", i ? "its bars covered" : "nothing over its bars", c[0], c[1], c[2], c[3]);
  }
  // the offsets sent as they are given (dvbridge_render_set_form()), which describe the picture's own raster: the place
  dvbridge_render_set_form(r, DVBRIDGE_L5_AS_GIVEN, 0);
  static struct ccm_oracle_result given;
  const int form = dvbridge_render_rgb(r, frame, meta, size, pts, elPts, g) &&
                   dvbridge_render_pack(r, small, fbo, 1920, 1080, true, DVBRIDGE_COVER_NONE) &&
                   ReadCodes(fbo, 1920, 1080, small_bytes) &&
                   OracleReads(small_bytes, 1920, 1080, &given, "raster 1920x1080, offsets as given");
  RCHECK(form && (!given.l5 || !memcmp(given.l5_offsets, res.l5_offsets, sizeof(res.l5_offsets))),
         "the offsets are never sent as they are given: %u %u %u %u", given.l5_offsets[0], given.l5_offsets[1],
         given.l5_offsets[2], given.l5_offsets[3]);
  dvbridge_render_set_form(r, DVBRIDGE_L5_PLACED, 0);
  // a picture whose place reaches beyond what is sent is refused; the test pattern is of the raster
  struct dvbridge_geometry beyond = g;
  beyond.x = 1920 - g.width + 2;
  RCHECK(!dvbridge_render_rgb(r, frame, meta, size, pts, elPts, beyond), "a place beyond 1920x1080 is refused");
  const char* signal_why = NULL;
  RCHECK(dvbridge_render_signal(r, meta, size, &signal_why) || frame->enhancement_layer, "metadata alone: %s",
         signal_why ? signal_why : "-");
  // and back: the bytes of before
  RCHECK(dvbridge_render_set_raster(r, W, H), "back to the raster of 3840x2160");
  dvbridge_render_use_source_transport(r, false);
  Fill(fbo, 0.25f);
  drawn = 1;
  for (int i = 0; i < 2; ++i)
    drawn = drawn && dvbridge_render_rgb(r, frame, meta, size, pts, elPts, g) &&
            dvbridge_render_pack(r, packer, fbo, W, H, true, DVBRIDGE_COVER_NONE) && dvbridge_render_commit(r);
  static struct ccm_oracle_result back;
  drawn = drawn && ReadCodes(fbo, W, H, again) && OracleReads(again, W, H, &back, "raster 3840x2160 again");
  long codes = 0;
  for (long i = 0; drawn && i < (long)W * H; ++i)
  {
    const uint8_t* c = again + (((size_t)H - 1 - i / W) * W + i % W) * 4;
    const uint8_t* d = c - again + large_bytes;
    // (the chroma's last bit is the metadata's in the packets, whose identifiers go on from frame to frame)
    codes += c[0] != d[0] || c[1] != d[1] || ((c[2] ^ d[2]) & (i < big.packets * 3072L ? 0xEF : 0xFF));
  }
  RCHECK(drawn && !codes && !memcmp(back.l5_offsets, big.l5_offsets, sizeof(back.l5_offsets)),
         "the raster of 3840x2160 is as it was: %ld codes differ", codes);
  dvbridge_gl_packer_destroy(small);
  free(large_bytes);
  free(small_bytes);
  free(again);
#undef RCHECK
  return bad;
}
#endif

#if defined(GB_ORACLE) && defined(DVBRIDGE_RENDER_SMALLER)
// GB_INSHAPE=1: a film of native Dolby Vision moved into the shape of the user's screen (xbmc/windowing/ScreenShape.h),
// or made smaller for it. Moved, every pixel of it is the one that it was, code by code, in the transport of the composer,
// black is around it, and its metadata are the same, block by block, but for the active area of level 5, which goes with
// it. Made smaller, it goes out converted; only the filter that it is scaled with is another, and only then.
struct shape_drawn
{
  int source; // the transport
  char why[200];
  unsigned margins[4];
  int rows; // of its luma that were composed, where it was asked: those left out are 0
  struct ccm_oracle_result read;
};

static int RowsComposed(const struct dvbridge_renderer* r, int w, int h)
{
  unsigned planes[2] = {0, 0};
  float* buf = malloc((size_t)w * h * 16);
  int rows = -1;
  if (buf && dvbridge_render_source_planes(r, planes) && ReadFloatTexture(planes[0], w, h, buf))
  {
    rows = 0;
    for (int y = 0; y < h; ++y)
    {
      int some = 0;
      for (int x = 0; x < w && !some; ++x)
        some = buf[((size_t)y * w + x) * 4] > 0.0f;
      rows += some;
    }
  }
  free(buf);
  return rows;
}

static int ShapeDraw(struct dvbridge_renderer* r, struct dvbridge_gl_packer* packer, const struct pl_frame* frame,
                     const void* meta, size_t size, double pts, double elPts, struct dvbridge_geometry g, GLuint fbo,
                     pl_tex scanout, int direct, uint8_t* into, struct shape_drawn* out)
{
  memset(out, 0, sizeof(*out));
  Fill(fbo, direct ? 0.75f : 0.25f);
  // (twice, so that the refresh of the scene is in none of those that are compared)
  int ok = 1;
  for (int i = 0; ok && i < 2; ++i)
    ok = (direct ? dvbridge_render_packed(r, frame, meta, size, pts, elPts, g, scanout, true)
                 : dvbridge_render_rgb(r, frame, meta, size, pts, elPts, g) &&
                       dvbridge_render_pack(r, packer, fbo, W, H, true, DVBRIDGE_COVER_NONE)) &&
         ReadRgba8(fbo, into) && dvbridge_render_commit(r);
  const char* why = NULL;
  out->source = ok && dvbridge_render_source(r, &why);
  snprintf(out->why, sizeof out->why, "%s", why ? why : "-");
  if (!ok || !dvbridge_active_area(dvbridge_render_candidate(r), out->margins))
    return 0;
  struct ccm_oracle_opts o;
  ccm_oracle_defaults(&o);
  o.depth = 12;
  return ccm_oracle_read(into, &o, &out->read);
}

static void Codes(const uint8_t* bytes, int x, int y, int* luma, int* chroma)
{
  const uint8_t* b = bytes + ((size_t)(H - 1 - y) * W + x) * 4;
  *luma = b[1] << 4 | (b[2] & 15);
  *chroma = b[0] << 4 | b[2] >> 4;
}

// the pixels of a that are not those of b at -dx, -dy, or black where b has none, within the box x0, y0, x1, y1 of a
// and out of it; the last bit of the chroma is the metadata's where either has packets
static void ShapeDiffers(const uint8_t* a, const struct shape_drawn* sa, const uint8_t* b, const struct shape_drawn* sb,
                         int dx, int dy, const int box[4], long out[2])
{
  out[0] = out[1] = 0;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
    {
      const int fx = x - dx, fy = y - dy, in = x >= box[0] && x < box[2] && y >= box[1] && y < box[3];
      int l, c, wl = sa->read.black[0], wc = sa->read.black[1];
      Codes(a, x, y, &l, &c);
      int packets = y * W + x < sa->read.packets * 3072;
      if (in && fx >= 0 && fx < W && fy >= 0 && fy < H)
      {
        Codes(b, fx, fy, &wl, &wc);
        packets = packets || fy * W + fx < sb->read.packets * 3072;
      }
      out[!in] += l != wl || (packets ? c >> 1 != wc >> 1 : c != wc);
    }
}

// the metadata of two frames but for the number of the scene and the offsets of level 5. return the blocks compared, or -1
static int SameBlocks(const struct ccm_oracle_result* a, const struct ccm_oracle_result* b, int* unlike)
{
  *unlike = -1;
  if (a->length != b->length || a->blocks != b->blocks || memcmp(a->structure + 2, b->structure + 2, 69))
    return -1;
  int pos = 71;
  for (int i = 0; i < a->blocks; ++i)
  {
    const uint8_t *p = a->structure + pos, *q = b->structure + pos;
    const int n = 5 + (int)ccm_oracle_u32(p);
    if (memcmp(p, q, 5) || (p[4] != 5 && memcmp(p, q, (size_t)n)))
    {
      *unlike = p[4];
      return -1;
    }
    pos += n;
  }
  return a->blocks;
}

static int InShape(struct dvbridge_renderer* r, struct dvbridge_gl_packer* packer, const struct pl_frame* frame,
                   const void* meta, size_t size, double pts, double elPts, struct dvbridge_geometry g, GLuint fbo,
                   pl_tex scanout)
{
  int bad = 0;
#define SCHECK(cond, ...) \
  do \
  { \
    const int ok_ = (cond); \
    printf("%s: ", ok_ ? "ok" : "FAIL"); \
    printf(__VA_ARGS__); \
    printf("\n"); \
    bad += !ok_; \
  } while (0)
  uint8_t* was = malloc((size_t)W * H * 4);
  uint8_t* now = malloc((size_t)W * H * 4);
  uint8_t* other = malloc((size_t)W * H * 4);
  static struct shape_drawn a, b, c;
  if (!was || !now || !other)
    return 1;
  // (as large as GB_RECT has it, whole: a picture of 1920x1080 comes twice as large)
  float v[4];
  dvbridge_geometry_view(&g, v);
  const double by = g.width / (double)(v[2] - v[0]);
  const int own = by >= 1.0, cw = (int)lround(own ? g.source_width * by : g.source_width),
            ch = (int)lround(own ? g.source_height * by : g.source_height);
  const struct dvbridge_geometry comes = {g.source_width, g.source_height, (W - cw) / 2, (H - ch) / 2, cw, ch};
  const int dx = g.x - (int)lround((double)v[0] * by) - comes.x, dy = g.y - (int)lround((double)v[1] * by) - comes.y;
  if (own)
    SCHECK(dvbridge_render_own_size(comes) == (by == 1.0) && dvbridge_render_own_size(g) == (by == 1.0) &&
               dvbridge_render_direct_fits(r, g),
           "%.3g times its size, moved by %d,%d it can be drawn into its target", by, dx, dy);
  for (int direct = 0; own && direct < 2; ++direct)
  {
    const char* way = direct ? "drawn directly" : "composed and packed";
    SCHECK(ShapeDraw(r, packer, frame, meta, size, pts, elPts, comes, fbo, scanout, direct, was, &a) && a.source,
           "%s, as it comes: the composer's codes, read as the clause says (%s; %s)", way, a.why, a.read.why);
    if (!direct)
      a.rows = RowsComposed(r, g.source_width, g.source_height);
    // (the user's option does nothing to it)
    dvbridge_render_set_smaller(r, direct);
    SCHECK(ShapeDraw(r, packer, frame, meta, size, pts, elPts, g, fbo, scanout, direct, now, &b) && b.source,
           "%s, moved by %d,%d: the composer's codes, read as the clause says (%s; %s)", way, dx, dy, b.why, b.read.why);
    dvbridge_render_set_smaller(r, false);
    // (moved, it costs the GPU what it did: the rows of its bars are left out as before)
    if (!direct)
    {
      b.rows = RowsComposed(r, g.source_width, g.source_height);
      SCHECK(b.rows > 0 && b.rows <= a.rows, "%d of its %d rows are composed, for %d as it comes", b.rows, g.source_height,
             a.rows);
    }
    // where the film is now: its active area, moved, and no more than the part of the picture that is drawn
    const int at[4] = {(int)a.margins[0] + dx, (int)a.margins[2] + dy, W - (int)a.margins[1] + dx,
                       H - (int)a.margins[3] + dy};
    const int box[4] = {at[0] > g.x ? at[0] : g.x, at[1] > g.y ? at[1] : g.y,
                        at[2] < g.x + g.width ? at[2] : g.x + g.width, at[3] < g.y + g.height ? at[3] : g.y + g.height};
    const unsigned want[4] = {(unsigned)box[0], (unsigned)(W - box[2]), (unsigned)box[1], (unsigned)(H - box[3])};
    SCHECK(!memcmp(b.margins, want, sizeof want), "%s: its active area goes with it: %u %u %u %u, for %u %u %u %u", way,
           b.margins[0], b.margins[1], b.margins[2], b.margins[3], want[0], want[1], want[2], want[3]);
    SCHECK(b.read.l5 ? !memcmp(b.read.l5_offsets, want, sizeof want) : !(want[0] | want[1] | want[2] | want[3]),
           "%s: and so the display is told: %u %u %u %u", way, b.read.l5_offsets[0], b.read.l5_offsets[1],
           b.read.l5_offsets[2], b.read.l5_offsets[3]);
    long unlike[2];
    ShapeDiffers(now, &b, was, &a, dx, dy, box, unlike);
    SCHECK(!unlike[0] && box[2] > box[0] && box[3] > box[1],
           "%s: each of its %d pixels has the codes that it had: %ld differ", way, (box[2] - box[0]) * (box[3] - box[1]),
           unlike[0]);
    SCHECK(!unlike[1], "%s: all the rest is black: %ld pixels are not", way, unlike[1]);
    int level = 0;
    // (as many blocks as before: where level 5 comes with the film, it goes with it)
    const int blocks = SameBlocks(&a.read, &b.read, &level);
    SCHECK(blocks > 0, "%s: %d blocks of metadata, the same but for the active area (level %d, %d and %d bytes)", way, blocks,
           level, a.read.length, b.read.length);
  }
  if (!own)
  {
    SCHECK(ShapeDraw(r, packer, frame, meta, size, pts, elPts, g, fbo, scanout, 0, was, &a) && !a.source,
           "smaller, %dx%d: it goes out converted (%s; %s)", g.width, g.height, a.why, a.read.why);
    dvbridge_render_set_smaller(r, true);
    SCHECK(ShapeDraw(r, packer, frame, meta, size, pts, elPts, g, fbo, scanout, 0, now, &b) && !b.source,
           "... and as the user asked for it, too (%s; %s)", b.why, b.read.why);
    dvbridge_render_set_smaller(r, false);
    SCHECK(ShapeDraw(r, packer, frame, meta, size, pts, elPts, g, fbo, scanout, 0, other, &c) && !c.source,
           "... and as before again (%s; %s)", c.why, c.read.why);
    const int all[4] = {0, 0, W, H};
    long unlike[2], back[2];
    ShapeDiffers(now, &b, was, &a, 0, 0, all, unlike);
    ShapeDiffers(other, &c, was, &a, 0, 0, all, back);
    SCHECK(unlike[0] > 1000, "another filter makes it smaller where the user asks: %ld pixels differ", unlike[0]);
    SCHECK(!back[0], "and only then: %ld pixels differ after it", back[0]);
    int level = 0;
    const int blocks = SameBlocks(&a.read, &b.read, &level);
    SCHECK(blocks > 0 && !memcmp(a.read.l5_offsets, b.read.l5_offsets, sizeof(a.read.l5_offsets)),
           "%d blocks of metadata, the same with either (level %d)", blocks, level);
    // the metadata of the film as it comes, but for the active area, which is where it is now
    SCHECK(ShapeDraw(r, packer, frame, meta, size, pts, elPts, comes, fbo, scanout, 0, other, &c) && c.source,
           "as it comes: the composer's codes (%s; %s)", c.why, c.read.why);
    unsigned want[4];
    const double sx = (double)g.width / g.source_width, sy = (double)g.height / g.source_height;
    const double edge[4] = {g.x + c.margins[0] * sx, W - (g.x + (W - (double)c.margins[1]) * sx), g.y + c.margins[2] * sy,
                            H - (g.y + (H - (double)c.margins[3]) * sy)};
    int near = 1;
    for (int i = 0; i < 4; ++i)
    {
      want[i] = (unsigned)lround(edge[i]);
      near = near && abs((int)want[i] - (int)a.read.l5_offsets[i]) <= 1;
    }
    SCHECK(near, "the display is told where it is: %u %u %u %u, for %u %u %u %u", a.read.l5_offsets[0],
           a.read.l5_offsets[1], a.read.l5_offsets[2], a.read.l5_offsets[3], want[0], want[1], want[2], want[3]);
    // (the header describes the codes of each transport, so only the blocks are compared)
    static struct ccm_oracle_result blank;
    blank = a.read;
    memcpy(blank.structure, c.read.structure, 71);
    const int same = SameBlocks(&c.read, &blank, &level);
    printf("blocks: %d as it comes, %d smaller%s%d\n", c.read.blocks, a.read.blocks, same > 0 ? ", the same " : ", unlike in level ",
           same > 0 ? same : level);
  }
  free(was);
  free(now);
  free(other);
#undef SCHECK
  return bad;
}
#endif

static int Ints(const char* name, int* out, int n)
{
  const char* v = getenv(name);
  if (!v || !*v)
    return 0;
  return sscanf(v, "%d,%d,%d,%d", &out[0], &out[1], &out[2], &out[3]) == n;
}

static int Floats(const char* name, float* out)
{
  const char* v = getenv(name);
  return v && *v && sscanf(v, "%f,%f,%f,%f", &out[0], &out[1], &out[2], &out[3]) == 4;
}

int main(int argc, char** argv)
{
  if (argc != 4)
    return 2;
  const char* dir = argv[1];
  const char* tag = argv[2];
  const char* spec = argv[3];
  const int step = envi("GB_STEP", 1);

  EGLDisplay dpy = EGL_NO_DISPLAY;
  PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  if (get)
    dpy = get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, nc = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 1;
  EGLConfig cfg = NULL;
  EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8,
                      EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &nc) || !nc)
    return 1;
  EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;

  pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  pl_opengl gl = pl_opengl_create(log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                        .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!gl)
    return 1;
  struct dvbridge_renderer* renderer = dvbridge_renderer_create(gl->gpu, log);
  struct dvbridge_gl_packer* packer = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  if (!renderer || !packer)
    return 1;
  dvbridge_render_use_ccm_composer(renderer, envi("GB_CCM", 1) != 0);
  dvbridge_render_use_source_transport(renderer, envi("GB_SOURCE", 1) != 0);

  GLuint color = 0, fbo = 0;
  glGenTextures(1, &color);
  glBindTexture(GL_TEXTURE_2D, color);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
  glBindTexture(GL_TEXTURE_2D, 0);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
  const int complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  pl_tex scanout = pl_opengl_wrap(gl->gpu, pl_opengl_wrap_params(.texture = color, .target = GL_TEXTURE_2D,
                                                                 .iformat = GL_RGBA8, .width = W, .height = H));
  uint8_t* bytes = malloc((size_t)W * H * 4);
  if (!complete || !scanout || !bytes)
    return 1;

  struct fid_picture p;
  const int fid = !strncmp(spec, "fid:", 4);
  if (fid ? !fid_load(spec + 4, &p) : !LoadRaw(spec + 4, &p))
  {
    printf("FAIL: the picture %s not loaded\n", spec);
    return 1;
  }
  struct fid_gl_layer bl = {0}, el = {0};
  const int noel = !fid || envi("GB_NOEL", 0);
  if (!fid_upload(&bl, p.bl, p.bl_loc, step) || (!noel && !fid_upload(&el, p.el, p.el_loc, step)))
  {
    printf("FAIL: not uploaded\n");
    return 1;
  }
  struct dvbridge_gl_plane bp[3] = {{bl.tex[0], bl.w, bl.h}, {bl.tex[1], (bl.w + 1) / 2, (bl.h + 1) / 2}, {0, 0, 0}};
  struct dvbridge_gl_plane ep[3] = {{el.tex[0], el.w, el.h}, {el.tex[1], (el.w + 1) / 2, (el.h + 1) / 2}, {0, 0, 0}};
  struct dvbridge_gl_frame b = {0}, e = {0};
  if (!dvbridge_gl_frame_import(&b, gl->gpu, DVBRIDGE_P010, bl.w, bl.h, bp, (enum AVChromaLocation)bl.loc) ||
      (!noel && !dvbridge_gl_frame_import(&e, gl->gpu, DVBRIDGE_P010, el.w, el.h, ep, (enum AVChromaLocation)el.loc)))
  {
    printf("FAIL: not imported\n");
    return 1;
  }
  b.frame.enhancement_layer = noel ? NULL : &e.frame;
  const double pts = p.bl_pts / 1000.0, elPts = noel ? NAN : pts;
  int rect[4] = {0, 0, W, H};
  if (envi("GB_NATIVE", 0))
    rect[2] = bl.w, rect[3] = bl.h;
  Ints("GB_RECT", rect, 4);
  struct dvbridge_geometry geometry = {bl.w, bl.h, rect[0], rect[1], rect[2], rect[3]};
#ifdef DVBRIDGE_GEOMETRY_VIEW
  float view[4] = {0, 0, (float)bl.w, (float)bl.h};
  if (Floats("GB_VIEW", view))
  {
    geometry.view[0] = view[0];
    geometry.view[1] = view[1];
    geometry.view[2] = view[2];
    geometry.view[3] = view[3];
  }
#endif
  const AVDOVIMetadata* meta = p.meta;
#if defined(GB_ORACLE) && defined(DVBRIDGE_GL_PACKER_1080)
  if (envi("GB_RASTER", 2160) == 1080)
  {
    const int bad = Raster1080(renderer, packer, &b.frame, meta, p.meta_size, pts, elPts, geometry, fbo);
    printf("%s %s: %d failed\n", bad ? "RASTER1080-FAILED" : "RASTER1080-OK", tag, bad);
    fflush(stdout);
    _Exit(bad ? 1 : 0);
  }
#endif
#if defined(GB_ORACLE) && defined(DVBRIDGE_RENDER_SMALLER)
  if (envi("GB_INSHAPE", 0))
  {
    const int bad = InShape(renderer, packer, &b.frame, meta, p.meta_size, pts, elPts, geometry, fbo, scanout);
    printf("%s %s: %d failed\n", bad ? "INSHAPE-FAILED" : "INSHAPE-OK", tag, bad);
    fflush(stdout);
    _Exit(bad ? 1 : 0);
  }
#endif
  char text[4096];
  int n = 0;
  n += snprintf(text + n, sizeof text - n, "picture %s step %d: %dx%d at %d,%d %dx%d of the raster\n", spec, step,
                bl.w, bl.h, rect[0], rect[1], rect[2], rect[3]);
  const AVDOVIColorMetadata* c = av_dovi_get_color(meta);
  n += snprintf(text + n, sizeof text - n, "ycc_to_rgb");
  for (int i = 0; i < 9; ++i)
    n += snprintf(text + n, sizeof text - n, " %d/%d", c->ycc_to_rgb_matrix[i].num, c->ycc_to_rgb_matrix[i].den);
  n += snprintf(text + n, sizeof text - n, "\nycc_offset");
  for (int i = 0; i < 3; ++i)
    n += snprintf(text + n, sizeof text - n, " %u/%u", c->ycc_to_rgb_offset[i].num, c->ycc_to_rgb_offset[i].den);
  n += snprintf(text + n, sizeof text - n, "\nrgb_to_lms");
  for (int i = 0; i < 9; ++i)
    n += snprintf(text + n, sizeof text - n, " %d/%d", c->rgb_to_lms_matrix[i].num, c->rgb_to_lms_matrix[i].den);
  n += snprintf(text + n, sizeof text - n, "\nsignal_color_space %d\nchroma_location %d\n", c->signal_color_space, bl.loc);

  // the composed way (and with the source transport the composed planes), then the direct way
  Fill(fbo, 0.5f);
  const int rgb = dvbridge_render_rgb(renderer, &b.frame, meta, p.meta_size, pts, elPts, geometry);
  const char* why = NULL;
  const int source = rgb && dvbridge_render_source(renderer, &why);
  unsigned margins[4] = {0}, count = 0;
  if (rgb)
  {
    const struct dvbridge_candidate* cand = dvbridge_render_candidate(renderer);
    dvbridge_packets(cand, &count);
    dvbridge_active_area(cand, margins);
  }
  const int cw = (bl.w + 1) / 2, ch = (bl.h + 1) / 2;
  uint16_t* cpl[3] = {NULL, NULL, NULL}; // the composed planes, kept for GB_CHECK
  if (source)
  {
    unsigned planes[2] = {0, 0};
    if (dvbridge_render_source_planes(renderer, planes))
    {
      float* buf = malloc((size_t)bl.w * bl.h * 16);
      cpl[0] = malloc((size_t)bl.w * bl.h * 2);
      cpl[1] = malloc((size_t)cw * ch * 2);
      cpl[2] = malloc((size_t)cw * ch * 2);
      long off = 0;
      if (ReadFloatTexture(planes[0], bl.w, bl.h, buf))
      {
        for (size_t i = 0; i < (size_t)bl.w * bl.h; ++i)
        {
          const double hv = buf[i * 4] * 4096.0;
          const long r = lround(hv);
          off += fabs(hv - r) > 1e-3;
          cpl[0][i] = (uint16_t)(r < 0 ? 0 : r > 65535 ? 65535 : r);
        }
        WriteFile(dir, tag, "ccm_y.u16", cpl[0], (size_t)bl.w * bl.h * 2);
      }
      if (ReadFloatTexture(planes[1], cw, ch, buf))
        for (int k = 0; k < 2; ++k)
        {
          for (size_t i = 0; i < (size_t)cw * ch; ++i)
          {
            const double hv = buf[i * 4 + k] * 4096.0;
            const long r = lround(hv);
            off += fabs(hv - r) > 1e-3;
            cpl[1 + k][i] = (uint16_t)(r < 0 ? 0 : r > 65535 ? 65535 : r);
          }
          WriteFile(dir, tag, k ? "ccm_cr.u16" : "ccm_cb.u16", cpl[1 + k], (size_t)cw * ch * 2);
        }
      n += snprintf(text + n, sizeof text - n, "composed planes written; samples not on a whole code %ld\n", off);
      free(buf);
    }
  }
  uint8_t* composedBytes = malloc((size_t)W * H * 4);
  int composedOk = 0;
  if (rgb)
  {
    Fill(fbo, 0.25f);
    if (dvbridge_render_pack(renderer, packer, fbo, W, H, true, DVBRIDGE_COVER_NONE) && ReadRgba8(fbo, composedBytes))
      composedOk = WriteFile(dir, tag, "composed.rgba", composedBytes, (size_t)W * H * 4);
    else
      ++g_failures, n += snprintf(text + n, sizeof text - n, "FAIL: the composed way not packed\n");
  }
  else
    ++g_failures, n += snprintf(text + n, sizeof text - n, "FAIL: dvbridge_render_rgb() failed\n");
  Fill(fbo, 0.75f);
  const int direct = dvbridge_render_packed(renderer, &b.frame, meta, p.meta_size, pts, elPts, geometry, scanout, true) &&
                     ReadRgba8(fbo, bytes);
  const char* dwhy = NULL;
  const int dsource = direct && dvbridge_render_source(renderer, &dwhy);
  if (direct)
    WriteFile(dir, tag, "direct.rgba", bytes, (size_t)W * H * 4);
  else
    ++g_failures, n += snprintf(text + n, sizeof text - n, "FAIL: the direct way not drawn\n");
  // GB_REPEAT=N: the direct way drawn N more times, each waited for (glFinish), its wall time (on a software
  // GL: the CPU's time to emulate the GPU, comparable only between runs on the same machine and load)
  const int repeat = envi("GB_REPEAT", 0);
  if (direct && repeat > 0)
  {
    double sum = 0, least = 1e30;
    for (int i = 0; i < repeat; ++i)
    {
      struct timespec t0, t1;
      glFinish();
      clock_gettime(CLOCK_MONOTONIC, &t0);
      const int ok = dvbridge_render_packed(renderer, &b.frame, meta, p.meta_size, pts, elPts, geometry, scanout, true);
      glFinish();
      clock_gettime(CLOCK_MONOTONIC, &t1);
      const double ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
      if (!ok)
        ++g_failures;
      sum += ms;
      if (ms < least)
        least = ms;
    }
    n += snprintf(text + n, sizeof text - n, "time of the direct way: %d draws, mean %.1f ms, least %.1f ms\n", repeat,
                  sum / repeat, least);
  }
#ifdef GB_ORACLE
  // every transport through the independent reader of CCM 001 (ccm001_oracle.h)
  for (int k = 0; k < 2; ++k)
  {
    const uint8_t* tb = k ? composedBytes : bytes;
    if (!(k ? composedOk : direct))
      continue;
    struct ccm_oracle_opts o;
    ccm_oracle_defaults(&o);
    o.depth = 12;
    static struct ccm_oracle_result res;
    const int ok = ccm_oracle_read(tb, &o, &res);
    char line[512];
    ccm_oracle_describe(&res, line, sizeof line);
    n += snprintf(text + n, sizeof text - n, "%s: the CCM 001 reader: %s: %s\n", k ? "composed" : "direct",
                  ok ? "as the clause says" : "FAIL", line);
    if (!ok)
      ++g_failures;
  }
#endif
  float wv[4] = {0, 0, (float)bl.w, (float)bl.h};
  const int viewed = Floats("GB_VIEW", wv) && (wv[0] != 0 || wv[1] != 0 || wv[2] != bl.w || wv[3] != bl.h);
  const int isScaled = rect[2] != bl.w || rect[3] != bl.h || viewed;
#ifdef DVBRIDGE_SOURCE_ENTRY
  if (envi("GB_CHECK", 0) && isScaled)
  {
    // (the view asked for, also where the bridge under test has none: then it must fail)
    float v[4] = {0, 0, (float)bl.w, (float)bl.h};
    Floats("GB_VIEW", v);
    if (!source || !dsource || !cpl[0] || !cpl[1] || !cpl[2] || !composedOk)
    {
      ++g_failures;
      n += snprintf(text + n, sizeof text - n, "FAIL: GB_CHECK: the scaled picture did not go out in the source transport "
                    "(composed %d, direct %d)\n", source, dsource);
    }
    else
    {
      char line[512];
      const long d1 = ScaleCheck("direct", bytes, cpl[0], cpl[1], cpl[2], bl.w, bl.h, v, rect[0], rect[1], rect[2],
                                 rect[3], bl.loc, margins, count, line, sizeof line);
      n += snprintf(text + n, sizeof text - n, "%s", line);
      const long d2 = ScaleCheck("composed", composedBytes, cpl[0], cpl[1], cpl[2], bl.w, bl.h, v, rect[0], rect[1],
                                 rect[2], rect[3], bl.loc, margins, count, line, sizeof line);
      n += snprintf(text + n, sizeof text - n, "%s", line);
      if (d1 || d2)
        ++g_failures, n += snprintf(text + n, sizeof text - n, "FAIL: GB_CHECK: the transport is not the reference\n");
      else
        n += snprintf(text + n, sizeof text - n, "ok: GB_CHECK: both transports are the CPU reference, code by code\n");
    }
  }
#else
  (void)isScaled;
#endif
  free(composedBytes);
  for (int i = 0; i < 3; ++i)
    free(cpl[i]);
  n += snprintf(text + n, sizeof text - n,
                "composed: source transport %d (%s); direct %d: source transport %d (%s); packets %u; margins %u %u %u %u\n",
                source, why ? why : "-", direct, dsource, dwhy ? dwhy : "-", count, margins[0], margins[1], margins[2],
                margins[3]);
  printf("%s", text);
  WriteFile(dir, tag, "info.txt", text, strlen(text));
  printf("%s %s\n", g_failures ? "GEOMBENCH-FAILED" : "GEOMBENCH-OK", tag);
  fflush(stdout);
  _Exit(g_failures ? 1 : 0);
}
