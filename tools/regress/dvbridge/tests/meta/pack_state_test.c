// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY: the pack of the converted transport (dvbridge_gl_pack(), tools/dvbridge/dvbridge_gl_pack.c)
// on a software OpenGL ES (zink on lavapipe): the GL state that it leaves (the state of dvbridge_gl_state_save()
// and the clear colour, read before and after, with an unusual state set first: a program, a vertex array and an
// array buffer bound, other draw and read framebuffers, blending, scissor and dither on, a scissor box, blend
// functions, a viewport, a colour mask, an unpack alignment, textures and samplers on four units, another active
// unit), and the bytes that it writes (a hash), with and without metadata, in three pictures: it must leave the
// state as it was; the runner compares the bytes with a reference and proves the checks with mutants of
// dvbridge_gl_pack.c.
// Check the Low-Latency transport separately against 1024 known 12-bit samples.
// usage: pack_state_test
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvbridge_gl_pack.h"
#include "pack_sources.h"

#define W 3840
#define H 2160

static int g_failures, g_checks;
static void Check(int ok, const char* what)
{
  ++g_checks;
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}

static uint64_t Hash(const uint8_t* p, size_t n)
{
  uint64_t h = 1469598103934665603ull;
  for (size_t i = 0; i < n; ++i)
    h = (h ^ p[i]) * 1099511628211ull;
  return h;
}

static GLuint Texture(GLenum format, int w, int h)
{
  GLuint t;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h);
  glBindTexture(GL_TEXTURE_2D, 0);
  return t;
}

static GLuint Framebuffer(GLuint t)
{
  GLuint f;
  glGenFramebuffers(1, &f);
  glBindFramebuffer(GL_FRAMEBUFFER, f);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return f;
}

struct snapshot
{
  struct dvbridge_gl_state s;
  GLfloat clear[4];
};

static void Snap(struct snapshot* s)
{
  memset(s, 0, sizeof(*s));
  dvbridge_gl_state_save(&s->s);
  glGetFloatv(GL_COLOR_CLEAR_VALUE, s->clear);
}

// A fixed 32 x 16 window of the picture. Each 12-bit word identifies its component, row and pair.
// Every component exercises all 16 low nibbles in each row. Keep the expected integers separate
// from the inverse BT.2020 matrix used to prepare RGB. The odd pixel is gray so that taking its
// chroma, or averaging the pair, cannot pass for the co-sited sample of the even pixel.
enum { WIDTH = 32, HEIGHT = 16, LEFT = 1930, TOP = 2 };

static void Reference(int row, int pair, unsigned codes[4])
{
  codes[0] = 1024 + 32 * row + pair;
  codes[1] = 1792 + 16 * row + ((7 * pair + 2) % 16);
  codes[2] = 2560 + 32 * row + ((5 * pair + 1) % 16);
  codes[3] = 2048 + 16 * row + ((11 * pair + 4) % 16);
}

static void UploadWindow(GLuint picture)
{
  // Two extra pixels just above black, code 264, catch a black lift carried over from a Standard frame (which leaves
  // black itself as it is).
  float input[HEIGHT][WIDTH + 2][4] = {0};
  for (int row = 0; row < HEIGHT; ++row)
    for (int x = 0; x < 2; ++x)
      for (int i = 0; i < 3; ++i)
        input[row][x][i] = (float)(8.0 / 3504.0);
  for (int row = 0; row < HEIGHT; ++row)
    for (int pair = 0; pair < WIDTH / 2; ++pair)
    {
      unsigned c[4];
      Reference(row, pair, c);
      const double y = (c[0] - 256.0) / 3504.0;
      const double r = y + 1.4746 * (c[3] - 2048.0) / 3584.0;
      const double b = y + 1.8814 * (c[1] - 2048.0) / 3584.0;
      float* even = input[row][2 * pair + 2];
      float* odd = input[row][2 * pair + 3];
      even[0] = (float)r;
      even[1] = (float)((y - 0.2627 * r - 0.0593 * b) / 0.6780);
      even[2] = (float)b;
      odd[0] = odd[1] = odd[2] = (float)((c[2] - 256.0) / 3504.0);
      even[3] = odd[3] = 2.0f;
    }
  glBindTexture(GL_TEXTURE_2D, picture);
  glTexSubImage2D(GL_TEXTURE_2D, 0, LEFT - 2, TOP, WIDTH + 2, HEIGHT, GL_RGBA, GL_FLOAT, input);
  glBindTexture(GL_TEXTURE_2D, 0);
}

