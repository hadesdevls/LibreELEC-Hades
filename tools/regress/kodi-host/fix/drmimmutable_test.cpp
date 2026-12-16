/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * drmimmutable_test.cpp: CDRMObject::IsPropertyImmutable() (DRMObject.cpp of the tree) on the host, over a libdrm
 * made here that gives the properties of a plane as drivers declare them: an immutable zpos (a range with the flag
 * DRM_MODE_PROP_IMMUTABLE, as i915's planes and amdgpu's primary and cursor planes have it), a mutable one (amdgpu's
 * overlays), and immutable properties of other types (an extended type: a signed range, an object; a blob). Immutable
 * is a flag, not a type: drm_property_type_is() compares the type alone, and the check was never true. What a range
 * gives as its limits is the same with the flag; a property that cannot be set is said and not kept as set. And in
 * the source (KODI_TREE), the plane moved down under an immutable one only where it did go down
 * (CDRMPlane::MoveOnTopOf()). And the bytes of a blob property (CDRMObject::ReadPropertyBlob()): as the kernel gives
 * them, the blob let go; nothing asked where the value is no blob. Prints FAIL lines and "ALL PASSED: n of n" last.
 */
#include "DRMObject.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace KODI::WINDOWING::GBM;

namespace
{
int g_checks = 0, g_failed = 0;

void Need(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

struct Prop
{
  const char* name;
  uint32_t flags;
  uint64_t low, high;
};
// (ids 1 to 7)
const std::vector<Prop> g_props = {
    {"zpos", DRM_MODE_PROP_RANGE | DRM_MODE_PROP_IMMUTABLE, 3, 3},
    {"zpos-overlay", DRM_MODE_PROP_RANGE, 0, 254},
    {"signed", DRM_MODE_PROP_SIGNED_RANGE | DRM_MODE_PROP_IMMUTABLE, 0, 0},
    {"object", DRM_MODE_PROP_OBJECT | DRM_MODE_PROP_IMMUTABLE, 0, 0},
    {"IN_FORMATS", DRM_MODE_PROP_BLOB | DRM_MODE_PROP_IMMUTABLE, 40, 0}, // (its value: blob 40)
    {"rotation", DRM_MODE_PROP_BITMASK, 0, 0},
    {"COLOR_ENCODING", DRM_MODE_PROP_ENUM, 0, 0},
};
uint32_t g_refused = 0; // the property that the kernel refuses to set
// blob 40, the value of IN_FORMATS; the blobs asked of the kernel and let go
const std::vector<uint8_t> g_blob = {0x01, 0x00, 0x00, 0x00, 0x18, 0x7f};
int g_blobsGot = 0, g_blobsFreed = 0;

std::string Read(const std::string& rel)
{
  std::ifstream f(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
} // namespace

// --- libdrm, as far as DRMObject.cpp calls it
extern "C"
{
drmModeObjectPropertiesPtr drmModeObjectGetProperties(int, uint32_t, uint32_t)
{
  auto* p = static_cast<drmModeObjectPropertiesPtr>(std::calloc(1, sizeof(drmModeObjectProperties)));
  p->count_props = static_cast<uint32_t>(g_props.size());
  p->props = static_cast<uint32_t*>(std::calloc(g_props.size(), sizeof(uint32_t)));
  p->prop_values = static_cast<uint64_t*>(std::calloc(g_props.size(), sizeof(uint64_t)));
  for (size_t i = 0; i < g_props.size(); ++i)
  {
    p->props[i] = static_cast<uint32_t>(i + 1);
    p->prop_values[i] = g_props[i].low;
  }
  return p;
}
void drmModeFreeObjectProperties(drmModeObjectPropertiesPtr p)
{
  if (!p)
    return;
  std::free(p->props);
  std::free(p->prop_values);
  std::free(p);
}
drmModePropertyPtr drmModeGetProperty(int, uint32_t propertyId)
{
  const Prop& d = g_props.at(propertyId - 1);
  auto* p = static_cast<drmModePropertyPtr>(std::calloc(1, sizeof(drmModePropertyRes)));
  p->prop_id = propertyId;
  p->flags = d.flags;
  std::strncpy(p->name, d.name, DRM_PROP_NAME_LEN - 1);
  if (d.flags & (DRM_MODE_PROP_RANGE | DRM_MODE_PROP_SIGNED_RANGE))
  {
    p->count_values = 2;
    p->values = static_cast<uint64_t*>(std::calloc(2, sizeof(uint64_t)));
    p->values[0] = d.low;
    p->values[1] = d.high;
  }
  return p;
}
void drmModeFreeProperty(drmModePropertyPtr p)
{
  if (!p)
    return;
  std::free(p->values);
  std::free(p);
}
drmModePropertyBlobPtr drmModeGetPropertyBlob(int, uint32_t blobId)
{
  if (blobId != 40)
    return nullptr;
  ++g_blobsGot;
  auto* b = static_cast<drmModePropertyBlobPtr>(std::calloc(1, sizeof(drmModePropertyBlobRes)));
  b->id = blobId;
  b->length = static_cast<uint32_t>(g_blob.size());
  b->data = std::malloc(g_blob.size());
  std::memcpy(b->data, g_blob.data(), g_blob.size());
  return b;
}
void drmModeFreePropertyBlob(drmModePropertyBlobPtr b)
{
  if (!b)
    return;
  ++g_blobsFreed;
  std::free(b->data);
  std::free(b);
}
int drmModeObjectSetProperty(int, uint32_t, uint32_t, uint32_t propertyId, uint64_t)
{
  if (propertyId == g_refused)
  {
    errno = EINVAL;
    return -EINVAL;
  }
  return 0;
}
}

class CPlane : public CDRMObject
{
public:
  CPlane() : CDRMObject(-1) {}
  bool Load() { return GetProperties(31, DRM_MODE_OBJECT_PLANE); }
};

int main()
{
  CPlane plane;
  Need(plane.Load(), "the properties of the plane are read");

  // ---- immutable: the flag
  Need(plane.IsPropertyImmutable("zpos") == std::optional<bool>(true),
       "an immutable zpos (a range with DRM_MODE_PROP_IMMUTABLE: i915, amdgpu's primary plane) is immutable");
  Need(plane.IsPropertyImmutable("zpos-overlay") == std::optional<bool>(false),
       "a zpos that may be set (amdgpu's overlays) is not");
  Need(plane.IsPropertyImmutable("signed") == std::optional<bool>(true) &&
           plane.IsPropertyImmutable("object") == std::optional<bool>(true),
       "an immutable property of an extended type (a signed range, an object) is immutable");
  Need(plane.IsPropertyImmutable("IN_FORMATS") == std::optional<bool>(true),
       "an immutable blob (IN_FORMATS) is immutable");
  Need(plane.IsPropertyImmutable("rotation") == std::optional<bool>(false) &&
           plane.IsPropertyImmutable("COLOR_ENCODING") == std::optional<bool>(false),
       "a bitmask and an enum without the flag are not");
  Need(!plane.IsPropertyImmutable("alpha").has_value(), "a property that the plane does not have: nothing known");

  // ---- the limits of a range, with the flag or without it
  using Limits = std::pair<uint64_t, uint64_t>;
  Need(plane.GetRangePropertyLimits("zpos") == std::optional<Limits>(Limits(3, 3)) &&
           plane.GetRangePropertyLimits("zpos-overlay") == std::optional<Limits>(Limits(0, 254)),
       "the limits of a range, immutable or not");

  // ---- a property that cannot be set: false, and not kept as set
  g_refused = 2;
  Need(!plane.SetProperty("zpos-overlay", 9) && plane.GetPropertyValue("zpos-overlay") == std::optional<uint64_t>(0),
       "a property that the kernel does not set: false, and its value as it was");
  g_refused = 0;
  Need(plane.SetProperty("zpos-overlay", 9) && plane.GetPropertyValue("zpos-overlay") == std::optional<uint64_t>(9),
       "... one that it sets: true, and kept");

  // ---- a blob: its bytes as the kernel gives them, and the blob let go; nothing asked where the value is no blob
  Need(plane.ReadPropertyBlob("IN_FORMATS") == g_blob && g_blobsGot == 1 && g_blobsFreed == 1,
       "a blob property (IN_FORMATS): its bytes as the kernel gives them, and the blob let go");
  Need(plane.ReadPropertyBlob("rotation").empty() && plane.ReadPropertyBlob("alpha").empty() && g_blobsGot == 1,
       "a property whose value is no blob (0), or that the plane does not have: no bytes, nothing asked");

  // ---- in the source: a plane moved under an immutable one only where it did go down
  const std::string drm = Read("xbmc/windowing/gbm/drm/DRMPlane.cpp");
  const size_t branch = drm.find("if (!other_zpos_immutable && zpos_immutable && zpos > other_zpos_min)");
  const size_t next = drm.find("if (other_zpos_immutable && !zpos_immutable", branch);
  const std::string b = branch != std::string::npos && next != std::string::npos ? drm.substr(branch, next - branch) : "";
  Need(b.find("if (other->SetProperty(\"zpos\", other_zpos_min))") != std::string::npos &&
           b.find("return false;") != std::string::npos,
       "DRMPlane.cpp: the plane under an immutable one is taken as moved only where it did go down");

  if (g_failed)
    std::printf("NOT ALL PASSED: %d of %d failed\n", g_failed, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failed ? 1 : 0;
}
