// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#include <cstdint>
#include <cstring>
#include <vector>

namespace SurfaceCopyTest
{
constexpr unsigned int VA_FOURCC_NV12 = 1;
struct VAImage
{
  struct
  {
    unsigned int fourcc;
  } format;
  unsigned int num_planes;
  uint16_t width, height;
  unsigned int pitches[2], offsets[2], data_size;
};

struct AVFrame
{
  int width, height;
  uint8_t* data[2];
  int linesize[2];
};

struct DllLibSSE4
{
  int calls = 0;
  void copy_frame(void* src, void* dst, void*, unsigned int width, unsigned int rows,
                  unsigned int pitch)
  {
    ++calls;
    for (unsigned int i = 0; i < rows; ++i)
      std::memcpy(static_cast<uint8_t*>(dst) + i * pitch,
                  static_cast<uint8_t*>(src) + i * pitch, width);
  }
};

#include "vaapi_copy.inc"
#undef CACHED_BUFFER_SIZE

void CheckCopy()
{
  // Odd visible size inside a padded surface. Fill inactive pixels differently.
  for (unsigned int pitch : {64U, 65U, 128U, 4096U, 4160U})
  {
    for (unsigned int start : {0U, 1U})
    {
      for (bool fast : {false, true})
      {
        const unsigned int stride = pitch == 128 ? 64 : pitch;
        std::vector<uint8_t> pixels(10 * pitch + start);
        std::vector<uint8_t> frame(8 * stride, 0x88);
        for (unsigned int i = 0; i < pixels.size(); ++i)
          pixels[i] = i % 127;
        VAImage image{{VA_FOURCC_NV12}, 2, 64, 6, {pitch, pitch}, {start, start + 6 * pitch},
                      static_cast<unsigned int>(pixels.size())};
        AVFrame dst{63, 5, {frame.data(), frame.data() + 5 * stride}, {int(stride), int(stride)}};
        DllLibSSE4 copier;
        alignas(64) uint8_t cache[4096];
        Need(CopySurface(image, pixels.data(), dst, copier, fast ? cache : nullptr),
             "a valid padded NV12 surface copies");
        const bool streaming = fast && !start && (pitch == 64 || pitch == 4096);
        Need(copier.calls == (streaming ? 2 : 0), "streaming needs matching, aligned pitches and a cache");
        bool same = true;
        for (int y = 0; y < 8; ++y)
        {
          const unsigned int bytes = y < 5 ? 63 : 64;
          const unsigned int row = y < 5 ? y : y + 1;
          same &= !std::memcmp(&pixels[start + row * pitch], &frame[y * stride], bytes);
          if (!streaming && stride > bytes)
            same &= frame[y * stride + bytes] == 0x88;
        }
        Need(same, "all luma and chroma samples reach the correct rows");
        image.data_size = image.offsets[1] + 2 * pitch + 64;
        Need(CopySurface(image, pixels.data(), dst, copier, nullptr), "no padding after the final pair");
        --image.data_size;
        Need(!CopySurface(image, pixels.data(), dst, copier, nullptr), "incomplete chroma row");
        image.pitches[0] = 0;
        Need(!CopySurface(image, pixels.data(), dst, copier, nullptr), "missing luma pitch");
      }
    }
  }
}
} // namespace SurfaceCopyTest
