/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * hades-near: asks the AV receiver or the soundbar of the home what it plays, for the player to show it.
 *
 * What a device of the network answers is what whoever made it, or whoever is in its place, wanted to say, so it is not
 * read where the player is. This program has a user of its own, which can reach the home network and nothing else
 * (hades-near@.service). It is started by the player's connection (hades-near.socket), it is that connection's alone, and
 * it ends with its answer.
 *
 * It only asks. All that it can send to a receiver is in the tables of brands.c, and none of it changes anything there.
 * It asks and hangs up: many receivers take one connection at a time, which may be somebody's home automation.
 *
 * With the player, in lines of text: one question, and the answer.
 *   (first)                    hades-near 1
 *   ask BRAND ADDRESS          said TEXT        (the format in the words of the receiver, and the mode; if it says them)
 *                              mode TEXT
 *                              heard on|standby FORMAT RATE IN OUT SPEAKERS MORE
 *                                               (as in "heard on truehd-atmos 48000 7.1.0 0.0.0 FL,FR,FC,LFE 2": the word
 *                                               of formats.c, Hz, the channels that come in and that go out, the speakers
 *                                               that have sound, "-" if it does not say, and how many more)
 *   seek MILLISECONDS          found BRAND ADDRESS NAME          (one for each, as they answer)
 *                              ok
 * "error WORD" in place of the last line: brand, address (it is none of a home network), unreachable, silent (it
 * connected and said nothing of use), other (what answers there is no such receiver), internal.
 */
#include "near.h"

#include <arpa/inet.h>
#include <errno.h>
#include <malloc.h>
#include <netinet/in.h>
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

#ifndef HADES_NEAR_TEST_NO_FILTER
#include <seccomp.h>
#endif

#define MOST_LINE 128
#define MOST_ANSWER 32768
#define MS_TO_CONNECT 2000
#define MS_FOR_ALL 4000   /* from the connection on */
#define MS_BETWEEN 60     /* between two questions: some lose the second one if it comes at once */
#define MS_OF_SILENCE 900 /* after the last question, and nothing more has come: that was all */

long long clock_ms(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void say(const char* format, ...) __attribute__((format(printf, 1, 2)));
static void say(const char* format, ...)
{
  char line[256];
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
      _exit(1); /* the player is gone */
    at += (size_t)more;
  }
}

static void refuse(const char* word)
{
  say("error %s", word);
}

/* a line without its end. One that is no line ends the program */
static void line_of(char out[MOST_LINE])
{
  for (int n = 0; n < MOST_LINE; ++n)
  {
    if (read(STDIN_FILENO, out + n, 1) != 1)
      _exit(0);
    if (out[n] == '\n')
    {
      out[n] = 0;
      return;
    }
    if (out[n] < 0x20 || out[n] > 0x7e)
      break;
  }
  _exit(1);
}

/* ------------------------------------------------------------------------------------------------------------ shut in */

/* What it can still ask of the kernel: to read and write what it has open; and, while it looks for receivers, to make
   connections, which the unit lets go to the home network and nowhere else. No file, no program, no other process */
static bool shut_in(bool seeking)
{
#ifndef HADES_NEAR_TEST_NO_FILTER
  static const int ALLOWED[] = {
      SCMP_SYS(read), SCMP_SYS(write), SCMP_SYS(recvfrom), SCMP_SYS(close), SCMP_SYS(poll), SCMP_SYS(ppoll), SCMP_SYS(clock_gettime),
      SCMP_SYS(clock_nanosleep), SCMP_SYS(brk), SCMP_SYS(munmap), SCMP_SYS(rt_sigreturn), SCMP_SYS(restart_syscall), SCMP_SYS(exit_group),
  };
  scmp_filter_ctx filter = seccomp_init(SCMP_ACT_KILL_PROCESS);
  bool good = filter != NULL;
  for (size_t i = 0; good && i < sizeof ALLOWED / sizeof *ALLOWED; ++i)
    good = seccomp_rule_add(filter, SCMP_ACT_ALLOW, ALLOWED[i], 0) == 0;
  /* (to the one that it is connected to: a socket without a connection, or another address, would be another device) */
  good = good && (seeking ? seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(sendto), 0)
                          : seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(sendto), 1, SCMP_A4(SCMP_CMP_EQ, 0, 0))) == 0;
  /* memory, never of a file nor to run */
  good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(mmap), 2, SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0),
                                  SCMP_A3(SCMP_CMP_MASKED_EQ, MAP_ANONYMOUS, MAP_ANONYMOUS)) == 0;
  if (seeking)
  {
    /* (AF_INET, and AF_NETLINK for the addresses of this PC) */
    good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(socket), 1, SCMP_A0(SCMP_CMP_EQ, AF_INET, 0)) == 0;
    good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(socket), 1, SCMP_A0(SCMP_CMP_EQ, AF_NETLINK, 0)) == 0;
    static const int ALSO[] = {SCMP_SYS(connect), SCMP_SYS(bind), SCMP_SYS(setsockopt), SCMP_SYS(getsockname), SCMP_SYS(recvmsg)};
    for (size_t i = 0; good && i < sizeof ALSO / sizeof *ALSO; ++i)
      good = seccomp_rule_add(filter, SCMP_ACT_ALLOW, ALSO[i], 0) == 0;
  }
  good = good && seccomp_load(filter) == 0;
  if (filter)
    seccomp_release(filter);
  return good;
#else
  (void)seeking;
  return true;
#endif
}

/* ------------------------------------------------------------------------------------------------------------- to ask */

