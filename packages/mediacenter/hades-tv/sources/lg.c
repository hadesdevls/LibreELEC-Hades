/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * LG with webOS. It has two ways in.
 *
 * The one of its own apps for the phone, SSAP: JSON over WebSocket, at port 3001. The television asks its owner on the
 * screen, once, and gives a key. It says what it shows, its volume and the values of its picture, and it can be told all
 * of that but, since webOS 26, those values ("401 insufficient permissions"). Whether it can is asked of each television
 * by giving one of its values the value that it has.
 *
 * The one that LG documents for the installers of homes, "IP Control": commands of text at port 9761, with a code that
 * the television makes in its menu (Support > IP Control Settings, since webOS 23). It takes the values of the picture,
 * webOS 26 too, and it does not say them. So with both, what is told by one is read by the other.
 *
 * Nothing here opens a service menu, touches a calibration or the energy saving, or looks for a way around a permission.
 * The screen alone is turned off as by the television's own menu: it goes on with the sound.
 */
#include "tv.h"

#include <openssl/evp.h>
#include <stdio.h>
#include <string.h>

#define PORT 3001
#define PORT_CODE 9761
#define MS_TO_SETTLE 2500 /* what it takes, at most, to say that a value is another */
/* Before a key that was given for the permission of its screen too. One of before is shown with what it was given for, as
   the television may ask its owner again for more */
#define WITH_SCREEN "s:"

static struct wire g_other = {.fd = -1}; /* IP Control */
static unsigned int g_id;
static bool g_writes; /* it takes the values of the picture by the first way */
static const char* g_way; /* how it is with the second one, for the player: state.way */
static bool g_screen = true; /* it has not said that it cannot turn its screen off */

/* ------------------------------------------------------------------------------------------------------------- SSAP */

#define MANIFEST \
  "\"manifest\":{\"manifestVersion\":1,\"permissions\":[\"LAUNCH\",\"CONTROL_AUDIO\",\"CONTROL_POWER\"," \
  "\"CONTROL_INPUT_TV\",\"READ_INPUT_DEVICE_LIST\",\"READ_POWER_STATE\",\"READ_RUNNING_APPS\"," \
  "\"READ_SETTINGS\",\"WRITE_SETTINGS\"%s]}"

/* The next message with that name: its kind is "type" */
static const char* message(struct wire* w, const char* id, struct json* all, long long until)
{
  bool late;
  while (ws_next(w, all, until, &late))
    if (json_is(json_at(*all, "id"), id))
      return NULL;
  return late ? "silent" : "other";
}

/* A question, and what it answers. "cannot": it says that it will not */
static const char* ask(struct tv* tv, const char* uri, const char* payload, struct json* answer, long long until)
{
  char text[640], id[16];
  struct json all;
  snprintf(id, sizeof id, "%u", ++g_id);
  const int n = snprintf(text, sizeof text, "{\"type\":\"request\",\"id\":\"%s\",\"uri\":\"ssap://%s\",\"payload\":%s}", id, uri, payload);
  if (!ws_say(&tv->wire, text, (size_t)n, until))
    return "silent";
  const char* wrong = message(&tv->wire, id, &all, until);
  if (wrong)
    return wrong;
  *answer = json_at(all, "payload");
  if (!json_is(json_at(all, "type"), "response") || json_is(json_at(*answer, "returnValue"), "false"))
    return "cannot";
  return NULL;
}

