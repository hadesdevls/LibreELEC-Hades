// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Which renderer a video of the DRM PRIME decoder gets while a second display is on: never one with a plane of its own,
// which that display could not read, if the picture can be drawn into the frame; and always one that shows it on the first
// display. The code is that of the tree (second_prime_gen.py), against a window system that the test plays.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

#define EGL_EXT_image_dma_buf_import_modifiers 1

struct AVDRMObjectDescriptor { uint64_t format_modifier{0}; };
struct AVDRMLayerDescriptor { uint32_t format{0}; };
struct AVDRMFrameDescriptor { AVDRMObjectDescriptor objects[1]; AVDRMLayerDescriptor layers[1]; };

struct CVideoBuffer
{
  virtual ~CVideoBuffer() = default;
  int GetFormat() const { return format; }
  int format{1};
};
struct CVideoBufferDRMPRIME : CVideoBuffer
{
  bool AcquireDescriptor() { ++held; return acquires; }
  void ReleaseDescriptor() { --held; }
  AVDRMFrameDescriptor* GetDescriptor() { return has ? &descriptor : nullptr; }
  uint32_t GetWidth() const { return 1920; }
  uint32_t GetHeight() const { return 1080; }
  AVDRMFrameDescriptor descriptor;
  bool acquires{true}, has{true};
  int held{0};
};
struct VideoPicture { CVideoBuffer* videoBuffer{nullptr}; };

struct CBaseRenderer { virtual ~CBaseRenderer() = default; };

struct CSettings
{
  static constexpr auto SETTING_VIDEOPLAYER_USEPRIMEDECODER = "decoder";
  static constexpr auto SETTING_VIDEOPLAYER_USEPRIMERENDERER = "renderer";
  bool GetBool(const std::string&) const { return decoder; }
  int GetInt(const std::string&) const { return renderer; }
  bool decoder{true};
  int renderer{0};
};
struct SettingsComponent
{
  std::shared_ptr<CSettings> GetSettings() { return settings; }
  std::shared_ptr<CSettings> settings{std::make_shared<CSettings>()};
};

struct Plane { uint32_t GetId() const { return 7; } };
struct CDRMAtomic
{
  Plane* GetGuiPlane() { return &plane; }
  Plane* GetVideoPlane() { return &plane; }
  bool FindVideoAndGuiPlane(uint32_t, uint64_t, uint64_t, uint64_t) { return planeTakes; }
  Plane plane;
  bool planeTakes{true};
};
struct CVideoLayerBridgeDRMPRIME { explicit CVideoLayerBridgeDRMPRIME(std::shared_ptr<CDRMAtomic>) {} };

struct CWinSystemBase
{
  virtual ~CWinSystemBase() = default;
  bool VideoInFrameWanted() const { return wanted; }
  bool wanted{false};
};
namespace KODI::WINDOWING::LINUX
{
struct CWinSystemEGL
{
  virtual ~CWinSystemEGL() = default;
  int GetEGLDisplay() const { return 1; }
};
} // namespace KODI::WINDOWING::LINUX
struct CWinSystemGbm : CWinSystemBase, KODI::WINDOWING::LINUX::CWinSystemEGL
{
  std::shared_ptr<CDRMAtomic> GetDrm() { return drm; }
  void RegisterVideoLayerBridge(std::shared_ptr<CVideoLayerBridgeDRMPRIME>, uint32_t) { ++registered; }
  std::shared_ptr<CDRMAtomic> drm{std::make_shared<CDRMAtomic>()};
  int registered{0};
};
static bool egl = true; //!< the driver draws this format from a buffer
struct CEGLImage
{
  explicit CEGLImage(int) {}
  bool SupportsFormatAndModifier(uint32_t, uint64_t) const { return egl; }
};

static CWinSystemGbm window;
static SettingsComponent settingsComponent;
struct CServiceBroker
{
  static SettingsComponent* GetSettingsComponent() { return &settingsComponent; }
  static CWinSystemBase* GetWinSystem() { return &window; }
};

