// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test (3.0): the Dolby Vision tunnel at 1920x1080 (dvbridge_gl_packer_create_1080(),
// dvbridge_gl_eos_create_1080(), tools/dvbridge/dvbridge_gl_pack.c and pack_gles300.frag) on a software OpenGL ES
// (zink on lavapipe). Clause 6.4.1 of ETSI GS CCM 001 V1.1.1 numbers the pixels of a picture of W x H as i = W y + x:
//   R1 a structure of metadata made here from table 3 (1, 2, 4 and 16 packets) goes out in a picture of noise with
//      bars, and the independent reader of the clause (dvbridge/src/ccm001_oracle.h) reads a raster of 1920x1080:
//      three copies of each packet with their CRC, the scrambling, the headers, the blocks, and black outside the
//      active area; the structure read back is the one that went in, byte by byte. Flipped and not.
//   R2 every luma and chroma code is the one that BT.2020 and BT.2100 give for the picture (in doubles, within the
//      rounding of a float), and exactly the one that the packer of 3840x2160 gives that pixel, but for the LSBs that
//      carry metadata; what the texture holds outside the 1920x1080 (NaN here) is not read.
//   R3 Kodi's GUI composited as it packs lands where the composite puts it (its last row on the first of the raster),
//      and where it covers nothing the bytes are the same.
//   R4 a frame of black with metadata: the bytes of the pack of a black picture.
//   R5 no packer takes the raster of the other.
// usage: raster1080_test
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ccm001_oracle.h"
#include "dvbridge_gl_pack.h"
#include "pack_sources.h"

#define TW 3840 /* the texture of the picture, as the bridge has it */
#define TH 2160
#define W 1920
#define H 1080

static int g_failures, g_checks;
static void Check(int ok, const char* what)
{
  ++g_checks;
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}

static unsigned Put(uint8_t* s, unsigned at, unsigned long value, int bytes)
{
  for (int b = bytes - 1; b >= 0; b--)
    s[at++] = (uint8_t)(value >> (8 * b));
  return at;
}

// a structure of table 3 with a block of level 1, `trims` of level 2 and one of level 5
static unsigned Structure(uint8_t* s, unsigned trims, const unsigned area[4])
{
  memset(s, 0, 2048);
  s[1] = 1;
  unsigned at = 2;
  for (int i = 0; i < 9; i++)
    at = Put(s, at, (unsigned)(9574 + 311 * i) & 0xffff, 2);
  at = Put(s, at, 256ul << 16, 4);
  at = Put(s, at, 2048ul << 16, 4);
  at = Put(s, at, 2048ul << 16, 4);
  for (int i = 0; i < 9; i++)
    at = Put(s, at, (unsigned)(7222 + 97 * i), 2);
  s[50] = s[51] = 0xFF;
  s[60] = 12;
  s[62] = s[63] = 1;
  Put(s, 64, 7, 2);
  Put(s, 66, 3079, 2);
  s[69] = 0x2A;
  s[70] = (uint8_t)(trims + 2);
  at = Put(s, 71, 6, 4);
  s[at++] = 1;
  at = Put(s, at, 7, 2);
  at = Put(s, at, 2900, 2);
  at = Put(s, at, 1200, 2);
  for (unsigned t = 0; t < trims; t++)
  {
    at = Put(s, at, 14, 4);
    s[at++] = 2;
    at = Put(s, at, 2000 + 5 * t, 2);
    for (int i = 0; i < 5; i++)
      at = Put(s, at, (2048 + 13 * t + 7 * (unsigned)i) & 4095, 2);
    at = Put(s, at, 0xFFFF, 2);
  }
  at = Put(s, at, 8, 4);
  s[at++] = 5;
  for (int i = 0; i < 4; i++)
    at = Put(s, at, area[i], 2);
  return at;
}

