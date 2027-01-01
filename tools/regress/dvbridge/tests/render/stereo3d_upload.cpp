// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Stereo views uploaded from the decoder's planes. The ordinary path primes the
// textures, receives a request for the full picture during pause, and handles a
// rejected right eye on the very frame of the rejection. See stereo3d_test.c.

#include "system_gl.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace
{
int uploads = 0;
int reject = 0;

// Move a single transfer one texel beyond its destination, in this translation
// unit only. The error comes from the GL implementation.
void Transfer(GLenum target,
              GLint level,
              GLint x,
              GLint y,
              GLsizei w,
              GLsizei h,
              GLenum format,
              GLenum type,
              const void* pixels)
{
  if (++uploads == reject)
    ++x;
  glTexSubImage2D(target, level, x, y, w, h, format, type, pixels);
}
} // namespace

#define glTexSubImage2D Transfer
#include "cores/VideoPlayer/VideoRenderers/StereoEyeUploadGLES.h"
#undef glTexSubImage2D

namespace H = KODI::HALVES;
namespace S = KODI::UTILS::STEREO3D;

namespace
{
constexpr int WIDTH = 3840;
constexpr int HEIGHT = 2160;
using Draw = int (*)(void*, const dvbridge_gl_plane*, int, float*);

std::array<GLint, 7> Unpack()
{
  constexpr GLenum keys[] = {GL_TEXTURE_BINDING_2D, GL_UNPACK_ALIGNMENT, GL_UNPACK_ROW_LENGTH,
                             GL_UNPACK_SKIP_PIXELS, GL_UNPACK_SKIP_ROWS, GL_ACTIVE_TEXTURE,
                             GL_PIXEL_UNPACK_BUFFER_BINDING};
  std::array<GLint, 7> values{};
  for (size_t i = 0; i < values.size(); ++i)
    glGetIntegerv(keys[i], &values[i]);
  return values;
}

struct Parts
{
  dvbridge_gl_part parts[2]{};
  ~Parts()
  {
    for (auto& part : parts)
      dvbridge_gl_part_free(&part);
  }
};
} // namespace

