// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): frames of profile 5 (IPT-PQ-c2),
// profile 7 FEL and profile 8.1 pictures with Kodi's GUI composited over them as Kodi composites it with native
// Dolby Vision (CompositeGui(): the shaders of the tree, its blend factors and projection), drawn the composed way
// of the source transport (the default) with the picture made where the GUI reaches (dvbridge_render_set_drawn())
// and packed with what is drawn over the bars measured, as Kodi draws a frame with GUI elements.
//
//   bytes: for every picture, GUI drawing and GUI size, a hash of the packed bytes of the frame and its level 5
//          block (compared outside between two trees of the bridge: the same bytes, or not);
//   time:  the time of a frame without GUI elements drawn directly, and of one with each GUI drawing: the render
//          with the picture, the GUI's composite and the packing, each waited for (glFinish), medians of 9.
//
// The profile 5 pictures are those of the p5sdr test (pictures of the profile 7 test stream's base layer taken to
// IPT-PQ-c2 with the profile 5 RPU of dovi_tool's test assets, p5gen.py); the profile 8.1 one is a picture of that
// base layer with the profile 8.1 RPU of those assets; the FEL ones are pictures 3 and 27 of the test stream with
// their enhancement layer.
//
// Mode fold: the GUI of a frame of standard Dolby Vision that goes out converted composited by the packer of the
// converted transport as it packs, against Kodi's composite into the picture (FoldPart()).
//
// usage: p5gui_test <FEL file> <bytes|time> <Kodi's shaders> <dir of the p5sdr pictures> <dir of their metadata>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/mem.h>
#include <libplacebo/cache.h>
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

#define AV_PIX_FMT_VAAPI AV_PIX_FMT_YUV420P10LE
#include "dvbridge_fel.c"
#undef AV_PIX_FMT_VAAPI

#include "pack_sources.h"
#if __has_include("dvbridge_guimask.h")
#include "dvbridge_guimask.h"
#endif

// the GUI cache, where the bridge has it
__attribute__((weak)) void dvbridge_render_use_gui_cache(struct dvbridge_renderer* renderer, bool use);
__attribute__((weak)) void dvbridge_render_set_drawn_key(struct dvbridge_renderer* renderer, uint64_t key);
__attribute__((weak)) void dvbridge_render_gui_cache_check(struct dvbridge_renderer* renderer, bool check);
__attribute__((weak)) bool dvbridge_render_gui_cache_tiles(struct dvbridge_renderer* renderer, unsigned counts[4]);
__attribute__((weak)) bool dvbridge_render_gui_cache_read(struct dvbridge_renderer* renderer, unsigned counts[2]);
static uint64_t g_key = 1;  // the key of the composite given with the GUI texture
static GLuint g_lutTFUsed; // the PQ table that the composite takes (two GUI whites)
static GLuint g_lutTF2;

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

// the level of the conversion under the GUI that this run asked for (P5GUI_LEVEL; 0 by default)
static int g_guiLevel = 0;

static void Log(void* priv, enum pl_log_level level, const char* msg)
{
  (void)priv;
  if (level <= PL_LOG_WARN)
  {
    ++g_messages;
    fprintf(stderr, "libplacebo[%d]: %s\n", level, msg);
  }
}

static double Now(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec * 1e-9;
}

static int Compare(const void* a, const void* b)
{
  const double x = *(const double*)a, y = *(const double*)b;
  return x < y ? -1 : x > y;
}

static GLuint Program(const char* vs, const char* fs)
{
  GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER), p = glCreateProgram();
  glShaderSource(v, 1, &vs, NULL);
  glCompileShader(v);
  glShaderSource(f, 1, &fs, NULL);
  glCompileShader(f);
  glAttachShader(p, v);
  glAttachShader(p, f);
  glLinkProgram(p);
  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok)
  {
    char log[2048] = "";
    glGetProgramInfoLog(p, sizeof(log), NULL, log);
    fprintf(stderr, "program: %s\n", log);
  }
  glDeleteShader(v);
  glDeleteShader(f);
  return ok ? p : 0;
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

// a rectangle of the raster (rows from the top: the picture's first row is its top) blended in a colour, as Kodi
// blends its overlays (RGB a colour + (1 - a) dst, alpha a + dst (1 - a))
static const char FS_VERTEX[] = "#version 300 es\nvoid main() {\n"
                                " vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);\n"
                                " gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n}\n";
static const char COLOUR_FRAGMENT[] = "#version 300 es\nprecision highp float;\nuniform vec4 c;\nout vec4 color;\n"
                                      "void main() { color = c; }\n";
static GLuint g_colourProgram, g_vao;

static void Rect(GLuint fbo, int x0, int y0, int x1, int y1, float r, float gr, float b, float a)
{
  if (!g_colourProgram)
  {
    g_colourProgram = Program(FS_VERTEX, COLOUR_FRAGMENT);
    glGenVertexArrays(1, &g_vao);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(0, 0, W, H);
  glUseProgram(g_colourProgram);
  glBindVertexArray(g_vao);
  glUniform4f(glGetUniformLocation(g_colourProgram, "c"), r, gr, b, a);
  glColorMask(1, 1, 1, 1);
  glEnable(GL_BLEND);
  glBlendEquation(GL_FUNC_ADD);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glEnable(GL_SCISSOR_TEST);
  glScissor(x0, y0, x1 - x0, y1 - y0);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_BLEND);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glUseProgram(0);
  glBindVertexArray(0);
}

static uint32_t g_seed = 1;
static uint32_t Random(void)
{
  g_seed = g_seed * 1664525u + 1013904223u;
  return g_seed >> 8;
}

// ---- the pictures
struct layer
{
  GLuint tex[2];
  int w, h;
  struct dvbridge_gl_plane planes[3];
};

// yuv420p10le to P010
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

struct picture
{
  struct layer bl, el;
  int layered;
  AVDOVIMetadata* meta;
  size_t bytes;
  int location; // the chroma location of its planes (AVChromaLocation)
  char name[32];
};

static void* ReadAll(const char* path, size_t* size)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  void* p = av_malloc((size_t)n);
  if (p && fread(p, 1, (size_t)n, f) != (size_t)n)
  {
    av_free(p);
    p = NULL;
  }
  fclose(f);
  *size = (size_t)n;
  return p;
}

// a picture from a raw yuv420p10le file of 3840x2160 (Y, U, V, rows from the top) and an AVDOVIMetadata file
static int LoadRaw(struct picture* p, const char* meta, const char* yuv, int location, const char* name)
{
  p->meta = ReadAll(meta, &p->bytes);
  if (!p->meta || p->bytes < sizeof(AVDOVIMetadata))
    return 0;
  AVFrame* f = av_frame_alloc();
  f->format = AV_PIX_FMT_YUV420P10LE;
  f->width = W;
  f->height = H;
  FILE* in = fopen(yuv, "rb");
  int ok = in && av_frame_get_buffer(f, 0) >= 0;
  for (int plane = 0; ok && plane < 3; ++plane)
  {
    const int w = plane ? W / 2 : W, h = plane ? H / 2 : H;
    for (int r = 0; ok && r < h; ++r)
      ok = fread(f->data[plane] + (ptrdiff_t)r * f->linesize[plane], 2, (size_t)w, in) == (size_t)w;
  }
  if (in)
    fclose(in);
  ok = ok && Upload(&p->bl, f);
  av_frame_free(&f);
  p->layered = 0;
  p->location = location;
  snprintf(p->name, sizeof(p->name), "%s", name);
  return ok;
}

// pictures 3, 27, 51...: those of the other tests of the bridge, with their enhancement layer
static int Decode(const char* file, struct picture* pictures, unsigned wanted)
{
  AVFormatContext* fc = NULL;
  if (avformat_open_input(&fc, file, NULL, NULL) < 0 || avformat_find_stream_info(fc, NULL) < 0)
    return 0;
  const int index = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
  AVStream* stream = fc->streams[index];
  const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_HEVC);
  AVCodecContext* base = avcodec_alloc_context3(codec);
  avcodec_parameters_to_context(base, stream->codecpar);
  base->pkt_timebase = stream->time_base;
  base->thread_count = 16;
  base->thread_type = FF_THREAD_FRAME;
  if (avcodec_open2(base, codec, NULL) < 0)
    return 0;
  struct dvbridge_fel* fel = dvbridge_fel_create(stream->codecpar, stream->time_base);
  fel->decoder->get_format = avcodec_default_get_format;
  fel->decoder->thread_count = 16;
  fel->decoder->thread_type = FF_THREAD_FRAME;
  if (avcodec_open2(fel->decoder, codec, NULL) < 0)
    return 0;
  fel->opened = true;
  AVPacket* packet = av_packet_alloc();
  AVFrame* frame = av_frame_alloc();
  AVFrame* pending[64];
  unsigned numPending = 0, number = 0, got = 0;
  int end = 0, ok = 1;
  while (!end && ok && got < wanted)
  {
    const int read = av_read_frame(fc, packet);
    if (read >= 0 && packet->stream_index != index)
    {
      av_packet_unref(packet);
      continue;
    }
    end = read < 0;
    if (!end)
    {
      avcodec_send_packet(base, packet);
      if (!dvbridge_fel_submit(fel, packet))
        ok = 0;
      av_packet_unref(packet);
    }
    else
    {
      avcodec_send_packet(base, NULL);
      dvbridge_fel_drain(fel);
    }
    while (ok && avcodec_receive_frame(base, frame) >= 0)
    {
      pending[numPending++] = av_frame_clone(frame);
      av_frame_unref(frame);
      while (numPending && got < wanted)
      {
        AVFrame* b = pending[0];
        AVFrame* lay = NULL;
        const int result = dvbridge_fel_take(fel, b->pts, &lay);
        if (result == 0 && !end)
          break;
        const unsigned n = number++;
        if (n >= 3 && (n - 3) % 24 == 0)
        {
          const AVFrame* from = b;
          if (lay && av_frame_get_side_data(lay, AV_FRAME_DATA_DOVI_METADATA))
            from = lay;
          const AVFrameSideData* sd = av_frame_get_side_data(from, AV_FRAME_DATA_DOVI_METADATA);
          struct picture* p = &pictures[got];
          if (sd && lay && Upload(&p->bl, b) && Upload(&p->el, lay))
          {
            p->layered = 1;
            p->meta = av_malloc(sd->size);
            memcpy(p->meta, sd->data, sd->size);
            p->bytes = sd->size;
            p->location = AVCHROMA_LOC_TOPLEFT;
            snprintf(p->name, sizeof(p->name), "fel-%u", n);
            ++got;
          }
        }
        av_frame_free(&lay);
        av_frame_free(&b);
        memmove(pending, pending + 1, --numPending * sizeof(*pending));
      }
    }
  }
  return ok && got == wanted;
}

// ---- Kodi's composite of its GUI (CWinSystemGbmGLESContext::CompositeGui() with native Dolby Vision)
static GLuint g_kodiProgram, g_lutDegamma, g_lutTF;
// (mode fold: the GUI white and tone curve of the composite's exact conversion, u_pqPeak and u_guiGamma, as Kodi sets
// them; a white of 0: that of the PQ table in use, as the other modes take it, KodiPeak())
static float g_compositePeak, g_compositeGamma;
static GLint g_kPos = -1, g_kTex = -1, g_kProj = -1, g_kOotf = -1, g_kSamp = -1, g_kLutD = -1, g_kLutT = -1;

static char* ReadText(const char* dir, const char* name)
{
  char path[1024];
  snprintf(path, sizeof(path), "%s/%s", dir, name);
  size_t n = 0;
  char* raw = ReadAll(path, &n);
  if (!raw)
    return NULL;
  char* text = malloc(n + 1);
  memcpy(text, raw, n);
  text[n] = 0;
  av_free(raw);
  return text;
}

static float SrgbToLinear(float v)
{
  return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
}

static float ForwardPQ(float L)
{
  const float m1 = 0.1593017578125f, m2 = 78.84375f, c1 = 0.8359375f, c2 = 18.8515625f, c3 = 18.6875f;
  const float Lm1 = powf(L, m1);
  return powf((c1 + c2 * Lm1) / (1.0f + c3 * Lm1), m2);
}

static GLuint Lut(const float* data, int n)
{
  GLuint t = 0;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, n, 1, 0, GL_RED, GL_FLOAT, data);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glBindTexture(GL_TEXTURE_2D, 0);
  return t;
}

static int SetUpKodi(const char* shaders)
{
  char* vs = ReadText(shaders, "gles_gui_composite.vert");
  char* fs = ReadText(shaders, "gles_gui_composite.frag");
  if (!vs || !fs)
    return 0;
  g_kodiProgram = Program(vs, fs);
  free(vs);
  free(fs);
  if (!g_kodiProgram)
    return 0;
  g_kPos = glGetAttribLocation(g_kodiProgram, "a_pos");
  g_kTex = glGetAttribLocation(g_kodiProgram, "a_tex");
  g_kProj = glGetUniformLocation(g_kodiProgram, "u_proj");
  g_kOotf = glGetUniformLocation(g_kodiProgram, "u_ootfGamma");
  g_kSamp = glGetUniformLocation(g_kodiProgram, "u_samp");
  g_kLutD = glGetUniformLocation(g_kodiProgram, "u_lutDegamma");
  g_kLutT = glGetUniformLocation(g_kodiProgram, "u_lutTF");
  float degamma[256], tf[1024];
  for (int i = 0; i < 256; ++i)
    degamma[i] = SrgbToLinear((float)i / 255.0f);
  for (int i = 0; i < 1024; ++i)
    tf[i] = ForwardPQ((float)i / 1023.0f * (203.0f / 10000.0f));
  g_lutDegamma = Lut(degamma, 256);
  g_lutTF = Lut(tf, 1024);
  // (and the table of a GUI white of 300 %, as videoscreen.hadesguiwhite makes it)
  for (int i = 0; i < 1024; ++i)
    tf[i] = ForwardPQ((float)i / 1023.0f * (609.0f / 10000.0f));
  g_lutTF2 = Lut(tf, 1024);
  g_lutTFUsed = g_lutTF;
  return g_kPos >= 0 && g_kTex >= 0 && g_kProj >= 0 && g_kSamp >= 0 && g_lutDegamma && g_lutTF &&
         glGetError() == GL_NO_ERROR;
}

// the GUI white of the composite's exact conversion, in units of 10000 cd/m2, as Kodi gives it with the PQ table that
// it makes (CGuiCompositeShaderGLES::CreateLUTs(): 203 cd/m2 times the GUI white): that of the table in use, or the
// one that the mode fold sets
static float KodiPeak(void)
{
  if (g_compositePeak > 0.0f)
    return g_compositePeak;
  return g_lutTFUsed == g_lutTF2 ? 609.0f / 10000.0f : 203.0f / 10000.0f;
}

