/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * Which televisions there are in the home network, when somebody asks for them: a question to all of SSDP (LG, Samsung,
 * Sony and Roku) and one of mDNS (Google TV). Of who answers the first, the description that it has of itself, read from
 * the address that the answer came from and no other (read_ssdp() of hades-near).
 */
#include "tv.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define MOST_ANSWERS 24
#define MOST_PATH 200
#define MOST_WAYS 8

bool read_tv_description(const char* text, size_t length, struct found_tv* found)
{
  static const struct
  {
    const char* maker;
    const char* has; /* in some other place: they make other things too */
    const char* brand;
  } MAKERS[] = {{"LG Electronics", "webOS", "lg"}, {"Samsung", "TV", "samsung"}, {"Sony", "ScalarWebAPI", "sony"}, {"Roku", "roku", "roku"}};
  char maker[MOST_NAME] = "", name[MOST_NAME] = "", model[MOST_NAME] = "", id[MOST_NAME] = "";
  found->brand = NULL;
  mark_of(text, length, "manufacturer", maker, sizeof maker);
  mark_of(text, length, "friendlyName", name, sizeof name);
  mark_of(text, length, "modelName", model, sizeof model);
  mark_of(text, length, "UDN", id, sizeof id);
  for (size_t i = 0; !found->brand && i < sizeof MAKERS / sizeof *MAKERS; ++i)
    if (strcasestr(maker, MAKERS[i].maker) && (strcasestr(name, MAKERS[i].has) || strcasestr(model, MAKERS[i].has) || memmem(text, length, MAKERS[i].has, strlen(MAKERS[i].has))))
      found->brand = MAKERS[i].brand;
  if (!found->brand || (!name[0] && !model[0]))
    return false;
  /* ("[LG] webOS TV OLED65C5", "[TV] Living room": what is in brackets, which are round by now, says nothing more) */
  const char* at = name[0] ? name : model;
  if (*at == '(' && strchr(at, ')'))
    at = strchr(at, ')') + 1;
  clean(found->name, sizeof found->name, at, strlen(at));
  if (!found->name[0])
    strcpy(found->name, model[0] ? model : maker);
  strcpy(found->id, strncmp(id, "uuid:", 5) == 0 ? id + 5 : id);
  for (const char* c = found->id; *c; ++c)
    if (*c <= 0x20 || *c > 0x7e)
      found->id[0] = 0;
  if (!found->id[0])
    strcpy(found->id, "-");
  return true;
}

/* A name of DNS, whose end may be somewhere before it; NULL: it is none. Only its first part is of use */
static const unsigned char* name_of(const unsigned char* all, size_t length, const unsigned char* at, char* first, size_t size)
{
  const unsigned char* after = NULL;
  bool one = true;
  if (size)
    first[0] = 0;
  for (int jumps = 0; jumps < 16;)
  {
    if (at >= all + length)
      return NULL;
    const size_t n = *at++;
    if (!n)
      return after ? after : at;
    if (n >= 0xc0)
    {
      if (at >= all + length)
        return NULL;
      after = after ? after : at + 1;
      const unsigned char* to = all + ((n & 63) << 8 | *at);
      if (to >= at - 1)
        return NULL;
      at = to;
      ++jumps;
      continue;
    }
    if (n > 63 || n > (size_t)(all + length - at))
      return NULL;
    if (one && size)
      clean(first, size, (const char*)at, n);
    one = false;
    at += n;
  }
  return NULL;
}

bool read_mdns(const unsigned char* bytes, size_t length, struct found_tv* found)
{
  if (length < 12 || !(bytes[2] & 0x80))
    return false;
  size_t questions = (size_t)bytes[4] << 8 | bytes[5], answers = 0;
  for (int i = 6; i < 12; i += 2)
    answers += (size_t)bytes[i] << 8 | bytes[i + 1];
  const unsigned char *at = bytes + 12, *const end = bytes + length;
  *found = (struct found_tv){.brand = "google", .id = "-"};
  for (; questions && at; --questions)
    if ((at = name_of(bytes, length, at, NULL, 0)) != NULL && (at += 4) > end)
      return false;
  for (; answers && at && at < end; --answers)
  {
    char name[MOST_NAME];
    if (!(at = name_of(bytes, length, at, name, sizeof name)) || end - at < 10)
      return false;
    const unsigned int kind = (unsigned int)at[0] << 8 | at[1];
    const size_t size = (size_t)at[8] << 8 | at[9];
    at += 10;
    if (size > (size_t)(end - at))
      return false;
    /* (a pointer to who has the service: 12; what it says of itself: 16) */
    if (kind == 12 && !found->name[0] && strcmp(name, "_androidtvremote2") == 0)
    {
      if (!name_of(bytes, length, at, found->name, sizeof found->name))
        return false;
    }
    else if (kind == 16)
      for (const unsigned char *t = at, *const to = at + size; t < to && (size_t)(to - t) > *t; t += *t + 1)
        if (*t > 3 && *t < 32 && memcmp(t + 1, "bt=", 3) == 0)
        {
          clean(found->id, sizeof found->id, (const char*)t + 4, *t - 3u);
          if (!found->id[0] || strchr(found->id, ' '))
            strcpy(found->id, "-");
        }
    at += size;
  }
  return found->name[0] != 0;
}

static struct
{
  uint32_t address;
  uint16_t port; /* 0: it has been looked at */
  char path[MOST_PATH];
} g_answers[MOST_ANSWERS];
static size_t g_count;
static struct { struct found_tv found; uint32_t address; } g_google[MOST_ANSWERS];
static size_t g_googles;
static uint32_t g_said[MOST_ANSWERS];
static size_t g_saidCount;

