// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// TEST ONLY: Kodi's xbmc/pictures/HdrGainMapHeif.cpp and GainMapMath.h (an AVIF or a HEIF photo with a gain map of
// ISO 21496-1) on the host, with an FFmpeg of LibreELEC's recipe that decodes AV1 (the dav1d of its recipe) and HEVC,
// and the libultrahdr of its recipe.
//   formula  GainMapMath.h against libultrahdr's own arithmetic (ultrahdr::applyGain(), from the internal header of
//            its archive) on random values: 1 and 3 channels, gamma, offsets, weights; to 1e-5
//   weight   Weight() against libultrahdr's decoder end to end: JPEGs made here by its encoder (a map of full size, of
//            1 and 3 channels, gamma 1 and 2), decoded in linear light at display boosts from none to the whole: its
//            light against the light this formula gives from its own base (boost 1) and its own map, to 0.6 %; and
//            Weight() and Headroom() at their points (both directions, the ends, a peak not known)
//   libavif  the four photos of inputs-gainmapheif.tsv (libavif's test data, and FFmpeg's), made by Render() as
//            libavif's tests make them (avifgainmaptest.cc of libavif v1.4.2, read as data: ToneMapTest): its
//            renditions, Y'CbCr 4:4:4 of the reference's matrix and depth, and the PSNR it requires against the same
//            references: an SDR base kept at headroom 0 (53.5 dB), an HDR base taken to SDR (38 dB) and with a map of
//            half the size (36 dB), an HDR base kept at its own headroom (60 dB); the SDR base taken to HDR against the
//            HDR base of the other file (libavif compares it with that base's source, which is not among its test data:
//            40 dB)
//   colour   the primaries the map is applied in: the 'tmap' of a photo changed here to say BT.2020 for its
//            alternate (use_base_colour_space off): the factors of each channel, taken from the rendition in the
//            base's primaries, give the other rendition in BT.2020; with use_base_colour_space on again, the base's
//   heic     FFmpeg's sample of a HEIF grid with a map of one channel a quarter its size and an ICC profile: its
//            parameters, its primaries from the profile, the factor of each pixel within the map's range and alike
//            on the three channels, its MaxCLL and MaxFALL against its pixels
//   hlg      the base of PQ of a photo read as HLG (its 'colr' changed here): its light against ITU-R BT.2100's
//            OOTF (on the luminance) of the codes of its rendition as PQ; HlgToLinear() at its reference white (75 %:
//            203 cd/m2, ITU-R BT.2408), its peak and a primary alone
//   codes    Normalize() at the ends of full and limited range, 8 and 10 bits; MapCoordinate() (the centres aligned)
//   tables   the tables of GainMapMath.h against the functions they stand for
//   items    ReadItems() and Inspect() on the photos; every head of a photo, and photos spoilt at random (sanitizers)
//   rule     SignalFor()
// Prints FAIL: lines; the last line is GAINMAPHEIF-TEST ALL PASSED or GAINMAPHEIF-TEST <n> FAILED.
// usage: gainmapheif_test <folder of the inputs>
#include "pictures/GainMapMath.h"
#include "pictures/HdrGainMapHeif.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "ultrahdr/gainmapmath.h"
#include <ultrahdr_api.h>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/pixdesc.h>
}

using namespace KODI::PICTURES;
namespace M = KODI::PICTURES::GAINMAPMATH;
namespace G = KODI::PICTURES::HDRGAINMAPHEIF;

