/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What hades-near understands of a receiver's words, and of its answers cut anywhere: formats.c, brands.c, and what
 * seek.c reads of who answers.
 */
#include "near.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int g_bad, g_all;
static void check(bool good, const char* what, const char* got)
{
  ++g_all;
  if (!good)
  {
    ++g_bad;
    printf("FAIL: %s: %s\n", what, got);
  }
}
long long clock_ms(void)
{
  return 0;
}

static void formats(void)
{
  static const struct
  {
    const char* said;
    enum format is;
  } SAID[] = {
      /* Denon and Marantz */
      {"PCM", PCM}, {"PCM             ", PCM}, {"Multi Ch In", UNKNOWN}, {"Dolby Audio - DD", DD}, {"Dolby Audio - DD+", DDP},
      {"Dolby Audio-DD+", DDP}, {"Dolby Audio-DD+DSUR", DD}, {"Dolby Audio - DD + DSUR", DD}, {"Dolby Audio - DD+   + DSUR", DDP},
      {"Dolby Audio - TrueHD", TRUEHD}, {"Dolby Atmos", ATMOS}, {"Atmos/TrueHD", TRUEHD_ATMOS}, {"Dolby Atmos - DD+", DDP_ATMOS},
      {"Dolby D", DD}, {"Dolby D+", DDP}, {"Dolby D EX", DD}, {"Dolby HD", UNKNOWN}, {"DTS", DTS}, {"DTS Surround", DTS},
      {"DTS 96/24", DTS_96}, {"DTS ES DSCRT6.1", DTS_ES}, {"DTS ES MTRX6.1", DTS_ES}, {"DTS-HD MSTR", DTSHD_MA}, {"DTS HD", DTSHD},
      {"DTS EXPRESS", DTS_EXPRESS}, {"DTS:X", DTSX}, {"DTS:X MSTR", DTSX}, {"IMAX DTS:X", IMAX}, {"IMAX DTS", IMAX}, {"Auro-3D", AURO},
      {"MPEG2 AAC", AAC}, {"MPEG4 AAC", AAC}, {"DSD", DSD}, {"DSD Direct", DSD}, {"Unknown", UNKNOWN}, {"", UNKNOWN}, {"---", UNKNOWN},
      {"Dolby Audio - Dolby Digital", DD}, {"Dolby Audio - Dolby Digital Plus", DDP}, {"Dolby Audio - Dolby TrueHD", TRUEHD},
      /* Onkyo, Pioneer, Integra */
      {"Dolby Digital", DD}, {"Dolby D + ", DD}, {"Dolby Digital Plus", DDP}, {"Dolby TrueHD", TRUEHD}, {"DTS-HD Master Audio", DTSHD_MA},
      {"DTS-HD High Resolution", DTSHD_HR}, {"DTS-HD High Res Audio", DTSHD_HR}, {"DTS-HD MA", DTSHD_MA}, {"Multichannel PCM", PCM},
      {"Dolby Atmos/Dolby TrueHD", TRUEHD_ATMOS}, {"Atmos - TrueHD", TRUEHD_ATMOS}, {"Dolby Atmos/DD+", DDP_ATMOS}, {"Dolby MAT", MAT},
      {"Atmos (MAT)", MAT_ATMOS}, {"Analog", ANALOG}, {"No Signal", SILENCE},
      /* Yamaha */
      {"Dolby Atmos/DD Plus", DDP_ATMOS}, {"DD Plus", DDP}, {"dts HD Master", DTSHD_MA}, {"dts HD High", DTSHD_HR}, {"dts-HD Mstr", DTSHD_MA},
      {"dts X", DTSX}, {"DTSX", DTSX}, {"---", UNKNOWN}, {"No Signal", SILENCE}, {"E-AC-3", DDP}, {"AC3", DD}, {"AC-3", DD},
      /* and what sounds like one and is not */
      {"Dolby Surround", UNKNOWN}, {"Format", UNKNOWN}, {"Matrix", UNKNOWN}, {"DOLBY ATMOS MATRIX", ATMOS}, {"DTS Neural:X", DTS},
  };
  for (size_t i = 0; i < sizeof SAID / sizeof *SAID; ++i)
    check(format_of(SAID[i].said) == SAID[i].is, SAID[i].said, FORMATS[format_of(SAID[i].said)]);
  /* a text of any length is read as what fits of it */
  char lots[5000];
  memset(lots, 'D', sizeof lots);
  lots[sizeof lots - 1] = 0;
  check(format_of(lots) == UNKNOWN, "five thousand letters", FORMATS[format_of(lots)]);
}