/* key: "" to have it ask its owner, which takes as long as that */
static const char* enter(struct tv* tv, const char* pin, bool asks, long long until)
{
  char text[MOST_KEY + 700], manifest[sizeof MANIFEST + 32], word[MOST_WORD];
  struct json all;
  const bool marked = strncmp(tv->key, WITH_SCREEN, strlen(WITH_SCREEN)) == 0;
  const char* const known = tv->key + (marked ? strlen(WITH_SCREEN) : 0);
  snprintf(manifest, sizeof manifest, MANIFEST, asks || marked ? ",\"CONTROL_TV_SCREEN\"" : "");
  const char* wrong = wire_open(&tv->wire, tv->address, PORT, SECURE, pin, NULL, until);
  if (wrong)
    return wrong;
  if (!ws_open(&tv->wire, until))
    return "other";
  int n = snprintf(text, sizeof text, "{\"type\":\"register\",\"id\":\"register\",\"payload\":{\"forcePairing\":false,\"pairingType\":\"PROMPT\",%s%s%s%s}}",
                   asks ? "" : "\"client-key\":\"", asks ? "" : known, asks ? "" : "\",", manifest);
  if (!ws_say(&tv->wire, text, (size_t)n, until))
    return "silent";
  for (;;)
  {
    if ((wrong = message(&tv->wire, "register", &all, until)) != NULL)
      return asks && strcmp(wrong, "silent") == 0 ? "late" : wrong;
    const struct json type = json_at(all, "type");
    if (json_is(type, "registered"))
    {
      char key[MOST_KEY + 1];
      if (!json_text(json_at(all, "payload/client-key"), key, sizeof key))
        return "other";
      if (asks && (size_t)snprintf(tv->key, sizeof tv->key, WITH_SCREEN "%s", key) >= sizeof tv->key)
        return "other";
      return NULL;
    }
    /* (it takes the key for that of nobody, and would ask on the screen: that is for when somebody expects it) */
    if (!json_is(type, "response") || !json_text(json_at(all, "payload/pairingType"), word, sizeof word) || !asks)
      return asks ? "refused" : "key";
    say("ask press");
  }
}

static const char* lg_pair(struct tv* tv, long long until)
{
  const char* wrong = enter(tv, "", true, until);
  strcpy(tv->pin, tv->wire.pin);
  return wrong;
}

/* ------------------------------------------------------------------------------------------------------ IP Control */

static bool key_of(const char* code, unsigned char key[16])
{
  static const unsigned char SALT[] = {0x63, 0x61, 0xb8, 0x0e, 0x9b, 0xdc, 0xa6, 0x63, 0x8d, 0x07, 0x20, 0xf2, 0xcc, 0x56, 0x8f, 0xb9};
  return PKCS5_PBKDF2_HMAC(code, (int)strlen(code), SALT, sizeof SALT, 16384, EVP_sha256(), 16, key) == 1;
}

static bool aes(const EVP_CIPHER* how, const unsigned char* key, const unsigned char* iv, bool shut, const unsigned char* in, size_t length, unsigned char* out)
{
  EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
  int n = 0, rest = 0;
  const bool good = c && EVP_CipherInit_ex2(c, how, key, iv, shut, NULL) == 1 && EVP_CIPHER_CTX_set_padding(c, 0) == 1 &&
                    EVP_CipherUpdate(c, out, &n, in, (int)length) == 1 && EVP_CipherFinal_ex(c, out + n, &rest) == 1 && (size_t)(n + rest) == length;
  EVP_CIPHER_CTX_free(c);
  return good;
}

/* The first block with the key alone, and the text after it chained to that. Its end is \r, and what is left of the last
   block is as many bytes as they are. One that would leave nothing has a space more, as in the clients that are known to
   work */
size_t lg_seal(const char* code, const unsigned char iv[16], const char* text, unsigned char* out, size_t size)
{
  unsigned char key[16], plain[128];
  size_t n = strlen(text);
  if (n + 17 > sizeof plain || size < sizeof plain + 16 || !key_of(code, key))
    return 0;
  memcpy(plain, text, n);
  plain[n++] = '\r';
  if (n % 16 == 0)
    plain[n++] = ' ';
  const size_t fill = (16 - n % 16) % 16;
  memset(plain + n, (int)fill, fill);
  n += fill;
  return aes(EVP_aes_128_ecb(), key, NULL, true, iv, 16, out) && aes(EVP_aes_128_cbc(), key, iv, true, plain, n, out + 16) ? n + 16 : 0;
}

/* (what does not end in a line was not made with this code) */
bool lg_unseal(const char* code, const unsigned char* bytes, size_t length, char* out, size_t size)
{
  unsigned char key[16], iv[16], plain[256];
  if (length < 32 || length % 16 || length - 16 > sizeof plain || !key_of(code, key) || !aes(EVP_aes_128_ecb(), key, NULL, false, bytes, 16, iv) ||
      !aes(EVP_aes_128_cbc(), key, iv, false, bytes + 16, length - 16, plain))
    return false;
  const unsigned char* end = memchr(plain, '\n', length - 16);
  if (!end)
    return false;
  for (const unsigned char* c = plain; c < end; ++c)
    if (*c < 0x20 || *c > 0x7e)
      return false;
  clean(out, size, (const char*)plain, (size_t)(end - plain));
  return true;
}