static char g_answer[MOST_ANSWER];

/* Whether the player is still there: nobody else would end this */
static void still(const struct pollfd* player)
{
  if (player->revents)
    _exit(0);
}

static int connected(uint32_t address, uint16_t port)
{
  const struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = address};
  const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (fd < 0)
    return -1;
  if (connect(fd, (const struct sockaddr*)&to, sizeof to) != 0)
  {
    int wrong = errno;
    if (wrong == EINPROGRESS)
    {
      struct pollfd both[2] = {{.fd = fd, .events = POLLOUT}, {.fd = STDIN_FILENO, .events = POLLRDHUP}};
      const long long until = clock_ms() + MS_TO_CONNECT;
      long long left;
      while ((left = until - clock_ms()) > 0 && !both[0].revents)
        if (poll(both, 2, (int)left) > 0)
          still(&both[1]);
      socklen_t size = sizeof wrong;
      if (!both[0].revents)
        wrong = ETIMEDOUT;
      else if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &wrong, &size) != 0)
        wrong = errno;
    }
    if (wrong)
    {
      close(fd);
      return -1;
    }
  }
  return fd;
}

static void tell(const struct heard* heard)
{
  char speakers[SPEAKERS_COUNT * 5 + 2] = "";
  for (int i = 0; i < SPEAKERS_COUNT; ++i)
    if (heard->speakers >> i & 1)
    {
      if (speakers[0])
        strcat(speakers, ",");
      strcat(speakers, SPEAKERS[i]);
    }
  if (heard->said[0])
    say("said %s", heard->said);
  if (heard->mode[0])
    say("mode %s", heard->mode);
  say("heard %s %s %u %u.%u.%u %u.%u.%u %s %u", heard->standby ? "standby" : "on", FORMATS[heard->format], heard->rate, heard->in[0],
      heard->in[1], heard->in[2], heard->out[0], heard->out[1], heard->out[2], speakers[0] ? speakers : "-", heard->more);
}

static void command_ask(char* text)
{
  char* address = strchr(text, ' ');
  struct in_addr to;
  if (!address)
    _exit(1);
  *address++ = 0;
  const struct brand* brand = brand_of(text);
  if (!brand)
    return refuse("brand");
  if (inet_pton(AF_INET, address, &to) != 1 || !home(to.s_addr))
    return refuse("address");
  const int fd = connected(to.s_addr, brand->port);
  if (fd < 0)
    return refuse("unreachable");
  /* (nothing of what the receiver says has been read yet) */
  if (!shut_in(false))
    return refuse("internal");

  struct heard heard;
  const struct question* next = brand->questions;
  const long long until = clock_ms() + MS_FOR_ALL;
  long long at = 0, last = 0;
  size_t got = 0;
  bool over = false;
  enum reading how = MORE;
  while (how == MORE && !over)
  {
    long long now = clock_ms();
    if (next->length && now >= at)
    {
      if (send(fd, next->bytes, next->length, MSG_NOSIGNAL) != (ssize_t)next->length)
        break; /* it hung up: what it said before is there */
      ++next;
      now = last = clock_ms();
      at = now + MS_BETWEEN;
    }
    long long wait = until - now;
    if (next->length && at - now < wait)
      wait = at - now;
    if (!next->length && last + MS_OF_SILENCE - now < wait)
      wait = last + MS_OF_SILENCE - now;
    if (now >= until || (wait <= 0 && !next->length))
      break;
    struct pollfd both[2] = {{.fd = fd, .events = POLLIN}, {.fd = STDIN_FILENO, .events = POLLRDHUP}};
    if (poll(both, 2, wait > 0 ? (int)wait : 0) <= 0)
      continue;
    still(&both[1]);
    if (!both[0].revents)
      continue;
    const ssize_t more = recv(fd, g_answer + got, sizeof g_answer - got, 0);
    if (more < 0 && (errno == EAGAIN || errno == EINTR))
      continue;
    over = more <= 0;
    if (more > 0)
    {
      got += (size_t)more;
      last = clock_ms();
      over = got == sizeof g_answer;
    }
    memset(&heard, 0, sizeof heard);
    how = brand->read(g_answer, got, &heard);
  }
  close(fd);
  memset(&heard, 0, sizeof heard);
  how = got ? brand->read(g_answer, got, &heard) : MORE;
  if (how == NOT_ONE)
    return refuse("other");
  /* (an older one that does not know every question has said something all the same) */
  if (how == MORE && !heard.said[0] && !heard.mode[0] && heard.format == UNKNOWN)
    return refuse("silent");
  tell(&heard);
}

/* ------------------------------------------------------------------------------------------------------------ to look */

static void one(const struct found* found, uint32_t address)
{
  const unsigned char* a = (const unsigned char*)&address;
  say("found %s %u.%u.%u.%u %s", found->brand->name, a[0], a[1], a[2], a[3], found->name);
}

static void command_seek(const char* text)
{
  char* end;
  const long ms = strtol(text, &end, 10);
  if (*end || end == text || ms < 1 || ms > 15000)
    _exit(1);
  if (!shut_in(true))
    return refuse("internal");
  seek_all(ms, one);
  say("ok");
}

int main(void)
{
  prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
  prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
  signal(SIGPIPE, SIG_IGN);

  say("hades-near 1");
  char line[MOST_LINE];
  line_of(line);
  if (strncmp(line, "ask ", 4) == 0)
    command_ask(line + 4);
  else if (strncmp(line, "seek ", 5) == 0)
    command_seek(line + 5);
  else
    _exit(1);
  _exit(0);
}
