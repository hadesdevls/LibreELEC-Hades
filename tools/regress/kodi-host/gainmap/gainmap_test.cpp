// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// TEST ONLY: Kodi's xbmc/pictures/HdrGainMap.cpp (a JPEG photo with a gain map shown in HDR) on the host, with the
// libultrahdr of its package and the FFmpeg of the bridge.
//   bytes   JPEGs with a gain map made here by libultrahdr's encoder from a picture of known light (an HDR picture of
//           BT.2100 PQ and its SDR picture, whose primaries are BT.709 or Display P3), decoded by DecodeToPq(): its
//           codes against a reference written here apart (the linear light libultrahdr gives, its primaries
//           converted to BT.2020 by matrices made another way and checked against ITU-R BT.2087, SDR white at 203
//           cd/m2, PQ in double precision, BT.2020 non-constant luminance, limited range at 16 bits), to 1 code; the
//           light levels (MaxCLL, MaxFALL); the white patches of 203 and 1000 cd/m2 against the light the picture
//           was made with; and HDRSTILL::Make() taking the picture, with MaxCLL in its file
//   scan    ScanJpeg() on segments written here: the XMP of the gain map and the APP2 of ISO 21496-1 found, other
//           XMP and ICC not taken for it, EXIF orientation in both byte orders, every head of a file (never a byte
//           past it), and files spoilt at random (address sanitizer)
//   policy  SignalOf(): PQ for a JPEG with a gain map, to a display of HDR10, with the decoder; NONE otherwise
//   refuse  a JPEG without a gain map, a JPEG with a gain map cut in half, bytes that are no JPEG, nothing: no picture
//   headroom  (with the argument headroom) the photo of BT.709 made for displays of 600, 203 and 10000 cd/m2
//           (DecodeToPq() with their headroom, GAINMAPMATH::Headroom()): its codes against libultrahdr's own decode
//           for that display's boost, to 1 code; the weight said against GAINMAPMATH::Weight() of the file's two
//           headrooms; the whites of 203 and 1000 cd/m2 where the formula of ISO 21496-1 puts them at that weight
// Prints FAIL: lines; the last line is GAINMAP-TEST ALL PASSED or GAINMAP-TEST <n> FAILED (GAINMAP-HEADROOM with the
// argument headroom).
// usage: gainmap_test [headroom] (tools/regress/kodi-host: the stage gainmap builds it)
#include "pictures/GainMapMath.h"
#include "pictures/HdrGainMap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <jpeglib.h>
#include <ultrahdr_api.h>

extern "C"
{
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/pixfmt.h>
}

using namespace KODI::PICTURES;

