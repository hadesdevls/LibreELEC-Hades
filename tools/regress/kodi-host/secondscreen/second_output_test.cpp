// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// second_output_test.cpp: the output of the second screen (xbmc/windowing/gbm/SecondOutput.cpp) against a graphics card
// that this file plays: outputs, CRTCs, planes and properties, commits that name them, and flips that come when the
// refresh does. What is looked at is what the card is asked, and what it is left with. Prints a line per failed check
// and PASSED or FAILED (n) last.
#include "windowing/gbm/SecondOutput.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>

#include <drm_fourcc.h>
#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xf86drm.h>

using namespace KODI::WINDOWING::GBM::SECOND_SCREEN;
using namespace std::chrono_literals;

namespace
{
int g_checks = 0, g_failed = 0;
void expect(bool ok, const char* what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    printf("FAIL: %s\n", what);
  }
}

// ---- the card
enum : uint32_t
{
  CRTC_A = 40, CRTC_B = 41, CRTC_C = 42,
  PLANE_A = 50, PLANE_B = 51, PLANE_C = 52, CURSOR_B = 53, OVERLAY_B = 54,
  TV = 60, PROJECTOR = 61, MONITOR = 62, EMPTY = 63, HEADSET = 64,
};

struct Card
{
  std::mutex lock;
  std::condition_variable changed;
  std::map<uint32_t, std::map<std::string, uint64_t>> objects;
  std::map<uint32_t, std::vector<uint8_t>> blobs;
  std::map<uint32_t, std::vector<drmModeModeInfo>> modes;
  std::map<uint32_t, uint32_t> possible; //!< CRTCs of the encoder of each connector
  std::set<uint32_t> probed;
  std::set<uint32_t> unread; //!< connectors whose modes nobody has read yet
  uint32_t nextBlob{1000};
  // what it was asked
  struct Asked
  {
    std::map<std::pair<uint32_t, std::string>, uint64_t> what;
    uint32_t flags;
    int error;
  };
  std::vector<Asked> asked;
  // how it answers
  std::function<int(const Asked&)> answer;
  std::vector<int> flips; //!< write ends of the fences that are out
  bool flipsAtOnce{true};
  // the pictures that were made on it, by their handle (width, height), and the framebuffers of them
  std::map<uint32_t, std::pair<uint32_t, uint32_t>> dumbs;
  std::map<uint32_t, uint32_t> framebuffers;
  uint32_t nextPicture{300};
  bool atomic{true};
} card;

const std::map<std::string, std::vector<std::pair<const char*, uint64_t>>> ENUMS{
    {"Colorspace", {{"Default", 0}, {"BT2020_RGB", 9}}},
    {"rotation", {{"rotate-0", 0}, {"rotate-180", 2}, {"reflect-y", 5}}},
    {"type", {{"Overlay", 0}, {"Primary", 1}, {"Cursor", 2}}},
};
const std::vector<std::string> NAMES{
    "CRTC_ID", "HDR_OUTPUT_METADATA", "Colorspace", "max bpc", "EDID", "non-desktop", "MODE_ID", "ACTIVE",
    "VRR_ENABLED", "DEGAMMA_LUT", "CTM", "GAMMA_LUT", "OUT_FENCE_PTR", "FB_ID", "SRC_X", "SRC_Y", "SRC_W", "SRC_H",
    "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H", "rotation", "alpha", "type", "IN_FORMATS"};
uint32_t IdOf(const std::string& name)
{
  for (size_t i = 0; i < NAMES.size(); ++i)
    if (NAMES[i] == name)
      return static_cast<uint32_t>(500 + i);
  abort();
}

drmModeModeInfo ModeOf(int width, int height, int hz, uint32_t flags = 0)
{
  drmModeModeInfo m{};
  m.hdisplay = static_cast<uint16_t>(width);
  m.vdisplay = static_cast<uint16_t>(height);
  m.vrefresh = static_cast<uint32_t>(hz);
  m.flags = flags;
  snprintf(m.name, sizeof(m.name), "%dx%d", width, height);
  return m;
}
uint32_t BlobFrom(const void* data, size_t size)
{
  const auto* p = static_cast<const uint8_t*>(data);
  card.blobs[card.nextBlob] = {p, p + size};
  return card.nextBlob++;
}

void Reset()
{
  std::unique_lock lock(card.lock);
  card.objects.clear();
  card.blobs.clear();
  card.modes.clear();
  card.probed.clear();
  card.unread.clear();
  card.asked.clear();
  card.answer = nullptr;
  for (const int fence : card.flips)
    close(fence);
  card.flips.clear();
  card.flipsAtOnce = true;
  card.dumbs.clear();
  card.framebuffers.clear();
  card.atomic = true;
  for (const uint32_t c : {CRTC_A, CRTC_B, CRTC_C})
    card.objects[c] = {{"ACTIVE", 0}, {"MODE_ID", 0}, {"VRR_ENABLED", 0}, {"DEGAMMA_LUT", 0}, {"CTM", 0},
                       {"GAMMA_LUT", 0}, {"OUT_FENCE_PTR", 0}};
  // (linear and one with tiles for XRGB8888; tiles alone for the one of 10 bits)
  struct
  {
    drm_format_modifier_blob head{};
    uint32_t formats[2]{DRM_FORMAT_XRGB8888, DRM_FORMAT_XBGR2101010};
    drm_format_modifier layouts[2]{};
  } in;
  in.head.version = 1;
  in.head.count_formats = 2;
  in.head.formats_offset = offsetof(decltype(in), formats);
  in.head.count_modifiers = 2;
  in.head.modifiers_offset = offsetof(decltype(in), layouts);
  in.layouts[0] = {1, 0, 0, DRM_FORMAT_MOD_LINEAR};
  in.layouts[1] = {3, 0, 0, I915_FORMAT_MOD_Y_TILED};
  const uint32_t formats = BlobFrom(&in, sizeof(in));
  for (const auto& [plane, type] : std::map<uint32_t, uint64_t>{{PLANE_A, DRM_PLANE_TYPE_PRIMARY},
                                                                {PLANE_B, DRM_PLANE_TYPE_PRIMARY},
                                                                {PLANE_C, DRM_PLANE_TYPE_PRIMARY},
                                                                {CURSOR_B, DRM_PLANE_TYPE_CURSOR},
                                                                {OVERLAY_B, DRM_PLANE_TYPE_OVERLAY}})
    card.objects[plane] = {{"CRTC_ID", 0}, {"FB_ID", 0}, {"SRC_X", 0}, {"SRC_Y", 0}, {"SRC_W", 0}, {"SRC_H", 0},
                           {"CRTC_X", 0}, {"CRTC_Y", 0}, {"CRTC_W", 0}, {"CRTC_H", 0}, {"rotation", 1},
                           {"alpha", 0xffff}, {"type", type}, {"IN_FORMATS", formats}};
  const std::vector<uint8_t> edid(128, 0x42);
  for (const uint32_t c : {TV, PROJECTOR, MONITOR, EMPTY, HEADSET})
  {
    card.objects[c] = {{"CRTC_ID", 0}, {"HDR_OUTPUT_METADATA", 0}, {"Colorspace", 0}, {"max bpc", 12}, {"EDID", 0},
                       {"non-desktop", c == HEADSET}};
    card.possible[c] = 7;
  }
  card.objects[PROJECTOR]["EDID"] = BlobFrom(edid.data(), edid.size());
  card.modes[TV] = {ModeOf(3840, 2160, 60)};
  card.modes[PROJECTOR] = {ModeOf(1920, 1080, 60, DRM_MODE_FLAG_INTERLACE), ModeOf(1920, 1080, 60),
                           ModeOf(1920, 1080, 24, DRM_MODE_FLAG_3D_FRAME_PACKING), ModeOf(1920, 1080, 24)};
  card.modes[MONITOR] = {ModeOf(2560, 1440, 60)};
  card.modes[HEADSET] = {ModeOf(2880, 1600, 90)};
  // the first screen is on
  const drmModeModeInfo mode = ModeOf(3840, 2160, 60);
  card.objects[TV]["CRTC_ID"] = CRTC_A;
  card.objects[CRTC_A]["ACTIVE"] = 1;
  card.objects[CRTC_A]["MODE_ID"] = BlobFrom(&mode, sizeof(mode));
  card.objects[PLANE_A]["CRTC_ID"] = CRTC_A;
  card.objects[PLANE_A]["FB_ID"] = 7;
}

