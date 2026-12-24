// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The two views of a 3D picture uploaded each to its half of the textures (KODI::HALVES, xbmc/cores/VideoPlayer/
// VideoRenderers/HalvesUploadGLES.h, as CLinuxRendererGLES::UploadHalves() calls it), against the picture of both that
// Kodi's own CMultiviewPacker makes of them in memory and that CLinuxRendererGLES::LoadPlane() uploads whole: every
// texel of the three planes, read back through a shader, is the sample of the joined picture. On a surfaceless
// EGL context of OpenGL ES 3 (Mesa's llvmpipe here), in the formats of the renderer: GL_R16_EXT for 10 bits,
// GL_R8, and GL_LUMINANCE with GL_ALPHA for 8 bits. The rows of each view have a padding of their own.
//   - Fit(): halves that do not fill the planes, or that cannot be uploaded as they lie, are refused
//   - the time of both ways for 3840x2160 per eye in 10 bits, for information
// usage: mvhevc_halves_gles     Prints FAIL lines and "N checks, M failed".
#include "MultiviewPacker.h"
#include "cores/VideoPlayer/VideoRenderers/HalvesUploadGLES.h"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
}

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int checks = 0, failed = 0;
#define CHECK(cond, ...) \
  do \
  { \
    ++checks; \
    if (!(cond)) \
    { \
      ++failed; \
      std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      std::printf(__VA_ARGS__); \
      std::printf("\n"); \
    } \
  } while (0)

static bool Context()
{
  auto display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
  if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr) || !eglBindAPI(EGL_OPENGL_ES_API))
    return false;
  const EGLint attributes[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  EGLContext context = eglCreateContext(display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attributes);
  return context != EGL_NO_CONTEXT && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
}

static GLuint Program()
{
  // the sample of a texel in two bytes; .r of a luminance or red texture, .a of an alpha one
  const char* vertex = "#version 300 es\nvoid main() { vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4.0 - 1.0; "
                       "gl_Position = vec4(p, 0.0, 1.0); }\n";
  const char* fragment = "#version 300 es\nprecision highp float; precision highp int; precision highp sampler2D;\n"
                         "uniform sampler2D t; uniform float top; uniform bool alpha; out vec4 c;\n"
                         "void main() { vec4 s = texelFetch(t, ivec2(gl_FragCoord.xy), 0);\n"
                         "int v = int((alpha ? s.a : s.r) * top + 0.5); c = vec4(v & 255, v >> 8, 0, 0) / 255.0; }\n";
  GLuint program = glCreateProgram();
  for (const auto& [kind, text] : {std::pair{GL_VERTEX_SHADER, vertex}, std::pair{GL_FRAGMENT_SHADER, fragment}})
  {
    GLuint shader = glCreateShader(kind);
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    glAttachShader(program, shader);
  }
  glLinkProgram(program);
  GLint linked = 0;
  glGetProgramiv(program, GL_LINK_STATUS, &linked);
  return linked ? program : 0;
}

struct Format
{
  const char* name;
  AVPixelFormat pixels;
  GLenum inside[3], outside[3]; // of the texture and of the data, plane by plane
};

static const Format FORMATS[] = {
    {"10 bits, R16", AV_PIX_FMT_YUV420P10LE, {GL_R16_EXT, GL_R16_EXT, GL_R16_EXT}, {GL_RED, GL_RED, GL_RED}},
    {"8 bits, R8", AV_PIX_FMT_YUV420P, {GL_R8, GL_R8, GL_R8}, {GL_RED, GL_RED, GL_RED}},
    {"8 bits, luminance and alpha",
     AV_PIX_FMT_YUV420P,
     {GL_LUMINANCE, GL_LUMINANCE, GL_ALPHA},
     {GL_LUMINANCE, GL_LUMINANCE, GL_ALPHA}},
};