/* One of LG's commands. "code": the television does not know this one */
static const char* command(struct tv* tv, const char* text, long long until)
{
  unsigned char iv[16], sealed[160];
  char answer[64];
  bool late;
  for (int go = 0; go < 2; ++go)
  {
    /* (it hangs up by itself when nobody says anything to it) */
    const bool fresh = g_other.fd < 0;
    if (fresh && wire_open(&g_other, tv->address, PORT_CODE, PLAIN, "", NULL, until))
      return "nocode";
    g_other.got = g_other.at = 0;
    random_bytes(iv, sizeof iv);
    const size_t n = lg_seal(tv->code, iv, text, sealed, sizeof sealed);
    bool good = n && wire_write(&g_other, sealed, n, until);
    for (late = false; good && !lg_unseal(tv->code, (const unsigned char*)g_other.bytes, g_other.got, answer, sizeof answer);)
      good = g_other.got < 256 && wire_more(&g_other, until, &late);
    if (good)
      return strcmp(answer, "OK") == 0 ? NULL : "cannot";
    const bool said = g_other.got > 0;
    wire_close(&g_other);
    if (said || late || fresh)
      return "code";
  }
  return "code";
}

/* The words of IP Control, for those of its own list of modes: the seven that LG and those who use it write */
static const struct
{
  const char* mode;
  const char* says;
} WRITTEN[] = {
    {"vivid", "vivid"},       {"eco", "eco"},           {"normal", "normal"},           {"cinema", "cinema"},       {"sports", "sports"},
    {"game", "game"},         {"filmMaker", "filmMaker"}, {"hdrVivid", "vivid"},        {"hdrStandard", "normal"},  {"hdrCinema", "cinema"},
    {"hdrGame", "game"},      {"hdrFilmMaker", "filmMaker"}, {"dolbyHdrVivid", "vivid"}, {"dolbyHdrStandard", "normal"},
    {"dolbyHdrCinema", "cinema"}, {"dolbyHdrGame", "game"},
};
static const char* written(const char* mode)
{
  for (size_t i = 0; i < sizeof WRITTEN / sizeof *WRITTEN; ++i)
    if (strcmp(WRITTEN[i].mode, mode) == 0)
      return WRITTEN[i].says;
  return NULL;
}

/* ------------------------------------------------------------------------------------------------------- what it says */

static const char* const ALL_MODES[KINDS] = {
    "cinema,filmMaker,expert1,expert2,normal,eco,vivid,sports,game,photo",
    "hdrCinema,hdrFilmMaker,hdrCinemaBright,hdrStandard,hdrEco,hdrVivid,hdrGame",
    "dolbyHdrCinema,dolbyHdrCinemaBright,dolbyHdrStandard,dolbyHdrVivid,dolbyHdrGame",
};

static const struct
{
  const char* name;    /* in what it answers */
  const char* command; /* of IP Control */
  int high;
} PICTURE[NUMBERS] = {
    [BACKLIGHT] = {"backlight", "PICTURE_BACKLIGHT", 100}, [CONTRAST] = {"contrast", "PICTURE_CONTRAST", 100},
    [BLACK] = {"brightness", "PICTURE_BRIGHTNESS", 100},   [COLOUR] = {"color", "PICTURE_COLOUR", 100},
    [SHARPNESS] = {"sharpness", "PICTURE_SHARPNESS", 50},
};
#define SCREEN_OFF "Screen Off"

static const struct
{
  const char* name;
  const char* choices;
} CHOICES[WORDS] = {[MODE] = {"pictureMode", NULL}, [PEAK] = {"peakBrightness", "off,low,medium,high"}, [TONEMAP] = {"hdrDynamicToneMapping", "on,off,HGIG"}};