uint64_t Is(uint32_t object, const char* name)
{
  std::unique_lock lock(card.lock);
  return card.objects[object][name];
}
size_t Commits()
{
  std::unique_lock lock(card.lock);
  return card.asked.size();
}
Card::Asked Last()
{
  std::unique_lock lock(card.lock);
  return card.asked.empty() ? Card::Asked{} : card.asked.back();
}
bool Until(const std::function<bool()>& what, std::chrono::milliseconds most = 2000ms)
{
  const auto until = std::chrono::steady_clock::now() + most;
  while (!what())
  {
    if (std::chrono::steady_clock::now() > until)
      return false;
    std::this_thread::sleep_for(1ms);
  }
  return true;
}
void Flip()
{
  std::unique_lock lock(card.lock);
  const uint64_t one = 1;
  for (const int fence : card.flips)
  {
    if (write(fence, &one, sizeof(one)) != sizeof(one))
      abort();
    close(fence);
  }
  card.flips.clear();
}
int Out()
{
  std::unique_lock lock(card.lock);
  return static_cast<int>(card.flips.size());
}
std::shared_ptr<Screen> ScreenOf(int first, bool hdr = false, int hz = 24)
{
  auto s = std::make_shared<Screen>();
  s->mode = ModeOf(1920, 1080, hz);
  s->width = 1920;
  s->height = 1080;
  s->framebuffers = {static_cast<uint32_t>(first), static_cast<uint32_t>(first + 1), static_cast<uint32_t>(first + 2)};
  s->hdr = hdr;
  if (hdr)
    s->metadata.assign(32, 3);
  return s;
}
const First FIRST{TV, CRTC_A, {PLANE_A, 0}, {}};

//! A picture into the screen; the buffer that took it
int Draw(COutput& out, Screen& screen, int fence = -1)
{
  const int at = out.ToDraw(screen);
  if (at >= 0)
    out.Drawn(screen, at, fence);
  else if (fence >= 0)
    close(fence);
  return at;
}
bool OnlyTouches(const std::set<uint32_t>& these)
{
  std::unique_lock lock(card.lock);
  for (const auto& a : card.asked)
    for (const auto& [what, value] : a.what)
      if (!these.contains(what.first))
        return false;
  return true;
}
} // namespace

