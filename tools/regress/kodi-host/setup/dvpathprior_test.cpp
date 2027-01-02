// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades: after an update of the build or of the driver, the first Dolby Vision video starts from what the last build
// found with the same GPU (xbmc/windowing/gbm/DVPathChoice.h: DVPathGpu(), CDVPathMemory::Prior()), not from the
// defaults: on the integrated GPU of a Ryzen 9 7950X3D a FEL stream drawn directly (the default) takes 35 to 37 ms of
// the 41.7 of a refresh, composed 30, and the first video after every update stuttered until the two ways had been
// compared again (README, "Known limits"). Checked: the GPU of real GL_RENDERER strings of Mesa (radeonsi, iris, zink,
// llvmpipe) and NVIDIA with their versions changed, the memory with entries of two GPUs and of Hades up to 1.1 (no
// gpu), what a new build is given, and a CDVPathChoice that recalls it: composed from its first frame. With -DOLD_RULE
// the test carries the rule of 1.1 (nothing for a key that has nothing), which must fail.
// Since 3.0 also the fidelity step-down levels (DVStepDown.h) that another build found: a GPU that went down with the
// shaders of that one starts at its level, and goes back up as far as the lighter ones of this build let it.
#include "DVPathChoice.h"
#include "DVStepDown.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using namespace KODI::WINDOWING::GBM;

static int fails = 0;
static int checks = 0;

static void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++fails;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

// what a new session of a build is given for a key (DVPathRecall(): its own, else the prior of its GPU)
static bool Given(const std::string& all, uint64_t key, uint64_t gpu, std::string& plain, std::string& layered)
{
  if (CDVPathMemory::Get(all, key, plain, layered))
    return true;
#ifdef OLD_RULE
  (void)gpu;
  return false;
#else
  return CDVPathMemory::Prior(all, gpu, plain, layered);
#endif
}

// ---- a film of ten minutes at 23.976 Hz on a GPU whose frames take what \p ms says for each level, k times
struct Film
{
  int first = -1; // the level of its first frame ...
  int last = -1; // ... and of its last one
  int late = 0; // frames that did not fit in their refresh
  int ups = 0; // changes to a level above
  int up = -1; // ... and the picture that it first went up after
};

static Film Play(CDVStepDown& steps, const double (&ms)[CDVStepDown::LEVELS], double k)
{
  constexpr uint64_t FORMAT = (UINT64_C(1) << 63) | 4096;
  constexpr unsigned int LADDER = 15;
  constexpr double PERIOD = 1001.0 / 24.0;
  constexpr auto PACE = CDVStepDown::Pace::WAITING;
  Film film;
  steps.Restart();
  for (int n = 0; n < 24 * 600; ++n)
  {
    const int level = steps.Draw(FORMAT, LADDER).level;
    if (film.first < 0)
      film.first = level;
    film.last = level;
    const double took = ms[level] * k * (1.0 + 0.01 * ((n * 7) % 5 - 2));
    const bool late = took > 0.8 * PERIOD;
    film.late += late;
    const auto step = steps.Measured(FORMAT, level, took, PERIOD, PACE, false, true, LADDER);
    if (step.changed && step.to < step.from && ++film.ups == 1)
      film.up = n;
    steps.Presented(FORMAT, level, late, PACE, LADDER);
  }
  film.last = steps.Draw(FORMAT, LADDER).level;
  return film;
}

static std::string Say(const Film& f)
{
  return "from level " + std::to_string(f.first) + " to " + std::to_string(f.last) + ", " + std::to_string(f.late) +
         " late, up " + std::to_string(f.ups) + " times, the first at picture " + std::to_string(f.up);
}