static void KodiComposite(GLuint fb, GLuint gui, int w, int h)
{
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glViewport(0, 0, W, H);
  glDisable(GL_SCISSOR_TEST);
  glBindVertexArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
  for (int unit = 0; unit < 3; ++unit)
    glBindSampler(unit, 0);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, g_lutDegamma);
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, g_lutTFUsed);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, gui);
  glEnable(GL_BLEND);
  glBlendEquation(GL_FUNC_ADD);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  const float fw = (float)w, fh = (float)h;
  GLfloat proj[16] = {2.0f / fw, 0, 0, 0, 0, -2.0f / fh, 0, 0, 0, 0, -1, 0, -1.0f, 1.0f, 0, 1};
  proj[5] = -proj[5];
  proj[13] = -proj[13];
  glUseProgram(g_kodiProgram);
  glUniformMatrix4fv(g_kProj, 1, GL_FALSE, proj);
  glUniform1f(g_kOotf, 0.0f);
  glUniform1i(g_kSamp, 0);
  glUniform1i(g_kLutD, 1);
  glUniform1i(g_kLutT, 2);
  // (always, as CGuiCompositeShaderGLES::OnEnabled() sets them: a uniform not set is 0, a GUI white of 0 cd/m2)
  glUniform1f(glGetUniformLocation(g_kodiProgram, "u_pqPeak"), KodiPeak());
  glUniform1f(glGetUniformLocation(g_kodiProgram, "u_guiGamma"), g_compositeGamma);
  GLfloat vert[4][2] = {{0, 0}, {fw, 0}, {fw, fh}, {0, fh}};
  GLfloat tex[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
  GLubyte idx[4] = {0, 1, 3, 2};
  glVertexAttribPointer((GLuint)g_kPos, 2, GL_FLOAT, GL_FALSE, 0, vert);
  glVertexAttribPointer((GLuint)g_kTex, 2, GL_FLOAT, GL_FALSE, 0, tex);
  glEnableVertexAttribArray((GLuint)g_kPos);
  glEnableVertexAttribArray((GLuint)g_kTex);
  glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_BYTE, idx);
  glDisableVertexAttribArray((GLuint)g_kPos);
  glDisableVertexAttribArray((GLuint)g_kTex);
  glDisable(GL_BLEND);
  glUseProgram(0);
  glBindTexture(GL_TEXTURE_2D, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// a GUI texture as Kodi's GUI FBO has it: RGBA8, linear, clamped to its edges, first row at the bottom
static GLuint GuiTexture(int w, int h, const uint8_t* rgba)
{
  GLuint t = 0;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glBindTexture(GL_TEXTURE_2D, 0);
  return t;
}

// a texel of the GUI, x and y from its top left as the GUI is laid out (the texture's rows the other way up)
static void Texel(uint8_t* rgba, int w, int h, int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
  if (x < 0 || y < 0 || x >= w || y >= h)
    return;
  uint8_t* t = rgba + ((size_t)(h - 1 - y) * w + x) * 4;
  t[0] = r;
  t[1] = g;
  t[2] = b;
  t[3] = a;
}

static void GuiRect(uint8_t* rgba, int w, int h, double fx0, double fy0, double fx1, double fy1, uint8_t r,
                    uint8_t g, uint8_t b, uint8_t a)
{
  for (int y = (int)(fy0 * h); y < (int)(fy1 * h); ++y)
    for (int x = (int)(fx0 * w); x < (int)(fx1 * w); ++x)
      Texel(rgba, w, h, x, y, r, g, b, a);
}

#define GUI_KINDS 9
static const char* const GUI_NAMES[GUI_KINDS] = {
    "an empty GUI",
    "the player information (Estuary, Hades' overview page)",
    "a window over a dimmed screen",
    "an OSD (a bar at the top and one at the bottom)",
    "two lines of subtitles",
    "the seek bar alone",
    "an opacity of 1 in 255 over everything",
    "every opacity and colour over everything",
    "200 random texels"};

// lines of text (white strokes) in a column of the 1920x1080 layout of Estuary, from top, of a height
static void TextLines(uint8_t* rgba, int w, int h, int left, int top, int width, int lines, int step)
{
  for (int l = 0; l < lines; ++l)
  {
    const double y0 = (top + l * step + 8) / 1080.0, y1 = (top + l * step + 26) / 1080.0;
    // words: strokes 6 of 1920 wide, 4 apart, in runs of a word
    for (int x = left; x < left + width - 8; x += 10)
      if ((x / 70 + l) % 5 != 0)
        GuiRect(rgba, w, h, x / 1920.0, y0, (x + 6) / 1920.0, y1, 255, 255, 255, 255);
  }
}

static void GuiPattern(uint8_t* rgba, int w, int h, int k)
{
  memset(rgba, 0, (size_t)w * h * 4);
  switch (k)
  {
    case 1:
      // DialogPlayerProcessInfo.xml of the tree: the overview page's background, dialogs/dialog-bg-nobo.png (one
      // texel: 16, 16, 16 at 204) over the whole width from row 120 to 955 of 1080; its heading and two columns of
      // rows of text (left 40 and 665, 590 wide, from row 236)
      GuiRect(rgba, w, h, 0, 120 / 1080.0, 1, 955 / 1080.0, 16, 16, 16, 204);
      TextLines(rgba, w, h, 40, 128, 720, 2, 50);
      TextLines(rgba, w, h, 40, 236, 590, 22, 32);
      TextLines(rgba, w, h, 665, 236, 590, 22, 32);
      break;
    case 2:
      GuiRect(rgba, w, h, 0, 0, 1, 1, 0, 0, 0, 128);
      GuiRect(rgba, w, h, 0.2, 0.15, 0.8, 0.85, 30, 30, 34, 235);
      GuiRect(rgba, w, h, 0.25, 0.2, 0.6, 0.23, 240, 240, 240, 255);
      break;
    case 3:
      GuiRect(rgba, w, h, 0, 0, 1, 0.08, 10, 10, 10, 160);
      GuiRect(rgba, w, h, 0, 0.8, 1, 1, 10, 10, 10, 200);
      GuiRect(rgba, w, h, 0.05, 0.9, 0.7, 0.91, 230, 230, 230, 255);
      break;
    case 4:
      for (int i = 0; i < 30; ++i)
      {
        GuiRect(rgba, w, h, 0.3 + i * 0.013, 0.90, 0.3 + i * 0.013 + 0.008, 0.92, 255, 255, 255, 255);
        GuiRect(rgba, w, h, 0.32 + i * 0.012, 0.935, 0.32 + i * 0.012 + 0.008, 0.955, 255, 255, 255, 255);
      }
      break;
    case 5:
      GuiRect(rgba, w, h, 0.05, 0.93, 0.95, 0.95, 40, 40, 40, 180);
      GuiRect(rgba, w, h, 0.05, 0.93, 0.5, 0.95, 220, 220, 220, 255);
      break;
    case 6:
      GuiRect(rgba, w, h, 0, 0, 1, 1, 255, 255, 255, 1);
      break;
    case 7:
      // every opacity (by column) and many colours (by row and column) over the whole raster
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
          Texel(rgba, w, h, x, y, (uint8_t)(x * 7 + y), (uint8_t)(y * 3), (uint8_t)(x ^ y), (uint8_t)(1 + x % 255));
      break;
    case 9:
      // Home: an opaque background over the whole raster (a gradient, as a fanart), a column of text and a
      // translucent panel
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
          Texel(rgba, w, h, x, y, (uint8_t)(20 + x * 60 / w), (uint8_t)(30 + y * 90 / h),
                (uint8_t)(60 + (x + y) * 40 / (w + h)), 255);
      TextLines(rgba, w, h, 80, 200, 600, 12, 40);
      GuiRect(rgba, w, h, 0.55, 0.3, 0.95, 0.7, 10, 10, 10, 200);
      break;
    case 10:
      // an opaque dialog with text over a dimmed screen
      GuiRect(rgba, w, h, 0, 0, 1, 1, 0, 0, 0, 128);
      GuiRect(rgba, w, h, 0.2, 0.15, 0.8, 0.85, 30, 30, 34, 255);
      TextLines(rgba, w, h, 450, 200, 1000, 10, 50);
      break;
    case 8:
      for (int i = 0; i < 200; ++i)
        Texel(rgba, w, h, (int)(Random() % (unsigned)w), (int)(Random() % (unsigned)h), 200, 100, 50,
              (uint8_t)(1 + Random() % 255));
      break;
    default:
      break;
  }
}

// ---- the frames
struct gl
{
  pl_opengl gl;
  pl_log log;
  pl_cache cache;
  struct dvbridge_renderer* renderer;
  struct dvbridge_gl_packer* packer;
  GLuint fbo, color;
  pl_tex scanout;
  uint8_t* bytes;
};

static int Import(struct gl* g, const struct picture* p, struct dvbridge_gl_frame* b, struct dvbridge_gl_frame* e)
{
  if (!dvbridge_gl_frame_import(b, g->gl->gpu, DVBRIDGE_P010, p->bl.w, p->bl.h, p->bl.planes,
                                (enum AVChromaLocation)p->location))
    return 0;
  if (p->layered)
  {
    if (!dvbridge_gl_frame_import(e, g->gl->gpu, DVBRIDGE_P010, p->el.w, p->el.h, p->el.planes,
                                  (enum AVChromaLocation)p->location))
      return 0;
    b->frame.enhancement_layer = &e->frame;
  }
  return 1;
}

static int ReadInto(GLuint fbo, uint8_t* into)
{
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, into);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return glGetError() == GL_NO_ERROR;
}

static uint64_t Hash(const uint8_t* p, size_t n)
{
  uint64_t h = UINT64_C(14695981039346656037);
  for (size_t i = 0; i < n; ++i)
  {
    h ^= p[i];
    h *= UINT64_C(1099511628211);
  }
  return h;
}

static double g_pts; // microseconds, a frame period apart, as Kodi passes them
static char g_dumpPicture[1024]; // where the picture drawn over (RGBA32F) of the next frame is written, if set
static int g_how;                // how a frame is drawn: 0 as Kodi draws it; 1, 2, 3: see GuiFrame()
static float* g_picture;         // where the picture drawn over is read into, if set (SimplifyPart())
// (CoverPart(): the geometry of the frames, if set, else the whole raster; where the level 5 offsets sent are read
// into, if set)
static const struct dvbridge_geometry* g_geometry;
static unsigned* g_sentL5;

// a frame with GUI elements as Kodi draws it; part: the render with the picture, the composite, the packing (ms)
static int GuiFrame(struct gl* g, const struct picture* p, GLuint gui, int w, int h, int cover, uint8_t* bytes,
                    double part[3], int* source)
{
  struct dvbridge_gl_frame b = {0}, e = {0};
  if (!Import(g, p, &b, &e))
    return 0;
  g_pts += 41708.0;
  const struct dvbridge_geometry full = g_geometry ? *g_geometry : (struct dvbridge_geometry){W, H, 0, 0, W, H};
  static GLuint fbOf, fb;
  // (g_how 1: what is drawn over is not known, the whole picture is made, as before the tiles)
  if (dvbridge_render_set_drawn_key)
    dvbridge_render_set_drawn_key(g->renderer, g_key);
  dvbridge_render_set_drawn(g->renderer, g_how == 1 ? 0 : gui, w, h);
  glFinish();
  double t0 = Now();
  int ok = dvbridge_render_rgb(g->renderer, &b.frame, p->meta, p->bytes, g_pts, p->layered ? g_pts : NAN, full);
  glFinish();
  part[0] = (Now() - t0) * 1000.0;
  pl_tex tex = ok ? dvbridge_render_texture(g->renderer) : NULL;
  const GLuint picture = tex ? pl_opengl_unwrap(g->gl->gpu, tex, NULL, NULL, NULL) : 0;
  ok = ok && picture;
  if (ok && picture != fbOf)
  {
    glDeleteFramebuffers(1, &fb);
    fb = FramebufferOf(picture);
    fbOf = picture;
  }
  ok = ok && fb;
  if (source)
    *source = ok && dvbridge_render_source(g->renderer, NULL);
  // (g_how 2: the picture made whole before the GUI is composited, and PQ subtitles drawn into it over a
  // rectangle that reaches beyond what the GUI covers, as Kodi draws them)
  if (ok && g_how == 2)
    ok = dvbridge_render_complete(g->renderer);
  if (ok && g_how == 2)
    Rect(fb, 700, 1500, 3100, 2100, 0.7f, 0.7f, 0.2f, 0.8f);
  t0 = Now();
  if (ok)
  {
    KodiComposite(fb, gui, w, h);
    dvbridge_render_texture_drawn(g->renderer);
  }
  glFinish();
  part[1] = (Now() - t0) * 1000.0;
  if (ok && g_dumpPicture[0])
  {
    // (the picture with the GUI composited over it, rows from the raster's top, as the packer reads it)
    float* floats = malloc((size_t)W * H * 16);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, floats);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    FILE* o = fopen(g_dumpPicture, "wb");
    if (o)
    {
      fwrite(floats, 16, (size_t)W * H, o);
      fclose(o);
    }
    free(floats);
    g_dumpPicture[0] = 0;
  }
  if (ok && g_picture)
  {
    // (the same, kept for SimplifyPart(): which pixels were drawn over)
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, g_picture);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }
  t0 = Now();
  // (g_how 3: packed the right way up, as into a texture)
  ok = ok && dvbridge_render_pack(g->renderer, g->packer, g->fbo, W, H, g_how != 3, cover);
  glFinish();
  part[2] = (Now() - t0) * 1000.0;
  if (ok && bytes)
    ok = ReadInto(g->fbo, bytes);
  if (ok && g_sentL5)
    ok = dvbridge_sent_blocks(dvbridge_render_candidate(g->renderer), NULL, 0, g_sentL5) >= 0;
  ok = ok && dvbridge_render_commit(g->renderer);
  dvbridge_gl_frame_release(&e);
  dvbridge_gl_frame_release(&b);
  return ok;
}

