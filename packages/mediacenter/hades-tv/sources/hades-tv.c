/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * hades-tv: talks to the television of the home for the player.
 *
 * What a device of the network answers is what whoever made it, or whoever is in its place, wanted to say, so it is not
 * read where the player is. This program has a user of its own, which can reach the home network and nothing else
 * (hades-tv@.service). It is started by the player's connection (hades-tv.socket), it is that connection's alone, and it
 * ends with it. It keeps nothing: the keys that a television gives are the player's, which says them each time.
 *
 * All that a television can be told is in enum number, enum word and enum act of tv.h, and each value has to be one that
 * the television said that it takes. There is no way through here to its service menus, its calibration, its channels or
 * its apps, nor to its energy saving, but for the panel that goes dark while the sound goes on.
 *
 * With the player, in lines of text:
 *   (first)                              hades-tv 1
 *   seek MILLISECONDS                    found BRAND ADDRESS ID NAME       (one for each)
 *                                        ok
 *   look ADDRESS                         the same, of the one that is there
 *   pair BRAND ADDRESS KEY               ask press          (its owner has to say yes on its screen)
 *                                        ask code | again   (it shows a code: "code XXXXXX")
 *                                        paired PIN KEY
 *                                        ok
 *     (KEY: the one that its owner wrote in it, or "-"; PIN: its certificate, or "-")
 *   open BRAND ADDRESS PIN KEY CODE      its state, and ok
 *     and after that, as many as wanted, each with its state after it:
 *   read
 *   set NAME VALUE                       (a number, a word, or "input 2")
 *   do WORD                              off on louder quieter hush
 *   give NAME VALUE OURS MODE            sets it as "set" does, if it is still OURS and the television in that mode ("-":
 *                                        any); only ok after it. "error touched": somebody else has changed it;
 *                                        "error elsewhere": it is in another mode
 * Its state:
 *   power on|standby|unknown
 *   input 0-4|9                          (0: it does not say; 9: none of its HDMI)
 *   kind sdr|hdr|dv|-                    (what it says that it shows)
 *   way free|wanted|good|wrong|closed    (LG: lg.c)
 *   number NAME NOW LOW HIGH may|says    (volume backlight contrast black colour sharpness)
 *   word NAME NOW A,B,C|- may|says       (mute mode peak tonemap panel)
 *   modes sdr|hdr|dv A,B,C
 *   can off,input,...
 * "error WORD" in place of ok: brand, address (it is none of a home network), unreachable, silent (it connected and said
 * nothing in time), other (what is there is no such television), changed (it has another certificate), key (it does not
 * know this PC any more), refused (its owner, or its menu, said no), late (nobody said yes), cannot, ignored (it said yes
 * and it is as it was), touched, elsewhere (give), code, nocode (LG: lg.c), internal.
 */
#include "tv.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifndef HADES_TV_TEST_NO_FILTER
#include <seccomp.h>
#endif

#define MOST_LINE 4096
#define MS_TO_PAIR 65000
#define MS_TO_OPEN 9000
#define MS_TO_DO 7000

static struct tv g_tv = {.wire = {.fd = -1}};

