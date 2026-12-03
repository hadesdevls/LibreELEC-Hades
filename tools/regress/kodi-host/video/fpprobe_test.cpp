// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// fpprobe_test.cpp (issue #33, Khazar321, 1.3, an NVIDIA card to a DENON AVR and a projector): the first frame
// packing worked, every later one was refused. Since 1.3 the display is told "no 3D" by the HDMI vendor InfoFrame when
// frame packing ends, and it stays on the connector (NV_HDMI_VSIF_METADATA) in 2D. The commit of the next frame-packed
// mode emptied it, the test commits that choose its buffers (CDRMAtomic::AskFramePacked(), made before that commit)
// did not, and nvidia-drm refuses a mode of a 3D layout while a vendor InfoFrame is set: every buffer seemed refused.
// Checked, with the rules of the tree (DRMStereo.h, ModeChangeHold.h, StereoOutputChoice.h):
//  1. the probe and the commit, over every state of the connector and of the request: what nvidia-drm's check
//     (nv_drm_crtc_atomic_check_frame_packed(), nvidia-open-kernel-modules-9084) says of the test is what it says of
//     the commit, and the case of the issue (the "no 3D" InfoFrame of an ended frame packing) is taken by both;
//  2. the change of mode of the next video is held for its output after a frame packing (the "no 3D" InfoFrame that
//     stays has nothing to do in a mode that the driver tells nothing of), and is not where it has a step to take;
//  3. the list of 3D modes: after a refusal, "Same as movie" is the entry of the mode that the automatic mode set,
//     and choosing it tries frame packing again;
//  4. in the source of the tree, that the code calls these rules so.
// Built with -DOLD_RULE the models decide as the code of 1.3 did, which must fail.
// Prints a FAIL line for each failed check, then "FP-PROBE PASSED|FAILED (<n> failed)".
#include "guilib/StereoOutputChoice.h"
#include "windowing/gbm/ModeChangeHold.h"
#include "windowing/gbm/drm/DRMStereo.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  if (!ok || std::getenv("FP_PROBE_VERBOSE"))
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
// the body of a function of a source, from its signature to the first line that is "}"
std::string Body(const std::string& text, const std::string& signature)
{
  const size_t at = text.find(signature);
  if (at == std::string::npos)
    return {};
  const size_t end = text.find("\n}\n", at);
  return text.substr(at, end == std::string::npos ? std::string::npos : end - at + 3);
}
bool Has(const std::string& text, const std::string& what)
{
  return text.find(what) != std::string::npos;
}

namespace S = KODI::WINDOWING::GBM::STEREO;
namespace SO = KODI::GUILIB::STEREO_OUTPUT;
using M = RenderStereoMode;
using KODI::WINDOWING::GBM::CModeChangeHold;

const char* const NV = "NV_HDMI_VSIF_METADATA";
const char* const H10P = "HDR10PLUS_VSIF";
constexpr uint64_t OWN = 7; // the blob of Kodi's own InfoFrame (the "no 3D" one after a frame packing)
constexpr uint64_t OTHER = 9; // one that is not Kodi's own (Dolby Vision, a Kodi before)
constexpr uint64_t PLUS = 11; // HDR10+ metadata

using Props = std::map<std::string, uint64_t>;

// What nvidia-drm's check says of a commit of a mode of a 3D layout: the value of each property after the commit is
// the one of the request, else the one the kernel keeps
bool DriverTakes(bool layoutMode, const Props& kernel, const Props& request)
{
  if (!layoutMode)
    return true;
  const auto final = [&](const char* name)
  {
    const auto r = request.find(name);
    if (r != request.end())
      return r->second;
    const auto k = kernel.find(name);
    return k != kernel.end() ? k->second : uint64_t{0};
  };
  return final(NV) == 0 && final(H10P) == 0;
}

// CDRMAtomic::AddLayoutModeInfoFramesOff() on a request, of a connector that has the properties in kernel
void LayoutModeInfoFramesOff(bool layoutMode, bool nvidiaDrm, const Props& kernel, Props& request)
{
  for (const char* name : S::NVIDIA_VENDOR_INFOFRAMES)
  {
    if (!kernel.contains(name))
      continue;
    const auto r = request.find(name);
    const uint64_t value = r != request.end() ? r->second : kernel.at(name);
    if (S::EmptiedWithMode(layoutMode, nvidiaDrm, value))
      request[name] = 0;
  }
}

