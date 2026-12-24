/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * The files of corrections: text of ArgyllCMS (.ccss, .ccmx: CGATS, ANSI CGATS.17) and the binary one of the software of
 * the i1Display Pro (.edr). Nothing here is taken from the size, the count or the names that a file says without being
 * looked at.
 */
#include "correction.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* what a correction may have, whichever file it comes in */
#define FIRST_NM 300.0
#define LAST_NM 1100.0

static bool fail(const char** why, const char* text)
{
  *why = text;
  return false;
}

void correction_free(struct correction* c)
{
  free(c->spectra);
  c->spectra = NULL;
  c->count = 0;
}

/* the words of a file, in one line that can be printed: anything else than a printable ASCII character is a space */
static void words(char* out, size_t room, const char* text, size_t size)
{
  size_t n = 0;
  for (size_t i = 0; i < size && text[i] && n + 1 < room; ++i)
  {
    const char c = text[i] > 0x20 && text[i] < 0x7f && text[i] != '"' ? text[i] : ' ';
    if (c == ' ' && (n == 0 || out[n - 1] == ' '))
      continue;
    out[n++] = c;
  }
  while (n > 0 && out[n - 1] == ' ')
    --n;
  out[n] = 0;
}

/* Whether spectra say what a display's do: there are three or more, they reach across what the eye sees, they are light
   and not all the same */
static bool light(struct correction* c, const char** why)
{
  if (c->count < 3)
    return fail(why, "it has fewer than three spectra");
  double most = 0.0;
  for (int k = 0; k < c->count; ++k)
  {
    const xspect* s = &c->spectra[k];
    if (s->spec_n < 24 || s->spec_wl_short > 420.0 || s->spec_wl_long < 700.0)
      return fail(why, "its spectra do not go from 420 to 700 nm");
    double all = 0.0, under = 0.0, top = 0.0;
    for (int i = 0; i < s->spec_n; ++i)
    {
      if (!isfinite(s->spec[i]))
        return fail(why, "one of its values is not a number");
      if (s->spec[i] > 0.0)
        all += s->spec[i];
      else
        under -= s->spec[i];
      top = fmax(top, fabs(s->spec[i]));
    }
    /* (the noise of a spectrometer goes a little under zero) */
    if (!(all > 0.0) || under > 0.1 * all || top > 1e9 || top < 1e-12)
      return fail(why, "one of its spectra is not light");
    most = fmax(most, all);
  }
  /* Three of them have to be of different colours: their XYZ must not be in a plane */
  double best = 0.0;
  double(*xyz)[3] = malloc((size_t)c->count * sizeof *xyz);
  if (!xyz)
    return fail(why, "there is no memory");
  for (int k = 0; k < c->count; ++k)
  {
    spectrum_to_xyz(&c->spectra[k], NULL, xyz[k]);
    const double size = fabs(xyz[k][0]) + fabs(xyz[k][1]) + fabs(xyz[k][2]);
    for (int i = 0; i < 3; ++i)
      xyz[k][i] = size > 0.0 ? xyz[k][i] / size : 0.0;
  }
  for (int a = 0; a < c->count; ++a)
    for (int b = a + 1; b < c->count; ++b)
      for (int d = b + 1; d < c->count; ++d)
        best = fmax(best, fabs(xyz[a][0] * (xyz[b][1] * xyz[d][2] - xyz[b][2] * xyz[d][1]) -
                               xyz[a][1] * (xyz[b][0] * xyz[d][2] - xyz[b][2] * xyz[d][0]) +
                               xyz[a][2] * (xyz[b][0] * xyz[d][1] - xyz[b][1] * xyz[d][0])));
  free(xyz);
  return best > 0.01 ? true : fail(why, "its spectra are not those of three colours");
}

/* Whether a matrix is a correction: near enough to doing nothing that the meter is one, and that it is not upside down */
static bool correcting(double m[3][3], const char** why)
{
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      if (!isfinite(m[i][j]) || fabs(m[i][j]) > 5.0)
        return fail(why, "its matrix is not that of a correction");
  const double determinant = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                             m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  /* white, D65 */
  const double white[3] = {0.9505, 1.0, 1.0891};
  if (determinant < 0.1 || determinant > 10.0)
    return fail(why, "its matrix is not that of a correction");
  for (int i = 0; i < 3; ++i)
  {
    const double now = (m[i][0] * white[0] + m[i][1] * white[1] + m[i][2] * white[2]) / white[i];
    if (now < 0.5 || now > 2.0)
      return fail(why, "its matrix is not that of a correction");
  }
  return true;
}