long long clock_ms(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void gone(void)
{
  _exit(0);
}

void say(const char* format, ...)
{
  static char line[MOST_LINE];
  va_list args;
  va_start(args, format);
  const int n = vsnprintf(line, sizeof line - 1, format, args);
  va_end(args);
  if (n < 0 || (size_t)n >= sizeof line - 1)
    _exit(1);
  line[n] = '\n';
  for (size_t at = 0; at < (size_t)n + 1;)
  {
    const ssize_t more = write(STDIN_FILENO, line + at, (size_t)n + 1 - at);
    if (more <= 0)
      gone();
    at += (size_t)more;
  }
}

/* What is no line ends the program */
bool hear(char* out, size_t size, long long until)
{
  size_t n = 0;
  for (;;)
  {
    struct pollfd player = {.fd = STDIN_FILENO, .events = POLLIN};
    const long long left = until - clock_ms();
    if (left <= 0)
      return false;
    if (poll(&player, 1, left > 60000 ? 60000 : (int)left) <= 0)
      continue;
    for (;;)
    {
      if (read(STDIN_FILENO, out + n, 1) != 1)
        gone();
      if (out[n] == '\n')
        break;
      if (out[n] < 0x20 || out[n] > 0x7e || ++n == size)
        _exit(1);
    }
    out[n] = 0;
    return true;
  }
}

bool plain_word(const char* text)
{
  size_t n = 0;
  for (; text[n]; ++n)
    if (!((text[n] >= '0' && text[n] <= '9') || (text[n] >= 'a' && text[n] <= 'z') || (text[n] >= 'A' && text[n] <= 'Z') || text[n] == '-' || text[n] == '_'))
      return false;
  return n > 0 && n < MOST_WORD;
}

bool one_of(const char* list, const char* word)
{
  const size_t n = strlen(word);
  for (const char* at = list; at && *at; at += strcspn(at, ","), at += *at == ',')
    if (strcspn(at, ",") == n && memcmp(at, word, n) == 0)
      return true;
  return false;
}

/* ------------------------------------------------------------------------------------------------------------ shut in */

/* What it can still ask of the kernel: to read and write what it has open, memory, chance, and connections, which the unit
   lets go to the home network and nowhere else. No file, no program, no other process */
static bool shut_in(void)
{
#ifndef HADES_TV_TEST_NO_FILTER
  static const int ALLOWED[] = {
      SCMP_SYS(read), SCMP_SYS(write), SCMP_SYS(recvfrom), SCMP_SYS(sendto), SCMP_SYS(close), SCMP_SYS(poll), SCMP_SYS(ppoll),
      SCMP_SYS(clock_gettime), SCMP_SYS(clock_nanosleep), SCMP_SYS(brk), SCMP_SYS(munmap), SCMP_SYS(madvise), SCMP_SYS(rt_sigreturn),
      SCMP_SYS(restart_syscall), SCMP_SYS(exit_group), SCMP_SYS(getrandom), SCMP_SYS(futex), SCMP_SYS(getpid), SCMP_SYS(connect), SCMP_SYS(bind),
      SCMP_SYS(setsockopt), SCMP_SYS(getsockopt), SCMP_SYS(getsockname), SCMP_SYS(getpeername), SCMP_SYS(recvmsg),
  };
  scmp_filter_ctx filter = seccomp_init(SCMP_ACT_KILL_PROCESS);
  bool good = filter != NULL;
  for (size_t i = 0; good && i < sizeof ALLOWED / sizeof *ALLOWED; ++i)
    good = seccomp_rule_add(filter, SCMP_ACT_ALLOW, ALLOWED[i], 0) == 0;
  /* memory, never of a file nor to run */
  good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(mmap), 2, SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0),
                                  SCMP_A3(SCMP_CMP_MASKED_EQ, MAP_ANONYMOUS, MAP_ANONYMOUS)) == 0;
  /* (AF_INET, and AF_NETLINK for the addresses of this PC) */
  good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(socket), 1, SCMP_A0(SCMP_CMP_EQ, AF_INET, 0)) == 0;
  good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(socket), 1, SCMP_A0(SCMP_CMP_EQ, AF_NETLINK, 0)) == 0;
  good = good && seccomp_load(filter) == 0;
  if (filter)
    seccomp_release(filter);
  return good;
#else
  return true;
#endif
}

/* ------------------------------------------------------------------------------------------------------- with the player */

static const struct brand_tv* const BRANDS_TV[] = {&LG, &SAMSUNG, &SONY, &GOOGLE, &ROKU};
static const char* const NUMBERS_SAID[NUMBERS] = {"volume", "backlight", "contrast", "black", "colour", "sharpness"};
static const char* const WORDS_SAID[WORDS] = {"mute", "mode", "peak", "tonemap", "panel"};
static const char* const ACTS_SAID[ACTS] = {"off", "on", "input", "louder", "quieter", "hush"};
static const char* const KINDS_SAID[KINDS] = {"sdr", "hdr", "dv"};

static void end(const char* wrong)
{
  if (wrong)
    say("error %s", wrong);
  else
    say("ok");
}