// The test of the mode (AskFramePacked(): the request being made, duplicated)
Props Probe(bool layoutMode, bool nvidiaDrm, const Props& kernel, const Props& pending)
{
  Props request = pending;
#ifndef OLD_RULE
  LayoutModeInfoFramesOff(layoutMode, nvidiaDrm, kernel, request);
#else
  (void)layoutMode, (void)nvidiaDrm, (void)kernel;
#endif
  return request;
}

// The commit of the mode (PrepareStereoInfoFrame() on the request being made, the eyes drawn for the mode)
Props Commit(bool layoutMode, bool nvidiaDrm, const Props& kernel, const Props& pending, bool ownHeld)
{
  Props request = pending;
  const uint64_t held = kernel.contains(NV) ? kernel.at(NV) : 0;
#ifndef OLD_RULE
  LayoutModeInfoFramesOff(layoutMode, nvidiaDrm, kernel, request);
#else
  if (layoutMode && nvidiaDrm && S::TakeAwayHeldInfoFrame(true, held, ownHeld ? OWN : 0))
    request[NV] = 0;
#endif
  // (Kodi's own one: the step of NextInfoFrameStep(), the driver telling the display of a mode of a 3D layout)
  if (layoutMode && nvidiaDrm && ownHeld && held == OWN &&
      S::NextInfoFrameStep(S::Layout::NONE, true, S::Layout::NONE, true, false, false) ==
          S::InfoFrameStep::TAKE_AWAY)
    request[NV] = 0;
  return request;
}

void ProbeAndCommit()
{
  // the case of the issue: the "no 3D" InfoFrame of the frame packing that ended, nothing in the request
  {
    const Props kernel{{NV, OWN}, {H10P, 0}};
    const bool probe = DriverTakes(true, kernel, Probe(true, true, kernel, {}));
    const bool commit = DriverTakes(true, kernel, Commit(true, true, kernel, {}, true));
    check(commit, "issue: the commit of the second frame packing is taken");
    check(probe, "issue: the test of its buffers after an ended frame packing is taken (1.3: refused)");
  }
  // every state: the test says what the commit will be told
  int all = 0, same = 0, takenBoth = 0;
  for (const bool layoutMode : {false, true})
    for (const bool nvidiaDrm : {false, true})
      for (const uint64_t nv : {uint64_t{0}, OWN, OTHER})
        for (const uint64_t plus : {uint64_t{0}, PLUS})
          for (const int pendingNv : {-1, 0, static_cast<int>(OTHER)})
            for (const int pendingPlus : {-1, 0, static_cast<int>(PLUS)})
            {
              Props kernel{{H10P, plus}};
              if (nvidiaDrm)
                kernel[NV] = nv;
              Props pending;
              if (pendingNv >= 0 && nvidiaDrm)
                pending[NV] = static_cast<uint64_t>(pendingNv);
              if (pendingPlus >= 0)
                pending[H10P] = static_cast<uint64_t>(pendingPlus);
              const bool ownHeld = nv == OWN;
              const bool probe = DriverTakes(layoutMode && nvidiaDrm, kernel,
                                             Probe(layoutMode, nvidiaDrm, kernel, pending));
              const bool commit = DriverTakes(layoutMode && nvidiaDrm, kernel,
                                              Commit(layoutMode, nvidiaDrm, kernel, pending, ownHeld));
              ++all;
              same += probe == commit;
              takenBoth += probe && commit;
            }
  check(all == 216 && same == all,
        "every state: the test and the commit are told the same (" + std::to_string(same) + " of " +
            std::to_string(all) + ")");
  check(takenBoth == all, "every state: no vendor InfoFrame keeps a mode of a 3D layout from being taken (" +
                              std::to_string(takenBoth) + " of " + std::to_string(all) + ")");
  // nothing is emptied where it is not refused
  check(!S::EmptiedWithMode(false, true, OWN) && !S::EmptiedWithMode(true, false, PLUS) &&
            !S::EmptiedWithMode(true, true, 0) && S::EmptiedWithMode(true, true, OWN),
        "EmptiedWithMode(): only a set property, in a mode of a 3D layout, on nvidia-drm");
  check(!S::RefusesVendorInfoFrames(false, true) && !S::RefusesVendorInfoFrames(true, false) &&
            S::RefusesVendorInfoFrames(true, true),
        "RefusesVendorInfoFrames(): a mode of a 3D layout on nvidia-drm");
  check(std::string(S::NVIDIA_VENDOR_INFOFRAMES[0]) == NV && std::string(S::NVIDIA_VENDOR_INFOFRAMES[1]) == H10P,
        "the two properties that nvidia-drm's check names");
}

