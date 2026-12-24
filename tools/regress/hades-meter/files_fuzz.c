/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What is read of a stranger, changed at random, with the sanitizers looking: files of corrections and descriptors of
 * USB. What is taken as good must be what it has to be.
 *   files_fuzz ROUNDS FILE...    (a name that ends in .usb is of descriptors)
 */
#include "correction.h"
#include "descriptors.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#undef fopen /* (no source of hades-meter can open a file: sa_config.h) */

static uint64_t g_state = 88172645463325252ull;
static uint64_t any(void)
{
  g_state ^= g_state << 13;
  g_state ^= g_state >> 7;
  return g_state ^= g_state << 17;
}

static void good(const struct correction* c)
{
  if (c->matrix ? c->spectra != NULL : c->count < 3 || c->count > CORRECTION_MOST_SPECTRA || !c->spectra)
    abort();
  for (const char* p = c->name; *p; ++p)
    if (*p < 0x20 || *p > 0x7e)
      abort();
  for (int i = 0; c->matrix && i < 9; ++i)
    if (!isfinite(c->m[i / 3][i % 3]))
      abort();
  for (int k = 0; k < c->count; ++k)
    for (int i = 0; i < c->spectra[k].spec_n; ++i)
      if (!isfinite(c->spectra[k].spec[i]) || c->spectra[k].spec_n > XSPECT_MAX_BANDS)
        abort();
}

int main(int count, char** names)
{
  static const char* const PIECES[] = {"\"", "\n", " ", "#", "-", "1e999", "nan", "BEGIN_DATA", "END_DATA", "BEGIN_DATA_FORMAT",
                                       "END_DATA_FORMAT", "NUMBER_OF_SETS", "NUMBER_OF_FIELDS", "SPECTRAL_BANDS", "0", "99999999999"};
  long taken = 0, rounds = atol(names[1]);
  for (int f = 2; f < count; ++f)
  {
    FILE* file = fopen(names[f], "rb");
    static unsigned char whole[CORRECTION_MOST_BYTES];
    const size_t size = file ? fread(whole, 1, sizeof whole, file) : 0;
    if (!size)
      return 2;
    fclose(file);
    const bool usb = strstr(names[f], ".usb") != NULL;
    for (long n = 0; n < rounds; ++n)
    {
      /* exactly as large as it is, for a byte beyond it to be seen */
      size_t now = any() % 4 ? size : any() % (size + 1);
      unsigned char* data = malloc(now + 16);
      memcpy(data, whole, now);
      for (uint64_t changes = any() % 6; now && changes; --changes)
      {
        /* most of what matters is near the beginning */
        const size_t at = any() % (any() % 2 && now > 700 ? 700 : now);
        const char* piece = PIECES[any() % (sizeof PIECES / sizeof PIECES[0])];
        switch (any() % 4)
        {
          case 0:
            data[at] = (unsigned char)any();
            break;
          case 1:
            data[at] ^= (unsigned char)(1u << any() % 8);
            break;
          case 2:
            memcpy(data + at, piece, strlen(piece) < now - at ? strlen(piece) : now - at);
            break;
          default: /* a piece of it is gone */
          {
            const size_t less = any() % (now - at < 40 ? now - at : 40);
            memmove(data + at, data + at + less, now - at - less);
            now -= less;
          }
        }
      }
      unsigned char* tight = malloc(now ? now : 1);
      memcpy(tight, data, now);
      free(data);
      if (usb)
      {
        struct usb_layout layout;
        if (descriptors_read(tight, now, &layout))
        {
          if (layout.in_packet < 1 || layout.out_packet < 0 || layout.in_packet > 1024 || layout.out_packet > 1024 ||
              layout.interface < 0 || layout.interface > 31)
            abort();
          ++taken;
        }
      }
      else
      {
        struct correction c;
        const char* why;
        if (correction_read(tight, now, &c, &why))
        {
          good(&c);
          correction_free(&c);
          ++taken;
        }
        else if (!*why || c.spectra)
          abort();
      }
      free(tight);
    }
  }
  printf("%ld changed at random, %ld of them taken\n", rounds * (count - 2), taken);
  return taken ? 0 : 3;
}