static void tell(const struct state* s)
{
  static const char* const POWERS[] = {"unknown", "on", "standby"};
  char can[64] = "";
  say("power %s", POWERS[s->power]);
  say("input %d", s->input);
  say("kind %s", s->kind == NO_KIND ? "-" : KINDS_SAID[s->kind]);
  if (s->way)
    say("way %s", s->way);
  for (int i = 0; i < NUMBERS; ++i)
    if (s->numbers[i].has)
      say("number %s %d %d %d %s", NUMBERS_SAID[i], s->numbers[i].now, s->numbers[i].low, s->numbers[i].high, s->numbers[i].may ? "may" : "says");
  for (int i = 0; i < WORDS; ++i)
    if (s->words[i].has)
      say("word %s %s %s %s", WORDS_SAID[i], s->words[i].now, i != MODE && s->words[i].choices && *s->words[i].choices ? s->words[i].choices : "-",
          s->words[i].may ? "may" : "says");
  for (int i = 0; i < KINDS; ++i)
    if (s->modes[i][0])
      say("modes %s %s", KINDS_SAID[i], s->modes[i]);
  for (int i = 0; i < ACTS; ++i)
    if (s->can[i])
    {
      strcat(can, *can ? "," : "");
      strcat(can, ACTS_SAID[i]);
    }
  if (*can)
    say("can %s", can);
}

static size_t which(const char* const* of, size_t count, const char* name)
{
  size_t i = 0;
  while (i < count && strcmp(of[i], name) != 0)
    ++i;
  return i;
}

/* The next word of a line, or none */
static char* word(char** line)
{
  char* const at = *line;
  char* const to = at + strcspn(at, " ");
  *line = to + (*to == ' ');
  *to = 0;
  return at;
}

static const char* address_of(const char* text, uint32_t* out)
{
  struct in_addr to;
  if (inet_pton(AF_INET, text, &to) != 1 || !home(to.s_addr))
    return "address";
  *out = to.s_addr;
  return NULL;
}

/* A key goes in a text of the television's own language: none has what could end that text (JSON, HTTP) */
static bool is_key(const char* text)
{
  for (const char* c = text; *c; ++c)
    if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || strchr("-_.:+/=", *c)))
      return false;
  return true;
}

static bool keep(char* into, size_t size, const char* text)
{
  if (strcmp(text, "-") == 0)
    text = "";
  if (!is_key(text) || strlen(text) >= size)
    return false;
  strcpy(into, text);
  return true;
}

static const char* set(const struct brand_tv* brand, char* line, long long until)
{
  struct state* s = &g_tv.state;
  const char* name = word(&line);
  const char* value = word(&line);
  size_t i;
  if (*line || !*value)
    _exit(1);
  if (strcmp(name, "input") == 0)
    return value[0] < '1' || value[0] > '4' || value[1] || !s->can[INPUT] ? "cannot" : brand->act(&g_tv, INPUT, value[0] - '0', until);
  if ((i = which(NUMBERS_SAID, NUMBERS, name)) < NUMBERS)
  {
    char* to;
    const long number = strtol(value, &to, 10);
    if (*to || to == value || !s->numbers[i].may || number < s->numbers[i].low || number > s->numbers[i].high)
      return "cannot";
    return brand->number(&g_tv, i, (int)number, until);
  }
  if ((i = which(WORDS_SAID, WORDS, name)) == WORDS)
    _exit(1);
  if (!plain_word(value) || !s->words[i].may)
    return "cannot";
  if (i == MODE ? !one_of(s->modes[SDR], value) && !one_of(s->modes[HDR], value) && !one_of(s->modes[DV], value) : !one_of(s->words[i].choices, value))
    return "cannot";
  return brand->word(&g_tv, i, value, until);
}

