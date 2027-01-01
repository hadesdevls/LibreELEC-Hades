/*
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The light and the saturation of a picture subtitle, which can be others in an HDR video, and the pixels of one that
 *  is drawn into PQ: with the settings, the conversions and the upload of the tree (bitmapcolour_gen.py) and its shader,
 *  on Mesa's software GPU, into a 10-bit picture, against the same sum in floating point.
 */
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlayImage.h"
#include "cores/VideoPlayer/VideoRenderers/OverlayColour.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

// (what Mesa keeps until the end is not a leak of the tree's, and that report would come before what is printed)
extern "C" const char* __asan_default_options()
{
  return "detect_leaks=0";
}

static int failures = 0, checks = 0;
static void Check(const std::string& what, bool ok)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
  }
}

// ---- the settings
struct CSettings
{
#include "bitmapcolour_keys.h"
  std::map<std::string, int> values{{SETTING_SUBTITLES_HADESBITMAPBRIGHTNESS, 100},
                                    {SETTING_SUBTITLES_HADESBITMAPSATURATION, 100},
                                    {SETTING_SUBTITLES_HADESBITMAPBRIGHTNESSHDR, -1},
                                    {SETTING_SUBTITLES_HADESBITMAPSATURATIONHDR, -1}};
  int GetInt(const std::string& id) const { return values.at(id); }
};
struct IntegerSettingOption
{
  std::string label;
  int value;
  IntegerSettingOption(std::string l, int v) : label(std::move(l)), value(v) {}
};
struct Setting
{
  std::string id;
  const std::string& GetId() const { return id; }
};
using SettingConstPtr = std::shared_ptr<const Setting>;
struct StringUtils
{
  static std::string Format(const std::string& f, int n) { return f + std::to_string(n); }
};
struct Strings
{
  std::string Get(int n) const { return n == 67559 ? "as in SDR" : n == 14047 ? "%" : "?"; }
  const Strings& GetLocalizeStrings() const { return *this; }
};
struct CSubtitlesSettings
{
  CSettings* m_settings;
  int GetBitmapBrightnessPerc(bool hdrVideo) const;
  int GetBitmapSaturationPerc(bool hdrVideo) const;
  static void SettingOptionsBitmapInHdrFiller(const SettingConstPtr& setting,
                                              std::vector<IntegerSettingOption>& list,
                                              int& current);
};
static CSettings settings;
static CSubtitlesSettings subtitles{&settings};
static unsigned esMajor = 3;
struct CServiceBroker
{
  static CServiceBroker* GetSettingsComponent()
  {
    static CServiceBroker b;
    return &b;
  }
  static CServiceBroker* GetRenderSystem() { return GetSettingsComponent(); }
  static Strings GetResourcesComponent() { return {}; }
  CSubtitlesSettings* GetSubtitlesSettings() { return &subtitles; }
  CSettings* GetSettings() { return &settings; }
  void GetRenderVersion(unsigned int& major, unsigned int& minor) const { major = esMajor, minor = 0; }
};
#include "bitmapcolour_settings.h"

namespace OVERLAY
{
#include "bitmapcolour_util.h"
} // namespace OVERLAY
using namespace OVERLAY;

// ---- what makes the textures again
struct Renderer
{
  std::array<int, 4> m_bitmapColour{100, 100, 100, 100};
  int released = 0;
  void ReleaseCache() { ++released; }
  bool Load()
  {
    [[maybe_unused]] const auto* settings = &subtitles;
    released = 0;
#include "bitmapcolour_change.h"
    return released == 1;
  }
};

// ---- what the player says of the video
enum class StreamHdrType
{
  HDR_TYPE_NONE,
  HDR_TYPE_HDR10,
  HDR_TYPE_DOLBYVISION,
  HDR_TYPE_HLG,
  HDR_TYPE_HDR10PLUS
};
struct CDVDStreamInfo
{
  StreamHdrType hdrType{StreamHdrType::HDR_TYPE_NONE};
  int colorTransferCharacteristic{2};
};
enum
{
  AVCOL_TRC_BT709 = 1,
  AVCOL_TRC_SMPTE2084 = 16,
  AVCOL_TRC_ARIB_STD_B67 = 18
};
static bool HdrVideo(StreamHdrType type, int transfer)
{
  struct
  {
    CDVDStreamInfo hint;
  } m_CurrentVideo{{type, transfer}};
  struct Told
  {
    bool hdr{false};
    void SetHdrVideo(bool h) { hdr = h; }
  } told;
  Told* m_VideoPlayerSubtitle = &told;
  {
#include "bitmapcolour_video.h"
  }
  return told.hdr;
}

