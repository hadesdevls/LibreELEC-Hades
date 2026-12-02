// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY: the HDR10 test patterns (packages/mediacenter/hades-patterns) drawn by the video shaders
// of Kodi's own renderer, as an HDR display gets them (no tone mapping, BT.2020 in and out), on a software OpenGL ES
// (zink on lavapipe): the files of the tree (system/shaders/GLES, gles_yuv2rgb_basic.frag for a picture of three
// 16-bit planes, XBMC_YV12_HI, with Hades' chroma (gles_yuv2rgb_chroma.frag, Lanczos 3), gles_tonemap.frag, the dither's files and gles_yuv2rgb.vert put together as
// YUV2RGBProgressiveShader does), the matrix that Kodi's CConvertMatrix makes for it (kodi_yuvmat), the planes as
// CLinuxRendererGLES uploads them (GL_R16, the 10-bit codes as they are), into an RGB10_A2 target of the picture's
// size (RGBA32F: what the shader writes, quantized to 10 bits here, as the GPU's conversion to a 10-bit output
// rounds), read back. For every pattern, every pixel where the picture is flat (5x5 luma, chroma 4 samples around) must be
// the code of its Y'CbCr in full range: round(1023 R'), R' = (Y - 64)/876 + 1.4746 (Cr - 512)/896 ... (BT.2020 NCL).
// MUTATE=1: one code more is expected in pattern 7: it must fail.
// usage: patterns_shader_test <Kodi tree> <hades-patterns-hdr10.mkv> <pictures> <16 floats of m_yuvmat>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures;
static void Check(int ok, const char* what)
{
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_failures;
}

static char* Slurp(const char* path)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  char* s = malloc((size_t)n + 1);
  if (fread(s, 1, (size_t)n, f) != (size_t)n)
    n = 0;
  s[n] = 0;
  fclose(f);
  return s;
}

static void InsertAt(char** s, size_t pos, const char* t)
{
  const size_t n = strlen(*s), tl = strlen(t);
  *s = realloc(*s, n + tl + 1);
  memmove(*s + pos + tl, *s + pos, n - pos + 1);
  memcpy(*s + pos, t, tl);
}

// CRenderSystemGLES::GetShaderPath() on OpenGL ES 3.x: GLES/3.1 where the file is there, else GLES/2.0
static char* Resolve(const char* tree, const char* name)
{
  char path[4096];
  snprintf(path, sizeof path, "%s/system/shaders/GLES/3.1/%s", tree, name);
  char* s = Slurp(path);
  if (s)
    return s;
  snprintf(path, sizeof path, "%s/system/shaders/GLES/2.0/%s", tree, name);
  return Slurp(path);
}

// CShader::LoadSource(): the defines after the #version line
static char* Load(const char* tree, const char* name, const char* defines)
{
  char* s = Resolve(tree, name);
  if (!s)
    return NULL;
  char* v = strstr(s, "#version");
  size_t pos = 0;
  if (v && strchr(v, '\n'))
    pos = (size_t)(strchr(v, '\n') - s) + 1;
  InsertAt(&s, pos, defines);
  return s;
}

// CShader::InsertSource(): the file before the first place of loc
static int Insert(char** s, const char* tree, const char* name, const char* loc)
{
  char* t = Resolve(tree, name);
  char* at = t ? strstr(*s, loc) : NULL;
  if (at)
    InsertAt(s, (size_t)(at - *s), t);
  free(t);
  return at != NULL;
}

static GLuint Compile(GLenum type, const char* src)
{
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  GLint ok = 0;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok)
  {
    char log[4096];
    glGetShaderInfoLog(s, sizeof log, NULL, log);
    printf("shader: %s\n", log);
    return 0;
  }
  return s;
}

static int g_w, g_h;
static int shown;
static double g_margin = 1.0;
// the shader's output, read as floats (RGBA32F): a software GL's own store of 10-bit codes is not the GPU's
#define TARGET_FORMAT GL_RGBA32F
static uint16_t *g_y, *g_u, *g_v;