// the packets of clause 6.3 (header, body, CRC) as the words that the packer takes
static unsigned Packets(const uint8_t* s, unsigned size, int eos, uint32_t words[512])
{
  const unsigned count = size <= 119 ? 1 : 1 + (size - 119 + 120) / 121;
  unsigned done = 0;
  memset(words, 0, 512 * sizeof(*words));
  for (unsigned i = 0; i < count; i++)
  {
    uint8_t p[128] = {0};
    p[0] = (uint8_t)((count == 1 ? 0 : i == 0 ? 1 : i + 1 == count ? 3 : 2) << 6);
    p[1] = 9 << 4 | 9;
    p[2] = (uint8_t)eos;
    unsigned at = 3, room = 121;
    if (!i)
    {
      at = Put(p, 3, size, 2);
      room = 119;
    }
    const unsigned take = size - done < room ? size - done : room;
    memcpy(p + at, s + done, take);
    done += take;
    Put(p, 124, ccm_oracle_crc(p, 124), 4);
    for (int j = 0; j < 32; j++)
      words[i * 32 + (unsigned)j] = (uint32_t)ccm_oracle_u32(&p[4 * j]);
  }
  return count;
}

static float Noise(uint32_t* seed)
{
  *seed = *seed * 1664525u + 1013904223u;
  return (float)(*seed >> 8) / 16777215.0f;
}

static void Codes(const uint8_t* raster, int width, int height, int flip, int x, int y, unsigned* Y, unsigned* C)
{
  const uint8_t* px = raster + ((size_t)(flip ? height - 1 - y : y) * (size_t)width + (size_t)x) * 4;
  *Y = (unsigned)px[1] << 4 | (px[2] & 15u);
  *C = (unsigned)px[0] << 4 | (unsigned)px[2] >> 4;
}

