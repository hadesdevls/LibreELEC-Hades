/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What a receiver says in words, in ours. Each brand, and each year of it, writes the same thing in its own way ("DD+",
 * "Dolby D+", "Dolby Digital Plus", "Dolby Audio - DD+"), so it is looked for what tells one from another and not for
 * whole texts.
 */
#include "near.h"

#include <string.h>

const char* const FORMATS[FORMATS_COUNT] = {
    "unknown", "none",   "analog",  "pcm",         "dd",    "ddp",      "ddp-atmos", "truehd",
    "truehd-atmos", "mat", "mat-atmos", "atmos",    "dts",   "dts-es",   "dts-96",    "dts-express",
    "dtshd",   "dtshd-hr", "dtshd-ma", "dtsx",      "imax",  "auro",     "aac",       "dsd"};

const char* const SPEAKERS[SPEAKERS_COUNT] = {"FL",  "FR",  "FC",  "LFE", "SL",  "SR",  "BL",  "BR", "BC",  "FLW",
                                              "FRW", "TFL", "TFR", "TSL", "TSR", "TBL", "TBR", "TC", "TFC", "LFE2"};

static bool letter(char c)
{
  return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '+' || c == ':';
}

/* In capitals, one space between words and at both ends, and of the rest only + and : */
static void words_of(char* out, size_t size, const char* text)
{
  size_t n = 0;
  out[n++] = ' ';
  for (; *text && n + 2 < size; ++text)
  {
    char c = *text;
    if (c >= 'a' && c <= 'z')
      c = (char)(c - 'a' + 'A');
    if (letter(c))
      out[n++] = c;
    else if (out[n - 1] != ' ')
      out[n++] = ' ';
  }
  if (out[n - 1] != ' ')
    out[n++] = ' ';
  out[n] = 0;
}

static bool any(const char* words, const char* const* of)
{
  for (; *of; ++of)
    if (strstr(words, *of))
      return true;
  return false;
}
#define ANY(words, ...) any(words, (const char* const[]){__VA_ARGS__, NULL})

enum format format_of(const char* text)
{
  char w[2 * MOST_TEXT];
  words_of(w, sizeof w, text);
  if (!w[1])
    return UNKNOWN;
  /* ("DD+DSUR" is Dolby Digital that Dolby Surround plays) */
  const bool plus = ANY(w, " DD+ ", " D+ ", "DIGITAL+ ", "DIGITAL PLUS", " DDP", " DD PLUS", "EAC3", "E AC 3", " D PLUS ");
  const bool truehd = ANY(w, "TRUEHD", "TRUE HD", " THD ");
  if (strstr(w, "ATMOS"))
    return truehd ? TRUEHD_ATMOS : plus ? DDP_ATMOS : strstr(w, " MAT ") ? MAT_ATMOS : ATMOS;
  if (ANY(w, "DTS:X", " DTSX", "DTS X "))
    return strstr(w, "IMAX") ? IMAX : DTSX;
  if (strstr(w, "IMAX"))
    return IMAX;
  if (strstr(w, "AURO"))
    return AURO;
  if (strstr(w, "DTS"))
  {
    if (strstr(w, " HD ") || strstr(w, "DTSHD"))
      return ANY(w, " MSTR", " MASTER", " MA ") ? DTSHD_MA : ANY(w, " HR", " HI ", " HIGH", " RES") ? DTSHD_HR : DTSHD;
    if (strstr(w, "EXPRESS"))
      return DTS_EXPRESS;
    if (strstr(w, "96"))
      return DTS_96;
    return ANY(w, " ES ", "DTSES") ? DTS_ES : DTS;
  }
  if (truehd)
    return TRUEHD;
  if (plus)
    return DDP;
  if (strstr(w, " MAT "))
    return MAT;
  /* (before PCM: "Multichannel PCM" has nothing of Dolby, and "Dolby Surround" is how PCM is played, not what comes in) */
  if (ANY(w, " DD ", " DD+", "DOLBY DIGITAL", "DOLBY D ", " AC3 ", " AC 3 "))
    return DD;
  if (strstr(w, "PCM"))
    return PCM;
  if (strstr(w, " AAC"))
    return AAC;
  if (strstr(w, " DSD"))
    return DSD;
  if (ANY(w, "ANALOG", "ANALOGUE"))
    return ANALOG;
  if (ANY(w, "NO SIGNAL", " NONE ", " NON ", "NO INPUT", "NO AUDIO"))
    return SILENCE;
  return UNKNOWN;
}