#if defined(DVBRIDGE_COVER_BOX) && defined(DVBRIDGE_GUIMASK_H)
// (issue #40) a GUI composited as Kodi composites it over a scope picture (bars of 276 rows at the top and the bottom),
// as a frame presented a frame ahead sees it: the box of what it draws from the tile mask of its texture
// (dvbridge_guimask_raster_box()), against what the composite drew in the raster (the picture read back) and the edges
// measured on it (DVBRIDGE_COVER_MEASURE): which row of the raster each row of the mask is. Then the level 5 block that
// the frames packed with that box (DVBRIDGE_COVER_BOX) send, against that of the frames measured; with nothing drawn,
// against a frame with nothing drawn over it; and supposed over the whole raster, against every edge with bars
// (DVBRIDGE_COVER_BARS). (The picture is made whole in every frame, g_how 1, so that what the composite drew is what
// differs from the frame with nothing drawn; the metadata are compared by the blocks sent, as the metadata id of
// each frame counts the changes before it.)
static void CoverPart(struct gl* g, const struct picture* p)
{
  static const struct dvbridge_geometry scope = {W, H, 0, 276, W, 1608, {0, 276, W, 1884}};
  static const unsigned margins[4] = {0, 0, 276, 276};
  static const struct
  {
    double r[2][4]; // up to two rectangles of the GUI, as fractions of its width and height from its top left
    int rects;
    uint8_t alpha;
    unsigned want; // the edges taken out
    const char* what;
  } cases[] = {
      {{{0}}, 0, 0, 0, "nothing drawn"},
      {{{0.25, 800 / 1080.0, 0.75, 860 / 1080.0}}, 1, 255, 0, "a subtitle inside the picture"},
      {{{0.25, 902 / 1080.0, 0.75, 912 / 1080.0}}, 1, 255, 0, "a subtitle 60 rows of the raster above the bottom bar"},
      {{{0.25, 980 / 1080.0, 0.75, 1040 / 1080.0}}, 1, 255, 8, "a subtitle in the bottom bar"},
      {{{0.7, 0.02, 0.95, 0.1}}, 1, 255, 4, "a notice over the top bar"},
      {{{0.6, 0.2, 0.95, 0.3}}, 1, 200, 0, "a notice inside the picture, translucent"},
      {{{0, 0, 1, 0.08}, {0, 0.9, 1, 1}}, 2, 255, 12, "an OSD, a bar at the top and one at the bottom"},
      {{{0, 0, 1, 1}}, 1, 128, 12, "a dimmed screen"},
  };
  static const int sizes[2][2] = {{1920, 1080}, {3840, 2160}};
  struct dvbridge_guimask* mask = dvbridge_guimask_create();
  Check(mask != NULL, "cover: the tile mask of a GUI texture can be made");
  uint8_t* rgba = malloc((size_t)W * H * 4);
  uint8_t* tiles = malloc(DVBRIDGE_GUIMASK_TILES_MAX);
  float* nothing = malloc((size_t)W * H * 16);
  float* drawn = malloc((size_t)W * H * 16);
  if (!mask || !rgba || !tiles || !nothing || !drawn)
  {
    Check(0, "cover: memory");
    return;
  }
  g_geometry = &scope;
  unsigned sent[4];
  g_sentL5 = sent;
  const int how = g_how;
  g_how = 1;
  memset(rgba, 0, (size_t)W * H * 4);
  for (int si = 0; si < 2; ++si)
  {
    const int w = sizes[si][0], h = sizes[si][1];
    memset(rgba, 0, (size_t)w * h * 4);
    const GLuint empty = GuiTexture(w, h, rgba);
    for (unsigned ci = 0; ci < sizeof(cases) / sizeof(*cases); ++ci)
    {
      memset(rgba, 0, (size_t)w * h * 4);
      for (int k = 0; k < cases[ci].rects; ++k)
        GuiRect(rgba, w, h, cases[ci].r[k][0], cases[ci].r[k][1], cases[ci].r[k][2], cases[ci].r[k][3], 255, 255,
                255, cases[ci].alpha);
      const GLuint gui = GuiTexture(w, h, rgba);
      char line[640];
      // the box, from the mask of the texture as Kodi asks for it (and waits here, which Kodi does not)
      unsigned columns = 0, rows = 0, serial = 0;
      int box[4] = {0, 0, 0, 0};
      int polled = dvbridge_guimask_request(mask, gui, w, h, ci + 1) ? 0 : -1;
      glFinish();
      while (polled == 0)
        polled = dvbridge_guimask_poll(mask, tiles, &columns, &rows, &serial);
      const int has = polled == 1 && dvbridge_guimask_raster_box(tiles, columns, rows, w, h, box);
      const unsigned boxEdges = has ? dvbridge_cover_edges(margins, box) : 0;
      // the frame measured: settled 3 s after the last (nothing held), then with the GUI over it, read back
      double part[3];
      int ok = polled == 1 && serial == ci + 1;
      g_pts += 3e6;
      ok &= GuiFrame(g, p, empty, w, h, DVBRIDGE_COVER_NONE, NULL, part, NULL);
      g_picture = ci ? drawn : nothing;
      ok &= GuiFrame(g, p, gui, w, h, DVBRIDGE_COVER_MEASURE, NULL, part, NULL);
      g_picture = NULL;
      unsigned measuredL5[4];
      memcpy(measuredL5, sent, sizeof measuredL5);
      // (the bars it takes in, as far as the GUI goes into them: less than the margins of the film)
      const unsigned measured = (sent[2] < margins[2] ? 4u : 0u) | (sent[3] < margins[3] ? 8u : 0u);
      // where the composite drew: the pixels that differ from the frame with nothing drawn
      int ext[4] = {W, H, 0, 0};
      if (ci)
        for (int y = 0; y < H; ++y)
          for (int x = 0; x < W; ++x)
          {
            const float* a = nothing + ((size_t)y * W + x) * 4;
            const float* b = drawn + ((size_t)y * W + x) * 4;
            if (a[0] != b[0] || a[1] != b[1] || a[2] != b[2] || a[3] != b[3])
            {
              ext[0] = x < ext[0] ? x : ext[0];
              ext[1] = y < ext[1] ? y : ext[1];
              ext[2] = x + 1 > ext[2] ? x + 1 : ext[2];
              ext[3] = y + 1 > ext[3] ? y + 1 : ext[3];
            }
          }
      const int any = ext[2] > ext[0];
      // (the box holds every pixel drawn, and is not larger than it by more than two tiles and a texel of the GUI)
      const int slack = 33 * (W / w);
      const int holds = !any ? !has
                             : has && box[0] <= ext[0] && box[1] <= ext[1] && box[2] >= ext[2] && box[3] >= ext[3];
      const int tight = !any || (ext[0] - box[0] <= slack && ext[1] - box[1] <= slack && box[2] - ext[2] <= slack &&
                                 box[3] - ext[3] <= slack);
      snprintf(line, sizeof line,
               "cover, GUI %dx%d, %s: drawn in rows %d to %d, columns %d to %d; the box of its mask rows %d to %d, "
               "columns %d to %d (holds it: %s, within two tiles: %s); edges measured %u, of the box %u, want %u",
               w, h, cases[ci].what, any ? ext[1] : -1, any ? ext[3] - 1 : -1, any ? ext[0] : -1,
               any ? ext[2] - 1 : -1, has ? box[1] : -1, has ? box[3] - 1 : -1, has ? box[0] : -1,
               has ? box[2] - 1 : -1, holds ? "yes" : "no", tight ? "yes" : "no", measured, boxEdges, cases[ci].want);
      Check(ok && holds && tight && measured == cases[ci].want && boxEdges == cases[ci].want, line);
      // the frame packed with that box: the same bytes as the frame measured
      g_pts += 3e6;
      ok = GuiFrame(g, p, empty, w, h, DVBRIDGE_COVER_NONE, NULL, part, NULL);
      dvbridge_render_set_cover_box(g->renderer, box, false);
      ok &= GuiFrame(g, p, gui, w, h, DVBRIDGE_COVER_BOX, NULL, part, NULL);
      unsigned boxL5[4];
      memcpy(boxL5, sent, sizeof boxL5);
      // (the tiles of the mask are 16 pixels of the GUI, 32 rows of the raster for one of 1920x1080, and the blocks of
      // the measurement 16 rows: the area of the box holds the measured one, and goes two steps of 32 rows further at
      // most)
      int same = 1;
      for (int e = 0; e < 4; ++e)
        same &= boxL5[e] <= measuredL5[e] && (measuredL5[e] - boxL5[e] <= 64 || !boxL5[e]) &&
                (boxL5[e] < margins[e]) == (measuredL5[e] < margins[e]);
      snprintf(line, sizeof line, "cover, GUI %dx%d, %s: the frame packed with the box of the mask sends the level 5 "
               "block of the frame measured, or up to two steps of its area more (%u %u %u %u; measured %u %u %u %u)", w,
               h, cases[ci].what, boxL5[0], boxL5[1], boxL5[2], boxL5[3], measuredL5[0], measuredL5[1], measuredL5[2],
               measuredL5[3]);
      Check(ok && same, line);
      if (!ci)
      {
        // nothing drawn: the bytes of a frame with nothing drawn over it
        g_pts += 3e6;
        ok = GuiFrame(g, p, empty, w, h, DVBRIDGE_COVER_NONE, NULL, part, NULL);
        ok &= GuiFrame(g, p, gui, w, h, DVBRIDGE_COVER_NONE, NULL, part, NULL);
        snprintf(line, sizeof line, "cover, GUI %dx%d: an empty GUI packed with the box of its mask (none) sends the "
                 "level 5 block of a frame with nothing drawn over it (%u %u %u %u)", w, h, sent[0], sent[1], sent[2],
                 sent[3]);
        Check(ok && !memcmp(sent, boxL5, sizeof boxL5) && sent[2] == 276 && sent[3] == 276, line);
      }
      if (cases[ci].want == 12 && cases[ci].alpha == 255)
      {
        // supposed over the whole raster (no mask back yet in the output): every edge with bars, as before
        g_pts += 3e6;
        ok = GuiFrame(g, p, empty, w, h, DVBRIDGE_COVER_NONE, NULL, part, NULL);
        ok &= GuiFrame(g, p, gui, w, h, DVBRIDGE_COVER_BARS, NULL, part, NULL);
        unsigned barsL5[4];
        memcpy(barsL5, sent, sizeof barsL5);
        g_pts += 3e6;
        ok &= GuiFrame(g, p, empty, w, h, DVBRIDGE_COVER_NONE, NULL, part, NULL);
        static const int raster[4] = {0, 0, W, H};
        dvbridge_render_set_cover_box(g->renderer, raster, true);
        ok &= GuiFrame(g, p, gui, w, h, DVBRIDGE_COVER_BOX, NULL, part, NULL);
        snprintf(line, sizeof line, "cover, GUI %dx%d: the whole raster supposed sends the level 5 block of every edge "
                 "with bars (%u %u %u %u)", w, h, sent[0], sent[1], sent[2], sent[3]);
        Check(ok && !memcmp(sent, barsL5, sizeof barsL5) && sent[2] == 0 && sent[3] == 0, line);
      }
      glDeleteTextures(1, &gui);
    }
    glDeleteTextures(1, &empty);
  }
  g_geometry = NULL;
  g_sentL5 = NULL;
  g_how = how;
  dvbridge_guimask_destroy(mask);
  free(rgba);
  free(tiles);
  free(nothing);
  free(drawn);
}
#endif

// a name in a list of names separated by commas (no list: every name)
static int Listed(const char* list, const char* name)
{
  if (!list)
    return 1;
  const size_t n = strlen(name);
  for (const char* s = list; *s;)
  {
    const char* e = strchr(s, ',');
    const size_t l = e ? (size_t)(e - s) : strlen(s);
    if (l == n && !strncmp(s, name, n))
      return 1;
    s += l + (e ? 1 : 0);
  }
  return 0;
}

// (the frames of whose stream the renderer noted that the pass of the pairs was missed)
static long g_pairsMissed;
static void TakeNotes(struct gl* g)
{
  struct dvbridge_render_notes notes;
  memset(&notes, 0, sizeof(notes));
  if (dvbridge_render_take_notes(g->renderer, &notes))
  {
#ifdef DVBRIDGE_RENDER_PAIRS_NOTE
    g_pairsMissed += notes.pairs_missed;
#endif
  }
}

static void BytesPart(struct gl* g, struct picture* pictures, unsigned count)
{
  static const int SIZES[][2] = {{3840, 2160}, {1920, 1080}};
  long frames = 0, failed = 0, notSource = 0;
  for (unsigned i = 0; i < count; ++i)
    for (int s = 0; s < 2; ++s)
    {
      const int w = SIZES[s][0], h = SIZES[s][1];
      uint8_t* rgba = malloc((size_t)w * h * 4);
      for (int k = 0; k < GUI_KINDS; ++k)
      {
        g_seed = 77u + (unsigned)(s * 31 + i * 7 + k);
        GuiPattern(rgba, w, h, k);
        const GLuint gui = GuiTexture(w, h, rgba);
        // (each frame the first of its stream: its metadata does not depend on the frames before)
        dvbridge_renderer_reset(g->renderer);
        double part[3];
        int source = 0;
        const char* dumpDir = getenv("P5GUI_DUMP");
        const char* dumpOnly = getenv("P5GUI_DUMP_ONLY");
        char name[128];
        snprintf(name, sizeof(name), "%s-gui%d-%d", pictures[i].name, k, w);
        if (dumpDir && getenv("P5GUI_DUMP_PICTURE") && Listed(dumpOnly, name))
          snprintf(g_dumpPicture, sizeof(g_dumpPicture), "%s/%s.f32", dumpDir, name);
        const int ok = GuiFrame(g, &pictures[i], gui, w, h, DVBRIDGE_COVER_MEASURE, g->bytes, part, &source);
        TakeNotes(g);
        ++frames;
        failed += !ok;
        notSource += ok && !source;
        printf("frame: %s gui %d %dx%d: %s %016llx\n", pictures[i].name, k, w, h, ok ? "packed" : "NOT DRAWN",
               ok ? (unsigned long long)Hash(g->bytes, (size_t)W * H * 4) : 0ull);
        // (P5GUI_DUMP=<dir>: the packed bytes of the frames whose names contain P5GUI_DUMP_ONLY, for a
        // comparison of the codes outside)
        const char* dump = getenv("P5GUI_DUMP");
        const char* only = getenv("P5GUI_DUMP_ONLY");
        char stem[128];
        snprintf(stem, sizeof(stem), "%s-gui%d-%d", pictures[i].name, k, w);
        if (ok && dump && Listed(only, stem))
        {
          char path[1024];
          snprintf(path, sizeof(path), "%s/%s.rgba", dump, stem);
          FILE* o = fopen(path, "wb");
          if (o)
          {
            fwrite(g->bytes, 1, (size_t)W * H * 4, o);
            fclose(o);
          }
        }
        glDeleteTextures(1, &gui);
      }
      free(rgba);
    }
  // the other ways a frame is drawn, with drawings over most of the raster: what is drawn over not known (the
  // whole picture made, no tiles), the picture made whole before the GUI (PQ subtitles, a capture), and packed
  // the right way up
  static const int OTHER[] = {1, 2, 7};
  uint8_t* rgba = malloc((size_t)W * H * 4);
  for (unsigned i = 0; i < count; ++i)
    for (int how = 1; how <= 3; ++how)
      for (int oi = 0; oi < 3; ++oi)
      {
        g_seed = 177u + (unsigned)(i * 7 + how * 3 + oi);
        GuiPattern(rgba, W, H, OTHER[oi]);
        const GLuint gui = GuiTexture(W, H, rgba);
        dvbridge_renderer_reset(g->renderer);
        double part[3];
        int source = 0;
        g_how = how;
        const int ok = GuiFrame(g, &pictures[i], gui, W, H, DVBRIDGE_COVER_MEASURE, g->bytes, part, &source);
        TakeNotes(g);
        g_how = 0;
        ++frames;
        failed += !ok;
        notSource += ok && !source;
        printf("frame: %s gui %d %dx%d how %d: %s %016llx\n", pictures[i].name, OTHER[oi], W, H, how,
               ok ? "packed" : "NOT DRAWN", ok ? (unsigned long long)Hash(g->bytes, (size_t)W * H * 4) : 0ull);
        glDeleteTextures(1, &gui);
      }
  free(rgba);
  printf("bytes: %ld frames, %ld not drawn, %ld not in the source transport\n", frames, failed, notSource);
  printf("notes: %ld frames of whose stream the renderer noted the pass of the pairs missed\n", g_pairsMissed);
  Check(frames > 0 && !failed && !notSource, "every frame is drawn and packed in the source transport");
}

// The GUI cache: sequences of frames under one GUI texture, as Kodi draws a GUI that stays with the film
// going on under it: for every drawing (Home, an opaque dialog over a dimmed screen, the player information, every
// opacity), GUI size and kind of picture (profile 5, FEL, 8.1), twelve frames over the pictures of that kind: the
// cache takes the tiles from the third; at the fourth a part of the GUI changes; at the seventh the composite's
// table (another GUI white, another key); the tenth has PQ subtitles drawn into the picture (made whole), the
// eleventh is packed the right way up, the twelfth does not say what is drawn over it. The bytes of every frame
// (compared outside with a bridge without the cache: the same), and what the cache did (cachestat).
static void CachePart(struct gl* g, struct picture* pictures, unsigned count)
{
  (void)count;
  static const int KINDS[] = {9, 10, 1, 7};
  static const int SIZES[][2] = {{3840, 2160}, {1920, 1080}};
  static const int GROUPS[][3] = {{0, 1, 2}, {3, 4, -1}, {5, -1, -1}};
  const char* only = getenv("P5GUI_CACHE_ONLY"); // (a kind alone, for mutations)
  long frames = 0, failed = 0, converted = 0;
  for (int k = 0; k < 4; ++k)
    for (int s = 0; s < 2; ++s)
    {
      if (only && atoi(only) != KINDS[k])
        continue;
      const int w = SIZES[s][0], h = SIZES[s][1];
      uint8_t* rgba = malloc((size_t)w * h * 4);
      for (int gi = 0; gi < 3; ++gi)
      {
        int n = 0;
        while (n < 3 && GROUPS[gi][n] >= 0)
          ++n;
        g_seed = 300u + (unsigned)(k * 7 + s * 3 + gi);
        GuiPattern(rgba, w, h, KINDS[k]);
        const GLuint gui = GuiTexture(w, h, rgba);
        dvbridge_renderer_reset(g->renderer);
        g_key = 1;
        g_lutTFUsed = g_lutTF;
        for (int f = 0; f < 12; ++f)
        {
          const struct picture* p = &pictures[GROUPS[gi][f % n]];
          if (f == 3)
          {
            GuiRect(rgba, w, h, 0.1, 0.3, 0.3, 0.5, 200, 60, 40, 255);
            glBindTexture(GL_TEXTURE_2D, gui);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            glBindTexture(GL_TEXTURE_2D, 0);
          }
          if (f == 6)
          {
            g_key = 2;
            g_lutTFUsed = g_lutTF2;
          }
          g_how = f == 9 ? 2 : f == 10 ? 3 : f == 11 ? 1 : 0;
          double part[3];
          int source = 0;
          const int ok = GuiFrame(g, p, gui, w, h, DVBRIDGE_COVER_MEASURE, g->bytes, part, &source);
          g_how = 0;
          TakeNotes(g);
          ++frames;
          // a frame with GUI elements over a picture without an enhancement layer goes out converted at a
          // converting GUI level (P5GUI_LEVEL 1 or above), by design: dvbridge_render_gui_converts() says that the
          // picture is one of those, whatever the level; every other frame, and every frame at level 0, in the
          // source transport
          const int converts = dvbridge_render_gui_converts(g->renderer) && g_guiLevel >= 1;
          converted += converts;
          failed += !ok || (converts ? source || p->layered : !source);
          printf("frame: cache gui %d %dx%d group %d f%d %s: %s %016llx\n", KINDS[k], w, h, gi, f, p->name,
                 ok ? "packed" : "NOT DRAWN", ok ? (unsigned long long)Hash(g->bytes, (size_t)W * H * 4) : 0ull);
          unsigned c[2], t4[4];
          if (dvbridge_render_gui_cache_read && dvbridge_render_gui_cache_read(g->renderer, c))
            printf("cachestat: gui %d %dx%d group %d f%d: copied %u packed %u\n", KINDS[k], w, h, gi, f, c[0], c[1]);
          if (dvbridge_render_gui_cache_tiles && dvbridge_render_gui_cache_tiles(g->renderer, t4) && t4[3])
          {
            printf("cachecheck: gui %d %dx%d group %d f%d: copied %u differ %u\n", KINDS[k], w, h, gi, f, t4[0],
                   t4[2]);
            if (t4[2])
              ++g_failures;
          }
        }
        g_key = 1;
        g_lutTFUsed = g_lutTF;
        glDeleteTextures(1, &gui);
      }
      free(rgba);
    }
  printf("cache: %ld frames, %ld converted by the GUI level, %ld not drawn or not in the transport they must be "
         "in\n", frames, converted, failed);
  Check(frames > 0 && !failed,
        "every frame of the sequences is drawn and packed in the source transport, or converted where the GUI level "
        "converts a picture without an enhancement layer");
}