/* What it says of its power: "Active", "Screen Off", "Active Standby"... "cannot": an older one does not say it */
static const char* power_of(struct tv* tv, char* word, size_t size, long long until)
{
  struct json a;
  const char* wrong = ask(tv, "com.webos.service.tvpower/power/getPowerState", "{}", &a, until);
  return wrong ? wrong : json_text(json_at(a, "state"), word, size) ? NULL : "cannot";
}

static const char* settings(struct tv* tv, const char* keys, struct json* of, long long until)
{
  char payload[200];
  snprintf(payload, sizeof payload, "{\"category\":\"picture\",\"keys\":[%s]}", keys);
  const char* wrong = ask(tv, "settings/getSystemSettings", payload, of, until);
  *of = json_at(*of, "settings");
  return wrong;
}

static enum kind kind_of(const char* mode)
{
  return strncmp(mode, "dolby", 5) == 0 ? DV : strncmp(mode, "hdr", 3) == 0 ? HDR : SDR;
}

static void read_mode(struct tv* tv, struct json of)
{
  struct state* s = &tv->state;
  char mode[MOST_WORD];
  s->words[MODE].has = json_text(json_at(of, "pictureMode"), mode, sizeof mode) && plain_word(mode);
  s->kind = s->words[MODE].has ? kind_of(mode) : NO_KIND;
  if (s->words[MODE].has)
    strcpy(s->words[MODE].now, mode);
}

static const char* lg_read(struct tv* tv, long long until)
{
  struct state* s = &tv->state;
  struct json a;
  char word[MOST_NAME];
  const char* wrong = power_of(tv, word, sizeof word, until);
  if (wrong && strcmp(wrong, "cannot") != 0)
    return wrong;
  /* (one that is off may still answer for a while; an older one does not say it, and answers because it is on) */
  const bool off = !wrong && (strncasecmp(word, "Active Standby", 14) == 0 || strcasecmp(word, "Suspend") == 0);
  const bool dark = !wrong && strcasecmp(word, SCREEN_OFF) == 0;
  memset(s, 0, sizeof *s);
  s->kind = NO_KIND;
  s->way = g_way;
  s->power = off ? POWER_STANDBY : POWER_ON;
  if (s->power != POWER_ON)
    return NULL;
  /* (where it says whether its screen is off, so that it is never left off) */
  s->words[PANEL].has = !wrong;
  s->words[PANEL].may = !wrong && g_screen;
  s->words[PANEL].choices = "on,off";
  strcpy(s->words[PANEL].now, dark ? "off" : "on");
  s->can[OFF] = s->can[INPUT] = s->can[LOUDER] = s->can[QUIETER] = true;

  if (!ask(tv, "com.webos.applicationManager/getForegroundAppInfo", "{}", &a, until) && json_text(json_at(a, "appId"), word, sizeof word))
    s->input = strncmp(word, "com.webos.app.hdmi", 18) == 0 && word[18] >= '1' && word[18] <= '4' && !word[19] ? word[18] - '0' : OTHER_INPUT;

  if (!ask(tv, "audio/getVolume", "{}", &a, until))
  {
    /* (webOS 5 and later have it all in one of its own) */
    const struct json its = json_at(a, "volumeStatus"), of = its.length ? its : a;
    int high = 100;
    json_number(json_at(of, "maxVolume"), &high);
    s->numbers[VOLUME].has = json_number(json_at(of, "volume"), &s->numbers[VOLUME].now) && s->numbers[VOLUME].now >= 0 && high >= s->numbers[VOLUME].now;
    s->numbers[VOLUME].high = high;
    /* (what comes out by another box has that box's volume: it only takes more and less) */
    s->numbers[VOLUME].may = !json_text(json_at(of, "soundOutput"), word, sizeof word) || !strstr(word, "external") ;
    const struct json mute = json_at(of, its.length ? "muteStatus" : "muted");
    s->words[MUTE].has = s->words[MUTE].may = json_is(mute, "true") || json_is(mute, "false");
    strcpy(s->words[MUTE].now, json_is(mute, "true") ? "on" : "off");
    s->words[MUTE].choices = "on,off";
  }

  if (settings(tv, "\"pictureMode\"", &a, until) == NULL)
    read_mode(tv, a);
  const char* const KEYS[] = {"\"backlight\",\"contrast\",\"brightness\",\"color\"", "\"sharpness\"", "\"peakBrightness\"", "\"hdrDynamicToneMapping\""};
  for (size_t k = 0; k < sizeof KEYS / sizeof *KEYS; ++k)
  {
    /* (one that has none of a name says nothing of the others that are asked with it) */
    if ((wrong = settings(tv, KEYS[k], &a, until)) != NULL)
    {
      if (strcmp(wrong, "cannot") == 0)
        continue;
      return wrong;
    }
    for (int i = BACKLIGHT; i < NUMBERS; ++i)
    {
      int now;
      if (!json_number(json_at(a, PICTURE[i].name), &now) || now < 0 || now > PICTURE[i].high)
        continue;
      s->numbers[i].has = true;
      s->numbers[i].may = g_writes || tv->code[0];
      s->numbers[i].now = now;
      s->numbers[i].high = PICTURE[i].high;
    }
    for (int i = PEAK; i <= TONEMAP; ++i)
      if (json_text(json_at(a, CHOICES[i].name), word, MOST_WORD) && one_of(CHOICES[i].choices, word))
      {
        s->words[i].has = true;
        s->words[i].may = g_writes;
        s->words[i].choices = CHOICES[i].choices;
        strcpy(s->words[i].now, word);
      }
  }
  /* what it can be put in: all of its own, or those that IP Control has a word for */
  s->words[MODE].may = s->words[MODE].has && (g_writes || tv->code[0]);
  for (int k = 0; k < KINDS && s->words[MODE].may; ++k)
  {
    char* out = s->modes[k];
    for (const char* at = ALL_MODES[k]; *at; at += strcspn(at, ","), at += *at == ',')
    {
      char one[MOST_WORD];
      snprintf(one, sizeof one, "%.*s", (int)strcspn(at, ","), at);
      if (g_writes || written(one))
        sprintf(out + strlen(out), "%s%s", *out ? "," : "", one);
    }
  }
  return NULL;
}