/* To give a value back: only what the player put, and where it put it. It is looked at just before */
static const char* give(const struct brand_tv* brand, char* line, long long until)
{
  static char all[2 * MOST_WORD + 16];
  struct state* s = &g_tv.state;
  const char *const name = word(&line), *const value = word(&line), *const ours = word(&line), *const mode = word(&line);
  const size_t number = which(NUMBERS_SAID, NUMBERS, name), one_word = which(WORDS_SAID, WORDS, name);
  char now[MOST_WORD];
  if (*line || !*mode || (number == NUMBERS && one_word == WORDS) || !plain_word(value))
    _exit(1);
  const char* wrong = number == BACKLIGHT || one_word == MODE ? brand->peek(&g_tv, until) : brand->read(&g_tv, until);
  if (wrong)
    return wrong;
  if (strcmp(mode, "-") != 0 && (!s->words[MODE].has || strcmp(s->words[MODE].now, mode) != 0))
    return "elsewhere";
  if (number < NUMBERS)
    snprintf(now, sizeof now, "%d", s->numbers[number].now);
  else
    strcpy(now, s->words[one_word].now);
  if (strcmp(now, value) == 0)
    return NULL;
  if (strcmp(now, ours) != 0)
    return "touched";
  snprintf(all, sizeof all, "%s %s", name, value);
  return set(brand, all, until);
}

/* One thing that the player asks of an open one, and how the television is after it */
static const char* run(const struct brand_tv* brand, char* line)
{
  const long long until = clock_ms() + MS_TO_DO;
  const char* const what = word(&line);
  const char* wrong = NULL;
  /* (it may have hung up, also in the same moment that the player asks: it is asked again who it is) */
  if (brand->heard && g_tv.wire.fd >= 0)
    brand->heard(&g_tv);
  if (brand->heard && g_tv.wire.fd < 0 && (wrong = brand->open(&g_tv, until)) != NULL)
    return wrong;
  if (strcmp(what, "give") == 0)
    return give(brand, line, until);
  if (strcmp(what, "set") == 0)
    wrong = set(brand, line, until);
  else if (strcmp(what, "do") == 0)
  {
    const size_t i = which(ACTS_SAID, ACTS, line);
    if (i == ACTS || i == INPUT)
      _exit(1);
    /* (what one that is off can do is not always said by it) */
    wrong = !g_tv.state.can[i] && i != ON ? "cannot" : brand->act(&g_tv, i, 0, until);
    if (!wrong && i == OFF)
    {
      memset(&g_tv.state, 0, sizeof g_tv.state);
      g_tv.state.kind = NO_KIND;
      g_tv.state.power = POWER_STANDBY;
      tell(&g_tv.state);
      return NULL;
    }
  }
  else if (strcmp(what, "read") != 0 || *line)
    _exit(1);
  if (wrong)
    return wrong;
  wrong = brand->read(&g_tv, until);
  if (!wrong)
    tell(&g_tv.state);
  return wrong;
}

static void session(const struct brand_tv* brand)
{
  static char line[MOST_LINE];
  long long until = clock_ms() + MS_TO_OPEN;
  const char* wrong = brand->open(&g_tv, until);
  if (!wrong)
    wrong = brand->read(&g_tv, until);
  if (!wrong)
    tell(&g_tv.state);
  end(wrong);
  while (!wrong)
  {
    /* (what is in the hands of TLS is not seen in the connection) */
    if (brand->heard && g_tv.wire.fd >= 0)
      brand->heard(&g_tv);
    struct pollfd both[2] = {{.fd = STDIN_FILENO, .events = POLLIN | POLLRDHUP}, {.fd = brand->heard ? g_tv.wire.fd : -1, .events = POLLIN}};
    if (poll(both, 2, -1) < 0 && errno != EINTR)
      return;
    if (!both[0].revents)
      continue;
    if (!hear(line, sizeof line, clock_ms() + 5000))
      return;
    end(run(brand, line));
  }
}

static void one(const struct found_tv* found, uint32_t address)
{
  char text[INET_ADDRSTRLEN];
  say("found %s %s %s %s", found->brand, inet_ntop(AF_INET, &address, text, sizeof text), found->id, found->name);
}

static bool g_there;
static void this_one(const struct found_tv* found, uint32_t address)
{
  g_there = true;
  one(found, address);
}