static void CheckWords(struct dvbridge_gl_packer* packer, GLuint picture, GLuint fbo, GLuint gui, bool flip)
{
  const char* path = gui ? "with GUI" : dvbridge_gl_packer_quad(packer) ? "quad" : "plain";
  const unsigned curve[3] = {1000, 2000, 3400};
  dvbridge_gl_packer_brighter(packer, curve);
  dvbridge_gl_packer_black_lift(packer, 8);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glDisable(GL_SCISSOR_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  Check(glGetError() == GL_NO_ERROR, "Low-Latency input and empty output ready");
  const bool ok = gui ? dvbridge_gl_pack_no_metadata_gui(packer, picture, gui, 0.02f, 0.0f, fbo, W, H, flip)
                      : dvbridge_gl_pack_no_metadata(packer, picture, fbo, W, H, flip);
  uint8_t rgba[HEIGHT][WIDTH + 2][4] = {0};
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
  glReadPixels(LEFT - 2, flip ? H - TOP - HEIGHT : TOP, WIDTH + 2, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  unsigned bad[4] = {0}, rows = 0, black = 0, alpha = 0;
  for (int row = 0; row < HEIGHT; ++row)
  {
    const uint8_t (*line)[4] = rgba[flip ? HEIGHT - 1 - row : row];
    for (int x = 0; x < WIDTH + 2; ++x)
    {
      alpha += line[x][3] != 255;
      if (x < 2)
        black += line[x][0] != 128 || line[x][1] != 264 / 16 || line[x][2] != 264 % 16;
    }
    for (int pair = 0; pair < WIDTH / 2; ++pair)
    {
      const uint8_t* a = line[2 * pair + 2];
      const uint8_t* b = line[2 * pair + 3];
      const unsigned got[] = {16u * a[1] + a[2] % 16, 16u * a[0] + a[2] / 16,
                              16u * b[1] + b[2] % 16, 16u * b[0] + b[2] / 16};
      unsigned expected[4];
      Reference(row, pair, expected);
      for (int i = 0; i < 4; ++i)
        if (got[i] != expected[i])
        {
          ++bad[i];
          rows |= 1u << row;
        }
    }
  }
  printf("LLDV %s flip=%d words=%d mismatches Y0=%u Cb=%u Y1=%u Cr=%u rows=%04x black=%u alpha=%u\n",
         path, flip, 2 * WIDTH * HEIGHT, bad[0], bad[1], bad[2], bad[3], rows, black, alpha);
  Check(ok && glGetError() == GL_NO_ERROR && !rows && !black && !alpha, "Low-Latency 12-bit samples in place");
}

int main(void)
{
  setvbuf(stdout, NULL, _IOLBF, 0);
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
  printf("pack state test, %s; renderer: %s\n",
         "the new bridge",
         glGetString(GL_RENDERER));
  struct dvbridge_gl_packer* packer = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  Check(packer != NULL, "the packer is made");
  if (!packer)
    return 1;
  // the picture to pack: PQ RGB with an alpha of 2 (nothing drawn over it), a pattern
  const GLuint picture = Texture(GL_RGBA32F, W, H);
  float* rows = malloc(sizeof(float) * 4 * W * 16);
  const GLuint target = Texture(GL_RGBA8, W, H), fbo = Framebuffer(target);
  uint8_t* bytes = malloc((size_t)W * H * 4);
  uint32_t packets[512];
  // other state of a caller (what Kodi's GUI rendering leaves, and more)
  const GLuint other = Texture(GL_RGBA8, 16, 16), other2 = Texture(GL_RGBA8, 16, 16), readFbo = Framebuffer(other),
               drawFbo = Framebuffer(other2);
  GLuint samplers[2], vao, buffer;
  glGenSamplers(2, samplers);
  glGenVertexArrays(1, &vao);
  glGenBuffers(1, &buffer);
  const char* vs = "#version 300 es\nvoid main() { gl_Position = vec4(0.0); }\n";
  const char* fs = "#version 300 es\nprecision mediump float;\nout vec4 c;\nvoid main() { c = vec4(1.0); }\n";
  GLuint program = glCreateProgram(), s1 = glCreateShader(GL_VERTEX_SHADER), s2 = glCreateShader(GL_FRAGMENT_SHADER);
  glShaderSource(s1, 1, &vs, NULL);
  glCompileShader(s1);
  glShaderSource(s2, 1, &fs, NULL);
  glCompileShader(s2);
  glAttachShader(program, s1);
  glAttachShader(program, s2);
  glLinkProgram(program);
  for (int pic = 0; pic < 3; ++pic)
  {
    for (int y = 0; y < H; y += 16)
    {
      for (int i = 0; i < W * 16; ++i)
      {
        const int x = i % W, yy = y + i / W;
        rows[i * 4 + 0] = (float)((x * 7 + yy * 3 + pic * 101) % 1024) / 1023.0f;
        rows[i * 4 + 1] = (float)((x * 5 + yy * 11 + pic * 37) % 1024) / 1023.0f;
        rows[i * 4 + 2] = (float)((x * 13 + yy * 2 + pic * 59) % 1024) / 1023.0f;
        rows[i * 4 + 3] = 2.0f;
      }
      glBindTexture(GL_TEXTURE_2D, picture);
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y, W, 16, GL_RGBA, GL_FLOAT, rows);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    for (unsigned i = 0; i < 512; ++i)
      packets[i] = 0x9E3779B9u * (i + 1 + 1000u * (unsigned)pic);
    for (int with = 0; with < 2; ++with)
    {
      // the state of the caller
      glUseProgram(program);
      glBindVertexArray(vao);
      glBindBuffer(GL_ARRAY_BUFFER, buffer);
      glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFbo);
      glBindFramebuffer(GL_READ_FRAMEBUFFER, readFbo);
      glEnable(GL_BLEND);
      glEnable(GL_SCISSOR_TEST);
      glEnable(GL_DITHER);
      glScissor(1, 2, 3, 4);
      glViewport(5, 6, 7, 8);
      glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
      glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ZERO);
      glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
      glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
      for (int u = 0; u < 4; ++u)
      {
        glActiveTexture(GL_TEXTURE0 + u);
        glBindTexture(GL_TEXTURE_2D, u & 1 ? other : other2);
        glBindSampler(u, samplers[u & 1]);
      }
      glActiveTexture(GL_TEXTURE3);
      struct snapshot before, after;
      Snap(&before);
      const int ok = with ? dvbridge_gl_pack(packer, picture, fbo, W, H, packets, 1 + (unsigned)pic * 7, pic == 1)
                          : dvbridge_gl_pack_no_metadata(packer, picture, fbo, W, H, pic == 1);
      Snap(&after);
      const int same = !memcmp(&before, &after, sizeof(before));
      glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
      glPixelStorei(GL_PACK_ALIGNMENT, 4);
      glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, bytes);
      glBindFramebuffer(GL_READ_FRAMEBUFFER, readFbo);
      printf("pack: picture %d, %s: bytes %016llx\n", pic, with ? "with metadata" : "without metadata",
             (unsigned long long)Hash(bytes, (size_t)W * H * 4));
      char line[160];
      snprintf(line, sizeof line, "picture %d, %s: packed, and the GL state is as it was%s", pic,
               with ? "with metadata" : "without metadata", same ? "" : " (NOT)");
      Check(ok && same && glGetError() == GL_NO_ERROR, line);
    }
  }
  // The six whole-frame references above stay unchanged. Read back only the small window for
  // these checks, using the existing textures. The flipped case must land at the opposite edge.
  if (dvbridge_gl_fragment_quad())
    Check(dvbridge_gl_packer_quad(packer) && dvbridge_gl_packer_gui(packer),
          "the software driver can run both quad programs");
  UploadWindow(picture);
  CheckWords(packer, picture, fbo, 0, false);
  struct dvbridge_gl_packer* plain = dvbridge_gl_packer_create_plain(PACK_VERTEX, PACK_FRAGMENT);
  Check(plain && !dvbridge_gl_packer_quad(plain), "the fallback packer is made without quad operations");
  if (plain)
  {
    CheckWords(plain, picture, fbo, 0, true);
    dvbridge_gl_packer_destroy(plain);
  }
  if (dvbridge_gl_packer_gui(packer))
  {
    const GLuint gui = Texture(GL_RGBA8, 1, 1);
    const uint8_t transparent[4] = {100, 50, 15, 0};
    glBindTexture(GL_TEXTURE_2D, gui);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, transparent);
    glBindTexture(GL_TEXTURE_2D, 0);
    CheckWords(packer, picture, fbo, gui, true);
    glDeleteTextures(1, &gui);
  }
  else
    puts("Low-Latency GUI composition in the packer unavailable");
  dvbridge_gl_packer_destroy(packer);
  free(rows);
  free(bytes);
  printf("%d checks, %d failed\n%s\n", g_checks, g_failures, g_failures ? "FAILED" : "ALL PASSED");
  return g_failures != 0;
}
