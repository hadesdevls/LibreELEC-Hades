/*
 * Copyright (C) 2026 Hades
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Exercise the pool on the host. A VA export duplicates real, process-local
// descriptors. EGL verifies the identity and attributes while they are live.
#include "platform/posix/utils/FileHandle.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <sys/stat.h>
#include <vector>

using EGLint = int;
using GLuint = unsigned;
using GLenum = unsigned;
using EGLImageKHR = unsigned;
using EGLDisplay = void*;
using VAStatus = int;
using VADisplay = void*;
constexpr int EGL_NO_CONTEXT = 0, EGL_NO_IMAGE_KHR = 0, AV_DRM_MAX_PLANES = 4;
constexpr uint64_t DRM_FORMAT_MOD_INVALID = UINT64_MAX, DRM_FORMAT_MOD_LINEAR = 0;
constexpr uint64_t TILED = UINT64_C(0x4000012abcdef10);
constexpr int VA_STATUS_SUCCESS = 0;
enum
{
  LOGWARNING, LOGERROR, LOGDEBUG, VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2,
  VA_EXPORT_SURFACE_READ_ONLY = 4, VA_EXPORT_SURFACE_SEPARATE_LAYERS = 8,
  EGL_LINUX_DMA_BUF_EXT, EGL_LINUX_DRM_FOURCC_EXT, EGL_WIDTH, EGL_HEIGHT,
  EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE0_PITCH_EXT,
  EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT,
  DRM_FORMAT_ABGR16161616, VA_FOURCC_NV12, VA_FOURCC_P010, VA_FOURCC_P012,
  VA_FOURCC_P016, VA_FOURCC_Y210, VA_FOURCC_Y212, VA_FOURCC_Y216
};

struct VADRMPRIMESurfaceDescriptor
{
  uint32_t fourcc = VA_FOURCC_NV12, width = 1920, height = 1088, num_objects = 1;
  struct Object
  {
    int fd = -1;
    uint64_t drm_format_modifier = DRM_FORMAT_MOD_INVALID;
  } objects[4];
  uint32_t num_layers = 2;
  struct Layer
  {
    uint32_t drm_format = 0, num_planes = 1;
    uint32_t object_index[4]{}, pitch[4]{}, offset[4]{};
  } layers[4];
};

struct CSizeInt
{
  int x = 0, y = 0;
  void Set(int w, int h) { x = w; y = h; }
  int Width() const { return x; }
  int Height() const { return y; }
};

template<size_t N>
class CEGLAttributes
{
public:
  void Add(std::initializer_list<std::pair<EGLint, EGLint>> entries)
  {
    for (auto [key, value] : entries)
    {
      if (size >= N)
        std::abort();
      values[2 * size] = key;
      values[2 * size + 1] = value;
      ++size;
    }
  }
  const EGLint* Get() const { return values; }

private:
  size_t size = 0;
  EGLint values[N * 2 + 1]{};
};

struct CLog
{
  template<class... Args>
  static void Log(Args...) {}
};

struct Device
{
  VADRMPRIMESurfaceDescriptor descriptor;
  struct Image
  {
    uint64_t inode = 0;
    std::optional<uint64_t> modifier;
    int format = 0, width = 0, height = 0, offset = 0, pitch = 0;
  } image[2];
  std::array<int, 96> owner;
  std::array<int, 8> issued{};
  unsigned exports = 0, waits = 0, images = 0, textures = 0, issuedCount = 0, next = 1;
  int layer = 0, badLayer = 0, failSync = 0;
  bool badExport = false, modifiers = true, badInode = false, noSecond = false;
  bool changes = false, bad = false, openAtWait = false;
  unsigned surface = 0;
  unsigned phase = 0;

  Device()
  {
    for (int& fd : owner)
    {
      fd = memfd_create("va-surface", MFD_CLOEXEC);
      if (fd < 0)
        std::abort();
    }
    setup();
  }
  ~Device()
  {
    for (int fd : owner)
      close(fd);
  }
  uint64_t inode(unsigned id) const
  {
    struct stat s{};
    if (fstat(owner.at(id), &s))
      std::abort();
    return s.st_ino;
  }
  void setup(unsigned fourcc = VA_FOURCC_NV12, bool split = false)
  {
    descriptor = {};
    descriptor.fourcc = fourcc;
    descriptor.num_objects = split ? 2 : 1;
    descriptor.layers[0].drm_format = 1000 + fourcc;
    descriptor.layers[0].pitch[0] = 4096;
    descriptor.layers[1].drm_format = 2000 + fourcc;
    descriptor.layers[1].object_index[0] = split ? 1 : 0;
    descriptor.layers[1].offset[0] = split ? 0 : 4096 * 1088;
    descriptor.layers[1].pitch[0] = 4096;
    if (fourcc == VA_FOURCC_Y210)
      descriptor.num_layers = 1;
  }
  bool closed() const
  {
    for (unsigned i = 0; i < issuedCount; ++i)
      if (fcntl(issued[i], F_GETFD) >= 0 || errno != EBADF)
        return false;
    return true;
  }
  void begin(unsigned id)
  {
    if (!closed())
      std::abort();
    surface = id;
    issuedCount = phase = layer = 0;
    openAtWait = false;
  }
} device;

struct CEGLUtils : CLog
{
  static bool HasExtension(EGLDisplay, const char*) { return device.modifiers; }
};

const char* vaErrorStr(int) { return "test"; }

int vaExportSurfaceHandle(void*, unsigned id, int type, int flags, VADRMPRIMESurfaceDescriptor* out)
{
  auto& d = device;
  ++d.exports;
  ++d.phase;
  d.bad |= id != d.surface || type != VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2 ||
           flags != (VA_EXPORT_SURFACE_READ_ONLY | VA_EXPORT_SURFACE_SEPARATE_LAYERS);
  if (d.badExport || (d.noSecond && d.phase > 1))
    return 1;
  *out = d.descriptor;
  for (unsigned i = 0; i < out->num_objects && i < std::size(out->objects); ++i)
  {
    auto& object = out->objects[i];
    if (d.badInode && i == 1)
      object.fd = -1;
    else
    {
      object.fd = dup(d.owner.at(id + i + (d.changes && d.phase > 1 ? 30 : 0)));
      if (object.fd < 0 || d.issuedCount == d.issued.size())
        std::abort();
      d.issued[d.issuedCount++] = object.fd;
    }
  }
  return VA_STATUS_SUCCESS;
}

int vaSyncSurface(void*, unsigned id)
{
  ++device.waits;
  device.bad |= id != device.surface;
  device.openAtWait = !device.closed();
  return device.failSync;
}

EGLImageKHR ImportLayer(EGLDisplay, int, int, void*, const EGLint* args)
{
  auto& d = device;
  if (d.layer >= 2)
    std::abort();
  auto& image = d.image[d.layer++];
  image = {};
  int fd = -1;
  for (auto* a = args; *a; a += 2)
    switch (*a)
    {
      case EGL_LINUX_DRM_FOURCC_EXT: image.format = a[1]; break;
      case EGL_WIDTH: image.width = a[1]; break;
      case EGL_HEIGHT: image.height = a[1]; break;
      case EGL_DMA_BUF_PLANE0_FD_EXT: fd = a[1]; break;
      case EGL_DMA_BUF_PLANE0_OFFSET_EXT: image.offset = a[1]; break;
      case EGL_DMA_BUF_PLANE0_PITCH_EXT: image.pitch = a[1]; break;
      case EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT: image.modifier = static_cast<uint32_t>(a[1]); break;
      case EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT:
        image.modifier.value() |= uint64_t(static_cast<uint32_t>(a[1])) << 32;
        break;
      default: std::abort();
    }
  struct stat s{};
  if (fstat(fd, &s) != 0)
    std::abort();
  image.inode = s.st_ino;
  if (d.layer == d.badLayer)
    return 0;
  return ++d.images;
}

void DestroyLayer(EGLDisplay, EGLImageKHR)
{
  if (!device.images--)
    std::abort();
}
void Attach(GLenum, EGLImageKHR) {}
void glGenTextures(unsigned, GLuint* id)
{
  *id = device.next++;
  ++device.textures;
}
void glBindTexture(GLenum, GLuint) {}
void glDeleteTextures(unsigned, GLuint* id)
{
  if (!*id || !device.textures--)
    std::abort();
}
using PFNEGLCREATEIMAGEKHRPROC = decltype(&ImportLayer);
using PFNEGLDESTROYIMAGEKHRPROC = decltype(&DestroyLayer);
using PFNGLEGLIMAGETARGETTEXTURE2DOESPROC = decltype(&Attach);

namespace VAAPI
{
class CVaapiRenderPicture
{
public:
  void* vadsp = nullptr;
  struct { unsigned videoSurface = 0; } procPic;
  struct { int iWidth = 1919, iHeight = 1079; } DVDPic;
  uint64_t surfaces = 1;
};
} // namespace VAAPI

#include "surface_pool.inc"

struct Pool
{
  CVaapiTexturePool pool;
  CVaapiRenderPicture picture;
  InteropInfo interop{nullptr, ImportLayer, DestroyLayer, Attach, 1};
  std::array<CVaapiTexture*, 2> pins{};
  Pool()
  {
    device.setup();
    device.badExport = device.badInode = device.noSecond = device.changes = false;
    device.badLayer = device.failSync = 0;
    device.modifiers = true;
    pool.Init(interop);
  }
  ~Pool()
  {
    pool.ReleaseAll();
    if (device.images || device.textures || !device.closed() || device.bad)
      std::abort();
  }
  CVaapi2Texture* get(unsigned id)
  {
    device.begin(id);
    picture.procPic.videoSurface = id;
    auto* result = pool.Get(&picture, pins);
    if (!device.closed())
      std::abort();
    return result;
  }
};

static unsigned checks = 0, errors = 0;
static void Check(bool ok, const char* msg)
{
  ++checks;
  errors += !ok;
  std::printf("%s: %u %s\n", ok ? "ok" : "FAIL", checks, msg);
}

int main()
{
  auto& d = device;
  {
    Pool p;
    auto* first = p.get(0);
    Check(first && d.exports == 1 && d.waits == 1 && d.openAtWait, "one export on a cold NV12 import");
    Check(d.layer == 2 && d.image[0].width == 1919 && d.image[0].height == 1079 &&
              d.image[1].width == 960 && d.image[1].height == 540 && d.image[1].offset == 4096 * 1088 &&
              d.image[0].inode == d.inode(0) && d.image[1].inode == d.inode(0) &&
              !d.image[0].modifier && !d.image[1].modifier,
          "odd picture dimensions and shared storage");
    const auto before = d.exports;
    Check(p.get(0) == first && d.exports == before + 1 && d.waits == 2 && !d.layer && !d.openAtWait,
          "a hit still waits and closes descriptors before the wait");
    d.failSync = 3;
    Check(!p.get(0) && !d.layer && d.waits == 3 && d.images == 2,
          "a failed wait cannot return a cached image");
    d.failSync = 0;
    Check(p.get(0) == first && !d.layer, "a later successful wait can reuse the image");
    d.descriptor.layers[1].num_planes = 2;
    Check(!p.get(0), "a hit cannot hide an unsupported plane count");
    d.descriptor.layers[1].num_planes = 1;
    ++d.descriptor.layers[1].drm_format;
    Check(p.get(0) != first && d.layer == 2 && d.image[1].format == 2001 + VA_FOURCC_NV12,
          "a new chroma format cannot alias the old import");
    ++d.descriptor.layers[0].drm_format;
    Check(p.get(0) && d.layer == 2 && d.image[0].format == 1001 + VA_FOURCC_NV12,
          "a new luma format cannot alias the old import");
  }
  {
    Pool p;
    d.setup(VA_FOURCC_P010, true);
    d.descriptor.objects[0].drm_format_modifier = TILED;
    d.descriptor.objects[1].drm_format_modifier = DRM_FORMAT_MOD_LINEAR;
    d.changes = true;
    auto* a = p.get(5);
    Check(a && d.phase == 1 && d.layer == 2 && d.issuedCount == 2, "one P010 export for two objects");
    Check(d.image[0].inode == d.inode(5) && d.image[1].inode == d.inode(6),
          "the imported objects match the lookup key");
    Check(d.image[0].modifier == TILED && d.image[1].modifier == 0 && d.image[1].offset == 0 &&
              d.image[1].pitch == 4096,
          "both halves of each modifier and plane metadata survive");
    Check(p.get(5) == a && d.phase == 1 && !d.layer, "unchanged split P010 is cached");
    d.changes = false;
    p.pins[0] = a;
    p.picture.DVDPic.iWidth = 1920;
    auto* b = p.get(5);
    Check(b && b != a && d.images == 4 && a->GetTextureY(), "resizing retains a pinned old picture");
    p.pins = {};
    Check(p.get(5) == b && d.images == 2, "release after the last pin");
    ++d.descriptor.layers[1].pitch[0];
    Check(p.get(5) && d.layer == 2 && d.image[1].pitch == 4097, "new pitch reimports");
    p.pool.ReleaseAll();
    Check(!d.images && !d.textures && p.get(5) && d.phase == 1, "fresh import after flush");
  }
  {
    Pool p;
    d.noSecond = true;
    Check(p.get(2) && d.images == 2, "a second export is never required");
    d.badExport = true;
    const auto before = d.waits;
    Check(!p.get(3) && d.waits == before && !d.layer, "no wait on a failed export");
  }
  {
    Pool p;
    d.setup(VA_FOURCC_P010, true);
    d.badInode = true;
    Check(!p.get(3) && !d.layer, "failed inode lookup closes the other descriptor");
    d.badInode = false;
    d.descriptor.layers[1].object_index[0] = 2;
    Check(!p.get(3) && !d.images && !d.textures, "invalid object cannot leave a partial texture");
    d.descriptor.layers[1].object_index[0] = 1;
    d.failSync = 17;
    Check(!p.get(3) && !d.layer && !d.images, "failed wait on a miss leaves no cache entry");
    d.failSync = 0;
    d.badLayer = 1;
    Check(!p.get(3) && d.layer == 1 && !d.images && !d.textures, "first image failure releases both descriptors");
    d.badLayer = 2;
    Check(!p.get(3) && d.layer == 2 && !d.images && !d.textures, "second image failure releases the first");
    d.badLayer = 0;
    Check(p.get(3) && d.layer == 2 && d.images == 2, "import recovers after failed attempts");
  }
  {
    Pool p;
    d.modifiers = false;
    d.descriptor.objects[0].drm_format_modifier = TILED;
    Check(!p.get(7) && !d.images, "nonlinear layout needs modifier support");
    d.descriptor.objects[0].drm_format_modifier = DRM_FORMAT_MOD_LINEAR;
    Check(p.get(7) && !d.image[0].modifier && !d.image[1].modifier, "linear layout without modifier support");
  }
  {
    Pool p;
    auto* pin = p.get(0);
    p.pins[0] = pin;
    bool good = true;
    for (unsigned i = 1; i <= CVaapiTexturePool::MAX_ENTRIES; ++i)
      good &= p.get(i) != nullptr;
    Check(good && d.textures == CVaapiTexturePool::MAX_ENTRIES * 2 &&
              p.get(0) == pin && d.layer == 0,
          "bounded cache honors a pinned picture");
    d.setup(VA_FOURCC_Y210);
    auto* packed = p.get(42);
    Check(packed && packed->GetTextureY() && !packed->GetTextureVU(),
          "a recycled packed slot has no stale chroma texture");
    Check(d.layer == 1 && d.image[0].format == DRM_FORMAT_ABGR16161616 &&
              d.image[0].width == 960 && d.image[0].height == 1079,
          "packed 4:2:2 import preserves its layout");
  }
  {
    Pool p;
    CVaapi2Texture direct;
    direct.Init(p.interop);
    d.begin(0);
    const auto before = d.waits;
    Check(direct.Import(&p.picture) && d.phase == 1 && d.closed() && d.waits == before + 1 &&
              direct.Import(&p.picture) && d.phase == 1,
          "direct import retains its original ownership and idempotence");
    direct.Reset();
    Check(!direct.GetTextureY() && !direct.GetTextureVU() && !d.images && !d.textures,
          "reset clears both texture names");
  }
  {
    Pool p;
    auto* old = p.get(0);
    auto* kept = p.get(1);
    p.picture.DVDPic.iHeight += 1;
    d.badLayer = 2;
    Check(old && kept && !p.get(0) && d.images == 4, "failed resize leaves the old entry for retirement");
    d.badLayer = 0;
    p.picture.DVDPic.iHeight -= 1;
    Check(p.get(1) == kept && !d.layer && d.images == 2, "a hit after a failed resize retires the old entry");
  }
  {
    Pool p;
    std::array<CVaapiTexture*, CVaapiTexturePool::MAX_ENTRIES> pins{};
    for (unsigned i = 0; i < pins.size(); ++i)
      pins[i] = p.get(i);
    d.begin(40);
    p.picture.procPic.videoSurface = 40;
    auto* extra = p.pool.Get(&p.picture, pins);
    Check(extra && d.closed() && d.images == (pins.size() + 1) * 2,
          "an overfull cache preserves every pin");
    Check(p.get(40) == extra && !d.layer && d.images == pins.size() * 2,
          "a hit retires overflow after the pins go away");
  }
  {
    // The next episode, over the same renderer, in 17 surfaces of its own: nothing is left of the 17 before.
    Pool p;
    for (unsigned i = 0; i < 17; ++i)
      p.get(i);
    p.pins[0] = p.get(16);
    p.picture.surfaces = 2;
    auto* next = p.get(40);
    Check(next && next != p.pins[0] && d.images == 4 && p.pins[0]->GetTextureY(),
          "another video drops the textures of the one before, but for the picture shown");
    p.pins[0] = next;
    Check(p.get(40) == next && !d.layer && d.images == 2, "and that one too once the new one is shown");
    for (unsigned i = 41; i < 57; ++i)
      p.get(i);
    bool good = d.images == 34;
    for (unsigned i = 40; i < 57; ++i)
      good &= p.get(i) && !d.layer;
    Check(good && d.images == 34, "its own surfaces are imported once");
  }
  std::printf("VA pool: %u checks, %u failed\n", checks, errors);
  return errors ? 1 : 0;
}