static AVFrame* Made(AVPixelFormat pixels, int w, int h, int view, int padding)
{
  AVFrame* f = av_frame_alloc();
  f->format = pixels;
  f->width = w + padding; // (rows longer than the view, as each decoder leaves them)
  f->height = h + h / 2; // (rows below the view: a wrong row length reads other samples, not outside of the memory)
  f->pts = 1;
  f->sample_aspect_ratio = AVRational{1, 1};
  av_frame_get_buffer(f, 0);
  f->width = w;
  f->height = h;
  uint32_t state = 12345 + 777 * view;
  for (int p = 0; p < 3; ++p)
    for (int y = 0; y < (h + h / 2) / (p ? 2 : 1); ++y)
    {
      uint8_t* row = f->data[p] + static_cast<size_t>(y) * f->linesize[p];
      for (int x = 0; x < f->linesize[p] / (pixels == AV_PIX_FMT_YUV420P ? 1 : 2); ++x)
      {
        state = state * 1664525 + 1013904223;
        if (pixels == AV_PIX_FMT_YUV420P)
          row[x] = static_cast<uint8_t>(state >> 24);
        else
          reinterpret_cast<uint16_t*>(row)[x] = static_cast<uint16_t>(state >> 22);
      }
    }
  AVFrameSideData* sd = av_frame_new_side_data(f, AV_FRAME_DATA_VIEW_ID, sizeof(int));
  std::memcpy(sd->data, &view, sizeof(int));
  return f;
}

static AVFrame* Packed(const AVFrame* base, const AVFrame* other, bool apart)
{
  CMultiviewPacker packer(KODI::MULTIVIEW::BaseEye::LEFT, true);
  if (apart)
    packer.LeaveApart();
  AVFrame* b = av_frame_clone(base);
  AVFrame* o = av_frame_clone(other);
  packer.Add(b);
  CHECK(packer.Add(o) == CMultiviewPacker::Result::PICTURE, "no picture of two views");
  av_frame_free(&b);
  return o;
}

//! CVideoBufferFFmpeg::GetHalves()
static VideoHalves HalvesOf(const AVFrame* packed)
{
  VideoHalves halves;
  const CMultiviewPair* pair = CMultiviewPair::Of(packed);
  CHECK(pair != nullptr, "the views are not apart");
  if (!pair)
    return halves;
  const AVFrame* views[2] = {&pair->Left(), &pair->Right()};
  for (int half = 0; half < 2; ++half)
    for (int plane = 0; plane < 3; ++plane)
    {
      halves.plane[half][plane] = views[half]->data[plane];
      halves.stride[half][plane] = views[half]->linesize[plane];
    }
  halves.width = views[0]->width;
  halves.height = views[0]->height;
  return halves;
}

