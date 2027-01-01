// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// sync_landing_test.cpp: where a correction of the sync of a passthrough stream lands
// (xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAESyncLanding.h of the Kodi tree), by a model of the correction of
// CActiveAE::SyncStream() in passthrough: ahead, a pause as long as the error (pause_burst_ms), of AC-3 and E-AC-3 the
// nearest whole number of audio blocks (3.1: SMPTE ST 340, CAEStreamInfo::GetPauseStep()), at most a packet each; behind, a packet left out while the stream is behind and not landed (RawLeaveOut()), the pause
// then taking what that left ahead. For every start from 1 s behind to 1 s ahead, in steps of 0.37 ms, for TrueHD
// (20 ms, its errors scaled by TRUEHD_SYNC_ERROR_SCALE as SyncStream() has them), E-AC-3 (32 ms), AC-3 (32 ms), DTS
// (10.7 ms) and DTS-HD (10.7 ms): the correction ends, and lands within a millisecond either way, or within half a block
// where the pauses are whole blocks, and those pauses are whole blocks all together (up to 1.2.3 anywhere
// within 30 ms: the owner's TrueHD kept -26, -15 or -13 ms for a whole film; the 1.2.3 test builds within half a
// packet behind: his E-AC-3 kept -15 ms); and where ActiveAE.cpp takes it (in the source). Prints a line per failed
// check and PASSED or FAILED (n) last.
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAESyncLanding.h"
#include "cores/AudioEngine/Utils/TrueHDSyncScale.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using AE::TRUEHD_SYNC_ERROR_SCALE;

static int failed = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

