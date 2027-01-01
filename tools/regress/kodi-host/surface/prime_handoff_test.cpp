// SPDX-License-Identifier: GPL-2.0-or-later
// Test the factory, window and atomic decisions from the tree. The driver,
// plane search and frame queue are stand-ins. No physical scanout here.

#include "windowing/gbm/VideoLayerBridge.h"

#include <iostream>
#include <map>
#include <optional>
#include <vector>

using namespace KODI::WINDOWING::GBM;

constexpr int DRM_MODE_ATOMIC_NONBLOCK = 2;

struct Plane
{
  uint32_t id;
  uint32_t GetId() const { return id; }
  int GetFormat() const { return 12; }
  int GetModifier() const { return 13; }
};

struct CDRMAtomic
{
  std::vector<std::unique_ptr<Plane>> m_planes;
  Plane *m_gui_plane, *m_video_plane;
  std::weak_ptr<RetiredVideoLayer> m_retiredVideoLayer;
  std::map<uint32_t, int> queued;

  bool refused{false}, denyOff{false}, fellBack{false}, m_active{true};
  bool asyncLast{false}, disabled{false}, lostPlane{false};

  CDRMAtomic()
  {
    for (unsigned id = 1; id <= 3; ++id)
      m_planes.emplace_back(std::make_unique<Plane>(Plane{id}));
    m_gui_plane = m_planes[0].get();
    m_video_plane = m_planes[1].get();
  }

  Plane* GetGuiPlane() { return m_gui_plane; }
  Plane* GetVideoPlane() { return m_video_plane; }
  void ReleaseVideoPlane() { m_video_plane = nullptr; }
  void FindGuiPlane(int, int) {}
  bool LastCommitRefused() const { return refused || fellBack; }
  void FinishRequest(bool) { queued.clear(); }

  bool AddProperty(Plane* p, const char* name, int value)
  {
    if (!value && denyOff)
      return false;

    if (name[0] == 'F')
      queued[p->id] = value;
    if (!value)
    {
      disabled |= p->id == 2 && name[0] == 'F';
      lostPlane |= p->id == 2 && name[0] == 'C';
    }
    return true;
  }

  std::optional<int> RequestValue(Plane* p, const char*) const
  {
    auto it = queued.find(p->id);
    return it != queued.end() ? std::optional<int>{it->second} : std::nullopt;
  }

  bool VideoBufferQueued() const;

#include "retire.inc"

  bool Submit(bool rendered, bool videoLayer, bool strict)
  {
    disabled = lostPlane = false;
    int flags = 0;
    const bool async = true, modeset = false, wanted = true;
    bool aheadFlag = false;
    bool* ahead = &aheadFlag;
    if (strict)
    {
#include "strict.inc"
    }
    else if (rendered)
    {
#include "ordinary.inc"
    }
    asyncLast = flags != 0;
    Plane* outputPlane = m_gui_plane ? m_gui_plane : m_video_plane;
    if (rendered && outputPlane)
      AddProperty(outputPlane, "FB_ID", 50);

    auto reject = [&]()
    {
      queued.clear();
      return false;
    };

#include "lookup.inc"
#include "detach.inc"
    if (refused)
      return reject();
#include "accepted.inc"
    return true;
  }
};
#include "queued.inc"

struct CWinSystemGbm
{
  std::shared_ptr<CDRMAtomic> m_DRM = std::make_shared<CDRMAtomic>();
  std::shared_ptr<CDRMAtomic> GetDrm() const { return m_DRM; }
#include "declarations.inc"
#include "members.inc"

  void Flip(bool rendered, bool videoLayer, bool strict = false)
  {
    if (strict)
    {
      m_DRM->Submit(rendered, videoLayer, strict);
      return;
    }
    auto atomicForCta = m_DRM;
#include "prepare.inc"
#include "picture.inc"
    m_DRM->Submit(rendered, videoLayer, strict);
#include "finish.inc"
  }

  void EGL()
  {
#include "egl.inc"
    // Single-plane output adopts the GUI plane, then clears its GUI role.
    m_DRM->m_video_plane = m_DRM->m_gui_plane;
    m_DRM->m_gui_plane = nullptr;
  }
};

#include "register.inc"

struct CVideoLayerBridgeDRMPRIME : CVideoLayerBridge
{
  std::shared_ptr<CDRMAtomic> drm;
  explicit CVideoLayerBridgeDRMPRIME(std::shared_ptr<CDRMAtomic> d) : drm(std::move(d)) {}
  int calls{0};
  void Disable() override { ++calls; }
};

struct CRendererDRMPRIME
{
  std::shared_ptr<CVideoLayerBridgeDRMPRIME> m_videoLayerBridge;
  static CRendererDRMPRIME* Create(CWinSystemGbm* winSystem)
  {
    auto drm = winSystem->GetDrm();
#include "reserve.inc"
  }

  void Draw()
  {
    auto drm = m_videoLayerBridge->drm;
    if (auto* plane = drm->GetVideoPlane())
      drm->AddProperty(plane, "FB_ID", 70);
  }
};

using Renderer = std::unique_ptr<CRendererDRMPRIME>;

std::weak_ptr<CVideoLayerBridge> Play(CWinSystemGbm& w)
{
  Renderer renderer(CRendererDRMPRIME::Create(&w));
  renderer->Draw();
  w.Flip(true, true);
  return renderer->m_videoLayerBridge;
}