/* ------------------------------------------------------------------------------------------------------------- CGATS */

struct text
{
  const char *at, *end;
};
struct token
{
  const char* text;
  size_t size;
  bool quoted;
  bool first; /* of its line */
};

/* The next word: what is between two blanks, or between two quotes of one line. A # begins what is not to be read. */
static bool next(struct text* t, struct token* out)
{
  bool first = false;
  for (;; ++t->at)
  {
    if (t->at >= t->end)
      return false;
    if (*t->at == '#')
      while (t->at < t->end && *t->at != '\n' && *t->at != '\r')
        ++t->at;
    if (t->at >= t->end)
      return false;
    if (*t->at == '\n' || *t->at == '\r')
      first = true;
    else if (*t->at != ' ' && *t->at != '\t')
      break;
  }
  out->first = first;
  out->quoted = *t->at == '"';
  if (out->quoted)
  {
    out->text = ++t->at;
    while (t->at < t->end && *t->at != '"' && *t->at != '\n' && *t->at != '\r')
      ++t->at;
    if (t->at >= t->end || *t->at != '"')
      return false;
    out->size = (size_t)(t->at++ - out->text);
    return true;
  }
  out->text = t->at;
  while (t->at < t->end && *t->at != ' ' && *t->at != '\t' && *t->at != '\n' && *t->at != '\r')
    ++t->at;
  out->size = (size_t)(t->at - out->text);
  return true;
}

static bool is(const struct token* t, const char* word)
{
  return t->size == strlen(word) && memcmp(t->text, word, t->size) == 0;
}

static bool number(const struct token* t, double* out)
{
  char text[40], *end;
  if (t->size == 0 || t->size >= sizeof text)
    return false;
  for (size_t i = 0; i < t->size; ++i)
    if (!strchr("0123456789+-.eE", t->text[i]) || t->text[i] == 0)
      return false;
  memcpy(text, t->text, t->size);
  text[t->size] = 0;
  *out = strtod(text, &end); /* (this program never leaves the locale "C") */
  return *end == 0 && isfinite(*out) && fabs(*out) < 1e12;
}

static bool whole(const struct token* t, int least, int most, int* out)
{
  double value;
  if (!number(t, &value) || value != floor(value) || value < least || value > most)
    return false;
  *out = (int)value;
  return true;
}

