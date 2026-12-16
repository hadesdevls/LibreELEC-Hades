// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// mmr_table_choice_test.cpp: where the composer of native Dolby Vision maps the chroma by MMR with a table for each of
// its samples (the same composed planes either way: tools/regress/dvbridge, stage mmr), as
// xbmc/cores/VideoPlayer/VideoRenderers/DVMmrTableChoice.h of the Kodi tree chooses it: what advancedsettings.xml says
// (video/dvmmrtable, either way), else the table where the compiler of the GPU's driver makes its program the lighter
// one (radeonsi with ACO; iris from Gen9 on, not Broadwell; read on Mesa 26.3's shims), and nowhere else (NVIDIA,
// crocus, radeonsi with LLVM, zink, llvmpipe, nouveau). Checked with the GL strings that those drivers give, and in
// the source: the choice made with GL_VENDOR and GL_RENDERER and put into the renderer either way, for both
// renderers (native and HDR10); advancedsettings.xml counted as saying something only where it has the element; the
// reference of a check of the bytes never with the table.
// Prints a line per failed check and PASSED or FAILED (n) last.
#include "cores/VideoPlayer/VideoRenderers/DVMmrTableChoice.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace TABLE = KODI::DVBRIDGE::MMR_TABLE;

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

static std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
static size_t Count(const std::string& text, const std::string& what)
{
  size_t n = 0;
  for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1))
    ++n;
  return n;
}

struct Gpu
{
  const char* vendor;
  const char* renderer;
  bool lighter;
};

int main()
{
  // ---- the GPUs: the strings of the drivers (Mesa 26.3.2 on its shims; NVIDIA's and the others as they give them)
  const Gpu gpus[] = {
      {"AMD", "AMD Radeon RX 6800 (radeonsi, navi21, ACO, DRM 3.64, 7.4.0)", true},
      {"AMD", "AMD Radeon Graphics (radeonsi, raphael_mendocino, ACO, DRM 3.64, 7.4.0)", true},
      {"AMD", "AMD Radeon RX 7900 XTX (radeonsi, navi31, ACO, DRM 3.64, 7.4.0)", true},
      {"AMD", "AMD Radeon RX 580 Series (radeonsi, polaris10, ACO, DRM 3.64, 7.4.0)", true},
      {"AMD", "AMD Radeon RX 6800 (radeonsi, navi21, LLVM 21.1.8, DRM 3.64, 7.4.0)", false},
      {"Intel", "Mesa Intel(R) HD Graphics 620 (KBL GT2)", true},
      {"Intel", "Mesa Intel(R) Iris(R) Plus Graphics 640 (Kaby Lake GT3e) (KBL GT3)", true},
      {"Intel", "Mesa Intel(R) UHD Graphics 605 (GLK 3)", true},
      {"Intel", "Mesa Intel(R) Graphics (ADL-N)", true},
      {"Intel", "Mesa Intel(R) Iris(R) Xe Graphics (TGL GT2)", true},
      {"Intel", "Mesa Intel(R) Arc(tm) A770 Graphics (DG2)", true},
      {"Intel", "Mesa Intel(R) HD Graphics 5500 (BDW GT2)", false},
      {"Intel", "Mesa Intel(R) HD Graphics (CHV)", false},
      {"Intel", "Mesa Intel(R) HD Graphics 4600 (HSW GT2)", false},
      {"Intel", "Mesa Intel(R) HD Graphics", false},
      {"NVIDIA Corporation", "NVIDIA GeForce RTX 4080 SUPER/PCIe/SSE2", false},
      {"Mesa", "zink Vulkan 1.4(Intel(R) UHD Graphics 620 (KBL GT2) (INTEL_MESA))", false},
      {"Mesa", "llvmpipe (LLVM 22.1.2, 256 bits)", false},
      {"Mesa", "NV194", false},
  };
  for (const Gpu& g : gpus)
    expect(TABLE::LighterHere(g.vendor, g.renderer) == g.lighter,
           std::string(g.renderer) + (g.lighter ? ": the table, by default" : ": every term computed, by default"));
  expect(TABLE::IntelFamily("Mesa Intel(R) Iris(R) Plus Graphics 640 (Kaby Lake GT3e) (KBL GT3)") == "KBL",
         "the family read from the last parentheses");

  // ---- the choice: what advancedsettings.xml says, either way, else the GPU
  const char* kbl = "Mesa Intel(R) HD Graphics 620 (KBL GT2)";
  const char* rtx = "NVIDIA GeForce RTX 4080 SUPER/PCIe/SSE2";
  expect(TABLE::Choose(false, false, "Intel", kbl) == TABLE::Why::LIGHTER_HERE, "Kaby Lake, not asked: the table");
  expect(TABLE::Choose(false, true, "Intel", kbl) == TABLE::Why::LIGHTER_HERE,
         "Kaby Lake, not asked (the value of the setting unread): the table");
  expect(TABLE::Choose(true, false, "Intel", kbl) == TABLE::Why::ASKED_OFF, "Kaby Lake, dvmmrtable false: off");
  expect(TABLE::Choose(false, false, "NVIDIA Corporation", rtx) == TABLE::Why::NOT_MEASURED,
         "NVIDIA, not asked: every term computed");
  expect(TABLE::Choose(true, true, "NVIDIA Corporation", rtx) == TABLE::Why::ASKED_ON, "NVIDIA, dvmmrtable true: on");
  expect(TABLE::Used(TABLE::Why::ASKED_ON) && TABLE::Used(TABLE::Why::LIGHTER_HERE) &&
             !TABLE::Used(TABLE::Why::ASKED_OFF) && !TABLE::Used(TABLE::Why::NOT_MEASURED),
         "the table used where asked for or lighter, and only there");

  // ---- in the source
  const std::string bridge = Read("xbmc/cores/VideoPlayer/VideoRenderers/DVBridgeGLES.cpp");
  const std::string advanced = Read("xbmc/settings/AdvancedSettings.cpp");
  const std::string render = Read("tools/dvbridge/dvbridge_render.c");
  expect(!bridge.empty() && !advanced.empty() && !render.empty(), "the sources read");
  expect(Count(bridge, "TABLE::Choose(advanced->m_videoDVMmrTableAsked, advanced->m_videoDVMmrTable,\n"
                       "                                      GLText(GL_VENDOR), GLText(GL_RENDERER));") == 1,
         "the choice made with what advancedsettings.xml says and the GL strings of the GPU");
  expect(Count(bridge, "dvbridge_render_use_mmr_table(m_renderer, TABLE::Used(why));") == 1 &&
             Count(bridge, "dvbridge_render_use_mmr_table(m_renderer") == 1,
         "the choice put into the renderer, either way, and nowhere else");
  expect(Count(bridge, "  UseMmrTableSetting();\n") == 2, "for the renderer of native output and of HDR10 output");
  expect(Count(advanced, "  m_videoDVMmrTableAsked = false;\n") == 1 &&
             Count(advanced, "    if (XMLUtils::GetBoolean(pElement, \"dvmmrtable\", m_videoDVMmrTable))\n"
                             "      m_videoDVMmrTableAsked = true;\n") == 1,
         "advancedsettings.xml says something only where it has the element");
  expect(Count(render, "    ref->mmr_table = false;\n") == 1,
         "the reference of a check of the bytes computes every term");

  std::printf(failed ? "FAILED (%d)\n" : "PASSED\n", failed);
  return failed ? 1 : 0;
}