// one GUI (Home, 3840x2160) and one composite over pictures of every kind in turn: the metadata's
// representation changes under a GUI that does not
static void CacheMixPart(struct gl* g, struct picture* pictures)
{
  static const int ORDER[] = {0, 0, 0, 3, 3, 4, 5, 5, 5, 1, 1, 1, 4, 4, 2, 2, 3, 3};
  uint8_t* rgba = malloc((size_t)W * H * 4);
  GuiPattern(rgba, W, H, 9);
  const GLuint gui = GuiTexture(W, H, rgba);
  dvbridge_renderer_reset(g->renderer);
  g_key = 1;
  g_lutTFUsed = g_lutTF;
  long frames = 0, failed = 0;
  for (unsigned f = 0; f < sizeof(ORDER) / sizeof(*ORDER); ++f)
  {
    const struct picture* p = &pictures[ORDER[f]];
    double part[3];
    int source = 0;
    const int ok = GuiFrame(g, p, gui, W, H, DVBRIDGE_COVER_MEASURE, g->bytes, part, &source);
    TakeNotes(g);
    ++frames;
    failed += !ok || !source;
    printf("frame: mix f%u %s: %s %016llx\n", f, p->name, ok ? "packed" : "NOT DRAWN",
           ok ? (unsigned long long)Hash(g->bytes, (size_t)W * H * 4) : 0ull);
    unsigned c[2];
    if (dvbridge_render_gui_cache_read && dvbridge_render_gui_cache_read(g->renderer, c))
      printf("cachestat: mix f%u: copied %u packed %u\n", f, c[0], c[1]);
  }
  glDeleteTextures(1, &gui);
  free(rgba);
  printf("cache: %ld frames, %ld not drawn or not in the source transport\n", frames, failed);
  Check(frames > 0 && !failed, "every frame of the mixed sequence is drawn and packed in the source transport");
}

static void TimePart(struct gl* g, struct picture* pictures, unsigned count)
{
  uint8_t* rgba = malloc((size_t)W * H * 4);
  static const int timed[] = {0, 1, 2, 3, 4, 5};
  int all = 1;
  for (unsigned i = 0; i < count; ++i)
  {
    dvbridge_renderer_reset(g->renderer);
    {
      struct dvbridge_gl_frame b = {0}, e = {0};
      double t[9];
      int n = 0;
      for (; n < 9 && Import(g, &pictures[i], &b, &e); ++n)
      {
        g_pts += 41708.0;
        const struct dvbridge_geometry full = {W, H, 0, 0, W, H};
        glFinish();
        const double t0 = Now();
        all &= dvbridge_render_packed(g->renderer, &b.frame, pictures[i].meta, pictures[i].bytes, g_pts,
                                      pictures[i].layered ? g_pts : NAN, full, g->scanout, true);
        glFinish();
        t[n] = (Now() - t0) * 1000.0;
        dvbridge_render_commit(g->renderer);
        dvbridge_gl_frame_release(&e);
        dvbridge_gl_frame_release(&b);
      }
      all &= n == 9;
      qsort(t, 9, sizeof(double), Compare);
      printf("time: %s: no GUI, drawn directly: %.1f ms (median of 9; least %.1f)\n", pictures[i].name, t[4], t[0]);
    }
    for (unsigned ti = 0; ti < sizeof(timed) / sizeof(*timed); ++ti)
    {
      GuiPattern(rgba, W, H, timed[ti]);
      const GLuint gui = GuiTexture(W, H, rgba);
      double t[2][4][9];
      for (int n = 0; n < 9; ++n)
        for (int c = 0; c < 2; ++c)
        {
          double part[3];
          glFinish();
          const double t0 = Now();
          all &= GuiFrame(g, &pictures[i], gui, W, H, c ? DVBRIDGE_COVER_BARS : DVBRIDGE_COVER_MEASURE, NULL, part,
                          NULL);
          t[c][3][n] = (Now() - t0) * 1000.0;
          for (int k = 0; k < 3; ++k)
            t[c][k][n] = part[k];
        }
      for (int c = 0; c < 2; ++c)
        for (int k = 0; k < 4; ++k)
          qsort(t[c][k], 9, sizeof(double), Compare);
      printf("time: %s: %s: %.1f ms (the render with the picture %.1f, the GUI's composite %.1f, the packing %.1f); "
             "every edge with bars %.1f ms (packing %.1f) (medians of 9)\n",
             pictures[i].name, GUI_NAMES[timed[ti]], t[0][3][4], t[0][0][4], t[0][1][4], t[0][2][4], t[1][3][4],
             t[1][2][4]);
      glDeleteTextures(1, &gui);
    }
  }
  free(rgba);
  Check(all, "every frame timed is drawn and packed");
}

// the fidelity step-down levels (dvbridge_render_set_step(), DVStepDown.h) with the player information over a
// picture: the bytes at each level against those at level 0, and the time of a frame
static void StepsPart(struct gl* g, struct picture* pictures, unsigned count)
{
  uint8_t* rgba = malloc((size_t)W * H * 4);
  GuiPattern(rgba, W, H, 1);
  const GLuint gui = GuiTexture(W, H, rgba);
  uint8_t* level0 = malloc((size_t)W * H * 4);
  int all = 1;
  for (unsigned i = 0; i < count; ++i)
    for (int level = 0; level <= 3; ++level)
    {
      dvbridge_renderer_reset(g->renderer);
      dvbridge_render_set_step(g->renderer, level);
      double part[3], t[9];
      int ok = GuiFrame(g, &pictures[i], gui, W, H, DVBRIDGE_COVER_MEASURE, g->bytes, part, NULL);
      long differ = 0;
      if (!level)
        memcpy(level0, g->bytes, (size_t)W * H * 4);
      else
        for (size_t b = 0; b < (size_t)W * H * 4; ++b)
          differ += g->bytes[b] != level0[b];
      for (int n = 0; n < 9; ++n)
      {
        const double t0 = Now();
        ok &= GuiFrame(g, &pictures[i], gui, W, H, DVBRIDGE_COVER_MEASURE, NULL, part, NULL);
        t[n] = (Now() - t0) * 1000.0;
      }
      qsort(t, 9, sizeof(double), Compare);
      all &= ok;
      printf("step: %s, the player information, level %d: %ld bytes not those of level 0; %.1f ms (median of 9)\n",
             pictures[i].name, level, differ, t[4]);
    }
  dvbridge_render_set_step(g->renderer, 0);
  glDeleteTextures(1, &gui);
  free(rgba);
  free(level0);
  Check(all, "every frame of the step-down levels is drawn and packed");
}

#ifdef DVBRIDGE_RENDER_GUI_LEVELS
// The levels of the conversion under the GUI (dvbridge_render_gui_level()): every frame of BytesPart() drawn at
// level 0, at level 1 and at level 2, compared code by code: at level 1, the same codes; at level 2, where they
// differ, by one code at most, under a pixel drawn over (its luma; its chroma, under it or under the even pixel of
// its pair), and in profile 5 frames only; and the frames without GUI elements, drawn directly, the same with it
// asked for.
static long g_simpFrames, g_simpP5, g_simpDone, g_simpOtherDone, g_simpOtherChanged, g_simpCodes, g_simpLarge,
    g_simpOutside, g_simpFailed, g_simpPixels, g_l0Other, g_l1Done, g_l1Changed;

// the pixels whose codes differ between two packed frames (the lowest chroma bit of the pixels of the metadata
// packets carries their bits, which the serializer makes of what it sent before as well: the codes are compared
// without it), those apart by more than one, and those outside the pixels drawn over (pic)
static long CodesApart(const uint8_t* exact, const uint8_t* bytes, int flip, const float* pic, long* large,
                       long* outside)
{
  long changed = 0;
  for (int r = 0; r < H; ++r)
    for (int x = 0; x < W; ++x)
    {
      const size_t at = ((size_t)r * W + x) * 4;
      if (!memcmp(exact + at, bytes + at, 4))
        continue;
      const uint8_t *a = exact + at, *b = bytes + at;
      const int ya = a[1] << 4 | (a[2] & 15), yb = b[1] << 4 | (b[2] & 15);
      int ca = a[0] << 4 | a[2] >> 4, cb = b[0] << 4 | b[2] >> 4;
      const int y = flip ? H - 1 - r : r;
      if ((size_t)y * W + x < (size_t)16 * 3072)
      {
        ca >>= 1;
        cb >>= 1;
      }
      if (ya == yb && ca == cb)
        continue;
      ++changed;
      if (abs(ya - yb) > 1 || abs(ca - cb) > 1)
        ++*large;
      const int ex = x & ~1;
      const int over = pic[((size_t)y * W + x) * 4 + 3] != 2.0f;
      const int evenOver = pic[((size_t)y * W + ex) * 4 + 3] != 2.0f;
      if ((ya != yb && !over) || (ca != cb && !over && !evenOver))
        ++*outside;
    }
  return changed;
}

static void SimplifyFrame(struct gl* g, struct picture* p, GLuint gui, int w, int h, int how, uint8_t* exact,
                          float* pic)
{
  const int p5 = !strncmp(p->name, "p5-", 3);
  double part[3];
  int source = 0;
  g_how = how;
  // (all three the first frame of their stream, at the same time: the same metadata)
  const double pts = g_pts;
  dvbridge_render_gui_level(g->renderer, 0);
  dvbridge_renderer_reset(g->renderer);
  g_picture = pic;
  int ok = GuiFrame(g, p, gui, w, h, DVBRIDGE_COVER_MEASURE, exact, part, &source);
  g_picture = NULL;
  const int drawn0 = dvbridge_render_gui_drawn(g->renderer);
  g_pts = pts;
  dvbridge_render_gui_level(g->renderer, 1);
  dvbridge_renderer_reset(g->renderer);
  ok = ok && GuiFrame(g, p, gui, w, h, DVBRIDGE_COVER_MEASURE, g->bytes, part, &source);
  const int drawn1 = dvbridge_render_gui_drawn(g->renderer);
  long large1 = 0, outside1 = 0;
  const long changed1 = ok ? CodesApart(exact, g->bytes, how != 3, pic, &large1, &outside1) : 0;
  g_pts = pts;
  dvbridge_render_gui_level(g->renderer, 2);
  dvbridge_renderer_reset(g->renderer);
  ok = ok && GuiFrame(g, p, gui, w, h, DVBRIDGE_COVER_MEASURE, g->bytes, part, &source);
  const int drawn2 = dvbridge_render_gui_drawn(g->renderer);
  dvbridge_render_gui_level(g->renderer, 0);
  g_how = 0;
  ++g_simpFrames;
  g_simpFailed += !ok;
  if (!ok)
    return;
  g_simpP5 += p5;
  g_l0Other += drawn0 != 0;
  g_l1Done += p5 && drawn1 == 1;
  g_l1Changed += changed1 != 0;
  g_simpDone += p5 && drawn2 == 2;
  g_simpOtherDone += !p5 && (drawn1 != 0 || drawn2 != 0);
  long large = 0, outside = 0;
  const long changed = CodesApart(exact, g->bytes, how != 3, pic, &large, &outside);
  g_simpCodes += changed;
  g_simpLarge += large;
  g_simpOutside += outside;
  if (!p5)
    g_simpOtherChanged += changed != 0;
  for (size_t n = 0; n < (size_t)W * H; ++n)
    g_simpPixels += p5 && pic[n * 4 + 3] != 2.0f;
}

// (quick, for the mutations: the GUI of the size of the raster only; every kind of GUI and every way of
// drawing over a profile 5 picture, the player information alone over the others)
static void SimplifyPart(struct gl* g, struct picture* pictures, unsigned count, int quick)
{
  static const int SIZES[][2] = {{3840, 2160}, {1920, 1080}};
  static const int OTHER[] = {1, 2, 7};
  uint8_t* exact = malloc((size_t)W * H * 4);
  float* pic = malloc((size_t)W * H * 16);
  for (unsigned i = 0; i < count; ++i)
  {
    const int p5 = !strncmp(pictures[i].name, "p5-", 3);
    for (int s = 0; s < (quick ? 1 : 2); ++s)
    {
      const int w = SIZES[s][0], h = SIZES[s][1];
      uint8_t* rgba = malloc((size_t)w * h * 4);
      for (int k = 0; k < GUI_KINDS; ++k)
      {
        if (quick && !p5 && k != 1)
          continue;
        g_seed = 77u + (unsigned)(s * 31 + i * 7 + k);
        GuiPattern(rgba, w, h, k);
        const GLuint gui = GuiTexture(w, h, rgba);
        SimplifyFrame(g, &pictures[i], gui, w, h, 0, exact, pic);
        glDeleteTextures(1, &gui);
      }
      free(rgba);
    }
    uint8_t* rgba = malloc((size_t)W * H * 4);
    for (int how = 1; how <= 3; ++how)
      for (int oi = 0; oi < (quick ? (p5 ? 1 : 0) : 3); ++oi)
      {
        g_seed = 177u + (unsigned)(i * 7 + how * 3 + oi);
        GuiPattern(rgba, W, H, OTHER[oi]);
        const GLuint gui = GuiTexture(W, H, rgba);
        SimplifyFrame(g, &pictures[i], gui, W, H, how, exact, pic);
        glDeleteTextures(1, &gui);
      }
    free(rgba);
  }
  // the frames without GUI elements, drawn directly: the same with the simplified rounding asked for
  long directSame = 0, directFrames = 0;
  for (unsigned i = 0; i < count; ++i)
    for (int simplify = 0; simplify < 2; ++simplify)
    {
      // (both at the same time: the same metadata)
      if (simplify)
        g_pts -= 41708.0;
      struct dvbridge_gl_frame b = {0}, e = {0};
      if (!Import(g, &pictures[i], &b, &e))
        continue;
      dvbridge_render_gui_level(g->renderer, simplify ? 2 : 0);
      dvbridge_renderer_reset(g->renderer);
      g_pts += 41708.0;
      const struct dvbridge_geometry full = {W, H, 0, 0, W, H};
      const int ok = dvbridge_render_packed(g->renderer, &b.frame, pictures[i].meta, pictures[i].bytes, g_pts,
                                            pictures[i].layered ? g_pts : NAN, full, g->scanout, true) &&
                     ReadInto(g->fbo, simplify ? g->bytes : exact);
      dvbridge_render_commit(g->renderer);
      dvbridge_gl_frame_release(&e);
      dvbridge_gl_frame_release(&b);
      if (simplify)
      {
        // (the codes, without the bits of the metadata packets, as above)
        long differ = 0;
        for (size_t n = 0; ok && n < (size_t)W * H; ++n)
        {
          const uint8_t *a = exact + n * 4, *b = g->bytes + n * 4;
          const size_t raster = ((size_t)H - 1 - n / W) * W + n % W;
          const int mask = raster < (size_t)16 * 3072 ? 0xfe : 0xff;
          differ += a[1] != b[1] || (a[2] & 15) != (b[2] & 15) || a[0] != b[0] ||
                    ((a[2] >> 4) & mask) != ((b[2] >> 4) & mask);
        }
        ++directFrames;
        directSame += ok && !differ;
      }
    }
  dvbridge_render_gui_level(g->renderer, 0);
  free(exact);
  free(pic);
  printf("levels: %ld frames, %ld not drawn; at level 0, %ld drawn at another; profile 5: %ld; level 1: %ld drawn at "
         "it, %ld frames with a code changed; level 2: %ld simplified; other profiles drawn at another level %ld, "
         "changed %ld; %ld codes changed, %ld by more than one, %ld outside the pixels drawn over (of %ld drawn over "
         "in profile 5 frames); frames without GUI elements drawn directly: %ld of %ld the same\n",
         g_simpFrames, g_simpFailed, g_l0Other, g_simpP5, g_l1Done, g_l1Changed, g_simpDone, g_simpOtherDone,
         g_simpOtherChanged, g_simpCodes, g_simpLarge, g_simpOutside, g_simpPixels, directSame, directFrames);
  Check(!g_simpFailed, "every frame is drawn at the three levels");
  Check(!g_l0Other, "level 0 asked for: every frame drawn at it");
  Check(g_l1Done == g_simpP5 && !g_l1Changed, "level 1: every profile 5 frame with GUI elements drawn at it, the same codes");
  Check(g_simpDone == g_simpP5 && g_simpP5 > 0, "level 2: every profile 5 frame with GUI elements drawn the simplified way");
  Check(!g_simpOtherDone && !g_simpOtherChanged, "no frame of profile 7 FEL or 8.1 is drawn another way");
  Check(!g_simpLarge, "no code changes by more than one");
  Check(!g_simpOutside, "codes change only under the pixels drawn over");
  Check(directFrames == (long)count && directSame == directFrames, "the frames drawn directly are the same");
}
#endif

