// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The memory clock of an NVIDIA card asked for by two at once (GpuClockHold.h, 3.0.1): the sound that goes out as it is
// (the setting for laptops, all clocks at their highest) and a video (no lower than those of rest). The driver keeps one
// lock: here it is this program, whose NVML has only what is asked last.
#include "cores/AudioEngine/Utils/GpuClockHold.h"

#include <cstdio>

using namespace AE::GPUHOLD;

static unsigned int low = 0, high = 0; // the lock of the driver; 0: none
extern "C"
{
int nvmlInit_v2() { return 0; }
int nvmlShutdown() { return 0; }
int nvmlDeviceGetHandleByPciBusId_v2(const char*, void** device) { return *device = &low, 0; }
int nvmlDeviceGetSupportedMemoryClocks(void*, unsigned int* count, unsigned int* clocks)
{
  const unsigned int all[] = {11501, 5001, 810, 405};
  if (!clocks)
    return *count = 4, 7;
  std::copy(all, all + 4, clocks);
  return 0;
}
int nvmlDeviceGetSupportedGraphicsClocks(void*, unsigned int, unsigned int* count, unsigned int* clocks)
{
  if (!clocks)
    return *count = 1, 7;
  return clocks[0] = 2500, 0;
}
int nvmlDeviceSetGpuLockedClocks(void*, unsigned int, unsigned int) { return 0; }
int nvmlDeviceResetGpuLockedClocks(void*) { return 0; }
int nvmlDeviceSetMemoryLockedClocks(void*, unsigned int from, unsigned int to) { return low = from, high = to, 0; }
int nvmlDeviceResetMemoryLockedClocks(void*) { return low = high = 0; }
}

static int failed = 0;
static void is(unsigned int from, unsigned int to, const char* what)
{
  if (low == from && high == to)
    return;
  ++failed;
  std::printf("FAIL: %s: %u to %u\n", what, low, high);
}

int main()
{
  const std::string card = "0000:01:00.0";
  CNvmlClocks sound(card, "", Kind::FULL, ""), video(card, "", Kind::FLOOR, ""), other("0000:02:00.0", "", Kind::FLOOR, "");
  video.Lock();
  is(5001, 11501, "a video alone");
  video.Unlock();
  is(0, 0, "and after it");
  sound.Lock();
  is(11501, 11501, "the sound alone");
  video.Lock();
  is(11501, 11501, "a video while the sound holds it: as high as before");
  video.Unlock();
  is(11501, 11501, "the video ends: the sound keeps it");
  sound.Unlock();
  is(0, 0, "and after both");
  video.Lock();
  sound.Lock();
  is(11501, 11501, "the sound over a video");
  sound.Unlock();
  is(5001, 11501, "the sound ends: the video keeps it above rest");
  sound.Lock();
  other.Lock();
  other.Unlock();
  video.Unlock();
  sound.Unlock();
  is(0, 0, "all let go, with another card between");
  std::printf(failed ? "FAILED (%d)\n" : "PASSED\n", failed);
  return failed ? 1 : 0;
}
