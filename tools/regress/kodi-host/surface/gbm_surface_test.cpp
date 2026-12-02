// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades (1.3, list point 89): the surface of the window made again while Kodi runs, with Kodi's own
// GBMUtils.cpp and the destroy callback of DRMUtils.cpp (taken out of the tree under test by
// surface_src.py, fbcallback.inc), against a GBM and a libdrm of the test that behave as Mesa's
// dri2_drm_destroy_surface() and NVIDIA's egl-gbm FreeSurface() do: the EGL surface destroys every
// buffer of its gbm_surface, also those still locked, and calls their destroy callbacks.
//
//  1. the CGBMSurface that is replaced is freed (LeakSanitizer: the old deleter only destroyed the
//     gbm_surface), and nothing is given back to a gbm_surface or a buffer that is gone (AddressSanitizer
//     and the counts of this GBM: freeing it naively, as another build did, gives back freed buffers);
//  2. the buffers that stand for the window's (IOwnBuffers) in its queue are given back to their own;
//  3. the framebuffer of the buffer on the screen is closed, not removed, when CreateOutputSurface()
//     makes the surface again (MARK_BEFORE_DESTROY: the tree marks them, as surface_src.py found), so
//     that the plane keeps showing it; where the kernel refuses DRM_IOCTL_MODE_CLOSEFB it is removed;
//     a buffer that goes otherwise (Kodi ends) is removed, as before.
//
// Prints "GBM-SURFACE PASSED" when every check holds; each failed check says what it found.

#include "windowing/gbm/GBMUtils.h"
#include "windowing/gbm/drm/DRMFramebuffer.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <vector>

#include <xf86drmMode.h>

using namespace KODI::WINDOWING::GBM;

static int g_failures = 0;
#define CHECK(cond, ...) \
  do \
  { \
    if (!(cond)) \
    { \
      std::printf("FAIL: "); \
      std::printf(__VA_ARGS__); \
      std::printf("\n"); \
      g_failures++; \
    } \
  } while (0)

// ---------------------------------------------------------------------------------- the test's GBM

struct gbm_device
{
  int fd = 42;
};
struct gbm_bo
{
  gbm_surface* surface = nullptr;
  bool locked = false;
  void* data = nullptr;
  void (*destroy)(gbm_bo*, void*) = nullptr;
};
struct gbm_surface
{
  gbm_device* device = nullptr;
  std::vector<gbm_bo*> bos;
  size_t next = 0;
};

static std::set<const void*> g_alive; // surfaces and buffers that exist
static int g_releasedGone = 0; // gbm_surface_release_buffer() of a surface or buffer that is gone
static int g_surfacesDestroyed = 0;

extern "C"
{
gbm_device* gbm_create_device(int)
{
  return new gbm_device;
}
void gbm_device_destroy(gbm_device* d)
{
  delete d;
}
int gbm_device_get_fd(gbm_device* d)
{
  return d->fd;
}
gbm_device* gbm_bo_get_device(gbm_bo* bo)
{
  return bo->surface->device;
}
static gbm_surface* make_surface(gbm_device* d)
{
  auto* s = new gbm_surface;
  s->device = d;
  for (int i = 0; i < 4; i++)
  {
    auto* bo = new gbm_bo;
    bo->surface = s;
    s->bos.push_back(bo);
    g_alive.insert(bo);
  }
  g_alive.insert(s);
  return s;
}
gbm_surface* gbm_surface_create(gbm_device* d, uint32_t, uint32_t, uint32_t, uint32_t)
{
  return make_surface(d);
}
gbm_surface* gbm_surface_create_with_modifiers(
    gbm_device* d, uint32_t, uint32_t, uint32_t, const uint64_t*, const unsigned int)
{
  return make_surface(d);
}
gbm_bo* gbm_surface_lock_front_buffer(gbm_surface* s)
{
  // the buffer drawn last: the next free one (a frame was swapped into it)
  for (size_t n = 0; n < s->bos.size(); n++)
  {
    gbm_bo* bo = s->bos[(s->next + n) % s->bos.size()];
    if (!bo->locked)
    {
      bo->locked = true;
      s->next = (s->next + n + 1) % s->bos.size();
      return bo;
    }
  }
  return nullptr;
}
void gbm_surface_release_buffer(gbm_surface* s, gbm_bo* bo)
{
  if (!g_alive.count(s) || !g_alive.count(bo))
  {
    g_releasedGone++;
    return; // (not touched: it is gone)
  }
  bo->locked = false;
}
int gbm_surface_has_free_buffers(gbm_surface* s)
{
  for (gbm_bo* bo : s->bos)
    if (!bo->locked)
      return 1;
  return 0;
}
void gbm_surface_destroy(gbm_surface* s)
{
  g_alive.erase(s);
  g_surfacesDestroyed++;
  delete s;
}
void* gbm_bo_get_user_data(gbm_bo* bo)
{
  return bo->data;
}
void gbm_bo_set_user_data(gbm_bo* bo, void* data, void (*destroy)(gbm_bo*, void*))
{
  bo->data = data;
  bo->destroy = destroy;
}
}