namespace
{
int g_failed = 0;
std::string g_dir;

void Check(bool ok, const std::string& what)
{
  if (!ok)
  {
    ++g_failed;
    printf("FAIL: %s\n", what.c_str());
  }
}

std::string F(const char* fmt, double a, double b = 0, double c = 0, double d = 0)
{
  char s[256];
  snprintf(s, sizeof(s), fmt, a, b, c, d);
  return s;
}

std::vector<uint8_t> Load(const std::string& name)
{
  std::ifstream f(g_dir + "/" + name, std::ios::binary);
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

using FramePtr = std::unique_ptr<AVFrame, void (*)(AVFrame*)>;
FramePtr Owned(AVFrame* f)
{
  return FramePtr(f, [](AVFrame* p) { av_frame_free(&p); });
}

// ------------------------------------------------------------------------------------- formula: libultrahdr
ultrahdr::uhdr_gainmap_metadata_ext_t UhdrMetadata(const M::Params& p)
{
  ultrahdr::uhdr_gainmap_metadata_ext_t m("1.0");
  for (int c = 0; c < 3; ++c)
  {
    m.min_content_boost[c] = std::exp2(static_cast<float>(p.channel[c].min));
    m.max_content_boost[c] = std::exp2(static_cast<float>(p.channel[c].max));
    m.gamma[c] = static_cast<float>(p.channel[c].gamma);
    m.offset_sdr[c] = static_cast<float>(p.channel[c].baseOffset);
    m.offset_hdr[c] = static_cast<float>(p.channel[c].alternateOffset);
  }
  m.hdr_capacity_min = std::exp2(static_cast<float>(p.baseHeadroom));
  m.hdr_capacity_max = std::exp2(static_cast<float>(p.alternateHeadroom));
  m.use_base_cg = p.useBaseColourSpace;
  return m;
}

void FormulaCases()
{
  std::mt19937 rng(21496);
  std::uniform_real_distribution<float> u(0.0f, 1.0f);
  const double gammas[] = {1.0, 0.5, 2.0, 0.953784};
  const double offsets[] = {0.0, 1.0 / 64, 0.1};
  const float weights[] = {0.0f, 0.25f, 0.5f, 1.0f};
  double worst = 0;
  int n = 0;
  for (int channels : {1, 3})
    for (double gamma : gammas)
      for (double off : offsets)
        for (float w : weights)
        {
          M::Params p;
          p.baseHeadroom = 0;
          p.alternateHeadroom = 2.3;
          for (int c = 0; c < 3; ++c)
          {
            const int k = channels == 1 ? 0 : c;
            p.channel[c] = {-0.3 - 0.1 * k, 1.2 + 0.4 * k, gamma * (1 + 0.1 * k), off, off * (1 + k)};
          }
          auto meta = UhdrMetadata(p);
          for (int i = 0; i < 200; ++i, ++n)
          {
            ultrahdr::Color e{{{u(rng), u(rng), u(rng)}}};
            ultrahdr::Color g{{{u(rng), u(rng), u(rng)}}};
            if (channels == 1)
              g.g = g.b = g.r;
            const ultrahdr::Color ref = channels == 1 ? ultrahdr::applyGain(e, g.r, &meta, w)
                                                      : ultrahdr::applyGain(e, g, &meta, w);
            const float mine[3] = {M::Apply(p.channel[0], e.r, g.r, w), M::Apply(p.channel[1], e.g, g.g, w),
                                   M::Apply(p.channel[2], e.b, g.b, w)};
            const float theirs[3] = {ref.r, ref.g, ref.b};
            for (int c = 0; c < 3; ++c)
              worst = std::max(worst, std::abs(static_cast<double>(mine[c]) - static_cast<double>(theirs[c])) /
                                          std::max(1e-3, std::abs(static_cast<double>(theirs[c]))));
          }
        }
  printf("formula: %d values of 1 and 3 channels, gamma, offsets, weights against ultrahdr::applyGain(): largest "
         "relative difference %.2e\n",
         n * 3, worst);
  Check(worst < 1e-5, F("the formula is not libultrahdr's: a relative difference of %.2e", worst));
}

// ------------------------------------------------------------------------------------- weight: libultrahdr end to end
constexpr int UW = 96, UH = 64;

// the HDR picture (BT.709 PQ: a grey ramp to 1000 cd/m2, colours) and its SDR picture (sRGB, the light over 203)
std::vector<uint8_t> MakeUltraHdr(bool multichannel, float gamma)
{
  std::vector<uint32_t> hdr(UW * UH);
  std::vector<uint8_t> sdr(UW * UH * 4);
  for (int y = 0; y < UH; ++y)
    for (int x = 0; x < UW; ++x)
    {
      const double v = 1000.0 * x / (UW - 1);
      const double tint[3] = {y < 32 ? 1.0 : 1.0, y < 32 ? 1.0 : 0.55, y < 32 ? 1.0 : 0.25};
      uint32_t p = 3u << 30;
      for (int i = 0; i < 3; ++i)
      {
        const double l = v * tint[i];
        p |= static_cast<uint32_t>(std::lround(M::PqOetf(l / 10000) * 1023)) << (10 * i);
        double s = std::clamp(l / 203.0, 0.0, 1.0);
        sdr[(y * UW + x) * 4 + i] = static_cast<uint8_t>(std::lround(M::SrgbOetf(s) * 255));
      }
      hdr[y * UW + x] = p;
      sdr[(y * UW + x) * 4 + 3] = 255;
    }
  uhdr_codec_private_t* enc = uhdr_create_encoder();
  uhdr_raw_image_t h{};
  h.fmt = UHDR_IMG_FMT_32bppRGBA1010102;
  h.cg = UHDR_CG_BT_709;
  h.ct = UHDR_CT_PQ;
  h.range = UHDR_CR_FULL_RANGE;
  h.w = UW;
  h.h = UH;
  h.planes[0] = hdr.data();
  h.stride[0] = UW;
  uhdr_raw_image_t s{};
  s.fmt = UHDR_IMG_FMT_32bppRGBA8888;
  s.cg = UHDR_CG_BT_709;
  s.ct = UHDR_CT_SRGB;
  s.range = UHDR_CR_FULL_RANGE;
  s.w = UW;
  s.h = UH;
  s.planes[0] = sdr.data();
  s.stride[0] = UW;
  std::vector<uint8_t> out;
  if (uhdr_enc_set_raw_image(enc, &h, UHDR_HDR_IMG).error_code == UHDR_CODEC_OK &&
      uhdr_enc_set_raw_image(enc, &s, UHDR_SDR_IMG).error_code == UHDR_CODEC_OK &&
      uhdr_enc_set_quality(enc, 95, UHDR_BASE_IMG).error_code == UHDR_CODEC_OK &&
      uhdr_enc_set_quality(enc, 95, UHDR_GAIN_MAP_IMG).error_code == UHDR_CODEC_OK &&
      uhdr_enc_set_gainmap_scale_factor(enc, 1).error_code == UHDR_CODEC_OK &&
      uhdr_enc_set_using_multi_channel_gainmap(enc, multichannel ? 1 : 0).error_code == UHDR_CODEC_OK &&
      uhdr_enc_set_gainmap_gamma(enc, gamma).error_code == UHDR_CODEC_OK)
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

struct UhdrDecoded
{
  std::vector<float> rgb; // linear, RGBA
  std::vector<uint8_t> map; // the gain map, 1 or 3 values a pixel
  int mapChannels{0};
  uhdr_gainmap_metadata_t meta{};
};

double HalfOf(uint16_t h)
{
  const int e = (h >> 10) & 31, m = h & 1023;
  const double v = e == 0 ? std::ldexp(m, -24) : e == 31 ? 0 : std::ldexp(1024 + m, e - 25);
  return (h & 0x8000) ? -v : v;
}

bool UhdrDecode(const std::vector<uint8_t>& file, float boost, UhdrDecoded& d)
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
            uhdr_dec_set_out_max_display_boost(dec, boost).error_code == UHDR_CODEC_OK &&
            uhdr_decode(dec).error_code == UHDR_CODEC_OK;
  const uhdr_raw_image_t* r = ok ? uhdr_get_decoded_image(dec) : nullptr;
  const uhdr_raw_image_t* g = ok ? uhdr_get_decoded_gainmap_image(dec) : nullptr;
  const uhdr_gainmap_metadata_t* meta = ok ? uhdr_dec_get_gainmap_metadata(dec) : nullptr;
  ok = r && g && meta && r->w == UW && r->h == UH && g->w == UW && g->h == UH;
  if (ok)
  {
    d.meta = *meta;
    d.rgb.resize(UW * UH * 4);
    for (int y = 0; y < UH; ++y)
      for (int x = 0; x < UW * 4; ++x)
        d.rgb[y * UW * 4 + x] =
            static_cast<float>(HalfOf(static_cast<const uint16_t*>(r->planes[0])[y * r->stride[0] * 4 + x]));
    d.mapChannels = g->fmt == UHDR_IMG_FMT_8bppYCbCr400 ? 1 : g->fmt == UHDR_IMG_FMT_24bppRGB888 ? 3 : 4;
    d.map.resize(UW * UH * 3);
    for (int y = 0; y < UH; ++y)
      for (int x = 0; x < UW; ++x)
        for (int c = 0; c < 3; ++c)
        {
          const auto* p = static_cast<const uint8_t*>(g->planes[0]);
          d.map[(y * UW + x) * 3 + c] = d.mapChannels == 1 ? p[y * g->stride[0] + x]
                                                            : p[(y * g->stride[0] + x) * d.mapChannels + c];
        }
  }
  uhdr_release_decoder(dec);
  return ok;
}

void WeightCases()
{
  // Weight() and Headroom() at their points
  M::Params up;
  up.baseHeadroom = 0, up.alternateHeadroom = 1.3;
  M::Params down;
  down.baseHeadroom = 1.3, down.alternateHeadroom = 0;
  struct Point
  {
    const M::Params* p;
    double headroom, want;
  } points[] = {{&up, 0, 0},           {&up, 0.65, 0.5},     {&up, 1.3, 1},  {&up, 3, 1},     {&up, INFINITY, 1},
                {&down, INFINITY, 0},  {&down, 3, 0},        {&down, 1.3, 0}, {&down, 0.65, -0.5}, {&down, 0, -1}};
  for (const Point& pt : points)
  {
    const double w = M::Weight(*pt.p, pt.headroom);
    Check(std::abs(w - pt.want) < 1e-12,
          F("Weight(base %.2f, alternate %.2f) at headroom %.2f is %.4f", pt.p->baseHeadroom, pt.p->alternateHeadroom,
            pt.headroom, w) + F(", not %.4f", pt.want));
  }
  M::Params same;
  same.baseHeadroom = same.alternateHeadroom = 1;
  Check(M::Weight(same, 2) == 0, "Weight() of headrooms alike is not 0");
  Check(M::Headroom(203) == 0 && std::abs(M::Headroom(406) - 1) < 1e-12 && std::isinf(M::Headroom(0)) &&
            M::Headroom(100) == 0 && std::abs(M::Headroom(1000) - std::log2(1000 / 203.0)) < 1e-12,
        "Headroom() of 203, 406, 0 (not known), 100 and 1000 cd/m2");

  // libultrahdr's decoder at display boosts from none to the whole, against this formula on its own base and map
  for (const bool multi : {false, true})
    for (const float gamma : {1.0f, 2.0f})
    {
      const std::vector<uint8_t> jpeg = MakeUltraHdr(multi, gamma);
      UhdrDecoded base;
      if (jpeg.empty() || !UhdrDecode(jpeg, 1.0f, base))
      {
        Check(false, "libultrahdr made or decoded no JPEG");
        continue;
      }
      M::Params p;
      p.baseHeadroom = std::log2(base.meta.hdr_capacity_min);
      p.alternateHeadroom = std::log2(base.meta.hdr_capacity_max);
      p.useBaseColourSpace = base.meta.use_base_cg != 0;
      for (int c = 0; c < 3; ++c)
      {
        // (libultrahdr keeps one channel's values in all three where they are alike)
        p.channel[c] = {std::log2(base.meta.min_content_boost[c]), std::log2(base.meta.max_content_boost[c]),
                        base.meta.gamma[c], base.meta.offset_sdr[c], base.meta.offset_hdr[c]};
      }
      double worst = 0;
      int cases = 0;
      for (const double fraction : {0.0, 0.3, 0.5, 0.8, 1.0, 1.5})
      {
        const double headroom = p.baseHeadroom + fraction * (p.alternateHeadroom - p.baseHeadroom);
        const float boost = static_cast<float>(std::exp2(headroom));
        UhdrDecoded at;
        if (!UhdrDecode(jpeg, boost, at))
        {
          Check(false, F("libultrahdr decoded nothing at a boost of %.3f", boost));
          continue;
        }
        const float w = static_cast<float>(M::Weight(p, headroom));
        for (int i = 0; i < UW * UH; ++i)
          for (int c = 0; c < 3; ++c)
          {
            const float b = base.rgb[i * 4 + c];
            const float v = base.map[i * 3 + c] / 255.0f;
            const double mine = M::Apply(p.channel[c], b, v, w);
            const double theirs = at.rgb[i * 4 + c];
            worst = std::max(worst, std::abs(mine - theirs) / std::max(0.02, std::abs(theirs)));
          }
        ++cases;
      }
      printf("weight: libultrahdr's decoder, a map of %s, gamma %.0f, headrooms %.3f to %.3f, %d display boosts: "
             "largest relative difference %.2e\n",
             multi ? "3 channels" : "1 channel", static_cast<double>(gamma), p.baseHeadroom, p.alternateHeadroom, cases, worst);
      Check(cases == 6 && worst < 6e-3,
            std::string("the light of libultrahdr's decoder is not this formula's with its weight, a map of ") +
                (multi ? "3 channels" : "1 channel") + F(", gamma %.0f: a relative difference of %.2e", gamma, worst));
    }
}

// ------------------------------------------------------------------------------------- libavif's renditions
struct Yuv
{
  int w{0}, h{0}, depth{8};
  std::vector<uint16_t> p[3];
};

// the primary picture of a file as decoded (a stream: these files' bases are single items), 4:4:4
bool DecodePrimary(const std::string& name, Yuv& out, int& matrix, bool& full)
{
  AVFormatContext* fc = nullptr;
  if (avformat_open_input(&fc, (g_dir + "/" + name).c_str(), nullptr, nullptr) != 0)
    return false;
  int index = -1;
  for (unsigned int i = 0; i < fc->nb_streams; ++i)
    if (fc->streams[i]->disposition & AV_DISPOSITION_DEFAULT)
      index = static_cast<int>(i);
  bool ok = false;
  AVPacket* pkt = av_packet_alloc();
  while (index >= 0 && av_read_frame(fc, pkt) >= 0)
  {
    if (pkt->stream_index == index)
    {
      const AVCodecParameters* par = fc->streams[index]->codecpar;
      const AVCodec* codec = avcodec_find_decoder(par->codec_id);
      AVCodecContext* ctx = codec ? avcodec_alloc_context3(codec) : nullptr;
      AVFrame* f = av_frame_alloc();
      if (ctx && avcodec_parameters_to_context(ctx, par) >= 0 && avcodec_open2(ctx, codec, nullptr) >= 0 &&
          avcodec_send_packet(ctx, pkt) >= 0 && avcodec_send_packet(ctx, nullptr) >= 0 &&
          avcodec_receive_frame(ctx, f) >= 0)
      {
        const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(f->format));
        if (d && d->log2_chroma_w == 0 && d->log2_chroma_h == 0 && d->nb_components >= 3)
        {
          out.w = f->width, out.h = f->height, out.depth = d->comp[0].depth;
          for (int k = 0; k < 3; ++k)
          {
            out.p[k].resize(static_cast<size_t>(out.w) * out.h);
            for (int y = 0; y < out.h; ++y)
              for (int x = 0; x < out.w; ++x)
              {
                const uint8_t* row = f->data[k] + static_cast<ptrdiff_t>(y) * f->linesize[k];
                out.p[k][y * out.w + x] =
                    d->comp[0].step == 1 ? row[x] : reinterpret_cast<const uint16_t*>(row)[x];
              }
          }
          matrix = par->color_space;
          full = par->color_range == AVCOL_RANGE_JPEG;
          ok = true;
        }
      }
      av_frame_free(&f);
      avcodec_free_context(&ctx);
      av_packet_unref(pkt);
      break;
    }
    av_packet_unref(pkt);
  }
  av_packet_free(&pkt);
  avformat_close_input(&fc);
  return ok;
}

// libavif's GetPsnr(): Y, Cb and Cr, over the depth's largest code
double Psnr(const Yuv& a, const Yuv& b)
{
  if (a.w != b.w || a.h != b.h || a.depth != b.depth)
    return -1;
  double sse = 0;
  size_t n = 0;
  for (int k = 0; k < 3; ++k)
    for (size_t i = 0; i < a.p[k].size(); ++i, ++n)
    {
      const double d = static_cast<double>(a.p[k][i]) - b.p[k][i];
      sse += d * d;
    }
  if (sse == 0)
    return 99.0;
  const double top = std::ldexp(1.0, a.depth) - 1;
  return -10.0 * std::log10(sse / (static_cast<double>(n) * top * top));
}

// R'G'B' codes of that depth to Y'CbCr 4:4:4 of BT.601, full range (libavif's avifImageRGBToYUV() for these files)
Yuv FromRgb(const std::vector<double>& rgb, int w, int h, int depth)
{
  Yuv y;
  y.w = w, y.h = h, y.depth = depth;
  const double top = std::ldexp(1.0, depth) - 1, half = std::ldexp(1.0, depth - 1);
  for (int k = 0; k < 3; ++k)
    y.p[k].resize(static_cast<size_t>(w) * h);
  for (int i = 0; i < w * h; ++i)
  {
    const double r = std::round(rgb[i * 3] * top) / top, g = std::round(rgb[i * 3 + 1] * top) / top,
                 b = std::round(rgb[i * 3 + 2] * top) / top;
    const double yy = 0.299 * r + 0.587 * g + 0.114 * b;
    const double cb = (b - yy) / (2 * (1 - 0.114)), cr = (r - yy) / (2 * (1 - 0.299));
    y.p[0][i] = static_cast<uint16_t>(std::clamp(std::round(yy * top), 0.0, top));
    y.p[1][i] = static_cast<uint16_t>(std::clamp(std::round(cb * top + half), 0.0, top));
    y.p[2][i] = static_cast<uint16_t>(std::clamp(std::round(cr * top + half), 0.0, top));
  }
  return y;
}

// Render()'s SRGB picture (rgb24) as R'G'B' of 0 to 1
std::vector<double> RgbOfSrgb(const AVFrame* f)
{
  std::vector<double> v(static_cast<size_t>(f->width) * f->height * 3);
  for (int y = 0; y < f->height; ++y)
    for (int x = 0; x < f->width * 3; ++x)
      v[static_cast<size_t>(y) * f->width * 3 + x] = f->data[0][static_cast<ptrdiff_t>(y) * f->linesize[0] + x] / 255.0;
  return v;
}

// Render()'s PQ picture (BT.2020, limited, 16 bits) as linear light of BT.2020 (extended SDR)
std::vector<double> LinearOfPq(const AVFrame* f)
{
  std::vector<double> v(static_cast<size_t>(f->width) * f->height * 3);
  for (int y = 0; y < f->height; ++y)
    for (int x = 0; x < f->width; ++x)
    {
      double c[3];
      for (int k = 0; k < 3; ++k)
        c[k] = reinterpret_cast<const uint16_t*>(f->data[k] + static_cast<ptrdiff_t>(y) * f->linesize[k])[x];
      const double yy = (c[0] - 4096) / 56064, cb = (c[1] - 32768) / 57344, cr = (c[2] - 32768) / 57344;
      const double r = yy + 2 * (1 - 0.2627) * cr, b = yy + 2 * (1 - 0.0593) * cb;
      const double g = (yy - 0.2627 * r - 0.0593 * b) / (1 - 0.2627 - 0.0593);
      const double e[3] = {r, g, b};
      for (int k = 0; k < 3; ++k)
        v[(static_cast<size_t>(y) * f->width + x) * 3 + k] = M::PqEotf(e[k]) * M::PQ_MAX_NITS / M::SDR_WHITE_NITS;
    }
  return v;
}

// linear light of BT.2020 to PQ R'G'B' of BT.709 (0 to 1)
std::vector<double> PqOf709(const std::vector<double>& l2020)
{
  const M::Matrix m = M::Convert(M::BT2020, M::BT709);
  std::vector<double> v(l2020.size());
  for (size_t i = 0; i < l2020.size(); i += 3)
    for (int k = 0; k < 3; ++k)
    {
      const double l = m[k][0] * l2020[i] + m[k][1] * l2020[i + 1] + m[k][2] * l2020[i + 2];
      v[i + k] = M::PqOetf(std::max(l, 0.0) * M::SDR_WHITE_NITS / M::PQ_MAX_NITS);
    }
  return v;
}

const char* SDR = "seine_sdr_gainmap_srgb.avif";
const char* HDR = "seine_hdr_gainmap_srgb.avif";
const char* HDR_SMALL = "seine_hdr_gainmap_small_srgb.avif";
const char* HEIC = "gain_map_tmap.heic";

double RenditionPsnr(const char* source, double headroom, const char* reference, bool pq, G::Made& made)
{
  const std::vector<uint8_t> file = Load(source);
  std::string why;
  FramePtr f = Owned(G::Render(file.data(), file.size(), "avif", headroom, pq ? G::Target::PQ : G::Target::SRGB,
                               why, &made));
  Yuv ref;
  int matrix = -1;
  bool full = false;
  if (!f || !DecodePrimary(reference, ref, matrix, full) || matrix != AVCOL_SPC_SMPTE170M || !full)
  {
    printf("  %s: %s\n", source, f ? "the reference is not BT.601 4:4:4 full range" : why.c_str());
    return -1;
  }
  const std::vector<double> rgb = pq ? PqOf709(LinearOfPq(f.get())) : RgbOfSrgb(f.get());
  return Psnr(FromRgb(rgb, f->width, f->height, ref.depth), ref);
}

void LibavifCases()
{
  struct Case
  {
    const char* source;
    double headroom;
    const char* reference;
    bool pq;
    double min, max;
    double weight;
    const char* what;
  } cases[] = {
      {SDR, 0.0, SDR, false, 53.5, 80, 0, "an SDR base kept at headroom 0"},
      {HDR, 0.0, SDR, false, 38.0, 60, -1, "an HDR base taken to SDR at headroom 0"},
      {HDR_SMALL, 0.0, SDR, false, 36.0, 60, -1, "an HDR base with a map of half the size taken to SDR"},
      {HDR, 3.0, HDR, true, 60.0, 80, 0, "an HDR base kept at headroom 3"},
      {SDR, 3.0, HDR, true, 40.0, 60, 1, "an SDR base taken to HDR at headroom 3, against the other file's base"},
  };
  for (const Case& c : cases)
  {
    G::Made made;
    const double psnr = RenditionPsnr(c.source, c.headroom, c.reference, c.pq, made);
    printf("libavif: %s (%s at headroom %.1f, weight %.2f, map %dx%d, base %s): PSNR %.2f dB against %s (libavif: "
           "%.1f to %.0f)\n",
           c.what, c.source, c.headroom, made.weight, made.mapWidth, made.mapHeight, made.base.c_str(), psnr,
           c.reference, c.min, c.max);
    Check(psnr >= c.min && psnr <= c.max && made.weight == c.weight,
          std::string(c.what) + F(": PSNR %.2f dB (%.1f to %.0f), weight %.2f", psnr, c.min, c.max, made.weight));
  }
}

// ------------------------------------------------------------------------------------- colour of the map
size_t FindOnce(const std::vector<uint8_t>& f, const std::vector<uint8_t>& what)
{
  size_t found = std::string::npos;
  int n = 0;
  for (size_t i = 0; i + what.size() <= f.size(); ++i)
    if (std::equal(what.begin(), what.end(), f.begin() + i))
      found = i, ++n;
  return n == 1 ? found : std::string::npos;
}

void ColourCases()
{
  std::vector<uint8_t> base = Load(HDR);
  // its 'tmap' item says its alternate (the SDR picture) is BT.709 and sRGB: nclx 1, 13, 6, full
  const std::vector<uint8_t> nclx = {'c', 'o', 'l', 'r', 'n', 'c', 'l', 'x', 0, 1, 0, 13, 0, 6, 0x80};
  // its parameters: version 0, minimum and writer version 0, flags (multichannel, not use_base_colour_space), the
  // base's headroom 13/10
  const std::vector<uint8_t> tmap = {0, 0, 0, 0, 0, 0x80, 0, 0, 0, 13, 0, 0, 0, 10};
  const size_t at = FindOnce(base, nclx), tm = FindOnce(base, tmap);
  Check(at != std::string::npos && tm != std::string::npos,
        "the 'colr' of the 'tmap' or its parameters are not where this test looks for them");
  if (at == std::string::npos || tm == std::string::npos)
    return;
  std::vector<uint8_t> other = base;
  other[at + 9] = 9; // the alternate's primaries: BT.2020
  std::vector<uint8_t> again = other;
  again[tm + 5] = 0xC0; // use_base_colour_space

  std::string why;
  const double headroom = 0.0; // weight -1: the whole map
  G::Made m0, m1, m2, mb;
  FramePtr b = Owned(G::Render(base.data(), base.size(), "avif", 3.0, G::Target::PQ, why, &mb));
  FramePtr o709 = Owned(G::Render(base.data(), base.size(), "avif", headroom, G::Target::PQ, why, &m0));
  FramePtr o2020 = Owned(G::Render(other.data(), other.size(), "avif", headroom, G::Target::PQ, why, &m1));
  FramePtr oBase = Owned(G::Render(again.data(), again.size(), "avif", headroom, G::Target::PQ, why, &m2));
  if (!b || !o709 || !o2020 || !oBase)
  {
    Check(false, "a rendition of the changed files was not made: " + why);
    return;
  }
  Check(m0.primaries == "BT.709" && m1.primaries == "BT.2020" && m2.primaries == "BT.709",
        "the primaries the map is applied in: " + m0.primaries + ", " + m1.primaries + ", " + m2.primaries +
            " (BT.709; BT.2020 where the 'tmap' says it; BT.709 again with use_base_colour_space)");
  // the base and the rendition in the base's primaries give the factor of each channel; with them, the rendition in
  // BT.2020 is (base in BT.2020 + offset) * factor - offset
  const std::vector<double> B = LinearOfPq(b.get()), O1 = LinearOfPq(o709.get()), O2 = LinearOfPq(o2020.get()),
                            O3 = LinearOfPq(oBase.get());
  const M::Matrix to709 = M::Convert(M::BT2020, M::BT709);
  const double off = 1.0 / 64; // its offsets, both
  double worst = 0, apart = 0, same = 0;
  int n = 0;
  for (size_t i = 0; i < B.size(); i += 3)
  {
    double b709[3], o709v[3];
    for (int k = 0; k < 3; ++k)
    {
      b709[k] = to709[k][0] * B[i] + to709[k][1] * B[i + 1] + to709[k][2] * B[i + 2];
      o709v[k] = to709[k][0] * O1[i] + to709[k][1] * O1[i + 1] + to709[k][2] * O1[i + 2];
    }
    if (std::min({b709[0], b709[1], b709[2]}) < 0.05 || std::min({o709v[0], o709v[1], o709v[2]}) < 0.02)
      continue;
    for (int k = 0; k < 3; ++k)
    {
      const double factor = (o709v[k] + off) / (b709[k] + off);
      const double want = (B[i + k] + off) * factor - off;
      worst = std::max(worst, std::abs(O2[i + k] - want) / std::max(0.02, std::abs(want)));
      apart = std::max(apart, std::abs(O2[i + k] - O1[i + k]) / std::max(0.02, std::abs(O1[i + k])));
      same = std::max(same, std::abs(O3[i + k] - O1[i + k]) / std::max(0.02, std::abs(O1[i + k])));
    }
    ++n;
  }
  printf("colour: %d pixels: the rendition in BT.2020 against the factors of the one in BT.709, largest relative "
         "difference %.2e (the two renditions apart by up to %.2e); with use_base_colour_space, %.2e from the one in "
         "BT.709\n",
         n, worst, apart, same);
  Check(n > 1000 && worst < 2e-3 && apart > 2e-2 && same < 1e-6,
        F("the map is not applied in the primaries the 'tmap' says: %.2e, %.2e, %.2e", worst, apart, same));
}

// ------------------------------------------------------------------------------------- HEIF of FFmpeg
void HeicCases()
{
  const std::vector<uint8_t> file = Load(HEIC);
  const G::Facts facts = G::Inspect(file.data(), file.size(), "heic");
  const M::Params& p = facts.params;
  bool oneChannel = true;
  for (int c = 1; c < 3; ++c)
    oneChannel = oneChannel && p.channel[c].min == p.channel[0].min && p.channel[c].max == p.channel[0].max &&
                 p.channel[c].gamma == p.channel[0].gamma;
  Check(facts.gainMap && facts.tmapItem && p.baseHeadroom == 0 && std::abs(p.alternateHeadroom - 9646899.0 / 4194304) < 1e-9 &&
            p.channel[0].min == 0 && std::abs(p.channel[0].max - 9646899.0 / 4194304) < 1e-9 &&
            p.channel[0].gamma == 1 && p.channel[0].baseOffset == 0 && p.channel[0].alternateOffset == 0 &&
            p.useBaseColourSpace && oneChannel,
        "the parameters of the HEIF's 'tmap' (headroom 0 to 2.3, gain 0 to 2.3, gamma 1, no offsets, one channel, "
        "use_base_colour_space)");
  std::string why;
  G::Made m0, m1;
  const auto start = std::chrono::steady_clock::now();
  FramePtr a = Owned(G::Render(file.data(), file.size(), "heic", 0.0, G::Target::PQ, why, &m0));
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  FramePtr b = Owned(G::Render(file.data(), file.size(), "heic", INFINITY, G::Target::PQ, why, &m1));
  if (!a || !b)
  {
    Check(false, "the HEIF made no rendition: " + why);
    return;
  }
  printf("heic: %dx%d, map %dx%d, base %s, applied in %s, weights %.2f and %.2f, orientation %d, made in %.1f ms\n",
         m1.width, m1.height, m1.mapWidth, m1.mapHeight, m1.base.c_str(), m1.primaries.c_str(), m0.weight, m1.weight,
         m1.orientation, ms);
  Check(m1.width == 600 && m1.height == 800 && m1.mapWidth == 150 && m1.mapHeight == 200 && m0.weight == 0 &&
            m1.weight == 1 && m1.base.find("(ICC)") != std::string::npos,
        "the HEIF: 600x800, its map 150x200, weights 0 and 1, its colour from its ICC profile");
  // the factor of each pixel: within the map's range (2^0 to 2^2.3) and alike on the three channels (one channel)
  const std::vector<double> L0 = LinearOfPq(a.get()), L1 = LinearOfPq(b.get());
  double spread = 0, below = 0, above = 0;
  int n = 0;
  for (size_t i = 0; i < L0.size(); i += 3)
  {
    if (std::min({L0[i], L0[i + 1], L0[i + 2]}) < 0.05 || std::max({L1[i], L1[i + 1], L1[i + 2]}) > 10000 / 203.0 - 1)
      continue;
    double f[3];
    for (int k = 0; k < 3; ++k)
      f[k] = std::log2(L1[i + k] / L0[i + k]);
    spread = std::max(spread, std::max({f[0], f[1], f[2]}) - std::min({f[0], f[1], f[2]}));
    below = std::min(below, std::min({f[0], f[1], f[2]}));
    above = std::max(above, std::max({f[0], f[1], f[2]}));
    ++n;
  }
  Check(n > 10000 && below > -0.01 && above < 2.31 && above > 0.5 && spread < 0.01,
        F("the gain of the HEIF's pixels: %.3f to %.3f stops, its channels apart by %.4f", below, above, spread));
  // its light levels against its pixels: the largest and the mean of max(R, G, B) in BT.2020
  double brightest = 0, sum = 0;
  for (size_t i = 0; i < L1.size(); i += 3)
  {
    const double m = std::max({L1[i], L1[i + 1], L1[i + 2]});
    brightest = std::max(brightest, m);
    sum += m;
  }
  const double cllWant = brightest * M::SDR_WHITE_NITS, fallWant = sum / static_cast<double>(L1.size() / 3) * M::SDR_WHITE_NITS;
  const AVFrameSideData* sd = av_frame_get_side_data(b.get(), AV_FRAME_DATA_CONTENT_LIGHT_LEVEL);
  const auto* cll = sd ? reinterpret_cast<const AVContentLightMetadata*>(sd->data) : nullptr;
  printf("heic: %d pixels: gain from %.3f to %.3f stops, its channels apart by up to %.4f stops; MaxCLL %u, MaxFALL "
         "%u at weight 1 (of its pixels: %.1f, %.1f)\n",
         n, below, above, spread, cll ? cll->MaxCLL : 0, cll ? cll->MaxFALL : 0, cllWant, fallWant);
  Check(cll && std::abs(cll->MaxCLL - cllWant) <= 1 + 0.002 * cllWant &&
            std::abs(cll->MaxFALL - fallWant) <= 1 + 0.002 * fallWant,
        F("the light levels of the HEIF's rendition are not those of its pixels: MaxCLL %.1f, MaxFALL %.1f", cllWant,
          fallWant));
}

// ------------------------------------------------------------------------------------- HLG
void HlgCases()
{
  // HlgToLinear(): the reference white (75 %) at 203 cd/m2 (ITU-R BT.2408), the peak at 1000 cd/m2, and red alone
  // with the OOTF of its luminance (ITU-R BT.2100: Y^(gamma - 1), not each component's own)
  const auto luma2020 = M::Luma(M::BT2020);
  const float white[3] = {1, 1, 1}, reference[3] = {0.75f, 0.75f, 0.75f}, red[3] = {1, 0, 0};
  float w[3], r[3], d[3];
  M::HlgToLinear(white, luma2020.data(), w);
  M::HlgToLinear(reference, luma2020.data(), r);
  M::HlgToLinear(red, luma2020.data(), d);
  const double redWant = std::pow(luma2020[0], 0.2) * 1000.0 / 203.0;
  Check(std::abs(static_cast<double>(w[1]) * 203 - 1000) < 1e-2 &&
            std::abs(static_cast<double>(r[1]) * 203 - 203) < 1 &&
            std::abs(static_cast<double>(d[0]) - redWant) < 1e-4 * redWant && d[1] == 0 && d[2] == 0,
        F("HLG made linear: its peak %.2f cd/m2 (1000), 75 %% %.2f (203), red alone %.4f (%.4f)",
          static_cast<double>(w[1]) * 203, static_cast<double>(r[1]) * 203, static_cast<double>(d[0]), redWant));

  // the base of PQ of a photo read as HLG: its 'colr' says BT.709, PQ, BT.601, full; the transfer changed to 18
  const std::vector<uint8_t> pq = Load(HDR);
  const std::vector<uint8_t> nclx = {'c', 'o', 'l', 'r', 'n', 'c', 'l', 'x', 0, 1, 0, 16};
  const size_t at = FindOnce(pq, nclx);
  Check(at != std::string::npos, "the 'colr' of the base of PQ is not where this test looks for it");
  if (at == std::string::npos)
    return;
  std::vector<uint8_t> hlg = pq;
  hlg[at + 11] = 18;
  std::string why;
  G::Made mp, mh;
  // (at headroom 3, above the base's: weight 0, the base itself)
  FramePtr a = Owned(G::Render(pq.data(), pq.size(), "avif", 3.0, G::Target::PQ, why, &mp));
  FramePtr b = Owned(G::Render(hlg.data(), hlg.size(), "avif", 3.0, G::Target::PQ, why, &mh));
  if (!a || !b)
  {
    Check(false, "no rendition of the photo read as PQ and as HLG: " + why);
    return;
  }
  const std::vector<double> LP = LinearOfPq(a.get()), LH = LinearOfPq(b.get());
  const M::Matrix to709 = M::Convert(M::BT2020, M::BT709);
  const auto luma709 = M::Luma(M::BT709);
  double worst = 0, top = 0;
  int n = 0;
  for (size_t i = 0; i < LP.size(); i += 3)
  {
    double p[3], h[3];
    for (int k = 0; k < 3; ++k)
    {
      p[k] = to709[k][0] * LP[i] + to709[k][1] * LP[i + 1] + to709[k][2] * LP[i + 2];
      h[k] = to709[k][0] * LH[i] + to709[k][1] * LH[i + 1] + to709[k][2] * LH[i + 2];
    }
    if (std::min({p[0], p[1], p[2]}) < 0.01)
      continue;
    // the base's codes, from its light as PQ; their light as HLG
    float e[3], want[3];
    for (int k = 0; k < 3; ++k)
      e[k] = static_cast<float>(M::PqOetf(p[k] * M::SDR_WHITE_NITS / M::PQ_MAX_NITS));
    M::HlgToLinear(e, luma709.data(), want);
    for (int k = 0; k < 3; ++k)
      worst = std::max(worst, std::abs(h[k] - static_cast<double>(want[k])) /
                                  std::max(0.02, std::abs(static_cast<double>(want[k]))));
    top = std::max({top, h[0], h[1], h[2]});
    ++n;
  }
  printf("hlg: %d pixels of the base read as HLG (base %s, weight %.2f) against BT.2100's OOTF of the codes of its "
         "rendition as PQ: largest relative difference %.2e, the brightest %.0f cd/m2\n",
         n, mh.base.c_str(), mh.weight, worst, top * M::SDR_WHITE_NITS);
  Check(n > 10000 && mp.weight == 0 && mh.weight == 0 && mh.base.rfind("HLG", 0) == 0 && worst < 3e-3,
        F("the base read as HLG: %.0f pixels, a relative difference of %.2e (weight %.2f)", n, worst, mh.weight));
}

// ------------------------------------------------------------------------------------- codes, positions
void CodeCases()
{
  struct N
  {
    double code;
    int depth;
    bool full, chroma;
    double want;
  } codes[] = {{16, 8, false, false, 0},  {235, 8, false, false, 1},  {128, 8, false, true, 0},
               {240, 8, false, true, 0.5}, {64, 10, false, false, 0},  {940, 10, false, false, 1},
               {512, 10, false, true, 0},  {960, 10, false, true, 0.5}, {0, 8, true, false, 0},
               {255, 8, true, false, 1},   {128, 8, true, true, 0},    {1023, 10, true, false, 1},
               {512, 10, true, true, 0}};
  for (const N& c : codes)
  {
    const double got = M::Normalize(c.code, c.depth, c.full, c.chroma);
    Check(std::abs(got - c.want) < 1e-6,
          F("Normalize(): the code %.0f of %.0f bits is %.6f, not %.6f", c.code, c.depth, got, c.want) +
              (c.full ? " (full range" : " (limited range") + (c.chroma ? ", chroma)" : ")"));
  }
  // a map of half the size: base pixel 0 on map pixel -0.25, 1 on 0.25, 799 on 399.25; of the same size, the same
  // pixel; of a quarter, the centres aligned (the last pixel as far from the end as the first from the start)
  Check(std::abs(M::MapCoordinate(0, 800, 400) + 0.25f) < 1e-6f && std::abs(M::MapCoordinate(1, 800, 400) - 0.25f) < 1e-6f &&
            std::abs(M::MapCoordinate(799, 800, 400) - 399.25f) < 1e-4f &&
            std::abs(M::MapCoordinate(5, 600, 600) - 5.0f) < 1e-6f,
        "MapCoordinate() of a map of half the size and of the same size");
  double asymmetry = 0;
  for (int x = 0; x < 600; ++x)
    asymmetry = std::max(asymmetry, std::abs(static_cast<double>(M::MapCoordinate(599 - x, 600, 150)) -
                                             (149.0 - static_cast<double>(M::MapCoordinate(x, 600, 150)))));
  Check(asymmetry < 1e-4, F("MapCoordinate(): the centres of a map of a quarter the size not aligned (%.2e)", asymmetry));
  printf("codes: %zu codes of full and limited range made 0 to 1; the map's position of a base pixel, the centres "
         "aligned to %.1e\n",
         std::size(codes), asymmetry);
}

// ------------------------------------------------------------------------------------- tables
void TableCases()
{
  struct T
  {
    const char* what;
    M::Transfer t;
    double limit;
  } transfers[] = {{"sRGB", M::Transfer::SRGB, 2e-4}, {"BT.709", M::Transfer::BT709, 2e-4},
                   {"PQ", M::Transfer::PQ, 2e-4}};
  for (const T& t : transfers)
  {
    const M::CTable table(16384, [&t](double v) { return M::ToLinear(t.t, static_cast<float>(v)); });
    double worst = 0;
    for (int i = 0; i <= 1000000; ++i)
    {
      const float v = static_cast<float>(i / 1000000.0);
      const double exact = M::ToLinear(t.t, v);
      worst = std::max(worst, std::abs(static_cast<double>(table(v)) - exact) / std::max(exact, 1e-3));
    }
    printf("tables: %s made linear by 16385 points: largest relative difference %.2e\n", t.what, worst);
    Check(worst < t.limit, std::string("the table of ") + t.what + F(": %.2e", worst));
  }
  for (const double gamma : {1.0, 0.5, 0.953784, 2.0})
  {
    // (as Render() takes it: the table of the map's value with its gamma undone)
    const M::Channel c{-0.3, 2.3, gamma, 0, 0};
    const M::CTable table(8192, [&c](double u) { return M::FactorOf(c, static_cast<float>(u), 1.0f); });
    double worst = 0;
    for (int i = 0; i <= 1000000; ++i)
    {
      const float v = static_cast<float>(i / 1000000.0);
      const double exact = std::exp2((-0.3 * (1 - std::pow(v, 1 / gamma)) + 2.3 * std::pow(v, 1 / gamma)));
      worst = std::max(worst, std::abs(static_cast<double>(table(M::Ungamma(c, v))) - exact) / exact);
    }
    printf("tables: the factor of gamma %.3f by 8193 points: largest relative difference %.2e\n", gamma, worst);
    Check(worst < 2e-4, F("the table of the factor, gamma %.3f: %.2e", gamma, worst));
  }
  const M::CPqTable pq;
  double worst = 0;
  for (int i = 0; i <= 1000000; ++i)
  {
    const double l = std::pow(10.0, -7.0 + 7.0 * i / 1000000.0);
    worst = std::max(worst, std::abs(static_cast<double>(pq(static_cast<float>(l))) - M::PqOetf(l)));
  }
  printf("tables: PQ of light by its table: largest difference %.2e of the code range\n", worst);
  Check(worst < 1e-5, F("the table of PQ: %.2e", worst));
}

// ------------------------------------------------------------------------------------- items, spoilt files
void ItemCases()
{
  for (const char* name : {SDR, HDR, HDR_SMALL, HEIC})
  {
    const std::vector<uint8_t> file = Load(name);
    std::vector<std::pair<uint32_t, uint32_t>> types;
    G::ItemColour colour;
    const bool read = G::ReadItems(file.data(), file.size(), 1, types, colour);
    const bool tmap = std::any_of(types.begin(), types.end(), [](const auto& t) { return t.second == 0x746d6170; });
    Check(read && tmap, std::string(name) + ": its items read, a 'tmap' among them");
    // every head of the file: never a byte past it
    for (size_t n = 0; n < file.size(); n += std::max<size_t>(1, file.size() / 997))
    {
      std::vector<uint8_t> head(file.begin(), file.begin() + n);
      head.shrink_to_fit();
      G::ReadItems(head.data(), head.size(), 2, types, colour);
      (void)G::Inspect(head.data(), head.size(), name == HEIC ? "heic" : "avif");
    }
    // spoilt at random: read, inspected, made (or refused)
    std::mt19937 rng(7);
    for (int round = 0; round < 60; ++round)
    {
      std::vector<uint8_t> spoilt = file;
      const size_t limit = std::min<size_t>(spoilt.size(), round < 40 ? 4096 : spoilt.size());
      for (int k = 0; k < 8; ++k)
        spoilt[rng() % limit] = static_cast<uint8_t>(rng());
      std::string why;
      G::ReadItems(spoilt.data(), spoilt.size(), 3, types, colour);
      AVFrame* f = G::Render(spoilt.data(), spoilt.size(), name == HEIC ? "heic" : "avif", 1.0, G::Target::PQ, why);
      av_frame_free(&f);
    }
  }
  printf("items: the four photos read, every head and 240 spoilt photos read, inspected and made under the "
         "sanitizers\n");
}

void RuleCases()
{
  using S = HDRSTILL::Signal;
  G::Facts sdrBase, hdrBase, none;
  sdrBase.gainMap = true, sdrBase.params.baseHeadroom = 0, sdrBase.params.alternateHeadroom = 1.3;
  hdrBase.gainMap = true, hdrBase.params.baseHeadroom = 1.3, hdrBase.params.alternateHeadroom = 0;
  struct R
  {
    const G::Facts* f;
    bool out;
    S base, want;
    const char* what;
  } rules[] = {
      {&sdrBase, true, S::NONE, S::PQ, "an SDR base with a map, HDR10 out: PQ"},
      {&sdrBase, false, S::NONE, S::NONE, "an SDR base with a map, no HDR10: the slideshow, as before"},
      {&hdrBase, true, S::PQ, S::PQ, "an HDR base with a map, HDR10 out: PQ"},
      {&hdrBase, false, S::PQ, S::NONE, "an HDR base with a map, no HDR10: its SDR rendition by the slideshow"},
      {&none, true, S::NONE, S::NONE, "a photo of SDR without a map: as before"},
      {&none, false, S::HLG, S::HLG, "a photo of HLG without a map: as before"},
      {&none, true, S::PQ, S::PQ, "a photo of PQ without a map: as before"},
  };
  for (const R& r : rules)
    Check(G::SignalFor(*r.f, r.out, r.base) == r.want, std::string("rule: ") + r.what);
}
} // unnamed namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    printf("usage: gainmapheif_test <folder of the inputs>\n");
    return 2;
  }
  g_dir = argv[1];
  av_log_set_level(AV_LOG_QUIET);
  FormulaCases();
  WeightCases();
  TableCases();
  CodeCases();
  RuleCases();
  LibavifCases();
  ColourCases();
  HlgCases();
  HeicCases();
  ItemCases();
  if (g_failed)
    printf("GAINMAPHEIF-TEST %d FAILED\n", g_failed);
  else
    printf("GAINMAPHEIF-TEST ALL PASSED\n");
  return g_failed ? 1 : 0;
}