S::Mode ModeOf(int width, int height, uint32_t clock, int htotal, int vtotal, uint32_t flags = 0)
{
  S::Mode m;
  m.clock = clock;
  m.hdisplay = static_cast<uint16_t>(width);
  m.htotal = static_cast<uint16_t>(htotal);
  m.vdisplay = static_cast<uint16_t>(height);
  m.vtotal = static_cast<uint16_t>(vtotal);
  m.flags = flags;
  return m;
}

// CWinSystemGbm::ModeChangeOf() for a change of mode of the same window as a video opens, the eyes not drawn split
bool StereoBusy(bool infoFrame, S::Layout held, bool holdsNoLayout, const S::Mode& mode, bool aviCtaVic)
{
#ifndef OLD_RULE
  if (!infoFrame)
    return false;
  const bool driverTells = S::DriverTells(mode, S::LayoutOf(mode.flags) == S::Layout::NONE, aviCtaVic);
  return S::InfoFrameStepWithPlainMode(held, holdsNoLayout, driverTells, false);
#else
  (void)held, (void)holdsNoLayout, (void)mode, (void)aviCtaVic;
  return infoFrame;
#endif
}

bool HeldForHdrVideo(bool stereoBusy)
{
  CModeChangeHold::Change c;
  c.atomic = true;
  c.active = true;
  c.sameWindow = true;
  c.timingChanges = true;
  c.stereoBusy = stereoBusy;
  return CModeChangeHold::StartHolds(CModeChangeHold::Video::HDR, c);
}

void Hold()
{
  const S::Mode p24 = ModeOf(3840, 2160, 296703, 5500, 2250); // 2160p at 23.976 Hz: a number of HDMI's own
  const S::Mode p60 = ModeOf(3840, 2160, 594000, 4400, 2250);
  check(S::HasHdmiVic(p24) && !S::HasHdmiVic(p60), "2160p23.976 has an HDMI VIC, 2160p60 not");
  // the case of the issue: after a frame packing, the "no 3D" InfoFrame, to 2160p23.976 where the driver names the
  // format in the AVI InfoFrame (NV_HDMI_3D_AVI_CTA_VIC: the InfoFrame stayed with that mode, his kernel log)
  check(HeldForHdrVideo(StereoBusy(true, S::Layout::NONE, true, p24, true)),
        "issue: after a frame packing, the change of mode of the next video is held for its output (1.3: not)");
  check(HeldForHdrVideo(StereoBusy(true, S::Layout::NONE, true, p60, false)),
        "after a frame packing, to 2160p60: held");
  // where it has a step to take, the change of mode is not held, as before
  check(!HeldForHdrVideo(StereoBusy(true, S::Layout::NONE, true, p24, false)),
        "the \"no 3D\" one to be taken away (the driver tells the display of 2160p24 itself): not held");
  check(!HeldForHdrVideo(StereoBusy(true, S::Layout::SIDE_BY_SIDE_HALF, false, p60, false)),
        "the InfoFrame of a half layout (to end): not held");
  check(HeldForHdrVideo(StereoBusy(false, S::Layout::NONE, false, p24, false)),
        "no InfoFrame from Kodi: held, as before");
  check(!HeldForHdrVideo(true), "anything else of 3D to do: not held, as before");
}

// CStereoscopicsManager, as far as the list of 3D modes and a choice of the user go
struct Manager
{
  M setting = M::OFF;
  bool drawnForFramePacking = false;
  bool automatic = false;
  bool refused = false; // the window system: frame packing refused for this video
  int resolutionsSet = 0;

  // GetStereoOutputArrangement(): over/under for side by side of the automatic mode while frame packing is taken
  M Arrangement(M wanted, bool fromAuto) const
  {
    return SO::MayDrawForFramePacking(wanted, fromAuto) && !refused ? M::SPLIT_HORIZONTAL : wanted;
  }
  void SetStereoMode(M asked, M video)
  {
    const M wanted = asked == M::AUTO ? video : asked;
    const M apply = Arrangement(wanted, asked == M::AUTO);
    drawnForFramePacking = SO::DrawnForFramePacking(apply, wanted);
#ifndef OLD_RULE
    automatic = asked == M::AUTO;
#endif
    if (apply != setting)
    {
      setting = apply;
      ++resolutionsSet; // (the way of drawing changes: the resolution is set again)
    }
  }
  void SetStereoModeByUser(M chosen, M video)
  {
    const M before = setting;
    bool retried = false;
#ifndef OLD_RULE
    retried = SO::ChoiceRetriesRefused(chosen) && std::exchange(refused, false);
#endif
    SetStereoMode(chosen, video);
    if (retried && setting == before)
      ++resolutionsSet;
  }
  M Preselected() const { return SO::EntryOfModeInUse(setting, drawnForFramePacking, automatic); }
};