static const char* lg_peek(struct tv* tv, long long until)
{
  struct json a;
  const char* wrong = settings(tv, "\"pictureMode\"", &a, until);
  if (wrong)
    return wrong;
  read_mode(tv, a);
  if ((wrong = settings(tv, "\"backlight\"", &a, until)) != NULL)
    return wrong;
  return json_number(json_at(a, "backlight"), &tv->state.numbers[BACKLIGHT].now) ? NULL : "cannot";
}

static const char* lg_open(struct tv* tv, long long until)
{
  struct json a;
  char payload[128];
  int now;
  const char* wrong = enter(tv, tv->pin, false, until);
  if (wrong)
    return wrong;
  /* whether it takes what it says: its own value, given back to it */
  g_writes = !settings(tv, "\"backlight\"", &a, until) && json_number(json_at(a, "backlight"), &now) && now >= 0 && now <= 100 &&
             snprintf(payload, sizeof payload, "{\"category\":\"picture\",\"settings\":{\"backlight\":%d}}", now) > 0 &&
             !ask(tv, "settings/setSystemSettings", payload, &a, until);
  /* the code, only where it is of use: with something that changes nothing */
  g_way = g_writes ? "free" : "wanted";
  if (!g_writes && tv->code[0])
  {
    const long long own = clock_ms() + 2500;
    wrong = command(tv, "GET_IPCONTROL_STATE", own < until ? own : until);
    g_way = !wrong || strcmp(wrong, "cannot") == 0 ? "good" : strcmp(wrong, "code") == 0 ? "wrong" : "closed";
  }
  if (strcmp(g_way, "good") != 0)
    tv->code[0] = 0;
  return tv->wire.fd < 0 ? "silent" : NULL;
}

/* ----------------------------------------------------------------------------------------------------- what it is told */

/* Waits for it to say that a setting is what it was told */
static const char* until_it_is(struct tv* tv, const char* name, const char* value, long long until)
{
  const long long own = clock_ms() + MS_TO_SETTLE;
  char key[64];
  struct json a;
  snprintf(key, sizeof key, "\"%s\"", name);
  for (;;)
  {
    const char* wrong = settings(tv, key, &a, until);
    if (wrong)
      return wrong;
    if (json_is(json_at(a, name), value))
      return NULL;
    if (clock_ms() + 150 > (own < until ? own : until))
      return "ignored";
    wait_ms(150);
  }
}