#ifdef DVBRIDGE_RENDER_GUI_LEVELS
static void MemoryPart(struct gl* g, struct picture* pictures)
{
  uint8_t* rgba = malloc((size_t)W * H * 4);
  g_seed = 5;
  GuiPattern(rgba, W, H, 1);
  const GLuint gui = GuiTexture(W, H, rgba);
  GuiPattern(rgba, W, H, 0);
  const GLuint empty = GuiTexture(W, H, rgba);
  free(rgba);
  double part[3];
  int source = 0;
  unsigned names[2], made[2];
  const struct picture* p5 = &pictures[0];
  const struct picture* fel = &pictures[3];
  dvbridge_render_gui_release(g->renderer);
  dvbridge_render_gui_targets(g->renderer, names);
  Check(!names[0] && !names[1], "memory: no target of levels 1 and 2 before they are asked for");
  // level 0: frames with GUI elements, and with PQ subtitles over a picture made whole and nothing else
  dvbridge_render_gui_level(g->renderer, 0);
  int ok = 1, drawn = 0;
  for (int how = 0; how <= 2; ++how)
  {
    g_how = how;
    ok &= GuiFrame(g, p5, how == 2 ? empty : gui, W, H, DVBRIDGE_COVER_MEASURE, NULL, part, &source);
    drawn |= dvbridge_render_gui_drawn(g->renderer);
  }
  g_how = 0;
  dvbridge_render_gui_targets(g->renderer, names);
  Check(ok && !drawn && !names[0] && !names[1],
        "memory: at level 0 nothing of levels 1 and 2 is drawn or made (PQ subtitles over a picture made whole too)");
  dvbridge_render_gui_level(g->renderer, 1);
  ok = GuiFrame(g, p5, gui, W, H, DVBRIDGE_COVER_MEASURE, NULL, part, &source);
  dvbridge_render_gui_targets(g->renderer, names);
  Check(ok && dvbridge_render_gui_drawn(g->renderer) == 1 && names[0] && !names[1],
        "memory: level 1 makes its target, and only it");
  dvbridge_render_gui_level(g->renderer, 2);
  ok = GuiFrame(g, p5, gui, W, H, DVBRIDGE_COVER_MEASURE, NULL, part, &source);
  dvbridge_render_gui_targets(g->renderer, made);
  Check(ok && dvbridge_render_gui_drawn(g->renderer) == 2 && made[0] && made[1], "memory: level 2 makes its target");
  // the level drawn is that of the frame packed: a FEL frame, a frame in the BT.2020 transport, a pack that fails
  ok = GuiFrame(g, fel, gui, W, H, DVBRIDGE_COVER_MEASURE, NULL, part, &source);
  Check(ok && dvbridge_render_gui_drawn(g->renderer) == 0, "drawn: a FEL frame after a frame at level 2, level 0");
  ok = GuiFrame(g, p5, gui, W, H, DVBRIDGE_COVER_MEASURE, NULL, part, &source) &&
       dvbridge_render_gui_drawn(g->renderer) == 2;
  dvbridge_render_use_source_transport(g->renderer, 0);
  ok = ok && GuiFrame(g, p5, gui, W, H, DVBRIDGE_COVER_MEASURE, NULL, part, &source) && !source;
  Check(ok && dvbridge_render_gui_drawn(g->renderer) == 0,
        "drawn: a frame in the BT.2020 transport after a frame at level 2, level 0");
  dvbridge_render_use_source_transport(g->renderer, 1);
  ok = GuiFrame(g, p5, gui, W, H, DVBRIDGE_COVER_MEASURE, NULL, part, &source) &&
       dvbridge_render_gui_drawn(g->renderer) == 2;
  // (the frame packed again into a raster that the source transport does not pack: refused)
  const int failed = !dvbridge_render_pack(g->renderer, g->packer, g->fbo, W / 2, H / 2, true, DVBRIDGE_COVER_NONE);
  Check(ok && failed && dvbridge_render_gui_drawn(g->renderer) == 0, "drawn: a pack that fails, level 0");
  // released: both textures deleted; made again when asked
  dvbridge_render_gui_targets(g->renderer, made);
  glFinish();
  dvbridge_render_gui_release(g->renderer);
  dvbridge_render_gui_targets(g->renderer, names);
  Check(made[0] && made[1] && !names[0] && !names[1] && !glIsTexture(made[0]) && !glIsTexture(made[1]),
        "memory: released, the textures of both targets are deleted (132.7 and 8.3 MB)");
  ok = GuiFrame(g, p5, gui, W, H, DVBRIDGE_COVER_MEASURE, NULL, part, &source);
  Check(ok && dvbridge_render_gui_drawn(g->renderer) == 2, "memory: after the release, level 2 again");
  dvbridge_render_gui_level(g->renderer, 0);
  dvbridge_render_gui_release(g->renderer);
  glDeleteTextures(1, &gui);
  glDeleteTextures(1, &empty);
}
#endif

#ifdef DVBRIDGE_RENDER_GUI_IN_PLACE_STANDARD
// ---- mode fold: standard Dolby Vision converted, Kodi's GUI composited by the packer of the converted transport as it
// packs (dvbridge_render_set_gui_in_place_standard(), dvbridge_gl_pack_gui()) against Kodi's composite into the
// picture (today's way), frame by frame on two renderers that draw the same frames: renderer 0 the composite, renderer 1
// the packer. P5GUI_FOLD_PARTS (comma separated; all but time where not set): bytes, l5, seq, threshold, reuse, level,
// lift, time.
//   bytes:     every pixel that the GUI covers neither at itself nor at the even pixel of its pair (the GUI's alpha
//              sampled as the composite samples it is 0 at both) the same 4 bytes; under the GUI the largest difference
//              of the luma and chroma codes (the chroma of the pixels that carry the metadata without its bit 0); the
//              metadata packets and the level 5 block sent the same. Six pictures, GUI drawings at 3840x2160,
//              1920x1080, 2560x1440 and 1280x720, the whole raster and a scope picture with bars;
//   l5:        the level 5 block of a frame measured (DVBRIDGE_COVER_MEASURE) with GUIs over and beside the bars of a
//              scope picture, the same with both;
//   seq:       an OSD that covers the bars coming in and going out (its opacity frame by frame), measured and with the
//              box of what is drawn (a frame ahead): every frame as above;
//   threshold: a GUI texture of floats whose alphas lie around the bounds at which the composite's blend leaves the
//              picture's alpha at 2 (COVER_GUI): the composite draws over (alpha not 2) where the bounds say, and the
//              edges measured the same;
//   reuse:     a picture drawn again under the GUI (a pause): taken again without a copy where the packer composites,
//              the same bytes as with the reuse off, also where PQ subtitles give the composite back for a frame;
//   level:     the source transport at level 1 of the conversion under the GUI (dvguilevel): the frames that go out
//              converted take the packer's composite, the others are as before;
//   lift:      the black lifted, and another GUI white and tone curve;
//   time:      the render, the composite and the packing of a frame, and of a frame drawn again, both ways.
// Mode foldsource (3.0.1): the same of the source transport, whose packer composites the GUI itself without the picture
// of pass 3 (dvbridge_render_set_gui_in_place()), measured from the GUI texture (dvbridge_source_cover_gui()): the
// pictures in YCbCr (profiles 7 and 8) so, those of profile 5 as before; time against the composite with the GUI cache.
static int g_foldSource;
static uint64_t g_foldKey; // (time) the key of the composite of renderer 0, for the GUI cache
static float g_foldPeak = 203.0f / 10000.0f; // the GUI white of the composite (u_pqPeak) and the packer
static float g_foldGamma = 0.0f;              // its tone curve (u_guiGamma: 0 the sRGB EOTF)
static const char* g_foldParts;

static int FoldAsked(const char* part)
{
  return !g_foldParts ? strcmp(part, "time") != 0 : Listed(g_foldParts, part);
}

struct fold_gl
{
  struct dvbridge_renderer* r[2];
  GLuint fb[2], fbOf[2];
};

struct fold_frame
{
  int packed, inplace, source, drawn, reused, kept;
  unsigned sent[4];
  unsigned count;
  uint32_t packets[512];
  double ms[3];
};

// one frame as Kodi draws it with renderer k: its GUI composited by Kodi's composite (fold 0) or, where the frame takes
// it, by the packer (fold 1; CDVBridgeGLES::SetDrawnOver() asks, CompositeGui() is left out where the bridge took it);
// subs: PQ subtitles drawn into the picture first (BeginDVBridgeHDROverlays(): the picture made whole, the composite
// given back); box: the box of what is drawn for DVBRIDGE_COVER_BOX; picture: the picture read back after the
// composite (RGBA32F, its first row the top), if given
static struct fold_frame FoldFrame(struct gl* g, struct fold_gl* f, int k, const struct picture* p, double pts,
                                   const struct dvbridge_geometry* geometry, GLuint gui, int w, int h, int fold,
                                   int subs, int cover, const int box[4], uint8_t* bytes, float* picture)
{
  struct fold_frame out;
  memset(&out, 0, sizeof(out));
  struct dvbridge_renderer* r = f->r[k];
  struct dvbridge_gl_frame b = {0}, e = {0};
  if (!Import(g, p, &b, &e))
    return out;
  // (a picture read back is made whole: in the source transport only its tiles under the GUI are made otherwise)
  dvbridge_render_set_drawn(r, g_foldSource && picture ? 0 : gui, w, h);
  dvbridge_render_set_gui_in_place_standard(r, gui && fold ? g_foldPeak : 0.0f, g_foldGamma);
  if (g_foldKey && !fold && dvbridge_render_set_drawn_key)
    dvbridge_render_set_drawn_key(r, g_foldKey);
  if (g_foldSource)
    dvbridge_render_set_gui_in_place(r, gui && fold ? g_foldPeak : 0.0f, g_foldGamma);
  glFinish();
  double t0 = Now();
  int ok = dvbridge_render_rgb(r, &b.frame, p->meta, p->bytes, pts, p->layered ? pts : NAN, *geometry);
  glFinish();
  out.ms[0] = (Now() - t0) * 1000.0;
  out.reused = ok && dvbridge_render_reused(r);
  pl_tex tex = ok ? dvbridge_render_texture(r) : NULL;
  const GLuint id = tex ? pl_opengl_unwrap(g->gl->gpu, tex, NULL, NULL, NULL) : 0;
  ok = ok && id;
  if (ok && id != f->fbOf[k])
  {
    glDeleteFramebuffers(1, &f->fb[k]);
    f->fb[k] = FramebufferOf(id);
    f->fbOf[k] = id;
  }
  ok = ok && f->fb[k];
  out.source = ok && dvbridge_render_source(r, NULL);
  if (ok && subs)
  {
    ok = dvbridge_render_complete(r);
    Rect(f->fb[k], 700, 1500, 3100, 2100, 0.7f, 0.7f, 0.2f, 0.8f);
    dvbridge_render_texture_drawn(r);
  }
  out.inplace = ok && dvbridge_render_gui_in_place(r);
  t0 = Now();
  if (ok && gui && !out.inplace)
  {
    KodiComposite(f->fb[k], gui, w, h);
    dvbridge_render_texture_drawn(r);
  }
  glFinish();
  out.ms[1] = (Now() - t0) * 1000.0;
  if (ok && picture)
  {
    glBindFramebuffer(GL_FRAMEBUFFER, f->fb[k]);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, picture);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }
  if (ok && box)
    dvbridge_render_set_cover_box(r, box, false);
  t0 = Now();
  ok = ok && dvbridge_render_pack(r, g->packer, g->fbo, W, H, true, cover);
  glFinish();
  out.ms[2] = (Now() - t0) * 1000.0;
  if (ok && bytes)
    ok = ReadInto(g->fbo, bytes);
  if (ok)
  {
    const struct dvbridge_candidate* c = dvbridge_render_candidate(r);
    ok = dvbridge_sent_blocks(c, NULL, 0, out.sent) >= 0;
    const uint32_t* words = dvbridge_packets(c, &out.count);
    ok = ok && words && out.count >= 1 && out.count <= 16;
    if (ok)
      memcpy(out.packets, words, (size_t)out.count * 32 * sizeof(uint32_t));
  }
  out.drawn = ok ? dvbridge_render_gui_drawn(r) : -1;
  out.kept = dvbridge_render_kept(r);
  ok = ok && dvbridge_render_commit(r);
  dvbridge_gl_frame_release(&e);
  dvbridge_gl_frame_release(&b);
  out.packed = ok;
  return out;
}

// the alpha of a GUI texture sampled where the composite samples it, for every pixel of the raster (row 0 the top)
static const char ALPHA_FRAGMENT[] =
    "#version 300 es\nprecision highp float;\nuniform highp sampler2D gui;\nout vec4 color;\n"
    "void main() {\n"
    " ivec2 p = ivec2(gl_FragCoord.xy);\n"
    " color = vec4(textureLod(gui, vec2((float(p.x) + 0.5) / 3840.0, 1.0 - (float(p.y) + 0.5) / 2160.0), 0.0).a,"
    " 0.0, 0.0, 1.0);\n}\n";
static GLuint g_alphaProgram, g_alphaTexture, g_alphaFb;

static int GuiAlpha(GLuint gui, float* rgba, float* ga)
{
  if (!g_alphaProgram)
  {
    g_alphaProgram = Program(FS_VERTEX, ALPHA_FRAGMENT);
    glGenTextures(1, &g_alphaTexture);
    glBindTexture(GL_TEXTURE_2D, g_alphaTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, W, H);
    glBindTexture(GL_TEXTURE_2D, 0);
    g_alphaFb = FramebufferOf(g_alphaTexture);
    if (!g_vao)
      glGenVertexArrays(1, &g_vao);
  }
  if (!g_alphaProgram || !g_alphaFb)
    return 0;
  glBindFramebuffer(GL_FRAMEBUFFER, g_alphaFb);
  glViewport(0, 0, W, H);
  glDisable(GL_BLEND);
  glDisable(GL_SCISSOR_TEST);
  glUseProgram(g_alphaProgram);
  glBindVertexArray(g_vao);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, gui);
  glBindSampler(0, 0);
  glUniform1i(glGetUniformLocation(g_alphaProgram, "gui"), 0);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, rgba);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glUseProgram(0);
  glBindVertexArray(0);
  glBindTexture(GL_TEXTURE_2D, 0);
  for (size_t i = 0; i < (size_t)W * H; ++i)
    ga[i] = rgba[i * 4];
  return glGetError() == GL_NO_ERROR;
}

// the bounds of COVER_GUI (dvbridge_source.c): the composite leaves the picture's alpha of 2 not 2 at a sample of alpha g
static int Covers(float g)
{
  if (g == 0.0f)
    return 0;
  const float a = g * g;
  return a > 0x1p-25f && !(a >= 0x1p-24f && a < 0x1.8p-24f);
}

struct fold_diff
{
  long plain, plainDiffer, under, underDiffer;
  int lumaMax, chromaMax;
};

// the bytes of the two packs of a frame (packed with their rows the other way up: framebuffer row r is raster row
// 2159 - r), against the GUI's alpha ga
static void FoldCompare(const uint8_t* a, const uint8_t* b, const float* ga, unsigned packets, struct fold_diff* d)
{
  for (int r = 0; r < H; ++r)
  {
    const int y = H - 1 - r;
    for (int x = 0; x < W; ++x)
    {
      const size_t i = ((size_t)r * W + x) * 4;
      const int covered = ga[(size_t)y * W + x] != 0.0f || ga[(size_t)y * W + (x & ~1)] != 0.0f;
      const int same = !memcmp(a + i, b + i, 4);
      if (!covered)
      {
        ++d->plain;
        d->plainDiffer += !same;
        continue;
      }
      ++d->under;
      d->underDiffer += !same;
      const int ya = a[i + 1] << 4 | (a[i + 2] & 15), yb = b[i + 1] << 4 | (b[i + 2] & 15);
      int ca = a[i] << 4 | a[i + 2] >> 4, cb = b[i] << 4 | b[i + 2] >> 4;
      if ((unsigned)y * W + (unsigned)x < 3072u * packets)
      {
        ca >>= 1;
        cb >>= 1;
      }
      const int dy = abs(ya - yb), dc = abs(ca - cb);
      d->lumaMax = dy > d->lumaMax ? dy : d->lumaMax;
      d->chromaMax = dc > d->chromaMax ? dc : d->chromaMax;
    }
  }
}

static uint8_t* g_foldBytes[2];
static float *g_foldFloats, *g_foldAlpha;
static struct fold_diff g_foldTotal;
static long g_foldFrames, g_foldInPlace;