static bool read_cgats(const unsigned char* data, size_t size, struct correction* out, const char** why)
{
  struct text t = {(const char*)data, (const char*)data + size};
  struct token word, value;
  if (!next(&t, &word))
    return fail(why, "it is empty");
  out->matrix = is(&word, "CCMX");
  if (!out->matrix && !is(&word, "CCSS"))
    return fail(why, "it is neither a .ccss, a .ccmx nor an .edr");

  int bands = 0, fields = 0, sets = 0, base = 0;
  double first = 0.0, last = 0.0, norm = 1.0;
  int column[XSPECT_MAX_BANDS]; /* where each band, or X, Y and Z, is among the fields */
  bool xyz = false, format = false;

  /* the words before the values, each with what it says */
  for (;;)
  {
    if (!next(&t, &word))
      return fail(why, "it ends before its values");
    if (is(&word, "BEGIN_DATA"))
      break;
    if (is(&word, "BEGIN_DATA_FORMAT"))
    {
      if (format)
        return fail(why, "it has more than one table");
      format = true;
      if (fields == 0)
        return fail(why, "it does not say how many fields it has");
      const int wanted = out->matrix ? 3 : bands;
      if (!out->matrix && (bands < 2 || !(last > first) || first < FIRST_NM || last > LAST_NM))
        return fail(why, "it does not say which wavelengths it has");
      for (int i = 0; i < wanted; ++i)
        column[i] = -1;
      for (int f = 0;; ++f)
      {
        if (!next(&t, &word))
          return fail(why, "it ends before its values");
        if (is(&word, "END_DATA_FORMAT"))
        {
          if (f != fields)
            return fail(why, "it has not the fields that it says");
          break;
        }
        if (f >= fields)
          return fail(why, "it has not the fields that it says");
        for (int i = 0; i < wanted; ++i)
        {
          char name[16];
          if (out->matrix)
            snprintf(name, sizeof name, "XYZ_%c", "XYZ"[i]);
          else
            snprintf(name, sizeof name, "SPEC_%03d", (int)(first + i * (last - first) / (bands - 1) + 0.5));
          if (is(&word, name))
          {
            if (column[i] >= 0)
              return fail(why, "it has a field twice");
            column[i] = f;
            break;
          }
        }
      }
      for (int i = 0; i < wanted; ++i)
        if (column[i] < 0)
          return fail(why, "one of its fields is missing");
      continue;
    }
    if (word.quoted || !next(&t, &value) || value.first)
      return fail(why, "it is not written as such a file is");
    if (is(&word, "NUMBER_OF_FIELDS"))
    {
      if (!whole(&value, 1, XSPECT_MAX_BANDS + 8, &fields))
        return fail(why, "it has too many fields");
    }
    else if (is(&word, "NUMBER_OF_SETS"))
    {
      if (!whole(&value, 1, CORRECTION_MOST_SPECTRA, &sets))
        return fail(why, "it has too many spectra");
    }
    else if (is(&word, "SPECTRAL_BANDS"))
    {
      if (format || !whole(&value, 2, XSPECT_MAX_BANDS, &bands))
        return fail(why, "it has too many bands");
    }
    else if (is(&word, "SPECTRAL_START_NM") || is(&word, "SPECTRAL_END_NM") || is(&word, "SPECTRAL_NORM"))
    {
      double* where = is(&word, "SPECTRAL_START_NM") ? &first : is(&word, "SPECTRAL_END_NM") ? &last : &norm;
      if (format || !number(&value, where))
        return fail(why, "it does not say which wavelengths it has");
    }
    else if (is(&word, "DISPLAY_TYPE_BASE_ID"))
    {
      if (!whole(&value, 0, 1000, &base))
        return fail(why, "it is made over a kind of display that is none");
    }
    else if (is(&word, "COLOR_REP"))
      xyz = is(&value, "XYZ");
    else if (is(&word, "INSTRUMENT"))
      words(out->instrument, sizeof out->instrument, value.text, value.size);
    else if (is(&word, "DISPLAY") || (is(&word, "TECHNOLOGY") && !out->name[0]))
      words(out->name, sizeof out->name, value.text, value.size);
    /* (any other says nothing that the readings need) */
  }

  if (!format || sets == 0)
    return fail(why, "it does not say what its values are");
  if (out->matrix ? sets != 3 || !xyz : !(norm > 0.0))
    return fail(why, out->matrix ? "it is not a matrix of XYZ" : "its scale is not one");
  if (!out->matrix)
  {
    out->spectra = calloc((size_t)sets, sizeof *out->spectra);
    if (!out->spectra)
      return fail(why, "there is no memory");
    out->count = sets;
  }
  out->base = base;

  for (int s = 0; s < sets; ++s)
  {
    if (!out->matrix)
      XSPECT_SET_INFO(&out->spectra[s], bands, first, last, 1.0);
    for (int f = 0; f < fields; ++f)
    {
      if (!next(&t, &word) || is(&word, "END_DATA"))
        return fail(why, "it has fewer values than it says");
      for (int i = 0; i < (out->matrix ? 3 : bands); ++i)
      {
        double v;
        if (column[i] != f)
          continue;
        if (!number(&word, &v))
          return fail(why, "one of its values is not a number");
        if (out->matrix)
          out->m[s][i] = v;
        else
          out->spectra[s].spec[i] = v / norm;
      }
    }
  }
  if (!next(&t, &word) || !is(&word, "END_DATA"))
    return fail(why, "it has more values than it says");
  if (next(&t, &word))
    return fail(why, "it has more than one table");
  return out->matrix ? correcting(out->m, why) : light(out, why);
}