struct CRendererDRMPRIME : CBaseRenderer
{
  static CBaseRenderer* Create(CVideoBuffer* buffer);
  bool ConfigChanged(const VideoPicture& picture);
  std::shared_ptr<CVideoLayerBridgeDRMPRIME> m_videoLayerBridge;
  int m_format{1};
};
struct CRendererDRMPRIMEGLES : CBaseRenderer
{
  static CBaseRenderer* Create(CVideoBuffer* buffer);
  static bool CanDraw(CVideoBuffer* buffer);
};

#include "second_prime.inc"

static int failed = 0, checks = 0;
static void expect(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

//! 'p' a plane of its own, 'g' into the frame, '-' neither
static char Gets(CVideoBuffer* buffer)
{
  const std::unique_ptr<CBaseRenderer> plane(CRendererDRMPRIME::Create(buffer));
  const std::unique_ptr<CBaseRenderer> frame(CRendererDRMPRIMEGLES::Create(buffer));
  expect(!plane || !frame, "only one of the two takes it");
  return plane ? 'p' : frame ? 'g' : '-';
}

int main()
{
  CSettings& set = *settingsComponent.settings;
  CVideoBufferDRMPRIME video;
  CVideoBuffer other;
  const auto now = [&](bool wanted, int renderer, bool draws, bool plane)
  {
    window.wanted = wanted;
    set.renderer = renderer;
    egl = draws;
    window.drm->planeTakes = plane;
    return Gets(&video);
  };

  // Without a second display, as Kodi has it
  expect(now(false, 0, true, true) == 'p', "direct to a plane, as the setting says");
  expect(now(false, 1, true, true) == 'g', "into the frame, as the setting says");
  expect(now(false, 0, true, false) == '-', "a plane that does not take it, and the setting asks for one: neither");
  expect(now(false, 1, false, true) == '-', "the driver does not draw it, and the setting asks for that: neither");

  // With one: into the frame, whatever the setting says
  expect(now(true, 0, true, true) == 'g', "with a second display, into the frame");
  expect(now(true, 1, true, true) == 'g', "... also where the setting says so already");
  expect(now(true, 0, true, false) == 'g', "... and where no plane takes it");
  // The first display comes first: a video that only its plane shows stays on it
  expect(now(true, 0, false, true) == 'p', "a video that the driver does not draw keeps its plane: no black picture");
  expect(now(true, 0, false, false) == '-', "neither, where neither can");

  set.decoder = false;
  for (const bool wanted : {false, true})
    for (const int renderer : {0, 1})
      expect(now(wanted, renderer, true, true) == '-', "the decoder is off: neither");
  set.decoder = true;

  window.wanted = true;
  set.renderer = 0;
  egl = true;
  expect(Gets(&other) == '-', "a buffer of another decoder is none of theirs");
  expect(Gets(nullptr) == '-', "no buffer: neither");

  // It comes on, and goes off, while the video plays
  CRendererDRMPRIME plays;
  const VideoPicture picture{&video};
  window.wanted = false;
  expect(!plays.ConfigChanged(picture), "nothing changes for the plane without a second display");
  window.wanted = true;
  expect(plays.ConfigChanged(picture), "a second display comes on while it plays: into the frame");
  egl = false;
  expect(!plays.ConfigChanged(picture), "... but not one that the driver does not draw: it would be made again for ever");
  video.format = 2;
  expect(plays.ConfigChanged(picture), "another format: made again, as always");

  // The descriptor of the buffer is given back, however it goes
  expect(video.held == 0, "each descriptor that was taken is given back");
  video.has = false;
  egl = true;
  expect(now(true, 0, true, true) == '-', "a buffer with no descriptor: neither");
  expect(video.held == 0, "... and given back too");

  if (failed)
    std::printf("FAILED (%d of %d)\n", failed, checks);
  else
    std::printf("PASSED\n");
  return failed != 0;
}
