/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What hades-tv reads of whoever answers, before it knows what it is: JSON (json.c), HTTP and the frames of WebSocket
 * (wire.c), the messages of Google TV (google.c), the descriptions and the DNS of who there is (look.c), and what LG
 * seals with a code (lg.c). What is well written is understood; what is not, and what is changed at random, is refused or
 * read as far as it goes, and never past its end: each one is in a memory of its size, for the sanitizers to see.
 *   words_test HOW-MANY-AT-RANDOM
 */
#include "google.c" /* (its messages are its own) */

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int g_bad, g_all;
static void check(bool good, const char* what, const char* got)
{
  ++g_all;
  if (!good)
  {
    ++g_bad;
    printf("FAIL: %s: %s\n", what, got ? got : "");
  }
}

/* what these files take of hades-tv.c */
long long clock_ms(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
void say(const char* format, ...) { (void)format; }
void gone(void) { _exit(3); }
bool hear(char* out, size_t size, long long until)
{
  (void)out;
  (void)size;
  (void)until;
  return false;
}
bool plain_word(const char* text) { return text[0] != 0; }
bool one_of(const char* list, const char* word) { return strstr(list, word) != NULL; }

static uint32_t g_seed = 20261230;
static uint32_t chance(uint32_t of)
{
  g_seed ^= g_seed << 13;
  g_seed ^= g_seed >> 17;
  g_seed ^= g_seed << 5;
  return of ? g_seed % of : 0;
}

/* That, with a few of its bytes changed, taken out, twice or cut; in a memory of its size */
static char* broken(const char* good, size_t length, size_t* now)
{
  char* out = malloc(length * 2 + 16);
  size_t n = length;
  memcpy(out, good, length);
  for (uint32_t k = 1 + chance(5); k && n; --k)
  {
    const size_t at = chance((uint32_t)n), some = 1 + chance(8);
    switch (chance(6))
    {
      case 0:
        out[at] = (char)chance(256);
        break;
      case 1:
        out[at] ^= (char)(1 << chance(8));
        break;
      case 2:
        n = at;
        break;
      case 3:
        if (at + some < n)
        {
          memmove(out + at, out + at + some, n - at - some);
          n -= some;
        }
        break;
      case 4:
        if (at + some < n && n + some < length * 2 + 16)
        {
          memmove(out + at + some, out + at, n - at);
          n += some;
        }
        break;
      default:
      {
        static const char ODD[] = "{}[]\",:\\/\r\n0\xff\x80";
        out[at] = ODD[chance(sizeof ODD - 1)];
      }
    }
  }
  char* exact = malloc(n ? n : 1);
  memcpy(exact, out, n);
  free(out);
  *now = n;
  return exact;
}

/* --------------------------------------------------------------------------------------------------------------- JSON */

static const char TOLD[] = "{\"type\":\"response\",\"id\":\"7\",\"payload\":{\"returnValue\":true,\"settings\":{\"backlight\":80,\"contrast\":\"85\",\"pictureMode\":\"filmMaker\","
                           "\"peakBrightness\":\"high\",\"name\":\"Sal\\u00f3n \\\"5\\\" \\ud83d\\ude00\"},\"list\":[{\"target\":\"a\",\"n\":-3},{\"target\":\"b\",\"n\":2.75}, [ ] ,null]}}";
static struct json text_of(const char* text) { return (struct json){text, strlen(text)}; }

static void one_text(const char* whole, const char* path, const char* is)
{
  char got[MOST_NAME];
  const bool has = json_text(json_at(text_of(whole), path), got, sizeof got);
  check(is ? has && strcmp(got, is) == 0 : !has, path, got);
}
static void one_number(const char* written, int is, bool has)
{
  int got = 12345;
  char text[32];
  const bool good = json_number(text_of(written), &got);
  snprintf(text, sizeof text, "%s: %d", written, got);
  check(good == has && (!has || got == is), "a number", text);
}

static void jsons(void)
{
  one_text(TOLD, "payload/settings/backlight", "80");
  one_text(TOLD, "payload/settings/pictureMode", "filmMaker");
  one_text(TOLD, "payload/settings/name", "Sal\xc3\xb3n \"5\" \xf0\x9f\x98\x80");
  one_text(TOLD, "payload/list/0/target", "a");
  one_text(TOLD, "payload/list/1/target", "b");
  one_text(TOLD, "payload/list/4", NULL);
  one_text(TOLD, "payload/settings/pictureMod", NULL);
  one_text(TOLD, "payload/settings", NULL);
  one_text(TOLD, "payload/returnValue", "true");
  one_text("{\"a\":1,\"a\":2}", "a", "1");
  one_text("{\"a\\\"\":1,\"a\":2}", "a", "2");
  one_text("[[[1]]]", "0/0/0", "1");
  one_text("{\"a\":\"x\\u000ay\\u0000\\u202ez\"}", "a", "x y z");
  one_text("{\"a\":\"\\ud83d\"}", "a", NULL);
  one_text("{\"a\":\"\\u12\"}", "a", NULL);
  /* what is no JSON has nothing in it */
  for (size_t i = 0; i < 9; ++i)
  {
    static const char* const NOT[] = {"", "{", "{\"a\"", "{\"a\":", "{\"a\":1", "{\"a\":1]", "{a:1}", "{\"a\":\"\\", "\"a\":1"};
    one_text(NOT[i], "a", NULL);
  }
  /* lists inside lists, more than anybody writes and more than there is room for */
  static char deep[60000];
  memset(deep, '[', sizeof deep - 1);
  check(json_at(text_of(deep), "0/0").length == 0, "lists inside lists", "taken");
  snprintf(deep, sizeof deep, "%s", "{\"a\":[[[[[[[[[[[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]]]]]]]]]]],\"b\":1}");
  check(json_at(text_of(deep), "b").length == 0, "lists inside lists, that end", "taken");
  one_number("80", 80, true);
  one_number("\"-15\"", -15, true);
  one_number("2.75", 2, true);
  one_number("99999", 99999, true);
  one_number("999999999999999999999", 0, false);
  one_number("\"9.\"", 9, true);
  one_number("\"8 0\"", 0, false);
  one_number("\"0x10\"", 0, false);
  one_number("\"\"", 0, false);
  one_number("-", 0, false);
  one_number("true", 0, false);
  check(json_is(text_of("\"FILMMAKER\""), "filmMaker") && !json_is(text_of("\"filmMaker2\""), "filmMaker"), "one word", "");
}

static void jsons_at_random(int rounds)
{
  static const char* const PATHS[] = {"payload/settings/backlight", "payload/settings/name", "payload/list/1/target", "payload/list/3", "type", "", "payload/list/0/n", "/", "payload//"};
  int bad = 0;
  for (int i = 0; i < rounds; ++i)
  {
    size_t length;
    char* text = broken(TOLD, sizeof TOLD - 1, &length);
    const char* path = PATHS[chance(sizeof PATHS / sizeof *PATHS)];
    const struct json v = json_at((struct json){text, length}, path);
    char got[MOST_NAME];
    int number_is = 0;
    bad += v.length && (v.at < text || v.at + v.length > text + length);
    json_text(v, got, sizeof got);
    for (const char* c = got; *c; ++c)
      bad += (unsigned char)*c < 0x20;
    if (json_number(v, &number_is))
      bad += number_is > 100000 || number_is < -100000;
    free(text);
  }
  check(bad == 0, "JSON changed at random stays in its place", "it does not");
}

/* ----------------------------------------------------------------------------------------- one connection, to ourselves */

static struct wire g_wire = {.fd = -1};
static int g_listens, g_other_end = -1;

/* g_wire is connected, and has all that to read; and after it nobody says anything more */
static void answered(const void* bytes, size_t length, bool ends)
{
  struct sockaddr_in at = {0};
  socklen_t size = sizeof at;
  wire_close(&g_wire);
  if (g_other_end >= 0)
    close(g_other_end);
  getsockname(g_listens, (struct sockaddr*)&at, &size);
  g_wire.fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (connect(g_wire.fd, (const struct sockaddr*)&at, sizeof at) != 0 || (g_other_end = accept(g_listens, NULL, NULL)) < 0 ||
      send(g_other_end, bytes, length, 0) != (ssize_t)length)
    abort();
  fcntl(g_wire.fd, F_SETFL, O_NONBLOCK); /* (as wire_open() has them) */
  if (ends)
    shutdown(g_other_end, SHUT_WR);
}
/* what it was told */
static size_t told(char* out, size_t size)
{
  const ssize_t got = recv(g_other_end, out, size - 1, MSG_DONTWAIT);
  out[got > 0 ? got : 0] = 0;
  return got > 0 ? (size_t)got : 0;
}

static void one_http(const char* what, const char* answer, size_t length, bool ends, int number_is, const char* body)
{
  struct json page;
  char text[128];
  answered(answer, length ? length : strlen(answer), ends);
  const int got = http_ask(&g_wire, "GET /a", "X-One: 1\r\n", NULL, clock_ms() + 300, &page);
  snprintf(text, sizeof text, "%d, %.*s", got, (int)(page.length < 60 ? page.length : 60), page.length ? page.at : "");
  check(got == number_is && (!number_is || (page.length == strlen(body) && memcmp(page.at, body, page.length) == 0 && page.at[page.length] == 0)), what, text);
}

static void https(void)
{
  char ask[4096];
  one_http("with its length", "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhellothere", 0, false, 200, "hello");
  told(ask, sizeof ask);
  check(strncmp(ask, "GET /a HTTP/1.1\r\nHost: 127.0.0.1:", 33) == 0 && strstr(ask, "\r\nX-One: 1\r\n") && strcmp(ask + strlen(ask) - 4, "\r\n\r\n") == 0, "what is asked", ask);
  one_http("until it hangs up", "HTTP/1.0 404 No\r\n\r\nhello", 0, true, 404, "hello");
  one_http("in parts", "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nhel\r\n2;a=b\r\nlo\r\n0\r\n\r\n", 0, false, 200, "hello");
  one_http("with nothing", "HTTP/1.1 204 No Content\r\nContent-Length: 0\r\n\r\n", 0, false, 204, "");
  one_http("its length in small letters", "HTTP/1.1 200 OK\r\ncontent-length:   2\r\n\r\nhi!", 0, false, 200, "hi");
  one_http("half of it, and it waits", "HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\nhello", 0, false, 0, "");
  one_http("longer than any", "HTTP/1.1 200 OK\r\nContent-Length: 500000\r\n\r\nhello", 0, false, 0, "");
  one_http("less than nothing", "HTTP/1.1 200 OK\r\nContent-Length: -5\r\n\r\nhello", 0, false, 0, "");
  one_http("parts of no size", "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nxyz\r\n", 0, false, 0, "");
  one_http("a part larger than any", "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nfffffff\r\nhel", 0, false, 0, "");
  one_http("a part with another end", "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nhelXX0\r\n\r\n", 0, false, 0, "");
  one_http("no HTTP", "SSH-2.0-OpenSSH\r\n\r\n", 0, true, 0, "");
  one_http("no number", "HTTP/1.1 abc\r\n\r\n", 0, true, 0, "");
  one_http("nothing", "", 0, true, 0, "");
  static char lots[40000];
  memset(lots, 'a', sizeof lots);
  memcpy(lots, "HTTP/1.1 200 OK\r\nX: ", 20);
  one_http("a head without end", lots, sizeof lots, false, 0, "");
}

static void https_at_random(int rounds)
{
  static const char* const GOOD[] = {"HTTP/1.1 200 OK\r\nContent-Length: 13\r\nContent-Type: a\r\n\r\n{\"result\":[]}",
                                     "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n7\r\n{\"resul\r\n6\r\nt\":[]}\r\n0\r\n\r\n"};
  int bad = 0;
  for (int i = 0; i < rounds; ++i)
  {
    size_t length;
    struct json page;
    const char* good = GOOD[chance(2)];
    char* text = broken(good, strlen(good), &length);
    answered(text, length, true);
    const int got = http_ask(&g_wire, "POST /a", "", "{}", clock_ms() + 2000, &page);
    bad += got != 0 && (got < 100 || got > 599 || page.at < g_wire.bytes || page.at + page.length > g_wire.bytes + MOST_ANSWER);
    free(text);
  }
  check(bad == 0, "HTTP changed at random", "a part of nothing");
}

/* ---------------------------------------------------------------------------------------------------------- WebSocket */

static size_t framed(unsigned char* out, unsigned char first, const char* text, size_t length)
{
  size_t n = 0;
  out[n++] = first;
  if (length < 126)
    out[n++] = (unsigned char)length;
  else
  {
    out[n++] = 126;
    out[n++] = (unsigned char)(length >> 8);
    out[n++] = (unsigned char)length;
  }
  memcpy(out + n, text, length);
  return n + length;
}
static void one_frame(const char* what, const void* bytes, size_t length, const char* is)
{
  struct json text = {0};
  bool late;
  answered(bytes, length, false);
  const bool got = ws_next(&g_wire, &text, clock_ms() + 150, &late);
  check(is ? got && text.length == strlen(is) && memcmp(text.at, is, text.length) == 0 : !got, what, got ? "it is taken" : "it is not taken");
}

static void frames(void)
{
  static unsigned char b[90000];
  static char longer[4000];
  char echo[64];
  struct json text;
  bool late;
  size_t n = framed(b, 0x81, "hello", 5);
  one_frame("a text", b, n, "hello");
  memset(longer, 'x', sizeof longer - 1);
  n = framed(b, 0x81, longer, sizeof longer - 1);
  one_frame("a long one", b, n, longer);
  n = framed(b, 0x01, "hel", 3);
  n += framed(b + n, 0x89, "?", 1);
  n += framed(b + n, 0x00, "l", 1);
  n += framed(b + n, 0x80, "o", 1);
  one_frame("in three frames, with a question in between", b, n, "hello");
  const size_t got = told(echo, sizeof echo);
  check(got == 7 && (unsigned char)echo[0] == 0x8a && (unsigned char)echo[1] == 0x81 && (echo[6] ^ echo[2]) == '?', "that is answered, with its bytes changed", "it is not");
  n = framed(b, 0x81, "one", 3);
  n += framed(b + n, 0x81, "two", 3);
  answered(b, n, false);
  check(ws_next(&g_wire, &text, clock_ms() + 100, &late) && memcmp(text.at, "one", 3) == 0 && ws_next(&g_wire, &text, clock_ms() + 100, &late) && memcmp(text.at, "two", 3) == 0,
        "two at once", "");
  check(!ws_next(&g_wire, &text, clock_ms() + 50, &late) && late, "and then none, in its time", "");
  one_frame("one that ends", b, framed(b, 0x88, "", 0), NULL);
  one_frame("bytes and no text", b, framed(b, 0x82, "a", 1), NULL);
  one_frame("what goes on with nothing", b, framed(b, 0x80, "a", 1), NULL);
  one_frame("bits that nobody agreed on", b, framed(b, 0xc1, "a", 1), NULL);
  one_frame("a question in parts", b, framed(b, 0x09, "a", 1), NULL);
  one_frame("a question longer than they are", b, framed(b, 0x89, longer, 200), NULL);
  /* (and all that it says is there, however it is counted) */
  one_frame("one with its bytes changed", memcpy(memset(b, 'a', 300), "\x81\x81", 2), 300, NULL);
  /* (and what cannot be is not waited for) */
  answered("\x81\x7f\x00\x00\x00\x00\x7f\xff\xff\xff" "x", 11, false);
  check(!ws_next(&g_wire, &text, clock_ms() + 150, &late) && !late, "one longer than any, at once", "it is waited for");
  one_frame("longer than any", "\x81\x7f\x00\x00\x00\x00\x7f\xff\xff\xff" "x", 11, NULL);
  one_frame("longer than a number", "\x81\x7f\xff\xff\xff\xff\xff\xff\xff\xf0" "x", 11, NULL);
}

static void frames_at_random(int rounds)
{
  unsigned char good[1024];
  size_t n = framed(good, 0x81, TOLD, sizeof TOLD - 1);
  n += framed(good + n, 0x89, "ping", 4);
  n += framed(good + n, 0x01, TOLD, 40);
  n += framed(good + n, 0x80, TOLD, 200);
  int bad = 0;
  for (int i = 0; i < rounds; ++i)
  {
    size_t length;
    struct json text;
    bool late;
    char* bytes = broken((const char*)good, n, &length);
    answered(bytes, length, true);
    for (int k = 0; k < 8 && ws_next(&g_wire, &text, clock_ms() + 2000, &late); ++k)
      bad += text.at < g_wire.bytes || text.at + text.length > g_wire.bytes + g_wire.got;
    free(bytes);
  }
  check(bad == 0, "frames changed at random", "a part of nothing");
}

/* ---------------------------------------------------------------------------------------------------------- Google TV */

static void messages(int rounds)
{
  /* on, its volume, somebody there?, and what it is */
  struct message in = {.length = 0}, m = {.length = 0}, all = {.length = 0};
  struct field whole, f;
  char echo[256];
  bool late;
  put(&in, 6, 40);
  put(&in, 7, 12);
  put(&in, 8, 1);
  put_message(&m, 50, &in);
  in.length = 0;
  put(&in, 1, 1);
  put_message(&m, 40, &in);
  number(&all, m.length);
  memcpy(all.bytes + all.length, m.bytes, m.length);
  all.length += m.length;
  m.length = in.length = 0;
  put(&in, 1, 300);
  put_message(&m, 8, &in);
  number(&all, m.length);
  memcpy(all.bytes + all.length, m.bytes, m.length);
  all.length += m.length;

  answered(all.bytes, all.length, false);
  g_said.on = false;
  check(hear_one(&g_wire, &whole, clock_ms() + 100, &late) && take_in(&g_wire, &whole, clock_ms() + 100) && g_said.on && g_said.volume == 12 && g_said.most == 40 && g_said.muted == 1,
        "what it says by itself", "");
  check(hear_one(&g_wire, &whole, clock_ms() + 100, &late) && take_in(&g_wire, &whole, clock_ms() + 100) && told(echo, sizeof echo) == 6 && memcmp(echo, "\x05\x4a\x03\x08\xac\x02", 6) == 0,
        "whether there is somebody", "it is not answered with its number");
  const unsigned char* at = (const unsigned char*)"\x08\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff";
  check(next(&at, at + 12, &f) == -1, "a number without end", "taken");
  at = (const unsigned char*)"\x0a\xff\x01x";
  check(next(&at, at + 4, &f) == -1, "longer than there is", "taken");
  at = (const unsigned char*)"\x0b";
  check(next(&at, at + 1, &f) == -1, "a kind of field of before", "taken");
  answered("\xff\xff\xff\xff\x7f", 5, false);
  check(!hear_one(&g_wire, &whole, clock_ms() + 100, &late) && !late, "a message longer than any", "waited for");

  int bad = 0;
  for (int i = 0; i < rounds; ++i)
  {
    size_t length;
    char* bytes = broken((const char*)all.bytes, all.length, &length);
    answered(bytes, length, true);
    while (hear_one(&g_wire, &whole, clock_ms() + 2000, &late) && take_in(&g_wire, &whole, clock_ms() + 2000))
      ;
    bad += g_said.volume > g_said.most || g_said.most > 1000;
    free(bytes);
  }
  check(bad == 0, "messages changed at random", "a volume that cannot be");
}

static void codes(void)
{
  EVP_PKEY *mine = EVP_RSA_gen(2048), *its = EVP_RSA_gen(2048);
  /* the sum again, by itself: both of each key, mine first, and the last four letters */
  unsigned char sum[32], other[32], bytes[600];
  size_t n = 0;
  for (int i = 0; i < 4; ++i)
  {
    BIGNUM* one = NULL;
    EVP_PKEY_get_bn_param(i < 2 ? mine : its, i % 2 ? OSSL_PKEY_PARAM_RSA_E : OSSL_PKEY_PARAM_RSA_N, &one);
    n += (size_t)BN_bn2bin(one, bytes + n);
    BN_free(one);
  }
  bytes[n++] = 0xab;
  bytes[n++] = 0xcd;
  EVP_Digest(bytes, n, sum, NULL, EVP_sha256(), NULL);
  char code[8];
  snprintf(code, sizeof code, "%02XABCD", sum[0]);
  check(google_secret(mine, its, code, other) && memcmp(sum, other, 32) == 0, "the secret of a code", code);
  snprintf(code, sizeof code, "%02xabcd", sum[0]);
  check(google_secret(mine, its, code, other), "in small letters", code);
  snprintf(code, sizeof code, "%02XABCD", sum[0] ^ 1);
  check(!google_secret(mine, its, code, other), "one that was not copied well", code);
  for (int i = 0; i < 7; ++i)
  {
    static const char* const NOT[] = {"", "ABCD", "ABCDEFG", "GG1234", "12 456", "+1-234", "      "};
    check(!google_secret(mine, its, NOT[i], other), "what is no code", NOT[i]);
  }
  /* what the player keeps of this PC is read as it was; and changed, it is nobody */
  static char kept[MOST_KEY + 1], changed[MOST_KEY + 1];
  const bool made = make_own() && write_own(kept);
  check(made && strlen(kept) < MOST_KEY && strchr(kept, '.'), "a certificate of its own", "");
  EVP_PKEY* was = g_own.key;
  X509* certificate = g_own.certificate;
  g_own = (struct own){NULL, NULL};
  check(read_own(kept) && EVP_PKEY_eq(was, g_own.key) == 1 && X509_cmp(certificate, g_own.certificate) == 0, "kept, and read again", "it is another");
  EVP_PKEY_free(g_own.key);
  X509_free(g_own.certificate);
  for (int i = 0; i < 300; ++i)
  {
    g_own = (struct own){NULL, NULL};
    strcpy(changed, kept);
    changed[chance((uint32_t)strlen(kept))] = "A.=/"[chance(4)];
    if (i % 3 == 0)
      changed[chance((uint32_t)strlen(kept))] = 0;
    if (read_own(changed) && EVP_PKEY_eq(X509_get0_pubkey(g_own.certificate), g_own.key) != 1)
      check(false, "one that was changed", "a certificate of another key");
    EVP_PKEY_free(g_own.key);
    X509_free(g_own.certificate);
  }
  g_own = (struct own){NULL, NULL};
  EVP_PKEY_free(was);
  X509_free(certificate);
  EVP_PKEY_free(mine);
  EVP_PKEY_free(its);
}

/* ------------------------------------------------------------------------------------------------------- who there is */

static const char LG_SAYS[] = "<root><device><deviceType>urn:x</deviceType><friendlyName>[LG] webOS TV OLED65C5</friendlyName><manufacturer>LG Electronics.</manufacturer>"
                              "<modelName>LG Smart TV</modelName><UDN>uuid:4b5b0a6c-1</UDN></device></root>";
/* an answer of a television with Google TV: who has the service, and what it says of itself, with names that point back */
static const unsigned char DNS[] = "\0\0\x84\0\0\0\0\1\0\0\0\1\x11_androidtvremote2\x04_tcp\x05local\0\0\x0c\0\1\0\0\0\x0a\0\x0a\x07TCL 65\"\xc0\x0c"
                                   "\xc0\x34\0\x10\0\1\0\0\0\x0a\0\x15\x14" "bt=AA:BB:CC:DD:EE:FF";

static void who(int rounds)
{
  struct found_tv found;
  char text[256];
  check(read_tv_description(LG_SAYS, sizeof LG_SAYS - 1, &found) && strcmp(found.brand, "lg") == 0 && strcmp(found.name, "webOS TV OLED65C5") == 0 && strcmp(found.id, "4b5b0a6c-1") == 0,
        "one of LG", found.name);
  static const struct { const char *maker, *name, *model, *brand; } SOME[] = {
      {"Samsung Electronics", "[TV] Living room", "QN65S95D TV", "samsung"}, {"Samsung Electronics", "Fridge", "RF23", NULL}, {"LG Electronics", "LG Soundbar", "SP9", NULL},
      {"Sony Corporation", "BRAVIA<X_ScalarWebAPI/>", "XR", "sony"},         {"Roku", "TCL Roku TV", "65R655", "roku"},     {"", "TV", "TV", NULL},
      {"Philips", "webOS", "webOS", NULL}};
  for (size_t i = 0; i < sizeof SOME / sizeof *SOME; ++i)
  {
    const int n = snprintf(text, sizeof text, "<manufacturer>%s</manufacturer><friendlyName>%s</friendlyName><modelName>%s</modelName>%s", SOME[i].maker, SOME[i].name, SOME[i].model,
                           i == 3 ? "ScalarWebAPI" : "");
    const bool is = read_tv_description(text, (size_t)n, &found);
    check(SOME[i].brand ? is && strcmp(found.brand, SOME[i].brand) == 0 : !is, SOME[i].name, is ? found.brand : "none");
  }
  check(read_mdns(DNS, sizeof DNS - 1, &found) && strcmp(found.name, "TCL 65\"") == 0 && strcmp(found.id, "AA:BB:CC:DD:EE:FF") == 0, "one with Google TV", found.name);
  unsigned char other[sizeof DNS];
  memcpy(other, DNS, sizeof DNS);
  other[2] = 0;
  check(!read_mdns(other, sizeof DNS - 1, &found), "a question of another", "taken for an answer");
  static const unsigned char LOOP[] = "\0\0\x84\0\0\0\0\1\0\0\0\0\xc0\x0c\0\x0c\0\1\0\0\0\x0a\0\2\xc0\x0c";
  check(!read_mdns(LOOP, sizeof LOOP - 1, &found), "a name that points at itself", "taken");
  int bad = 0;
  for (int i = 0; i < rounds; ++i)
  {
    size_t length;
    char* bytes = i % 2 ? broken(LG_SAYS, sizeof LG_SAYS - 1, &length) : broken((const char*)DNS, sizeof DNS - 1, &length);
    if (i % 2 ? read_tv_description(bytes, length, &found) : read_mdns((const unsigned char*)bytes, length, &found))
    {
      /* what goes on to the player is one word, and a text of a line */
      bad += !found.id[0] || strlen(found.id) >= sizeof found.id || strlen(found.name) >= sizeof found.name || !found.name[0];
      for (const char* c = found.id; *c; ++c)
        bad += *c <= 0x20 || *c > 0x7e;
      for (const char* c = found.name; *c; ++c)
        bad += (unsigned char)*c < 0x20 || *c == '[';
    }
    free(bytes);
  }
  check(bad == 0, "who there is, changed at random", "a name that the player cannot be told");
}

/* --------------------------------------------------------------------------------------------------- LG's IP Control */

static void seals(int rounds)
{
  /* the document of LG has this one, with its code of 8 numbers and no chance in it */
  static const unsigned char IS[32] = {0xd2, 0xb2, 0x1c, 0xa0, 0xad, 0x64, 0x86, 0xcb, 0x20, 0x56, 0xa8, 0xb8, 0x15, 0x03, 0x35, 0x08,
                                       0xdf, 0xe7, 0x7a, 0x7d, 0xe0, 0x56, 0x03, 0xa5, 0x9e, 0xd5, 0x31, 0x6e, 0xc5, 0x52, 0xfa, 0xc1};
  unsigned char iv[16] = {0}, out[160];
  char text[64], got[128];
  size_t n = lg_seal("12345678", iv, "VOLUME_MUTE on", out, sizeof out);
  snprintf(got, sizeof got, "%zu %02x%02x %02x%02x", n, out[0], out[1], out[16], out[17]);
  check(n == 32 && memcmp(out, IS, 32) == 0, "what goes out, as in the document", got);
  random_bytes(iv, sizeof iv);
  n = lg_seal("ABCD1234", iv, "PICTURE_BACKLIGHT 80", out, sizeof out);
  check(n == 48, "a longer one", "");
  check(lg_seal("ABCD1234", iv, "VOLUME_MUTE off", out, sizeof out) == 48, "one that fills its block has another after it", "it has not");
  check(lg_seal("ABCD1234", iv, "a text that is longer than any of the commands that there are, and than what there is room for in one of them, which nobody sends to it", out, sizeof out) == 0,
        "longer than any", "sealed");
  /* (an answer ends in \n, which lg_seal() never writes: one inside of it is its end) */
  n = lg_seal("ABCD1234", iv, "OK\n", out, sizeof out);
  check(lg_unseal("ABCD1234", out, n, text, sizeof text) && strcmp(text, "OK") == 0, "an answer", text);
  check(!lg_unseal("ABCD1235", out, n, text, sizeof text), "with another code", text);
  check(!lg_unseal("ABCD1234", out, n - 1, text, sizeof text) && !lg_unseal("ABCD1234", out, 16, text, sizeof text) && !lg_unseal("ABCD1234", out, 0, text, sizeof text), "half of one", text);
  n = lg_seal("ABCD1234", iv, "O\tK\n", out, sizeof out);
  check(!lg_unseal("ABCD1234", out, n, text, sizeof text), "with what is no text in it", text);
  /* (each one takes thousands of sums: a few) */
  for (int i = 0; i < rounds / 1000 && i < 200; ++i)
  {
    size_t length;
    char* bytes = broken((const char*)out, 48, &length);
    lg_unseal("ABCD1234", (const unsigned char*)bytes, length, text, sizeof text);
    free(bytes);
  }
}

int main(int argc, char** argv)
{
  const int rounds = argc > 1 ? atoi(argv[1]) : 100000;
  setvbuf(stdout, NULL, _IOLBF, 0);
  int own[2];
  struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  /* (the player, that does not go) */
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, own) != 0 || dup2(own[0], STDIN_FILENO) < 0)
    return 2;
  g_listens = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (bind(g_listens, (const struct sockaddr*)&at, sizeof at) != 0 || listen(g_listens, 4) != 0)
    return 2;
  jsons();
  jsons_at_random(rounds);
  https();
  https_at_random(rounds / 20);
  frames();
  frames_at_random(rounds / 20);
  messages(rounds / 20);
  codes();
  who(rounds);
  seals(rounds);
  printf("%s: %d failed of %d checks\n", g_bad ? "FAILED" : "PASSED", g_bad, g_all);
  return g_bad != 0;
}
