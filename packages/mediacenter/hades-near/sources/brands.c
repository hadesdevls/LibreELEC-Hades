/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What each brand is asked, and what it answers. Written from what is published of each protocol, read as data; no code
 * of anybody's is here. None of it has been tried with the receiver itself (docs/tested.md has what has).
 *  - Denon and Marantz, TCP 23: lines that end in CR. "PW?" and "MS?" (the sound mode) are answered by all of them;
 *    "SYSDA ?" (what comes in, in words), "SYSMI ?" (how it plays it), "SSINFAISFSV ?" (its rate) and "OPINFINS ?" and
 *    "OPINFASP ?" (its channels and the speakers that sound: a digit each, 2 if it does) by those of the last years.
 *    Another, "SSINFAISSIG ?", gives a number instead of the words, and the numbers are not the same in every model:
 *    it is not asked. And of the digits only the first nine are the same in the two lists of them that there are
 *    (13.1 channels, and 11.1): of the others it is only said how many.
 *  - Onkyo, Pioneer and Integra, eISCP, TCP 60128: messages in a packet with "ISCP", its sizes, and "!1" and a command
 *    of three letters. "IFAQSTN" is answered with fields between commas: where it comes in, the format, the rate, the
 *    channels, the mode, the channels that go out.
 *  - Yamaha, Yamaha Extended Control, HTTP on port 80: getSignalInfo of the main zone, in JSON.
 *  - Sonos, UPnP, HTTP on port 1400: GetZoneInfo of DeviceProperties, whose HTAudioIn has the codec in its low half, and
 *    in the high one the channels, the bass ones and the height ones.
 *  - Anthem, TCP 14999: "Z1AIF?" (the format), "Z1AIC?" (the channels), "Z1SRT?" (the rate) and "Z1ALM?" (the mode), each
 *    answer with its number and a semicolon.
 *  - Arcam and JBL Synthesis, TCP 50000: 0x21, the zone, the command, how many bytes, 0xF0 (which asks) and 0x0D; the
 *    answer has a byte more after the command, 0 if it is one. 0x00 is the power, 0x43 the format and its channels, 0x44
 *    the rate, 0x10 and 0x11 the mode with two channels and with more.
 */
#include "near.h"

#include <string.h>

#define Q(text) {text, sizeof text - 1}
#define BIT(speaker) (1u << (speaker))

static bool starts(const char* text, const char* with)
{
  return strncmp(text, with, strlen(with)) == 0;
}

/* The line that ends at a byte, of what has come from *at on, without what is not text; false: it has not ended */
static bool line_of(const char* bytes, size_t length, size_t* at, char end, char* out, size_t size)
{
  const char* from = bytes + *at;
  const char* to = memchr(from, end, length - *at);
  if (!to)
    return false;
  clean(out, size, from, (size_t)(to - from));
  *at += (size_t)(to - from) + 1;
  return true;
}

static void put(char out[MOST_TEXT], const char* text)
{
  clean(out, MOST_TEXT, text, strlen(text));
}

/* ------------------------------------------------------------------------------------------------- Denon and Marantz */

static const struct question DENON[] = {Q("PW?\r"),           Q("MS?\r"),        Q("SYSDA ?\r"),    Q("SYSMI ?\r"),
                                        Q("SSINFAISFSV ?\r"), Q("OPINFINS ?\r"), Q("OPINFASP ?\r"), {NULL, 0}};