unsigned int rate_of(const char* text)
{
  static const unsigned int RATES[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000};
  /* (written in whole kHz) */
  static const unsigned int SHORT[][2] = {{44, 44100}, {88, 88200}, {176, 176400}, {352, 352800}};
  unsigned int number = 0, digits = 0;
  while (*text == ' ')
    ++text;
  for (; digits < 6 && ((*text >= '0' && *text <= '9') || *text == '.' || *text == ','); ++text)
    if (*text >= '0' && *text <= '9')
    {
      number = number * 10 + (unsigned int)(*text - '0');
      ++digits;
    }
  /* "48", "48K", "48 kHz", "48.0kHz", "441", "44.1 kHz", "1764", "48000" */
  for (size_t i = 0; i < sizeof SHORT / sizeof *SHORT; ++i)
    if (number == SHORT[i][0])
      return SHORT[i][1];
  for (size_t i = 0; number && i < sizeof RATES / sizeof *RATES; ++i)
    for (unsigned int by = 1; by <= 1000; by *= 10)
      if (number * by == RATES[i])
        return RATES[i];
  return 0;
}

/* The first 5.1 or 7.1.4 of a text; 2 channels, "2 ch" or "Stereo", are 2.0 */
bool layout_of(const char* text, uint8_t out[3])
{
  for (const char* c = text; *c; ++c)
  {
    if (*c < '0' || *c > '9' || (c > text && ((c[-1] >= '0' && c[-1] <= '9') || c[-1] == '.')))
      continue;
    unsigned int bed = 0;
    const char* at = c;
    while (*at >= '0' && *at <= '9' && bed < 100)
      bed = bed * 10 + (unsigned int)(*at++ - '0');
    if (bed < 1 || bed > 15)
      continue;
    if (at[0] == '.' && at[1] >= '0' && at[1] <= '4' && (at[2] < '0' || at[2] > '9'))
    {
      out[0] = (uint8_t)bed;
      out[1] = (uint8_t)(at[1] - '0');
      out[2] = at[2] == '.' && at[3] >= '0' && at[3] <= '9' && (at[4] < '0' || at[4] > '9') ? (uint8_t)(at[3] - '0') : 0;
      return true;
    }
    while (*at == ' ')
      ++at;
    if (bed <= 2 && (at[0] == 'c' || at[0] == 'C') && (at[1] == 'h' || at[1] == 'H'))
    {
      out[0] = (uint8_t)bed;
      out[1] = out[2] = 0;
      return true;
    }
  }
  return false;
}

/* How many bytes the character at text has, if it is one of UTF-8 that is written; 0 if not */
static size_t written(const unsigned char* text, size_t length)
{
  const unsigned char c = text[0];
  if (c < 0x80)
    return c >= 0x20 && c != 0x7f;
  const size_t size = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : 2;
  uint32_t code = c & (0xffu >> (size + 1));
  if (c < 0xc2 || c > 0xf4 || length < size)
    return 0;
  for (size_t i = 1; i < size; ++i)
  {
    if ((text[i] & 0xc0) != 0x80)
      return 0;
    code = code << 6 | (text[i] & 0x3fu);
  }
  if ((size == 3 && code < 0x800) || (size == 4 && (code < 0x10000 || code > 0x10ffff)) || (code >= 0xd800 && code < 0xe000))
    return 0;
  /* (controls, what turns the direction of a text around, and what is not seen) */
  if (code < 0xa0 || (code >= 0x200b && code <= 0x200f) || (code >= 0x2028 && code <= 0x202e) ||
      (code >= 0x2060 && code <= 0x206f) || code == 0xfeff || (code >= 0xe000 && code < 0xf900) || code >= 0xe0000 || (code & 0xfffe) == 0xfffe)
    return 0;
  return size;
}

void clean(char* out, size_t size, const char* text, size_t length)
{
  static const struct
  {
    const char* name;
    char is;
  } NAMES[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&#39;", '\''}};
  size_t n = 0;
  bool gap = false;
  for (size_t i = 0; i < length;)
  {
    char one[4] = {text[i]};
    size_t bytes = written((const unsigned char*)text + i, length - i), took = bytes ? bytes : 1;
    for (size_t k = 0; text[i] == '&' && k < sizeof NAMES / sizeof *NAMES; ++k)
    {
      const size_t s = strlen(NAMES[k].name);
      if (length - i >= s && !memcmp(text + i, NAMES[k].name, s))
      {
        one[0] = NAMES[k].is;
        took = s;
        break;
      }
    }
    if (bytes > 1)
      memcpy(one, text + i, bytes);
    /* (what the player's texts have their marks in) */
    else if (one[0] == '[' || one[0] == ']')
      one[0] = one[0] == '[' ? '(' : ')';
    i += took;
    if (!bytes || one[0] == ' ')
    {
      gap = n > 0;
      continue;
    }
    if (n + bytes + (gap ? 1 : 0) >= size)
      break;
    if (gap)
      out[n++] = ' ';
    gap = false;
    memcpy(out + n, one, bytes);
    n += bytes;
  }
  out[n] = 0;
}