// eglDestroySurface() of the window: every buffer of its gbm_surface goes, locked or not, and its
// destroy callback is called (Mesa: dri2_drm_destroy_surface(); NVIDIA: egl-gbm FreeSurface())
static void EglDestroySurface(gbm_surface* s)
{
  for (gbm_bo*& bo : s->bos)
  {
    if (bo->destroy)
      bo->destroy(bo, bo->data);
    g_alive.erase(bo);
    delete bo;
    bo = nullptr;
  }
  s->bos.clear();
}

// ------------------------------------------------------------------------------- the test's libdrm

static std::map<uint32_t, int> g_removed, g_closed; // framebuffer: times
static bool g_closeFbWorks = true;
extern "C"
{
int drmModeRmFB(int, uint32_t id)
{
  g_removed[id]++;
  return 0;
}
int drmModeCloseFB(int, uint32_t id)
{
  if (!g_closeFbWorks)
  {
    errno = EINVAL; // (a kernel before 6.8: an ioctl it does not know)
    return -EINVAL;
  }
  g_closed[id]++;
  return 0;
}
}

// Kodi's destroy callback of a framebuffer, as the tree under test has it (DRMUtils.cpp)
#include "utils/log.h"
#include "fbcallback.inc"

static uint32_t g_nextFb = 100;
static drm_fb* AddFb(gbm_bo* bo)
{
  // as CDRMUtils::DrmFbGetFromBo(): one framebuffer for each buffer, its user data
  if (auto* fb = static_cast<drm_fb*>(gbm_bo_get_user_data(bo)))
    return fb;
  auto* fb = new drm_fb;
  fb->bo = bo;
  fb->fb_id = g_nextFb++;
  gbm_bo_set_user_data(bo, fb, DrmFbDestroyCallback);
  return fb;
}

// ------------------------------------------------------------------------------------ own buffers

struct COwn : IOwnBuffers
{
  gbm_bo bos[3];
  int held[3] = {};
  int next = 0;
  int released = 0;
  gbm_bo* LockFront() override
  {
    const int i = next++ % 3;
    held[i]++;
    return &bos[i];
  }
  void Release(gbm_bo* bo) override
  {
    released++;
    held[bo - bos]--;
  }
  bool HasFree() const override { return held[0] == 0 || held[1] == 0 || held[2] == 0; }
};

// ------------------------------------------------------------------------------------------- tests

// CWinSystemGbmEGLContext::CreateOutputSurface() of the tree under test: the window's buffers marked
// (where it marks them) before the EGL surface goes, then a new gbm_surface
static void RemakeSurface(CGBMUtils& gbm)
{
  auto& device = gbm.GetDevice();
#ifdef MARK_BEFORE_DESTROY
  if (device.HasSurface())
    device.GetSurface().ForEachWindowBuffer(KeepOnScreenWhenGone);
#endif
  EglDestroySurface(device.GetSurface().Get());
  CHECK(device.CreateSurface(1920, 1080, 0, nullptr, 0), "a surface could not be made again");
}