static enum reading denon(const char* bytes, size_t length, struct heard* heard)
{
  static const enum speaker PLACES[9] = {FL, FR, FC, LFE, SL, SR, BL, BR, BC};
  char line[128], plain[MOST_TEXT] = "";
  bool known = false, has[5] = {false};
  for (size_t at = 0; line_of(bytes, length, &at, '\r', line, sizeof line);)
  {
    if (starts(line, "PW"))
    {
      known = true;
      heard->standby = strcmp(line, "PWSTANDBY") == 0;
    }
    /* (MSQUICK and MSSMART are the buttons that keep a set of choices, and say nothing of the sound) */
    else if (starts(line, "MS") && !starts(line, "MSQUICK") && !starts(line, "MSSMART"))
    {
      known = true;
      put(plain, line + 2);
    }
    else if (starts(line, "SYSDA "))
    {
      has[0] = true;
      put(heard->said, line + 6);
      heard->format = format_of(heard->said);
    }
    else if (starts(line, "SYSMI "))
    {
      has[1] = true;
      put(heard->mode, line + 6);
    }
    else if (starts(line, "SSINFAISFSV"))
    {
      has[2] = true;
      heard->rate = rate_of(line + 11);
    }
    else if (starts(line, "OPINFINS") || starts(line, "OPINFASP"))
    {
      const bool out = line[6] == 'S' && line[7] == 'P';
      const char* digits = line + 8 + (line[8] == ' ');
      uint32_t places = 0;
      unsigned int more = 0;
      for (size_t i = 0; digits[i] >= '0' && digits[i] <= '9'; ++i)
        if (digits[i] == '2')
        {
          if (i < sizeof PLACES / sizeof *PLACES)
            places |= BIT(PLACES[i]);
          else
            ++more;
        }
      has[out ? 4 : 3] = true;
      if (out)
      {
        heard->speakers = places;
        heard->more = more;
      }
      else
      {
        heard->in[1] = (places & BIT(LFE)) != 0;
        heard->in[0] = (uint8_t)(__builtin_popcount(places) - heard->in[1]);
      }
    }
  }
  if (!heard->mode[0])
    put(heard->mode, plain);
  if (heard->standby)
    return WHOLE;
  /* (something that talks in lines and is not one of them says none of these) */
  if (!known && length > 512)
    return NOT_ONE;
  return known && has[0] && has[1] && has[2] && has[3] && has[4] ? WHOLE : MORE;
}

/* -------------------------------------------------------------------------------------------- Onkyo, Pioneer, Integra */

#define ISCP(size, command) Q("ISCP\0\0\0\x10\0\0\0" size "\x01\0\0\0!1" command "\r")
static const struct question ONKYO[] = {ISCP("\x0a", "PWRQSTN"), ISCP("\x0a", "IFAQSTN"), {NULL, 0}};

/* The next message of three letters and what goes with them; 0: there is none yet; -1: this is not eISCP */
static int packet(const char* bytes, size_t length, size_t* at, const char** text, size_t* size)
{
  const unsigned char* p = (const unsigned char*)bytes + *at;
  const size_t left = length - *at;
  if (memcmp(p, "ISCP", left < 4 ? left : 4) != 0)
    return -1;
  if (left < 16)
    return 0;
  const uint32_t head = (uint32_t)p[4] << 24 | (uint32_t)p[5] << 16 | (uint32_t)p[6] << 8 | p[7];
  const uint32_t data = (uint32_t)p[8] << 24 | (uint32_t)p[9] << 16 | (uint32_t)p[10] << 8 | p[11];
  if (head < 16 || head > 64 || data < 5 || data > 8192)
    return -1;
  if (left < head + data)
    return 0;
  *text = bytes + *at + head;
  *size = data;
  *at += head + data;
  return (*text)[0] == '!' ? 1 : -1;
}