static void numbers(void)
{
  static const struct
  {
    const char* said;
    unsigned int is;
  } RATE[] = {{"48K", 48000},    {" 48K", 48000},  {"441", 44100},  {"44.1kHz", 44100},  {"44,1 kHz", 44100}, {"44", 44100},   {"48 kHz", 48000},
              {"48.0 kHz", 48000}, {"96K", 96000}, {"192K", 192000}, {"192 kHz", 192000}, {"88", 88200},       {"88.2", 88200}, {"176.4kHz", 176400},
              {"1764", 176400},  {"32K", 32000},   {"48000", 48000}, {"192000", 192000},  {"NON", 0},          {"", 0},         {"---", 0},
              {"0", 0},          {"12", 0},        {"999999999999", 0}, {"384", 384000},   {"352.8", 352800}};
  for (size_t i = 0; i < sizeof RATE / sizeof *RATE; ++i)
  {
    char got[16];
    snprintf(got, sizeof got, "%u", rate_of(RATE[i].said));
    check(rate_of(RATE[i].said) == RATE[i].is, RATE[i].said, got);
  }
  static const struct
  {
    const char* said;
    uint8_t is[3];
  } LAYOUT[] = {{"5.1 ch", {5, 1, 0}},  {"5.1", {5, 1, 0}},       {"7.1.4 ch", {7, 1, 4}}, {"2.0 ch", {2, 0, 0}},   {"2 ch", {2, 0, 0}},  {"9.1.6", {9, 1, 6}},
                {"1 ch", {1, 0, 0}},    {"3/2.1", {2, 1, 0}},     {"", {0, 0, 0}},         {"Stereo", {0, 0, 0}},   {"48.1", {0, 0, 0}},  {"5.1.10", {5, 1, 0}},
                {"16.1", {0, 0, 0}},    {"7.1.4.2", {7, 1, 4}},   {"5.12", {0, 0, 0}},     {"HDMI 1", {0, 0, 0}},   {"12.4.8", {12, 4, 8}}};
  for (size_t i = 0; i < sizeof LAYOUT / sizeof *LAYOUT; ++i)
  {
    uint8_t out[3] = {0, 0, 0};
    char got[16];
    layout_of(LAYOUT[i].said, out);
    snprintf(got, sizeof got, "%u.%u.%u", out[0], out[1], out[2]);
    check(memcmp(out, LAYOUT[i].is, 3) == 0, LAYOUT[i].said[0] ? LAYOUT[i].said : "nothing", got);
  }
}

static void texts(void)
{
#define T(in, out) {in, sizeof in - 1, out}
  static const struct
  {
    const char* in;
    size_t length;
    const char* out;
  } CLEAN[] = {
      T("  a  b  ", "a b"), T("a\0b", "a b"), T("a\x1b[2Jb", "a (2Jb"), T("[B]Bold[/B]", "(B)Bold(/B)"), T("\x02\x07" "Atmos", "Atmos"), T("Sal\xc3\xb3n", "Sal\xc3\xb3n"),
      T("a\xc3", "a"), T("a\xff" "b", "a b"), T("Tom &amp; Ann &lt;1&gt;", "Tom & Ann <1>"), T("&quot;x&apos;&#39;", "\"x''"), T("&amp", "&amp"),
      T("a\xe2\x80\xae" "b", "a b") /* it turns the text around */, T("a\xe2\x80\x8b" "b", "a b") /* nobody sees it */, T("\xed\xa0\x80z", "z") /* half of a pair */,
      T("\xf0\x9f\x8e\xac", "\xf0\x9f\x8e\xac"), T("\xf4\x90\x80\x80z", "z"), T("\xc0\xafz", "z") /* a slash in two bytes */, T("\xe0\x80\xafz", "z"), T("\xc2\x9bz", "z"), T("", ""),
      T("a\xef\xbb\xbf" "b", "a b"), T("\xe9\x9f\xb3\xe5\xa3\xb0", "\xe9\x9f\xb3\xe5\xa3\xb0"),
  };
  char out[MOST_TEXT];
  for (size_t i = 0; i < sizeof CLEAN / sizeof *CLEAN; ++i)
  {
    char what[24];
    snprintf(what, sizeof what, "text %zu", i);
    /* (a copy of just its size, for the sanitizers) */
    char* copy = malloc(CLEAN[i].length + !CLEAN[i].length);
    memcpy(copy, CLEAN[i].in, CLEAN[i].length);
    clean(out, sizeof out, copy, CLEAN[i].length);
    free(copy);
    check(strcmp(out, CLEAN[i].out) == 0, what, out);
  }
  /* what does not fit is cut between two characters */
  char small[6];
  clean(small, sizeof small, "abcd\xc3\xb3", 6);
  check(strcmp(small, "abcd") == 0, "a letter of two bytes that does not fit", small);
  clean(small, sizeof small, "abc d", 5);
  check(strcmp(small, "abc d") == 0, "one that fits to the last byte", small);
  clean(small, sizeof small, "abcd e", 6);
  check(strcmp(small, "abcd") == 0, "no space at the end of what was cut", small);
}

