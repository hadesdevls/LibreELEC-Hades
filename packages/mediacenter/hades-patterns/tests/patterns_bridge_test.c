// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY: the Dolby Vision test patterns (packages/mediacenter/hades-patterns) through Kodi's Dolby
// Vision bridge (tools/dvbridge), on a software OpenGL ES (zink on lavapipe), as tools/regress/dvbridge/src/
// measured_oracle.c draws a picture: every pattern of hades-patterns-dv81.mkv decoded by FFmpeg with its RPU
// (AV_FRAME_DATA_DOVI_METADATA), uploaded as P010 with the chroma siting of the decoded picture (as Kodi imports
// it), drawn by the bridge with that RPU, packed in the transport of certified source devices (ETSI GS CCM 001) and
// read back:
//   P1 the transport carries the level 1 of the pattern's RPU, its CRCs right, and the scene refresh;
//   P2 the picture sent is the pattern, code for code: every luma sample of the rows from 16 on is its code x 4 (12
//      bits) and every chroma sample of the even rows its code x 4, wherever the pattern is flat around it (5x5 luma,
//      chroma 6 samples up and down and 1 to each side: the chroma of 4:2:0 is filtered across an edge); and the count of those compared;
//   P3 the transport, read by the CCM 001 reader (ccm001_oracle_check.h), reads as ETSI says it is sent.
// MUTATE=1: what is expected is one code more (luma) for one pattern: P2 must fail.
// usage: patterns_bridge_test <hades-patterns-dv81.mkv> <pictures>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/mem.h>
#include <libplacebo/opengl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_frame.h"
#include "dvbridge_gl_pack.h"
#include "dvbridge_placebo.h"
#include "dvbridge_render.h"

#include "pack_sources.h"

#define W 3840
#define H 2160

static int g_failures;
static long g_messages;
static void Check(int ok, const char* what)
{
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}

#include "ccm001_oracle_check.h" // the CCM 001 reader

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN)
  {
    ++g_messages;
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
  }
}

static GLuint FramebufferOf(GLuint texture)
{
  GLuint fb = 0;
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  const int complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (!complete)
  {
    glDeleteFramebuffers(1, &fb);
    return 0;
  }
  return fb;
}

struct layer
{
  GLuint tex[2];
  int w, h;
  struct dvbridge_gl_plane planes[3];
};

// yuv420p10le to P010 (as measured_oracle.c)
static int Upload(struct layer* l, const AVFrame* f)
{
  if (f->format != AV_PIX_FMT_YUV420P10LE)
    return 0;
  const int w = f->width, h = f->height, cw = (w + 1) / 2, ch = (h + 1) / 2;
  uint16_t* y = malloc((size_t)w * h * 2);
  uint16_t* c = malloc((size_t)cw * ch * 4);
  if (!y || !c)
    return 0;
  for (int r = 0; r < h; ++r)
  {
    const uint16_t* s = (const uint16_t*)(f->data[0] + (ptrdiff_t)r * f->linesize[0]);
    for (int x = 0; x < w; ++x)
      y[(size_t)r * w + x] = (uint16_t)(s[x] << 6);
  }
  for (int r = 0; r < ch; ++r)
  {
    const uint16_t* u = (const uint16_t*)(f->data[1] + (ptrdiff_t)r * f->linesize[1]);
    const uint16_t* v = (const uint16_t*)(f->data[2] + (ptrdiff_t)r * f->linesize[2]);
    for (int x = 0; x < cw; ++x)
    {
      c[((size_t)r * cw + x) * 2] = (uint16_t)(u[x] << 6);
      c[((size_t)r * cw + x) * 2 + 1] = (uint16_t)(v[x] << 6);
    }
  }
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  if (!l->tex[0])
    glGenTextures(2, l->tex);
  glBindTexture(GL_TEXTURE_2D, l->tex[0]);
  glTexImage2D(GL_TEXTURE_2D, 0, 0x822A /* R16 */, w, h, 0, GL_RED, GL_UNSIGNED_SHORT, y);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glBindTexture(GL_TEXTURE_2D, l->tex[1]);
  glTexImage2D(GL_TEXTURE_2D, 0, 0x822C /* RG16 */, cw, ch, 0, GL_RG, GL_UNSIGNED_SHORT, c);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glBindTexture(GL_TEXTURE_2D, 0);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  free(y);
  free(c);
  l->w = w;
  l->h = h;
  l->planes[0] = (struct dvbridge_gl_plane){l->tex[0], w, h};
  l->planes[1] = (struct dvbridge_gl_plane){l->tex[1], cw, ch};
  l->planes[2] = (struct dvbridge_gl_plane){0, 0, 0};
  return glGetError() == GL_NO_ERROR;
}