// ---- libdrm, played
struct _drmModeAtomicReq
{
  std::map<std::pair<uint32_t, uint32_t>, uint64_t> what;
};
extern "C"
{
drmModeResPtr drmModeGetResources(int)
{
  auto* r = static_cast<drmModeRes*>(calloc(1, sizeof(drmModeRes)));
  static uint32_t crtcs[] = {CRTC_A, CRTC_B, CRTC_C}, connectors[] = {TV, EMPTY, HEADSET, PROJECTOR, MONITOR};
  r->count_crtcs = 3;
  r->crtcs = crtcs;
  r->count_connectors = 5;
  r->connectors = connectors;
  return r;
}
void drmModeFreeResources(drmModeResPtr p) { free(p); }
drmModePlaneResPtr drmModeGetPlaneResources(int)
{
  auto* r = static_cast<drmModePlaneRes*>(calloc(1, sizeof(drmModePlaneRes)));
  static uint32_t planes[] = {PLANE_A, OVERLAY_B, CURSOR_B, PLANE_B, PLANE_C};
  r->count_planes = 5;
  r->planes = planes;
  return r;
}
void drmModeFreePlaneResources(drmModePlaneResPtr p) { free(p); }
static drmModeConnectorPtr ConnectorOf(uint32_t id, bool probe)
{
  std::unique_lock lock(card.lock);
  if (probe)
  {
    card.probed.insert(id);
    card.unread.erase(id);
  }
  auto* c = static_cast<drmModeConnector*>(calloc(1, sizeof(drmModeConnector)));
  static std::map<uint32_t, uint32_t> encoders;
  encoders[id] = id + 100;
  c->connector_id = id;
  c->connector_type = DRM_MODE_CONNECTOR_HDMIA;
  c->connector_type_id = id - TV + 1;
  c->connection = id == EMPTY ? DRM_MODE_DISCONNECTED : DRM_MODE_CONNECTED;
  auto& modes = card.modes[id];
  c->count_modes = card.unread.contains(id) ? 0 : static_cast<int>(modes.size());
  c->modes = modes.data();
  c->count_encoders = 1;
  c->encoders = &encoders[id];
  return c;
}
drmModeConnectorPtr drmModeGetConnector(int, uint32_t id) { return ConnectorOf(id, true); }
drmModeConnectorPtr drmModeGetConnectorCurrent(int, uint32_t id) { return ConnectorOf(id, false); }
void drmModeFreeConnector(drmModeConnectorPtr p) { free(p); }
const char* drmModeGetConnectorTypeName(uint32_t) { return "HDMI-A"; }
drmModeEncoderPtr drmModeGetEncoder(int, uint32_t id)
{
  std::unique_lock lock(card.lock);
  auto* e = static_cast<drmModeEncoder*>(calloc(1, sizeof(drmModeEncoder)));
  e->encoder_id = id;
  e->possible_crtcs = card.possible[id - 100];
  return e;
}
void drmModeFreeEncoder(drmModeEncoderPtr p) { free(p); }
drmModePlanePtr drmModeGetPlane(int, uint32_t id)
{
  auto* p = static_cast<drmModePlane*>(calloc(1, sizeof(drmModePlane)));
  static uint32_t formats[] = {DRM_FORMAT_XRGB8888, DRM_FORMAT_XBGR2101010, DRM_FORMAT_ARGB8888};
  p->plane_id = id;
  p->count_formats = 3;
  p->formats = formats;
  p->possible_crtcs = id == PLANE_A ? 1 : id == PLANE_C ? 4 : 2;
  return p;
}
void drmModeFreePlane(drmModePlanePtr p) { free(p); }
void drmModeFreeCrtc(drmModeCrtcPtr p) { free(p); }
drmModeObjectPropertiesPtr drmModeObjectGetProperties(int, uint32_t id, uint32_t)
{
  std::unique_lock lock(card.lock);
  const auto& of = card.objects[id];
  auto* p = static_cast<drmModeObjectProperties*>(calloc(1, sizeof(drmModeObjectProperties)));
  p->count_props = static_cast<uint32_t>(of.size());
  p->props = static_cast<uint32_t*>(calloc(of.size() + 1, sizeof(uint32_t)));
  p->prop_values = static_cast<uint64_t*>(calloc(of.size() + 1, sizeof(uint64_t)));
  size_t i = 0;
  for (const auto& [name, value] : of)
  {
    p->props[i] = IdOf(name);
    p->prop_values[i++] = value;
  }
  return p;
}
void drmModeFreeObjectProperties(drmModeObjectPropertiesPtr p)
{
  free(p->props);
  free(p->prop_values);
  free(p);
}
drmModePropertyPtr drmModeGetProperty(int, uint32_t id)
{
  auto* p = static_cast<drmModePropertyRes*>(calloc(1, sizeof(drmModePropertyRes)));
  const std::string& name = NAMES.at(id - 500);
  p->prop_id = id;
  snprintf(p->name, sizeof(p->name), "%s", name.c_str());
  if (name == "EDID" || name == "non-desktop" || name == "type" || name == "IN_FORMATS")
    p->flags |= DRM_MODE_PROP_IMMUTABLE;
  if (const auto it = ENUMS.find(name); it != ENUMS.end())
  {
    p->flags |= name == "rotation" ? DRM_MODE_PROP_BITMASK : DRM_MODE_PROP_ENUM;
    p->count_enums = static_cast<int>(it->second.size());
    p->enums = static_cast<drm_mode_property_enum*>(calloc(it->second.size(), sizeof(drm_mode_property_enum)));
    for (size_t i = 0; i < it->second.size(); ++i)
    {
      snprintf(p->enums[i].name, sizeof(p->enums[i].name), "%s", it->second[i].first);
      p->enums[i].value = it->second[i].second;
    }
  }
  else if (name == "max bpc")
  {
    p->flags |= DRM_MODE_PROP_RANGE;
    p->count_values = 2;
    p->values = static_cast<uint64_t*>(calloc(2, sizeof(uint64_t)));
    p->values[0] = 6;
    p->values[1] = 12;
  }
  return p;
}
void drmModeFreeProperty(drmModePropertyPtr p)
{
  free(p->enums);
  free(p->values);
  free(p);
}
drmModePropertyBlobPtr drmModeGetPropertyBlob(int, uint32_t id)
{
  std::unique_lock lock(card.lock);
  const auto it = card.blobs.find(id);
  if (it == card.blobs.end())
    return nullptr;
  auto* p = static_cast<drmModePropertyBlobRes*>(calloc(1, sizeof(drmModePropertyBlobRes)));
  p->id = id;
  p->length = static_cast<uint32_t>(it->second.size());
  p->data = malloc(it->second.size());
  if (!it->second.empty())
    memcpy(p->data, it->second.data(), it->second.size());
  return p;
}
void drmModeFreePropertyBlob(drmModePropertyBlobPtr p)
{
  free(p->data);
  free(p);
}
int drmModeCreatePropertyBlob(int, const void* data, size_t size, uint32_t* id)
{
  std::unique_lock lock(card.lock);
  *id = BlobFrom(data, size);
  return 0;
}
int drmModeDestroyPropertyBlob(int, uint32_t id)
{
  std::unique_lock lock(card.lock);
  return card.blobs.erase(id) ? 0 : -1;
}
drmModeAtomicReqPtr drmModeAtomicDuplicate(const drmModeAtomicReqPtr p) { return new _drmModeAtomicReq(*p); }
drmModeAtomicReqPtr drmModeAtomicAlloc() { return new _drmModeAtomicReq; }
void drmModeAtomicFree(drmModeAtomicReqPtr p) { delete p; }
int drmModeAtomicAddProperty(drmModeAtomicReqPtr p, uint32_t object, uint32_t property, uint64_t value)
{
  p->what[{object, property}] = value;
  return static_cast<int>(p->what.size());
}
int drmSetClientCap(int, uint64_t cap, uint64_t)
{
  return cap == DRM_CLIENT_CAP_ATOMIC && !card.atomic ? -1 : 0;
}
int drmIoctl(int fd, unsigned long what, void* data)
{
  std::unique_lock lock(card.lock);
  if (what == DRM_IOCTL_MODE_CREATE_DUMB)
  {
    auto* d = static_cast<drm_mode_create_dumb*>(data);
    d->handle = card.nextPicture++;
    d->pitch = d->width * 4;
    d->size = uint64_t{d->pitch} * d->height;
    card.dumbs[d->handle] = {d->width, d->height};
    // (whatever was in that memory before)
    if (ftruncate(fd, static_cast<off_t>(d->size)) != 0 || pwrite(fd, "xyz", 3, 4096) != 3)
      abort();
    return 0;
  }
  if (what == DRM_IOCTL_MODE_MAP_DUMB)
    return static_cast<drm_mode_map_dumb*>(data)->offset = 0, 0;
  if (what == DRM_IOCTL_MODE_DESTROY_DUMB)
    return card.dumbs.erase(static_cast<drm_mode_destroy_dumb*>(data)->handle) ? 0 : -1;
  abort();
}
int drmModeAddFB2(int, uint32_t width, uint32_t height, uint32_t format, const uint32_t handles[4],
                  const uint32_t pitches[4], const uint32_t[4], uint32_t* id, uint32_t)
{
  std::unique_lock lock(card.lock);
  if (format != DRM_FORMAT_XRGB8888 || pitches[0] != width * 4 || card.dumbs[handles[0]] != std::pair{width, height})
    return -1;
  *id = card.nextPicture++;
  card.framebuffers[*id] = handles[0];
  return 0;
}
int drmModeRmFB(int, uint32_t id)
{
  std::unique_lock lock(card.lock);
  return card.framebuffers.erase(id) ? 0 : -1;
}
int drmModeAtomicCommit(int, const drmModeAtomicReqPtr p, uint32_t flags, void*)
{
  std::unique_lock lock(card.lock);
  Card::Asked a;
  a.flags = flags;
  for (const auto& [what, value] : p->what)
    a.what[{what.first, NAMES.at(what.second - 500)}] = value;
  a.error = card.answer ? card.answer(a) : 0;
  // (as the kernel: a CRTC that is on has a mode and a connector; one that is off shows nothing)
  auto after = card.objects;
  for (const auto& [what, value] : a.what)
    after[what.first][what.second] = value;
  bool needs = false;
  for (const uint32_t c : {CRTC_A, CRTC_B, CRTC_C})
  {
    int driven = 0, planes = 0;
    for (const uint32_t k : {TV, PROJECTOR, MONITOR, EMPTY, HEADSET})
      driven += after[k]["CRTC_ID"] == c;
    for (const uint32_t k : {PLANE_A, PLANE_B, PLANE_C, CURSOR_B, OVERLAY_B})
      planes += after[k]["CRTC_ID"] == c && after[k]["FB_ID"];
    if (after[c]["ACTIVE"] ? !after[c]["MODE_ID"] || !driven : planes > 0 || driven > 0 || after[c]["MODE_ID"])
      a.error = a.error ? a.error : EINVAL;
    needs = needs || after[c]["ACTIVE"] != card.objects[c]["ACTIVE"] || after[c]["MODE_ID"] != card.objects[c]["MODE_ID"];
  }
  if (needs && !(flags & DRM_MODE_ATOMIC_ALLOW_MODESET))
    a.error = a.error ? a.error : EINVAL;
  card.asked.push_back(a);
  if (a.error)
  {
    errno = a.error;
    return -1;
  }
  if (flags & DRM_MODE_ATOMIC_TEST_ONLY)
    return 0;
  for (auto& [object, of] : after)
    if (of.contains("OUT_FENCE_PTR") && of["OUT_FENCE_PTR"])
    {
      const int fence = eventfd(card.flipsAtOnce ? 1 : 0, EFD_CLOEXEC);
      if (!card.flipsAtOnce)
        card.flips.push_back(dup(fence));
      *reinterpret_cast<int64_t*>(static_cast<uintptr_t>(of["OUT_FENCE_PTR"])) = fence;
      of["OUT_FENCE_PTR"] = 0;
    }
  card.objects = after;
  card.changed.notify_all();
  return 0;
}
} // extern "C"