int main()
{
  if (!Context())
  {
    std::printf("FAIL no surfaceless OpenGL ES 3 context\n");
    return 1;
  }
  const std::string extensions = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
  std::printf("%s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
  CHECK(extensions.find("GL_EXT_texture_norm16") != std::string::npos, "no 16-bit textures");
  const GLuint program = Program();
  CHECK(program != 0, "the shader that reads the textures back");
  glUseProgram(program);
  GLuint vao, fbo;
  glGenVertexArrays(1, &vao);
  glBindVertexArray(vao);
  glGenFramebuffers(1, &fbo);

  for (const auto& [w, h] : {std::pair{1920, 1080}, std::pair{3840, 2160}, std::pair{1282, 722}})
    for (const Format& format : FORMATS)
    {
      const int bytes = format.pixels == AV_PIX_FMT_YUV420P ? 1 : 2;
      AVFrame* base = Made(format.pixels, w, h, 0, 0);
      AVFrame* other = Made(format.pixels, w, h, 1, 192);
      CHECK(base->linesize[0] != other->linesize[0], "both views with the same rows");
      AVFrame* whole = Packed(base, other, false);
      AVFrame* apart = Packed(base, other, true);
      const VideoHalves halves = HalvesOf(apart);
      CHECK(KODI::HALVES::Fit(halves, 2 * w, h, 1, 1, bytes), "%dx%d %s: does not fit", w, h, format.name);
      double ms[2] = {};
      for (int plane = 0; plane < 3; ++plane)
      {
        const int pw = plane ? w : 2 * w, ph = plane ? h / 2 : h;
        for (const bool byHalves : {false, true})
        {
          GLuint texture;
          glGenTextures(1, &texture);
          glBindTexture(GL_TEXTURE_2D, texture);
          const GLenum type = bytes == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE;
          glTexImage2D(GL_TEXTURE_2D, 0, format.inside[plane], pw, ph, 0, format.outside[plane], type, nullptr);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
          glBindTexture(GL_TEXTURE_2D, 0);
          glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
          const auto start = std::chrono::steady_clock::now();
          if (byHalves)
            KODI::HALVES::UploadPlane(GL_TEXTURE_2D, texture, GL_UNPACK_ROW_LENGTH, format.outside[plane], bytes,
                                      halves, plane, pw, ph);
          else
          {
            // CLinuxRendererGLES::LoadPlane()
            glBindTexture(GL_TEXTURE_2D, texture);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, whole->linesize[plane] / bytes);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, pw, ph, format.outside[plane], type, whole->data[plane]);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
          }
          ms[byHalves] +=
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
          GLint rowLength = -1;
          glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
          CHECK(rowLength == 0 && glGetError() == GL_NO_ERROR, "%s: the state left, or an error", format.name);

          GLuint target;
          glGenTextures(1, &target);
          glActiveTexture(GL_TEXTURE0);
          glBindTexture(GL_TEXTURE_2D, target);
          glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, pw, ph);
          glBindFramebuffer(GL_FRAMEBUFFER, fbo);
          glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
          glBindTexture(GL_TEXTURE_2D, texture);
          glUniform1f(glGetUniformLocation(program, "top"), bytes == 2 ? 65535.0f : 255.0f);
          glUniform1i(glGetUniformLocation(program, "alpha"), format.outside[plane] == GL_ALPHA);
          glViewport(0, 0, pw, ph);
          glDrawArrays(GL_TRIANGLE_STRIP, 0, 3);
          std::vector<uint8_t> read(static_cast<size_t>(pw) * ph * 4);
          glReadPixels(0, 0, pw, ph, GL_RGBA, GL_UNSIGNED_BYTE, read.data());
          CHECK(glGetError() == GL_NO_ERROR, "%s: reading back", format.name);
          size_t wrong = 0;
          for (int y = 0; y < ph; ++y)
          {
            const uint8_t* row = whole->data[plane] + static_cast<size_t>(y) * whole->linesize[plane];
            const uint8_t* got = read.data() + static_cast<size_t>(y) * pw * 4;
            for (int x = 0; x < pw; ++x)
              wrong += bytes == 2 ? got[4 * x] != row[2 * x] || got[4 * x + 1] != row[2 * x + 1] : got[4 * x] != row[x];
          }
          CHECK(wrong == 0, "%dx%d per eye, %s, plane %d, %s: %zu texels are not the joined picture's", w, h,
                format.name, plane, byHalves ? "by halves" : "whole", wrong);
          glDeleteTextures(1, &target);
          glDeleteTextures(1, &texture);
        }
      }
      std::printf("%dx%d per eye, %s: the same texels; whole %.1f ms, by halves %.1f ms (software GL)\n", w, h,
                  format.name, ms[0], ms[1]);

      // what does not fit is refused
      const auto refused = [&](const char* what, auto change, unsigned int pw, unsigned int ph)
      {
        VideoHalves other = halves;
        change(other);
        CHECK(!KODI::HALVES::Fit(other, pw, ph, 1, 1, bytes), "%s: taken", what);
      };
      const auto nothing = [](VideoHalves&) {};
      refused("a wider picture", nothing, 2 * w + 2, h);
      refused("a higher picture", nothing, 2 * w, h + 2);
      refused("no halves", [](VideoHalves& x) { x = {}; }, 0, h);
      refused("a plane missing", [](VideoHalves& x) { x.plane[1][2] = nullptr; }, 2 * w, h);
      refused("a row too short", [&](VideoHalves& x) { x.stride[1][0] = w * bytes - bytes; }, 2 * w, h);
      refused("a row from below", [&](VideoHalves& x) { x.stride[0][1] = -x.stride[0][1]; }, 2 * w, h);
      if (bytes == 2)
        refused("a row of half a sample", [](VideoHalves& x) { ++x.stride[0][0]; }, 2 * w, h);
      refused("a half of an odd width", [&](VideoHalves& x) { x.width = w - 1; }, 2 * w - 2, h);
      for (AVFrame** f : {&base, &other, &whole, &apart})
        av_frame_free(f);
    }
  std::printf("%d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