/* ------------------------------------------------------------------------------------------------- what each brand says */

struct answer
{
  const char* what;
  const char* brand;
  const char* bytes;
  size_t length;
  enum reading how;
  const char* line; /* what the program would say of it */
};
#define A(what, brand, bytes, how, line) {what, brand, bytes, sizeof bytes - 1, how, line}
#define ANSWER "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
#define JSON(body, length) ANSWER "Content-Length: " length "\r\n\r\n" body
#define ZONE(number) ANSWER "\r\n<s:Envelope><s:Body><u:GetZoneInfoResponse><MACAddress>X</MACAddress><HTAudioIn>" number "</HTAudioIn><Flags>0</Flags></u:GetZoneInfoResponse></s:Body></s:Envelope>"
#define IFA(size, text) "ISCP\0\0\0\x10\0\0\0" size "\x01\0\0\0!1IFA" text "\x1a\r\n"
#define POWER(on) "ISCP\0\0\0\x10\0\0\0\x0a\x01\0\0\0!1PWR" on "\x1a\r\n"

static const struct answer ANSWERS[] = {
    A("Denon, TrueHD with Atmos", "denon",
      "PWON\rMSDOLBY ATMOS\rSYSDA Atmos/TrueHD\rSYSMI Dolby Atmos\rSSINFAISFSV 48K\rOPINFINS 22222222000000000000000000000000\rOPINFASP 22222200022000000000000000000000\r", WHOLE,
      "on truehd-atmos 48000 7.1.0 0.0.0 FL,FR,FC,LFE,SL,SR 2 [Dolby Atmos] [Atmos/TrueHD]"),
    A("Denon, 2.0 played by five", "denon", "PWON\rSYSDA PCM             \rSYSMI Dolby Surround\rSSINFAISFSV 441\rOPINFINS 22000000\rOPINFASP 22212200\r", WHOLE,
      "on pcm 44100 2.0.0 0.0.0 FL,FR,FC,SL,SR 0 [Dolby Surround] [PCM]"),
    A("Denon in standby", "denon", "PWSTANDBY\r", WHOLE, "standby unknown 0 0.0.0 0.0.0 - 0 [] []"),
    A("an older Denon", "denon", "PWON\rMSDTS SURROUND\r", MORE, "on unknown 0 0.0.0 0.0.0 - 0 [DTS SURROUND] []"),
    A("Denon's buttons are no mode", "denon", "PWON\rMSSTEREO\rMSQUICK ?\rMSSMART0\r", MORE, "on unknown 0 0.0.0 0.0.0 - 0 [STEREO] []"),
    A("half of a line of Denon", "denon", "PWON\rSYSDA Dolby Atm", MORE, "on unknown 0 0.0.0 0.0.0 - 0 [] []"),
    A("Onkyo, DTS-HD", "onkyo", POWER("01") IFA("\x4d", "HDMI 3,DTS-HD Master Audio,48 kHz,7.1 ch,DTS Surround,5.1 ch,0,0,0,00"), WHOLE,
      "on dtshd-ma 48000 7.1.0 5.1.0 - 0 [DTS Surround] [DTS-HD Master Audio]"),
    A("Onkyo, a field of nothing", "onkyo", POWER("01") IFA("\x14", "HDMI 1,,,,,,"), WHOLE, "on unknown 0 0.0.0 0.0.0 - 0 [] []"),
    A("Onkyo in standby", "onkyo", POWER("00"), WHOLE, "standby unknown 0 0.0.0 0.0.0 - 0 [] []"),
    A("no Onkyo", "onkyo", "SSH-2.0-OpenSSH_9.9\r\n", NOT_ONE, ""),
    A("an Onkyo that says that it says four thousand million bytes", "onkyo", "ISCP\0\0\0\x10\xff\xff\xff\xff\x01\0\0\0!1PWR01", NOT_ONE, ""),
    A("an Onkyo with a head of four thousand million bytes", "onkyo", "ISCP\xff\xff\xff\xff\0\0\0\x0a\x01\0\0\0!1PWR01", NOT_ONE, ""),
    A("Yamaha, DD+ with Atmos", "yamaha", JSON("{\"response_code\":0,\"audio\":{\"error\":0,\"format\":\"Dolby Atmos/DD+\",\"fs\":\"48 kHz\"}}", "81"), WHOLE,
      "on ddp-atmos 48000 0.0.0 0.0.0 - 0 [] [Dolby Atmos/DD+]"),
    A("Yamaha, with no length", "yamaha", ANSWER "\r\n{ \"response_code\" : 0 , \"audio\" : { \"error\" : 0 , \"format\" : \"PCM\" , \"fs\" : \"192 kHz\", \"bit\":\"24 bit\" }, \"x\":[1,2,{\"a\":null}] }", WHOLE,
      "on pcm 192000 0.0.0 0.0.0 - 0 [] [PCM]"),
    A("Yamaha that is off", "yamaha", ANSWER "\r\n{\"response_code\":5}", WHOLE, "on unknown 0 0.0.0 0.0.0 - 0 [] []"),
    A("Yamaha that does not understand what comes in", "yamaha", ANSWER "\r\n{\"response_code\":0,\"audio\":{\"error\":4,\"format\":\"DTS\",\"fs\":\"48 kHz\"}}", WHOLE,
      "on unknown 48000 0.0.0 0.0.0 - 0 [] [DTS]"),
    A("a format that is not the sound's", "yamaha", ANSWER "\r\n{\"response_code\":0,\"audio\":{\"format\":\"PCM\"},\"video\":{\"format\":\"DTS\"}}", WHOLE, "on pcm 0 0.0.0 0.0.0 - 0 [] [PCM]"),
    A("a page that is not a Yamaha's", "yamaha", "HTTP/1.1 404 Not Found\r\n\r\n", NOT_ONE, ""),
    A("a page with something else", "yamaha", JSON("<html></html>", "13"), NOT_ONE, ""),
    A("half of an answer of Yamaha", "yamaha", JSON("{\"response_code\":0,\"au", "81"), MORE, "on unknown 0 0.0.0 0.0.0 - 0 [] []"),
    A("lists inside lists", "yamaha", JSON("{\"x\":[[[[[[[[[[[[1]]]]]]]]]]]],\"response_code\":0}", "49"), NOT_ONE, ""),
    A("Sonos, Atmos in DD+", "sonos", ZONE("118751291"), WHOLE, "on ddp-atmos 0 7.1.4 0.0.0 - 0 [] []"),
    A("Sonos, Dolby 5.1", "sonos", ZONE("84934713"), WHOLE, "on dd 0 5.1.0 0.0.0 - 0 [] []"),
    A("Sonos, PCM", "sonos", ZONE("33554434"), WHOLE, "on pcm 0 2.0.0 0.0.0 - 0 [] []"),
    A("Sonos, no input", "sonos", ZONE("21"), WHOLE, "on none 0 0.0.0 0.0.0 - 0 [] []"),
    A("Sonos, one that is not known", "sonos", ZONE("84934777"), WHOLE, "on unknown 0 5.1.0 0.0.0 - 0 [] []"),
    A("Sonos, a number that is too large", "sonos", ZONE("99999999999999999999999"), NOT_ONE, ""),
    A("Sonos, no number", "sonos", ZONE("-1"), NOT_ONE, ""),
    A("Sonos, nothing", "sonos", ZONE(""), NOT_ONE, ""),
    A("Anthem, Atmos", "anthem", "Z1POW1;Z1AIF6;Z1AIC6;Z1SRT48;Z1ALM14;", WHOLE, "on atmos 48000 7.1.0 0.0.0 - 0 [Dolby Surround] [Atmos]"),
    A("Anthem says Dolby and no more", "anthem", "Z1POW1;Z1AIF3;Z1AIC4;Z1SRT48;Z1ALM0;", WHOLE, "on unknown 48000 5.1.0 0.0.0 - 0 [] [Dolby]"),
    A("an Anthem that does not know a question", "anthem", "Z1POW1;Z1AIF2;Z1AIC3;!EZ1SRT?;!RZ1ALM?;", WHOLE, "on pcm 0 2.0.0 0.0.0 - 0 [] [PCM]"),
    A("Anthem in standby", "anthem", "Z1POW0;", WHOLE, "standby unknown 0 0.0.0 0.0.0 - 0 [] []"),
    A("Arcam, TrueHD", "arcam",
      "\x21\x01\x00\x00\x01\x01\x0d\x21\x01\x43\x00\x02\x06\x1a\x0d\x21\x01\x44\x00\x01\x02\x0d\x21\x01\x10\x85\x00\x0d\x21\x01\x11\x00\x01\x06\x0d", WHOLE,
      "on truehd 48000 5.1.0 0.0.0 - 0 [Dolby Surround] [Dolby TrueHD]"),
    A("Arcam in standby", "arcam", "\x21\x01\x00\x00\x01\x00\x0d", WHOLE, "standby unknown 0 0.0.0 0.0.0 - 0 [] []"),
    A("an answer of Arcam's second zone", "arcam", "\x21\x02\x00\x00\x01\x00\x0d", MORE, "on unknown 0 0.0.0 0.0.0 - 0 [] []"),
    A("no Arcam", "arcam", "HTTP/1.1 400 Bad", NOT_ONE, ""),
    A("one of Arcam that does not end where it says", "arcam", "\x21\x01\x00\x00\x01\x00\x0c", NOT_ONE, ""),
};