// a frame on both renderers, compared: what is checked and said of it in what
static int FoldPair(struct gl* g, struct fold_gl* f, const struct picture* p, double pts,
                    const struct dvbridge_geometry* geometry, GLuint gui, int w, int h, int cover, const int box[4],
                    int alphaKnown, const char* what, struct fold_frame out[2])
{
  if (!alphaKnown && !GuiAlpha(gui, g_foldFloats, g_foldAlpha))
  {
    Check(0, "fold: the alpha of the GUI read back");
    return 0;
  }
  for (int k = 0; k < 2; ++k)
    out[k] = FoldFrame(g, f, k, p, pts, geometry, gui, w, h, k, 0, cover, box, g_foldBytes[k], NULL);
  struct fold_diff d;
  memset(&d, 0, sizeof(d));
  const int packed = out[0].packed && out[1].packed;
  if (packed)
    FoldCompare(g_foldBytes[0], g_foldBytes[1], g_foldAlpha, out[0].count, &d);
  const int sameMeta = packed && out[0].count == out[1].count &&
                       !memcmp(out[0].packets, out[1].packets, (size_t)out[0].count * 32 * sizeof(uint32_t));
  const int sameL5 = packed && !memcmp(out[0].sent, out[1].sent, sizeof(out[0].sent));
  // (the packer composites only a frame that goes out converted; one in the source transport as before)
  const int affine = strncmp(p->name, "p5", 2) != 0;
  const int way = g_foldSource ? out[0].source && out[1].source && !out[0].inplace && out[1].inplace == affine
                  : out[1].source ? !out[1].inplace && !out[0].inplace
                                  : out[1].inplace && !out[0].inplace;
  const int ok = packed && way && sameMeta && sameL5 && !d.plainDiffer && d.lumaMax <= 1 && d.chromaMax <= 1 &&
                 out[0].drawn == out[1].drawn;
  char line[768];
  snprintf(line, sizeof(line),
           "fold: %s: %s, packer's composite %d; not under the GUI %ld pixels, %ld differ; under it %ld, %ld differ, "
           "luma %d and chroma %d codes apart at most; metadata the same %d, level 5 sent %u %u %u %u (%s); "
           "level drawn %d %d",
           what, out[1].source ? "source transport" : "converted", out[1].inplace, d.plain, d.plainDiffer, d.under,
           d.underDiffer, d.lumaMax, d.chromaMax, sameMeta, out[1].sent[0], out[1].sent[1], out[1].sent[2],
           out[1].sent[3], sameL5 ? "the same" : "DIFFERS", out[0].drawn, out[1].drawn);
  Check(ok, line);
  g_foldTotal.plain += d.plain;
  g_foldTotal.plainDiffer += d.plainDiffer;
  g_foldTotal.under += d.under;
  g_foldTotal.underDiffer += d.underDiffer;
  g_foldTotal.lumaMax = d.lumaMax > g_foldTotal.lumaMax ? d.lumaMax : g_foldTotal.lumaMax;
  g_foldTotal.chromaMax = d.chromaMax > g_foldTotal.chromaMax ? d.chromaMax : g_foldTotal.chromaMax;
  ++g_foldFrames;
  g_foldInPlace += out[1].inplace;
  return ok;
}

static void FoldReset(struct fold_gl* f)
{
  for (int k = 0; k < 2; ++k)
    dvbridge_renderer_reset(f->r[k]);
}

// an alpha scaled by s of 255 (a fade), at least 1 where neither is 0
static void FoldFade(uint8_t* rgba, int w, int h, int s)
{
  for (size_t i = 0; i < (size_t)w * h; ++i)
  {
    const int a = rgba[i * 4 + 3];
    int v = (a * s + 127) / 255;
    if (a && s && !v)
      v = 1;
    rgba[i * 4 + 3] = (uint8_t)v;
  }
}

static const struct dvbridge_geometry FOLD_WHOLE = {W, H, 0, 0, W, H};
static const struct dvbridge_geometry FOLD_SCOPE = {W, H, 0, 276, W, 1608, {0, 276, W, 1884}};

static const char* FoldName(int k)
{
  return k == 9 ? "a menu over the whole screen (Home)"
                : k == 10 ? "a dialog over a dimmed screen" : k >= 0 && k < GUI_KINDS ? GUI_NAMES[k] : "?";
}

static void FoldBytes(struct gl* g, struct fold_gl* f, struct picture* pictures, unsigned count)
{
  static const struct
  {
    int w, h;
    int kinds[8];
  } SETS[] = {{3840, 2160, {1, 2, 3, 5, 7, 9, 10, -1}},
              {1920, 1080, {1, 3, 4, 6, 7, 8, -1}},
              {2560, 1440, {3, 7, -1}},
              {1280, 720, {3, -1}}};
  uint8_t* rgba = malloc((size_t)W * H * 4);
  for (unsigned i = 0; i < count; ++i)
    for (unsigned s = 0; s < sizeof(SETS) / sizeof(*SETS); ++s)
      for (int j = 0; SETS[s].kinds[j] >= 0; ++j)
      {
        const int w = SETS[s].w, h = SETS[s].h, k = SETS[s].kinds[j];
        g_seed = 991u + (unsigned)(i * 37 + s * 11 + k);
        GuiPattern(rgba, w, h, k);
        const GLuint gui = GuiTexture(w, h, rgba);
        // the whole raster; and a scope picture with bars, for some
        const int scopes = (i == 3 || i == 5) && (k == 3 || k == 9) && w != 2560 && w != 1280;
        for (int sc = 0; sc <= scopes; ++sc)
        {
          FoldReset(f);
          char what[200];
          snprintf(what, sizeof(what), "%s, %s at %dx%d%s", pictures[i].name, FoldName(k), w, h,
                   sc ? ", a scope picture with bars" : "");
          struct fold_frame out[2];
          FoldPair(g, f, &pictures[i], g_pts += 41708.0, sc ? &FOLD_SCOPE : &FOLD_WHOLE, gui, w, h,
                   DVBRIDGE_COVER_MEASURE, NULL, sc, what, out);
        }
        glDeleteTextures(1, &gui);
      }
  free(rgba);
}

// the level 5 block measured, as CoverPart() draws its cases (and a menu over the whole screen): a frame with nothing
// drawn over it first, then the GUI
static void FoldL5(struct gl* g, struct fold_gl* f, const struct picture* p)
{
  static const struct
  {
    double r[2][4];
    int rects, kind;
    uint8_t alpha;
    const char* what;
  } cases[] = {
      {{{0}}, 0, 0, 0, "nothing drawn"},
      {{{0.25, 800 / 1080.0, 0.75, 860 / 1080.0}}, 1, 0, 255, "a subtitle inside the picture"},
      {{{0.25, 902 / 1080.0, 0.75, 912 / 1080.0}}, 1, 0, 255, "a subtitle 60 rows of the raster above the bottom bar"},
      {{{0.25, 980 / 1080.0, 0.75, 1040 / 1080.0}}, 1, 0, 255, "a subtitle in the bottom bar"},
      {{{0.7, 0.02, 0.95, 0.1}}, 1, 0, 255, "a notice over the top bar"},
      {{{0.6, 0.2, 0.95, 0.3}}, 1, 0, 200, "a notice inside the picture, translucent"},
      {{{0, 0, 1, 0.08}, {0, 0.9, 1, 1}}, 2, 0, 255, "an OSD, a bar at the top and one at the bottom over the bars"},
      {{{0, 0, 1, 1}}, 1, 0, 128, "a dimmed screen"},
      {{{0}}, 0, 9, 0, "a menu over the whole screen (Home)"},
      {{{0}}, 0, 10, 0, "a dialog over a dimmed screen"},
      {{{0, 0.126, 1, 0.128}}, 1, 0, 1, "a line of opacity 1 of 255 at the top edge of the picture"},
  };
  static const int sizes[2][2] = {{1920, 1080}, {3840, 2160}};
  uint8_t* rgba = malloc((size_t)W * H * 4);
  for (int si = 0; si < 2; ++si)
    for (unsigned ci = 0; ci < sizeof(cases) / sizeof(*cases); ++ci)
    {
      const int w = sizes[si][0], h = sizes[si][1];
      memset(rgba, 0, (size_t)w * h * 4);
      if (cases[ci].kind)
        GuiPattern(rgba, w, h, cases[ci].kind);
      for (int k = 0; k < cases[ci].rects; ++k)
        GuiRect(rgba, w, h, cases[ci].r[k][0], cases[ci].r[k][1], cases[ci].r[k][2], cases[ci].r[k][3], 255, 255,
                255, cases[ci].alpha);
      const GLuint gui = GuiTexture(w, h, rgba);
      FoldReset(f);
      // (settled 3 s after the last frame, nothing held: as CoverPart())
      g_pts += 3e6;
      for (int k = 0; k < 2; ++k)
        FoldFrame(g, f, k, p, g_pts, &FOLD_SCOPE, 0, w, h, k, 0, DVBRIDGE_COVER_NONE, NULL, NULL, NULL);
      char what[200];
      snprintf(what, sizeof(what), "level 5, %s, %s at %dx%d", p->name, cases[ci].what, w, h);
      struct fold_frame out[2];
      FoldPair(g, f, p, g_pts += 41708.0, &FOLD_SCOPE, gui, w, h, DVBRIDGE_COVER_MEASURE, NULL, 0, what, out);
      glDeleteTextures(1, &gui);
    }
  free(rgba);
}

// (the source transport) a frame whose GUI was composited into the picture over its bars (PQ subtitles asked for the
// whole picture), then one whose GUI is read in place and draws nothing over them: what was in the picture before is
// not of this frame, whose picture was not made
static void FoldStale(struct gl* g, struct fold_gl* f, const struct picture* p)
{
  uint8_t* rgba = malloc((size_t)1920 * 1080 * 4);
  GLuint gui[2];
  for (int i = 0; i < 2; ++i)
  {
    memset(rgba, 0, (size_t)1920 * 1080 * 4);
    if (i == 0)
    {
      GuiRect(rgba, 1920, 1080, 0, 0, 1, 0.08, 255, 255, 255, 255);
      GuiRect(rgba, 1920, 1080, 0, 0.9, 1, 1, 255, 255, 255, 255);
    }
    else
      GuiRect(rgba, 1920, 1080, 0.25, 800 / 1080.0, 0.75, 860 / 1080.0, 255, 255, 255, 255);
    gui[i] = GuiTexture(1920, 1080, rgba);
  }
  FoldReset(f);
  g_pts += 3e6;
  for (int k = 0; k < 2; ++k)
    FoldFrame(g, f, k, p, g_pts, &FOLD_SCOPE, gui[0], 1920, 1080, k, 1, DVBRIDGE_COVER_MEASURE, NULL, NULL, NULL);
  struct fold_frame out[2];
  g_pts += 3e6;
  FoldPair(g, f, p, g_pts, &FOLD_SCOPE, gui[1], 1920, 1080, DVBRIDGE_COVER_MEASURE, NULL, 0,
           "a subtitle inside the picture after a frame with an OSD drawn into the picture over the bars", out);
  glDeleteTextures(2, gui);
  free(rgba);
}

// an OSD over the bars coming in and going out, frame after frame, measured; then the same with the box of what is
// drawn (frames presented a frame ahead), and frames with nothing over them after it
static void FoldSequence(struct gl* g, struct fold_gl* f, const struct picture* p)
{
  static const int FADE[] = {0, 1, 8, 32, 96, 160, 255, 255, 160, 96, 32, 8, 1, 0};
  uint8_t* rgba = malloc((size_t)W * H * 4);
  static const int box[4] = {0, 0, W, H};
  for (int how = 0; how < 2; ++how)
  {
    FoldReset(f);
    for (unsigned n = 0; n < sizeof(FADE) / sizeof(*FADE) + 3; ++n)
    {
      const int s = n < sizeof(FADE) / sizeof(*FADE) ? FADE[n] : -1;
      char what[160];
      if (s < 0)
      {
        // nothing over the picture: the frames of both renderers the same bytes and blocks
        struct fold_frame out[2];
        g_pts += 41708.0;
        for (int k = 0; k < 2; ++k)
          out[k] = FoldFrame(g, f, k, p, g_pts, &FOLD_SCOPE, 0, 0, 0, k, 0, DVBRIDGE_COVER_NONE, NULL,
                             g_foldBytes[k], NULL);
        snprintf(what, sizeof(what), "fold: the OSD gone (%s), frame %u: the same bytes and level 5 (%u %u %u %u)",
                 how ? "a frame ahead" : "measured", n, out[1].sent[0], out[1].sent[1], out[1].sent[2],
                 out[1].sent[3]);
        Check(out[0].packed && out[1].packed && !memcmp(g_foldBytes[0], g_foldBytes[1], (size_t)W * H * 4) &&
                  !memcmp(out[0].sent, out[1].sent, sizeof(out[0].sent)),
              what);
        continue;
      }
      memset(rgba, 0, (size_t)1920 * 1080 * 4);
      GuiRect(rgba, 1920, 1080, 0, 0, 1, 0.08, 10, 10, 10, 160);
      GuiRect(rgba, 1920, 1080, 0, 0.8, 1, 1, 10, 10, 10, 200);
      GuiRect(rgba, 1920, 1080, 0.05, 0.9, 0.7, 0.91, 230, 230, 230, 255);
      FoldFade(rgba, 1920, 1080, s);
      const GLuint gui = GuiTexture(1920, 1080, rgba);
      snprintf(what, sizeof(what), "the OSD %s (%s), frame %u, opacity %d of 255", n < 7 ? "coming in" : "going out",
               how ? "a frame ahead, the box of what is drawn" : "measured", n, s);
      struct fold_frame out[2];
      FoldPair(g, f, p, g_pts += 41708.0, &FOLD_SCOPE, gui, 1920, 1080,
               how ? DVBRIDGE_COVER_BOX : DVBRIDGE_COVER_MEASURE, how ? box : NULL, 0, what, out);
      glDeleteTextures(1, &gui);
    }
  }
  free(rgba);
}

// a GUI texture of floats (3840x2160, nearest texel) with alphas around the bounds of COVER_GUI, each over a block of 4
// x 3 texels (4 x 4 in the bottom bar), so that a pixel inside a block takes that alpha however the sampler rounds a
// coordinate at a texel's centre (zink on lavapipe takes the next texel at some centres, and not at the same ones for
// the composite's interpolated coordinate and for one computed in a shader): every pixel inside a block is drawn over
// by Kodi's composite (its alpha left other than 2) exactly where the bounds say (Covers()), no pixel away from the
// blocks is, and the edges measured from the texture are those measured on the picture. Row 100: a ramp of 960 alphas,
// a from 2^-27 to 2^-23; row 150: each bound of a and the three floats of g either side of it (c 1: only the alphas
// that leave 2, and a block that does not in the bottom bar)
static void FoldBlock(float* t, int x0, int y0, int w, int h, float g)
{
  for (int y = y0; y < y0 + h; ++y)
    for (int x = x0; x < x0 + w; ++x)
    {
      // (rows from the top of the GUI as laid out, which the composite puts on the same rows of the raster)
      float* p = t + ((size_t)(H - 1 - y) * W + x) * 4;
      p[0] = p[1] = p[2] = 1.0f;
      p[3] = g;
    }
}