void List()
{
  // the case of the issue: Full-SBS, the automatic mode, frame packing refused (drawn side by side)
  Manager m;
  m.SetStereoMode(M::AUTO, M::SPLIT_VERTICAL);
  check(m.setting == M::SPLIT_HORIZONTAL && m.Preselected() == M::AUTO, "frame packing: Same as movie, as before");
  m.refused = true;
  m.SetStereoMode(M::AUTO, M::SPLIT_VERTICAL); // (the automatic mode after the refusal)
  check(m.setting == M::SPLIT_VERTICAL, "refused: drawn side by side");
  check(m.Preselected() == M::AUTO,
        "issue: after the refusal, the list preselects Same as movie, not Left/Right (1.3: Left/Right)");
  const int before = m.resolutionsSet;
  m.SetStereoModeByUser(M::AUTO, M::SPLIT_VERTICAL);
  check(!m.refused && m.setting == M::SPLIT_HORIZONTAL && m.resolutionsSet == before + 1,
        "issue: Same as movie chosen again tries frame packing again (1.3: nothing)");
  // a layout of the user's is its own entry, and tries a refusal again where it is drawn as before
  Manager u;
  u.refused = true;
  u.SetStereoMode(M::AUTO, M::SPLIT_VERTICAL);
  const int was = u.resolutionsSet;
  u.SetStereoModeByUser(M::SPLIT_VERTICAL, M::SPLIT_VERTICAL);
  check(u.Preselected() == M::SPLIT_VERTICAL && u.setting == M::SPLIT_VERTICAL,
        "side by side chosen by the user: its own entry, drawn side by side");
  check(!u.refused && u.resolutionsSet == was + 1,
        "... and what was refused is tried again, with the resolution set again");
  check(!SO::ChoiceRetriesRefused(M::OFF) && !SO::ChoiceRetriesRefused(M::MONO) &&
            SO::ChoiceRetriesRefused(M::AUTO) && SO::ChoiceRetriesRefused(M::SPLIT_HORIZONTAL),
        "ChoiceRetriesRefused(): every 3D mode, not off or 2D");
  check(SO::EntryOfModeInUse(M::SPLIT_HORIZONTAL, false) == M::SPLIT_HORIZONTAL &&
            SO::EntryOfModeInUse(M::SPLIT_HORIZONTAL, true) == M::AUTO,
        "EntryOfModeInUse() without the automatic mode: as before");
}