namespace
{
int g_failed = 0;

void Check(bool ok, const std::string& what)
{
  if (!ok)
  {
    ++g_failed;
    printf("FAIL: %s\n", what.c_str());
  }
}

// ------------------------------------------------------------------------------------- the reference, apart
using M3 = double[3][3];

double Det(const M3 m)
{
  return m[0][0] * m[1][1] * m[2][2] + m[0][1] * m[1][2] * m[2][0] + m[0][2] * m[1][0] * m[2][1] -
         m[0][2] * m[1][1] * m[2][0] - m[0][1] * m[1][0] * m[2][2] - m[0][0] * m[1][2] * m[2][1];
}

// RGB to XYZ by Cramer's rule: the white's XYZ as a sum of the primaries' xyz, each column scaled
void NormalizedPrimaryMatrix(const double xy[4][2], M3 out)
{
  M3 p;
  for (int c = 0; c < 3; ++c)
  {
    p[0][c] = xy[c][0];
    p[1][c] = xy[c][1];
    p[2][c] = 1 - xy[c][0] - xy[c][1];
  }
  const double w[3] = {xy[3][0] / xy[3][1], 1.0, (1 - xy[3][0] - xy[3][1]) / xy[3][1]};
  const double d = Det(p);
  for (int c = 0; c < 3; ++c)
  {
    M3 q;
    std::memcpy(q, p, sizeof(q));
    for (int r = 0; r < 3; ++r)
      q[r][c] = w[r];
    const double s = Det(q) / d;
    for (int r = 0; r < 3; ++r)
      out[r][c] = p[r][c] * s;
  }
}

void Invert(const M3 m, M3 out)
{
  const double d = Det(m);
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
    {
      double minor[2][2];
      int mr = 0;
      for (int i = 0; i < 3; ++i)
      {
        if (i == c)
          continue;
        int mc = 0;
        for (int j = 0; j < 3; ++j)
          if (j != r)
            minor[mr][mc++] = m[i][j];
        ++mr;
      }
      out[r][c] = ((r + c) % 2 ? -1 : 1) * (minor[0][0] * minor[1][1] - minor[0][1] * minor[1][0]) / d;
    }
}

const double XY_709[4][2] = {{0.64, 0.33}, {0.30, 0.60}, {0.15, 0.06}, {0.3127, 0.3290}};
const double XY_P3[4][2] = {{0.680, 0.320}, {0.265, 0.690}, {0.150, 0.060}, {0.3127, 0.3290}};
const double XY_2020[4][2] = {{0.708, 0.292}, {0.170, 0.797}, {0.131, 0.046}, {0.3127, 0.3290}};

void ToBt2020(const double xy[4][2], M3 out)
{
  M3 a, b, bi;
  NormalizedPrimaryMatrix(xy, a);
  NormalizedPrimaryMatrix(XY_2020, b);
  Invert(b, bi);
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
      out[r][c] = bi[r][0] * a[0][c] + bi[r][1] * a[1][c] + bi[r][2] * a[2][c];
}

double Pq(double l) // of [0, 1] of 10000 cd/m2
{
  const double m1 = 0.1593017578125, m2 = 78.84375, c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
  const double p = std::pow(std::clamp(l, 0.0, 1.0), m1);
  return std::pow((c1 + c2 * p) / (1 + c3 * p), m2);
}

double PqToNits(double e)
{
  const double m1 = 0.1593017578125, m2 = 78.84375, c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
  const double p = std::pow(std::clamp(e, 0.0, 1.0), 1 / m2);
  return 10000 * std::pow(std::max(p - c1, 0.0) / (c2 - c3 * p), 1 / m1);
}

double Half(uint16_t h)
{
  const int e = (h >> 10) & 31, m = h & 1023;
  double v = e == 0 ? std::ldexp(m, -24) : e == 31 ? 0 : std::ldexp(1024 + m, e - 25);
  return (h & 0x8000) ? -v : v;
}

// ------------------------------------------------------------------------------------- the pictures made here
constexpr int W = 192, H = 128;

// the light of the HDR picture, cd/m2, linear BT.2020: rows 0-63 a grey ramp from 0 to 1000; rows 64-127 patches of
// 32 columns: white 203, white 1000, red, green, blue and yellow of BT.709 at 200, 200, 60 and 300
void Light(int x, int y, double rgb[3])
{
  if (y < 64)
  {
    const double v = 1000.0 * x / (W - 1);
    rgb[0] = rgb[1] = rgb[2] = v;
    return;
  }
  static const double colours[6][4] = {{1, 1, 1, 203}, {1, 1, 1, 1000}, {1, 0, 0, 200},
                                       {0, 1, 0, 200}, {0, 0, 1, 60},   {1, 1, 0, 300}};
  const double* c = colours[std::min(x / 32, 5)];
  M3 m;
  ToBt2020(XY_709, m);
  // the colour of BT.709 at that luminance (Y of BT.709: 0.2126, 0.7152, 0.0722)
  const double y709 = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
  const double k = c[3] / y709;
  for (int i = 0; i < 3; ++i)
    rgb[i] = k * (m[i][0] * c[0] + m[i][1] * c[1] + m[i][2] * c[2]);
}

std::vector<uint8_t> MakeUltraHdr(uhdr_color_gamut_t sdrGamut)
{
  std::vector<uint32_t> hdr(W * H);
  std::vector<uint8_t> sdr(W * H * 4);
  M3 to2020, from2020;
  ToBt2020(sdrGamut == UHDR_CG_DISPLAY_P3 ? XY_P3 : XY_709, to2020);
  Invert(to2020, from2020);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
    {
      double l[3];
      Light(x, y, l);
      uint32_t p = 3u << 30;
      for (int i = 0; i < 3; ++i)
        p |= static_cast<uint32_t>(std::lround(Pq(l[i] / 10000) * 1023)) << (10 * i);
      hdr[y * W + x] = p;
      // the SDR picture: the light over 203 cd/m2, in its own primaries, clipped, sRGB
      for (int i = 0; i < 3; ++i)
      {
        double s = (from2020[i][0] * l[0] + from2020[i][1] * l[1] + from2020[i][2] * l[2]) / 203.0;
        s = std::clamp(s, 0.0, 1.0);
        s = s <= 0.0031308 ? 12.92 * s : 1.055 * std::pow(s, 1 / 2.4) - 0.055;
        sdr[(y * W + x) * 4 + i] = static_cast<uint8_t>(std::lround(s * 255));
      }
      sdr[(y * W + x) * 4 + 3] = 255;
    }
  uhdr_codec_private_t* enc = uhdr_create_encoder();
  uhdr_raw_image_t h{};
  h.fmt = UHDR_IMG_FMT_32bppRGBA1010102;
  h.cg = UHDR_CG_BT_2100;
  h.ct = UHDR_CT_PQ;
  h.range = UHDR_CR_FULL_RANGE;
  h.w = W;
  h.h = H;
  h.planes[0] = hdr.data();
  h.stride[0] = W;
  uhdr_raw_image_t s{};
  s.fmt = UHDR_IMG_FMT_32bppRGBA8888;
  s.cg = sdrGamut;
  s.ct = UHDR_CT_SRGB;
  s.range = UHDR_CR_FULL_RANGE;
  s.w = W;
  s.h = H;
  s.planes[0] = sdr.data();
  s.stride[0] = W;
  std::vector<uint8_t> out;
  if (uhdr_enc_set_raw_image(enc, &h, UHDR_HDR_IMG).error_code == UHDR_CODEC_OK &&
      uhdr_enc_set_raw_image(enc, &s, UHDR_SDR_IMG).error_code == UHDR_CODEC_OK &&
      uhdr_enc_set_quality(enc, 95, UHDR_BASE_IMG).error_code == UHDR_CODEC_OK &&
      uhdr_enc_set_quality(enc, 95, UHDR_GAIN_MAP_IMG).error_code == UHDR_CODEC_OK)
  {
    const uhdr_error_info_t e = uhdr_encode(enc);
    if (e.error_code == UHDR_CODEC_OK)
    {
      const uhdr_compressed_image_t* c = uhdr_get_encoded_stream(enc);
      const auto* b = static_cast<const uint8_t*>(c->data);
      out.assign(b, b + c->data_sz);
    }
    else
      printf("encode: %s\n", e.has_detail ? e.detail : "error");
  }
  uhdr_release_encoder(enc);
  return out;
}

std::vector<uint8_t> MakePlainJpeg()
{
  jpeg_compress_struct c;
  jpeg_error_mgr e;
  c.err = jpeg_std_error(&e);
  jpeg_create_compress(&c);
  unsigned char* mem = nullptr;
  unsigned long size = 0;
  jpeg_mem_dest(&c, &mem, &size);
  c.image_width = 64;
  c.image_height = 64;
  c.input_components = 3;
  c.in_color_space = JCS_RGB;
  jpeg_set_defaults(&c);
  jpeg_start_compress(&c, TRUE);
  std::vector<uint8_t> row(64 * 3, 128);
  while (c.next_scanline < c.image_height)
  {
    JSAMPROW r = row.data();
    jpeg_write_scanlines(&c, &r, 1);
  }
  jpeg_finish_compress(&c);
  jpeg_destroy_compress(&c);
  std::vector<uint8_t> out(mem, mem + size);
  free(mem);
  return out;
}

// the metadata of a file's gain map, as libultrahdr reads them
bool FileGainMap(const std::vector<uint8_t>& file, uhdr_gainmap_metadata_t& out)
{
  uhdr_codec_private_t* dec = uhdr_create_decoder();
  uhdr_compressed_image_t in{};
  in.data = const_cast<uint8_t*>(file.data());
  in.data_sz = in.capacity = file.size();
  in.cg = UHDR_CG_UNSPECIFIED;
  in.ct = UHDR_CT_UNSPECIFIED;
  in.range = UHDR_CR_UNSPECIFIED;
  const uhdr_gainmap_metadata_t* m = nullptr;
  if (uhdr_dec_set_image(dec, &in).error_code == UHDR_CODEC_OK && uhdr_dec_probe(dec).error_code == UHDR_CODEC_OK)
    m = uhdr_dec_get_gainmap_metadata(dec);
  if (m)
    out = *m;
  uhdr_release_decoder(dec);
  return m != nullptr;
}

// libultrahdr's own linear light of a file (the reference's input) and its primaries; for a display of that boost
// where it is above 0
bool ReferenceLinear(const std::vector<uint8_t>& file,
                     std::vector<uint16_t>& halves,
                     uhdr_color_gamut_t& cg,
                     float boost = 0.0f)
{
  uhdr_codec_private_t* dec = uhdr_create_decoder();
  uhdr_compressed_image_t in{};
  in.data = const_cast<uint8_t*>(file.data());
  in.data_sz = in.capacity = file.size();
  in.cg = UHDR_CG_UNSPECIFIED;
  in.ct = UHDR_CT_UNSPECIFIED;
  in.range = UHDR_CR_UNSPECIFIED;
  bool ok = uhdr_dec_set_image(dec, &in).error_code == UHDR_CODEC_OK &&
            uhdr_dec_set_out_img_format(dec, UHDR_IMG_FMT_64bppRGBAHalfFloat).error_code == UHDR_CODEC_OK &&
            uhdr_dec_set_out_color_transfer(dec, UHDR_CT_LINEAR).error_code == UHDR_CODEC_OK &&
            (boost <= 0.0f || uhdr_dec_set_out_max_display_boost(dec, boost).error_code == UHDR_CODEC_OK) &&
            uhdr_decode(dec).error_code == UHDR_CODEC_OK;
  const uhdr_raw_image_t* r = ok ? uhdr_get_decoded_image(dec) : nullptr;
  ok = r && r->w == W && r->h == H;
  if (ok)
  {
    cg = r->cg;
    halves.resize(W * H * 4);
    for (int y = 0; y < H; ++y)
      std::memcpy(&halves[y * W * 4], static_cast<const uint16_t*>(r->planes[0]) + y * r->stride[0] * 4, W * 8);
  }
  uhdr_release_decoder(dec);
  return ok;
}

// the EBML element MAX_CLL (0x55BC) with that value, as HdrStill writes an unsigned integer
bool HasMaxCll(const std::vector<uint8_t>& mkv, unsigned value)
{
  for (size_t i = 0; i + 3 < mkv.size(); ++i)
    if (mkv[i] == 0x55 && mkv[i + 1] == 0xBC && (mkv[i + 2] & 0xF0) == 0x80)
    {
      const size_t n = mkv[i + 2] & 0x0F;
      if (i + 3 + n > mkv.size())
        return false;
      unsigned v = 0;
      for (size_t k = 0; k < n; ++k)
        v = (v << 8) | mkv[i + 3 + k];
      return v == value;
    }
  return false;
}

// the photo made for a display of that peak (cd/m2; 0: not known, the whole gain map)
void BytesCase(const char* name, uhdr_color_gamut_t sdrGamut, double peak = 0.0)
{
  const std::string n = name;
  const std::vector<uint8_t> file = MakeUltraHdr(sdrGamut);
  if (file.empty())
  {
    Check(false, n + ": libultrahdr made no file");
    return;
  }
  const HDRGAINMAP::JpegFacts facts = HDRGAINMAP::ScanJpeg(file.data(), file.size());
  Check(facts.jpeg && facts.complete && facts.gainMap && facts.orientation == 1,
        n + ": ScanJpeg does not see the gain map of a file of libultrahdr");
  std::string why;
  const double headroom = GAINMAPMATH::Headroom(peak);
  double weight = -1.0;
  std::unique_ptr<AVFrame, void (*)(AVFrame*)> f(
      HDRGAINMAP::DecodeToPq(file.data(), file.size(), headroom, why, &weight),
      [](AVFrame* p) { av_frame_free(&p); });
  if (!f)
  {
    Check(false, n + ": no picture: " + why);
    return;
  }
  // the weight: 1 for a display not known, else that of ISO 21496-1 between the file's two headrooms
  uhdr_gainmap_metadata_t gm{};
  const bool metadata = FileGainMap(file, gm);
  GAINMAPMATH::Params params;
  params.baseHeadroom = metadata ? std::log2(static_cast<double>(gm.hdr_capacity_min)) : 0.0;
  params.alternateHeadroom = metadata ? std::log2(static_cast<double>(gm.hdr_capacity_max)) : 0.0;
  const double wantWeight = std::isinf(headroom) ? 1.0 : GAINMAPMATH::Weight(params, headroom);
  printf("%s: the file's headrooms %.4f and %.4f; for a headroom of %.4f the weight %.6f (said %.6f)\n", name,
         params.baseHeadroom, params.alternateHeadroom, headroom, wantWeight, weight);
  Check(metadata && std::abs(weight - wantWeight) < 1e-4,
        n + ": the weight said is " + std::to_string(weight) + ", not " + std::to_string(wantWeight));
  Check(f->format == AV_PIX_FMT_YUV444P16 && f->width == W && f->height == H,
        n + ": not yuv444p16 of its size");
  Check(f->color_range == AVCOL_RANGE_MPEG, n + ": not limited range");
  Check(f->color_primaries == AVCOL_PRI_BT2020 && f->colorspace == AVCOL_SPC_BT2020_NCL,
        n + ": not BT.2020 non-constant luminance");
  Check(f->color_trc == AVCOL_TRC_SMPTE2084, n + ": not PQ");

  std::vector<uint16_t> halves;
  uhdr_color_gamut_t cg = UHDR_CG_UNSPECIFIED;
  const float boost =
      std::isinf(headroom) ? 0.0f : static_cast<float>(std::exp2(std::clamp(headroom, 0.0, 100.0)));
  if (!ReferenceLinear(file, halves, cg, boost))
  {
    Check(false, n + ": no linear light from libultrahdr");
    return;
  }
  M3 m = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  if (cg == UHDR_CG_BT_709)
    ToBt2020(XY_709, m);
  else if (cg == UHDR_CG_DISPLAY_P3)
    ToBt2020(XY_P3, m);
  else if (cg != UHDR_CG_BT_2100)
    Check(false, n + ": libultrahdr gave a gamut of " + std::to_string(cg));
  printf("%s: the rendition's primaries: %s\n", name,
         cg == UHDR_CG_BT_709 ? "BT.709" : cg == UHDR_CG_DISPLAY_P3 ? "Display P3" : "BT.2100");
  int bad[3] = {0, 0, 0}, worst[3] = {0, 0, 0};
  double maxLight = 0, sumLight = 0;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
    {
      const uint16_t* h = &halves[(y * W + x) * 4];
      double l[3], e[3];
      for (int i = 0; i < 3; ++i)
      {
        l[i] = std::clamp((m[i][0] * Half(h[0]) + m[i][1] * Half(h[1]) + m[i][2] * Half(h[2])) * 203.0 / 10000,
                          0.0, 1.0);
        e[i] = Pq(l[i]);
      }
      maxLight = std::max({maxLight, l[0], l[1], l[2]});
      sumLight += std::max({l[0], l[1], l[2]});
      const double yp = 0.2627 * e[0] + 0.6780 * e[1] + 0.0593 * e[2];
      const double want[3] = {4096 + 56064 * yp, 32768 + 57344 * (e[2] - yp) / 1.8814,
                              32768 + 57344 * (e[0] - yp) / 1.4746};
      for (int p = 0; p < 3; ++p)
      {
        const int got = reinterpret_cast<const uint16_t*>(f->data[p] + y * f->linesize[p])[x];
        const int d = std::abs(got - static_cast<int>(std::lround(want[p])));
        worst[p] = std::max(worst[p], d);
        bad[p] += d > 1;
      }
    }
  static const char* planes[3] = {"Y'", "Cb", "Cr"};
  for (int p = 0; p < 3; ++p)
  {
    printf("%s: %s: largest difference to the reference %d codes of 16 bits\n", name, planes[p], worst[p]);
    Check(bad[p] == 0, n + ": " + planes[p] + ": " + std::to_string(bad[p]) + " pixels more than 1 code off");
  }
  const AVFrameSideData* sd = av_frame_get_side_data(f.get(), AV_FRAME_DATA_CONTENT_LIGHT_LEVEL);
  const auto* cll = sd ? reinterpret_cast<const AVContentLightMetadata*>(sd->data) : nullptr;
  const long wantCll = std::lround(maxLight * 10000), wantFall = std::lround(sumLight / (W * H) * 10000);
  printf("%s: MaxCLL %u (reference %ld), MaxFALL %u (reference %ld)\n", name, cll ? cll->MaxCLL : 0, wantCll,
         cll ? cll->MaxFALL : 0, wantFall);
  Check(cll && std::abs(static_cast<long>(cll->MaxCLL) - wantCll) <= 1, n + ": MaxCLL");
  Check(cll && std::abs(static_cast<long>(cll->MaxFALL) - wantFall) <= 1, n + ": MaxFALL");

  // the light the picture was made with: the patches of 203 and 1000 cd/m2 (their middle 16x32 pixels), whose SDR
  // picture is its white; at a weight w the formula of ISO 21496-1 puts a white of L cd/m2 at
  // 203 ((1 + offset of the base) G^w - offset of the alternate), G its whole gain, (L / 203 + that offset) over
  // (1 + the base's): L at w 1
  const double os = metadata ? static_cast<double>(gm.offset_sdr[0]) : 0.0;
  const double oh = metadata ? static_cast<double>(gm.offset_hdr[0]) : 0.0;
  for (const auto& [x0, nits] : {std::pair<int, double>{0, 203.0}, std::pair<int, double>{32, 1000.0}})
  {
    double sum = 0;
    for (int y = 88; y < 104; ++y)
      for (int x = x0 + 8; x < x0 + 24; ++x)
        sum += (reinterpret_cast<const uint16_t*>(f->data[0] + y * f->linesize[0])[x] - 4096) / 56064.0;
    const double got = PqToNits(sum / (16 * 16));
    const double want = 203.0 * ((1 + os) * std::pow((nits / 203.0 + oh) / (1 + os), wantWeight) - oh);
    printf("%s: the white of %.0f cd/m2 comes out at %.1f (%.1f at that weight)\n", name, nits, got, want);
    Check(std::abs(got / want - 1) < 0.03, n + ": the white of " + std::to_string(static_cast<int>(nits)) +
                                               " cd/m2 comes out at " + std::to_string(got) + ", not " +
                                               std::to_string(want));
  }

  HDRSTILL::Options o;
  std::vector<uint8_t> mkv;
  int w = 0, h = 0;
  const bool made = HDRSTILL::Make(f.get(), o, mkv, why, &w, &h);
  Check(made && w == W && h == H && cll && HasMaxCll(mkv, cll->MaxCLL),
        n + ": HDRSTILL::Make() does not make its still with MaxCLL" + (made ? "" : ": " + why));
}

// ------------------------------------------------------------------------------------- segments written here
void Segment(std::vector<uint8_t>& f, uint8_t code, const std::string& payload)
{
  f.push_back(0xFF);
  f.push_back(code);
  const size_t n = payload.size() + 2;
  f.push_back(static_cast<uint8_t>(n >> 8));
  f.push_back(static_cast<uint8_t>(n & 0xFF));
  f.insert(f.end(), payload.begin(), payload.end());
}

std::string Exif(bool little, int orientation, uint32_t ifd = 8, uint16_t count = 1)
{
  std::string t = little ? std::string("II*\0", 4) : std::string("MM\0*", 4);
  const auto u16 = [&](uint32_t v)
  {
    t += little ? std::string{static_cast<char>(v & 0xFF), static_cast<char>(v >> 8)}
                : std::string{static_cast<char>(v >> 8), static_cast<char>(v & 0xFF)};
  };
  const auto u32 = [&](uint32_t v)
  {
    if (little)
    {
      u16(v & 0xFFFF);
      u16(v >> 16);
    }
    else
    {
      u16(v >> 16);
      u16(v & 0xFFFF);
    }
  };
  u32(ifd);
  u16(count);
  u16(0x0112);
  u16(3);
  u32(1);
  u16(static_cast<uint32_t>(orientation));
  u16(0);
  u32(0);
  return std::string("Exif\0\0", 6) + t;
}

const std::string XMP_HEAD = std::string("http://ns.adobe.com/xap/1.0/") + '\0';
const std::string XMP_GAIN_MAP =
    XMP_HEAD + "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF><rdf:Description "
               "xmlns:hdrgm=\"http://ns.adobe.com/hdr-gain-map/1.0/\" hdrgm:Version=\"1.0\"/></rdf:RDF></x:xmpmeta>";
const std::string XMP_OTHER = XMP_HEAD + "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF/></x:xmpmeta>";
const std::string ISO = std::string("urn:iso:std:iso:ts:21496:-1") + '\0' + std::string("\0\0\0\0", 4);
const std::string ICC = std::string("ICC_PROFILE") + '\0' + std::string(300, 'i');

std::vector<uint8_t> File(const std::vector<std::pair<uint8_t, std::string>>& segments)
{
  std::vector<uint8_t> f = {0xFF, 0xD8};
  for (const auto& [code, payload] : segments)
    Segment(f, code, payload);
  // the first scan: SOS of one component, and a few bytes of it
  const uint8_t sos[] = {0xFF, 0xDA, 0x00, 0x08, 0x01, 0x01, 0x00, 0x00, 0x3F, 0x00, 0x12, 0x34, 0xFF, 0xD9};
  f.insert(f.end(), sos, sos + sizeof(sos));
  return f;
}

void ScanCases()
{
  using F = HDRGAINMAP::JpegFacts;
  const auto scan = [](const std::vector<uint8_t>& f) { return HDRGAINMAP::ScanJpeg(f.data(), f.size()); };
  F f = scan(File({{0xE1, XMP_GAIN_MAP}}));
  Check(f.jpeg && f.complete && f.gainMap, "scan: the XMP of a gain map is not found");
  f = scan(File({{0xE0, std::string("JFIF\0\1\1\0\0\1\0\1\0\0", 14)}, {0xE2, ISO}}));
  Check(f.jpeg && f.complete && f.gainMap, "scan: the APP2 of ISO 21496-1 is not found");
  f = scan(File({{0xE1, XMP_OTHER}, {0xE2, ICC}}));
  Check(f.jpeg && f.complete && !f.gainMap, "scan: other XMP or an ICC profile taken for a gain map");
  f = scan(File({{0xE1, XMP_GAIN_MAP.substr(0, 29) + "hdrgm:Version"}}));
  Check(!f.gainMap, "scan: XMP that names hdrgm without its namespace taken for a gain map");
  f = scan(File({{0xE1, Exif(true, 6)}, {0xE1, XMP_GAIN_MAP}}));
  Check(f.orientation == 6 && f.gainMap, "scan: EXIF orientation 6 (little endian) with the gain map's XMP");
  f = scan(File({{0xE1, Exif(false, 8)}}));
  Check(f.orientation == 8, "scan: EXIF orientation 8 (big endian)");
  f = scan(File({{0xE1, Exif(true, 9)}}));
  Check(f.orientation == 1, "scan: EXIF orientation 9 not refused");
  f = scan(File({{0xE1, Exif(false, 6, 4000)}}));
  Check(f.orientation == 1, "scan: an IFD past the segment read");
  f = scan(File({{0xE1, Exif(true, 6, 8, 400)}}));
  Check(f.orientation == 6, "scan: a count of entries larger than the segment");
  {
    // an IFD of many entries without the orientation, its segment the last bytes there are: none read past it
    std::string ex = Exif(true, 6, 8, 400);
    ex[16] = 0x10; // (the tag of its one entry: 0x0110, the camera's model)
    ex.resize(6 + 23); // (the TIFF ends one byte into where a second entry would start)
    std::vector<uint8_t> cut = {0xFF, 0xD8};
    Segment(cut, 0xE1, ex);
    const std::vector<uint8_t> exact(cut);
    f = HDRGAINMAP::ScanJpeg(exact.data(), exact.size());
    Check(f.orientation == 1 && !f.complete, "scan: an IFD of many entries at the end of the bytes");
  }
  // fill bytes before a marker, and markers without a length
  std::vector<uint8_t> fill = {0xFF, 0xD8, 0xFF, 0xFF, 0xFF};
  Segment(fill, 0xE2, ISO);
  fill.insert(fill.end(), {0xFF, 0xD0, 0xFF, 0xDA, 0x00, 0x02});
  f = scan(fill);
  Check(f.gainMap && f.complete, "scan: fill bytes or a marker without a length");
  Check(!scan({0x89, 'P', 'N', 'G'}).jpeg && !HDRGAINMAP::ScanJpeg(nullptr, 0).jpeg, "scan: not a JPEG");

  // every head of a file: the gain map only once its segment is whole, complete only at the first scan
  const std::vector<uint8_t> whole = File({{0xE1, Exif(true, 3)}, {0xE2, ICC}, {0xE1, XMP_GAIN_MAP}});
  const size_t xmpEnd = 2 + (4 + Exif(true, 3).size()) + (4 + ICC.size()) + (4 + XMP_GAIN_MAP.size());
  int wrong = 0;
  for (size_t n = 0; n <= whole.size(); ++n)
  {
    std::vector<uint8_t> head(whole.begin(), whole.begin() + n); // (its own allocation: a read past it is caught)
    const F h = HDRGAINMAP::ScanJpeg(head.data(), head.size());
    wrong += h.gainMap != (n >= xmpEnd) || h.complete != (n >= xmpEnd + 2) || h.jpeg != (n >= 2);
  }
  Check(wrong == 0, "scan: " + std::to_string(wrong) + " heads of a file read wrong");

  // files spoilt at random: nothing read past them (the address sanitizer says so)
  std::vector<uint8_t> base = MakeUltraHdr(UHDR_CG_BT_709);
  base.resize(std::min<size_t>(base.size(), 4096));
  uint32_t seed = 12345;
  const auto next = [&seed]() { return seed = seed * 1664525u + 1013904223u; };
  for (int i = 0; i < 4000; ++i)
  {
    std::vector<uint8_t> s = base;
    for (int k = 0; k < 8; ++k)
      s[next() % s.size()] = static_cast<uint8_t>(next() >> 24);
    std::vector<uint8_t> cut(s.begin(), s.begin() + (next() % (s.size() + 1)));
    HDRGAINMAP::ScanJpeg(cut.data(), cut.size());
  }
}

void PolicyCases()
{
  HDRGAINMAP::JpegFacts g;
  g.jpeg = g.complete = g.gainMap = true;
  HDRGAINMAP::JpegFacts plain = g;
  plain.gainMap = false;
  HDRGAINMAP::JpegFacts notJpeg = g;
  notJpeg.jpeg = false;
  using S = HDRSTILL::Signal;
  const struct
  {
    const char* what;
    const char* ext;
    const HDRGAINMAP::JpegFacts& facts;
    bool display, decoder;
    S want;
  } cases[] = {
      {"a .jpg with a gain map to HDR10", ".jpg", g, true, true, S::PQ},
      {"a .jpeg with a gain map to HDR10", ".jpeg", g, true, true, S::PQ},
      {"a .png named with a gain map", ".png", g, true, true, S::NONE},
      {"a gain map to a display without HDR10", ".jpg", g, false, true, S::NONE},
      {"a gain map without the decoder", ".jpg", g, true, false, S::NONE},
      {"a JPEG without a gain map", ".jpg", plain, true, true, S::NONE},
      {"a file that is no JPEG", ".jpg", notJpeg, true, true, S::NONE},
  };
  for (const auto& c : cases)
    Check(HDRGAINMAP::SignalOf(c.ext, c.facts, c.display, c.decoder) == c.want, std::string("policy: ") + c.what);
  Check(HDRGAINMAP::HasDecoder(), "policy: built without the decoder");
}

void RefuseCases()
{
  std::string why;
  const auto none = [&why](const std::vector<uint8_t>& f)
  {
    why.clear();
    AVFrame* p = HDRGAINMAP::DecodeToPq(f.data(), f.size(), INFINITY, why);
    const bool refused = p == nullptr && !why.empty();
    av_frame_free(&p);
    return refused;
  };
  const std::vector<uint8_t> plain = MakePlainJpeg();
  Check(!HDRGAINMAP::ScanJpeg(plain.data(), plain.size()).gainMap, "refuse: a plain JPEG has a gain map");
  Check(none(plain), "refuse: a JPEG without a gain map gives a picture");
  printf("refuse: a plain JPEG: %s\n", why.c_str());
  std::vector<uint8_t> half = MakeUltraHdr(UHDR_CG_BT_709);
  half.resize(half.size() / 2);
  Check(none(half), "refuse: a JPEG with a gain map cut in half gives a picture");
  printf("refuse: cut in half: %s\n", why.c_str());
  Check(none(std::vector<uint8_t>(1000, 0x5A)), "refuse: bytes that are no JPEG give a picture");
  {
    // a picture larger than MAX_PIXELS that libultrahdr would take (its SOF says 8000x7000, 56 megapixels; the
    // library's own limit is 8192x8192): refused before it is decoded
    std::vector<uint8_t> big = MakeUltraHdr(UHDR_CG_BT_709);
    size_t pos = 2;
    while (pos + 9 < big.size() && big[pos] == 0xFF && !(big[pos + 1] >= 0xC0 && big[pos + 1] <= 0xC2))
      pos += 2 + ((big[pos + 2] << 8) | big[pos + 3]);
    const bool sof = pos + 9 < big.size() && big[pos] == 0xFF;
    if (sof)
    {
      big[pos + 5] = 7000 >> 8;
      big[pos + 6] = 7000 & 0xFF;
      big[pos + 7] = 8000 >> 8;
      big[pos + 8] = 8000 & 0xFF;
    }
    const bool refused = sof && none(big) && why.find("pixels") != std::string::npos;
    Check(refused, "refuse: a picture of 8000x7000 is not refused for its size: " + why);
    printf("refuse: 8000x7000: %s\n", why.c_str());
  }
  Check(none({}), "refuse: nothing gives a picture");
}
} // unnamed namespace