namespace
{
struct Landing
{
  bool ended = false;
  double residual = 0.0; // unscaled, ms
  int steps = 0;
  int dropped = 0; // packets left out
  double paused = 0.0; // ms
};

// the correction of SyncStream() in passthrough, one packet of the stream at a time
Landing Correct(double errorMs, double packetMs, double scale, double stepMs = 0.0)
{
  Landing l;
  double error = errorMs * scale;
  const double packet = packetMs * scale;
  while (l.steps < 1000)
  {
    if (AE::SYNC::RawLanded(error, scale, stepMs))
    {
      l.ended = true;
      break;
    }
    ++l.steps;
    if (error > 0)
    {
      double pause = AE::SYNC::RawPause(error / scale, stepMs); // pause_burst_ms
      if (error / scale > packetMs)
        pause = packetMs;
      error -= pause * scale;
      l.paused += pause;
    }
    else if (AE::SYNC::RawLeaveOut(error, scale, stepMs))
    {
      error += packet;
      ++l.dropped;
    }
  }
  l.residual = error / scale;
  return l;
}

std::string Read(const std::string& path)
{
  std::ifstream f(path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
} // namespace

int main()
{
  struct Format
  {
    const char* name;
    double packet;
    double scale;
    double step; // what its pauses are a whole number of, ms
  };
  constexpr double BLOCK = 256.0 / 48.0;
  const Format formats[] = {{"TrueHD", 20.0, TRUEHD_SYNC_ERROR_SCALE, 0.0},
                            {"E-AC-3", 32.0, 1.0, BLOCK},
                            {"AC-3", 32.0, 1.0, BLOCK},
                            {"E-AC-3 at 44.1 kHz", 1536 / 44.1, 1.0, 256 / 44.1},
                            {"DTS", 512.0 / 48.0, 1.0, 0.0},
                            {"DTS-HD", 512.0 / 48.0, 1.0, 0.0}};
  for (const Format& f : formats)
  {
    double worstAhead = 0.0, worstBehind = 0.0;
    int stuck = 0, extra = 0, broken = 0;
    for (double e = -1000.0; e <= 1000.0; e += 0.37)
    {
      const Landing l = Correct(e, f.packet, f.scale, f.step);
      if (!l.ended)
        ++stuck;
      if (f.step > 0 && std::fabs(l.paused / f.step - std::round(l.paused / f.step)) > 1e-6)
        ++broken;
      worstAhead = std::max(worstAhead, l.residual);
      worstBehind = std::min(worstBehind, l.residual);
      // behind: never more packets left out than cover the error (the last one's remainder a pause
      // takes)
      if (e < 0 && l.dropped > static_cast<int>(std::ceil(-e / f.packet)))
        ++extra;
    }
    const std::string n = f.name;
    expect(stuck == 0, n + ": every correction ends (" + std::to_string(stuck) + " did not)");
    // (a hair for the rounding of a block that is no whole number of ms)
    const double within = f.step > 0 ? f.step / 2 + 0.01 : 1.0;
    expect(worstAhead < within, n + ": ahead it lands within " + std::to_string(within) + " ms (" + std::to_string(worstAhead) + ")");
    expect(-worstBehind < within, n + ": behind it lands within " + std::to_string(within) + " ms (" + std::to_string(worstBehind) + ")");
    expect(broken == 0, n + ": its pauses are whole blocks (" + std::to_string(broken) + " are not)");
    expect(extra == 0, n + ": behind, no packet left out beyond the error (" + std::to_string(extra) + " starts)");
    std::printf("%s: from 1 s behind to 1 s ahead, lands between %.2f and %.2f ms (up to 1.2.3: -30 to +30; the "
                "1.2.3 test builds: -%.2f to +1)\n",
                f.name, worstBehind, worstAhead, f.packet / 2);
  }
  // the owner's starts: TrueHD 426, 453 and 935 ms behind, 51 ahead; E-AC-3 495 behind (it kept -15 ms in the 1.2.3
  // test builds); DTS-HD 92 and 388 behind (it kept -4)
  expect(std::fabs(Correct(-426.0, 20.0, TRUEHD_SYNC_ERROR_SCALE).residual) < 1.0, "TrueHD 426 ms behind: within 1 ms");
  expect(std::fabs(Correct(-453.0, 20.0, TRUEHD_SYNC_ERROR_SCALE).residual) < 1.0, "TrueHD 453 ms behind: within 1 ms");
  expect(std::fabs(Correct(-935.0, 20.0, TRUEHD_SYNC_ERROR_SCALE).residual) < 1.0, "TrueHD 935 ms behind: within 1 ms");
  expect(Correct(51.0, 20.0, TRUEHD_SYNC_ERROR_SCALE).residual < 1.0, "TrueHD 51 ms ahead: within 1 ms, not +11");
  {
    const Landing l = Correct(-495.0, 32.0, 1.0, BLOCK);
    expect(std::fabs(l.residual) < BLOCK / 2 && l.dropped == 16,
           "E-AC-3 495 ms behind: 16 packets left out and a pause, within half a block, not -15 (" +
               std::to_string(l.residual) + ", " + std::to_string(l.dropped) + " left out)");
  }
  expect(std::fabs(Correct(-92.0, 512.0 / 48.0, 1.0).residual) < 1.0, "DTS-HD 92 ms behind: within 1 ms");
  expect(std::fabs(Correct(-388.0, 512.0 / 48.0, 1.0).residual) < 1.0, "DTS-HD 388 ms behind: within 1 ms, not -4");
  // a stream already within a millisecond is left alone: no packet left out, no pause
  expect(Correct(-0.9, 32.0, 1.0).steps == 0 && Correct(0.9, 32.0, 1.0).steps == 0,
         "within a millisecond: nothing done");
  // half a block of E-AC-3 either way is where it lands: to go on from there would never end
  expect(Correct(BLOCK / 2, 32.0, 1.0, BLOCK).ended && Correct(-BLOCK / 2, 32.0, 1.0, BLOCK).steps == 0,
         "E-AC-3 half a block off: it ends there");
  // the errors of issue #75 after a seek, of 3.0.1, where a pause of 70 ms went out: whole blocks
  expect(std::fabs(Correct(70.24, 32.0, 1.0, BLOCK).paused - 13 * BLOCK) < 1e-6, "E-AC-3 70.24 ms ahead: 13 blocks");
  // Pauses of the viewer one after the other: the sound that each finds is off by what the ones before left, and what is
  // left never adds up. The sound comes late at some of them (below 0: the device holds more than the pause was to be)
  {
    double off = 2.4, true_ = 2.4, worst = 0.0, exact = 0.0;
    bool whole = true, late = false;
    unsigned seed = 75;
    for (int i = 0; i < 100000; ++i)
    {
      seed = seed * 1103515245u + 12345u;
      const double ms = static_cast<double>((seed >> 8) % 400000) / 1000.0 - (i % 50 == 7 ? 6.0 : 0.0);
      const AE::SYNC::Paused p = AE::SYNC::RawPauseAfter(ms, off, BLOCK);
      true_ += ms - p.ms; // (a pause that is too short leaves the sound ahead)
      off = p.offMs;
      whole &= p.ms >= 0.0 && std::fabs(p.ms / BLOCK - std::round(p.ms / BLOCK)) < 1e-6;
      late |= ms + off < 0.0;
      exact = std::max(exact, std::fabs(off - true_));
      if (ms > 6.0)
        worst = std::max(worst, std::fabs(true_));
    }
    expect(late && whole && worst < BLOCK / 2 + 0.01 && exact < 1e-6,
           "E-AC-3, 100000 pauses: whole blocks, and never further off than half a block (" + std::to_string(worst) + ")");
    const AE::SYNC::Paused none = AE::SYNC::RawPauseAfter(-20.0, 1.0, BLOCK);
    expect(none.ms == 0.0 && std::fabs(none.offMs + 19.0) < 1e-9, "late by more than a pause can put back: none, and it is known");
    const AE::SYNC::Paused dts = AE::SYNC::RawPauseAfter(123.4, 0.6, 0.0);
    expect(std::fabs(dts.ms - 124.0) < 1e-9 && std::fabs(dts.offMs) < 1e-9, "of any length, a pause leaves nothing");
  }
  // a resume is put back from 10 ms, ahead or behind (the noise of the average)
  expect(AE::SYNC::RAW_RESUME_CHECK_MS == 10.0, "a resume is put back from 10 ms");
  // where ActiveAE.cpp takes it
  const std::string ae = Read(std::string(KODI_TREE) + "/xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp");
  expect(ae.find("    return AE::SYNC::RawLanded(e, scale, pauseStep);") != std::string::npos &&
             ae.find("          ret->pkt->pause_burst_ms = AE::SYNC::RawPause(error / scale, pauseStep);") !=
                 std::string::npos &&
             ae.find("const double pauseStep = m_mode == MODE_RAW ? stream->m_format.m_streamInfo.GetPauseStep() : 0.0;") !=
                 std::string::npos,
         "ActiveAE.cpp: a passthrough correction lands as ActiveAESyncLanding.h says");
  expect(ae.find("          stream->m_rawOffMs = error / scale; // (Hades)") != std::string::npos &&
             ae.find("? std::exchange(stream->m_rawOffMs, std::nullopt)") != std::string::npos,
         "ActiveAE.cpp: what a correction left goes to the next resume");
  expect(ae.find("        if (AE::SYNC::RawLeaveOut(error, scale, pauseStep))") != std::string::npos &&
             ae.find("-error > stream->m_format.m_streamInfo.GetDuration() * scale / 2") == std::string::npos,
         "ActiveAE.cpp: a packet is left out while the stream is behind, not only beyond half a packet");
  expect(ae.find("    if (landed(error))") != std::string::npos &&
             ae.find("if (fabs(error) < 30 * scale)") == std::string::npos,
         "ActiveAE.cpp: the end of a correction asks landed(), not 30 ms");
  expect(ae.find("        stream->m_rawAdjusting = !landed(error);") != std::string::npos,
         "ActiveAE.cpp: a start out of where it lands is corrected and said");
  expect(ae.find("resumeOff = fabs(error) >= AE::SYNC::RAW_RESUME_CHECK_MS * scale;") != std::string::npos,
         "ActiveAE.cpp: a resume is checked from 10 ms");
  expect(ae.find("        stream->m_rawLandedAt = error / scale;") != std::string::npos &&
             // (1.3: the line says a PCM stream placed at its start too)
             ae.find("\"ActiveAE::SyncStream - the {} measured after its correction: {:+.{}f} ms against \"") !=
                 std::string::npos &&
             ae.find("m_mode == MODE_RAW ? StringUtils::Format(\"passthrough stream ({})\",") != std::string::npos,
         "ActiveAE.cpp: the first average after a correction is said against where it was reckoned");
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("PASSED\n");
  return failed ? 1 : 0;
}