int main()
{
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  CGBMUtils gbm;
  CHECK(gbm.CreateDevice(3), "no device");
  auto& device = gbm.GetDevice();
  CHECK(device.CreateSurface(1920, 1080, 0, nullptr, 0), "no surface");

  // frames of the window: each locked buffer gets its framebuffer; the newest is on the screen
  gbm_bo* onScreen = nullptr;
  for (int frame = 0; frame < 6; frame++)
  {
    onScreen = device.GetSurface().LockFrontBuffer().Get();
    CHECK(onScreen, "frame %d: no buffer", frame);
    if (onScreen)
      AddFb(onScreen);
  }
  const uint32_t screenFb = onScreen ? static_cast<drm_fb*>(onScreen->data)->fb_id : 0;

  // 1 + 3: the surface is made again (another output format)
  RemakeSurface(gbm);
  CHECK(g_releasedGone == 0, "%d buffers were given back to a gbm_surface or buffer that is gone",
        g_releasedGone);
  CHECK(g_surfacesDestroyed == 1, "%d gbm_surfaces destroyed, not 1", g_surfacesDestroyed);
  CHECK(g_removed.count(screenFb) == 0,
        "the framebuffer on the screen (%u) was removed: the kernel turns its plane off",
        screenFb);
  CHECK(g_closed[screenFb] == 1, "the framebuffer on the screen (%u) was closed %d times, not once",
        screenFb, g_closed[screenFb]);
  int fbsGone = 0;
  for (uint32_t id = 100; id < g_nextFb; id++)
    fbsGone += g_removed[id] + g_closed[id];
  CHECK(fbsGone == static_cast<int>(g_nextFb - 100), "%d framebuffers released, not %u", fbsGone,
        g_nextFb - 100);

  // 3: the kernel refuses CLOSEFB: removed, as before
  for (int frame = 0; frame < 2; frame++)
    if (gbm_bo* bo = device.GetSurface().LockFrontBuffer().Get())
      onScreen = bo, AddFb(bo);
  const uint32_t secondFb = static_cast<drm_fb*>(onScreen->data)->fb_id;
  g_closeFbWorks = false;
  RemakeSurface(gbm);
  g_closeFbWorks = true;
  CHECK(g_removed[secondFb] == 1, "with no CLOSEFB, the framebuffer on the screen (%u) was removed "
                                  "%d times, not once",
        secondFb, g_removed[secondFb]);

  // 2: buffers that stand for the window's in the queue are given back when it is made again
  auto own = std::make_shared<COwn>();
  device.GetSurface().SetOwnBuffers(own);
  for (int frame = 0; frame < 2; frame++)
    device.GetSurface().LockFrontBuffer();
  device.GetSurface().SetOwnBuffers(nullptr);
  RemakeSurface(gbm);
  CHECK(own->released == 2, "%d of the 2 own buffers queued were given back", own->released);
  CHECK(g_releasedGone == 0, "%d buffers were given back to a gbm_surface or buffer that is gone",
        g_releasedGone);

  // 3: a buffer that goes otherwise (Kodi ends: its surface is not made again) is removed
  if (gbm_bo* bo = device.GetSurface().LockFrontBuffer().Get())
  {
    const uint32_t id = AddFb(bo)->fb_id;
    EglDestroySurface(device.GetSurface().Get());
    CHECK(g_removed[id] == 1 && g_closed[id] == 0,
          "the framebuffer of a buffer that goes at the end (%u) was not removed as before", id);
  }

  std::printf(g_failures ? "GBM-SURFACE FAILED (%d)\n" : "GBM-SURFACE PASSED\n", g_failures);
  // (the CGBMUtils of the test outlives main's checks: LeakSanitizer reads the rest at exit)
  return g_failures ? 1 : 0;
}