namespace
{
void Searching()
{
  Reset();
  std::string why;
  auto f = COutput::Search(3, FIRST, "", why);
  expect(f && f->connector == PROJECTOR && f->name == "HDMI-A-2", "the first display that is not the one in use");
  expect(f && f->crtc == CRTC_B && f->plane == PLANE_B, "... with a CRTC that is off and its own plane");
  expect(f && f->modes.size() == 2, "... and its modes without the interlaced ones and those of 3D");
  expect(f && f->edid.size() == 128 && f->edid[0] == 0x42, "... its EDID");
  expect(f && f->saysHdr && f->deep && !f->lit, "... what its output can say");
  expect(f && f->formats[DRM_FORMAT_XRGB8888] ==
                  std::vector<uint64_t>{DRM_FORMAT_MOD_LINEAR, I915_FORMAT_MOD_Y_TILED} &&
             f->formats[DRM_FORMAT_XBGR2101010] == std::vector<uint64_t>{I915_FORMAT_MOD_Y_TILED} &&
             f->formats.contains(DRM_FORMAT_ARGB8888) && f->formats[DRM_FORMAT_ARGB8888].empty(),
         "... and the layouts of each format of the plane");
  expect(card.probed.empty(), "no display is read again");
  expect(Commits() == 0, "looking changes nothing");

  card.unread = {PROJECTOR};
  f = COutput::Search(3, FIRST, "", why);
  expect(f && f->connector == PROJECTOR && card.probed == std::set<uint32_t>{PROJECTOR},
         "one that nobody has read is read, and no other");

  f = COutput::Search(3, FIRST, "HDMI-A-3", why);
  expect(f && f->connector == MONITOR, "the one that is asked for");
  f = COutput::Search(3, FIRST, "HDMI-A-4", why);
  expect(!f && why == "nothing is connected to HDMI-A-4", "one without a display");
  f = COutput::Search(3, FIRST, "DP-9", why);
  expect(!f && why == "the card has no output DP-9", "one that is not there");
  f = COutput::Search(3, FIRST, "HDMI-A-1", why);
  expect(!f, "never the first one");

  // (its display is on already: its own CRTC)
  card.objects[PROJECTOR]["CRTC_ID"] = CRTC_C;
  card.objects[CRTC_C]["ACTIVE"] = 1;
  f = COutput::Search(3, FIRST, "", why);
  expect(f && f->crtc == CRTC_C && f->plane == PLANE_C && f->lit, "a display that is on keeps its CRTC");

  Reset();
  card.objects[MONITOR]["CRTC_ID"] = CRTC_B;
  card.objects[CRTC_B]["ACTIVE"] = 1;
  f = COutput::Search(3, FIRST, "HDMI-A-2", why);
  expect(f && f->crtc == CRTC_C, "the CRTC of another display is not taken from it");
  f = COutput::Search(3, {TV, CRTC_A, {PLANE_A}, {CRTC_C}}, "HDMI-A-2", why);
  expect(!f && why == "the card has nothing left to drive HDMI-A-2 with", "nor one that others need");
  card.possible[PROJECTOR] = 1;
  f = COutput::Search(3, FIRST, "HDMI-A-2", why);
  expect(!f, "nor that of the first screen");
  Reset();
  f = COutput::Search(3, {TV, CRTC_A, {PLANE_A, PLANE_B}, {}}, "HDMI-A-2", why);
  expect(f && f->crtc == CRTC_C, "nor a plane of the first screen");
  Reset();
  card.objects[HEADSET]["non-desktop"] = 1;
  f = COutput::Search(3, FIRST, "HDMI-A-5", why);
  expect(!f, "a headset is not a screen");
}

void Showing()
{
  Reset();
  const auto before = card.objects;
  {
    COutput out(3);
    out.Look(FIRST, "");
    std::optional<COutput::Answer> answer;
    expect(Until([&] { return (answer = out.TakeFound()).has_value(); }) && answer->found, "the answer comes");
    expect(!out.TakeFound(), "... once");
    auto a = ScreenOf(100);
    out.Use(*answer->found, a);
    expect(out.Now() == COutput::State::STARTING && Commits() == 0 && out.Crtc() == 0,
           "nothing is on before its first picture");
    Draw(out, *a);
    expect(Until([&] { return out.Now() == COutput::State::ON; }), "it comes on with it");
    expect(out.Crtc() == CRTC_B, "its CRTC is told");
    expect(Is(CRTC_B, "ACTIVE") == 1 && Is(PROJECTOR, "CRTC_ID") == CRTC_B && Is(PLANE_B, "FB_ID") == 100 &&
               Is(PLANE_B, "CRTC_W") == 1920 && Is(PLANE_B, "SRC_H") == uint64_t{1080} << 16,
           "the picture is on the whole of it");
    expect(Is(PROJECTOR, "HDR_OUTPUT_METADATA") == 0 && Is(PROJECTOR, "Colorspace") == 0 &&
               Is(PROJECTOR, "max bpc") == 8,
           "in SDR");
    expect(Last().flags & DRM_MODE_ATOMIC_NONBLOCK, "in a commit that waits for nothing");
    const size_t n = Commits();
    Draw(out, *a);
    expect(Until([&] { return Is(PLANE_B, "FB_ID") == 101; }), "the next picture");
    expect(Commits() == n + 1 && Last().what.size() == 3 && !(Last().flags & DRM_MODE_ATOMIC_ALLOW_MODESET) &&
               !Last().what.contains({PROJECTOR, "CRTC_ID"}),
           "... names the plane and the CRTC alone");
    // HDR, in another mode: from one to the other without going off
    auto b = ScreenOf(200, true, 60);
    out.Use(*answer->found, b);
    expect(out.Now() == COutput::State::ON, "the old one stays until the new one has a picture");
    Draw(out, *b);
    expect(Until([&] { return Is(PLANE_B, "FB_ID") == 200; }), "another mode");
    {
      std::unique_lock lock(card.lock);
      expect(card.blobs[card.objects[PROJECTOR]["HDR_OUTPUT_METADATA"]] == std::vector<uint8_t>(32, 3) &&
                 card.objects[PROJECTOR]["Colorspace"] == 9 && card.objects[PROJECTOR]["max bpc"] == 10,
             "in HDR10 at 10 bits");
      bool off = false;
      for (const auto& q : card.asked)
        off = off || (q.what.contains({CRTC_B, "ACTIVE"}) && !q.what.at({CRTC_B, "ACTIVE"}));
      expect(!off, "... without going off between");
    }
    std::vector<std::shared_ptr<Screen>> gone;
    expect(Until([&] { return !(gone = out.TakeRetired()).empty(); }) && gone.size() == 1 && gone[0] == a,
           "the old buffers are given back once they are off the screen");
    const auto counts = out.TakeCounts();
    expect(counts.shown == 3 && counts.missed == 0, "what it showed is counted");
    out.StopAndWait();
    expect(out.Now() == COutput::State::IDLE && out.Crtc() == 0 && out.TakeRetired().size() == 1, "off");
    std::unique_lock lock(card.lock);
    expect(card.objects[PROJECTOR] == before.at(PROJECTOR), "its output as it was");
    expect(card.objects[CRTC_B]["ACTIVE"] == 0 && card.objects[CRTC_B]["MODE_ID"] == 0 &&
               card.objects[PLANE_B]["FB_ID"] == 0 && card.objects[PLANE_B]["CRTC_ID"] == 0,
           "... and nothing left on its CRTC");
  }
  expect(OnlyTouches({PROJECTOR, CRTC_B, PLANE_B}), "nothing of the first screen, or of others, is named");
  expect(card.objects[TV] == before.at(TV) && card.objects[CRTC_A] == before.at(CRTC_A) &&
             card.objects[PLANE_A] == before.at(PLANE_A),
         "the first screen has what it had");
  // (one blob of the mode of the first, the formats, the EDID)
  expect(card.blobs.size() == 3, "no blob is left behind");
}

//! Whether the card was asked for a property of an object, in any commit
bool WasAsked(uint32_t object, const char* name)
{
  std::unique_lock lock(card.lock);
  return std::ranges::any_of(card.asked, [&](const Card::Asked& a) { return a.what.contains({object, name}); });
}

//! A display that was on before, with a cursor over it, and black for its sound
void LitBefore()
{
  Reset();
  const drmModeModeInfo was = ModeOf(1280, 720, 50);
  card.objects[PROJECTOR]["CRTC_ID"] = CRTC_B;
  card.objects[CRTC_B]["ACTIVE"] = 1;
  card.objects[CRTC_B]["MODE_ID"] = BlobFrom(&was, sizeof(was));
  auto& p = card.objects[PLANE_B];
  p["CRTC_ID"] = CRTC_B;
  p["FB_ID"] = 33;
  p["CRTC_W"] = 1280;
  p["CRTC_H"] = 720;
  p["SRC_W"] = uint64_t{1280} << 16;
  p["SRC_H"] = uint64_t{720} << 16;
  card.objects[CURSOR_B]["CRTC_ID"] = CRTC_B;
  card.objects[CURSOR_B]["FB_ID"] = 34;
  const auto plane = p;
  std::string why;
  const auto f = COutput::Search(3, FIRST, "", why);
  expect(f && f->lit && std::memcmp(&f->litMode, &was, sizeof(was)) == 0, "the mode that it is on in is known");
  COutput out(3);
  auto a = ScreenOf(100);
  a->carriesSound = true;
  out.Use(*f, a);
  Draw(out, *a);
  expect(Until([&] { return out.Now() == COutput::State::ON; }), "it comes on over what was there");
  expect(!WasAsked(PROJECTOR, "max bpc") && !WasAsked(PROJECTOR, "Colorspace"),
         "the link that carries the sound is left as it is");
  expect(Is(CURSOR_B, "FB_ID") == 0 && Is(CURSOR_B, "CRTC_ID") == 0, "the cursor that was over it goes");
  out.StopAndWait();
  std::unique_lock lock(card.lock);
  const auto mode = card.blobs[card.objects[CRTC_B]["MODE_ID"]];
  // (the kernel keeps a blob that is in use; this card does not)
  expect(card.objects[CRTC_B]["ACTIVE"] == 1 && card.objects[PROJECTOR]["CRTC_ID"] == CRTC_B, "it is on again");
  expect(card.objects[PLANE_B] == plane, "... with the picture that it had");
  lock.unlock();

  // ... one that carries no sound goes off, whatever it had: the console is no picture to come back to
  out.Use(*f, a = ScreenOf(100));
  Draw(out, *a);
  expect(Until([&] { return out.Now() == COutput::State::ON; }), "on, with no sound to keep");
  out.StopAndWait();
  expect(Is(CRTC_B, "ACTIVE") == 0 && Is(PROJECTOR, "CRTC_ID") == 0, "... and off after it");
  {
    std::unique_lock l(card.lock);
    card.objects[PROJECTOR]["CRTC_ID"] = CRTC_B;
    card.objects[CRTC_B]["ACTIVE"] = 1;
    card.objects[CRTC_B]["MODE_ID"] = BlobFrom(&was, sizeof(was));
    card.objects[PLANE_B] = plane;
  }

  // ... and where that picture is gone, off
  a = ScreenOf(100);
  a->carriesSound = true;
  out.Use(*f, a);
  Draw(out, *a);
  expect(Until([&] { return out.Now() == COutput::State::ON; }), "on again");
  {
    std::unique_lock l(card.lock);
    card.answer = [](const Card::Asked& q)
    {
      const auto it = q.what.find({PLANE_B, "FB_ID"});
      return it != q.what.end() && it->second == 33 ? ENOENT : 0;
    };
  }
  out.StopAndWait();
  expect(Is(CRTC_B, "ACTIVE") == 0, "what cannot be shown again leaves it off");
}

//! It goes on carrying the sound: on, with the last picture that it was given
void KeptOn()
{
  Reset();
  std::string why;
  const auto f = COutput::Search(3, FIRST, "", why);
  COutput out(3);
  auto a = ScreenOf(100);
  out.Use(*f, a);
  Draw(out, *a);
  Until([&] { return out.Now() == COutput::State::ON; });
  Draw(out, *a);
  out.Stop(true);
  expect(Until([&] { return out.Now() == COutput::State::BLACK; }), "it stays on");
  expect(Is(PLANE_B, "FB_ID") == 101 && Is(CRTC_B, "ACTIVE") == 1 && out.Crtc() == CRTC_B, "... with its last picture");
  expect(out.TakeRetired().empty(), "... whose buffers are kept");
  auto b = ScreenOf(200);
  out.Use(*f, b);
  Draw(out, *b);
  expect(Until([&] { return out.Now() == COutput::State::ON; }) && Is(PLANE_B, "FB_ID") == 200, "and shows again");
  out.Stop(true);
  out.StopAndWait();
  expect(out.Now() == COutput::State::IDLE && Is(CRTC_B, "ACTIVE") == 0, "off, when it has to be");
}

//! The pictures come faster than its refresh: the newest goes out, and nobody waits
void Slower()
{
  Reset();
  std::string why;
  const auto f = COutput::Search(3, FIRST, "", why);
  COutput out(3);
  auto a = ScreenOf(100);
  out.Use(*f, a);
  Draw(out, *a);
  Until([&] { return out.Now() == COutput::State::ON; });
  card.flipsAtOnce = false;
  const size_t n = Commits();
  Draw(out, *a);
  expect(Until([] { return Out() == 1; }), "a picture is on its way");
  const auto began = std::chrono::steady_clock::now();
  int last = -1, drawn = 0;
  for (int i = 0; i < 50; ++i)
    if (const int at = Draw(out, *a); at >= 0)
    {
      last = at;
      ++drawn;
    }
  expect(std::chrono::steady_clock::now() - began < 100ms, "drawing waits for no flip");
  expect(drawn == 50, "each picture has a place");
  expect(Commits() == n + 1, "no commit goes while a flip is to come");
  Flip();
  expect(Until([&] { return Is(PLANE_B, "FB_ID") == 100u + last; }), "then the newest");
  expect(Until([] { return Out() == 1; }), "...");
  Flip();
  std::this_thread::sleep_for(20ms);
  expect(Commits() == n + 2, "... and it alone");
  // off with a flip on its way: it comes first
  Draw(out, *a);
  Until([] { return Out() == 1; });
  out.Stop(false);
  std::this_thread::sleep_for(20ms);
  expect(Is(CRTC_B, "ACTIVE") == 1, "a flip that is on its way comes first");
  Flip();
  expect(Until([&] { return Is(CRTC_B, "ACTIVE") == 0; }), "then off");
}

//! The GPU is still drawing: the picture does not go out before it has done so
void Fences()
{
  Reset();
  std::string why;
  const auto f = COutput::Search(3, FIRST, "", why);
  COutput out(3);
  auto a = ScreenOf(100);
  out.Use(*f, a);
  const int gpu = eventfd(0, EFD_CLOEXEC);
  Draw(out, *a, dup(gpu));
  std::this_thread::sleep_for(30ms);
  expect(Commits() == 0, "a picture that is being drawn does not go out");
  const uint64_t one = 1;
  expect(write(gpu, &one, sizeof(one)) == sizeof(one), "drawn");
  expect(Until([&] { return out.Now() == COutput::State::ON; }), "... and does when it is there");
  close(gpu);
  // no descriptor is left behind, whatever becomes of the pictures
  out.StopAndWait();
  const auto open = []
  {
    int n = 0;
    for (int i = 0; i < 256; ++i)
      n += fcntl(i, F_GETFD) != -1;
    return n;
  };
  const int had = open();
  a = ScreenOf(100);
  out.Use(*f, a);
  for (int i = 0; i < 40; ++i)
    Draw(out, *a, eventfd(1, EFD_CLOEXEC));
  Until([&] { return out.Now() == COutput::State::ON; });
  out.Drawn(*a, -1, eventfd(1, EFD_CLOEXEC));
  out.StopAndWait();
  expect(open() == had, "every fence is closed");
}

void Refusals()
{
  Reset();
  std::string why;
  const auto f = COutput::Search(3, FIRST, "", why);
  COutput out(3);
  // the driver has a commit of its own on its way
  int busy = 5;
  card.answer = [&busy](const Card::Asked&) { return busy-- > 0 ? EBUSY : 0; };
  auto a = ScreenOf(100);
  out.Use(*f, a);
  Draw(out, *a);
  expect(Until([&] { return out.Now() == COutput::State::ON; }) && !out.TakeFailure(), "a driver that is busy is asked again");
  expect(out.TakeCounts().busy == 5, "... and it is counted");
  // a picture is refused
  {
    std::unique_lock lock(card.lock);
    card.answer = [](const Card::Asked& q) { return q.what.contains({CRTC_B, "ACTIVE"}) ? 0 : EINVAL; };
  }
  Draw(out, *a);
  std::optional<std::string> failure;
  expect(Until([&] { return (failure = out.TakeFailure()).has_value(); }) &&
             failure->starts_with("the driver refused a picture"),
         "a refusal is told");
  expect(Until([&] { return out.Crtc() == 0; }) && out.Now() == COutput::State::IDLE && Is(CRTC_B, "ACTIVE") == 0,
         "... and it is off, and says so once it is");
  expect(!out.TakeFailure(), "... once");
  expect(out.TakeRetired().size() == 1, "... and its buffers are given back");
  // the mode is refused
  {
    std::unique_lock lock(card.lock);
    card.answer = [](const Card::Asked& q)
    {
      const auto it = q.what.find({CRTC_B, "ACTIVE"});
      return it != q.what.end() && it->second ? ENOSPC : 0;
    };
  }
  const auto was = card.objects;
  a = ScreenOf(100);
  out.Use(*f, a);
  Draw(out, *a);
  expect(Until([&] { return (failure = out.TakeFailure()).has_value(); }) &&
             failure->starts_with("the driver refused it: No space"),
         "a mode that is refused is told");
  expect(card.objects == was && out.Crtc() == 0 && out.Now() == COutput::State::IDLE, "... and changed nothing");
  expect(out.TakeRetired().size() == 1, "... its buffers too");
  // a driver that changes modes only in a commit that waits
  {
    std::unique_lock lock(card.lock);
    card.answer = [](const Card::Asked& q)
    { return q.flags & DRM_MODE_ATOMIC_NONBLOCK && q.flags & DRM_MODE_ATOMIC_ALLOW_MODESET ? EINVAL : 0; };
  }
  a = ScreenOf(100);
  out.Use(*f, a);
  Draw(out, *a);
  expect(Until([&] { return out.Now() == COutput::State::ON; }), "a driver that has to wait for a mode");
  out.StopAndWait();
  expect(Is(CRTC_B, "ACTIVE") == 0, "... also to turn it off");
  card.answer = nullptr;
}

//! A flip that is late, and one that never comes
void NoFlip()
{
  Reset();
  std::string why;
  const auto f = COutput::Search(3, FIRST, "", why);
  COutput out(3);
  auto a = ScreenOf(100);
  out.Use(*f, a);
  Draw(out, *a);
  Until([&] { return out.Now() == COutput::State::ON; });
  card.flipsAtOnce = false;
  Draw(out, *a);
  Until([] { return Out() == 1; });
  std::this_thread::sleep_for(350ms);
  Flip();
  std::this_thread::sleep_for(20ms);
  expect(out.TakeCounts().missed == 1 && !out.TakeFailure(), "a flip that is late is counted");
  Draw(out, *a);
  std::optional<std::string> failure;
  expect(Until([&] { return (failure = out.TakeFailure()).has_value(); }, 5000ms) &&
             *failure == "its pictures do not reach the display",
         "one that never comes ends it");
  expect(Until([&] { return out.Crtc() == 0; }) && Is(CRTC_B, "ACTIVE") == 0, "... which turns it off");
}

//! Another screen, or the end, while the one before is coming on
void Meanwhile()
{
  Reset();
  std::string why;
  const auto f = COutput::Search(3, FIRST, "", why);
  const auto g = COutput::Search(3, FIRST, "HDMI-A-3", why);
  COutput out(3);
  card.flipsAtOnce = false;
  auto a = ScreenOf(100);
  out.Use(*f, a);
  Draw(out, *a);
  Until([] { return Out() == 1; });
  auto b = ScreenOf(200);
  out.Use(*f, b);
  Draw(out, *b);
  expect(out.TakeRetired().empty(), "what is coming on keeps its buffers");
  card.flipsAtOnce = true;
  Flip();
  expect(Until([&] { return Is(PLANE_B, "FB_ID") == 200; }), "the one that came after it follows");
  std::vector<std::shared_ptr<Screen>> gone;
  expect(Until([&] { return !(gone = out.TakeRetired()).empty(); }) && gone[0] == a, "...");

  // another display: the one before goes off first
  auto c = ScreenOf(300);
  out.Stop(false);
  out.Use(*g, c);
  Draw(out, *c);
  expect(Until([&] { return Is(MONITOR, "CRTC_ID") == CRTC_B || Is(MONITOR, "CRTC_ID") == CRTC_C; }), "another display");
  expect(Until([&] { return out.Now() == COutput::State::ON; }) && Is(PROJECTOR, "CRTC_ID") == 0 && !out.TakeFailure(),
         "... and the one before is off");
  expect(Until([&] { return !(gone = out.TakeRetired()).empty(); }) && gone[0] == b, "... with its buffers back");
  out.StopAndWait();
  out.TakeRetired();

  // the end, while it is coming on: on, and off
  card.flipsAtOnce = false;
  a = ScreenOf(100);
  out.Use(*f, a);
  Draw(out, *a);
  Until([] { return Out() == 1; });
  std::thread later(
      []
      {
        std::this_thread::sleep_for(30ms);
        Flip();
      });
  out.StopAndWait();
  later.join();
  expect(Is(CRTC_B, "ACTIVE") == 0 && out.Now() == COutput::State::IDLE && !out.TakeFailure(), "the end while it comes on");
  gone = out.TakeRetired();
  expect(gone.size() == 1 && gone[0] == a, "... and its buffers");
  // a screen that never had a picture
  out.Use(*f, a = ScreenOf(100));
  const size_t n = Commits();
  out.StopAndWait();
  expect(Commits() == n && out.TakeRetired().size() == 1, "one that had no picture yet asks nothing");
  out.StopAndWait();
  expect(Commits() == n, "off already: nothing");
}
//! What the first screen asks for, and the second one in the way of it
void Room()
{
  Reset();
  std::string why;
  const auto f = COutput::Search(3, FIRST, "", why);
  COutput out(3);
  auto a = ScreenOf(100);
  out.Use(*f, a);
  Draw(out, *a);
  Until([&] { return out.Now() == COutput::State::ON; });

  const drmModeModeInfo film = ModeOf(3840, 2160, 24);
  _drmModeAtomicReq mode, picture;
  mode.what = {{{CRTC_A, IdOf("MODE_ID")}, BlobFrom(&film, sizeof(film))}, {{PLANE_A, IdOf("FB_ID")}, 8}};
  picture.what = {{{PLANE_A, IdOf("FB_ID")}, 9}};
  constexpr int MODE = DRM_MODE_ATOMIC_ALLOW_MODESET, PICTURE = DRM_MODE_ATOMIC_NONBLOCK;
  const auto answer = [](std::function<int(const Card::Asked&)> how)
  {
    std::unique_lock lock(card.lock);
    card.answer = std::move(how);
    card.asked.clear();
  };
  const auto secondGoes = [](const Card::Asked& q)
  {
    const auto it = q.what.find({CRTC_B, "ACTIVE"});
    return it != q.what.end() && it->second == 0;
  };
  // (the card takes the first screen as it is asked for only while the second one is off)
  const auto onlyAlone = [&](const Card::Asked& q)
  { return q.what.contains({PLANE_A, "FB_ID"}) && card.objects[CRTC_B]["ACTIVE"] && !secondGoes(q) ? ENOSPC : 0; };
  int rooms = 0;
  bool forMode = false;
  std::chrono::steady_clock::time_point refused{};
  const std::function<bool(bool)> room = [&](bool modeset)
  {
    ++rooms;
    forMode = modeset;
    out.StopAndWait();
    return true;
  };
  const auto was = card.objects;

  answer(nullptr);
  expect(AskWithRoom(3, out.Crtc(), &mode, MODE, room, refused) == 0 && rooms == 0 && Commits() == 1 && out.Crtc() == CRTC_B,
         "a card that takes both: the second screen stays on");
  expect(Last().flags == (MODE | DRM_MODE_ATOMIC_TEST_ONLY) && card.objects == was, "... and was only asked");

  bool without = false;
  answer(onlyAlone);
  expect(Ask(3, CRTC_B, &mode, MODE, &without) == 0 && without && out.Crtc() == CRTC_B && card.objects == was,
         "one that takes the mode without the second one says so, and nothing goes off");
  const auto asked = Last();
  expect(secondGoes(asked) && asked.what.at({CRTC_B, "MODE_ID"}) == 0 && asked.what.at({PROJECTOR, "CRTC_ID"}) == 0 &&
             asked.what.at({PLANE_B, "CRTC_ID"}) == 0 && asked.what.at({PLANE_B, "FB_ID"}) == 0 &&
             asked.what.at({PLANE_A, "FB_ID"}) == 8 && !asked.what.contains({PLANE_A, "CRTC_ID"}) &&
             !asked.what.contains({TV, "CRTC_ID"}) && !asked.what.contains({CRTC_A, "ACTIVE"}),
         "... asked with all of the second one off, and nothing of the first");
  expect(mode.what.size() == 2, "... in a request of its own");
  expect(Ask(3, 0, &mode, MODE, nullptr) == -1 && errno == ENOSPC && Commits() == 3, "no second screen: asked once");
  expect(Ask(3, CRTC_B, &mode, MODE) == 0, "... who asks need not know which way");

  // a picture that only a change of mode would show
  answer([](const Card::Asked& q) { return q.flags & DRM_MODE_ATOMIC_ALLOW_MODESET ? 0 : EINVAL; });
  without = false;
  expect(Ask(3, CRTC_B, &picture, PICTURE, &without) == -1 && errno == EINVAL && !without && Commits() == 2,
         "a picture that needs a change of mode: not for the second screen");
  // refused either way
  answer([](const Card::Asked& q) { return q.flags & DRM_MODE_ATOMIC_NONBLOCK ? ERANGE : EINVAL; });
  expect(AskWithRoom(3, CRTC_B, &picture, PICTURE, room, refused) == -1 && errno == ERANGE && rooms == 0,
         "refused without it too: it stays on, and the first answer is the one that is told");
  expect(Commits() == 3 && std::ranges::none_of(card.asked, [](const auto& q)
         { return q.flags & DRM_MODE_ATOMIC_NONBLOCK && q.flags & DRM_MODE_ATOMIC_ALLOW_MODESET; }), "...");
  AskWithRoom(3, CRTC_B, &picture, PICTURE, room, refused);
  expect(Commits() == 4, "... and the next pictures ask no more than theirs");
  expect(AskWithRoom(3, CRTC_B, &mode, MODE, room, refused) == -1 && Commits() == 6, "... a mode does");

  // in the way of a picture, and of a mode
  refused = {};
  answer(onlyAlone);
  expect(AskWithRoom(3, CRTC_B, &picture, PICTURE, room, refused) == 0 && rooms == 1 && !forMode && out.Crtc() == 0 &&
             Is(CRTC_B, "ACTIVE") == 0,
         "in the way of a picture: it goes off, and the picture is taken");
  out.TakeRetired();
  out.Use(*f, a = ScreenOf(100));
  Draw(out, *a);
  Until([&] { return out.Now() == COutput::State::ON; });
  answer(onlyAlone);
  expect(AskWithRoom(3, CRTC_B, &mode, MODE, room, refused) == 0 && rooms == 2 && forMode && Is(CRTC_B, "ACTIVE") == 0,
         "... of a mode: too");
  expect(Is(PLANE_A, "FB_ID") == 7, "... and what was asked for the first one is made by who asked");
  out.TakeRetired();
  // it stays on, for its sound: what the driver says then is what is told
  out.Use(*f, a = ScreenOf(100));
  Draw(out, *a);
  Until([&] { return out.Now() == COutput::State::ON; });
  answer(onlyAlone);
  expect(AskWithRoom(3, CRTC_B, &mode, MODE, [](bool) { return false; }, refused) == -1 && errno == ENOSPC,
         "one that cannot go off");
  expect(AskWithRoom(3, CRTC_B, &mode, MODE, nullptr, refused) == -1, "nobody to turn it off");

  // a change of mode of the first one that holds the second for a while: its pictures wait
  int busy = 600;
  answer([&busy](const Card::Asked& q) { return !q.what.contains({CRTC_A, "MODE_ID"}) && busy-- > 0 ? EBUSY : 0; });
  Draw(out, *a);
  expect(Until([&] { return Is(PLANE_B, "FB_ID") == a->framebuffers[1]; }, 4000ms) && !out.TakeFailure(),
         "more than a second of a busy card is waited for");
  // ... but not while somebody waits for it to go off
  answer([](const Card::Asked& q) { return q.what.contains({CRTC_B, "ACTIVE"}) ? 0 : EBUSY; });
  Draw(out, *a);
  Until([] { return Commits() > 2; });
  const auto began = std::chrono::steady_clock::now();
  out.StopAndWait();
  expect(std::chrono::steady_clock::now() - began < 200ms && Is(CRTC_B, "ACTIVE") == 0 && !out.TakeFailure(),
         "nobody waits for a picture that is not to be shown");
  answer(nullptr);
}

drmModeModeInfo TimedOf(int width, int height, int hz, uint32_t khz, uint32_t type = 0)
{
  drmModeModeInfo m = ModeOf(width, height, hz);
  m.clock = khz;
  m.type = type;
  return m;
}
//! The mode that a request asks for; the card is locked
int WidthOf(const Card::Asked& q, uint32_t crtc)
{
  const auto it = q.what.find({crtc, "MODE_ID"});
  drmModeModeInfo mode{};
  if (it != q.what.end() && card.blobs[static_cast<uint32_t>(it->second)].size() == sizeof(mode))
    memcpy(&mode, card.blobs[static_cast<uint32_t>(it->second)].data(), sizeof(mode));
  return mode.hdisplay;
}

//! An output that comes on for its sound alone: a receiver on PROJECTOR (HDMI-A-2)
void Sounds()
{
  const int fd = memfd_create("card", MFD_CLOEXEC);
  const auto receiver = [fd]
  {
    Reset();
    card.modes[PROJECTOR] = {TimedOf(3840, 2160, 60, 594000, DRM_MODE_TYPE_PREFERRED),
                             TimedOf(1920, 1080, 24, 74250), TimedOf(1920, 1080, 50, 148500),
                             TimedOf(1920, 1080, 60, 148500), TimedOf(1280, 720, 60, 74250), TimedOf(720, 480, 60, 27000)};
    expect(ftruncate(fd, 0) == 0, "the memory of the card");
  };
  const auto answer = [](std::function<int(const Card::Asked&)> with)
  {
    std::unique_lock lock(card.lock);
    card.answer = std::move(with);
    card.asked.clear();
  };

  receiver();
  const auto before = card.objects;
  LitForSound lit = LightForSound(fd, FIRST, "HDMI-A-2", false);
  expect(lit.why.empty() && !lit.was && lit.crtc == CRTC_B && lit.mode.hdisplay == 1920 && lit.mode.vrefresh == 60 &&
             !lit.picture.fb,
         "a receiver comes on in 1080p at 60 Hz, with no picture");
  expect(Is(PROJECTOR, "CRTC_ID") == CRTC_B && Is(CRTC_B, "ACTIVE") == 1 && Is(PLANE_B, "CRTC_ID") == 0, "... it is on");
  expect(OnlyTouches({PROJECTOR, CRTC_B}), "... and nothing else is named, the output with the picture least of all");
  expect(card.objects[TV] == before.at(TV) && card.objects[CRTC_A] == before.at(CRTC_A) &&
             card.objects[PLANE_A] == before.at(PLANE_A),
         "... which is as it was");
  expect(card.asked.size() == 2 && card.asked[0].flags == (DRM_MODE_ATOMIC_TEST_ONLY | DRM_MODE_ATOMIC_ALLOW_MODESET) &&
             card.asked[1].flags == (DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_ATOMIC_ALLOW_MODESET),
         "... the driver is asked first, and then for it, without waiting");
  expect(card.dumbs.empty() && card.probed.empty(), "... no picture is made, and no display is read again");
  answer(nullptr);
  lit = LightForSound(fd, FIRST, "HDMI-A-2", false);
  expect(lit.why.empty() && lit.was && lit.crtc == CRTC_B && Commits() == 0, "one that is on is left as it is");

  receiver();
  lit = LightForSound(fd, FIRST, "HDMI-A-2", true);
  expect(lit.why.empty() && lit.picture.fb && Is(PLANE_B, "FB_ID") == lit.picture.fb && Is(PLANE_B, "CRTC_ID") == CRTC_B &&
             Is(PLANE_B, "SRC_W") == uint64_t{1920} << 16 && Is(PLANE_B, "CRTC_H") == 1080,
         "a driver that needs a picture has one, over the whole of it");
  expect(card.asked.size() == 2 && OnlyTouches({PROJECTOR, CRTC_B, PLANE_B}), "... asked for so at once");
  expect(card.dumbs.size() == 1 && card.dumbs.begin()->second == std::pair<uint32_t, uint32_t>{1920, 1080}, "... of its size");
  std::vector<uint8_t> seen(1920 * 1080 * 4, 1);
  expect(pread(fd, seen.data(), seen.size(), 0) == static_cast<ssize_t>(seen.size()) &&
             std::all_of(seen.begin(), seen.end(), [](uint8_t b) { return b == 0; }),
         "... and black");
  KODI::WINDOWING::GBM::LetBlackPictureGo(fd, lit.picture);
  expect(card.dumbs.empty() && card.framebuffers.empty() && !lit.picture.fb, "... its memory goes with it");

  // (one that says nothing of it, and does need a picture)
  receiver();
  answer([](const Card::Asked& q) { return q.what.contains({PLANE_B, "FB_ID"}) ? 0 : EINVAL; });
  lit = LightForSound(fd, FIRST, "HDMI-A-2", false);
  expect(lit.why.empty() && lit.picture.fb && lit.mode.hdisplay == 1920, "refused with nothing on it: with a picture");

  receiver();
  answer([](const Card::Asked& q) { return WidthOf(q, CRTC_B) > 1280 ? ENOSPC : 0; });
  lit = LightForSound(fd, FIRST, "HDMI-A-2", true);
  expect(lit.why.empty() && lit.mode.hdisplay == 1280 && lit.mode.vdisplay == 720, "no room for 1080p: 720p");
  expect(card.dumbs.size() == 1 && card.framebuffers.size() == 1, "... and the picture of the other one is gone");
  std::vector<int> asked;
  answer([&asked](const Card::Asked& q) { return asked.push_back(WidthOf(q, CRTC_B)), ENOSPC; });
  receiver();
  answer([&asked](const Card::Asked& q) { return asked.push_back(WidthOf(q, CRTC_B)), ENOSPC; });
  const size_t blobs = card.blobs.size();
  const auto was = card.objects;
  lit = LightForSound(fd, FIRST, "HDMI-A-2", false);
  expect(lit.why == "the driver refused it: No space left on device", "no room at all: it says so");
  expect(asked == std::vector<int>{1920, 1920, 1280, 1280, 3840, 3840},
         "... after 1080p, 720p and what the display prefers, each with and without a picture");
  bool onlyAsked = true;
  for (const auto& a : card.asked)
    onlyAsked = onlyAsked && (a.flags & DRM_MODE_ATOMIC_TEST_ONLY);
  expect(onlyAsked && card.objects == was, "... and nothing was changed to find out");
  expect(card.dumbs.empty() && card.framebuffers.empty() && card.blobs.size() == blobs, "... and nothing is left of it");

  // (the driver takes the question and refuses the change, or changes a mode only in a commit that waits)
  receiver();
  answer([](const Card::Asked& q) { return q.flags & DRM_MODE_ATOMIC_NONBLOCK ? EINVAL : 0; });
  lit = LightForSound(fd, FIRST, "HDMI-A-2", false);
  expect(lit.why.empty() && Is(CRTC_B, "ACTIVE") == 1, "a driver that changes a mode only in a commit that waits");
  receiver();
  int busy = 20;
  answer([&busy](const Card::Asked& q) { return !(q.flags & DRM_MODE_ATOMIC_TEST_ONLY) && busy-- > 0 ? EBUSY : 0; });
  lit = LightForSound(fd, FIRST, "HDMI-A-2", false);
  expect(lit.why.empty() && busy < 0 && lit.mode.hdisplay == 1920, "a card that is busy is waited for");

  // what was on that CRTC goes, and what it had of another signal
  receiver();
  card.objects[OVERLAY_B]["CRTC_ID"] = CRTC_B;
  card.objects[OVERLAY_B]["FB_ID"] = 9;
  card.objects[PLANE_B]["CRTC_ID"] = CRTC_B;
  card.objects[PLANE_B]["FB_ID"] = 8;
  card.objects[PROJECTOR]["HDR_OUTPUT_METADATA"] = 5;
  card.objects[CRTC_B]["VRR_ENABLED"] = 1;
  lit = LightForSound(fd, FIRST, "HDMI-A-2", false);
  expect(lit.why.empty() && Is(OVERLAY_B, "FB_ID") == 0 && Is(PLANE_B, "FB_ID") == 0 && Is(PLANE_B, "CRTC_ID") == 0 &&
             Is(PROJECTOR, "HDR_OUTPUT_METADATA") == 0 && Is(CRTC_B, "VRR_ENABLED") == 0,
         "nothing of what was there stays");

  receiver();
  card.modes[MONITOR] = {TimedOf(1680, 1050, 60, 146250), TimedOf(1280, 1024, 60, 108000)};
  lit = LightForSound(fd, FIRST, "HDMI-A-3", false);
  expect(lit.why.empty() && lit.mode.hdisplay == 1680, "a display with neither 1080p nor 720p: its own mode");
  receiver();
  lit = LightForSound(fd, FIRST, "HDMI-A-4", false);
  expect(lit.why == "nothing is connected to HDMI-A-4" && Commits() == 0, "nothing connected");
  lit = LightForSound(fd, FIRST, "HDMI-A-1", false);
  expect(!lit.why.empty() && Commits() == 0, "never the output with the picture");
  card.possible[PROJECTOR] = 1;
  lit = LightForSound(fd, FIRST, "HDMI-A-2", false);
  expect(lit.why == "the card has nothing left to drive HDMI-A-2 with" && Commits() == 0, "nothing left to drive it with");
  card.atomic = false;
  lit = LightForSound(fd, FIRST, "HDMI-A-2", false);
  expect(lit.why == "its driver has no atomic modesetting" && Commits() == 0, "a driver without atomic modesetting");
  // (another card than that of the picture: nothing of the first one is on it)
  receiver();
  card.objects[TV]["CRTC_ID"] = 0;
  card.objects[CRTC_A]["ACTIVE"] = card.objects[CRTC_A]["MODE_ID"] = 0;
  card.objects[PLANE_A]["CRTC_ID"] = card.objects[PLANE_A]["FB_ID"] = 0;
  lit = LightForSound(fd, First{}, "HDMI-A-1", false);
  expect(lit.why.empty() && lit.crtc == CRTC_A, "an output of another graphics card");
  close(fd);
}
} // namespace

int main()
{
  Searching();
  Showing();
  LitBefore();
  KeptOn();
  Slower();
  Fences();
  Refusals();
  NoFlip();
  Meanwhile();
  Room();
  Sounds();
  if (g_failed)
    printf("FAILED (%d of %d)\n", g_failed, g_checks);
  else
    printf("PASSED\n");
  return g_failed ? 1 : 0;
}