void Source()
{
  const std::string atomic = Read("xbmc/windowing/gbm/drm/DRMAtomic.cpp");
  const std::string ask = Body(atomic, "std::optional<bool> CDRMAtomic::AskFramePacked(");
  const std::string off = Body(atomic, "std::vector<const char*> CDRMAtomic::AddLayoutModeInfoFramesOff(");
  check(Has(ask, "  AddLayoutModeInfoFramesOff(asked,") &&
            ask.find("AddLayoutModeInfoFramesOff(") < ask.find("DRM_MODE_ATOMIC_TEST_ONLY"),
        "AskFramePacked(): the vendor InfoFrames emptied before the test");
  check(Has(off, "STEREO::EmptiedWithMode(layoutMode, nvidiaDrm, value)") &&
            Has(off, "RequestValue(m_connector, name).value_or(m_connector->GetPropertyValue(name).value_or(0))"),
        "AddLayoutModeInfoFramesOff(): the request's value, else the kernel's, by EmptiedWithMode()");
  const std::string gbm = Read("xbmc/windowing/gbm/WinSystemGbm.cpp");
  const std::string prepare = Body(gbm, "void CWinSystemGbm::PrepareStereoInfoFrame(const RESOLUTION_INFO& res)");
  check(Has(prepare, "drm->AddLayoutModeInfoFramesOff(\n             *m_DRM->GetSelectedMode(),"),
        "PrepareStereoInfoFrame(): the commit empties them by the same decision");
  const std::string plus = Body(gbm, "void CWinSystemGbm::SetHDR10Plus(");
  check(Has(plus, "STEREO::RefusesVendorInfoFrames(STEREO::LayoutOf(selected->flags) != STEREO::Layout::NONE,") &&
            Has(plus, "    payload.reset();"),
        "SetHDR10Plus(): no HDR10+ metadata queued in a mode of a 3D layout on nvidia-drm");
  const std::string change = Body(gbm, "CModeChangeHold::Change CWinSystemGbm::ModeChangeOf(");
  const std::string acts = Body(gbm, "bool CWinSystemGbm::StereoInfoFrameActsWith(const RESOLUTION_INFO& res) const");
  check(Has(change, "StereoInfoFrameActsWith(res) || m_stereoLayout != STEREO::Layout::NONE") &&
            !Has(change, "m_stereoInfoFrame.IsValid()"),
        "ModeChangeOf(): stereoBusy by the step of the InfoFrame, not by its being held");
  check(Has(acts, "STEREO::InfoFrameStepWithPlainMode(m_stereoInfoFrameLayout, m_stereoInfoFrameEnds,") &&
            Has(acts, "STEREO::DriverTells(mode, STEREO::LayoutOf(mode.flags) == STEREO::Layout::NONE,\n"
                      "                          connector->SupportsProperty(STEREO::NVIDIA_3D_AVI_CTA_VIC));"),
        "StereoInfoFrameActsWith(): the driverTells of PrepareStereoInfoFrame()");
  const std::string facts = Body(gbm, "RESOLUTION_IN_PLACE::Facts CWinSystemGbm::ResolutionInPlaceFacts(");
  check(Has(facts, "StereoInfoFrameActsWith(res) ||") && !Has(facts, "m_stereoInfoFrame.IsValid()"),
        "ResolutionInPlaceFacts(): the same");
  const std::string retry = Body(gbm, "bool CWinSystemGbm::RetryRefusedStereoOutput()");
  check(Has(retry, "again(m_stereoRefusedFramePacking, \"frame packing\");"),
        "RetryRefusedStereoOutput(): frame packing is tried again");
  const std::string sm = Read("xbmc/guilib/StereoscopicsManager.cpp");
  const std::string byUser = Body(sm, "void CStereoscopicsManager::SetStereoModeByUser(");
  check(Has(byUser, "KODI::GUILIB::STEREO_OUTPUT::ChoiceRetriesRefused(mode) &&") &&
            Has(byUser, "CServiceBroker::GetWinSystem()->RetryRefusedStereoOutput();") &&
            byUser.find("RetryRefusedStereoOutput") < byUser.find("  SetStereoMode(mode);"),
        "SetStereoModeByUser(): a refusal tried again before the mode is set");
  check(Has(sm, "EntryOfModeInUse(mode, m_drawnForFramePacking, m_automaticInUse);") &&
            Has(sm, "StereoFramePackingRefused()\n                      ? \"; \" + CGUIUtils::GetHadesString(62991, 54991)"),
        "GetStereoModeByUserChoice(): the entry of the automatic mode, with the refusal");
  const std::string vp = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const std::string gles = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  check(Has(vp, "static_cast<int>(res), hint.bitdepth > 8, DVBRIDGE::Stereo3DAsSdrOf(hint));") &&
            Has(Body(gles, "LinkContent CWinSystemGbmGLESContext::LinkContentOfMode("), "!g_modeChangeStereoAsSdr") &&
            !Has(Body(gles, "bool CWinSystemGbmGLESContext::HoldsModeForVideo("), "g_modeChangeStereoAsSdr"),
        "a 3D video that goes out as SDR: held as an HDR one, its link SDR where not held");
  const std::string own = Read("xbmc/windowing/gbm/FramePackedOwn.h");
  check(!Has(own, "what it refuses is not where") && Has(own, "something \"\n             \"else of the mode"),
        "CauseText(): says that something else of the mode is refused");
  for (const char* po : {"addons/resource.language.en_gb/resources/strings.po",
                         "addons/skin.estuary/language/resource.language.en_gb/strings.po",
                         "addons/skin.estuary/language/resource.language.es_es/strings.po",
                         "addons/skin.estuary/language/resource.language.es_ar/strings.po",
                         "addons/skin.estuary/language/resource.language.es_mx/strings.po"})
    check(Has(Read(po), std::string("msgctxt \"#") + (Has(po, "skin.estuary") ? "54991" : "62991") +
                            "\"\nmsgid \"frame packing refused by the driver, tried again when chosen\""),
          std::string("the string of the refusal in ") + po);
}
} // namespace

int main()
{
  ProbeAndCommit();
  Hold();
  List();
  Source();
  std::printf("%s (%d failed)\n", failures ? "FP-PROBE FAILED" : "FP-PROBE PASSED", failures);
  return failures != 0;
}