#define VERIFY(test) \
  do \
  { \
    if (!(test)) \
    { \
      std::fprintf(stderr, "stereo upload check failed at %d: %s\n", __LINE__, #test); \
      return 0; \
    } \
  } while (0)

extern "C" int StereoUploads(void* gl,
                             Draw draw,
                             const uint16_t* left,
                             const uint16_t* right,
                             const dvbridge_gl_plane separate[2][3],
                             const dvbridge_gl_plane full[3])
{
  const S::Rect from{0, 0, WIDTH, HEIGHT}, to{0, 0, WIDTH / 2, HEIGHT};
  const auto fits = [&](RenderStereoMode mode, float fps, float hz, S::Rect source)
  {
    return H::WholeEyeAt48(mode, RenderStereoView::LEFT, fps, hz, WIDTH / 2, HEIGHT, source, to);
  };
  VERIFY(fits(RenderStereoMode::SPLIT_VERTICAL, 48, 48, from));
  VERIFY(fits(RenderStereoMode::SPLIT_VERTICAL, 47.952f, 47.952f, from));
  VERIFY(!fits(RenderStereoMode::SPLIT_HORIZONTAL, 48, 48, from));
  VERIFY(!fits(RenderStereoMode::SPLIT_VERTICAL, 24, 48, from));
  VERIFY(!fits(RenderStereoMode::SPLIT_VERTICAL, 48, 60, from));
  VERIFY(!fits(RenderStereoMode::SPLIT_VERTICAL, 48, 48, {0, 2, WIDTH, HEIGHT}));

  VideoHalves pair;
  pair.profile20 = true;
  pair.width = WIDTH;
  pair.height = HEIGHT;
  std::vector<uint16_t> storage[2][3];
  for (int e = 0; e < 2; ++e)
  {
    const uint16_t* data = e ? right : left;
    for (int p = 0; p < 3; ++p)
    {
      const int w = p ? WIDTH / 2 : WIDTH;
      const int h = p ? HEIGHT / 2 : HEIGHT;
      const int stride = w + 1 + 5 * p + 3 * e;
      auto& plane = storage[e][p];
      plane.assign(static_cast<size_t>(stride) * h, 0xffff);
      for (int y = 0; y < h; ++y)
        std::memcpy(plane.data() + y * stride, data + y * w, w * sizeof(uint16_t));
      data += w * h;
      pair.plane[e][p] = reinterpret_cast<const uint8_t*>(plane.data());
      pair.stride[e][p] = stride * 2;
    }
  }

  Parts owner;
  auto& parts = owner.parts;
  H::CEyeUpload upload;
  H::EyePlanes eyes;
  const auto ordinary = [&](unsigned int serial)
  {
    upload.Forget();
    H::CUnpackState unpack;
    if (!unpack.Begin(true))
      return false;
    for (int p = 0; p < 3; ++p)
      H::UploadPlane(GL_TEXTURE_2D, full[p].texture, GL_UNPACK_ROW_LENGTH, GL_RED, 2, pair, p,
                     full[p].width, full[p].height);
    if (glGetError() != GL_NO_ERROR)
      return false;
    for (int e = 0; e < 2; ++e)
      if (!dvbridge_gl_part_copy_of(&parts[e], serial, DVBRIDGE_YUV420P10, WIDTH * 2, HEIGHT,
                                    full, e * WIDTH, 0, WIDTH, HEIGHT, eyes.view[e]))
        return false;
    return true;
  };
  const auto prepare = [&](unsigned int serial, uintptr_t epoch, unsigned int video)
  {
    uploads = 0;
    return upload.Prepare(parts, pair, serial, epoch, video, eyes);
  };
  const auto matches = [&](int swapped)
  {
    std::vector<float> want(static_cast<size_t>(WIDTH / 2) * HEIGHT * 4), got(want.size());
    for (int e = 0; e < 2; ++e)
      if (!draw(gl, separate[e ^ swapped], e, want.data()) ||
          !draw(gl, eyes.view[e], e, got.data()) ||
          std::memcmp(want.data(), got.data(), want.size() * sizeof(float)))
        return false;
    return true;
  };

  VERIFY(!prepare(1, 1, 1) && uploads == 0);
  VERIFY(ordinary(1));
  pair.profile20 = false;
  VERIFY(!prepare(2, 1, 1) && uploads == 0);
  pair.profile20 = true;
  ++pair.stride[1][2];
  VERIFY(!prepare(2, 1, 1) && uploads == 0);
  --pair.stride[1][2];
  GLuint pbo = 0;
  glGenBuffers(1, &pbo);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
  VERIFY(!prepare(2, 1, 1) && uploads == 0 && !upload.Failed());
  auto unpack = Unpack();
  VERIFY(ordinary(2) && unpack == Unpack());
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
  glDeleteBuffers(1, &pbo);

  const auto transfer = [&](unsigned int serial)
  {
    glBindTexture(GL_TEXTURE_2D, full[1].texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 8);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 11);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 7);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 3);
    const auto before = Unpack();
    const bool ready = prepare(serial, 1, 1);
    const bool restored = before == Unpack() && glGetError() == GL_NO_ERROR;
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glBindTexture(GL_TEXTURE_2D, 0);
    return restored && uploads == 6 && ready == !reject;
  };
  VERIFY(transfer(2) && matches(0));
  VERIFY(upload.Transfers() == 1);
  VERIFY(prepare(2, 1, 1) && uploads == 0 && matches(0));
  VERIFY(upload.Transfers() == 1);
  // A different texture cannot be trusted just because the serial is the same.
  std::swap(parts[0].textures[0], parts[1].textures[0]);
  VERIFY(!prepare(2, 1, 1) && uploads == 0);
  std::swap(parts[0].textures[0], parts[1].textures[0]);
  VERIFY(prepare(2, 2, 1) && uploads == 6);
  VERIFY(upload.Transfers() == 2);
  // A full-picture consumer starts during pause, then leaves at the next frame.
  VERIFY(ordinary(2) && matches(0));
  VERIFY(prepare(3, 1, 1) && uploads == 6 && matches(0));
  VERIFY(upload.Transfers() == 3);

  // A different frame. Even after five successful uploads, neither eye may
  // escape. The normal path must now reconstruct the two current views.
  std::swap(pair.plane[0], pair.plane[1]);
  std::swap(pair.stride[0], pair.stride[1]);
  reject = 6;
  VERIFY(transfer(4) && upload.Failed() && upload.Retried(4) && !upload.Retried(3));
  VERIFY(upload.Transfers() == 3);
  VERIFY(!parts[0].picture && !parts[1].picture);
  reject = 0;
  for (const auto& view : eyes.view)
    for (const auto& p : view)
      VERIFY(!p.texture);
  VERIFY(ordinary(4) && matches(1));
  VERIFY(!prepare(5, 1, 1) && uploads == 0);
  VERIFY(!prepare(6, 1, 2) && uploads == 0 && !upload.Failed());
  VERIFY(upload.Transfers() == 0);
  VERIFY(ordinary(6) && prepare(7, 1, 2) && uploads == 6 && matches(1));
  VERIFY(upload.Transfers() == 1);
  upload.Reject(7);
  VERIFY(!prepare(7, 1, 2) && uploads == 0 && upload.Retried(7));
  // A failed draw may return before checking GL. Leave a recoverable error
  // pending and verify the normal upload uses the complete pair anyway.
  const auto state = Unpack();
  glPixelStorei(GL_UNPACK_ROW_LENGTH, -1);
  VERIFY(ordinary(7) && glGetError() == GL_NO_ERROR && state == Unpack() && matches(1));
  return 1;
}