static bool said(uint32_t address)
{
  for (size_t i = 0; i < g_saidCount; ++i)
    if (g_said[i] == address)
      return true;
  return false;
}

static void tell(const struct found_tv* found, uint32_t address, void (*say_it)(const struct found_tv*, uint32_t))
{
  if (said(address) || g_saidCount == MOST_ANSWERS)
    return;
  g_said[g_saidCount++] = address;
  say_it(found, address);
}

static void ask_all(const int* ways, size_t count, uint32_t only)
{
  static const char* const ASKED[] = {"urn:lge-com:service:webos-second-screen:1", "urn:samsung.com:device:RemoteControlReceiver:1",
                                      "urn:schemas-sony-com:service:ScalarWebAPI:1", "roku:ecp", "urn:schemas-upnp-org:device:MediaRenderer:1"};
  /* (one question, for the names of a service, and that the answer comes to the one that asks) */
  static const char MDNS[] = "\0\0\0\0\0\1\0\0\0\0\0\0\x11_androidtvremote2\x04_tcp\x05local\0\0\x0c\x80\x01";
  const struct sockaddr_in ssdp = {.sin_family = AF_INET, .sin_port = htons(1900), .sin_addr.s_addr = only ? only : htonl(0xeffffffa)};
  const struct sockaddr_in mdns = {.sin_family = AF_INET, .sin_port = htons(5353), .sin_addr.s_addr = only ? only : htonl(0xe00000fb)};
  for (size_t i = 0; i < count; ++i)
  {
    for (size_t k = 0; k < sizeof ASKED / sizeof *ASKED; ++k)
    {
      char ask[256];
      const int n = snprintf(ask, sizeof ask, "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 1\r\nST: %s\r\n\r\n", ASKED[k]);
      sendto(ways[i], ask, (size_t)n, MSG_NOSIGNAL, (const struct sockaddr*)&ssdp, sizeof ssdp);
    }
    sendto(ways[i], MDNS, sizeof MDNS - 1, MSG_NOSIGNAL, (const struct sockaddr*)&mdns, sizeof mdns);
  }
}

static void heard(int way, uint32_t only)
{
  char bytes[2048], path[MOST_PATH];
  struct sockaddr_in from = {0};
  socklen_t size = sizeof from;
  uint16_t port;
  const ssize_t got = recvfrom(way, bytes, sizeof bytes, 0, (struct sockaddr*)&from, &size);
  const uint32_t address = from.sin_addr.s_addr;
  if (got <= 0 || size < sizeof from || from.sin_family != AF_INET || !home(address) || (only && address != only))
    return;
  struct found_tv found;
  if (read_mdns((const unsigned char*)bytes, (size_t)got, &found))
  {
    for (size_t i = 0; i < g_googles; ++i)
      if (g_google[i].address == address)
        return;
    if (g_googles < MOST_ANSWERS)
    {
      g_google[g_googles].found = found;
      g_google[g_googles++].address = address;
    }
    return;
  }
  if (g_count == MOST_ANSWERS || !read_ssdp(bytes, (size_t)got, address, path, sizeof path, &port))
    return;
  for (size_t i = 0; i < g_count; ++i)
    if (g_answers[i].address == address && strcmp(g_answers[i].path, path) == 0)
      return;
  g_answers[g_count].address = address;
  g_answers[g_count].port = port;
  strcpy(g_answers[g_count++].path, path);
}

void look_for_all(long long ms, uint32_t only, void (*say_it)(const struct found_tv*, uint32_t))
{
  static struct wire w = {.fd = -1};
  int ways[MOST_WAYS];
  uint32_t wide[MOST_WAYS];
  const size_t count = open_ways(ways, wide, MOST_WAYS);
  const long long start = clock_ms(), until = start + ms;
  int asked = 0;
  for (long long now; count && (now = clock_ms()) < until;)
  {
    /* (three times: a question to all may be lost, and nobody says so) */
    if (asked < 3 && now >= start + asked * 700)
    {
      ask_all(ways, count, only);
      ++asked;
    }
    struct pollfd polled[MOST_WAYS + 1];
    for (size_t i = 0; i < count; ++i)
      polled[i] = (struct pollfd){.fd = ways[i], .events = POLLIN};
    polled[count] = (struct pollfd){.fd = STDIN_FILENO, .events = POLLRDHUP};
    size_t next = 0;
    while (next < g_count && !g_answers[next].port)
      ++next;
    /* (who there is, before what each one says of itself) */
    if (poll(polled, count + 1, next < g_count ? 0 : 100) > 0)
    {
      if (polled[count].revents)
        gone();
      for (size_t i = 0; i < count; ++i)
        if (polled[i].revents)
          heard(ways[i], only);
      continue;
    }
    if (next == g_count)
      continue;
    struct json page;
    struct found_tv found;
    char line[MOST_PATH + 8];
    const uint16_t port = g_answers[next].port;
    g_answers[next].port = 0;
    if (said(g_answers[next].address))
      continue;
    const long long own = now + 1200 < until ? now + 1200 : until;
    snprintf(line, sizeof line, "GET %s", g_answers[next].path);
    if (!wire_open(&w, g_answers[next].address, port, PLAIN, "", NULL, own) && http_ask(&w, line, "", NULL, own, &page) == 200 &&
        read_tv_description(page.at, page.length, &found))
      tell(&found, g_answers[next].address, say_it);
    wire_close(&w);
  }
  /* (one of Sony's has Google TV too, and more to say in its own way) */
  for (size_t i = 0; i < g_googles; ++i)
    tell(&g_google[i].found, g_google[i].address, say_it);
}