static uint32_t Crc(const uint8_t* p, size_t n)
{
  uint32_t c = 0xffffffff;
  for (size_t j = 0; j < n; j++)
  {
    c ^= (uint32_t)p[j] << 24;
    for (int i = 0; i < 8; i++)
      c = (c << 1) ^ ((c >> 31) ? 0x04c11db7u : 0);
  }
  return c;
}

// the level 1 block and the scene refresh that a transport's bytes carry (as measured_oracle.c reads them); 0: a CRC
// is wrong or there is no level 1 block
static int Transport(const uint8_t* bytes, unsigned l1[3], unsigned* refresh)
{
  uint8_t packet[16][128];
  unsigned count = 0;
  for (unsigned k = 0; k < 16; ++k)
  {
    memset(packet[k], 0, 128);
    for (unsigned b = 0; b < 1024; ++b)
    {
      const size_t index = (size_t)k * 3072 + b;
      const int x = (int)(index % W), y = (int)(index / W);
      const uint8_t* o = bytes + ((size_t)(H - 1 - y) * W + x) * 4;
      const unsigned Y = o[1] << 4 | (o[2] & 15), C = o[0] << 4 | o[2] >> 4;
      packet[k][b / 8] |= (uint8_t)(((C & 1) ^ (unsigned)__builtin_parity(C >> 1) ^ (unsigned)__builtin_parity(Y))
                                    << (7 - b % 8));
    }
    if (Crc(packet[k], 128))
      return 0;
    count = k + 1;
    const unsigned type = packet[k][0] >> 6;
    if (type == 0 || type == 3)
      break;
  }
  uint8_t payload[2048];
  const int size = packet[0][3] << 8 | packet[0][4];
  int n = 0;
  for (unsigned i = 0; i < count && n < size; ++i)
  {
    const int start = i ? 3 : 5, room = i ? 121 : 119;
    for (int j = 0; j < room && n < size; ++j)
      payload[n++] = packet[i][start + j];
  }
  if (n != size || size < 71)
    return 0;
  *refresh = payload[1];
  int pos = 71, found = 0;
  for (unsigned i = 0; i < payload[70] && pos + 5 <= size; ++i)
  {
    const unsigned length = (unsigned)payload[pos] << 24 | (unsigned)payload[pos + 1] << 16 |
                            (unsigned)payload[pos + 2] << 8 | payload[pos + 3];
    const unsigned level = payload[pos + 4];
    pos += 5;
    if (pos + (int)length > size)
      return 0;
    if (level == 1 && length == 6)
    {
      for (int j = 0; j < 3; ++j)
        l1[j] = (unsigned)payload[pos + 2 * j] << 8 | payload[pos + 2 * j + 1];
      found = 1;
    }
    pos += (int)length;
  }
  return found;
}

struct gl
{
  pl_opengl gl;
  pl_log log;
  struct dvbridge_renderer* renderer;
  struct dvbridge_gl_packer* packer;
  GLuint fbo, color;
  uint8_t* bytes;
};

static double g_pts;

// one frame, the composed way: rendered with the RPU, packed, read back, committed (as measured_oracle.c)
static int Frame(struct gl* g, struct layer* bl, const AVDOVIMetadata* meta, size_t bytes, enum AVChromaLocation loc)
{
  struct dvbridge_gl_frame b = {0};
  if (!dvbridge_gl_frame_import(&b, g->gl->gpu, DVBRIDGE_P010, bl->w, bl->h, bl->planes, loc))
    return 0;
  g_pts += 41708.0;
  const struct dvbridge_geometry full = {W, H, 0, 0, W, H};
  int ok = dvbridge_render_rgb(g->renderer, &b.frame, meta, bytes, g_pts, NAN, full);
  ok = ok && dvbridge_render_source(g->renderer, NULL);
  ok = ok && dvbridge_render_pack(g->renderer, g->packer, g->fbo, W, H, true, DVBRIDGE_COVER_MEASURE);
  if (ok)
  {
    glBindFramebuffer(GL_FRAMEBUFFER, g->fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, g->bytes);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    ok = glGetError() == GL_NO_ERROR;
  }
  if (ok)
    OracleTransport(g->bytes, "frame", "composed");
  ok = ok && dvbridge_render_commit(g->renderer);
  dvbridge_gl_frame_release(&b);
  return ok;
}

static int Px(const AVFrame* f, int plane, int x, int y)
{
  return ((const uint16_t*)(f->data[plane] + (ptrdiff_t)y * f->linesize[plane]))[x];
}