static void FoldThreshold(struct gl* g, struct fold_gl* f, const struct picture* p)
{
  float* t = malloc((size_t)W * H * 16);
  float* picture = malloc((size_t)W * H * 16);
  signed char* want = malloc((size_t)W * H);
  static const float bounds[3] = {0x1p-25f, 0x1p-24f, 0x1.8p-24f};
  for (int c = 0; c < 2; ++c)
  {
    memset(t, 0, (size_t)W * H * 16);
    // want: 1 drawn over, 0 not, -1 not judged (the edge of a block, and the texels next to it)
    memset(want, 0, (size_t)W * H);
    long inside[2] = {0, 0};
    int blocks = 0;
    struct
    {
      int x, y, w, h;
      float g;
    } b[1024];
    for (int k = 0; k < 960; ++k)
    {
      float gv;
      if (c == 0)
        gv = exp2f(-13.5f + 2.0f * (float)k / 959.0f);
      else
      {
        // a from 2^-26 to 2^-25, and from 2^-24 to 1.49 2^-24: alphas that leave 2, each moved down to one that does
        const float a = k < 480 ? 0x1p-26f * (1.0f + (float)k / 479.0f)
                                : 0x1p-24f * (1.0f + 0.49f * (float)(k - 480) / 479.0f);
        gv = sqrtf(a);
        while (Covers(gv))
          gv = nextafterf(gv, 0.0f);
      }
      b[blocks++] = (__typeof__(b[0])){4 * k, 99, 4, 3, gv};
    }
    int n = 0;
    for (int i = 0; i < 3; ++i)
    {
      float gv = sqrtf(bounds[i]);
      for (int u = 0; u < 3; ++u)
        gv = nextafterf(gv, 0.0f);
      for (int u = 0; u < 7; ++u, gv = nextafterf(gv, 1.0f))
        if (c == 0 || !Covers(gv))
          b[blocks++] = (__typeof__(b[0])){8 * n++, 149, 4, 3, gv};
    }
    if (c == 1)
    {
      float gv = sqrtf(0x1.8p-25f);
      while (!Covers(gv))
        gv = nextafterf(gv, 1.0f);
      b[blocks++] = (__typeof__(b[0])){1900, 1999, 4, 4, gv};
    }
    for (int i = 0; i < blocks; ++i)
    {
      FoldBlock(t, b[i].x, b[i].y, b[i].w, b[i].h, b[i].g);
      for (int y = b[i].y - 1; y <= b[i].y + b[i].h; ++y)
        for (int x = b[i].x - 1; x <= b[i].x + b[i].w; ++x)
          if (x >= 0 && y >= 0 && x < W && y < H)
            want[(size_t)y * W + x] = -1;
    }
    for (int i = 0; i < blocks; ++i)
      for (int y = b[i].y + 1; y < b[i].y + b[i].h - 1; ++y)
        for (int x = b[i].x + 1; x < b[i].x + b[i].w - 1; ++x)
        {
          want[(size_t)y * W + x] = (signed char)Covers(b[i].g);
          ++inside[Covers(b[i].g)];
        }
    GLuint gui = 0;
    glGenTextures(1, &gui);
    glBindTexture(GL_TEXTURE_2D, gui);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, W, H, 0, GL_RGBA, GL_FLOAT, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
    FoldReset(f);
    struct fold_frame out[2];
    g_pts += 3e6;
    for (int k = 0; k < 2; ++k)
      out[k] = FoldFrame(g, f, k, p, g_pts, &FOLD_SCOPE, 0, W, H, k, 0, DVBRIDGE_COVER_NONE, NULL, NULL, NULL);
    // the composite's picture (renderer 0), and the frame measured both ways
    g_pts += 41708.0;
    for (int k = 0; k < 2; ++k)
      out[k] = FoldFrame(g, f, k, p, g_pts, &FOLD_SCOPE, gui, W, H, k, 0, DVBRIDGE_COVER_MEASURE, NULL, NULL,
                         k ? NULL : picture);
    long mismatched = 0, away = 0;
    for (size_t i = 0; i < (size_t)W * H; ++i)
    {
      const int composite = picture[i * 4 + 3] != 2.0f;
      away += want[i] == 0;
      if (want[i] >= 0 && composite != want[i] && ++mismatched <= 8)
        printf("fold: threshold %d: pixel %zu, %zu: the composite left %a, the bounds say %s\n", c, i % W, i / W,
               picture[i * 4 + 3], want[i] ? "drawn over" : "not drawn over");
    }
    char line[600];
    snprintf(line, sizeof(line),
             "fold: threshold %d: %d blocks; inside them %ld pixels of an alpha whose blend leaves 2 and %ld of one "
             "that does not, %ld pixels away from them; %ld where the composite and the bounds differ; level 5 "
             "measured %u %u %u %u and %u %u %u %u (%s), packer's composite %d",
             c, blocks, inside[0], inside[1], away, mismatched, out[0].sent[0], out[0].sent[1], out[0].sent[2],
             out[0].sent[3], out[1].sent[0], out[1].sent[1], out[1].sent[2], out[1].sent[3],
             memcmp(out[0].sent, out[1].sent, sizeof(out[0].sent)) ? "DIFFER" : "the same", out[1].inplace);
    Check(out[0].packed && out[1].packed && out[1].inplace && !mismatched && inside[0] > 0 &&
              (c == 1 || inside[1] > 0) && !memcmp(out[0].sent, out[1].sent, sizeof(out[0].sent)) &&
              // (c 0: the top bar drawn over, not the bottom one, from row 99: 84, a step of 32 rows of the bar's 276
              // that holds it; c 1: the bottom bar drawn over, not the top one, down to row 2002, of the block of 16
              // that ends at 2016: 116, the step of 32 rows that holds it)
              out[0].sent[2] == (c ? 276u : 84u) && out[0].sent[3] == (c ? 116u : 276u),
          line);
    glDeleteTextures(1, &gui);
  }
  free(t);
  free(picture);
  free(want);
}

// a picture drawn again under the GUI (a pause): the reuse on (renderer 1) against off (renderer 0), the same frames
static void FoldReuse(struct gl* g, struct fold_gl* f, const struct picture* p)
{
  uint8_t* rgba = malloc((size_t)1920 * 1080 * 4);
  GuiPattern(rgba, 1920, 1080, 1);
  const GLuint gui = GuiTexture(1920, 1080, rgba);
  // fold: the packer's composite in each frame; subs: the frame whose PQ subtitles give the composite back
  static const struct
  {
    int fold, subs[4];
    int reused[4], kept;
    const char* what;
  } runs[] = {
      {1, {0, 0, 0, 0}, {0, 1, 1, 1}, 0, "the packer's composite in every frame"},
      {1, {0, 1, 0, 0}, {0, 1, 0, 1}, 0, "the packer's composite, PQ subtitles in the second frame"},
      {0, {0, 0, 0, 0}, {0, 0, 1, 1}, 1, "Kodi's composite (as before: a copy kept)"},
  };
  for (unsigned ri = 0; ri < sizeof(runs) / sizeof(*runs); ++ri)
  {
    FoldReset(f);
    dvbridge_render_allow_reuse(f->r[0], false);
    dvbridge_render_allow_reuse(f->r[1], true);
    g_pts += 41708.0;
    int same = 1, packed = 1, reused[4] = {0}, kept = 0;
    for (int n = 0; n < 4; ++n)
    {
      struct fold_frame out[2];
      for (int k = 0; k < 2; ++k)
        out[k] = FoldFrame(g, f, k, p, g_pts, &FOLD_SCOPE, gui, 1920, 1080, runs[ri].fold, runs[ri].subs[n],
                           DVBRIDGE_COVER_MEASURE, NULL, g_foldBytes[k], NULL);
      packed &= out[0].packed && out[1].packed && out[1].inplace == (runs[ri].fold && !runs[ri].subs[n]);
      same &= !memcmp(g_foldBytes[0], g_foldBytes[1], (size_t)W * H * 4) &&
              !memcmp(out[0].sent, out[1].sent, sizeof(out[0].sent));
      reused[n] = out[1].reused;
      kept = out[1].kept;
    }
    char line[400];
    snprintf(line, sizeof(line),
             "fold: reuse, %s: the same bytes and level 5 as with the reuse off %d; taken again %d %d %d %d (want %d %d "
             "%d %d); a copy kept %d (want %d)",
             runs[ri].what, same, reused[0], reused[1], reused[2], reused[3], runs[ri].reused[0], runs[ri].reused[1],
             runs[ri].reused[2], runs[ri].reused[3], kept, runs[ri].kept);
    // (the source transport keeps no copy, and takes its planes again in its own way)
    Check(packed && same &&
              (g_foldSource || (!memcmp(reused, runs[ri].reused, sizeof(reused)) && kept == runs[ri].kept)),
          line);
  }
  dvbridge_render_allow_reuse(f->r[0], true);
  glDeleteTextures(1, &gui);
  free(rgba);
}

static void FoldTime(struct gl* g, struct fold_gl* f, struct picture* pictures, const unsigned* which, unsigned n)
{
  static const int kinds[] = {1, 3, 5, 9};
  uint8_t* rgba = malloc((size_t)1920 * 1080 * 4);
  for (unsigned i = 0; i < n; ++i)
    for (unsigned ki = 0; ki < sizeof(kinds) / sizeof(*kinds); ++ki)
      for (int sc = 0; sc < 2; ++sc)
      {
        GuiPattern(rgba, 1920, 1080, kinds[ki]);
        const GLuint gui = GuiTexture(1920, 1080, rgba);
        // [way][part: render, composite, packing, all][repetition]; then the same picture drawn again (a pause)
        double t[2][2][4][7];
        for (int again = 0; again < 2; ++again)
        {
          FoldReset(f);
          for (int rep = 0; rep < 7 + 1; ++rep)
          {
            if (!again || rep == 0)
              g_pts += 41708.0;
            for (int k = 0; k < 2; ++k)
            {
              const double t0 = Now();
              const struct fold_frame out =
                  FoldFrame(g, f, k, &pictures[which[i]], g_pts, sc ? &FOLD_SCOPE : &FOLD_WHOLE, gui, 1920, 1080, k,
                            0, DVBRIDGE_COVER_MEASURE, NULL, NULL, NULL);
              const double all = (Now() - t0) * 1000.0;
              if (rep == 0)
                continue; // (the first: the program cache, and for a pause the frame that is drawn)
              for (int part = 0; part < 3; ++part)
                t[again][k][part][rep - 1] = out.ms[part];
              t[again][k][3][rep - 1] = all;
            }
          }
        }
        for (int a = 0; a < 2; ++a)
          for (int k = 0; k < 2; ++k)
            for (int part = 0; part < 4; ++part)
              qsort(t[a][k][part], 7, sizeof(double), Compare);
        for (int a = 0; a < 2; ++a)
          printf("time: %s, %s%s%s: Kodi's composite %.1f ms (render %.1f, composite %.1f, packing %.1f); the packer's "
                 "%.1f ms (render %.1f, packing %.1f) (medians of 7)\n",
                 pictures[which[i]].name, FoldName(kinds[ki]), sc ? ", scope picture" : "",
                 a ? ", the picture drawn again" : "", t[a][0][3][3], t[a][0][0][3], t[a][0][1][3], t[a][0][2][3],
                 t[a][1][3][3], t[a][1][0][3], t[a][1][2][3]);
        glDeleteTextures(1, &gui);
      }
  free(rgba);
}

static void FoldPart(struct gl* g, struct picture* pictures, unsigned count)
{
  g_foldParts = getenv("P5GUI_FOLD_PARTS");
  struct fold_gl f;
  memset(&f, 0, sizeof(f));
  for (int k = 0; k < 2; ++k)
  {
    f.r[k] = dvbridge_renderer_create(g->gl->gpu, g->log);
    if (f.r[k])
      dvbridge_render_use_source_transport(f.r[k], g_foldSource);
  }
  g_foldBytes[0] = malloc((size_t)W * H * 4);
  g_foldBytes[1] = malloc((size_t)W * H * 4);
  g_foldFloats = malloc((size_t)W * H * 16);
  g_foldAlpha = malloc((size_t)W * H * sizeof(float));
  g_compositePeak = g_foldPeak;
  g_compositeGamma = g_foldGamma;
  Check(f.r[0] && f.r[1] && g_foldBytes[0] && g_foldBytes[1] && g_foldFloats && g_foldAlpha &&
            (g_foldSource || dvbridge_gl_packer_gui(g->packer)),
        "fold: two renderers, and the packer has the program that composites the GUI");
  Check(g_foldSource ? dvbridge_render_can_cover_placed(f.r[1]) : dvbridge_render_can_cover_gui(f.r[1]),
        "fold: the edges drawn over can be measured from the GUI texture on this GPU (its blend rounds as that "
        "measure supposes)");
  if (g_failures)
    return;
  if (FoldAsked("bytes"))
    FoldBytes(g, &f, pictures, count);
  if (FoldAsked("l5"))
  {
    FoldL5(g, &f, &pictures[5]);
    FoldL5(g, &f, &pictures[3]);
    if (g_foldSource)
      FoldStale(g, &f, &pictures[5]);
  }
  if (FoldAsked("seq"))
    FoldSequence(g, &f, &pictures[3]);
  if (FoldAsked("threshold"))
    FoldThreshold(g, &f, &pictures[5]);
  if (FoldAsked("reuse"))
    FoldReuse(g, &f, &pictures[3]);
  if (FoldAsked("level") && !g_foldSource)
  {
    // the source transport, level 1 of the conversion under the GUI: a picture that it carries at level 1 only goes out
    // converted under the GUI (dvbridge_render_gui_level()), the others in the source transport as before
    for (int k = 0; k < 2; ++k)
    {
      dvbridge_render_use_source_transport(f.r[k], 1);
      dvbridge_render_gui_level(f.r[k], 1);
    }
    uint8_t* rgba = malloc((size_t)1920 * 1080 * 4);
    GuiPattern(rgba, 1920, 1080, 1);
    const GLuint gui = GuiTexture(1920, 1080, rgba);
    long converted = 0;
    for (unsigned i = 0; i < count; ++i)
    {
      FoldReset(&f);
      char what[160];
      snprintf(what, sizeof(what), "dvguilevel 1, %s, the player information at 1920x1080", pictures[i].name);
      struct fold_frame out[2];
      FoldPair(g, &f, &pictures[i], g_pts += 41708.0, &FOLD_WHOLE, gui, 1920, 1080, DVBRIDGE_COVER_MEASURE, NULL,
               i > 0, what, out);
      converted += !out[1].source && out[1].drawn == 1 && out[1].inplace;
    }
    char line[200];
    snprintf(line, sizeof(line), "fold: dvguilevel 1: %ld of %u pictures go out converted at level 1 under the GUI, "
             "with the packer's composite; the others in the source transport as before", converted, count);
    Check(converted >= 1, line);
    for (int k = 0; k < 2; ++k)
    {
      dvbridge_render_gui_level(f.r[k], 0);
      dvbridge_render_use_source_transport(f.r[k], 0);
    }
    glDeleteTextures(1, &gui);
    free(rgba);
  }
  if (FoldAsked("lift"))
  {
    // the black lifted (standard output), and another GUI white and tone curve (300 %, a pure power of 2.4)
    uint8_t* rgba = malloc((size_t)W * H * 4);
    for (int v = 0; v < 3; ++v)
    {
      // (3.1: the same lift, on each of its curves: what the cache keeps is of one of them)
      const int lifts[] = {32, 32 | (int)DVBRIDGE_BLACK_LIFT_EVEN, 0};
      for (int k = 0; k < 2; ++k)
        dvbridge_render_set_black_lift(f.r[k], lifts[v]);
      g_foldPeak = g_compositePeak = v == 2 ? 609.0f / 10000.0f : 203.0f / 10000.0f;
      g_foldGamma = g_compositeGamma = v == 2 ? 2.4f : 0.0f;
      for (int kind = 1; kind <= 7; kind += 6)
      {
        g_seed = 4242u + (unsigned)kind;
        GuiPattern(rgba, W, H, kind);
        const GLuint gui = GuiTexture(W, H, rgba);
        FoldReset(&f);
        char what[160];
        snprintf(what, sizeof(what), "%s, %s at 3840x2160, %s", pictures[3].name, GUI_NAMES[kind],
                 v == 2 ? "the GUI white at 300 % and a pure power of 2.4"
                 : v    ? "the black lifted by 32 codes in a straight line"
                        : "the black lifted by 32 codes");
        struct fold_frame out[2];
        FoldPair(g, &f, &pictures[3], g_pts += 41708.0, &FOLD_WHOLE, gui, W, H, DVBRIDGE_COVER_MEASURE, NULL, 0,
                 what, out);
        glDeleteTextures(1, &gui);
      }
    }
    for (int k = 0; k < 2; ++k)
      dvbridge_render_set_black_lift(f.r[k], 0);
    g_foldPeak = g_compositePeak = 203.0f / 10000.0f;
    g_foldGamma = g_compositeGamma = 0.0f;
    free(rgba);
  }
  if (FoldAsked("time"))
  {
    if (g_foldSource && dvbridge_render_use_gui_cache)
    {
      dvbridge_render_use_gui_cache(f.r[0], true);
      g_foldKey = 1;
    }
    static const unsigned which[2] = {3, 5};
    FoldTime(g, &f, pictures, which, 2);
  }
  printf("fold: %ld frames compared, %ld with the packer's composite; not under the GUI %ld pixels, %ld differ; under "
         "it %ld, %ld differ, luma %d and chroma %d codes apart at most\n",
         g_foldFrames, g_foldInPlace, g_foldTotal.plain, g_foldTotal.plainDiffer, g_foldTotal.under,
         g_foldTotal.underDiffer, g_foldTotal.lumaMax, g_foldTotal.chromaMax);
  for (int k = 0; k < 2; ++k)
  {
    glDeleteFramebuffers(1, &f.fb[k]);
    dvbridge_renderer_destroy(f.r[k]);
  }
}
#endif