int main(int argc, char** argv)
{
  if (argc < 4 + 16)
    return 2;
  const char* tree = argv[1];
  const int wanted = atoi(argv[3]);
  float mat[16];
  for (int i = 0; i < 16; ++i)
    mat[i] = (float)atof(argv[4 + i]);
  const int mutate = getenv("MUTATE") && !strcmp(getenv("MUTATE"), "1");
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

  // the program, as YUV2RGBProgressiveShader puts it together for a picture of 16-bit planes shown as it is
  // (YUV2RGBProgressiveShader: a 10-bit 4:2:0 picture is planar 4:2:0, so its chroma is Hades' own, Lanczos 3,
  // AddChromaDefines(); its file before the tone mapping's)
  const char* defines = "#define XBMC_YV12_HI\n#define KODI_CHROMA\n#define KODI_CHROMA_LANCZOS3\n";
  char* vs = Load(tree, "gles_yuv2rgb.vert", defines);
  char* fs = Load(tree, "gles_yuv2rgb_basic.frag", defines);
  int ok = vs && fs && Insert(&fs, tree, "gles_yuv2rgb_chroma.frag", "void main()") &&
           Insert(&fs, tree, "gles_tonemap.frag", "void main()") &&
           Insert(&fs, tree, "gles_dither_uniforms.frag", "void main()") &&
           Insert(&fs, tree, "gles_dither_body.frag", "gl_FragColor");
  GLuint v = ok ? Compile(GL_VERTEX_SHADER, vs) : 0, f = ok ? Compile(GL_FRAGMENT_SHADER, fs) : 0;
  if (!v || !f)
  {
    Check(0, "Kodi's YUV shader of GLES builds");
    return 1;
  }
  GLuint prog = glCreateProgram();
  glAttachShader(prog, v);
  glAttachShader(prog, f);
  glLinkProgram(prog);

  AVFormatContext* fc = NULL;
  if (avformat_open_input(&fc, argv[2], NULL, NULL) < 0 || avformat_find_stream_info(fc, NULL) < 0)
    return 1;
  const int vsi = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
  const AVCodec* codec = avcodec_find_decoder(fc->streams[vsi]->codecpar->codec_id);
  AVCodecContext* dec = avcodec_alloc_context3(codec);
  avcodec_parameters_to_context(dec, fc->streams[vsi]->codecpar);
  if (avcodec_open2(dec, codec, NULL) < 0)
    return 1;
  AVPacket* pkt = av_packet_alloc();
  AVFrame* fr = av_frame_alloc();
  GLuint tex[3], target, fbo, vao, vbo[2], ibo;
  glGenTextures(3, tex);
  glGenTextures(1, &target);
  glGenFramebuffers(1, &fbo);
  glGenVertexArrays(1, &vao);
  glGenBuffers(2, vbo);
  glGenBuffers(1, &ibo);
  int decoded = 0, eof = 0;
  long equal = 0, off1 = 0, more = 0;
  while (decoded < wanted && !eof)
  {
    if (av_read_frame(fc, pkt) < 0)
    {
      avcodec_send_packet(dec, NULL);
      eof = 1;
    }
    else if (pkt->stream_index == vsi)
      avcodec_send_packet(dec, pkt);
    av_packet_unref(pkt);
    while (decoded < wanted && avcodec_receive_frame(dec, fr) == 0)
    {
      const int index = decoded++;
      g_w = fr->width;
      g_h = fr->height;
      const int cw = g_w / 2, ch = g_h / 2;
      g_y = realloc(g_y, (size_t)g_w * g_h * 2);
      g_u = realloc(g_u, (size_t)cw * ch * 2);
      g_v = realloc(g_v, (size_t)cw * ch * 2);
      for (int y = 0; y < g_h; ++y)
        memcpy(g_y + (size_t)y * g_w, fr->data[0] + (ptrdiff_t)y * fr->linesize[0], (size_t)g_w * 2);
      for (int y = 0; y < ch; ++y)
      {
        memcpy(g_u + (size_t)y * cw, fr->data[1] + (ptrdiff_t)y * fr->linesize[1], (size_t)cw * 2);
        memcpy(g_v + (size_t)y * cw, fr->data[2] + (ptrdiff_t)y * fr->linesize[2], (size_t)cw * 2);
      }
      av_frame_unref(fr);
      // the planes as CLinuxRendererGLES has them for YUV420P10: three GL_R16 textures of the codes as they are
      uint16_t* planes[3] = {g_y, g_u, g_v};
      glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
      for (int p = 0; p < 3; ++p)
      {
        glBindTexture(GL_TEXTURE_2D, tex[p]);
        glTexImage2D(GL_TEXTURE_2D, 0, 0x822A /* GL_R16_EXT */, p ? cw : g_w, p ? ch : g_h, 0, GL_RED,
                     GL_UNSIGNED_SHORT, planes[p]);
        // (the chroma read GL_NEAREST by a filter of more than one sample: CLinuxRendererGLES::SetChroma())
        const GLint filter = p ? GL_NEAREST : GL_LINEAR;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      }
      if (index == 0)
      {
        glBindTexture(GL_TEXTURE_2D, target);
        glTexStorage2D(GL_TEXTURE_2D, 1, TARGET_FORMAT, g_w, g_h);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
      }
      glBindFramebuffer(GL_FRAMEBUFFER, fbo);
      glViewport(0, 0, g_w, g_h);
      glDisable(GL_BLEND);
      glUseProgram(prog);
      for (int p = 0; p < 3; ++p)
      {
        glActiveTexture(GL_TEXTURE0 + p);
        glBindTexture(GL_TEXTURE_2D, tex[p]);
      }
      glActiveTexture(GL_TEXTURE0);
      glUniform1i(glGetUniformLocation(prog, "m_sampY"), 0);
      glUniform1i(glGetUniformLocation(prog, "m_sampU"), 1);
      glUniform1i(glGetUniformLocation(prog, "m_sampV"), 2);
      glUniform2f(glGetUniformLocation(prog, "m_step"), 1.0f / g_w, 1.0f / g_h);
      glUniformMatrix4fv(glGetUniformLocation(prog, "m_yuvmat"), 1, GL_FALSE, mat);
      glUniform1f(glGetUniformLocation(prog, "m_alpha"), 1.0f);
      glUniform4f(glGetUniformLocation(prog, "m_chromaSize"), (float)cw, (float)ch, 1.0f / cw, 1.0f / ch);
      // (the chroma of the patterns' HEVC says no siting: Kodi takes it as left, the default of HEVC)
      glUniform2f(glGetUniformLocation(prog, "m_chromaShift"), 0.25f, 0.0f);
      const float ident[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
      const float proj[16] = {2.0f / g_w, 0, 0, 0, 0, 2.0f / g_h, 0, 0, 0, 0, 1, 0, -1, -1, 0, 1};
      glUniformMatrix4fv(glGetUniformLocation(prog, "m_proj"), 1, GL_FALSE, proj);
      glUniformMatrix4fv(glGetUniformLocation(prog, "m_model"), 1, GL_FALSE, ident);
      const GLfloat vert[4][3] = {{0, 0, 0}, {(float)g_w, 0, 0}, {(float)g_w, (float)g_h, 0}, {0, (float)g_h, 0}};
      const GLfloat tc[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
      const GLubyte idx[4] = {0, 1, 3, 2};
      glBindVertexArray(vao);
      glBindBuffer(GL_ARRAY_BUFFER, vbo[0]);
      glBufferData(GL_ARRAY_BUFFER, sizeof vert, vert, GL_STATIC_DRAW);
      GLint lv = glGetAttribLocation(prog, "m_attrpos");
      glVertexAttribPointer((GLuint)lv, 3, GL_FLOAT, GL_FALSE, 0, 0);
      glEnableVertexAttribArray((GLuint)lv);
      glBindBuffer(GL_ARRAY_BUFFER, vbo[1]);
      glBufferData(GL_ARRAY_BUFFER, sizeof tc, tc, GL_STATIC_DRAW);
      const char* attr[3] = {"m_attrcordY", "m_attrcordU", "m_attrcordV"};
      for (int a = 0; a < 3; ++a)
      {
        GLint la = glGetAttribLocation(prog, attr[a]);
        if (la >= 0)
        {
          glVertexAttribPointer((GLuint)la, 2, GL_FLOAT, GL_FALSE, 0, 0);
          glEnableVertexAttribArray((GLuint)la);
        }
      }
      glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
      glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);
      glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_BYTE, 0);
      glBindVertexArray(0);
      float* out = malloc((size_t)g_w * g_h * 4 * sizeof(float));
      glPixelStorei(GL_PACK_ALIGNMENT, 4);
      glReadPixels(0, 0, g_w, g_h, GL_RGBA, GL_FLOAT, out);
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      if (glGetError() != GL_NO_ERROR)
      {
        Check(0, "the picture could not be drawn or read");
        return 1;
      }
      // the target's row r is the picture's row r (the projection puts y = 0 at the bottom and so does the read)
      long pe = 0, p1 = 0, pm = 0;
      for (int y = 2; y < g_h - 2; ++y)
        for (int x = 2; x < g_w - 2; ++x)
        {
          const int Y = g_y[(size_t)y * g_w + x];
          int flat = 1;
          for (int dy = -2; dy <= 2 && flat; ++dy)
            for (int dx = -2; dx <= 2 && flat; ++dx)
              flat = g_y[(size_t)(y + dy) * g_w + x + dx] == Y;
          const int cx = x / 2, cy = y / 2;
          if (!flat || cx < 4 || cy < 4 || cx >= cw - 4 || cy >= ch - 4)
            continue;
          const int U = g_u[(size_t)cy * cw + cx], V = g_v[(size_t)cy * cw + cx];
          for (int dy = -4; dy <= 4 && flat; ++dy)
            for (int dx = -4; dx <= 4 && flat; ++dx)
              flat = g_u[(size_t)(cy + dy) * cw + cx + dx] == U && g_v[(size_t)(cy + dy) * cw + cx + dx] == V;
          if (!flat)
            continue;
          const double yn = (Y + (mutate && index == 7) - 64) / 876.0, cb = (U - 512) / 896.0, cr = (V - 512) / 896.0;
          const double kr = 0.2627, kb = 0.0593, kg = 1 - kr - kb;
          const double r = yn + 2 * (1 - kr) * cr, b = yn + 2 * (1 - kb) * cb, gg = (yn - kr * r - kb * b) / kg;
          const double rgb[3] = {r, gg, b};
          // what the shader wrote, quantized to 10 bits as the conversion of a float to a 10-bit normalized
          // value rounds (to the nearest); and how close to a half code it came (the margin of the result)
          const float* o = out + ((size_t)y * g_w + x) * 4;
          int got[3];
          for (int c = 0; c < 3; ++c)
          {
            const double v = (o[c] < 0 ? 0 : o[c] > 1 ? 1 : o[c]) * 1023.0;
            got[c] = (int)floor(v + 0.5);
            const double m = fabs(v - floor(v) - 0.5);
            if (m < g_margin)
              g_margin = m;
          }
          int d = 0;
          for (int c = 0; c < 3; ++c)
          {
            double e = rgb[c] < 0 ? 0 : rgb[c] > 1 ? 1 : rgb[c];
            const int want = (int)floor(e * 1023.0 + 0.5);
            const int dd = abs(got[c] - want);
            d = dd > d ? dd : d;
          }
          if (d && getenv("SHOW") && shown < 12)
          {
            static int seen[1024];
            if (!seen[Y])
            {
              seen[Y] = 1;
              ++shown;
              printf("  off: Y %d Cb %d Cr %d got %d %d %d, exact %.4f %.4f %.4f\n", Y, U, V, got[0], got[1], got[2],
                     rgb[0] * 1023, rgb[1] * 1023, rgb[2] * 1023);
              printf("  float out %.4f %.4f %.4f\n", o[0] * 1023.0, o[1] * 1023.0, o[2] * 1023.0);
            }
          }
          if (d == 0)
            ++pe;
          else if (d == 1)
            ++p1;
          else
            ++pm;
        }
      free(out);
      equal += pe;
      off1 += p1;
      more += pm;
      printf("picture %d: %ldx%ld, %ld pixels equal, %ld off by 1, %ld more\n", index, (long)g_w, (long)g_h, pe, p1, pm);
      fflush(stdout);
    }
  }
  printf("S1: %d pictures, %ld pixels equal, %ld off by 1, %ld more; the closest any value came to a half code: "
         "%.4f of a code\n", decoded, equal, off1, more, g_margin);
  Check(decoded == wanted && equal > 0 && off1 + more == 0,
        "S1: every flat pixel of every HDR10 pattern drawn by Kodi's shaders is the code of its Y'CbCr in full range");
  printf("%s\n", g_failures ? "FAILED" : "ALL PASSED");
  fflush(stdout);
  _Exit(g_failures != 0);
}
