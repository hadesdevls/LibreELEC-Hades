// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host tests: the model of the kernel's atomic commit and the frames of CWinSystemGbm::LookAtLinkStatus()
// that linkbad_test.cpp and linkend_test.cpp share (linkbad_test.cpp says what the model does)
#pragma once

#include "drm/LinkStatus.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace KODI::WINDOWING::GBM;
using namespace KODI::WINDOWING::GBM::LINK_STATUS;
using OUTPUT_STATE::Change;
using OUTPUT_STATE::Role;

namespace
{
int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

// objects and properties of the model (the ids are what a request names)
constexpr uint32_t CONN = 50, CRTC = 60, PLANE = 70;
constexpr uint32_t P_CRTC_ID = 1, P_LINK = 2, P_HDR = 3, P_COLORSPACE = 4, P_MAX_BPC = 5, P_DV_LAB = 6,
                   P_DV_VSIF = 7, P_CONTENT_TYPE = 8, P_RGB = 9;
constexpr uint32_t P_ACTIVE = 20, P_MODE_ID = 21, P_VRR = 22, P_GAMMA = 23, P_CTM = 24;
constexpr uint32_t P_FB_ID = 30, P_PLANE_CRTC = 31, P_ROTATION = 32, P_SRC_W = 33, P_SRC_H = 34;
constexpr uint64_t GOOD = 0, BAD = 1;

const std::map<uint32_t, const char*> NAMES = {
    {P_CRTC_ID, "CRTC_ID"}, {P_LINK, "link-status"}, {P_HDR, "HDR_OUTPUT_METADATA"}, {P_COLORSPACE, "Colorspace"},
    {P_MAX_BPC, "max bpc"}, {P_DV_LAB, "DVBRIDGE_DV_STANDARD_LAB"}, {P_DV_VSIF, "NV_HDMI_VSIF_METADATA"},
    {P_CONTENT_TYPE, "content type"}, {P_RGB, "Broadcast RGB"}, {P_ACTIVE, "ACTIVE"}, {P_MODE_ID, "MODE_ID"},
    {P_VRR, "VRR_ENABLED"}, {P_GAMMA, "GAMMA_LUT"}, {P_CTM, "CTM"}, {P_FB_ID, "FB_ID"},
    {P_PLANE_CRTC, "CRTC_ID (plane)"}, {P_ROTATION, "rotation"}, {P_SRC_W, "SRC_W"}, {P_SRC_H, "SRC_H"}};
const uint32_t BLOBS[] = {P_HDR, P_DV_VSIF, P_MODE_ID, P_GAMMA, P_CTM};

bool IsBlob(uint32_t p)
{
  for (uint32_t b : BLOBS)
    if (b == p)
      return true;
  return false;
}

using State = std::map<uint32_t, std::map<uint32_t, uint64_t>>;

//! The kernel: what an atomic commit does with the state of the output
class CModel : public OUTPUT_STATE::IKms
{
public:
  CModel()
  {
    // the bytes of each blob: a frame-packed 1080p24 mode (drm_mode_modeinfo with DRM_MODE_FLAG_3D_FRAME_PACKING,
    // 1 << 14, in its flags), HDR10 metadata (hdr_output_metadata: ST 2084, BT.2020 primaries, 1000 nits), the
    // Dolby vendor InfoFrame (0x81, 27 bytes, OUI 00-D0-46), a LUT and a CTM
    m_blobs[101] = Bytes(68, 0x24);
    m_blobs[101][20] = 0x00;
    m_blobs[101][21] = 0x40; // flags: 3D frame packing
    m_blobs[102] = Bytes(30, 0x11);
    m_blobs[102][0] = 0;
    m_blobs[102][1] = 2; // EOTF: SMPTE ST 2084
    m_blobs[103] = {0x81, 0x01, 0x1b, 0x46, 0xd0, 0x00};
    for (uint8_t i = 0; m_blobs[103].size() < 27; ++i)
      m_blobs[103].push_back(static_cast<uint8_t>(0x5a ^ i));
    m_blobs[104] = Bytes(256 * 8, 0x37);
    m_blobs[105] = Bytes(9 * 8, 0x42);
    m_state[CONN] = {{P_CRTC_ID, CRTC}, {P_LINK, GOOD},          {P_HDR, 102},         {P_COLORSPACE, 9},
                     {P_MAX_BPC, 12},   {P_DV_LAB, 1},           {P_DV_VSIF, 103},     {P_CONTENT_TYPE, 4},
                     {P_RGB, 1}};
    m_state[CRTC] = {{P_ACTIVE, 1}, {P_MODE_ID, 101}, {P_VRR, 1}, {P_GAMMA, 104}, {P_CTM, 105}};
    m_state[PLANE] = {{P_FB_ID, 77}, {P_PLANE_CRTC, CRTC}, {P_ROTATION, 1}, {P_SRC_W, 1920u << 16},
                      {P_SRC_H, 2205u << 16}};
  }