static enum reading onkyo(const char* bytes, size_t length, struct heard* heard)
{
  bool power = false, sound = false;
  const char* text;
  size_t size, at = 0;
  int one;
  while ((one = packet(bytes, length, &at, &text, &size)) > 0)
  {
    if (memcmp(text + 2, "PWR", 3) == 0)
    {
      power = true;
      heard->standby = size >= 7 && memcmp(text + 5, "00", 2) == 0;
    }
    else if (memcmp(text + 2, "IFA", 3) == 0)
    {
      char field[6][MOST_TEXT] = {""};
      size_t from = 5;
      sound = true;
      for (size_t f = 0; f < 6 && from < size; ++f)
      {
        size_t to = from;
        while (to < size && text[to] != ',' && text[to] != 0x1a && text[to] != '\r' && text[to] != '\n')
          ++to;
        clean(field[f], MOST_TEXT, text + from, to - from);
        if (to >= size || text[to] != ',')
          break;
        from = to + 1;
      }
      memcpy(heard->said, field[1], MOST_TEXT);
      heard->format = format_of(field[1]);
      heard->rate = rate_of(field[2]);
      layout_of(field[3], heard->in);
      memcpy(heard->mode, field[4], MOST_TEXT);
      layout_of(field[5], heard->out);
    }
  }
  if (one < 0)
    return NOT_ONE;
  return heard->standby || (power && sound) ? WHOLE : MORE;
}

/* ------------------------------------------------------------------------------------------------------ HTTP, and Yamaha */

/* Where the body of an answer starts, and in *whole whether it has all come; NULL: not yet; in *bad: it is no good answer */
static const char* body_of(const char* bytes, size_t length, size_t* size, bool* whole, bool* bad)
{
  static const char KEY[] = "content-length:";
  const char* end = length < 4 ? NULL : memmem(bytes, length, "\r\n\r\n", 4);
  *whole = false;
  *bad = memcmp(bytes, "HTTP/1.", length < 7 ? length : 7) != 0 || (length >= 12 && memcmp(bytes + 8, " 200", 4) != 0) || (end && end - bytes < 12);
  if (!end || *bad)
    return NULL;
  *size = length - (size_t)(end + 4 - bytes);
  for (const char* line = bytes; line < end;)
  {
    const char* next = memmem(line, (size_t)(end + 2 - line), "\r\n", 2);
    size_t k = 0;
    while (KEY[k] && line + k < next && (line[k] | (line[k] >= 'A' && line[k] <= 'Z' ? 0x20 : 0)) == KEY[k])
      ++k;
    if (!KEY[k])
    {
      size_t said = 0;
      for (line += k; line < next && said < 1000000; ++line)
        if (*line >= '0' && *line <= '9')
          said = said * 10 + (size_t)(*line - '0');
      *whole = *size >= said;
      if (*whole)
        *size = said;
    }
    line = next + 2;
  }
  return end + 4;
}

static const struct question YAMAHA[] = {
    Q("GET /YamahaExtendedControl/v1/main/getSignalInfo HTTP/1.0\r\nHost: receiver\r\nConnection: close\r\n\r\n"), {NULL, 0}};