/* --------------------------------------------------------------------------------------------------------------- .edr */
/* All little endian. A header of 600 bytes; then each spectrum: 128 bytes ("DISPLAY DATA"), 28 ("SPECTRAL DATA", its
   count at 0x10) and its values, in W/nm/m2; then, or not, 92 ("CORRECTION DATA", its count at 0x50) and by how much
   each value is to be multiplied, from 380 nm on. (What ArgyllCMS found out of them, spectro/oemarch.c.) */

static uint32_t le32(const unsigned char* p)
{
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static double le_double(const unsigned char* p)
{
  const uint64_t bits = (uint64_t)le32(p + 4) << 32 | le32(p);
  double value;
  memcpy(&value, &bits, sizeof value);
  return value;
}

static bool read_edr(const unsigned char* data, size_t size, struct correction* out, const char** why)
{
  enum { HEADER = 600, SET = 128 + 28, CORRECTION = 92 };
  if (size < HEADER)
    return fail(why, "it is cut short");
  const uint32_t sets = le32(data + 0x164);
  const double first = le_double(data + 0x230), last = le_double(data + 0x238), step = le_double(data + 0x240);
  if (sets < 3 || sets > CORRECTION_MOST_SPECTRA)
    return fail(why, "it has fewer than three spectra, or too many");
  if ((data[0x22e] | data[0x22f] << 8) != 1)
    return fail(why, "it has no spectra");
  if (!(first >= FIRST_NM && last <= LAST_NM && last > first && step >= 0.5 && step <= 20.0))
    return fail(why, "it does not say which wavelengths it has");
  const int bands = (int)(1.5 + (last - first) / step);
  if (bands < 2 || bands > XSPECT_MAX_BANDS)
    return fail(why, "it has too many bands");

  words(out->name, sizeof out->name, (const char*)data + 0x60, 0x100);
  out->spectra = calloc(sets, sizeof *out->spectra);
  if (!out->spectra)
    return fail(why, "there is no memory");
  out->count = (int)sets;

  size_t at = HEADER;
  for (uint32_t s = 0; s < sets; ++s)
  {
    if (size - at < SET + (size_t)bands * 8)
      return fail(why, "it is cut short");
    if (memcmp(data + at, "DISPLAY DATA", 13) != 0 || memcmp(data + at + 128, "SPECTRAL DATA", 14) != 0 ||
        le32(data + at + 128 + 0x10) != (uint32_t)bands)
      return fail(why, "it is not written as such a file is");
    at += SET;
    XSPECT_SET_INFO(&out->spectra[s], bands, first, last, 1.0);
    for (int i = 0; i < bands; ++i, at += 8)
      out->spectra[s].spec[i] = 1000.0 * le_double(data + at);
  }
  if (size - at >= CORRECTION && memcmp(data + at, "CORRECTION DATA", 16) == 0)
  {
    const uint32_t count = le32(data + at + 0x50);
    at += CORRECTION;
    if ((count != 351 && count != 401) || size - at < (size_t)count * 8)
      return fail(why, "it is not written as such a file is");
    xspect by;
    XSPECT_SET_INFO(&by, (int)count, 380.0, 380.0 + (double)(count - 1), 1.0);
    for (uint32_t i = 0; i < count; ++i)
      by.spec[i] = le_double(data + at + 8 * i);
    for (uint32_t s = 0; s < sets; ++s)
      for (int i = 0; i < bands; ++i)
        out->spectra[s].spec[i] *= spectrum_at(&by, first + i * (last - first) / (bands - 1));
  }
  return light(out, why);
}

bool correction_read(const unsigned char* data, size_t size, struct correction* out, const char** why)
{
  memset(out, 0, sizeof *out);
  *why = "";
  bool good;
  if (size == 0 || size > CORRECTION_MOST_BYTES)
    good = fail(why, size ? "it is too large" : "it is empty");
  else if (size >= 10 && memcmp(data, "EDR DATA1", 10) == 0)
    good = read_edr(data, size, out, why);
  else
    good = read_cgats(data, size, out, why);
  if (!good)
    correction_free(out);
  else if (!out->name[0])
    strcpy(out->name, "?");
  return good;
}