// ---- the upload
#define USE_PREMULTIPLIED_ALPHA 1
static bool limitedOutput = false;
static bool HDROverlayLimitedRange()
{
  return limitedOutput;
}
static int eights = 0; // textures of 8 bits
static void LoadTexture(GLenum target, int w, int h, int stride, float* u, float* v, bool, const void* pixels)
{
  // (as Kodi's, whose words are ARGB)
  ++eights;
  std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
    {
      uint32_t px;
      std::memcpy(&px, static_cast<const uint8_t*>(pixels) + static_cast<size_t>(y) * stride + x * 4, 4);
      uint8_t* to = &rgba[(static_cast<size_t>(y) * w + x) * 4];
      to[0] = px >> PIXEL_RSHIFT, to[1] = px >> PIXEL_GSHIFT, to[2] = px >> PIXEL_BSHIFT, to[3] = px >> PIXEL_ASHIFT;
    }
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(target, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  *u = *v = 1.0f;
}
#define VerifyGLState() Check("GL takes the texture", glGetError() == GL_NO_ERROR)
struct Texture
{
  GLuint id = 0;
  bool m_pma = false, m_isHDROverlay = false;
  float m_u = 0, m_v = 0;
  Texture(const CDVDOverlayImage& o, bool toSrgb, const std::vector<uint32_t>* paletteOverride)
  {
    m_isHDROverlay = o.m_isHDROverlay;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
#include "bitmapcolour_upload.h"
  }
  ~Texture() { glDeleteTextures(1, &id); }
};

static bool OpenGl()
{
  auto get = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  EGLDisplay dpy = get ? get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, nullptr) : EGL_NO_DISPLAY;
  EGLint major = 0, minor = 0, n = 0;
  EGLConfig cfg;
  const EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  const EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
  const EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API) ||
      !eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n)
    return false;
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
  return ctx != EGL_NO_CONTEXT && pb != EGL_NO_SURFACE && eglMakeCurrent(dpy, pb, pb, ctx);
}

constexpr int W = 256, H = 8; // the entries of the palette, one a column

// the texture drawn over a grey of 10 bits, as COverlayTextureGLES::Render() draws it: the codes that are left
static std::vector<uint32_t> Drawn(const Texture& t, int grey)
{
  static GLuint program = 0, fb = 0, to = 0;
  if (!program)
  {
    const char* vs = "#version 100\nattribute vec2 p;varying vec4 m_cord0;"
                     "void main(){gl_Position=vec4(p*2.0-1.0,0.0,1.0);m_cord0=vec4(p,0.0,1.0);}";
    const char* fs =
#include "bitmapcolour_shader.h"
        ;
    program = glCreateProgram();
    for (const auto& [kind, text] : {std::pair{GLenum(GL_VERTEX_SHADER), vs}, {GLenum(GL_FRAGMENT_SHADER), fs}})
    {
      const GLuint s = glCreateShader(kind);
      const char* from = std::strstr(text, "#version");
      glShaderSource(s, 1, &from, nullptr);
      glCompileShader(s);
      glAttachShader(program, s);
    }
    glBindAttribLocation(program, 0, "p");
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    Check("the shader of the tree links", ok);
    glGenTextures(1, &to);
    glBindTexture(GL_TEXTURE_2D, to);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGB10_A2, W, H);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, to, 0);
    Check("a picture of 10 bits", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  }
  glViewport(0, 0, W, H);
  glDisable(GL_DITHER);
  glClearColor(grey / 1023.0f, grey / 1023.0f, grey / 1023.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  glUseProgram(program);
  glUniform1f(glGetUniformLocation(program, "m_pma"), 1.0f);
  glEnable(GL_BLEND);
  glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glBindTexture(GL_TEXTURE_2D, t.id);
  const float quad[] = {0, 0, t.m_u, 0, 0, t.m_v, t.m_u, t.m_v};
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
  glEnableVertexAttribArray(0);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  std::vector<uint32_t> px(W * H);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, px.data());
  return px;
}