/* Who is at an address, by the door that each one has */
static void knock(uint32_t address)
{
  static const struct
  {
    uint16_t port;
    enum secure how;
    const char *line, *body, *has; /* what it is asked, and what is in its answer */
    struct found_tv is;
  } DOORS[] = {
      {3001, SECURE, NULL, NULL, NULL, {"lg", "-", "LG"}},
      {1516, SECURE, NULL, NULL, NULL, {"samsung", "-", "Samsung"}},
      {1515, SECURE_OLD, NULL, NULL, NULL, {"samsung", "-", "Samsung"}},
      {8060, PLAIN, "GET /query/device-info", NULL, "<is-tv>true</is-tv>", {"roku", "-", "Roku TV"}},
      {80, PLAIN, "POST /sony/system", "{\"method\":\"getPowerStatus\",\"id\":1,\"params\":[],\"version\":\"1.0\"}", "\"status\"", {"sony", "-", "Sony BRAVIA"}},
      {6466, SECURE, NULL, NULL, NULL, {"google", "-", "Google TV"}},
  };
  for (size_t i = 0; i < sizeof DOORS / sizeof *DOORS && !g_there; ++i)
  {
    struct json answer;
    const long long until = clock_ms() + 2500;
    const char* wrong = wire_open(&g_tv.wire, address, DOORS[i].port, DOORS[i].how, "", NULL, until);
    if (!wrong && DOORS[i].line)
      wrong = http_ask(&g_tv.wire, DOORS[i].line, "", DOORS[i].body, until, &answer) == 200 && strstr(answer.at, DOORS[i].has) ? NULL : "other";
    wire_close(&g_tv.wire);
    if (!wrong)
      this_one(&DOORS[i].is, address);
  }
}

int main(void)
{
  static char line[MOST_LINE];
  char *at = line, *end_of;
  prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
  prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
  signal(SIGPIPE, SIG_IGN);

  say("hades-tv 1");
  if (!hear(line, sizeof line, clock_ms() + 10000))
    _exit(0);
  /* (what OpenSSL has to have before it cannot open anything: it reads no settings of its own, and has its first chance) */
  unsigned char first;
  if (OPENSSL_init_ssl(OPENSSL_INIT_NO_LOAD_CONFIG | OPENSSL_INIT_NO_ATEXIT, NULL) != 1 || RAND_bytes(&first, 1) != 1 || !shut_in())
  {
    end("internal");
    _exit(1);
  }
  const char* const what = word(&at);
  if (strcmp(what, "seek") == 0)
  {
    const long ms = strtol(at, &end_of, 10);
    if (*end_of || end_of == at || ms < 1 || ms > 15000)
      _exit(1);
    look_for_all(ms, 0, one);
    end(NULL);
    _exit(0);
  }
  const bool looks = strcmp(what, "look") == 0, pairs = strcmp(what, "pair") == 0;
  if (!looks && !pairs && strcmp(what, "open") != 0)
    _exit(1);
  const struct brand_tv* brand = NULL;
  if (!looks)
  {
    const char* const name = word(&at);
    for (size_t i = 0; i < sizeof BRANDS_TV / sizeof *BRANDS_TV; ++i)
      if (strcmp(BRANDS_TV[i]->name, name) == 0)
        brand = BRANDS_TV[i];
  }
  const char* wrong = !looks && !brand ? "brand" : address_of(word(&at), &g_tv.address);
  if (wrong)
  {
    end(wrong);
    _exit(0);
  }
  if (looks)
  {
    look_for_all(2200, g_tv.address, this_one);
    if (!g_there)
      knock(g_tv.address);
    end(g_there ? NULL : "other");
    _exit(0);
  }
  if ((!pairs && !keep(g_tv.pin, sizeof g_tv.pin, word(&at))) || !keep(g_tv.key, sizeof g_tv.key, word(&at)) || (!pairs && !keep(g_tv.code, sizeof g_tv.code, word(&at))) || *at)
    _exit(1);
  if (pairs)
  {
    wrong = brand->pair(&g_tv, clock_ms() + MS_TO_PAIR);
    /* (what is written down for the next time has to be what it can be told) */
    if (!wrong && (!g_tv.pin[0] || !g_tv.key[0] || !is_key(g_tv.key)))
      wrong = "other";
    if (!wrong)
      say("paired %s %s", g_tv.pin, g_tv.key);
    end(wrong);
    _exit(0);
  }
  /* (one that is known by its certificate is never opened without it) */
  if (!g_tv.pin[0] && brand != &SONY && brand != &ROKU)
  {
    end("changed");
    _exit(0);
  }
  session(brand);
  _exit(0);
}