static void line_of(const struct heard* h, char* out, size_t size)
{
  char speakers[128] = "";
  for (int i = 0; i < SPEAKERS_COUNT; ++i)
    if (h->speakers >> i & 1)
      snprintf(speakers + strlen(speakers), sizeof speakers - strlen(speakers), "%s%s", speakers[0] ? "," : "", SPEAKERS[i]);
  snprintf(out, size, "%s %s %u %u.%u.%u %u.%u.%u %s %u [%s] [%s]", h->standby ? "standby" : "on", FORMATS[h->format], h->rate, h->in[0], h->in[1], h->in[2],
           h->out[0], h->out[1], h->out[2], speakers[0] ? speakers : "-", h->more, h->mode, h->said);
}

/* From a copy of just its size, for the sanitizers to see any byte that is read after it */
static enum reading reads(const struct brand* brand, const char* bytes, size_t length, struct heard* heard)
{
  char* copy = malloc(length ? length : 1);
  memcpy(copy, bytes, length);
  memset(heard, 0, sizeof *heard);
  const enum reading how = brand->read(copy, length, heard);
  free(copy);
  return how;
}

static void answers(void)
{
  static const char* const HOW[] = {"not one", "more to come", "whole"};
  struct heard heard;
  char got[300], what[120];
  for (size_t i = 0; i < sizeof ANSWERS / sizeof *ANSWERS; ++i)
  {
    const struct answer* a = &ANSWERS[i];
    const struct brand* brand = brand_of(a->brand);
    const enum reading how = reads(brand, a->bytes, a->length, &heard);
    line_of(&heard, got, sizeof got);
    check(how == a->how, a->what, HOW[how]);
    if (how != NOT_ONE)
      check(strcmp(got, a->line) == 0, a->what, got);
    /* cut anywhere, it waits for the rest: it takes no part for the whole, and no part of it for something else */
    if (a->how == WHOLE)
      for (size_t n = 1; n < a->length; ++n)
      {
        const enum reading part = reads(brand, a->bytes, n, &heard);
        if (part == MORE)
          continue;
        char early[300];
        line_of(&heard, early, sizeof early);
        snprintf(what, sizeof what, "%s, its first %zu bytes", a->what, n);
        if (part == NOT_ONE || strcmp(early, got) != 0)
          check(false, what, part == NOT_ONE ? HOW[part] : early);
      }
    /* and one brand is no other */
    for (size_t k = 0; a->how == WHOLE && k < BRANDS_COUNT; ++k)
      if (strcmp(BRANDS[k].name, a->brand) != 0 && strlen(a->brand) != 5 * (strlen(BRANDS[k].name) == 6))
      {
        snprintf(what, sizeof what, "%s, for one of %s", a->what, BRANDS[k].name);
        check(reads(&BRANDS[k], a->bytes, a->length, &heard) != WHOLE, what, "taken for one");
      }
  }
}

