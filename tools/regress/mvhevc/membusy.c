// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Keeps the memory busy as a graphics card that shares it does: reads and writes of big buffers, past the caches, at
// a rate, for a time. Prints what it moved.
// usage: membusy <GB a second, reads and writes together> <seconds> [threads]
#include <emmintrin.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SIZE (192u << 20)
static double rate, seconds;
static int threads = 4;
static double Now(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}
static void* Run(void* result)
{
  char *from = aligned_alloc(4096, SIZE), *to = aligned_alloc(4096, SIZE);
  memset(from, 1, SIZE);
  memset(to, 2, SIZE);
  const double start = Now(), mine = rate * 1e9 / threads;
  double moved = 0;
  size_t at = 0;
  while (Now() - start < seconds)
  {
    // 1 MB at a time: as many read as written
    for (size_t i = 0; i < 1u << 20; i += 64, at += 64)
    {
      const __m128i* f = (const __m128i*)(from + at);
      __m128i* t = (__m128i*)(to + at);
      _mm_stream_si128(t, _mm_load_si128(f));
      _mm_stream_si128(t + 1, _mm_load_si128(f + 1));
      _mm_stream_si128(t + 2, _mm_load_si128(f + 2));
      _mm_stream_si128(t + 3, _mm_load_si128(f + 3));
    }
    if (at >= SIZE)
      at = 0;
    moved += 2.0 * (1u << 20);
    while (moved > mine * (Now() - start) && Now() - start < seconds)
      _mm_pause();
  }
  *(double*)result = moved / (Now() - start) / 1e9;
  return NULL;
}
int main(int c, char** v)
{
  if (c < 3)
    return 2;
  rate = atof(v[1]);
  seconds = atof(v[2]);
  if (c > 3)
    threads = atoi(v[3]);
  pthread_t t[64];
  double moved[64], sum = 0;
  for (int i = 0; i < threads; ++i)
    pthread_create(&t[i], NULL, Run, &moved[i]);
  for (int i = 0; i < threads; ++i)
  {
    pthread_join(t[i], NULL);
    sum += moved[i];
  }
  printf("membusy: %.1f GB/s of %.1f asked\n", sum, rate);
  return 0;
}