/* What the player needs of JSON: the values that are not an object nor a list, with the names on the way to each */
struct json
{
  const char* at;
  const char* end;
  int depth;
};
static bool json_text(struct json* j, char* out, size_t size)
{
  size_t n = 0;
  for (++j->at; j->at < j->end && *j->at != '"'; ++j->at)
  {
    char c = *j->at;
    if (c == '\\')
    {
      if (++j->at >= j->end)
        return false;
      c = *j->at;
      if (c == 'u')
      {
        if (j->end - j->at < 5)
          return false;
        j->at += 4;
        c = '?'; /* (its words are in English: none has one) */
      }
      else if (c == 'n' || c == 't' || c == 'r' || c == 'b' || c == 'f')
        c = ' ';
    }
    if (n + 1 < size)
      out[n++] = c;
  }
  out[n] = 0;
  if (j->at >= j->end)
    return false;
  ++j->at;
  return true;
}
static void json_space(struct json* j)
{
  while (j->at < j->end && (*j->at == ' ' || *j->at == '\t' || *j->at == '\r' || *j->at == '\n'))
    ++j->at;
}
static bool json_value(struct json* j, const char* in, const char* name, void (*tell)(void*, const char*, const char*, const char*), void* who)
{
  char text[MOST_TEXT];
  json_space(j);
  if (j->at >= j->end)
    return false;
  const char open = *j->at;
  if (open == '{' || open == '[')
  {
    const char close = open == '{' ? '}' : ']';
    if (++j->depth > 8)
      return false;
    ++j->at;
    json_space(j);
    if (j->at < j->end && *j->at == close)
    {
      ++j->at;
      --j->depth;
      return true;
    }
    for (;;)
    {
      char key[32] = "";
      json_space(j);
      if (open == '{')
      {
        if (j->at >= j->end || *j->at != '"' || !json_text(j, key, sizeof key))
          return false;
        json_space(j);
        if (j->at >= j->end || *j->at++ != ':')
          return false;
      }
      if (!json_value(j, name, key, tell, who))
        return false;
      json_space(j);
      if (j->at >= j->end)
        return false;
      const char c = *j->at++;
      if (c == close)
        break;
      if (c != ',')
        return false;
    }
    --j->depth;
    return true;
  }
  if (open == '"')
  {
    if (!json_text(j, text, sizeof text))
      return false;
  }
  else
  {
    size_t n = 0;
    for (; j->at < j->end && ((*j->at >= '0' && *j->at <= '9') || (*j->at >= 'a' && *j->at <= 'z') || *j->at == '-' || *j->at == '.' || *j->at == '+' || *j->at == 'E'); ++j->at)
      if (n + 1 < sizeof text)
        text[n++] = *j->at;
    text[n] = 0;
    if (!n)
      return false;
  }
  tell(who, in, name, text);
  return true;
}

struct signal
{
  struct heard* heard;
  bool answered, good, wrong;
};
static void yamaha_says(void* who, const char* in, const char* name, const char* value)
{
  struct signal* s = who;
  if (!in[0] && strcmp(name, "response_code") == 0)
  {
    s->answered = true;
    s->good = strcmp(value, "0") == 0;
  }
  else if (strcmp(in, "audio") == 0 && strcmp(name, "format") == 0)
    put(s->heard->said, value);
  else if (strcmp(in, "audio") == 0 && strcmp(name, "fs") == 0)
    s->heard->rate = rate_of(value);
  else if (strcmp(in, "audio") == 0 && strcmp(name, "error") == 0)
    s->wrong = strcmp(value, "0") != 0;
}
static enum reading yamaha(const char* bytes, size_t length, struct heard* heard)
{
  bool whole, bad;
  size_t size = 0;
  const char* body = body_of(bytes, length, &size, &whole, &bad);
  if (bad)
    return NOT_ONE;
  if (!body)
    return MORE;
  struct json j = {body, body + size, 0};
  struct signal s = {heard, false, false, false};
  /* (with no Content-Length it has all come when it is a whole object) */
  if (!json_value(&j, "", "", yamaha_says, &s) || !s.answered)
    return whole ? NOT_ONE : MORE;
  heard->format = s.good && !s.wrong ? format_of(heard->said) : UNKNOWN;
  if (!s.good)
    heard->rate = 0;
  return WHOLE;
}

/* --------------------------------------------------------------------------------------------------------------- Sonos */

#define SOAP                                                                                                                              \
  "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "                                             \
  "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:GetZoneInfo "                                                 \
  "xmlns:u=\"urn:schemas-upnp-org:service:DeviceProperties:1\"></u:GetZoneInfo></s:Body></s:Envelope>"
static const struct question SONOS[] = {
    Q("POST /DeviceProperties/Control HTTP/1.0\r\nHost: receiver\r\nConnection: close\r\nContent-Type: text/xml; charset=\"utf-8\"\r\n"
      "SOAPACTION: \"urn:schemas-upnp-org:service:DeviceProperties:1#GetZoneInfo\"\r\nContent-Length: 264\r\n\r\n" SOAP),
    {NULL, 0}};