  std::optional<std::map<uint32_t, uint64_t>> Values(Role, uint32_t object) override
  {
    ++reads;
    if (gone || !m_state.count(object))
      return std::nullopt;
    return m_state[object];
  }
  std::optional<std::vector<uint8_t>> BlobData(uint32_t blob) override
  {
    const auto it = m_blobs.find(blob);
    return it == m_blobs.end() ? std::nullopt : std::optional<std::vector<uint8_t>>(it->second);
  }
  uint32_t CreateBlob(const std::vector<uint8_t>&) override
  {
    ++writes; // (never asked by a retraining)
    return 0;
  }
  void DestroyBlob(uint32_t) override { ++writes; }
  int Commit(const std::vector<Change>& changes, bool testOnly) override
  {
    if (!testOnly)
    {
      ++commits;
      requests.push_back(changes);
    }
    if (gone)
      return ENOENT;
    if (refuse)
      return refuse;
    State next = m_state; // (atomic_duplicate_state() of what the request names, its CRTC and planes)
    for (const auto& c : changes)
    {
      if (!next.count(c.object) || !next[c.object].count(c.property))
        return EINVAL;
      if (c.property == P_LINK)
      {
        if (c.value != GOOD && c.value != BAD)
          return EINVAL; // (not a value of the enum)
        // drm_atomic_connector_set_property(): never Good to Bad on user space's request
        if (next[c.object][P_LINK] != GOOD)
          next[c.object][P_LINK] = c.value;
      }
      else
        next[c.object][c.property] = c.value;
    }
    // i915 after the level-shifter mode of an MCDP2800 that did not settle: the output is DisplayPort, on which
    // the tunnel is refused (DVBRIDGE_REFUSED "converter")
    if (refuseTunnel && next[CONN][P_DV_LAB] != 0)
      return EINVAL;
    const bool modeset = next[CONN][P_LINK] != m_state[CONN][P_LINK] ||
                         next[CRTC][P_MODE_ID] != m_state[CRTC][P_MODE_ID] ||
                         next[CRTC][P_ACTIVE] != m_state[CRTC][P_ACTIVE] ||
                         next[CONN][P_CRTC_ID] != m_state[CONN][P_CRTC_ID];
    if (testOnly)
      return 0;
    m_state = next;
    if (modeset)
    {
      ++modesets;
      // i915: the training of the modeset failed, Bad set by its worker with a hot-plug event
      if (trainingFails > 0)
      {
        --trainingFails;
        MarkBad();
      }
    }
    return 0;
  }

  //! What the driver does where a link training failed: Bad, and a hot-plug event
  void MarkBad()
  {
    m_state[CONN][P_LINK] = BAD;
    ++uevents;
  }
  uint64_t Link() const { return m_state.at(CONN).at(P_LINK); }
  //! The whole output: every property of the three objects, a blob by its bytes
  std::map<std::string, std::vector<uint8_t>> Snapshot() const
  {
    std::map<std::string, std::vector<uint8_t>> out;
    for (const auto& [object, props] : m_state)
      for (const auto& [p, v] : props)
      {
        const std::string key = std::to_string(object) + "/" + NAMES.at(p);
        std::vector<uint8_t> bytes;
        for (int i = 0; i < 8; ++i)
          bytes.push_back(static_cast<uint8_t>(v >> (8 * i)));
        if (IsBlob(p) && m_blobs.count(v))
          bytes.insert(bytes.end(), m_blobs.at(v).begin(), m_blobs.at(v).end());
        out[key] = bytes;
      }
    return out;
  }