/* What is sent: nothing that changes anything */
static void questions(void)
{
  for (size_t b = 0; b < BRANDS_COUNT; ++b)
    for (const struct question* q = BRANDS[b].questions; q->length; ++q)
    {
      const char* text = q->bytes;
      bool asks = false;
      if (BRANDS[b].port == 23)
        asks = q->length > 3 && text[q->length - 1] == '\r' && text[q->length - 2] == '?' && memchr(text, '\r', q->length - 1) == NULL;
      else if (BRANDS[b].port == 60128)
        asks = q->length == 26 && memcmp(text, "ISCP\0\0\0\x10\0\0\0\x0a\x01\0\0\0!1", 18) == 0 && memcmp(text + 21, "QSTN\r", 5) == 0;
      else if (BRANDS[b].port == 14999)
        asks = q->length > 2 && memcmp(text + q->length - 2, "?;", 2) == 0 && memchr(text, ';', q->length - 1) == NULL;
      else if (BRANDS[b].port == 50000)
        asks = q->length == 6 && memcmp(text, "\x21\x01", 2) == 0 && memcmp(text + 3, "\x01\xf0\x0d", 3) == 0;
      else if (BRANDS[b].port == 80)
        asks = memcmp(text, "GET /YamahaExtendedControl/v1/main/get", 38) == 0;
      else if (BRANDS[b].port == 1400)
      {
        const char* body = strstr(text, "\r\n\r\n");
        const char* said = strstr(text, "Content-Length: ");
        asks = body && said && (size_t)atoi(said + 16) == q->length - (size_t)(body + 4 - text) && strstr(text, "#GetZoneInfo\"") && strstr(text, "<u:GetZoneInfo ") && !strstr(text, "Set");
      }
      check(asks, BRANDS[b].name, "something that is no question");
    }
}

