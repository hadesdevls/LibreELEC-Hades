/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What a television answers in JSON, read in its place: nothing is copied or built, and one value is looked for at a time.
 */
#include "tv.h"

#include <string.h>

#define MOST_DEPTH 24

struct reader
{
  const char *at, *end;
  int depth;
};

static void space(struct reader* r)
{
  while (r->at < r->end && (*r->at == ' ' || *r->at == '\n' || *r->at == '\r' || *r->at == '\t'))
    ++r->at;
}

static bool next(struct reader* r, char c)
{
  space(r);
  if (r->at == r->end || *r->at != c)
    return false;
  ++r->at;
  return true;
}

/* What is between its quotes, as it is written */
static bool string(struct reader* r, struct json* out)
{
  if (!next(r, '"'))
    return false;
  for (const char* from = r->at; r->at < r->end; ++r->at)
  {
    if (*r->at == '"')
    {
      *out = (struct json){from, (size_t)(r->at++ - from)};
      return true;
    }
    if (*r->at == '\\' && ++r->at == r->end)
      return false;
  }
  return false;
}

static bool value(struct reader* r, struct json* out);

/* The inside of a list or of an object. path: what is looked for in it, or NULL to go past it */
static bool inside(struct reader* r, bool names, const char* path, struct json* out)
{
  const size_t length = path ? strcspn(path, "/") : 0;
  size_t index = 0;
  bool have = false;
  if (++r->depth > MOST_DEPTH)
    return false;
  if (next(r, names ? '}' : ']'))
  {
    --r->depth;
    return true;
  }
  do
  {
    struct json name = {0}, one;
    char number[24];
    if (names)
    {
      if (!string(r, &name) || !next(r, ':'))
        return false;
    }
    else if (path)
    {
      size_t n = sizeof number;
      for (size_t left = index++; n > 1 && (left || n == sizeof number); left /= 10)
        number[--n] = (char)('0' + left % 10);
      name = (struct json){number + n, sizeof number - n};
    }
    if (!value(r, &one))
      return false;
    if (path && !have && name.length == length && memcmp(name.at, path, length) == 0)
    {
      have = true;
      *out = one;
    }
  } while (next(r, ','));
  --r->depth;
  return next(r, names ? '}' : ']');
}

/* A string is with its quotes, so that it is one and not a word */
static bool value(struct reader* r, struct json* out)
{
  space(r);
  const char* from = r->at;
  if (r->at == r->end)
    return false;
  if (*r->at == '{' || *r->at == '[')
  {
    const bool names = *r->at++ == '{';
    if (!inside(r, names, NULL, NULL))
      return false;
  }
  else if (*r->at == '"')
  {
    struct json text;
    if (!string(r, &text))
      return false;
  }
  else
    while (r->at < r->end && ((*r->at >= '0' && *r->at <= '9') || (*r->at >= 'a' && *r->at <= 'z') || *r->at == 'E' || *r->at == '-' || *r->at == '+' || *r->at == '.'))
      ++r->at;
  *out = (struct json){from, (size_t)(r->at - from)};
  return out->length > 0;
}

struct json json_at(struct json whole, const char* path)
{
  const struct json none = {0};
  while (whole.length && *path)
  {
    struct reader r = {whole.at, whole.at + whole.length, 0};
    struct json one = none;
    space(&r);
    const bool names = next(&r, '{');
    if ((!names && !next(&r, '[')) || !inside(&r, names, path, &one))
      return none;
    whole = one;
    path += strcspn(path, "/");
    path += *path == '/';
  }
  return whole;
}

static int digit(char c)
{
  return c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10 : -1;
}

static bool four(const char* at, const char* end, uint32_t* out)
{
  *out = 0;
  for (int i = 0; i < 4; ++i)
    if (at + i >= end || digit(at[i]) < 0)
      return false;
    else
      *out = *out << 4 | (uint32_t)digit(at[i]);
  return true;
}

bool json_text(struct json v, char* out, size_t size)
{
  char plain[1024];
  size_t n = 0;
  out[0] = 0;
  if (!v.length || *v.at == '{' || *v.at == '[')
    return false;
  if (*v.at != '"')
  {
    clean(out, size, v.at, v.length);
    return out[0] != 0;
  }
  const char *at = v.at + 1, *const end = v.at + v.length - 1;
  while (at < end && n + 4 <= sizeof plain)
  {
    uint32_t code, low;
    if (*at != '\\')
    {
      plain[n++] = *at++;
      continue;
    }
    ++at; /* (a \ always has something after it: string()) */
    if (*at != 'u')
    {
      const char c = *at++;
      plain[n++] = c == 'n' || c == 't' || c == 'r' || c == 'b' || c == 'f' ? ' ' : c;
      continue;
    }
    if (!four(at + 1, end, &code))
      return false;
    at += 5;
    if (code >= 0xd800 && code < 0xdc00 && end - at >= 6 && at[0] == '\\' && at[1] == 'u' && four(at + 2, end, &low) && low >= 0xdc00 && low < 0xe000)
    {
      code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
      at += 6;
    }
    if (code < 0x80)
      plain[n++] = (char)code;
    else if (code < 0x800)
    {
      plain[n++] = (char)(0xc0 | code >> 6);
      plain[n++] = (char)(0x80 | (code & 0x3f));
    }
    else if (code < 0x10000)
    {
      plain[n++] = (char)(0xe0 | code >> 12);
      plain[n++] = (char)(0x80 | (code >> 6 & 0x3f));
      plain[n++] = (char)(0x80 | (code & 0x3f));
    }
    else
    {
      plain[n++] = (char)(0xf0 | code >> 18);
      plain[n++] = (char)(0x80 | (code >> 12 & 0x3f));
      plain[n++] = (char)(0x80 | (code >> 6 & 0x3f));
      plain[n++] = (char)(0x80 | (code & 0x3f));
    }
  }
  /* (half of a pair, and what no screen should have, do not go past this) */
  clean(out, size, plain, n);
  return out[0] != 0;
}

bool json_number(struct json v, int* out)
{
  char text[16];
  if (!json_text(v, text, sizeof text))
    return false;
  const bool less = text[0] == '-';
  const char* at = text + less;
  int number = 0;
  if (*at < '0' || *at > '9')
    return false;
  for (; *at >= '0' && *at <= '9'; ++at)
    if ((number = number * 10 + (*at - '0')) > 100000)
      return false;
  if (*at && *at != '.')
    return false;
  *out = less ? -number : number;
  return true;
}

bool json_is(struct json v, const char* text)
{
  char has[MOST_NAME];
  return json_text(v, has, sizeof has) && strcasecmp(has, text) == 0;
}