int main()
{
  int failures = 0;
  const auto check = [&](bool pass, const char* name)
  {
    std::cout << (pass ? "ok " : "FAIL ") << name << '\n';
    failures += !pass;
  };

  {
    CWinSystemGbm w;
    auto prior = Play(w);
    Renderer next(CRendererDRMPRIME::Create(&w));
    w.Flip(false, false);
    check(w.m_DRM->GetVideoPlane() && !prior.expired(),
          "modeset before the first frame preserves the plane and buffer");
    w.Flip(true, true);
    w.Flip(true, false);
    check(!prior.expired() && !next->m_videoLayerBridge->calls,
          "video flag without a buffer and menu redraw do not count as a picture");
    w.m_DRM->refused = true;
    for (int n = 0; n < 2; ++n)
    {
      next->Draw();
      w.Flip(true, true);
      check(!prior.expired(), "failed first pictures cannot evict the prior buffer");
    }
    w.m_DRM->refused = false;
    next->Draw();
    w.Flip(true, true);
    check(prior.expired() && !w.m_DRM->disabled && !w.m_DRM->asyncLast,
          "direct successor takes over the same plane");
    w.Flip(true, false);
    check(next->m_videoLayerBridge->calls == 1,
          "an active renderer can still hide video behind the GUI");
  }
  {
    CWinSystemGbm w;
    auto prior = Play(w);
    w.EGL();
    w.Flip(true, false);
    check(!w.m_DRM->GetGuiPlane() && w.m_DRM->GetVideoPlane() == w.m_DRM->m_planes[0].get(),
          "EGL retains the single output plane");
    check(w.m_DRM->disabled && w.m_DRM->lostPlane && prior.expired(),
          "old framebuffer and CRTC detached with replacement");
    check(!w.m_DRM->asyncLast, "wait for handoff");
    w.Flip(true, false);
    check(w.m_DRM->asyncLast, "ordinary asynchronous flips resume");
  }
  {
    CWinSystemGbm w;
    auto prior = Play(w);
    w.Flip(false, false);
    check(!prior.expired() && !w.m_DRM->disabled, "no replacement keeps the old buffer");
    w.m_DRM->refused = true;
    w.Flip(true, false);
    check(!prior.expired(), "refused commit keeps the old buffer");
    w.m_DRM->refused = false;
    w.m_DRM->fellBack = true;
    w.Flip(true, false);
    check(!prior.expired(), "fallback to previous request keeps its buffer");
    w.m_DRM->fellBack = false;
    w.m_DRM->denyOff = true;
    w.Flip(true, false);
    check(!prior.expired(), "missing plane properties keep the buffer");
    w.m_DRM->denyOff = false;
    w.Flip(true, false);
    check(prior.expired() && w.m_DRM->disabled, "retry releases the buffer on acceptance");
  }
  {
    CWinSystemGbm w;
    auto prior = Play(w);
    w.EGL();
    w.m_DRM->refused = true;
    w.Flip(true, false, true);
    check(!prior.expired() && !w.m_DRM->asyncLast, "native output refusal preserves the buffer");
    w.m_DRM->refused = false;
    w.Flip(true, false, true);
    check(prior.expired() && w.m_DRM->disabled && !w.m_DRM->asyncLast,
          "native output can take over without an ordinary flip");
    w.Flip(true, false, true);
    check(w.m_DRM->asyncLast, "native asynchronous flips resume");
  }
  {
    CWinSystemGbm w;
    auto prior = Play(w);
    w.EGL();
    w.m_DRM->m_video_plane = w.m_DRM->m_planes[1].get();
    w.Flip(true, false);
    check(!w.m_DRM->disabled && prior.expired() &&
              w.m_DRM->GetVideoPlane() == w.m_DRM->m_planes[1].get(),
          "EGL can reuse the same plane without disabling it");
  }
  {
    CWinSystemGbm w;
    auto prior = Play(w);
    w.m_DRM->m_video_plane = w.m_DRM->m_planes[2].get();
    Renderer next(CRendererDRMPRIME::Create(&w));
    next->Draw();
    w.Flip(false, true);
    check(w.m_DRM->disabled && prior.expired() &&
              w.m_DRM->GetVideoPlane() == w.m_DRM->m_planes[2].get(),
          "direct replacement on a different plane");
  }
  {
    CWinSystemGbm w;
    auto prior = Play(w);
    Renderer skipped(CRendererDRMPRIME::Create(&w));
    auto abandoned = std::weak_ptr<CVideoLayerBridge>(skipped->m_videoLayerBridge);
    skipped.reset();
    w.EGL();
    check(!prior.expired() && abandoned.expired(), "keep only the first owner through rapid changes");
    w.Flip(true, false);
    check(prior.expired() && w.m_DRM->disabled, "replacement releases the original owner");
  }
  {
    CWinSystemGbm w;
    w.Flip(true, false);
    check(!w.m_DRM->disabled && !w.m_videoLayerBridge && w.m_DRM->asyncLast,
          "ordinary GUI remains unchanged");
  }
  if (!failures)
    std::cout << "PRIME-HANDOFF PASSED\n";
  return failures ? 1 : 0;
}
