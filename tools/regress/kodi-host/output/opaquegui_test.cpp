/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Hades
 *
 * The interface alone goes out without its alpha (COpaqueGui). The tree's own FlipPage(),
 * PictureUnderGui(), OpaqueGuiFb() and DrmOpaqueFbGetFromBo() (opaquegui_gen.py) drive a simulated
 * driver whose CRTC has a background that is not black: a plane that shows a buffer with alpha and
 * nothing under it lets that background through.
 */
#include "windowing/gbm/drm/FbModifiers.h"
#include "windowing/gbm/drm/OpaqueGui.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>

#define HAS_GBM_MODIFIERS 1
#define DRM_MODE_ATOMIC_NONBLOCK 0x0200
#define DRM_MODE_ATOMIC_ALLOW_MODESET 0x0400

using namespace KODI::WINDOWING::GBM;

static int g_failures = 0;
static int g_checks = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what.c_str());
  g_failures += !ok;
}

enum { LOGDEBUG, LOGWARNING, LOGERROR };
static int g_warnings = 0;
static int g_errors = 0;
struct CLog
{
  template<typename... A>
  static void LogF(int level, A&&...)
  {
    g_warnings += level == LOGWARNING;
    g_errors += level == LOGERROR;
  }
};

// A buffer of GBM and the framebuffers of the kernel
struct gbm_bo
{
  uint32_t format;
  uint64_t modifier;
  int planes{1};
  struct drm_fb* fb{nullptr};
};
union gbm_bo_handle
{
  uint32_t u32;
};
static uint32_t gbm_bo_get_format(gbm_bo* bo) { return bo->format; }
static uint64_t gbm_bo_get_modifier(gbm_bo* bo) { return bo->modifier; }
static uint32_t gbm_bo_get_width(gbm_bo*) { return 3840; }
static uint32_t gbm_bo_get_height(gbm_bo*) { return 2160; }
static int gbm_bo_get_plane_count(gbm_bo* bo) { return bo->planes; }
static gbm_bo_handle gbm_bo_get_handle_for_plane(gbm_bo*, int i) { return {7u + i}; }
static uint32_t gbm_bo_get_stride_for_plane(gbm_bo*, int i) { return 15360u >> i; }
static uint32_t gbm_bo_get_offset(gbm_bo*, int i) { return 100u * i; }

struct Kernel
{
  struct Fb
  {
    uint32_t format;
    uint64_t modifier;
    uint32_t flags;
    uint32_t planes;
  };
  std::map<uint32_t, Fb> fbs;
  uint32_t next{40};
  bool makes{true};
  int asked{0};
} g_kernel;

static int drmModeAddFB2WithModifiers(int, uint32_t, uint32_t, uint32_t format,
                                      const uint32_t handles[4], const uint32_t[4],
                                      const uint32_t[4], const uint64_t modifiers[4], uint32_t* id,
                                      uint32_t flags)
{
  ++g_kernel.asked;
  if (!g_kernel.makes || (modifiers[0] && !(flags & DRM_MODE_FB_MODIFIERS)))
  {
    errno = EINVAL;
    return -1;
  }
  *id = g_kernel.next++;
  uint32_t planes = 0;
  while (planes < 4 && handles[planes])
    ++planes;
  g_kernel.fbs[*id] = {format, modifiers[0], flags, planes};
  return 0;
}

struct drm_fb
{
  uint32_t fb_id{0};
  uint32_t format{0};
  uint32_t opaque_fb_id{0};
  uint32_t opaquePlane{0};
  bool opaqueFits{false};
  std::shared_ptr<const uint32_t> alpha;
  struct Own
  {
    uint32_t handle{0}, width{0}, height{0}, pitch{0};
    uint64_t modifier{0};
  };
  std::optional<Own> own;
};
static const drm_fb::Own* OwnFramebufferOf(gbm_bo* bo)
{
  return bo->fb && bo->fb->own ? &*bo->fb->own : nullptr;
}

enum PlaneType { PLANE_TYPE_ANY };
struct CDRMPlane
{
  uint32_t id;
  std::map<uint32_t, uint64_t> takes; //!< format -> its modifier
  std::map<std::string, uint64_t> cached;
  int asked{0};
  uint32_t GetPlaneId() const { return id; }
  std::optional<uint64_t> GetPropertyValue(const char* name) const
  {
    const auto it = cached.find(name);
    return it == cached.end() ? std::nullopt : std::optional<uint64_t>(it->second);
  }
  bool Check(uint64_t, uint64_t, uint32_t format, uint64_t modifier, void*, PlaneType)
  {
    ++asked;
    const auto it = takes.find(format);
    return it != takes.end() && (modifier == DRM_FORMAT_MOD_INVALID || it->second == modifier);
  }
};