_Static_assert(sizeof SOAP - 1 == 264, "the length that is said of it");

bool mark_of(const char* text, size_t length, const char* name, char* out, size_t size)
{
  const size_t n = strlen(name);
  for (const char *at = text, *const end = text + length; (at = memchr(at, '<', (size_t)(end - at))) != NULL;)
  {
    ++at;
    if ((size_t)(end - at) <= n || memcmp(at, name, n) != 0 || at[n] != '>')
      continue;
    at += n + 1;
    const char* to = memchr(at, '<', (size_t)(end - at));
    if (!to)
      return false;
    clean(out, size, at, (size_t)(to - at));
    return true;
  }
  return false;
}

static enum reading sonos(const char* bytes, size_t length, struct heard* heard)
{
  static const struct
  {
    uint16_t codec;
    enum format format;
  } CODECS[] = {{0, SILENCE},  {2, PCM},      {7, DD},   {18, DD},         {21, SILENCE}, {22, SILENCE},
                {33, DD},      {56, DD},      {57, DD},  {58, DDP},        {59, DDP_ATMOS}, {60, TRUEHD},
                {61, TRUEHD_ATMOS}, {62, MAT}, {63, MAT_ATMOS}, {64, AAC}, {65, DTS},     {66, DTS},     {67, DTS}};
  bool whole, bad;
  size_t size = 0;
  char number[16];
  const char* body = body_of(bytes, length, &size, &whole, &bad);
  if (bad)
    return NOT_ONE;
  if (!body)
    return MORE;
  if (!mark_of(body, size, "HTAudioIn", number, sizeof number))
    return whole ? NOT_ONE : MORE;
  unsigned long long said = 0;
  for (const char* c = number; *c; ++c)
  {
    if (*c < '0' || *c > '9' || said > UINT32_MAX)
      return NOT_ONE;
    said = said * 10 + (unsigned int)(*c - '0');
  }
  if (!number[0] || said > UINT32_MAX)
    return NOT_ONE;
  for (size_t i = 0; i < sizeof CODECS / sizeof *CODECS; ++i)
    if (CODECS[i].codec == (said & 0xffff))
      heard->format = CODECS[i].format;
  if (heard->format != SILENCE && (said >> 24) <= 15)
  {
    heard->in[0] = (uint8_t)(said >> 24);
    heard->in[1] = (uint8_t)(said >> 20 & 15);
    heard->in[2] = (uint8_t)(said >> 16 & 15);
  }
  return WHOLE;
}

/* -------------------------------------------------------------------------------------------------------------- Anthem */

static const struct question ANTHEM[] = {Q("Z1POW?;"), Q("Z1AIF?;"), Q("Z1AIC?;"), Q("Z1SRT?;"), Q("Z1ALM?;"), {NULL, 0}};