static void Levels()
{
  // a FEL picture in Low-Latency at the levels 0 to 3, in ms, measured on the integrated GPU of a Ryzen 9 7950X3D by
  // D3D12 with the shaders of 2.0 and with those of 3.0 (the quickest picture of each level, with derivatives in place
  // of the quad operations that D3D12 lacks); \p k is how many times slower the GPU of the check is
  constexpr double BEFORE[] = {12.38, 11.81, 11.46, 7.84};
  constexpr double NOW[] = {8.93, 9.06, 9.18, 7.52};
  const auto kept = [&](double k)
  {
    CDVStepDown old;
    const Film film = Play(old, BEFORE, k);
    Check(film.last == 3, "with the shaders of before that GPU ends at level 3: " + Say(film));
    return old.Known();
  };
  {
    // it went down with the shaders of before, and with those of now it keeps up at the faithful picture
    const std::string known = kept(3.0);
    CDVStepDown steps;
    Check(steps.Recall(known, true), "the levels of another build are taken: '" + known + "'");
    const Film film = Play(steps, NOW, 3.0);
    Check(film.first == 3 && film.last == 0 && film.late == 0, "back to the faithful picture: " + Say(film));
    // (3.1.1: what the levels took with the shaders of before would hold it at level 3 until they are measured again, a
    // minute later)
    Check(film.up >= 0 && film.up < 24 * 15, "... and on its way in the first seconds: " + Say(film));
    // ... also in a later session of this build, when no film of that format was played in the first one
    CDVStepDown first;
    first.Recall(known, true);
    CDVStepDown second;
    Check(second.Recall(first.Known()), "kept by this build before it is played: '" + first.Known() + "'");
    const Film later = Play(second, NOW, 3.0);
    Check(later.first == 3 && later.last == 0 && later.late == 0 && later.up < 24 * 15,
          "back in a later session: " + Say(later));
    // what this build found itself is taken with its times, as before
    CDVStepDown own;
    Check(own.Recall(known) && own.Known() == known, "of this build, the times too: '" + own.Known() + "'");
  }
  {
    // no room to spare at its level: it stays there, and no frame is late for a trial
    CDVStepDown steps;
    steps.Recall(kept(4.0), true);
    const Film film = Play(steps, NOW, 4.0);
    Check(film.first == 3 && film.last == 3 && film.late == 0 && film.ups == 0, "it stays: " + Say(film));
  }
  {
    // room to spare, and the level above does not keep up: tried once, for no more than a window and what is left out
    // after a change, and what was measured is kept
    CDVStepDown steps;
    steps.Recall(kept(3.75), true);
    const Film film = Play(steps, NOW, 3.75);
    Check(film.last == 3 && film.ups == 1 && film.late > 0 && film.late <= 60, "tried once: " + Say(film));
    CDVStepDown second;
    second.Recall(steps.Known());
    const Film later = Play(second, NOW, 3.75);
    Check(later.last == 3 && later.ups == 0 && later.late == 0, "not tried again: " + Say(later));
  }
  // the window system says which of the two it is
  std::ifstream file(KODI_TREE "/xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  const std::string source{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  Check(source.find("elsewhere = !CDVPathMemory::Get(all, m_dvPathKey, texts[0], texts[1]);") != std::string::npos &&
            source.find("m_dvStep.Kept()[layered].Recall(steps[layered], elsewhere)") != std::string::npos,
        "the window system tells the levels of another build from its own");
}