struct CDRMUtils
{
  int m_fd{3};
  bool packed{false};
  CDRMPlane* m_gui_plane{nullptr};
  CDRMPlane* m_video_plane{nullptr};
  bool FramePackedByOffsets() const { return packed; }
  drm_fb* DrmFbGetFromBo(gbm_bo* bo)
  {
    if (!bo->fb)
    {
      bo->fb = new drm_fb;
      bo->fb->fb_id = g_kernel.next++;
      bo->fb->format = bo->format;
      g_kernel.fbs[bo->fb->fb_id] = {bo->format, bo->modifier, 0, 1};
    }
    return bo->fb;
  }
  uint32_t DrmOpaqueFbGetFromBo(gbm_bo* bo, uint32_t format = DRM_FORMAT_XRGB8888);
  uint32_t OpaqueGuiFb(gbm_bo* bo, drm_fb& fb, CDRMPlane& plane);
};

struct CModesetRetry
{
  using Clock = std::chrono::steady_clock;
};
struct RetiredVideoLayer
{
};
static bool CommitsModeset(bool need, bool active, const CModesetRetry&, CModesetRetry::Clock::time_point)
{
  return need && active;
}

struct CDRMAtomic : CDRMUtils
{
  bool m_need_modeset{false};
  bool m_active{true};
  CModesetRetry m_modesetRetry;
  bool m_bufferTaken{true};
  bool m_flipRefused{false};
  bool m_flipDropped{false};
  bool m_lastCommitRefused{false};
  std::unique_ptr<int> m_refusedTest;
  std::weak_ptr<RetiredVideoLayer> m_retiredVideoLayer;
  COpaqueGui m_opaqueGui;

  // The request, and the driver
  std::map<CDRMPlane*, uint64_t> request;
  uint32_t refuses{0}; //!< a format whose frames the driver refuses, though the plane lists it
  bool detachesGui{false}; //!< no control is visible: a frame that is not drawn takes the plane off
  int commits{0};

  std::optional<uint64_t> RequestValue(CDRMPlane* plane, const char*) const
  {
    const auto it = request.find(plane);
    return it == request.end() ? std::nullopt : std::optional<uint64_t>(it->second);
  }
  bool AddProperty(CDRMPlane* plane, const char*, uint64_t value)
  {
    request[plane] = value;
    return true;
  }
  void SettleModeset(bool, CModesetRetry::Clock::time_point) {}
  bool DrmAtomicCommit(int fb, int, bool rendered, bool)
  {
    ++commits;
    m_lastCommitRefused = false;
    CDRMPlane* output = m_gui_plane ? m_gui_plane : m_video_plane;
    if (rendered)
      request[output] = fb;
    else if (detachesGui && m_gui_plane && m_video_plane)
      request[m_gui_plane] = 0;
    for (const auto& [plane, value] : request)
    {
      if (value && refuses && g_kernel.fbs[value].format == refuses)
        m_lastCommitRefused = true;
    }
    if (!m_lastCommitRefused)
    {
      for (const auto& [plane, value] : request)
        plane->cached["FB_ID"] = value;
    }
    request.clear();
    return !m_lastCommitRefused;
  }
  bool PictureUnderGui(bool videoLayer) const;
  void FlipPage(gbm_bo* bo, bool rendered, bool videoLayer, bool async);
};

#include "opaquegui.inc"

constexpr uint64_t TILED = 0x0200000000000001;

struct Screen
{
  CDRMPlane gui{11, {{DRM_FORMAT_ARGB8888, TILED}, {DRM_FORMAT_XRGB8888, TILED},
                     {DRM_FORMAT_ARGB2101010, TILED}, {DRM_FORMAT_XRGB2101010, TILED}}, {}};
  CDRMPlane video{12, {{DRM_FORMAT_XRGB8888, TILED}}, {}};
  CDRMAtomic drm;
  gbm_bo a{DRM_FORMAT_ARGB8888, TILED};
  gbm_bo b{DRM_FORMAT_ARGB8888, TILED};
  explicit Screen(bool dual = true)
  {
    g_kernel = {};
    g_warnings = g_errors = 0;
    drm.m_gui_plane = &gui;
    drm.m_video_plane = dual ? &video : nullptr;
  }
  ~Screen()
  {
    delete a.fb;
    delete b.fb;
  }
  uint32_t Format(CDRMPlane& plane) const
  {
    const uint64_t fb = plane.GetPropertyValue("FB_ID").value_or(0);
    return fb ? g_kernel.fbs.at(fb).format : 0;
  }
  void Video(uint32_t fb) { drm.AddProperty(&video, "FB_ID", fb); }
};

