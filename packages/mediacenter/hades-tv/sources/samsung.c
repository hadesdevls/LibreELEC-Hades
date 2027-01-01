/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * Samsung, by what it calls "IP Remote" and documents for the installers of homes ("Consumer IP Control"): JSON-RPC over
 * HTTPS at port 1516, 1515 in those of 2019 and before. Its owner turns it on in its menu and says yes on the screen, once,
 * and it gives a key. It takes one connection at a time, so each question has its own.
 *
 * The way of its app for the phone (port 8002) only takes the buttons of a remote and never says what it did: what cannot
 * be read cannot be given back, so it is not used.
 */
#include "tv.h"

#include <stdio.h>
#include <string.h>

static uint16_t g_port;
static uint32_t g_lacks; /* the questions that this one has no answer for, a bit each */

/* A method with one thing in it, or with nothing, which only asks */
static const char* ask(struct tv* tv, const char* method, const char* name, const char* value, bool number, struct json* result, long long until)
{
  char body[512], key[MOST_KEY + 40] = "", with[96] = "";
  struct json all;
  int code = 0;
  if (tv->key[0])
    snprintf(key, sizeof key, "\"AccessToken\":\"%s\"%s", tv->key, name ? "," : "");
  if (name)
    snprintf(with, sizeof with, number ? "\"%s\":%s" : "\"%s\":\"%s\"", name, value);
  if (snprintf(body, sizeof body, "{\"jsonrpc\":\"2.0\",\"method\":\"%s\",\"params\":{%s%s},\"id\":\"1\"}", method, key, with) >= (int)sizeof body)
    return "key";
  const char* wrong = wire_open(&tv->wire, tv->address, g_port, g_port == 1515 ? SECURE_OLD : SECURE, tv->pin, NULL, until);
  if (wrong)
    return wrong;
  const int number_of = http_ask(&tv->wire, "POST /", "", body, until, &all);
  wire_close(&tv->wire); /* (what it read stays where it is) */
  if (!number_of)
    return clock_ms() >= until ? "silent" : "other";
  *result = json_at(all, "result");
  if (result->length)
    return NULL;
  /* (some say what is wrong in a place of their own) */
  if (!json_number(json_at(all, "error/code"), &code) && !json_number(json_at(all, "code"), &code))
    return "other";
  return code == -32010 || code == -32700 ? "key" : "cannot";
}

static const char* find_port(struct tv* tv, long long until)
{
  static const uint16_t PORTS[] = {1516, 1515};
  const char* wrong = "unreachable";
  for (size_t i = 0; i < 2 && !g_port; ++i)
  {
    wrong = wire_open(&tv->wire, tv->address, PORTS[i], PORTS[i] == 1515 ? SECURE_OLD : SECURE, tv->pin, NULL, until);
    if (!wrong)
    {
      g_port = PORTS[i];
      strcpy(tv->pin, tv->wire.pin);
    }
    else if (strcmp(wrong, "unreachable") != 0)
      return wrong;
  }
  wire_close(&tv->wire);
  return g_port ? NULL : wrong;
}

static const char* samsung_pair(struct tv* tv, long long until)
{
  struct json result;
  const char* wrong = find_port(tv, until);
  if (wrong)
    return wrong;
  tv->key[0] = 0;
  say("ask press");
  wrong = ask(tv, "createAccessToken", NULL, NULL, false, &result, until);
  if (wrong)
    return strcmp(wrong, "silent") == 0 ? "late" : strcmp(wrong, "cannot") == 0 || strcmp(wrong, "key") == 0 ? "refused" : wrong;
  return json_text(json_at(result, "AccessToken"), tv->key, sizeof tv->key) ? NULL : "other";
}

static const struct
{
  const char *method, *name;
  int low, high;
} VALUES[NUMBERS] = {
    [VOLUME] = {"directVolumeControl", "volume", 0, 100},  [BACKLIGHT] = {"backlightControl", "backlight", 0, 50},
    [CONTRAST] = {"contrastControl", "contrast", 0, 50},   [BLACK] = {"brightnessControl", "brightness", -5, 5},
    [COLOUR] = {"colorControl", "color", 0, 50},           [SHARPNESS] = {"sharpnessControl", "sharpness", 0, 20},
};
static const struct
{
  const char *method, *name;
  const char* choices; /* of the player's */
  const char* its;     /* of its own, in the same order */
} CHOICES[WORDS] = {
    [MUTE] = {"muteControl", "mute", "on,off", "muteOn,muteOff"},
    [MODE] = {"pictureModeControl", "pictureMode", "Movie,FilmmakerMode,Standard,Natural,Eco,Dynamic", "Movie,FilmmakerMode,Standard,Natural,Eco,Dynamic"},
    [PEAK] = {"peakBrightnessControl", "peakBrightness", "off,medium,high", "Off,Medium,High"},
    [TONEMAP] = {"HDRToneMappingControl", "HDRToneMapping", "on,off", "Active,Static"},
};

/* The word of one list that is where another word is in the other */
static bool same_place(const char* from, const char* word, const char* to, char* out)
{
  while (*from && *to)
  {
    const size_t a = strcspn(from, ","), b = strcspn(to, ",");
    if (strlen(word) == a && strncasecmp(from, word, a) == 0)
    {
      snprintf(out, MOST_WORD, "%.*s", (int)b, to);
      return true;
    }
    from += a + (from[a] == ',');
    to += b + (to[b] == ',');
  }
  return false;
}