// ---- what goes out read as dvbridge_render_sent() says (the video analyser, 3.0.1), mode sent
// Of a frame with nothing drawn over it: composed, the planes that the packer takes have the codes of the bytes that it
// packs (what it does to the luma after them included), but for the bits of the metadata; and drawn at once into the
// window, what those bytes are decoded to is the picture that is drawn where there is one, but for the chroma that two
// pixels share.
static double SentEotf(double e)
{
  const double p = pow(e > 0 ? e : 0, 1 / 78.84375);
  return pow(fmax(p - 0.8359375, 0) / (18.8515625 - 18.6875 * p), 1 / 0.1593017578125);
}
static double SentOetf(double y)
{
  if (y <= 0)
    return 0;
  const double t = pow(y, 0.1593017578125);
  return pow((0.8359375 + 18.8515625 * t) / (1 + 18.6875 * t), 78.84375);
}
static void SentDecode(const struct dvbridge_sent* s, double y, double cb, double cr, double out[3])
{
  const double c[3] = {y / 4096 - s->offset[0], cb / 4096 - s->offset[1], cr / 4096 - s->offset[2]};
  double v[3];
  for (int i = 0; i < 3; ++i)
    v[i] = s->to_rgb[3 * i] * c[0] + s->to_rgb[3 * i + 1] * c[1] + s->to_rgb[3 * i + 2] * c[2];
  if (!s->affine)
  {
    double l[3];
    for (int i = 0; i < 3; ++i)
      l[i] = SentEotf(fmin(fmax(v[i], 0), 1));
    for (int i = 0; i < 3; ++i)
      v[i] = SentOetf(s->lms[3 * i] * l[0] + s->lms[3 * i + 1] * l[1] + s->lms[3 * i + 2] * l[2]);
  }
  for (int i = 0; i < 3; ++i)
    out[i] = fmin(fmax(v[i], 0), 1);
}
// the luma code of the planes as it is packed (dvbridge_brighter_code(), dvbridge_black_lift_code())
static unsigned SentLuma(const struct dvbridge_sent* s, unsigned y)
{
  if (s->brighter[2] > s->brighter[1])
    y = dvbridge_brighter_code(y, s->brighter[0], s->brighter[1], s->brighter[2]);
  return dvbridge_black_lift_code(y, s->black[0] > 0 ? (unsigned)s->black[0] : 0, s->black_lift);
}
// the bytes (rows from the bottom) of a pixel of the raster, from its top
static const uint8_t* SentBytes(const uint8_t* bytes, int x, int y)
{
  return bytes + ((size_t)(H - 1 - y) * W + x) * 4;
}
static void* SentTexture(GLuint texture, int w, int h, GLenum format, GLenum type, size_t bytes)
{
  void* p = malloc((size_t)w * h * bytes);
  const GLuint fbo = FramebufferOf(texture);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, w, h, format, type, p);
  if (type == GL_FLOAT && glGetError() == GL_INVALID_OPERATION)
  {
    // (a plane of 16 bits, whose samples are read as such)
    uint16_t* words = malloc((size_t)w * h * 8);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_SHORT, words);
    for (size_t i = 0; i < (size_t)w * h * 4; ++i)
      ((float*)p)[i] = words[i] / 65535.0f;
    free(words);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fbo);
  if (fbo && glGetError() == GL_NO_ERROR)
    return p;
  free(p);
  return NULL;
}
static void SentPart(struct gl* g, struct picture* pictures, unsigned count)
{
  static const struct
  {
    const char* name;
    int converted, scope, lift, brighter;
  } CASES[] = {{"whole", 0, 0, 0, 0}, {"scope", 0, 1, 0, 0}, {"lifted", 0, 1, 40, 2}, {"lifted evenly", 0, 1, 40 | (int)DVBRIDGE_BLACK_LIFT_EVEN, 0},
               {"converted", 1, 1, 0, 0}};
  uint8_t* packed = malloc((size_t)W * H * 4);
  int kinds[3] = {0};
  for (unsigned i = 0; i < count; ++i)
    for (unsigned c = 0; c < sizeof(CASES) / sizeof(*CASES); ++c)
    {
      const struct dvbridge_geometry* geometry = CASES[c].scope ? &FOLD_SCOPE : &FOLD_WHOLE;
      struct dvbridge_gl_frame b = {0}, e = {0};
      char text[200], name[64];
      snprintf(name, sizeof(name), "%s: %s", pictures[i].name, CASES[c].name);
      dvbridge_renderer_reset(g->renderer);
      dvbridge_render_use_source_transport(g->renderer, !CASES[c].converted);
      dvbridge_render_set_black_lift(g->renderer, CASES[c].lift);
      dvbridge_render_set_brighter(g->renderer, CASES[c].brighter);
      dvbridge_render_set_drawn(g->renderer, 0, 0, 0);
      int ok = Import(g, &pictures[i], &b, &e);
      // composed
      g_pts += 41708.0;
      const double el = pictures[i].layered ? g_pts : NAN;
      ok = ok && dvbridge_render_rgb(g->renderer, &b.frame, pictures[i].meta, pictures[i].bytes, g_pts, el, *geometry) &&
           dvbridge_render_complete(g->renderer);
      pl_tex tex = ok ? dvbridge_render_texture(g->renderer) : NULL;
      const GLuint rgb = tex ? pl_opengl_unwrap(g->gl->gpu, tex, NULL, NULL, NULL) : 0;
      float* picture = rgb ? SentTexture(rgb, W, H, GL_RGBA, GL_FLOAT, 16) : NULL;
      struct dvbridge_sent s = {0};
      const int said = ok && dvbridge_render_sent(g->renderer, &s) && !s.packed && s.raster[0] == W && s.raster[1] == H;
      float* luma = said && s.luma ? SentTexture(s.luma, s.picture[2], s.picture[3], GL_RGBA, GL_FLOAT, 16) : NULL;
      GLuint* rows = said && s.rows ? SentTexture(s.rows, s.picture[2] / 2, (s.picture[3] + 1) / 2, GL_RGBA_INTEGER,
                                                  GL_UNSIGNED_INT, 16) : NULL;
      ok = ok && picture &&
           dvbridge_render_pack(g->renderer, g->packer, g->fbo, W, H, true, DVBRIDGE_COVER_NONE) && ReadInto(g->fbo, packed) &&
           dvbridge_render_commit(g->renderer);
      if (luma && rows)
      {
        kinds[0]++;
        long lumas = 0, chromas = 0;
        for (int y = 0; ok && y < H; ++y)
          for (int x = 0; x < W; ++x)
          {
            const int in = x >= s.active[0] && x < s.active[2] && y >= s.active[1] && y < s.active[3];
            const int px = x - s.picture[0], py = y - s.picture[1];
            unsigned want = (unsigned)s.black[0], chroma = (unsigned)s.black[1 + (x & 1)];
            if (in)
            {
              want = SentLuma(&s, (unsigned)(luma[((size_t)py * s.picture[2] + px) * 4] * 4096.0f + 0.5f));
              chroma = rows[((size_t)(py / 2) * (s.picture[2] / 2) + px / 2) * 4 + (py & 1) * 2 + (x & 1)];
            }
            const uint8_t* q = SentBytes(packed, x, y);
            lumas += want != ((unsigned)q[1] << 4 | (q[2] & 15u));
            // (the metadata: the least bit of the first rows)
            const unsigned mask = y < 16 ? ~1u : ~0u;
            chromas += (chroma & mask) != (((unsigned)q[0] << 4 | q[2] >> 4) & mask);
          }
        snprintf(text, sizeof(text), "sent: %s: the planes have the codes that are packed (%ld of luma and %ld of chroma do not)", name,
                 lumas, chromas);
        Check(ok && !lumas && !chromas, text);
      }
      else
      {
        kinds[1] += s.rgb != 0;
        snprintf(text, sizeof(text), "sent: %s: the picture that it is packed from (planes %u and %u%s)", name, s.luma, s.rows, luma ? ", the second not read" : "");
        Check(ok && said && s.rgb && s.rgb == rgb && !s.luma, text);
      }
      // drawn at once into the window
      dvbridge_renderer_reset(g->renderer);
      g_pts += 41708.0;
      const int direct = ok && dvbridge_render_packed(g->renderer, &b.frame, pictures[i].meta, pictures[i].bytes, g_pts,
                                                      pictures[i].layered ? g_pts : NAN, *geometry, g->scanout, true) &&
                         dvbridge_render_commit(g->renderer);
      glFinish();
      const int read = direct && dvbridge_render_sent(g->renderer, &s) && s.packed && ReadInto(g->fbo, packed);
      if (direct)
      {
        kinds[2]++;
        long most = 0, n = 0, histogram[2][1024] = {{0}};
        double sum = 0;
        for (int y = 0; read && y < H; ++y)
          for (int x = 0; x < W; ++x)
          {
            const int even = x & ~1;
            const uint8_t* q = SentBytes(packed, x, y);
            double chroma[2], out[3];
            for (int k = 0; k < 2; ++k)
            {
              const uint8_t* at = SentBytes(packed, even + k, y);
              chroma[k] = at[0] << 4 | at[2] >> 4;
              if (x != even && even + 2 < s.active[2])
              {
                at = SentBytes(packed, even + 2 + k, y);
                chroma[k] = (chroma[k] + (at[0] << 4 | at[2] >> 4)) / 2;
              }
            }
            SentDecode(&s, q[1] << 4 | (q[2] & 15), chroma[0], chroma[1], out);
            const float* p = picture + ((size_t)y * W + x) * 4;
            double apart = 0;
            for (int k = 0; k < 3; ++k)
              apart = fmax(apart, fabs(out[k] - fmin(fmax(p[k], 0), 1)) * 1023);
            sum += apart;
            most += apart > 4;
            n++;
            histogram[0][(int)(fmax(out[0], fmax(out[1], out[2])) * 1023 + 0.5)]++;
            histogram[1][(int)(fmin(fmax(fmax(p[0], fmax(p[1], p[2])), 0), 1) * 1023 + 0.5)]++;
          }
        // (how far the histogram of the brightest channel went, in codes of 10 bits)
        long ahead = 0;
        double moved = 0;
        for (int k = 0; k < 1024; ++k)
        {
          ahead += histogram[0][k] - histogram[1][k];
          moved += labs(ahead);
        }
        snprintf(text, sizeof(text), "sent: %s: drawn at once, decoded: %.3f of a code from the picture, %.2f %% more than 4; its histogram %.3f of a code away",
                 name, n ? sum / n : -1, n ? 100.0 * most / n : -1, n ? moved / n : -1);
        // (what lifts the picture is after it)
        Check(read && n && (CASES[c].lift || (sum / n < 1.2 && most * 100.0 / n < 4.0 && moved / n < 0.6)), text);
      }
      free(picture);
      free(luma);
      free(rows);
      dvbridge_gl_frame_release(&e);
      dvbridge_gl_frame_release(&b);
    }
  free(packed);
  dvbridge_render_set_black_lift(g->renderer, 0);
  dvbridge_render_set_brighter(g->renderer, 0);
  printf("sent: %d composed in the source transport, %d converted, %d drawn at once\n", kinds[0], kinds[1], kinds[2]);
  Check(kinds[0] >= 9 && kinds[1] >= 6 && kinds[2] >= 12, "sent: each of its three forms seen");
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IOLBF, 0); // a library may write to the same log in between
  if (argc < 6)
    return 2;
  const char* mode = argv[2];
  const char* shaders = argv[3];
  const char* pics = argv[4];
  const char* metas = argv[5];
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
  EGLint pbAttr[] = {EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE};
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
  g.cache = pl_cache_create(pl_cache_params(.log = g.log, .max_total_size = 64 << 20));
  if (g.cache)
    pl_gpu_set_cache(g.gl->gpu, g.cache);
  g.renderer = dvbridge_renderer_create(g.gl->gpu, g.log);
  g.packer = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  glGenTextures(1, &g.color);
  glBindTexture(GL_TEXTURE_2D, g.color);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
  glBindTexture(GL_TEXTURE_2D, 0);
  g.fbo = FramebufferOf(g.color);
  g.scanout = pl_opengl_wrap(g.gl->gpu, pl_opengl_wrap_params(.texture = g.color, .target = GL_TEXTURE_2D,
                                                             .iformat = GL_RGBA8, .width = W, .height = H));
  g.bytes = malloc((size_t)W * H * 4);
  Check(g.renderer && g.packer && g.fbo && g.scanout && g.bytes && SetUpKodi(shaders),
        "the renderer, the packer, the scanout and Kodi's composite are made");
  if (g_failures)
  {
    printf("FAILED\n");
    return 1;
  }
  dvbridge_render_use_source_transport(g.renderer, 1);
  // (the GUI cache on, as Kodi turns it on, unless P5GUI_GCACHE=0; P5GUI_GCHECK=1 its check)
  if (dvbridge_render_use_gui_cache)
    dvbridge_render_use_gui_cache(g.renderer, !getenv("P5GUI_GCACHE") || atoi(getenv("P5GUI_GCACHE")));
  if (dvbridge_render_gui_cache_check)
    dvbridge_render_gui_cache_check(g.renderer, getenv("P5GUI_GCHECK") && atoi(getenv("P5GUI_GCHECK")));
#ifdef DVBRIDGE_RENDER_GUI_LEVELS
  // (P5GUI_LEVEL: the bytes and the times at that level of the conversion under the GUI)
  if (getenv("P5GUI_LEVEL"))
  {
    g_guiLevel = atoi(getenv("P5GUI_LEVEL"));
    dvbridge_render_gui_level(g.renderer, g_guiLevel);
  }
#endif

  // the pictures: profile 5 (three), profile 7 FEL (two), profile 8.1 (one)
  enum { COUNT = 6 };
  struct picture* pictures = calloc(COUNT, sizeof(*pictures));
  static const char* const P5[3] = {"96", "51", "chart"};
  int loaded = 1;
  char a[1024], b[1024];
  for (int i = 0; i < 3; ++i)
  {
    snprintf(a, sizeof(a), "%s/p5-%s.meta", metas, P5[i]);
    snprintf(b, sizeof(b), "%s/p5-%s-bl.yuv", pics, P5[i]);
    char name[32];
    snprintf(name, sizeof(name), "p5-%s", P5[i]);
    loaded &= LoadRaw(&pictures[i], a, b, AVCHROMA_LOC_LEFT, name);
  }
  loaded &= Decode(argv[1], &pictures[3], 2);
  snprintf(a, sizeof(a), "%s/profile8.meta", metas);
  snprintf(b, sizeof(b), "%s/hdr10bl-96.yuv", pics);
  loaded &= LoadRaw(&pictures[5], a, b, AVCHROMA_LOC_LEFT, "p8.1-96");
  Check(loaded, "the profile 5, FEL and 8.1 pictures are loaded with their metadata");
  if (loaded)
  {
    if (!strcmp(mode, "bytes"))
      BytesPart(&g, pictures, COUNT);
    else if (!strcmp(mode, "cache"))
      CachePart(&g, pictures, COUNT);
    else if (!strcmp(mode, "sent"))
      SentPart(&g, pictures, COUNT);
    else if (!strcmp(mode, "cachemix"))
      CacheMixPart(&g, pictures);
    else if (!strcmp(mode, "time"))
    {
      // one of each: a profile 5 picture, a FEL one and the 8.1 one
      struct picture timed[3] = {pictures[0], pictures[3], pictures[5]};
      TimePart(&g, timed, 3);
    }
#ifdef DVBRIDGE_RENDER_GUI_LEVELS
    else if (!strcmp(mode, "simplify"))
      SimplifyPart(&g, pictures, COUNT, 0);
    else if (!strcmp(mode, "simplify-quick"))
    {
      // a profile 5 picture, a FEL one and the 8.1 one
      struct picture quick[3] = {pictures[0], pictures[3], pictures[5]};
      SimplifyPart(&g, quick, 3, 1);
    }
    else if (!strcmp(mode, "memory"))
      MemoryPart(&g, pictures);
#endif
    else if (!strcmp(mode, "steps"))
    {
      struct picture stepped[2] = {pictures[0], pictures[3]};
      StepsPart(&g, stepped, 2);
    }
#if defined(DVBRIDGE_COVER_BOX) && defined(DVBRIDGE_GUIMASK_H)
    else if (!strcmp(mode, "cover"))
    {
      CoverPart(&g, &pictures[5]);
      CoverPart(&g, &pictures[3]);
    }
#endif
#ifdef DVBRIDGE_RENDER_GUI_IN_PLACE_STANDARD
    else if (!strcmp(mode, "fold") || !strcmp(mode, "foldsource"))
    {
      g_foldSource = !strcmp(mode, "foldsource");
      FoldPart(&g, pictures, COUNT);
    }
#endif
  }
  printf("libplacebo: %ld warnings and errors\n", g_messages);
  printf("%s\n", g_failures ? "FAILED" : "ALL PASSED");
  fflush(stdout);
  _Exit(g_failures != 0);
}
