/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * Sony BRAVIA, by the REST API that Sony documents (pro-bravia.sony.net): JSON over HTTP, with a key that its owner writes
 * in its menu, which the player makes and shows. It says itself what values each of its controls takes, and only those are
 * sent. It has no encryption: whoever listens in this network can read that key, and the player says so.
 */
#include "tv.h"

#include <stdio.h>
#include <string.h>

static char g_modes[512]; /* that it says it takes now */
static char g_peaks[64];

static const char* ask(struct tv* tv, const char* service, const char* method, const char* params, struct json* result, long long until)
{
  char line[64], head[MOST_KEY + 40], body[512];
  struct json all;
  int code = 0;
  snprintf(line, sizeof line, "POST /sony/%s", service);
  snprintf(head, sizeof head, "X-Auth-PSK: %s\r\n", tv->key);
  snprintf(body, sizeof body, "{\"method\":\"%s\",\"id\":1,\"params\":[%s],\"version\":\"1.0\"}", method, params);
  const char* wrong = wire_open(&tv->wire, tv->address, 80, PLAIN, "", NULL, until);
  if (wrong)
    return wrong;
  const int number = http_ask(&tv->wire, line, head, body, until, &all);
  wire_close(&tv->wire);
  if (!number)
    return clock_ms() >= until ? "silent" : "other";
  if (number == 401 || number == 403)
    return "key";
  *result = json_at(all, "result");
  if (result->length)
    return NULL;
  if (!json_number(json_at(all, "error/0"), &code))
    return "other";
  return code == 401 || code == 403 ? "key" : "cannot";
}

/* (the key is written in it by now: what only somebody who has it is told says whether it is the same) */
static const char* sony_pair(struct tv* tv, long long until)
{
  struct json a;
  strcpy(tv->pin, "-");
  return ask(tv, "system", "getSystemInformation", "", &a, until);
}

static const char* sony_open(struct tv* tv, long long until)
{
  (void)tv;
  (void)until;
  return NULL;
}

static const char* const NAMES[NUMBERS] = {[BACKLIGHT] = "brightness", [CONTRAST] = "contrast", [COLOUR] = "color", [SHARPNESS] = "sharpness"};

/* The values of a list of its own, as far as they are words. false: the one that it has now is not among them */
static bool list_of(struct json candidate, const char* now, char* out, size_t size)
{
  size_t n = 0;
  bool there = false;
  *out = 0;
  for (int i = 0; i < MOST_CHOICES; ++i)
  {
    char path[24], one[MOST_WORD];
    snprintf(path, sizeof path, "%d/value", i);
    if (!json_text(json_at(candidate, path), one, sizeof one))
      break;
    if (!plain_word(one) || n + strlen(one) + 2 > size)
      continue;
    n += (size_t)snprintf(out + n, size - n, "%s%s", n ? "," : "", one);
    there = there || strcmp(one, now) == 0;
  }
  return there;
}

/* Its panel is part of its energy saving: dark, or lit with one of its savings, which is what it goes back to */
static const struct
{
  const char *word, *mode;
} PANELS[] = {{"on", "off"}, {"on-low", "low"}, {"on-high", "high"}, {"off", "pictureOff"}};

static void picture(struct state* s, struct json a)
{
  char path[24], name[MOST_WORD], now[MOST_WORD];
  for (int i = 0; i < 40; ++i)
  {
    snprintf(path, sizeof path, "0/%d", i);
    const struct json one = json_at(a, path), candidate = json_at(one, "candidate");
    if (!json_text(json_at(one, "target"), name, sizeof name))
      return;
    const bool may = json_is(json_at(one, "isAvailable"), "true");
    const struct json value = json_at(one, "currentValue");
    for (int k = BACKLIGHT; k < NUMBERS; ++k)
      if (NAMES[k] && strcmp(name, NAMES[k]) == 0)
      {
        int is, low, high;
        if (!json_number(value, &is) || !json_number(json_at(candidate, "0/min"), &low) || !json_number(json_at(candidate, "0/max"), &high) || low > is || is > high)
          continue;
        s->numbers[k].has = true;
        s->numbers[k].may = may;
        s->numbers[k].now = is;
        s->numbers[k].low = low;
        s->numbers[k].high = high;
      }
    if (!json_text(value, now, sizeof now) || !plain_word(now))
      continue;
    if (strcmp(name, "pictureMode") == 0)
    {
      const bool there = list_of(candidate, now, g_modes, sizeof g_modes);
      s->words[MODE].has = true;
      s->words[MODE].may = may && there;
      strcpy(s->words[MODE].now, now);
      /* (it says those of what it shows now, and not of what) */
      for (int k = 0; k < KINDS && s->words[MODE].may; ++k)
        strcpy(s->modes[k], g_modes);
    }
    else if (strcmp(name, "xtendedDynamicRange") == 0 && list_of(candidate, now, g_peaks, sizeof g_peaks))
    {
      s->words[PEAK].has = true;
      s->words[PEAK].may = may;
      s->words[PEAK].choices = g_peaks;
      strcpy(s->words[PEAK].now, now);
    }
  }
}

