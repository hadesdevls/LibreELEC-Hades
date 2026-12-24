// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// A photo with the ICC profile of a wider gamut converted to sRGB, by the code of CFFmpegImage (photoicc_gen.py takes
// it from the tree) with lcms2 and FFmpeg's frames: against the arithmetic of the two colour spaces written out here,
// and what has to come out as it went in. Its profiles are made here with lcms2.

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include <lcms2.h>

extern "C"
{
#include <libavutil/frame.h>
#include <libavutil/imgutils.h>
}

constexpr int LOGDEBUG = 0;
struct CLog
{
  template<class... A>
  static void Log(A&&...)
  {
  }
};

namespace
{
#include "photoicc.inc"

int checks = 0, failed = 0;
void Check(bool ok, const char* what)
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::printf("FAIL: %s\n", what);
  }
}

using Bytes = std::vector<uint8_t>;
constexpr cmsCIExyY D65{0.3127, 0.3290, 1.0};
constexpr cmsCIExyYTRIPLE P3{{0.680, 0.320, 1.0}, {0.265, 0.690, 1.0}, {0.150, 0.060, 1.0}};

Bytes Save(cmsHPROFILE profile)
{
  cmsUInt32Number size{0};
  cmsSaveProfileToMem(profile, nullptr, &size);
  Bytes out(size);
  cmsSaveProfileToMem(profile, out.data(), &size);
  cmsCloseProfile(profile);
  return out;
}
Bytes DisplayP3()
{
  const double srgb[5]{2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045};
  cmsToneCurve* curve{cmsBuildParametricToneCurve(nullptr, 4, srgb)};
  cmsToneCurve* curves[3]{curve, curve, curve};
  const Bytes out{Save(cmsCreateRGBProfile(&D65, &P3, curves))};
  cmsFreeToneCurve(curve);
  return out;
}
// sRGB as many cameras write it: a table of its curve, here up to 0.6 codes of 8 bits away
Bytes TableOfSrgb()
{
  std::vector<cmsUInt16Number> table(1024);
  for (size_t i = 0; i < table.size(); ++i)
  {
    const double v{std::min(1.0, i / 1023.0 + 0.6 / 255)};
    table[i] = static_cast<cmsUInt16Number>(
        65535 * (v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4)) + 0.5);
  }
  constexpr cmsCIExyYTRIPLE BT709{{0.640, 0.330, 1.0}, {0.300, 0.600, 1.0}, {0.150, 0.060, 1.0}};
  cmsToneCurve* curve{cmsBuildTabulatedToneCurve16(nullptr, table.size(), table.data())};
  cmsToneCurve* curves[3]{curve, curve, curve};
  const Bytes out{Save(cmsCreateRGBProfile(&D65, &BT709, curves))};
  cmsFreeToneCurve(curve);
  return out;
}
Bytes Gray()
{
  cmsToneCurve* curve{cmsBuildGamma(nullptr, 1.8)};
  const Bytes out{Save(cmsCreateGrayProfile(&D65, curve))};
  cmsFreeToneCurve(curve);
  return out;
}

using Frame = std::unique_ptr<AVFrame, void (*)(AVFrame*)>;
Frame With(const Bytes& icc, AVColorTransferCharacteristic transfer = AVCOL_TRC_UNSPECIFIED)
{
  Frame frame{av_frame_alloc(), [](AVFrame* f) { av_frame_free(&f); }};
  frame->color_trc = transfer;
  if (!icc.empty())
    std::memcpy(av_frame_new_side_data(frame.get(), AV_FRAME_DATA_ICC_PROFILE, icc.size())->data, icc.data(),
                icc.size());
  return frame;
}