static void Read(GLuint fbo, int width, int height, uint8_t* to)
{
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, to);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static GLuint Target(int width, int height, GLuint* fbo)
{
  GLuint texture;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
  glBindTexture(GL_TEXTURE_2D, 0);
  glGenFramebuffers(1, fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return texture;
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
  printf("renderer: %s\n", glGetString(GL_RENDERER));

  struct dvbridge_gl_packer* small = dvbridge_gl_packer_create_1080(PACK_VERTEX, PACK_FRAGMENT);
  struct dvbridge_gl_packer* big = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
  struct dvbridge_gl_eos* eos = dvbridge_gl_eos_create_1080();
  struct dvbridge_gl_eos* bigEos = dvbridge_gl_eos_create();
  Check(small && big && eos && bigEos, "the packers and the programs of a black frame are made, of both rasters");
  if (!small || !big || !eos || !bigEos)
    return 1;
  printf("quad operations: %d, of the packer of 1920x1080: %d; its GUI program: %d\n", dvbridge_gl_packer_quad(big),
         dvbridge_gl_packer_quad(small), dvbridge_gl_packer_gui(small));

  GLuint picture, black, gui, fbo, bigFbo;
  const GLuint target = Target(W, H, &fbo), bigTarget = Target(TW, TH, &bigFbo);
  (void)target;
  (void)bigTarget;
  uint8_t* a = malloc((size_t)W * H * 4);
  uint8_t* b = malloc((size_t)W * H * 4);
  uint8_t* whole = malloc((size_t)TW * TH * 4);
  float* rgb = malloc((size_t)W * H * 4 * sizeof(float));
  float* row = malloc((size_t)TW * 4 * sizeof(float));
  uint8_t* guiBytes = calloc((size_t)W * H, 4);
  static uint8_t s[2048];
  uint32_t words[512];

  // four kinds of bars, and as many packets as the bridge may send
  static const struct
  {
    unsigned trims, packets, area[4];
  } cases[] = {{0, 1, {0, 0, 138, 138}}, {2, 2, {240, 238, 0, 0}}, {20, 4, {2, 64, 27, 1}}, {96, 16, {0, 0, 0, 0}}};
  for (unsigned c = 0; c < sizeof(cases) / sizeof(*cases); c++)
  {
    const unsigned* area = cases[c].area;
    uint32_t seed = 77u + c;
    glGenTextures(1, &picture);
    glBindTexture(GL_TEXTURE_2D, picture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, TW, TH);
    for (int y = 0; y < TH; y++)
    {
      for (int x = 0; x < TW; x++)
      {
        float* px = row + 4 * x;
        const int in = x < W && y < H;
        const int bar = x < (int)area[0] || x >= W - (int)area[1] || y < (int)area[2] || y >= H - (int)area[3];
        for (int k = 0; k < 3; k++)
          // (a little beyond [0, 1] too, which the packer clamps)
          px[k] = !in ? NAN : bar ? 0.0f : Noise(&seed) * 1.04f - 0.02f;
        px[3] = 1.0f;
        if (in)
          memcpy(rgb + ((size_t)y * W + (size_t)x) * 4, px, 4 * sizeof(float));
      }
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y, TW, 1, GL_RGBA, GL_FLOAT, row);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    const unsigned size = Structure(s, cases[c].trims, area), count = Packets(s, size, 0, words);
    for (int flip = 0; flip <= 1; flip++)
    {
      char what[700];
      int ok = dvbridge_gl_pack(small, picture, fbo, W, H, words, count, flip);
      Read(fbo, W, H, a);
      // R1
      struct ccm_oracle_opts o;
      static struct ccm_oracle_result r;
      ccm_oracle_defaults(&o);
      o.width = W;
      o.height = H;
      o.bottom_up = flip;
      o.allow_cm40 = 0;
      o.depth = 12;
      const int read = ccm_oracle_read(a, &o, &r);
      char text[512];
      ccm_oracle_describe(&r, text, sizeof(text));
      snprintf(what, sizeof(what), "R1 %u packets, %s: %s", cases[c].packets, flip ? "flipped" : "not flipped", text);
      Check(ok && read && count == cases[c].packets && r.packets == (int)count, what);
      Check(r.length == (int)size && !memcmp(r.structure, s, size), "R1 the structure read is the one sent");
      // R2
      ok = dvbridge_gl_pack(big, picture, bigFbo, TW, TH, words, count, flip);
      Read(bigFbo, TW, TH, whole);
      long far = 0, near = 0, other = 0;
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
        {
          unsigned Y, C, bigY, bigC;
          Codes(a, W, H, flip, x, y, &Y, &C);
          Codes(whole, TW, TH, flip, x, y, &bigY, &bigC);
          const long i = (long)W * y + x, bigI = (long)TW * y + x, carried = 3072l * count;
          const int lsb = i < carried || bigI < carried;
          other += Y != bigY || (lsb ? C >> 1 != bigC >> 1 : C != bigC);
          double v[3], e[3];
          for (int k = 0; k < 3; k++)
          {
            v[k] = fmin(fmax((double)rgb[((size_t)y * W + (size_t)x) * 4 + (size_t)k], 0.0), 1.0);
            e[k] = fmin(fmax((double)rgb[((size_t)y * W + (size_t)(x & ~1)) * 4 + (size_t)k], 0.0), 1.0);
          }
          const double luma = 0.2627 * v[0] + 0.6780 * v[1] + 0.0593 * v[2];
          const double even = 0.2627 * e[0] + 0.6780 * e[1] + 0.0593 * e[2];
          const double wantY = floor((219.0 * luma + 16.0) * 16.0 + 0.5);
          const double wantC = floor((224.0 * ((x & 1) ? (e[0] - even) / 1.4746 : (e[2] - even) / 1.8814) + 128.0) *
                                         16.0 + 0.5);
          const double dy = fabs(Y - wantY),
                       dc = i < carried ? fabs((C >> 1) - floor(wantC / 2.0)) : fabs(C - wantC);
          near += dy > 0.0 || dc > 0.0;
          far += dy > 1.0 || dc > 1.0;
        }
      snprintf(what, sizeof(what),
               "R2 %u packets, %s: %ld codes unlike the packer of 3840x2160; against BT.2020 in doubles %ld of %d "
               "pixels a code away, %ld more",
               cases[c].packets, flip ? "flipped" : "not flipped", other, near, W * H, far);
      Check(ok && !other && !far && near < W * H / 1000, what);
    }
    // R3, with this picture and its packets
    if (c == 1 && dvbridge_gl_packer_gui(small))
    {
      memset(guiBytes, 0, (size_t)W * H * 4);
      for (int pass = 0; pass < 2; pass++)
      {
        if (pass)
          for (int y = 200; y < 208; y++)
            for (int x = 1000; x < 1010; x++)
              memset(guiBytes + ((size_t)y * W + (size_t)x) * 4, 255, 4);
        glGenTextures(1, &gui);
        glBindTexture(GL_TEXTURE_2D, gui);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, guiBytes);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glBindTexture(GL_TEXTURE_2D, 0);
        int ok = dvbridge_gl_pack(small, picture, fbo, W, H, words, count, true);
        Read(fbo, W, H, a);
        ok &= dvbridge_gl_pack_gui(small, picture, gui, 0.0203f, 2.4f, fbo, W, H, words, count, true);
        Read(fbo, W, H, b);
        // (the white of the GUI: 203 cd/m2 in PQ, neutral)
        const double white = 256.0 + 3504.0 * dvbridge_dv_nits_code(203.0) / 4095.0;
        long inside = 0, outside = 0;
        for (int y = 0; y < H; y++)
          for (int x = 0; x < W; x++)
          {
            const size_t at = ((size_t)(H - 1 - y) * W + (size_t)x) * 4;
            const int moved = memcmp(a + at, b + at, 4) != 0, there = y >= H - 208 && y < H - 200 && x >= 1000 && x < 1010;
            unsigned Y, C;
            Codes(b, W, H, true, x, y, &Y, &C);
            inside += there && pass && fabs(Y - white) <= 1.0 && C == 2048;
            outside += moved && !(there && pass);
          }
        char what[300];
        snprintf(what, sizeof(what), "R3 the GUI %s: %ld pixels of its white where it is, %ld pixels changed elsewhere",
                 pass ? "in a corner of its own" : "with nothing in it", inside, outside);
        Check(ok && inside == (pass ? 80 : 0) && !outside, what);
        glDeleteTextures(1, &gui);
      }
    }
    glDeleteTextures(1, &picture);
  }

  // R4
  glGenTextures(1, &black);
  glBindTexture(GL_TEXTURE_2D, black);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, TW, TH);
  memset(row, 0, (size_t)TW * 4 * sizeof(float));
  for (int y = 0; y < TH; y++)
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y, TW, 1, GL_RGBA, GL_FLOAT, row);
  glBindTexture(GL_TEXTURE_2D, 0);
  static const unsigned codes[3] = {256, 2048, 2048};
  for (int flip = 0; flip <= 1; flip++)
  {
    const unsigned size = Structure(s, 9, cases[0].area), count = Packets(s, size, 1, words);
    int ok = dvbridge_gl_pack(small, black, fbo, W, H, words, count, flip);
    Read(fbo, W, H, a);
    ok &= dvbridge_gl_eos_draw(eos, fbo, W, H, words, count, codes, flip);
    Read(fbo, W, H, b);
    struct ccm_oracle_opts o;
    static struct ccm_oracle_result r;
    ccm_oracle_defaults(&o);
    o.width = W;
    o.height = H;
    o.bottom_up = flip;
    o.depth = 12;
    o.eos = 1;
    Check(ok && !memcmp(a, b, (size_t)W * H * 4) && ccm_oracle_read(b, &o, &r) && r.packets == (int)count,
          flip ? "R4 black with the metadata that ends the signal, flipped" : "R4 ... and not flipped");
  }

  // R5
  Check(!dvbridge_gl_pack(small, black, bigFbo, TW, TH, words, 1, true) &&
            !dvbridge_gl_pack(big, black, fbo, W, H, words, 1, true) &&
            !dvbridge_gl_pack_no_metadata(small, black, bigFbo, TW, TH, true) &&
            !dvbridge_gl_pack_no_metadata(big, black, fbo, W, H, true) &&
            !dvbridge_gl_eos_draw(eos, bigFbo, TW, TH, words, 1, codes, true) &&
            !dvbridge_gl_eos_draw(bigEos, fbo, W, H, words, 1, codes, true),
        "R5 no packer, and no black frame, of the raster of the other");
  dvbridge_gl_eos_destroy(eos);
  dvbridge_gl_eos_destroy(bigEos);
  dvbridge_gl_packer_destroy(small);
  dvbridge_gl_packer_destroy(big);
  printf("raster1080: %d checks, %d failed\n%s\n", g_checks, g_failures, g_failures ? "FAILED" : "ALL PASSED");
  return g_failures != 0;
}