static const char* sony_read(struct tv* tv, long long until)
{
  struct state* s = &tv->state;
  struct json a;
  char word[MOST_NAME];
  memset(s, 0, sizeof *s);
  s->kind = NO_KIND;
  const char* wrong = ask(tv, "system", "getPowerStatus", "", &a, until);
  if (wrong)
    return wrong;
  const bool on = json_is(json_at(a, "0/status"), "active");
  s->power = on ? POWER_ON : POWER_STANDBY;
  s->can[ON] = !on;
  if (!on)
    return NULL;
  s->can[OFF] = s->can[INPUT] = s->can[LOUDER] = s->can[QUIETER] = true;
  wrong = ask(tv, "avContent", "getPlayingContentInfo", "", &a, until);
  if (wrong && strcmp(wrong, "cannot") != 0)
    return wrong;
  /* (with an app of its own on the screen it says that it is in no state to say it) */
  s->input = OTHER_INPUT;
  if (!wrong && json_text(json_at(a, "0/uri"), word, sizeof word))
  {
    const char* port = strstr(word, "port=");
    if (strncmp(word, "extInput:hdmi", 13) == 0 && port && port[5] >= '1' && port[5] <= '4' && (!port[6] || port[6] == '&'))
      s->input = port[5] - '0';
  }
  wrong = ask(tv, "audio", "getVolumeInformation", "", &a, until);
  if (wrong && strcmp(wrong, "cannot") != 0)
    return wrong;
  for (int i = 0; i < 8 && !wrong; ++i)
  {
    char path[24];
    snprintf(path, sizeof path, "0/%d", i);
    const struct json one = json_at(a, path);
    if (!one.length)
      break;
    if (!json_is(json_at(one, "target"), "speaker"))
      continue;
    const struct json mute = json_at(one, "mute");
    int now, low = 0, high = 100;
    json_number(json_at(one, "minVolume"), &low);
    json_number(json_at(one, "maxVolume"), &high);
    if (json_number(json_at(one, "volume"), &now) && now >= low && now <= high)
    {
      s->numbers[VOLUME].has = s->numbers[VOLUME].may = true;
      s->numbers[VOLUME].now = now;
      s->numbers[VOLUME].low = low;
      s->numbers[VOLUME].high = high;
    }
    s->words[MUTE].has = s->words[MUTE].may = json_is(mute, "true") || json_is(mute, "false");
    strcpy(s->words[MUTE].now, json_is(mute, "true") ? "on" : "off");
    s->words[MUTE].choices = "on,off";
  }
  wrong = ask(tv, "system", "getPowerSavingMode", "", &a, until);
  if (wrong && strcmp(wrong, "cannot") != 0)
    return wrong;
  for (size_t i = 0; i < sizeof PANELS / sizeof *PANELS && !wrong; ++i)
    if (json_is(json_at(a, "0/mode"), PANELS[i].mode))
    {
      s->words[PANEL].has = s->words[PANEL].may = true;
      s->words[PANEL].choices = "on,on-low,on-high,off";
      strcpy(s->words[PANEL].now, PANELS[i].word);
    }
  /* (older ones have no way to it) */
  wrong = ask(tv, "video", "getPictureQualitySettings", "{\"target\":\"\"}", &a, until);
  if (wrong)
    return strcmp(wrong, "cannot") == 0 || strcmp(wrong, "other") == 0 ? NULL : wrong;
  picture(s, a);
  return NULL;
}

static const char* sony_peek(struct tv* tv, long long until)
{
  struct json a;
  const char* wrong = ask(tv, "video", "getPictureQualitySettings", "{\"target\":\"\"}", &a, until);
  if (!wrong)
    picture(&tv->state, a);
  return wrong;
}

static const char* put(struct tv* tv, const char* name, const char* value, long long until)
{
  char params[160];
  struct json a;
  snprintf(params, sizeof params, "{\"settings\":[{\"target\":\"%s\",\"value\":\"%s\"}]}", name, value);
  return ask(tv, "video", "setPictureQualitySettings", params, &a, until);
}

static const char* sony_number(struct tv* tv, enum number which, int value, long long until)
{
  char text[96];
  struct json a;
  if (which == VOLUME)
  {
    snprintf(text, sizeof text, "{\"target\":\"speaker\",\"volume\":\"%d\"}", value);
    return ask(tv, "audio", "setAudioVolume", text, &a, until);
  }
  snprintf(text, sizeof text, "%d", value);
  return NAMES[which] ? put(tv, NAMES[which], text, until) : "cannot";
}

static const char* sony_word(struct tv* tv, enum word which, const char* value, long long until)
{
  char text[48];
  struct json a;
  for (size_t i = 0; i < sizeof PANELS / sizeof *PANELS && which == PANEL; ++i)
    if (strcmp(PANELS[i].word, value) == 0)
    {
      snprintf(text, sizeof text, "{\"mode\":\"%s\"}", PANELS[i].mode);
      return ask(tv, "system", "setPowerSavingMode", text, &a, until);
    }
  if (which == MUTE)
    return ask(tv, "audio", "setAudioMute", strcmp(value, "on") == 0 ? "{\"status\":true}" : "{\"status\":false}", &a, until);
  /* (what it said that it takes, just now, and nothing else: hades-tv.c) */
  return which == MODE ? put(tv, "pictureMode", value, until) : which == PEAK ? put(tv, "xtendedDynamicRange", value, until) : "cannot";
}

static const char* sony_act(struct tv* tv, enum act what, int input, long long until)
{
  char text[64];
  struct json a;
  switch (what)
  {
    case OFF:
    case ON:
      return ask(tv, "system", "setPowerStatus", what == ON ? "{\"status\":true}" : "{\"status\":false}", &a, until);
    case INPUT:
      snprintf(text, sizeof text, "{\"uri\":\"extInput:hdmi?port=%d\"}", input);
      return ask(tv, "avContent", "setPlayContent", text, &a, until);
    case LOUDER:
      return ask(tv, "audio", "setAudioVolume", "{\"target\":\"speaker\",\"volume\":\"+1\"}", &a, until);
    case QUIETER:
      return ask(tv, "audio", "setAudioVolume", "{\"target\":\"speaker\",\"volume\":\"-1\"}", &a, until);
    default:
      return "cannot";
  }
}

const struct brand_tv SONY = {"sony", sony_pair, sony_open, sony_read, sony_peek, sony_number, sony_word, sony_act, NULL};