/* ------------------------------------------------------------------------------------------------------ who is there */

static uint32_t address(const char* text)
{
  struct in_addr a;
  return inet_pton(AF_INET, text, &a) == 1 ? a.s_addr : 0;
}

static void who(void)
{
  static const struct
  {
    const char* address;
    bool is;
  } HOMES[] = {{"10.0.0.1", true}, {"172.16.0.1", true}, {"172.31.255.254", true}, {"192.168.1.40", true}, {"169.254.3.4", true}, {"127.0.0.1", false}, {"0.0.0.0", false},
               {"8.8.8.8", false}, {"172.15.0.1", false}, {"172.32.0.1", false}, {"192.169.0.1", false}, {"100.64.0.1", false}, {"224.0.0.1", false}, {"255.255.255.255", false}, {"11.0.0.1", false}};
  for (size_t i = 0; i < sizeof HOMES / sizeof *HOMES; ++i)
    check(home(address(HOMES[i].address)) == HOMES[i].is, HOMES[i].address, HOMES[i].is ? "not of the home" : "taken for the home");

  static const struct
  {
    const char* what;
    const char* text;
    const char* path; /* NULL: it is of no use */
    unsigned int port;
  } SSDP[] = {
      {"an answer", "HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=180\r\nLOCATION: http://192.168.1.40:60006/upnp/desc/aios_device/aios_device.xml\r\nST: x\r\n\r\n", "/upnp/desc/aios_device/aios_device.xml", 60006},
      {"in other letters, and with no port", "HTTP/1.1 200 OK\nLocation:http://192.168.1.40/d.xml\n\n", "/d.xml", 80},
      {"with no path", "HTTP/1.1 200 OK\r\nLocation: http://192.168.1.40:80\r\n\r\n", "/", 80},
      {"to another address", "HTTP/1.1 200 OK\r\nLOCATION: http://192.168.1.41:80/d.xml\r\n\r\n", NULL, 0},
      {"to the Internet", "HTTP/1.1 200 OK\r\nLOCATION: http://8.8.8.8/d.xml\r\n\r\n", NULL, 0},
      {"to a name", "HTTP/1.1 200 OK\r\nLOCATION: http://receiver.local/d.xml\r\n\r\n", NULL, 0},
      {"to a name that starts like its address", "HTTP/1.1 200 OK\r\nLOCATION: http://192.168.1.40.example.com/d.xml\r\n\r\n", NULL, 0},
      {"with an @", "HTTP/1.1 200 OK\r\nLOCATION: http://192.168.1.40@8.8.8.8/d.xml\r\n\r\n", NULL, 0},
      {"with a port that is none", "HTTP/1.1 200 OK\r\nLOCATION: http://192.168.1.40:70000/d.xml\r\n\r\n", NULL, 0},
      {"with port 0", "HTTP/1.1 200 OK\r\nLOCATION: http://192.168.1.40:0/d.xml\r\n\r\n", NULL, 0},
      {"not over HTTP", "HTTP/1.1 200 OK\r\nLOCATION: file:///etc/passwd\r\n\r\n", NULL, 0},
      {"one that says of itself and is no answer", "NOTIFY * HTTP/1.1\r\nLOCATION: http://192.168.1.40/d.xml\r\n\r\n", NULL, 0},
      {"with no place", "HTTP/1.1 200 OK\r\nST: x\r\n\r\n", NULL, 0},
      {"with nothing after the word", "HTTP/1.1 200 OK\r\nLOCATION:", NULL, 0},
      {"with one line inside another", "HTTP/1.1 200 OK\r\nLOCATION: http://192.168.1.40/a b\r\n\r\n", "/a", 80},
  };
  for (size_t i = 0; i < sizeof SSDP / sizeof *SSDP; ++i)
  {
    char path[64] = "";
    uint16_t port = 0;
    const size_t length = strlen(SSDP[i].text);
    char* copy = malloc(length);
    memcpy(copy, SSDP[i].text, length);
    const bool good = read_ssdp(copy, length, address("192.168.1.40"), path, sizeof path, &port);
    free(copy);
    check(good == (SSDP[i].path != NULL) && (!good || (strcmp(path, SSDP[i].path) == 0 && port == SSDP[i].port)), SSDP[i].what, good ? path : "of no use");
  }
  char path[8];
  uint16_t port;
  static const char LONG[] = "HTTP/1.1 200 OK\r\nLOCATION: http://192.168.1.40/12345678\r\n\r\n";
  check(!read_ssdp(LONG, sizeof LONG - 1, address("192.168.1.40"), path, sizeof path, &port), "a path that does not fit", "cut");

  static const struct
  {
    const char* what;
    const char* text;
    const char* brand;
    const char* name;
  } PAGES[] = {
      {"a Denon", "<root><device><friendlyName>Living room</friendlyName><manufacturer>Denon</manufacturer><modelName>AVR-X3800H</modelName></device></root>", "denon", "Living room (AVR-X3800H)"},
      {"a Marantz with its model in its name", "<friendlyName>Marantz SR7015</friendlyName><manufacturer>Marantz</manufacturer><modelName>SR7015</modelName>", "denon", "Marantz SR7015"},
      {"a Yamaha", "<manufacturer>Yamaha Corporation</manufacturer><friendlyName>RX-A6A &amp; co</friendlyName><modelName>RX-A6A</modelName>", "yamaha", "RX-A6A & co"},
      {"a bar of Sonos", "<manufacturer>Sonos, Inc.</manufacturer><modelName>Sonos Arc Ultra</modelName><roomName>Sal\xc3\xb3n</roomName><friendlyName>192.168.1.40 - Sonos Arc Ultra</friendlyName>", "sonos", "Sal\xc3\xb3n (Sonos Arc Ultra)"},
      {"a Sonos with no HDMI", "<manufacturer>Sonos, Inc.</manufacturer><modelName>Sonos One</modelName><roomName>Kitchen</roomName>", NULL, NULL},
      {"a TV", "<manufacturer>LG Electronics</manufacturer><modelName>LG TV</modelName><friendlyName>TV</friendlyName>", NULL, NULL},
      {"with no name", "<manufacturer>ARCAM</manufacturer>", "arcam", "ARCAM"},
      {"nothing", "", NULL, NULL},
      {"half of one", "<manufacturer>Denon", NULL, NULL},
  };
  for (size_t i = 0; i < sizeof PAGES / sizeof *PAGES; ++i)
  {
    struct found found;
    const bool good = read_description(PAGES[i].text, strlen(PAGES[i].text), &found);
    check(good == (PAGES[i].brand != NULL) && (!good || (strcmp(found.brand->name, PAGES[i].brand) == 0 && strcmp(found.name, PAGES[i].name) == 0)), PAGES[i].what, good ? found.name : "none");
  }

#define ECN(text) "ISCP\0\0\0\x10\0\0\0\x26\x01\0\0\0" text
  static const struct
  {
    const char* what;
    const char* bytes;
    size_t length;
    const char* name;
  } ISCPS[] = {
#define I(what, bytes, name) {what, bytes, sizeof bytes - 1, name}
      I("an Onkyo", ECN("!1ECNTX-NR696/60128/DX/0009B0AABBCC\x19\r\n"), "TX-NR696"), I("the question itself, that comes back", ECN("!xECNQSTN\r\n"), NULL),
      I("one with no name", ECN("!1ECN/60128/DX/0009B0AABBCC\x19\r\n"), NULL), I("one of controls", ECN("!1ECN\x01\x02/60128/DX/0009B0AABBCC\r\n"), NULL),
      I("one that is short", "ISCP\0\0\0\x10", NULL), I("something else", "HTTP/1.1 200 OK\r\nabcdefgh/", NULL)};
  for (size_t i = 0; i < sizeof ISCPS / sizeof *ISCPS; ++i)
  {
    struct found found = {0};
    char* copy = malloc(ISCPS[i].length);
    memcpy(copy, ISCPS[i].bytes, ISCPS[i].length);
    const bool good = read_iscp(copy, ISCPS[i].length, &found);
    free(copy);
    check(good == (ISCPS[i].name != NULL) && (!good || strcmp(found.name, ISCPS[i].name) == 0), ISCPS[i].what, good ? found.name : "none");
  }
}