int main()
{
  static_assert(COpaqueGui::WithoutAlpha(DRM_FORMAT_ABGR2101010) == DRM_FORMAT_XBGR2101010);
  static_assert(COpaqueGui::WithoutAlpha(DRM_FORMAT_XRGB8888) == DRM_FORMAT_INVALID);
  static_assert(COpaqueGui::WithoutAlpha(DRM_FORMAT_ABGR16161616F) == DRM_FORMAT_INVALID);
  {
    Screen s;
    s.drm.FlipPage(&s.a, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_XRGB8888, "the interface alone goes out without alpha");
    const auto& fb = g_kernel.fbs.at(s.gui.cached["FB_ID"]);
    Check(fb.modifier == TILED && (fb.flags & DRM_MODE_FB_MODIFIERS), "with the layout of its buffer");
    const int asked = g_kernel.asked;
    s.drm.FlipPage(&s.b, true, false, true);
    s.drm.FlipPage(&s.a, true, false, true);
    s.drm.FlipPage(&s.b, true, false, true);
    Check(g_kernel.asked == asked + 1 && s.gui.asked == 2,
          "each buffer has its view made once and the plane asked once");
    s.drm.FlipPage(&s.a, true, true, true);
    Check(s.Format(s.gui) == DRM_FORMAT_ARGB8888, "over a video plane it keeps its alpha");
    s.drm.FlipPage(&s.b, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_XRGB8888, "and goes out without it again after the video");
  }
  {
    Screen s;
    s.a.planes = 2;
    s.drm.FlipPage(&s.a, true, false, true);
    Check(g_kernel.fbs.at(s.gui.cached["FB_ID"]).planes == 2, "a compressed buffer keeps both planes");
  }
  {
    Screen s;
    s.a.format = DRM_FORMAT_ARGB2101010;
    s.drm.FlipPage(&s.a, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_XRGB2101010, "a window of 10 bits stays in 10 bits");
    Check(s.drm.DrmOpaqueFbGetFromBo(&s.a) == 0, "and is still no transport of native Dolby Vision");
    Check(s.drm.DrmOpaqueFbGetFromBo(&s.b) != 0, "which takes one of 8 bits");
  }
  {
    // the video starts and the interface is not drawn again
    Screen s;
    s.drm.FlipPage(&s.a, true, false, true);
    s.Video(900);
    g_kernel.fbs[900] = {DRM_FORMAT_NV12, 0, 0, 2};
    s.drm.FlipPage(nullptr, false, true, true);
    Check(s.Format(s.gui) == DRM_FORMAT_ARGB8888 && s.gui.cached["FB_ID"] == s.a.fb->fb_id,
          "a picture that comes under a frame already shown is not hidden by it");
    s.drm.FlipPage(nullptr, false, true, true);
    Check(s.gui.cached["FB_ID"] == s.a.fb->fb_id, "and the frame stays with its alpha");
  }
  {
    Screen s;
    s.drm.FlipPage(&s.a, true, false, true);
    s.Video(900);
    s.drm.detachesGui = true;
    s.drm.FlipPage(nullptr, false, true, true);
    Check(s.gui.cached["FB_ID"] == 0, "an interface with nothing to show still leaves its plane");
  }
  {
    // native Dolby Vision, or anything else, took the plane since
    Screen s;
    s.drm.FlipPage(&s.a, true, false, true);
    s.gui.cached["FB_ID"] = 777;
    g_kernel.fbs[777] = {DRM_FORMAT_XRGB8888, 0, 0, 1};
    s.drm.FlipPage(nullptr, false, true, true);
    Check(s.gui.cached["FB_ID"] == 777, "an old frame never comes back over what the plane shows");
  }
  {
    Screen s;
    s.drm.FlipPage(&s.a, true, false, true);
    delete s.a.fb;
    s.a.fb = nullptr;
    const uint64_t shown = s.gui.cached["FB_ID"];
    s.drm.FlipPage(nullptr, false, true, true);
    Check(s.gui.cached["FB_ID"] == shown, "nor the framebuffer of a buffer that is gone");
  }
  {
    // the last picture of a video stays under the interface until the next video has one
    Screen s;
    const auto layer = std::make_shared<RetiredVideoLayer>();
    s.drm.m_retiredVideoLayer = layer;
    s.drm.FlipPage(&s.a, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_ARGB8888, "a picture that waits for its successor is not hidden");
  }
  {
    Screen s;
    s.video.cached["FB_ID"] = 900;
    s.drm.FlipPage(&s.a, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_ARGB8888, "nor one that the video plane still shows");
    s.Video(0);
    s.drm.FlipPage(&s.b, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_XRGB8888, "until the commit that takes it off");
    s.Video(901);
    g_kernel.fbs[901] = {DRM_FORMAT_NV12, 0, 0, 2};
    s.drm.FlipPage(&s.a, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_ARGB8888, "nor one that comes with this very commit");
  }
  {
    Screen s;
    s.gui.takes = {{DRM_FORMAT_ARGB8888, TILED}, {DRM_FORMAT_XRGB8888, 5}};
    s.drm.FlipPage(&s.a, true, false, true);
    s.drm.FlipPage(&s.a, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_ARGB8888 && g_kernel.asked == 0 && s.gui.asked == 1,
          "a plane without the format in that layout gets the frame as before");
  }
  {
    Screen s;
    g_kernel.makes = false;
    s.drm.FlipPage(&s.a, true, false, true);
    s.drm.FlipPage(&s.a, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_ARGB8888 && g_kernel.asked == 1 && g_errors == 1,
          "a view that cannot be made is asked for once, and the frame goes out");
  }
  {
    Screen s;
    s.drm.refuses = DRM_FORMAT_XRGB8888;
    s.drm.FlipPage(&s.a, true, false, true);
    s.drm.FlipPage(&s.b, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_ARGB8888 && g_warnings == 1,
          "a driver that refuses the first frame gets them with alpha, and it is said once");
    s.drm.FlipPage(&s.a, true, false, true);
    Check(g_warnings == 1 && !s.drm.m_lastCommitRefused, "and is not asked again");
  }
  {
    Screen s;
    s.drm.FlipPage(&s.a, true, false, true);
    s.drm.refuses = DRM_FORMAT_XRGB8888;
    s.drm.FlipPage(&s.b, true, false, true);
    s.drm.refuses = 0;
    s.drm.FlipPage(&s.b, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_XRGB8888 && g_warnings == 0,
          "a format that the driver took is not blamed for a later refusal");
  }
  {
    // the refused frame is not the one the plane shows
    Screen s;
    s.drm.FlipPage(&s.a, true, false, true);
    s.drm.refuses = DRM_FORMAT_XRGB8888;
    s.drm.FlipPage(&s.b, true, false, true);
    s.drm.refuses = 0;
    s.drm.FlipPage(nullptr, false, true, true);
    Check(s.gui.cached["FB_ID"] == s.a.fb->fb_id, "after a refused frame, the one shown gets its alpha");
  }
  {
    Screen s;
    s.drm.packed = true;
    s.drm.FlipPage(&s.a, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_ARGB8888, "a frame packed for 3D goes out as it was tested");
    s.drm.packed = false;
    s.b.format = DRM_FORMAT_ARGB8888;
    s.drm.DrmFbGetFromBo(&s.b)->own = drm_fb::Own{9, 3840, 4500, 15360, 0};
    s.drm.FlipPage(&s.b, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_ARGB8888, "and so does one in a buffer of the driver");
    Check(g_kernel.fbs.at(s.drm.DrmOpaqueFbGetFromBo(&s.b)).format == DRM_FORMAT_XRGB8888,
          "whose view for native Dolby Vision is made as before");
  }
  {
    // the only plane shows the interface, or the video drawn into its buffer
    Screen s(false);
    s.drm.FlipPage(&s.a, true, false, true);
    Check(s.Format(s.gui) == DRM_FORMAT_XRGB8888, "a single plane goes out without alpha");
    CDRMPlane other{21, {{DRM_FORMAT_ARGB8888, TILED}}, {}};
    s.drm.m_gui_plane = nullptr;
    s.drm.m_video_plane = &other;
    s.drm.FlipPage(&s.a, true, false, true);
    Check(s.Format(other) == DRM_FORMAT_ARGB8888, "another plane is asked for itself");
  }
  std::printf("OPAQUEGUI %s (%d checks, %d failures)\n", g_failures ? "FAILED" : "PASSED", g_checks,
              g_failures);
  return g_failures ? 1 : 0;
}