int main()
{
  // ---- the GPU of a GL_RENDERER, for any build
  const struct
  {
    const char* renderer;
    const char* gpu;
  } gpus[] = {
      {"AMD Radeon Graphics (radeonsi, raphael_mendocino, LLVM 21.1.8, DRM 3.64, 7.3.5)",
       "AMD Radeon Graphics (radeonsi, raphael_mendocino)"},
      {"AMD Radeon Graphics (radeonsi, raphael_mendocino, LLVM 22.1.0, DRM 3.66, 7.4.0-rc4)",
       "AMD Radeon Graphics (radeonsi, raphael_mendocino)"},
      {"AMD Radeon RX 550 / 550 Series (radeonsi, polaris12, ACO, DRM 3.64, 7.3.5)",
       "AMD Radeon RX 550 / 550 Series (radeonsi, polaris12, ACO)"},
      {"Mesa Intel(R) Graphics (ADL GT2)", "Mesa Intel(R) Graphics (ADL GT2)"},
      {"Mesa Intel(R) Arc(TM) B570 Graphics (BMG G21)", "Mesa Intel(R) Arc(TM) B570 Graphics (BMG G21)"},
      {"NVIDIA GeForce RTX 4080 SUPER/PCIe/SSE2", "NVIDIA GeForce RTX 4080 SUPER/PCIe/SSE2"},
      {"llvmpipe (LLVM 21.1.8, 256 bits)", "llvmpipe (256 bits)"},
      {"zink Vulkan 1.4(llvmpipe (LLVM 21.1.8, 256 bits) (MESA_LLVMPIPE))",
       "zink Vulkan 1.4(llvmpipe (LLVM 21.1.8, 256 bits) (MESA_LLVMPIPE))"},
      {"", ""},
      {"odd (", "odd ("},
  };
  for (const auto& g : gpus)
    Check(DVPathGpu(g.renderer) == g.gpu,
          std::string("GPU of '") + g.renderer + "': '" + DVPathGpu(g.renderer) + "', '" + g.gpu + "' expected");
  Check(DVPathGpu("AMD Radeon Graphics (radeonsi, raphael_mendocino, LLVM 21.1.8, DRM 3.64, 7.3.5)") !=
            DVPathGpu("AMD Radeon Graphics (radeonsi, phoenix, LLVM 21.1.8, DRM 3.64, 7.3.5)"),
        "two chips are two GPUs");

  // ---- the memory
  const uint64_t gpuA = DVPathKey("gpu\n" + DVPathGpu("AMD Radeon Graphics (radeonsi, raphael_mendocino, LLVM 21.1.8, "
                                                        "DRM 3.64, 7.3.5)"));
  const uint64_t gpuB = DVPathKey("gpu\nNVIDIA GeForce RTX 4080 SUPER/PCIe/SSE2");
  const uint64_t a11 = DVPathKey("AMD ... 1.1"), a12 = DVPathKey("AMD ... 1.2"), a13 = DVPathKey("AMD ... next");
  const uint64_t b11 = DVPathKey("NVIDIA ... 1.1");
  // the AMD GPU found composed for FEL streams (30 ms) on one build; the NVIDIA one direct on another
  std::string all = CDVPathMemory::Put("", a11, gpuA, "", "s0,3000");
  all = CDVPathMemory::Put(all, b11, gpuB, "s1,800", "s1,900");
  std::string plain, layered;
  Check(CDVPathMemory::Get(all, a11, plain, layered) && plain.empty() && layered == "s0,3000",
        "the key of a build gives what it put: '" + all + "'");
  Check(!CDVPathMemory::Get(all, a12, plain, layered), "the key of another build has nothing of its own");
  // a new build of the AMD PC
  Check(Given(all, a12, gpuA, plain, layered) && layered == "s0,3000",
        "a new build of the same GPU is given what the last one found");
  Check(!Given(all, DVPathKey("other"), DVPathKey("gpu\nanother GPU"), plain, layered),
        "another GPU is given nothing");
  {
    // ... and draws its first FEL frames composed (the default would be direct, the slower way there)
    std::string p, l;
    CDVPathChoice fresh;
    const bool given = Given(all, a12, gpuA, p, l) && fresh.Recall(l);
    Check(given && !fresh.Direct(), "the first frame of the new build is composed");
    CDVPathChoice none;
    Check(none.Direct(), "with nothing given the first frame would be drawn directly (the default)");
  }
  // what the new build finds replaces the old build's (the best prior for the next one), and keeps the other GPU
  all = CDVPathMemory::Put(all, a12, gpuA, "", "s0,2900");
  Check(!CDVPathMemory::Get(all, a11, plain, layered), "the old build of the same GPU is replaced: '" + all + "'");
  Check(CDVPathMemory::Get(all, b11, plain, layered) && plain == "s1,800", "the other GPU is kept");
  Check(Given(all, a13, gpuA, plain, layered) && layered == "s0,2900", "the next build is given the newest");

  // ---- entries of Hades up to 1.1 ("<key>=..."): read by their key, no prior for another key, kept beside new ones
  const std::string old = "0123456789abcdef=s1,900/s0,3100";
  Check(CDVPathMemory::Get(old, 0x0123456789abcdefULL, plain, layered) && layered == "s0,3100",
        "an entry of 1.1 is read by its key");
  Check(!CDVPathMemory::Prior(old, gpuA, plain, layered), "an entry of 1.1 is no prior");
  {
    const std::string both = CDVPathMemory::Put(old, a12, gpuA, "", "s0,2900");
    Check(both == CDVPathMemory::Put("", a12, gpuA, "", "s0,2900") + " " + old, "an entry of 1.1 is kept: '" + both + "'");
  }
  // ---- at most four entries, the last put first; what is not well formed is dropped
  {
    std::string m;
    for (int n = 0; n < 6; ++n)
      m = CDVPathMemory::Put(m, DVPathKey("k" + std::to_string(n)), DVPathKey("g" + std::to_string(n)), "s1,100", "");
    int entries = 1;
    for (char c : m)
      entries += c == ' ';
    Check(entries == 4, "four entries at most: " + std::to_string(entries));
    Check(CDVPathMemory::Get(m, DVPathKey("k5"), plain, layered) && !CDVPathMemory::Get(m, DVPathKey("k0"), plain, layered),
          "the newest kept, the oldest dropped");
    const std::string bad = "0123456789abcdef.0123=s1,1/ zz=1/2 0123456789abcdef.0123456789abcdeX=s1,1/ " + m;
    Check(CDVPathMemory::Put(bad, DVPathKey("k9"), DVPathKey("g9"), "s1,1", "").find("zz") == std::string::npos,
          "what is not well formed is dropped");
    Check(!CDVPathMemory::Prior("0123456789abcdef.0123=s1,1/", gpuA, plain, layered), "a short gpu is not read");
  }

  // ---- the two ways of drawing are compared but where the direct one is a part of the other: in the source transport,
  // which a frame of Low-Latency never goes out in, whatever the setting says
  Check(DVSourceWay(true, false, true), "a picture in the source transport is drawn directly without a comparison");
  Check(!DVSourceWay(true, true, true), "the two ways of Low-Latency are compared");
  Check(!DVSourceWay(false, false, true) && !DVSourceWay(true, false, false), "those of a converted picture too");

  Levels();

  std::printf("DVPATHPRIOR: %d checks, %d failed\n", checks, fails);
  if (fails)
    return 1;
  std::printf("DVPATHPRIOR-TEST PASSED\n");
  return 0;
}
