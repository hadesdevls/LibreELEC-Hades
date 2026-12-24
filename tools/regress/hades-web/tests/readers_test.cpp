/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The files that a phone sends to Hades' own readers: a calibration (.cube, .3dl, .3dlut, .cal, .clf, or nine numbers), the
 * filters of the equalizer and the profiles of the picture. One that is wrong is refused, whatever is in it; of one that
 * is taken, nothing goes to the picture or to the sound that is no number. The readers as they are; what the calibration
 * would draw is kept here instead of being compiled for a GPU. Usage: readers_test <rounds> [<seed>] [<file: the last
 * one, for a run that ends badly>]. "FAIL: ..." for what does not hold. */

#include "changed.h"

#include "cores/AudioEngine/Utils/AEPeqImport.h"
#include "network/hadesweb/CalibrationFiles.h"
#include "network/hadesweb/SoundCurve.h"
#include "settings/HadesProfilesFile.h"
#include "windowing/gbm/DisplayLutMatrix.h"

extern "C"
{
#include "dvbridge_lut.h"

#include <libplacebo/shaders/custom.h>
#include <libplacebo/shaders/lut.h>
}

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>

// ---------------------------------------------------------------- how much is asked for at once
namespace
{
std::atomic<size_t> g_asked{0}, g_most{0};
}
void* operator new(size_t n)
{
  if (void* p = std::malloc(n + 16))
  {
    *static_cast<size_t*>(p) = n;
    const size_t now = g_asked += n;
    if (now > g_most)
      g_most = now;
    return static_cast<char*>(p) + 16;
  }
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept
{
  if (!p)
    return;
  char* whole = static_cast<char*>(p) - 16;
  g_asked -= *reinterpret_cast<size_t*>(whole);
  std::free(whole);
}
void operator delete(void* p, size_t) noexcept { operator delete(p); }

// ---------------------------------------------------------------- libplacebo, that keeps what it is told to draw
namespace
{
std::string g_drawn;
}
extern "C"
{
bool pl_shader_custom(pl_shader, const struct pl_custom_shader* params)
{
  g_drawn += params->body ? params->body : "";
  return true;
}
void pl_shader_custom_lut(pl_shader, const struct pl_custom_lut*, pl_shader_obj*) {}
bool pl_shader_is_failed(const pl_shader) { return false; }
void pl_shader_obj_destroy(pl_shader_obj*) {}
void pl_tex_destroy(pl_gpu, pl_tex* tex) { *tex = nullptr; }
pl_fmt pl_find_fmt(pl_gpu, enum pl_fmt_type, int, int, int, enum pl_fmt_caps)
{
  static const struct pl_fmt_t format{};
  return &format;
}
pl_tex pl_tex_create(pl_gpu, const struct pl_tex_params*)
{
  static const struct pl_tex_t texture{};
  return &texture;
}
struct pl_var pl_var_float(const char* name)
{
  struct pl_var var{};
  var.name = name;
  return var;
}
struct pl_var pl_var_vec4(const char* name) { return pl_var_float(name); }
}

namespace
{
namespace LUT = KODI::WINDOWING::GBM::DISPLAY_LUT;
namespace PROFILES = KODI::SETTINGS::PROFILES;

int g_checks = 0, g_failed = 0;
void Check(bool good, const std::string& what)
{
  ++g_checks;
  if (good || ++g_failed > 20)
    return;
  std::printf("FAIL: %s\n", what.c_str());
}

// ---------------------------------------------------------------- a calibration

struct Lut
{
  dvbridge_lut* lut;
  std::string why;
  explicit Lut(const std::string& bytes, const std::string& name, bool video = false)
  {
    char said[256];
    std::memset(said, 'x', sizeof(said));
    lut = dvbridge_lut_parse(bytes.data(), bytes.size(), name.c_str(), video ? dvbridge_lut_range{16, 235} : dvbridge_lut_range{0, 255}, said,
                             sizeof(said));
    why.assign(said, strnlen(said, sizeof(said)));
  }
  ~Lut() { dvbridge_lut_free(&lut); }
};

//! What a LUT that was taken gives: numbers, for any colour, and a shader that a GPU can compile
void Holds(const dvbridge_lut& lut, const std::string& what)
{
  int steps = 0;
  for (const dvbridge_lut* one = &lut; one; one = one->next, ++steps)
  {
    // (a step of a .clf may be a table, a curve alone, or arithmetic with neither)
    Check((one->data ? one->size >= 2 && one->size <= DVBRIDGE_LUT_MAX_SIZE : one->curve_alone || one->math) && one->curve_size >= 0 &&
              one->curve_size <= DVBRIDGE_LUT_MAX_CURVE && (one->curve != nullptr) == (one->curve_size > 0) && one->pl.data == one->data,
          what + ": its size");
    Check(!one->math || (one->math_at && one->value_count >= 2 && one->value_count <= DVBRIDGE_LUT_VALUES), what + ": its values");
    for (int i = 0; i < one->value_count; ++i)
      for (const float value : one->values[i])
        Check(std::isfinite(value), what + ": a value that is no number");
  }
  Check(steps <= DVBRIDGE_LUT_STEPS, what + ": it has " + std::to_string(steps) + " steps");
  Check(strnlen(lut.title, sizeof(lut.title)) < sizeof(lut.title), what + ": its title has no end");
  for (const float r : {0.0f, 0.3f, 0.999f, 1.0f})
    for (const float g : {0.0f, 0.5f, 1.0f})
      for (const float b : {0.0f, 0.7f, 1.0f})
      {
        const float in[3] = {r, g, b};
        float out[3];
        dvbridge_lut_at(&lut, in, out);
        for (const float one : out)
          Check(one >= 0.0f && one <= 1.0f, what + ": what comes out of it is no light");
      }
  char why[256];
  dvbridge_lut_shows(&lut, why, sizeof(why));
  g_drawn.clear();
  dvbridge_lut_chain chain{};
  chain.part[DVBRIDGE_LUT_PART_FILE] = &lut;
  Check(dvbridge_lut_chain_signature(&chain) != 0, what + ": it is as if there were none");
  dvbridge_lut_chain_state state{};
  state.split = 0.5f;
  static int gpu, shader;
  Check(dvbridge_lut_chain_shader(reinterpret_cast<pl_gpu>(&gpu), reinterpret_cast<pl_shader>(&shader), &chain, &state), what + ": it is not drawn");
  for (const char* none : {"inf", "nan"})
    Check(g_drawn.find(none) == g_drawn.npos, what + ": a number of its shader is none: " + g_drawn.substr(0, 300));
}

std::string Le32(uint32_t v)
{
  std::string out;
  for (int i = 0; i < 4; ++i)
    out += static_cast<char>(v >> (8 * i));
  return out;
}
std::string Madvr(const std::string& params)
{
  constexpr uint32_t points = 8, table = points * 6;
  std::string out = "3DLT" + Le32(1) + std::string(40, 'x') + Le32(1) + Le32(1) + Le32(1) + Le32(0) + Le32(16) + Le32(0);
  out += Le32(96) + Le32(static_cast<uint32_t>(params.size())) + Le32(static_cast<uint32_t>(96 + params.size())) + Le32(0) + Le32(table) + Le32(table);
  out += params;
  for (int i = 0; i < 8; ++i) // red slowest, blue fastest; blue, green, red
    for (const int bit : {1, 2, 4})
      out += i & bit ? "\xFF\xFF" : std::string(2, '\0');
  return out;
}
std::string Cube(int curve, int side, const std::string& more = "")
{
  std::string out = "TITLE \"A display\"\n" + more;
  if (curve)
    out += "LUT_1D_SIZE " + std::to_string(curve) + "\n";
  if (side)
    out += "LUT_3D_SIZE " + std::to_string(side) + "\n";
  const auto put = [&out](double v) { out += std::to_string(v) + " "; };
  for (int i = 0; i < curve; ++i, out += "\n")
    for (int c = 0; c < 3; ++c)
      put(static_cast<double>(i) / (curve - 1));
  for (int b = 0; b < side; ++b)
    for (int g = 0; g < side; ++g)
      for (int r = 0; r < side; ++r, out += "\n")
        for (const int one : {r, g, b})
          put(static_cast<double>(one) / (side - 1));
  return out;
}
std::string ThreeDl(const std::string& grid, int side, int top)
{
  std::string out = "# a LUT\n" + grid + "\n";
  for (int r = 0; r < side; ++r)
    for (int g = 0; g < side; ++g)
      for (int b = 0; b < side; ++b)
        out += std::to_string(r * top / (side - 1)) + " " + std::to_string(g * top / (side - 1)) + " " + std::to_string(b * top / (side - 1)) + "\n";
  return out;
}
const std::string CAL = "CAL\n\nDESCRIPTOR \"Argyll Device Calibration State\"\nDEVICE_CLASS \"DISPLAY\"\nCOLOR_REP \"RGB\"\nNUMBER_OF_FIELDS 4\n"
                        "BEGIN_DATA_FORMAT\nRGB_I RGB_R RGB_G RGB_B\nEND_DATA_FORMAT\nNUMBER_OF_SETS 3\nBEGIN_DATA\n0.0 0.0 0.0 0.0\n0.5 0.4 0.5 0.6\n"
                        "1.0 1.0 1.0 1.0\nEND_DATA\n";
//! A .clf of these steps, each one taking what the one before gives
std::string Clf(const std::string& steps, const std::string& version = "3.0")
{
  return "\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!-- a display -->\n<ProcessList id=\"a\" compCLFversion=\"" + version +
         "\" xmlns=\"urn:AMPAS:CLF:v3.0\">\n<Description>A <b>display</b></Description>\n" + steps + "</ProcessList>\n";
}
std::string Node(const std::string& name, const std::string& more, const std::string& in, const std::string& out, const std::string& inside)
{
  return "<" + name + " id=\"n\" inBitDepth=\"" + in + "\" outBitDepth=\"" + out + "\"" + more + ">\n" + inside + "</" + name + ">\n";
}
std::string Array(const std::string& dim, const std::string& values) { return "<Array dim=\"" + dim + "\">\n" + values + "\n</Array>\n"; }
const std::string MATRIX = Node("Matrix", "", "10i", "32f", Array("3 4 3", "0.00097 0 0 0\n0 0.00097 0 0\n0 0 0.00097 1e-3"));
const std::string RANGE = Node("Range", " style=\"Clamp\"", "32f", "16f",
                               "<minInValue>0</minInValue><maxInValue> 1 </maxInValue><minOutValue>0</minOutValue><maxOutValue>1</maxOutValue>");
const std::string CURVE1 = Node("LUT1D", " interpolation=\"linear\"", "16f", "12i", Array("4 1", "0 1000 2500 4095"));
const std::string CURVE3 = Node("p:LUT1D", " rawHalfs=\"true\"", "12i", "16f", Array("2 3", "0 0 0 15360 15360 15360"));
const std::string TABLE = Node("LUT3D", " interpolation=\"trilinear\"", "16f", "8i",
                               Array("2 2 2 3", "0 0 0  0 0 255  0 255 0  0 255 255  255 0 0  255 0 255  255 255 0  255 255 255"));
const std::string LOG = Node("Log", " style=\"log10\"", "8i", "32f", "") + Node("Log", " style=\"antiLog10\"", "32f", "32f", "<Description/>");
const std::string CAMERA = Node("Log", " style=\"cameraLinToLog\"", "32f", "32f",
                                "<LogParams base=\"10\" logSideSlope=\"0.25\" logSideOffset=\"0.6\" linSideSlope=\"1.1\" linSideOffset=\"0.01\" linSideBreak=\"0.01\"/>") +
                           Node("Log", " style=\"cameraLogToLin\"", "32f", "32f",
                                "<LogParams base=\"10\" logSideSlope=\"0.25\" logSideOffset=\"0.6\" linSideSlope=\"1.1\" linSideOffset=\"0.01\" linSideBreak=\"0.01\"></LogParams>");
const std::string POWER = Node("Exponent", " style=\"monCurveRev\"", "32f", "32f", "<ExponentParams exponent=\"2.4\" offset=\"0.055\"/>") +
                          Node("Exponent", " style=\"basicMirrorFwd\"", "32f", "32f",
                               "<ExponentParams channel=\"R\" exponent=\"2\"/><ExponentParams channel=\"G\" exponent=\"2.2\"/><ExponentParams channel=\"B\" exponent=\"1\"/>");
const std::string CDL = Node("ASC_CDL", " style=\"Fwd\"", "32f", "32f",
                             "<SOPNode><Slope>1 1 0.9</Slope><Offset>0 0 0.01</Offset><Power>1 1.1 1</Power></SOPNode><SatNode><Saturation>0.95</Saturation></SatNode>") +
                        Node("ASC_CDL", " style=\"RevNoClamp\"", "32f", "32f", "<SatNode><Saturation>1.05</Saturation></SatNode>");
const std::string PARAMS = "Input_Range 16 235\nOutput_Range 16 235\nInput_Primaries 0.64 0.33 0.3 0.6 0.15 0.06 0.3127 0.329\nInput_Transfer_Function BT.1886\n";

const std::vector<std::pair<std::string, std::string>> LUTS{{"a.cube", Cube(0, 2)},
                                                            {"a.cube", Cube(4, 3, "DOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n")},
                                                            {"a.cube", Cube(5, 0, std::string(DVBRIDGE_LUT_FULL_RANGE) + "\n")},
                                                            {"a.3dl", ThreeDl("0 512 1023", 3, 1023)},
                                                            {"a.3dl", "3DMESH\nMesh 2 12\n" + ThreeDl("0 256 512 768 1023", 5, 4095)},
                                                            {"a.cal", CAL},
                                                            {"a.3dlut", Madvr(PARAMS)},
                                                            {"a.clf", Clf(MATRIX + RANGE + CURVE1 + CURVE3 + TABLE)},
                                                            {"a.clf", Clf(CAMERA + POWER + CDL, "2.0.1")},
                                                            {"a.clf", Clf(TABLE + LOG)}};

void Calibrations()
{
  for (const auto& [name, bytes] : LUTS)
    for (const bool video : {false, true})
    {
      const Lut good(bytes, name, video);
      Check(good.lut, name + ": a good one is refused: " + good.why);
      if (good.lut)
      {
        Holds(*good.lut, name);
        char why[256];
        Check(dvbridge_lut_shows(good.lut, why, sizeof(why)), name + ": no picture would be seen through a good one");
      }
    }
  // Files that end too soon: after any of their lines, or in the middle of one
  for (const auto& [name, bytes] : LUTS)
    for (size_t end = 0; end < bytes.size(); end += end < 200 ? 1 : 37)
      if (const Lut half(bytes.substr(0, end), name); half.lut)
        Holds(*half.lut, name + ", its first " + std::to_string(end) + " bytes");
      else
        Check(!half.why.empty() && half.why.size() < 200, name + ", its first " + std::to_string(end) + " bytes: it is not said why");

  for (const std::string values : {"1e300 0 0 0 1 0 0 0 1", "1 0 0 0 -1e300 0 0 0 1"})
    Check(!Lut(Clf(Node("Matrix", "", "32f", "32f", Array("3 3", values))), "a.clf").lut, "a .clf of 1e300: it is taken");
  // The grid of a .3dl whose last two points are one, and ranges with nothing between their ends
  for (const auto& [name, bytes] : std::vector<std::pair<std::string, std::string>>{
           {"a.3dl", ThreeDl("0 1 2 3 3", 5, 1023)},
           {"a.3dlut", Madvr("Output_Range 0 1e-50\n")},
           {"a.3dlut", Madvr("Output_Range 100 100.0000001\n")},
           {"a.3dlut", Madvr("Input_Range 254.99999999 255\n")}})
    if (const Lut odd(bytes, name); odd.lut)
    {
      const std::string which = "one with no width: " + bytes.substr(name == "a.3dl" ? 8 : 96, 28);
      Holds(*odd.lut, which);
      Check(odd.lut->in.hi - odd.lut->in.lo >= 1 && odd.lut->out.hi - odd.lut->out.lo >= 1, which + ": its range is taken");
    }

  // Nine numbers, and the memory that a file with many more takes
  std::string why;
  const auto matrix = LUT::ParseMatrix("[0.98, 0.01, 0.01]\n[0, 1, 0]\n[0, 0.02, 0.98] # a display\n", why);
  Check(matrix.has_value() && (*matrix)[0] == 0.98 && (*matrix)[7] == 0.02, "a matrix: a good one is refused: " + why);
  for (const LUT::Transfer transfer : {LUT::Transfer::GAMMA_24, LUT::Transfer::GAMMA_22, LUT::Transfer::PQ})
    if (matrix)
    {
      const Lut made(LUT::CubeOf(*matrix, transfer, "A \"display\"\n"), "matrix.cube");
      Check(made.lut && made.lut->size == LUT::MATRIX_POINTS && made.lut->range_declared, "a matrix: it is no LUT: " + made.why);
    }
  std::string many;
  while (many.size() < 16 * 1024 * 1024 - 2)
    many += "1 ";
  g_most = g_asked.load();
  const size_t before = g_asked;
  Check(!LUT::ParseMatrix(many, why), "a matrix: one of 8 million numbers is taken");
  const size_t took = (g_most - before) >> 20;
  std::printf("a matrix of 8 million numbers: %zu MB, \"%s\"\n", took, why.c_str());
  Check(took < 1, "a matrix: " + std::to_string(took) + " MB to say no");
}

// ---------------------------------------------------------------- the filters of the equalizer

const std::vector<std::string> FILTERS{"Filter Settings file\n\nRoom EQ V5.20\nDated: 1 Jan 2026\n\nPreamp: -6.5 dB\nFilter 1: ON PK Fc 105 Hz Gain -3.0 dB Q 1.41\n"
                                       "Filter 2: ON LSC Fc 63,8 Hz Gain 4.5 dB Q 0.7\r\nFilter 3: OFF None\n",
                                       "Channel: L R\nPreamp: -3 dB\nFilter: ON HSC Fc 10000 Hz Gain -2 dB Q 0.71\nChannel: ALL\nFilter: ON Modal Fc 40 Hz Gain -9 dB Q 8\n"};

void Heard(const AE::PEQ::Filters& filters, const std::string& what)
{
  static const std::vector<AEChannel> speakers{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_SL, AE_CH_SR};
  Check(std::isfinite(filters.loweredDb) && filters.loweredDb >= 0, what + ": how much it is lowered");
  for (const unsigned int rate : {44100u, 48000u, 192000u})
    for (const AE::PEQ::Path& path : AE::PEQ::Prepare(filters.profile, filters.loweredDb, speakers, rate))
    {
      double most = 0;
      for (int i = 0; i < HADESWEB::CURVE_POINTS; ++i)
      {
        const double db = HADESWEB::CurveDb(path, HADESWEB::CurveHertz(i), rate);
        Check(std::isfinite(db), what + ": a note that is no number");
        most = std::max(most, db);
      }
      Check(most < 0.1, what + ": louder than the loudest that there is, by " + std::to_string(most) + " dB");
      for (const AE::PEQ::Biquad& s : path.sections)
        Check(std::abs(s.a2) < 1 && std::abs(s.a1) < 1 + s.a2, what + ": a filter that would grow without end");
    }
}
const AE::PEQ::Filters* Taken(const AE::PEQ::ImportResult& read) { return std::get_if<AE::PEQ::Filters>(&read); }

// ---------------------------------------------------------------- the profiles of the picture

const std::string SET = PROFILES::Settings().front();
const std::vector<std::string> SAVED{"v1;Night,any,*,*," + SET + "=1\n",
                                     "v1;Night%3A room," + std::string(PROFILES::Formats().front().key) + ",100-1000,1E6D:0001:LG TV," + SET + "=-1+" +
                                         PROFILES::Settings().back() + "=20;Other," + std::string(PROFILES::Formats().back().key) + ",1000-,*," + SET + "=0",
                                     "v2;Films," + std::string(PROFILES::Formats().front().key) + ",*,*,3840:2160:23976:p," + SET + "=3\n"};
} // namespace

int main(int argc, char** argv)
{
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  const long rounds = argc > 1 ? std::atol(argv[1]) : 2000;
  const uint64_t seed = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1;
  const char* last = argc > 3 ? argv[3] : nullptr;

  Calibrations();
  for (const std::string& text : FILTERS)
  {
    const auto read = AE::PEQ::Import(text);
    Check(Taken(read), "the equalizer: a good file is refused");
    if (Taken(read))
      Heard(*Taken(read), "the equalizer");
  }
  for (const std::string& text : SAVED)
    Check(PROFILES::FILES::FromBytes(text, false).refusal == PROFILES::FILES::Refusal::NONE, "the profiles: a good one is refused: " + text);

  double slowest = 0;
  std::string which;
  const auto timed = [&](const std::string& what, const auto& run)
  {
    const auto began = std::chrono::steady_clock::now();
    run();
    if (const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count(); s > slowest)
    {
      slowest = s;
      which = what;
    }
  };
  // (all that a file of filters may have: the most work that one gives)
  std::string all;
  for (const char* name : {"L", "R", "C", "SUB", "RL", "RR", "SL", "SR", "RC"})
  {
    all += std::string("Channel: ") + name + "\n";
    for (int i = 0; i < 32; ++i)
      all += "Filter: ON PK Fc " + std::to_string(20 + 290 * i + static_cast<int>(name[0])) + " Hz Gain " + (i % 2 ? "-9" : "9") + " dB Q 30\n";
  }
  timed("the equalizer, full", [&] { Check(Taken(AE::PEQ::Import(all)), "the equalizer: a full file is refused"); });
  std::printf("the filters of nine speakers: %.1f s\n", slowest);

  std::vector<std::string> luts;
  for (const auto& [name, bytes] : LUTS)
    luts.push_back(bytes);
  CChanged calibration(seed, luts,
                       {"LUT_3D_SIZE 2\n", "LUT_3D_SIZE 256\n", "LUT_1D_SIZE 65536\n", "LUT_1D_SIZE 2\n", "TITLE \"", "DOMAIN_MIN 0 0 0\n", "DOMAIN_MAX 1 1 1\n",
                        "LUT_3D_INPUT_RANGE 0 1\n", "0 0 0\n", "1 1 1\n", "\n", "\r\n", "#", "3DMESH\n", "Mesh 8 16\n", "0 1 2 3 3\n", "0 64 128\n", "BEGIN_DATA\n",
                        "END_DATA\n", "BEGIN_DATA_FORMAT\n", "END_DATA_FORMAT\n", "NUMBER_OF_SETS 2\n", "RGB_I ", "RGB_R RGB_G RGB_B ", "\"", "CAL\n", "3DLT",
                        "Input_Range 0 255\n", "Output_Range 0 1e-50\n", "Input_Primaries ", "Input_Transfer_Function PQ\n", std::string(4, '\0'), Le32(1), Le32(96),
                        Le32(0xFFFFFFFF), Le32(48), Le32(8), "\xC3", "\xFF", " ", MATRIX, RANGE, CURVE1, CURVE3, TABLE, LOG, CAMERA, POWER, CDL, "<", ">", "/>",
                        "</", "</ProcessList>", "<!--", "-->", "<?", "?>", "<!DOCTYPE a [<!ENTITY b SYSTEM \"file:///etc/passwd\">]>", "&b;", "<![CDATA[",
                        "\"", "'", "=", ":", "<Array dim=\"256 256 256 3\">", "<Array dim=\"65536 3\">", "<Array dim=\"2 1\">", "</Array>", "<Description>",
                        "</Description>", " halfDomain=\"true\"", " rawHalfs=\"true\"", " style=\"noClamp\"", " channel=\"G\"", "1e308", "-1e308", "1e-320", "65504", "31744"},
                       256 * 1024);
  CChanged numbers(seed + 1, {"0.98 0.01 0.01\n0 1 0\n0 0.02 0.98\n", "[0,98 0,01 0,01; 0 1 0; 0 0,02 0,98]", "1 0 0 0\n0 1 0 0\n0 0 1 0\n"},
                   {"1 ", ",", "[", "]", ";", "#", "\n", "0.5", "-", "+", "8", "8.1", "1e-300", "inf", "nan"}, 64 * 1024);
  CChanged equalizer(seed + 2, FILTERS,
                     {"Channel: ALL\n", "Channel: L\n", "Channel: SUB RL RR\n", "Preamp: -6 dB\n", "Preamp: 30 dB\n", "Filter: ON PK Fc 1000 Hz Gain 30 dB Q 100\n",
                      "Filter 9: ON LSC Fc 10 Hz Gain -30 dB Q 0.1\n", "Filter: ON HSC Fc 95999 Hz Gain 30 dB Q 0.1\n", "ON", "OFF", "None", "Hz", "dB", "Q", "Fc", "Gain",
                      "\n", "\r\n", "\t", " ", "#", ":", "1,000", "\xEF\xBB\xBF", "\xC3", "GraphicEQ: 10 0; 20 1\n", "Include: a.txt\n"},
                     80 * 1024);
  CChanged saved(seed + 3, SAVED, {";", ",", "+", "=", "*", ":", "-", "%", "%5B", "%00", "%C3%A1", "%C3", "v1", "v2", SET, SET + "=1", "\n", "\r\n", "1-10000", "p", "i"},
                 20 * 1024);
  CChanged names(seed + 4, {"A display.cube", "C:\\Films\\tv\\a.3dl", "../../etc/passwd", "\xC3\xA1\xC3\xA9.cal", ".hidden.cube"},
                 {".", "..", "/", "\\", ".cube", ".CUBE", ".3dlut", std::string(1, '\0'), "\n", "\xF0\x9F\x98\x80", "\xC3", "\xE2\x80\xAE", ":", "*", " "}, 400);
  const auto keep = [last](const std::string& file)
  {
    if (last)
      std::ofstream(last, std::ios::binary | std::ios::trunc) << file;
  };

  static const std::vector<std::string> ends{".cube", ".3dl", ".3dlut", ".cal", ".clf", ""};
  long taken[5]{};
  for (long i = 0; i < rounds; ++i)
  {
    const std::string number = " " + std::to_string(i) + " of " + std::to_string(seed);
    {
      const std::string file = calibration.Next();
      keep(file);
      timed("a calibration" + number,
            [&]
            {
              for (const std::string& end : ends)
                if (const Lut read(file, "a" + end, i % 2); read.lut)
                {
                  ++taken[0];
                  Holds(*read.lut, "a calibration" + number);
                }
                else
                  Check(!read.why.empty(), "a calibration" + number + ": it is not said why");
            });
    }
    {
      const std::string file = numbers.Next();
      keep(file);
      std::string why;
      if (const auto matrix = LUT::ParseMatrix(file, why))
      {
        ++taken[1];
        const auto out = LUT::ThroughMatrix(*matrix, static_cast<LUT::Transfer>(i % 3), {0.0, 0.5, 1.0});
        for (const double one : out)
          Check(one >= 0.0 && one <= 1.0, "a matrix" + number + ": what comes out of it is no light");
      }
    }
    if (i % 8 == 0) // (each takes a hundred times longer than one of the others)
    {
      const std::string file = equalizer.Next();
      keep(file);
      timed("the equalizer" + number,
            [&]
            {
              const auto read = AE::PEQ::Import(file);
              if (Taken(read))
              {
                ++taken[2];
                Heard(*Taken(read), "the equalizer" + number);
              }
            });
    }
    {
      const std::string file = saved.Next();
      keep(file);
      const auto read = PROFILES::FILES::FromBytes(file, false);
      if (read.refusal == PROFILES::FILES::Refusal::NONE)
      {
        ++taken[3];
        const auto again = PROFILES::Parse(PROFILES::Serialize(read.profiles));
        Check(again && PROFILES::Serialize(*again) == PROFILES::Serialize(read.profiles), "the profiles" + number + ": they are not read back");
      }
    }
    {
      const std::string name = names.Next();
      keep(name);
      const std::string clean = HADESWEB::CleanFileName(name, ".cube");
      Check(HADESWEB::IsFileName(clean) && clean.size() <= HADESWEB::MOST_FILE_NAME, "a name" + number + ": \"" + clean + "\"");
      taken[4] += HADESWEB::IsFileName(name);
    }
  }
  Check(rounds < 1000 || (taken[0] > rounds / 50 && taken[1] > rounds / 50 && taken[2] > rounds / 800 && taken[3] > rounds / 100),
        "they did not get far enough to say anything");
  std::printf("%ld rounds: taken %ld calibrations, %ld matrices, %ld files of filters, %ld of profiles, %ld names; the slowest %.1f s (%s)\n", rounds, taken[0],
              taken[1], taken[2], taken[3], taken[4], slowest, which.c_str());
  std::printf("%s: %d failed of %d checks\n", g_failed ? "FAILED" : "PASSED", g_failed, g_checks);
  return g_failed ? 1 : 0;
}
