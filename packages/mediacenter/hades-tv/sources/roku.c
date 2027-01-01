/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * A television with Roku (TCL, Hisense and others), by the protocol that Roku documents for other devices of the home
 * (External Control Protocol): HTTP at port 8060, with no key. It says what it is and which input it shows, and takes the
 * buttons of its remote; nothing of its picture. Those of the last years take a button only if its owner lets them, in its
 * menu (Control by mobile apps).
 */
#include "tv.h"

#include <stdio.h>
#include <string.h>

static const char* ask(struct tv* tv, const char* line, struct json* answer, long long until)
{
  const char* wrong = wire_open(&tv->wire, tv->address, 8060, PLAIN, "", NULL, until);
  if (wrong)
    return wrong;
  const int number = http_ask(&tv->wire, line, "", NULL, until, answer);
  wire_close(&tv->wire);
  if (!number)
    return clock_ms() >= until ? "silent" : "other";
  return number == 200 ? NULL : number == 401 || number == 403 ? "refused" : "cannot";
}

static const char* roku_read(struct tv* tv, long long until)
{
  struct state* s = &tv->state;
  struct json a;
  char word[MOST_NAME];
  memset(s, 0, sizeof *s);
  s->kind = NO_KIND;
  const char* wrong = ask(tv, "GET /query/device-info", &a, until);
  if (wrong)
    return wrong;
  if (!mark_of(a.at, a.length, "is-tv", word, sizeof word) || strcmp(word, "true") != 0)
    return "other";
  /* ("Ready" and "DisplayOff" are off with the network awake) */
  s->power = mark_of(a.at, a.length, "power-mode", word, sizeof word) && strcmp(word, "PowerOn") != 0 ? POWER_STANDBY : POWER_ON;
  s->can[ON] = s->power != POWER_ON;
  if (s->power != POWER_ON)
    return NULL;
  s->can[OFF] = s->can[INPUT] = s->can[LOUDER] = s->can[QUIETER] = s->can[HUSH] = true;
  if (!ask(tv, "GET /query/active-app", &a, until))
  {
    const char* id = strstr(a.at, "\"tvinput.hdmi");
    s->input = id && id[13] >= '1' && id[13] <= '4' && id[14] == '"' ? id[13] - '0' : OTHER_INPUT;
  }
  return NULL;
}

static const char* roku_pair(struct tv* tv, long long until)
{
  strcpy(tv->pin, "-");
  strcpy(tv->key, "-");
  return roku_read(tv, until);
}

static const char* roku_open(struct tv* tv, long long until)
{
  (void)tv;
  (void)until;
  return NULL;
}

static const char* roku_number(struct tv* tv, enum number which, int value, long long until)
{
  (void)tv;
  (void)which;
  (void)value;
  (void)until;
  return "cannot";
}

static const char* roku_word(struct tv* tv, enum word which, const char* value, long long until)
{
  (void)tv;
  (void)which;
  (void)value;
  (void)until;
  return "cannot";
}

static const char* roku_act(struct tv* tv, enum act what, int input, long long until)
{
  static const char* const BUTTONS[ACTS] = {"PowerOff", "PowerOn", NULL, "VolumeUp", "VolumeDown", "VolumeMute"};
  char line[64];
  struct json a;
  if (what == INPUT)
    snprintf(line, sizeof line, "POST /keypress/InputHDMI%d", input);
  else
    snprintf(line, sizeof line, "POST /keypress/%s", BUTTONS[what]);
  return ask(tv, line, &a, until);
}

const struct brand_tv ROKU = {"roku", roku_pair, roku_open, roku_read, roku_read, roku_number, roku_word, roku_act, NULL};