static void has_word(struct state* s, enum word which, struct json v)
{
  char its[MOST_WORD];
  if (!json_text(v, its, sizeof its) || !plain_word(its))
    return;
  if (which == MODE)
  {
    /* ("StandardHDR": it is the same mode, and it says what it shows) */
    const size_t n = strlen(its);
    if (n > 3 && strcmp(its + n - 3, "HDR") == 0)
    {
      its[n - 3] = 0;
      s->kind = HDR;
    }
  }
  if (!same_place(CHOICES[which].its, its, CHOICES[which].choices, s->words[which].now))
  {
    if (which != MODE)
      return;
    strcpy(s->words[which].now, its);
  }
  s->words[which].has = s->words[which].may = true;
  s->words[which].choices = CHOICES[which].choices;
}

static void has_number(struct state* s, enum number which, struct json v)
{
  int now;
  if (!json_number(v, &now) || now < VALUES[which].low || now > VALUES[which].high)
    return;
  s->numbers[which].has = s->numbers[which].may = true;
  s->numbers[which].now = now;
  s->numbers[which].low = VALUES[which].low;
  s->numbers[which].high = VALUES[which].high;
}

/* What it says of one thing; what it has not is asked once. A word of the errors, if it is not that */
static const char* one(struct tv* tv, unsigned int bit, const char* method, struct json* a, long long until)
{
  *a = (struct json){0};
  if (g_lacks >> bit & 1)
    return NULL;
  const char* wrong = ask(tv, method, NULL, NULL, false, a, until);
  if (!wrong || strcmp(wrong, "cannot") != 0)
    return wrong;
  g_lacks |= 1u << bit;
  return NULL;
}

static const char* samsung_read(struct tv* tv, long long until)
{
  struct state* s = &tv->state;
  struct json a;
  char word[MOST_WORD];
  memset(s, 0, sizeof *s);
  s->kind = NO_KIND;
  const char* wrong = ask(tv, "getTVStates", NULL, NULL, false, &a, until);
  if (wrong && strcmp(wrong, "cannot") != 0)
    return wrong;
  s->power = POWER_ON;
  s->can[OFF] = s->can[INPUT] = s->can[LOUDER] = s->can[QUIETER] = true;
  if (!wrong)
  {
    if (json_text(json_at(a, "inputSource"), word, sizeof word))
      s->input = strncasecmp(word, "HDMI", 4) == 0 && word[4] >= '1' && word[4] <= '4' && !word[5] ? word[4] - '0' : OTHER_INPUT;
    has_number(s, VOLUME, json_at(a, "volume"));
    has_word(s, MUTE, json_at(a, "mute"));
    has_word(s, MODE, json_at(a, "pictureMode"));
  }
  if ((wrong = one(tv, 0, "getVideoStates", &a, until)) != NULL)
    return wrong;
  has_number(s, CONTRAST, json_at(a, "contrast"));
  has_number(s, BLACK, json_at(a, "brightness"));
  has_number(s, COLOUR, json_at(a, "color"));
  has_number(s, SHARPNESS, json_at(a, "sharpness"));
  if ((wrong = one(tv, 1, VALUES[BACKLIGHT].method, &a, until)) != NULL)
    return wrong;
  has_number(s, BACKLIGHT, json_at(a, VALUES[BACKLIGHT].name));
  for (int i = PEAK; i < WORDS; ++i)
  {
    if ((wrong = one(tv, (unsigned int)i, CHOICES[i].method, &a, until)) != NULL)
      return wrong;
    has_word(s, i, json_at(a, CHOICES[i].name));
  }
  if (s->words[MODE].has)
    for (int k = SDR; k <= HDR; ++k) /* (none of them shows Dolby Vision) */
      strcpy(s->modes[k], CHOICES[MODE].choices);
  return NULL;
}

static const char* samsung_peek(struct tv* tv, long long until)
{
  struct json a;
  const char* wrong = ask(tv, "getTVStates", NULL, NULL, false, &a, until);
  if (wrong)
    return wrong;
  tv->state.kind = NO_KIND;
  has_word(&tv->state, MODE, json_at(a, "pictureMode"));
  if ((wrong = one(tv, 1, VALUES[BACKLIGHT].method, &a, until)) != NULL)
    return wrong;
  has_number(&tv->state, BACKLIGHT, json_at(a, VALUES[BACKLIGHT].name));
  return NULL;
}

static const char* samsung_open(struct tv* tv, long long until)
{
  return find_port(tv, until);
}

static const char* samsung_number(struct tv* tv, enum number which, int value, long long until)
{
  char text[16];
  struct json a;
  snprintf(text, sizeof text, "%d", value);
  return ask(tv, VALUES[which].method, VALUES[which].name, text, true, &a, until);
}

static const char* samsung_word(struct tv* tv, enum word which, const char* value, long long until)
{
  char its[MOST_WORD];
  struct json a;
  if (!same_place(CHOICES[which].choices, value, CHOICES[which].its, its))
    return "cannot";
  return ask(tv, CHOICES[which].method, CHOICES[which].name, its, false, &a, until);
}

static const char* samsung_act(struct tv* tv, enum act what, int input, long long until)
{
  char text[16];
  struct json a;
  snprintf(text, sizeof text, "HDMI%d", input);
  switch (what)
  {
    case OFF:
      return ask(tv, "powerControl", "power", "powerOff", false, &a, until);
    case ON:
      return ask(tv, "powerControl", "power", "powerOn", false, &a, until);
    case INPUT:
      return ask(tv, "inputSourceControl", "inputSource", text, false, &a, until);
    case LOUDER:
      return ask(tv, "volumeUpDnControl", "control", "volumeUp", false, &a, until);
    case QUIETER:
      return ask(tv, "volumeUpDnControl", "control", "volumeDn", false, &a, until);
    default:
      return "cannot";
  }
}

const struct brand_tv SAMSUNG = {"samsung", samsung_pair, samsung_open, samsung_read, samsung_peek, samsung_number, samsung_word, samsung_act, NULL};