static const char* put(struct tv* tv, const char* name, const char* value, bool number, const char* other, long long until)
{
  char text[160];
  struct json a;
  const char* wrong;
  if (g_writes)
  {
    snprintf(text, sizeof text, number ? "{\"category\":\"picture\",\"settings\":{\"%s\":%s}}" : "{\"category\":\"picture\",\"settings\":{\"%s\":\"%s\"}}", name, value);
    wrong = ask(tv, "settings/setSystemSettings", text, &a, until);
  }
  else
    wrong = tv->code[0] && other ? command(tv, other, until) : "cannot";
  return wrong ? wrong : until_it_is(tv, name, value, until);
}

static const char* lg_number(struct tv* tv, enum number which, int value, long long until)
{
  char text[64], other[64];
  struct json a;
  if (which == VOLUME)
  {
    snprintf(text, sizeof text, "{\"volume\":%d}", value);
    return ask(tv, "audio/setVolume", text, &a, until);
  }
  snprintf(text, sizeof text, "%d", value);
  snprintf(other, sizeof other, "%s %d", PICTURE[which].command, value);
  return put(tv, PICTURE[which].name, text, true, other, until);
}

/* "active": the rest of it stays awake, and its sound with it */
static const char* screen(struct tv* tv, bool on, long long until)
{
  const long long own = clock_ms() + MS_TO_SETTLE;
  char word[MOST_NAME];
  struct json a;
  const char* wrong = ask(tv, on ? "com.webos.service.tvpower/power/turnOnScreen" : "com.webos.service.tvpower/power/turnOffScreen",
                          "{\"standbyMode\":\"active\"}", &a, until);
  if (wrong && strcmp(wrong, "cannot") == 0 && !on)
    g_screen = false;
  while (!wrong)
  {
    if ((wrong = power_of(tv, word, sizeof word, until)) != NULL || (strcasecmp(word, SCREEN_OFF) != 0) == on)
      break;
    if (clock_ms() + 150 > (own < until ? own : until))
      return "ignored";
    wait_ms(150);
  }
  return wrong;
}

static const char* lg_word(struct tv* tv, enum word which, const char* value, long long until)
{
  char other[64] = "";
  struct json a;
  if (which == PANEL)
    return screen(tv, strcmp(value, "on") == 0, until);
  if (which == MUTE)
    return ask(tv, "audio/setMute", strcmp(value, "on") == 0 ? "{\"mute\":true}" : "{\"mute\":false}", &a, until);
  if (which == MODE && written(value))
    snprintf(other, sizeof other, "PICTURE_MODE %s", written(value));
  return put(tv, CHOICES[which].name, value, false, other[0] ? other : NULL, until);
}

static const char* lg_act(struct tv* tv, enum act what, int input, long long until)
{
  char text[64];
  struct json a;
  switch (what)
  {
    case OFF:
      /* (one that is already going off would come back) */
      return tv->state.power == POWER_ON ? ask(tv, "system/turnOff", "{}", &a, until) : NULL;
    case INPUT:
    {
      snprintf(text, sizeof text, "{\"inputId\":\"HDMI_%d\"}", input);
      const char* wrong = ask(tv, "tv/switchInput", text, &a, until);
      if (!wrong || strcmp(wrong, "cannot") != 0)
        return wrong;
      snprintf(text, sizeof text, "{\"id\":\"com.webos.app.hdmi%d\"}", input);
      return ask(tv, "com.webos.applicationManager/launch", text, &a, until);
    }
    case LOUDER:
      return ask(tv, "audio/volumeUp", "{}", &a, until);
    case QUIETER:
      return ask(tv, "audio/volumeDown", "{}", &a, until);
    default:
      return "cannot";
  }
}

/* (only the greetings of the connection: nothing is asked to be told) */
static void lg_heard(struct tv* tv)
{
  struct json text;
  bool late;
  while (ws_next(&tv->wire, &text, clock_ms() + 1, &late))
    ;
  if (!late)
    wire_close(&tv->wire);
}

const struct brand_tv LG = {"lg", lg_pair, lg_open, lg_read, lg_peek, lg_number, lg_word, lg_act, lg_heard};