int main()
{
  // ---- which video is HDR
  using enum StreamHdrType;
  Check("SDR", !HdrVideo(HDR_TYPE_NONE, AVCOL_TRC_BT709) && !HdrVideo(HDR_TYPE_NONE, 2));
  for (const auto type : {HDR_TYPE_HDR10, HDR_TYPE_DOLBYVISION, HDR_TYPE_HLG, HDR_TYPE_HDR10PLUS})
    Check("the kinds of HDR", HdrVideo(type, 2));
  Check("PQ that says no more", HdrVideo(HDR_TYPE_NONE, AVCOL_TRC_SMPTE2084));
  Check("HLG that says no more", HdrVideo(HDR_TYPE_NONE, AVCOL_TRC_ARIB_STD_B67));

  // ---- which value applies
  CDVDOverlayImage o;
  Check("an overlay starts as one of SDR", !o.IsOfHdrVideo());
  o.SetBitmapSubtitle(true);
  const auto set = [](int light, int colour, int lightHdr, int colourHdr)
  {
    settings.values = {{CSettings::SETTING_SUBTITLES_HADESBITMAPBRIGHTNESS, light},
                       {CSettings::SETTING_SUBTITLES_HADESBITMAPSATURATION, colour},
                       {CSettings::SETTING_SUBTITLES_HADESBITMAPBRIGHTNESSHDR, lightHdr},
                       {CSettings::SETTING_SUBTITLES_HADESBITMAPSATURATIONHDR, colourHdr}};
  };
  const auto is = [&](const char* what, bool hdr, float light, float colour)
  {
    o.SetOfHdrVideo(hdr);
    const CDVDOverlayImage copy(o); // (the overlay that is drawn is often a copy)
    Check(what, std::abs(BitmapSubtitleLight(copy) - light) < 1e-6f &&
                    std::abs(BitmapSubtitleSaturation(copy) - colour) < 1e-6f);
  };
  set(100, 100, -1, -1);
  is("as they come, SDR", false, 1, 1);
  is("as they come, HDR", true, 1, 1);
  set(80, 60, -1, -1);
  is("the ones of SDR in SDR", false, .8f, .6f);
  is("the ones of SDR in HDR, as before", true, .8f, .6f);
  set(80, 60, 40, 0);
  is("SDR does not see those of HDR", false, .8f, .6f);
  is("HDR has its own", true, .4f, 0);
  set(80, 60, 100, 100);
  is("HDR as made, SDR not", true, 1, 1);
  set(80, 60, 50, -1);
  is("one of its own and one as in SDR", true, .5f, .6f);
  o.SetBitmapSubtitle(false);
  is("a disc menu, never", true, 1, 1);
  o.SetBitmapSubtitle(true);

  // ---- a change makes the textures again, once
  Renderer r;
  set(100, 100, -1, -1);
  Check("nothing changed", !r.Load());
  for (const auto& v : std::vector<std::array<int, 4>>{
           {90, 100, -1, -1}, {90, 70, -1, -1}, {90, 70, 50, -1}, {90, 70, 50, 20}, {90, 70, 50, -1}})
  {
    set(v[0], v[1], v[2], v[3]);
    Check("a change", r.Load());
    Check("and no more", !r.Load());
  }

  // ---- the values offered
  for (const bool light : {true, false})
  {
    std::vector<IntegerSettingOption> list;
    int current = -1;
    CSubtitlesSettings::SettingOptionsBitmapInHdrFiller(
        std::make_shared<const Setting>(Setting{light ? CSettings::SETTING_SUBTITLES_HADESBITMAPBRIGHTNESSHDR
                                                      : CSettings::SETTING_SUBTITLES_HADESBITMAPSATURATIONHDR}),
        list, current);
    Check("as in SDR first", list.front().value == -1 && list.front().label == "as in SDR");
    Check("then 100 %", list[1].value == 100 && list[1].label == "%100");
    Check("down to the least", list.back().value == (light ? 10 : 0) && list.size() == (light ? 20u : 22u));
  }

  // ---- half floats: every one from 0 to 1 is itself, and what is between two goes to the nearest
  bool same = true, nearest = true;
  const auto value = [](int h)
  { return h < 0x400 ? h * 0x1p-24 : std::ldexp(1.0 + (h & 0x3ff) / 1024.0, (h >> 10) - 15); };
  for (int h = 0; h <= 0x3c00; ++h)
  {
    same &= HalfFloat(static_cast<float>(value(h))) == h;
    if (h < 0x3c00)
    {
      const double a = value(h), b = value(h + 1);
      nearest &= HalfFloat(static_cast<float>(a + (b - a) * .45)) == h &&
                 HalfFloat(static_cast<float>(a + (b - a) * .55)) == h + 1;
    }
  }
  Check("each half float is itself", same);
  Check("to the nearest", nearest);
  Check("no less than 0 and no more than 1", HalfFloat(-1.f) == 0 && HalfFloat(7.f) == 0x3c00);

  // ---- the pixels
  if (!OpenGl())
  {
    std::printf("FAIL: no EGL display of OpenGL ES 3\n");
    return 1;
  }
  CDVDOverlayImage pq;
  pq.SetBitmapSubtitle(true);
  pq.m_isHDROverlay = true;
  pq.width = W, pq.height = H, pq.linesize = W + 5; // (a line longer than the picture)
  pq.pixels.assign(static_cast<size_t>(pq.linesize) * H, 0);
  // eight alphas with the colours of subtitles from black to beyond their white in PQ
  const int alphas[] = {0, 20, 51, 90, 128, 170, 217, 255};
  for (int i = 0; i < W; ++i)
  {
    const int c = i / 8 * 5;
    pq.palette.push_back(uint32_t(alphas[i % 8]) << PIXEL_ASHIFT | uint32_t(c) << PIXEL_RSHIFT |
                         uint32_t(155 - c) << PIXEL_GSHIFT | uint32_t(c / 3 + 20) << PIXEL_BSHIFT);
    for (int y = 0; y < H; ++y)
      pq.pixels[static_cast<size_t>(y) * pq.linesize + i] = i;
  }
  // the largest distance to the sum in floating point, in codes of 10 bits
  const auto distance = [](const std::vector<uint32_t>& palette, const Texture& t, bool limited)
  {
    double worst = 0;
    for (const int grey : {0, 64, 200, 520})
    {
      const auto px = Drawn(t, grey);
      for (int y = 0; y < H; ++y)
        for (int i = 0; i < W; ++i)
        {
          const double a = (palette[i] >> PIXEL_ASHIFT & 255) / 255.0;
          int c = 0;
          for (const int shift : {PIXEL_RSHIFT, PIXEL_GSHIFT, PIXEL_BSHIFT})
          {
            double v = (palette[i] >> shift & 255) / 255.0;
            if (limited)
              v = (v * 219 + 16) / 255;
            const double want = v * 1023 * a + grey * (1 - a);
            worst = std::max(worst, std::abs(want - double(px[y * W + i] >> (10 * c++) & 1023)));
          }
        }
    }
    return worst;
  };
  for (const bool limited : {false, true})
  {
    limitedOutput = limited;
    eights = 0;
    const Texture fine(pq, false, nullptr);
    Check("a subtitle in PQ is not of 8 bits", eights == 0);
    const double d = distance(pq.palette, fine, limited);
    Check("within the rounding of the output: " + std::to_string(d), d < 1);
    // (what it was: the check can tell them apart)
    esMajor = 2;
    const Texture coarse(pq, false, nullptr);
    esMajor = 3;
    Check("OpenGL ES 2 has 8 bits", eights == 1);
    const double e = distance(pq.palette, coarse, limited);
    Check("which are further: " + std::to_string(e), e > 2 && e < 8);
    std::printf("%s range: %.2f codes of 10 bits at most, %.2f with 8 bits\n", limited ? "limited" : "full", d, e);
  }
  limitedOutput = false;
  // the light of the setting, which changes the palette
  std::vector<uint32_t> dim = pq.palette;
  AdjustColours(dim, .5f, .5f, true);
  Check("a palette that was changed", distance(dim, Texture(pq, false, &dim), false) < 1);
  // what stays as it was
  eights = 0;
  Texture(pq, true, &dim);
  Check("PQ that is drawn as SDR has 8 bits", eights == 1);
  pq.m_isHDROverlay = false;
  Texture(pq, false, nullptr);
  Check("SDR has 8 bits", eights == 2);
  pq.m_isHDROverlay = true;
  pq.SetBitmapSubtitle(false);
  Texture(pq, false, nullptr);
  Check("a disc menu has 8 bits", eights == 3);
  // an index past the palette is transparent
  pq.SetBitmapSubtitle(true);
  pq.palette.resize(100);
  std::vector<uint16_t> half;
  ConvertToHalfFloat(pq, half, nullptr, true);
  bool clear = half.size() == size_t(W) * H * 4;
  for (int i = 100; clear && i < W; ++i)
    for (int c = 0; c < 4; ++c)
      clear &= half[i * 4 + c] == 0;
  Check("an index past the palette is transparent", clear);

  std::printf("BITMAP COLOUR PASSED: %d checks, %d failed\n", checks, failures);
  return failures != 0;
}