  int reads = 0, commits = 0, writes = 0, modesets = 0, trainingFails = 0, refuse = 0;
  bool refuseTunnel = false; //!< a commit with the Dolby Vision tunnel on is refused
  unsigned int uevents = 0;
  bool gone = false;
  std::vector<std::vector<Change>> requests;

private:
  static std::vector<uint8_t> Bytes(size_t n, uint8_t seed)
  {
    std::vector<uint8_t> b(n);
    for (size_t i = 0; i < n; ++i)
      b[i] = static_cast<uint8_t>(seed + i * 7);
    return b;
  }
  State m_state;
  std::map<uint32_t, std::vector<uint8_t>> m_blobs;
};

const char* Name(Verdict v)
{
  switch (v)
  {
    case Verdict::NOTHING:
      return "NOTHING";
    case Verdict::ABSENT:
      return "ABSENT";
    case Verdict::GONE:
      return "GONE";
    case Verdict::OFF:
      return "OFF";
    case Verdict::KODI_MODESET:
      return "KODI_MODESET";
    case Verdict::COMMIT:
      return "COMMIT";
    case Verdict::WAIT:
      return "WAIT";
    case Verdict::STILL_BAD:
      return "STILL_BAD";
    case Verdict::GOOD_AGAIN:
      return "GOOD_AGAIN";
    case Verdict::GIVE_UP:
      return "GIVE_UP";
    default:
      return "STOPPED";
  }
}

//! Frames of 16 ms, each as CWinSystemGbm::LookAtLinkStatus() takes it
struct Sim
{
  CModel k;
  CRetrain r;
  std::optional<Values> values = Values{GOOD, BAD};
  uint32_t property = P_LINK;
  Output out{true, true, false};
  int64_t now = 0;
  unsigned int seenEvents = 0;
  int64_t kodiModesetAt = -1, modesetSeen = -1, modesetLook = -1;
  std::vector<std::pair<int64_t, Verdict>> said; // every verdict but NOTHING
  std::vector<int64_t> commitTimes;
  bool native = false; //!< native output has the output (CWinSystemGbm::NativeDVOutputInUse())
  std::vector<int64_t> nativeEnds; //!< when it ended (EndsNativeOutput())

  void Frame()
  {
    if (!values || !property)
      return;
    if (kodiModesetAt >= 0 && kodiModesetAt != modesetSeen)
    {
      modesetSeen = kodiModesetAt;
      r.KodiModeset();
      modesetLook = kodiModesetAt + AFTER_MODESET_MS;
    }
    const bool event = k.uevents != seenEvents;
    const bool after = modesetLook >= 0 && now >= modesetLook;
    if (!r.Due(now, event, after))
      return;
    seenEvents = k.uevents;
    if (after)
      modesetLook = -1;
    const Look look = LookAt(r, k, CONN, property, values, [this]() { return out; }, now);
    if (look.verdict != Verdict::NOTHING)
      said.emplace_back(now, look.verdict);
    if (look.verdict == Verdict::COMMIT)
      commitTimes.push_back(now);
    // ... and its caller, PresentRender(): native output ends, and the ordinary output comes back (EndDVBridge():
    // the tunnel and its InfoFrame off, the rest of the output as it was), a commit that is no change of mode of
    // Kodi's, so that the link is set Good by the look that is due after the refused commit
    if (EndsNativeOutput(look, native))
    {
      native = false;
      nativeEnds.push_back(now);
      k.Commit({{Role::CONNECTOR, CONN, P_DV_LAB, "DVBRIDGE_DV_STANDARD_LAB", 0},
                {Role::CONNECTOR, CONN, P_DV_VSIF, "NV_HDMI_VSIF_METADATA", 0}},
               false);
    }
  }
  void RunTo(int64_t until)
  {
    while (now < until)
    {
      Frame();
      now += 16;
    }
  }
  int Count(Verdict v) const
  {
    int n = 0;
    for (const auto& s : said)
      n += s.second == v;
    return n;
  }
  std::string Said() const
  {
    std::string s;
    for (const auto& [t, v] : said)
      s += std::to_string(t) + ":" + Name(v) + " ";
    return s;
  }
};
} // namespace