int main(int argc, char** argv)
{
  if (argc > 1 && std::strcmp(argv[1], "headroom") == 0)
  {
    // the display's peak: above the SDR white, at it (the SDR picture), above the file's alternate (the whole map)
    BytesCase("bt709 for 600 cd/m2", UHDR_CG_BT_709, 600.0);
    BytesCase("bt709 for 203 cd/m2", UHDR_CG_BT_709, 203.0);
    BytesCase("bt709 for 10000 cd/m2", UHDR_CG_BT_709, 10000.0);
    if (g_failed)
      printf("GAINMAP-HEADROOM %d FAILED\n", g_failed);
    else
      printf("GAINMAP-HEADROOM ALL PASSED\n");
    return g_failed ? 1 : 0;
  }
  {
    // the reference's matrices made right: ITU-R BT.2087 gives BT.709 to BT.2020 to 4 decimals
    const double bt2087[3][3] = {{0.6274, 0.3293, 0.0433}, {0.0691, 0.9195, 0.0114}, {0.0164, 0.0880, 0.8956}};
    M3 m;
    ToBt2020(XY_709, m);
    double worst = 0;
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c)
        worst = std::max(worst, std::abs(m[r][c] - bt2087[r][c]));
    Check(worst < 0.00006, "the reference's BT.709 to BT.2020 is not ITU-R BT.2087's");
  }
  BytesCase("bt709", UHDR_CG_BT_709);
  BytesCase("p3", UHDR_CG_DISPLAY_P3);
  ScanCases();
  PolicyCases();
  RefuseCases();
  if (g_failed)
    printf("GAINMAP-TEST %d FAILED\n", g_failed);
  else
    printf("GAINMAP-TEST ALL PASSED\n");
  return g_failed ? 1 : 0;
}