static enum reading anthem(const char* bytes, size_t length, struct heard* heard)
{
  static const enum format KINDS[] = {SILENCE, ANALOG, PCM, DD, DSD, DTS, ATMOS};
  static const char* const SAID[] = {"No audio", "Analog", "PCM", "Dolby", "DSD", "DTS", "Atmos"};
  static const uint8_t LAYOUTS[][2] = {{0, 0}, {0, 0}, {1, 0}, {2, 0}, {5, 1}, {6, 1}, {7, 1}};
  static const char* const MODES[] = {"",           "AnthemLogic Cinema", "AnthemLogic Music", "PLII Movie", "PLII Music",     "Neo Cinema",
                                      "Neo Music",  "All Channel",        "All Channel Mono",  "Mono",       "Mono-Academy",   "Mono (L)",
                                      "Mono (R)",   "High Blend",         "Dolby Surround",    "Neo Cinema", "Neo Music"};
  char line[64];
  bool power = false, has[4] = {false};
  for (size_t at = 0; line_of(bytes, length, &at, ';', line, sizeof line);)
  {
    /* ("!" and a letter before a question that it does not know, or that it cannot answer now) */
    const bool refused = line[0] == '!' && line[1];
    const char* text = refused ? line + 2 : line;
    static const char* const ASKED[] = {"Z1AIF", "Z1AIC", "Z1SRT", "Z1ALM"};
    for (size_t i = 0; i < 4; ++i)
      if (starts(text, ASKED[i]))
        has[i] = true;
    if (refused)
      continue;
    unsigned int number = 0;
    const char* digits = strlen(text) > 5 ? text + 5 : "";
    for (const char* c = digits; *c >= '0' && *c <= '9' && number < 100; ++c)
      number = number * 10 + (unsigned int)(*c - '0');
    if (!*digits)
      continue;
    if (starts(text, "Z1POW"))
    {
      power = true;
      heard->standby = number == 0;
    }
    else if (starts(text, "Z1AIF") && number < sizeof KINDS / sizeof *KINDS)
    {
      heard->format = KINDS[number];
      put(heard->said, SAID[number]);
    }
    else if (starts(text, "Z1AIC") && number < sizeof LAYOUTS / sizeof *LAYOUTS)
      memcpy(heard->in, LAYOUTS[number], 2);
    else if (starts(text, "Z1SRT"))
      heard->rate = rate_of(digits);
    else if (starts(text, "Z1ALM") && number < sizeof MODES / sizeof *MODES)
      put(heard->mode, MODES[number]);
  }
  /* (its "Dolby" is any that has no Atmos: Dolby Digital would be to say more than it does) */
  if (heard->format == DD)
    heard->format = UNKNOWN;
  if (power && heard->standby)
    return WHOLE;
  if (!power && length > 512)
    return NOT_ONE;
  return power && has[0] && has[1] && has[2] && has[3] ? WHOLE : MORE;
}

/* ---------------------------------------------------------------------------------------------- Arcam and JBL Synthesis */

#define ARC(command) Q("\x21\x01" command "\x01\xf0\x0d")
static const struct question ARCAM[] = {ARC("\x00"), ARC("\x43"), ARC("\x44"), ARC("\x10"), ARC("\x11"), {NULL, 0}};