// the reach of the bridge's chroma reconstruction, in chroma samples: across rows CRY (CHROMA_REACH_ROWS, 6 by
// default) and along a row CRX (CHROMA_REACH, 1). Measured with this test: the chroma of 4:2:0 made 4:2:2 changes the
// samples up to 5 chroma rows (10 rows of the picture) from a horizontal edge between two colours, and none beside a
// vertical one (4:2:2 keeps the columns of 4:2:0)
static int CR = 1, CRY = 6;

// flat: the luma of the 5x5 around (x, y) and the chroma of the (2 CR + 1)^2 around its sample all the same
static int Flat(const AVFrame* f, int x, int y)
{
  if (x < 2 || y < 2 || x >= W - 2 || y >= H - 2)
    return 0;
  const int v = Px(f, 0, x, y);
  for (int dy = -2; dy <= 2; ++dy)
    for (int dx = -2; dx <= 2; ++dx)
      if (Px(f, 0, x + dx, y + dy) != v)
        return 0;
  const int cx = x / 2, cy = y / 2;
  if (cx < CR || cy < CRY || cx >= W / 2 - CR || cy >= H / 2 - CRY)
    return 0;
  for (int p = 1; p <= 2; ++p)
  {
    const int c = Px(f, p, cx, cy);
    for (int dy = -CRY; dy <= CRY; ++dy)
      for (int dx = -CR; dx <= CR; ++dx)
        if (Px(f, p, cx + dx, cy + dy) != c)
          return 0;
  }
  return 1;
}