// The arithmetic of the two colour spaces (IEC 61966-2-1, SMPTE EG 432-1), both of a white of D65
double Linear(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double Coded(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
std::array<double, 3> P3ToSrgb(const uint8_t* bgra)
{
  static constexpr double M[3][3]{{1.2249401763, -0.2249401763, 0.0},
                                  {-0.0420569547, 1.0420569547, 0.0},
                                  {-0.0196375546, -0.0786360456, 1.0982736001}};
  const double in[3]{Linear(bgra[2] / 255.0), Linear(bgra[1] / 255.0), Linear(bgra[0] / 255.0)};
  std::array<double, 3> out{};
  for (int c = 0; c < 3; ++c)
    out[2 - c] = 255 * Coded(std::min(1.0, std::max(0.0, M[c][0] * in[0] + M[c][1] * in[1] + M[c][2] * in[2])));
  return out; // B, G, R
}

constexpr unsigned int WIDTH = 64, HEIGHT = 48, STRIDE = WIDTH * 4 + 32;
// Colours all over the cube, an alpha of its own for each, and a padding that is nobody's to write
Bytes Picture()
{
  Bytes picture(STRIDE * HEIGHT, 0xA5);
  uint32_t state{1};
  for (unsigned int y = 0; y < HEIGHT; ++y)
    for (unsigned int x = 0; x < WIDTH * 4; ++x)
    {
      state = state * 1664525 + 1013904223;
      picture[y * STRIDE + x] = static_cast<uint8_t>(state >> 24);
    }
  return picture;
}
Bytes Converted(const AVFrame* frame)
{
  Bytes picture{Picture()};
  ConvertToSRGB(frame, picture.data(), WIDTH, HEIGHT, STRIDE);
  return picture;
}
} // namespace

int main(int argc, char**)
{
  const Bytes before{Picture()};
  const Bytes p3{DisplayP3()};
  const Frame photo{With(p3)};

  const Bytes after{Converted(photo.get())};
  double worst{0};
  bool alpha{true}, padding{true};
  for (unsigned int y = 0; y < HEIGHT; ++y)
  {
    for (unsigned int x = 0; x < WIDTH; ++x)
    {
      const size_t at{y * STRIDE + x * 4};
      const std::array<double, 3> want{P3ToSrgb(&before[at])};
      for (int c = 0; c < 3; ++c)
        worst = std::max(worst, std::abs(after[at + c] - want[c]));
      alpha = alpha && after[at + 3] == before[at + 3];
    }
    padding = padding && std::memcmp(&after[y * STRIDE + WIDTH * 4], &before[y * STRIDE + WIDTH * 4], 32) == 0;
  }
  std::printf("a Display P3 photo: %.2f codes of 8 bits from the arithmetic at most\n", worst);
  Check(worst < 2.0, "a Display P3 photo has the colours of sRGB that look the same");
  Check(alpha, "its alpha stays");
  Check(padding, "nothing is written beside its rows");
  uint8_t pixel[4]{100, 100, 200, 255};
  ConvertToSRGB(photo.get(), pixel, 1, 1, 4);
  Check(std::abs(pixel[0] - 97) <= 1 && std::abs(pixel[1] - 93) <= 1 && std::abs(pixel[2] - 215) <= 1,
        "P3 (200, 100, 100) is sRGB (215, 93, 97)");

  // What has no other colours to be given
  Check(Converted(With({}).get()) == before, "a photo without a profile is not touched");
  Check(Converted(With(Save(cmsCreate_sRGBProfile())).get()) == before, "one of sRGB is not touched");
  Check(Converted(With(TableOfSrgb()).get()) == before, "nor one of an sRGB that a table rounds");
  Check(Converted(With(Gray()).get()) == before, "one with a profile of gray is not touched");
  Check(Converted(With(Bytes(p3.begin(), p3.begin() + 200)).get()) == before, "a profile cut short is not followed");
  Check(Converted(With(Bytes(5000, 0x5A)).get()) == before, "nor one that is none");
  Bytes huge{p3};
  huge.resize(5 * 1024 * 1024);
  huge[0] = huge.size() >> 24, huge[1] = huge.size() >> 16, huge[2] = huge.size() >> 8, huge[3] = 0;
  Check(Converted(With(huge).get()) == before, "nor one of megabytes");
  Check(Converted(With(p3, AVCOL_TRC_SMPTE2084).get()) == before, "a picture of PQ keeps its values");
  Check(Converted(With(p3, AVCOL_TRC_ARIB_STD_B67).get()) == before, "and one of HLG");

  // The tiles of a photo are put together on a canvas
  photo->width = photo->height = 16;
  photo->format = AV_PIX_FMT_YUV420P;
  AVFrame* canvas{AllocCanvas(photo.get(), 32, 32)};
  const AVFrameSideData* kept{canvas ? av_frame_get_side_data(canvas, AV_FRAME_DATA_ICC_PROFILE) : nullptr};
  Check(kept && kept->size == p3.size() && std::memcmp(kept->data, p3.data(), p3.size()) == 0,
        "the canvas of a photo in tiles has their profile");
  av_frame_free(&canvas);

  // Kodi loads pictures from several jobs at once
  std::array<bool, 8> same{};
  {
    std::vector<std::jthread> loads;
    for (bool& s : same)
      loads.emplace_back(
          [&s, &after, &p3]
          {
            s = true;
            for (int i = 0; i < 20; ++i)
              s = Converted(With(p3).get()) == after && s;
          });
  }
  bool all{true};
  for (const bool s : same)
    all = all && s;
  Check(all, "eight photos at once come out as one alone");

  if (argc > 1)
  {
    Bytes big(3840 * 2160 * 4, 90);
    for (size_t i = 0; i < big.size(); ++i)
      big[i] = static_cast<uint8_t>(i * 7 + i / 977);
    const auto start{std::chrono::steady_clock::now()};
    ConvertToSRGB(photo.get(), big.data(), 3840, 2160, 3840 * 4);
    std::printf("a photo of 3840x2160: %.1f ms\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    const Frame srgb{With(Save(cmsCreate_sRGBProfile()))};
    const auto parse{std::chrono::steady_clock::now()};
    ConvertToSRGB(srgb.get(), big.data(), 3840, 2160, 3840 * 4);
    std::printf("one of sRGB: %.3f ms\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - parse).count());
  }

  if (failed == 0)
    std::printf("ALL PASSED: %d of %d\n", checks, checks);
  else
    std::printf("FAILED: %d of %d\n", failed, checks);
  return failed != 0;
}