/* ------------------------------------------------------------------------------------------------------- what is broken */

static unsigned long long g_seed = 88172645463325252ull;
static unsigned int any(unsigned int below)
{
  g_seed ^= g_seed << 13;
  g_seed ^= g_seed >> 7;
  g_seed ^= g_seed << 17;
  return (unsigned int)(g_seed % below);
}

/* Whether a text could be shown as it is, and sent in a line */
static bool shown(const char* text, size_t size)
{
  const size_t n = strnlen(text, size);
  if (n == size)
    return false;
  char again[2 * MOST_NAME];
  for (size_t i = 0; i < n; ++i)
    if ((unsigned char)text[i] < 0x20 || text[i] == 0x7f)
      return false;
  /* (what is clean stays as it is, but for a name of XML that was written twice) */
  clean(again, sizeof again, text, n);
  return strchr(text, '&') || strcmp(again, text) == 0;
}

static void fuzz(unsigned int rounds)
{
  size_t whole = 0;
  bool good = true;
  for (unsigned int r = 0; r < rounds && good; ++r)
  {
    const struct answer* a = &ANSWERS[any(sizeof ANSWERS / sizeof *ANSWERS)];
    const struct brand* brand = any(8) ? brand_of(a->brand) : &BRANDS[any((unsigned int)BRANDS_COUNT)];
    char bytes[1024];
    size_t length = a->length;
    memcpy(bytes, a->bytes, length);
    for (unsigned int n = 1 + any(6); n; --n)
      switch (any(5))
      {
        case 0: bytes[any((unsigned int)length)] = (char)any(256); break;
        case 1: length = 1 + any((unsigned int)length); break;
        case 2: { /* a piece again */
          const size_t from = any((unsigned int)length), size = any((unsigned int)(length - from) + 1);
          if (length + size <= sizeof bytes)
          {
            memmove(bytes + from + size, bytes + from, length - from);
            length += size;
          }
          break;
        }
        case 3: bytes[any((unsigned int)length)] = "\r;,\"{}[]<>&\\!0\x21\x0d"[any(17)]; break;
        default: bytes[any((unsigned int)length)] ^= (char)(1 << any(8));
      }
    struct heard heard;
    const enum reading how = reads(brand, bytes, length, &heard);
    whole += how == WHOLE;
    good = heard.format < FORMATS_COUNT && heard.speakers >> SPEAKERS_COUNT == 0 && heard.rate <= 384000 && shown(heard.mode, sizeof heard.mode) && shown(heard.said, sizeof heard.said) &&
           heard.in[0] <= 15 && heard.in[1] <= 15 && heard.in[2] <= 15 && heard.out[0] <= 15 && heard.more < 1024;
    char* copy = malloc(length);
    memcpy(copy, bytes, length);
    struct found found = {0};
    char path[64];
    uint16_t port;
    read_ssdp(copy, length, address("192.168.1.40"), path, sizeof path, &port);
    if (read_description(copy, length, &found) || read_iscp(copy, length, &found))
      good = good && found.brand && shown(found.name, sizeof found.name);
    free(copy);
  }
  check(good, "what is made of a broken answer", "something that no line may have");
  check(whole > rounds / 50, "some of them were still an answer", "none");
  printf("%u changed at random, %zu of them still whole\n", rounds, whole);
}

int main(int argc, char** argv)
{
  setvbuf(stdout, NULL, _IONBF, 0);
  formats();
  numbers();
  texts();
  answers();
  questions();
  who();
  if (argc > 1)
    fuzz((unsigned int)atoi(argv[1]));
  printf("%s: %d failed of %d checks\n", g_bad ? "FAILED" : "PASSED", g_bad, g_all);
  return g_bad != 0;
}