int main(int argc, char** argv)
{
  if (argc < 3)
    return 2;
  const int wanted = atoi(argv[2]);
  const int mutate = getenv("MUTATE") && !strcmp(getenv("MUTATE"), "1");
  if (getenv("CHROMA_REACH"))
    CR = atoi(getenv("CHROMA_REACH"));
  if (getenv("CHROMA_REACH_ROWS"))
    CRY = atoi(getenv("CHROMA_REACH_ROWS"));
  av_log_set_level(AV_LOG_ERROR);
  EGLDisplay dpy = EGL_NO_DISPLAY;
  PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  if (get)
    dpy = get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL);
  EGLint major, minor, n = 0;
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API))
    return 1;
  EGLConfig cfg = NULL;
  EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8,
                      EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  if (!eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n)
    return 1;
  EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx))
    return 1;
  printf("renderer: %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
  struct gl g = {0};
  g.log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = Log, .log_level = PL_LOG_WARN));
  g.gl = pl_opengl_create(g.log, pl_opengl_params(.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress,
                                                 .egl_display = dpy, .egl_context = ctx, .allow_software = true));
  if (!g.gl)
    return 1;
  g.renderer = dvbridge_renderer_create(g.gl->gpu, g.log);
  g.packer = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  glGenTextures(1, &g.color);
  glBindTexture(GL_TEXTURE_2D, g.color);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
  glBindTexture(GL_TEXTURE_2D, 0);
  g.fbo = FramebufferOf(g.color);
  g.bytes = malloc((size_t)W * H * 4);
  if (!g.renderer || !g.packer || !g.fbo || !g.bytes)
    return 1;
  dvbridge_render_use_source_transport(g.renderer, true);

  AVFormatContext* fc = NULL;
  if (avformat_open_input(&fc, argv[1], NULL, NULL) < 0 || avformat_find_stream_info(fc, NULL) < 0)
    return 1;
  const int vs = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
  const AVCodec* codec = avcodec_find_decoder(fc->streams[vs]->codecpar->codec_id);
  AVCodecContext* dec = avcodec_alloc_context3(codec);
  avcodec_parameters_to_context(dec, fc->streams[vs]->codecpar);
  if (avcodec_open2(dec, codec, NULL) < 0)
    return 1;
  AVPacket* pkt = av_packet_alloc();
  AVFrame* f = av_frame_alloc();
  struct layer bl = {0};
  int decoded = 0, drawn = 0, l1_right = 0, refresh_right = 0, eof = 0;
  long luma[3] = {0}, chroma[3] = {0};
  while (decoded < wanted && !eof)
  {
    if (av_read_frame(fc, pkt) < 0)
    {
      avcodec_send_packet(dec, NULL);
      eof = 1;
    }
    else if (pkt->stream_index == vs)
      avcodec_send_packet(dec, pkt);
    av_packet_unref(pkt);
    while (decoded < wanted && avcodec_receive_frame(dec, f) == 0)
    {
      const int index = decoded++;
      const AVFrameSideData* sd = av_frame_get_side_data(f, AV_FRAME_DATA_DOVI_METADATA);
      if (!sd || !Upload(&bl, f))
      {
        printf("picture %d: no RPU or no upload\n", index);
        av_frame_unref(f);
        continue;
      }
      const AVDOVIMetadata* m = (const AVDOVIMetadata*)sd->data;
      unsigned want1[3] = {0, 0, 0};
      for (int i = 0; i < m->num_ext_blocks; ++i)
        if (av_dovi_get_ext(m, i)->level == 1)
        {
          want1[0] = av_dovi_get_ext(m, i)->l1.min_pq;
          want1[1] = av_dovi_get_ext(m, i)->l1.max_pq;
          want1[2] = av_dovi_get_ext(m, i)->l1.avg_pq;
        }
      const int ok = Frame(&g, &bl, m, sd->size, f->chroma_location);
      unsigned got1[3] = {0}, refresh = 9;
      const int carried = ok && Transport(g.bytes, got1, &refresh);
      drawn += ok;
      l1_right += carried && got1[0] == want1[0] && got1[1] == want1[1] && got1[2] == want1[2];
      refresh_right += carried && refresh == av_dovi_get_color(m)->scene_refresh_flag;
      long pl[3] = {0}, pc[3] = {0};
      int sy = -1, sx = -1, sgot = 0, swant = 0;
      int cy0 = -1, cx0 = -1, cgot = 0, cwant = 0, cxmin = W, cxmax = -1, cymin = H, cymax = -1;
      for (int y = 16; ok && y < H; ++y)
        for (int x = 0; x < W; ++x)
        {
          if (!Flat(f, x, y))
            continue;
          const uint8_t* o = g.bytes + ((size_t)(H - 1 - y) * W + x) * 4;
          const int Y = o[1] << 4 | (o[2] & 15), C = o[0] << 4 | o[2] >> 4;
          const int wantY = 4 * (Px(f, 0, x, y) + (mutate && index == 7));
          const int d = abs(Y - wantY);
          pl[d == 0 ? 0 : d == 1 ? 1 : 2]++;
          if (d && sy < 0)
          {
            sy = y;
            sx = x;
            sgot = Y;
            swant = wantY;
          }
          if (!(y & 1))
          {
            const int wantC = 4 * Px(f, (x & 1) ? 2 : 1, x / 2, y / 2);
            const int dc = abs(C - wantC);
            pc[dc == 0 ? 0 : dc == 1 ? 1 : 2]++;
            if (dc)
            {
              if (cy0 < 0)
              {
                cx0 = x;
                cy0 = y;
                cgot = C;
                cwant = wantC;
              }
              cxmin = x < cxmin ? x : cxmin;
              cxmax = x > cxmax ? x : cxmax;
              cymin = y < cymin ? y : cymin;
              cymax = y > cymax ? y : cymax;
            }
          }
        }
      for (int i = 0; i < 3; ++i)
      {
        luma[i] += pl[i];
        chroma[i] += pc[i];
      }
      printf("picture %d: %s, chroma siting %d, level 1 %u/%u/%u carried %u/%u/%u, refresh %u, luma %ld equal %ld off, "
             "chroma %ld equal %ld off", index, ok ? "drawn" : "NOT DRAWN", (int)f->chroma_location, want1[0], want1[1],
             want1[2], got1[0], got1[1], got1[2], refresh, pl[0], pl[1] + pl[2], pc[0], pc[1] + pc[2]);
      if (sy >= 0)
        printf(" (first off at %d,%d: %d, %d wanted)", sx, sy, sgot, swant);
      if (cy0 >= 0)
        printf(" (chroma: first off at %d,%d: %d, %d wanted; off within x %d..%d, y %d..%d)", cx0, cy0, cgot, cwant,
               cxmin, cxmax, cymin, cymax);
      printf("\n");
      fflush(stdout);
      av_frame_unref(f);
    }
  }
  printf("P1: %d pictures decoded, %d drawn, level 1 as the RPU in %d, the scene refresh as the RPU in %d\n", decoded,
         drawn, l1_right, refresh_right);
  printf("P2: luma %ld equal, %ld off by 1, %ld more; chroma %ld equal, %ld off by 1, %ld more\n", luma[0], luma[1],
         luma[2], chroma[0], chroma[1], chroma[2]);
  Check(decoded == wanted && drawn == wanted && l1_right == drawn && refresh_right == drawn,
        "P1: every pattern drawn as Dolby Vision, the level 1 and the scene refresh of its RPU in the transport");
  Check(luma[0] > 0 && luma[1] + luma[2] == 0 && chroma[0] > 0 && chroma[1] + chroma[2] == 0,
        "P2: every flat sample of every pattern sent as its code x 4");
  OracleSummary();
  printf("libplacebo: %ld warnings and errors\n", g_messages);
  printf("%s\n", g_failures ? "FAILED" : "ALL PASSED");
  fflush(stdout);
  _Exit(g_failures != 0);
}