static enum reading arcam(const char* bytes, size_t length, struct heard* heard)
{
  static const struct
  {
    unsigned char code;
    enum format format;
    const char* said;
  } KINDS[] = {{0x00, PCM, "PCM"},
               {0x01, ANALOG, "Analogue Direct"},
               {0x02, DD, "Dolby Digital"},
               {0x03, DD, "Dolby Digital EX"},
               {0x04, DD, "Dolby Digital Surround"},
               {0x05, DDP, "Dolby Digital Plus"},
               {0x06, TRUEHD, "Dolby TrueHD"},
               {0x07, DTS, "DTS"},
               {0x08, DTS_96, "DTS 96/24"},
               {0x09, DTS_ES, "DTS-ES Matrix"},
               {0x0a, DTS_ES, "DTS-ES Discrete"},
               {0x0b, DTS_ES, "DTS-ES Matrix 96/24"},
               {0x0c, DTS_ES, "DTS-ES Discrete 96/24"},
               {0x0d, DTSHD_MA, "DTS-HD Master Audio"},
               {0x0e, DTSHD_HR, "DTS-HD High Res Audio"},
               {0x0f, DTS_EXPRESS, "DTS Low Bit Rate"},
               {0x10, DTS, "DTS Core"},
               {0x13, SILENCE, "PCM Zero"},
               {0x15, SILENCE, ""},
               {0x16, ATMOS, "Dolby Atmos"},
               {0x17, DTSX, "DTS:X"},
               {0x18, IMAX, "IMAX Enhanced"},
               {0x19, AURO, "Auro-3D"}};
  /* (0x02 to 0x0d; from 0x10 on, the same ones with a bass channel) */
  static const uint8_t BEDS[16] = {2, 1, 2, 3, 4, 5, 6, 4, 3, 4, 5, 6, 7, 5, 2, 2};
  static const unsigned int RATES[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
  static const struct
  {
    unsigned char two, more;
    const char* name;
  } MODES[] = {{0x01, 0x00, "Stereo"},          {0x04, 0x06, "Dolby Surround"},         {0x07, 0x00, "DTS Neo:6 Cinema"}, {0x08, 0x00, "DTS Neo:6 Music"},
               {0x0a, 0x00, "DTS Neural:X"},    {0x0b, 0x0b, "Logic7 Immersion"},       {0x0c, 0x0c, "DTS Virtual:X"},    {0x0d, 0x0d, "Dolby Virtual Height"},
               {0x0e, 0x0e, "Auro-3D"},         {0x0f, 0x0f, "Auro-Matic 3D"},          {0x10, 0x10, "Auro-2D"},          {0x09, 0x00, "Multi Channel Stereo"},
               {0x00, 0x01, "Stereo Downmix"},  {0x00, 0x02, "Multi Channel"}};
  const unsigned char* p = (const unsigned char*)bytes;
  bool has[0x45] = {false};
  unsigned char modes[2] = {0, 0};
  size_t at = 0;
  while (length - at >= 6)
  {
    const unsigned char* a = p + at;
    const size_t size = a[4];
    if (a[0] != 0x21)
      return NOT_ONE;
    if (length - at < 6 + size)
      break;
    if (a[5 + size] != 0x0d)
      return NOT_ONE;
    at += 6 + size;
    if (a[1] != 1 || a[2] > 0x44)
      continue;
    has[a[2]] = true;
    if (a[3] != 0 || size < 1)
      continue; /* (it does not have it, or not now) */
    const unsigned char value = a[5];
    if (a[2] == 0x00)
      heard->standby = value == 0;
    else if (a[2] == 0x43)
    {
      for (size_t i = 0; i < sizeof KINDS / sizeof *KINDS; ++i)
        if (KINDS[i].code == value)
        {
          heard->format = KINDS[i].format;
          put(heard->said, KINDS[i].said);
        }
      if (size >= 2 && a[6] < 0x20 && heard->format != SILENCE)
      {
        heard->in[0] = BEDS[a[6] & 15];
        heard->in[1] = a[6] >= 0x10;
      }
    }
    else if (a[2] == 0x44)
      heard->rate = value < sizeof RATES / sizeof *RATES ? RATES[value] : 0;
    else if (a[2] == 0x10 || a[2] == 0x11)
      modes[a[2] - 0x10] = value;
  }
  if (length > at && p[at] != 0x21)
    return NOT_ONE;
  const bool two = heard->in[0] && heard->in[0] <= 2;
  for (size_t i = 0; i < sizeof MODES / sizeof *MODES; ++i)
    if (heard->in[0] && modes[two ? 0 : 1] && (two ? MODES[i].two : MODES[i].more) == modes[two ? 0 : 1])
      put(heard->mode, MODES[i].name);
  if (has[0] && heard->standby)
    return WHOLE;
  return has[0] && has[0x43] && has[0x44] && has[0x10] && has[0x11] ? WHOLE : MORE;
}

const struct brand BRANDS[] = {
    {"denon", 23, DENON, denon},   {"onkyo", 60128, ONKYO, onkyo},   {"yamaha", 80, YAMAHA, yamaha},
    {"sonos", 1400, SONOS, sonos}, {"anthem", 14999, ANTHEM, anthem}, {"arcam", 50000, ARCAM, arcam},
};
const size_t BRANDS_COUNT = sizeof BRANDS / sizeof *BRANDS;

const struct brand* brand_of(const char* name)
{
  for (size_t i = 0; i < BRANDS_COUNT; ++i)
    if (strcmp(BRANDS[i].name, name) == 0)
      return &BRANDS[i];
  return NULL;
}
