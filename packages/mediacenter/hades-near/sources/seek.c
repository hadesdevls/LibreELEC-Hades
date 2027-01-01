/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * Which receivers there are in the home network, when somebody asks for them: a question to all (SSDP of UPnP for
 * Denon, Marantz, Yamaha, Sonos and Arcam, and the one of eISCP for Onkyo, Pioneer and Integra), and of who answers the
 * first, the description that it has of itself. It is read from the address that the answer came from and no other,
 * whatever the answer says: a device cannot send this program to another. Anthem answers to neither; its address is
 * written by hand.
 */
#include "near.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define MOST_WAYS 8      /* networks that it is in */
#define MOST_ANSWERS 32  /* devices that are looked at */
#define MOST_AT_ONCE 6
#define MOST_PAGE 32768  /* of a description */
#define MOST_PATH 200

bool home(uint32_t address)
{
  const uint32_t a = ntohl(address);
  /* (RFC 1918 and link-local) */
  return a >> 24 == 10 || a >> 20 == 0xac1 || a >> 16 == 0xc0a8 || a >> 16 == 0xa9fe;
}

bool read_ssdp(const char* text, size_t length, uint32_t from, char* path, size_t size, uint16_t* port)
{
  static const char KEY[] = "\nlocation:";
  static const char HTTP[] = "http://";
  const char* const end = text + length;
  if (length < 12 || memcmp(text, "HTTP/1.", 7) != 0 || memcmp(text + 8, " 200", 4) != 0)
    return false;
  for (const char* at = text; (at = memchr(at, '\n', (size_t)(end - at))) != NULL; ++at)
  {
    size_t k = 0;
    while (KEY[k] && at + k < end && (at[k] | (at[k] >= 'A' && at[k] <= 'Z' ? 0x20 : 0)) == KEY[k])
      ++k;
    if (KEY[k])
      continue;
    at += k;
    while (at < end && *at == ' ')
      ++at;
    if ((size_t)(end - at) < sizeof HTTP || memcmp(at, HTTP, sizeof HTTP - 1) != 0)
      return false;
    at += sizeof HTTP - 1;
    char host[16];
    size_t n = 0;
    for (; at < end && ((*at >= '0' && *at <= '9') || *at == '.') && n + 1 < sizeof host; ++at)
      host[n++] = *at;
    host[n] = 0;
    struct in_addr said;
    if (inet_pton(AF_INET, host, &said) != 1 || said.s_addr != from)
      return false;
    unsigned int number = 80;
    if (at < end && *at == ':')
      for (number = 0, ++at; at < end && *at >= '0' && *at <= '9' && number <= 65535; ++at)
        number = number * 10 + (unsigned int)(*at - '0');
    if (number < 1 || number > 65535)
      return false;
    *port = (uint16_t)number;
    for (n = 0; at < end && *at > 0x20 && *at < 0x7f; ++at)
    {
      if (n + 1 >= size)
        return false;
      path[n++] = *at;
    }
    path[n] = 0;
    if (!n && size > 1)
      memcpy(path, "/", 2);
    return path[0] == '/';
  }
  return false;
}

static bool has(const char* text, const char* what)
{
  for (; *text; ++text)
  {
    size_t i = 0;
    while (what[i] && (text[i] | (text[i] >= 'A' && text[i] <= 'Z' ? 0x20 : 0)) == what[i])
      ++i;
    if (!what[i])
      return true;
  }
  return false;
}

bool read_description(const char* text, size_t length, struct found* found)
{
  static const struct
  {
    const char* maker;
    const char* brand;
  } MAKERS[] = {{"denon", "denon"}, {"marantz", "denon"}, {"yamaha", "yamaha"}, {"sonos", "sonos"}, {"arcam", "arcam"}, {"jbl", "arcam"}};
  /* (those that have an HDMI input: the others play no film's sound of their own) */
  static const char* const BARS[] = {"arc", "beam", "playbar", "playbase", "ray", "amp"};
  char maker[MOST_NAME], model[MOST_NAME] = "", name[MOST_NAME] = "";
  found->brand = NULL;
  if (!mark_of(text, length, "manufacturer", maker, sizeof maker))
    return false;
  for (size_t i = 0; !found->brand && i < sizeof MAKERS / sizeof *MAKERS; ++i)
    if (has(maker, MAKERS[i].maker))
      found->brand = brand_of(MAKERS[i].brand);
  if (!found->brand)
    return false;
  mark_of(text, length, "modelName", model, sizeof model);
  if (strcmp(found->brand->name, "sonos") == 0)
  {
    bool bar = false;
    for (size_t i = 0; i < sizeof BARS / sizeof *BARS; ++i)
      bar = bar || has(model, BARS[i]);
    if (!bar)
      return false;
    mark_of(text, length, "roomName", name, sizeof name);
  }
  else
    mark_of(text, length, "friendlyName", name, sizeof name);
  /* its name, and its model where the name does not have it */
  char both[2 * MOST_NAME + 4] = "";
  strcpy(both, name[0] ? name : model[0] ? model : maker);
  if (name[0] && model[0] && !strstr(name, model))
  {
    strcat(both, " (");
    strcat(both, model);
    strcat(both, ")");
  }
  clean(found->name, sizeof found->name, both, strlen(both));
  return true;
}

/* "!1ECNTX-NR609/60128/DX/0009B0123456" */
bool read_iscp(const char* bytes, size_t length, struct found* found)
{
  if (length < 24 || memcmp(bytes, "ISCP", 4) != 0 || memcmp(bytes + 4, "\0\0\0\x10", 4) != 0 || bytes[16] != '!' || memcmp(bytes + 18, "ECN", 3) != 0)
    return false;
  const char* model = bytes + 21;
  const char* to = memchr(model, '/', length - 21);
  if (!to || to == model)
    return false;
  clean(found->name, sizeof found->name, model, (size_t)(to - model));
  found->brand = brand_of("onkyo");
  return found->name[0] != 0;
}

/* ---------------------------------------------------------------------------------------------------- asking them all */

static struct look
{
  int fd; /* -1: none */
  uint32_t address;
  uint16_t port;
  char path[MOST_PATH];
  enum { WAITS, CONNECTS, READS, DONE } is;
  size_t sent, got;
  long long until;
  char* page;
} g_looks[MOST_ANSWERS];
static size_t g_count;
static char g_pages[MOST_AT_ONCE][MOST_PAGE];
static bool g_taken[MOST_AT_ONCE];
static uint32_t g_said[MOST_ANSWERS];
static size_t g_saidCount;

static void tell(const struct found* found, uint32_t address, void (*say)(const struct found*, uint32_t))
{
  for (size_t i = 0; i < g_saidCount; ++i)
    if (g_said[i] == address)
      return;
  if (g_saidCount < MOST_ANSWERS)
  {
    g_said[g_saidCount++] = address;
    say(found, address);
  }
}

static void over(struct look* look)
{
  if (look->fd >= 0)
    close(look->fd);
  look->fd = -1;
  if (look->page)
    g_taken[(size_t)(look->page - g_pages[0]) / MOST_PAGE] = false;
  look->page = NULL;
  look->is = DONE;
}

static void begin(struct look* look)
{
  size_t room = 0;
  while (room < MOST_AT_ONCE && g_taken[room])
    ++room;
  if (room == MOST_AT_ONCE)
    return;
  const struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(look->port), .sin_addr.s_addr = look->address};
  look->fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (look->fd < 0 || (connect(look->fd, (const struct sockaddr*)&to, sizeof to) != 0 && errno != EINPROGRESS))
    return over(look);
  look->page = g_pages[room];
  g_taken[room] = true;
  look->sent = look->got = 0;
  look->until = clock_ms() + 2500;
  look->is = CONNECTS;
}

static void go_on(struct look* look, void (*say)(const struct found*, uint32_t))
{
  if (look->is == CONNECTS)
  {
    char ask[MOST_PATH + 64];
    size_t n = 0;
    const char* const parts[] = {"GET ", look->path, " HTTP/1.0\r\nHost: receiver\r\nConnection: close\r\n\r\n"};
    for (size_t i = 0; i < 3; ++i)
      for (const char* c = parts[i]; *c && n < sizeof ask; ++c)
        ask[n++] = *c;
    /* (it fits in what a new connection takes at once, or something is wrong with it) */
    if (send(look->fd, ask, n, MSG_NOSIGNAL) != (ssize_t)n)
      return over(look);
    look->is = READS;
    return;
  }
  const ssize_t more = recv(look->fd, look->page + look->got, MOST_PAGE - look->got, 0);
  if (more < 0 && (errno == EAGAIN || errno == EINTR))
    return;
  if (more > 0)
    look->got += (size_t)more;
  struct found found;
  /* (its end is what says that it is whole; one that is longer than there is room for says who it is at its start) */
  if (more <= 0 || look->got == MOST_PAGE)
  {
    if (read_description(look->page, look->got, &found))
      tell(&found, look->address, say);
    over(look);
  }
}

static void ask_all(const int* ways, const uint32_t* wide, size_t count)
{
  static const char* const KINDS[] = {"urn:schemas-upnp-org:device:MediaRenderer:1", "urn:schemas-upnp-org:device:ZonePlayer:1"};
  static const char ISCP[] = "ISCP\0\0\0\x10\0\0\0\x0b\x01\0\0\0!xECNQSTN\r\n";
  const struct sockaddr_in ssdp = {.sin_family = AF_INET, .sin_port = htons(1900), .sin_addr.s_addr = htonl(0xeffffffa)};
  for (size_t i = 0; i < count; ++i)
  {
    for (size_t k = 0; k < 2; ++k)
    {
      char ask[256] = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ";
      strcat(ask, KINDS[k]);
      strcat(ask, "\r\n\r\n");
      sendto(ways[i], ask, strlen(ask), MSG_NOSIGNAL, (const struct sockaddr*)&ssdp, sizeof ssdp);
    }
    const struct sockaddr_in all = {.sin_family = AF_INET, .sin_port = htons(60128), .sin_addr.s_addr = wide[i]};
    char iscp[sizeof ISCP - 1];
    memcpy(iscp, ISCP, sizeof iscp);
    sendto(ways[i], iscp, sizeof iscp, MSG_NOSIGNAL, (const struct sockaddr*)&all, sizeof all);
    iscp[17] = 'p'; /* (those of Pioneer) */
    sendto(ways[i], iscp, sizeof iscp, MSG_NOSIGNAL, (const struct sockaddr*)&all, sizeof all);
  }
}

static void heard(int way, void (*say)(const struct found*, uint32_t))
{
  char bytes[2048];
  struct sockaddr_in from = {0};
  socklen_t size = sizeof from;
  const ssize_t got = recvfrom(way, bytes, sizeof bytes, 0, (struct sockaddr*)&from, &size);
  if (got <= 0 || size < sizeof from || from.sin_family != AF_INET || !home(from.sin_addr.s_addr))
    return;
  struct found found;
  if (read_iscp(bytes, (size_t)got, &found))
    return tell(&found, from.sin_addr.s_addr, say);
  struct look look = {.fd = -1, .address = from.sin_addr.s_addr, .is = WAITS};
  if (g_count == MOST_ANSWERS || !read_ssdp(bytes, (size_t)got, look.address, look.path, sizeof look.path, &look.port))
    return;
  for (size_t i = 0; i < g_count; ++i)
    if (g_looks[i].address == look.address && g_looks[i].port == look.port && strcmp(g_looks[i].path, look.path) == 0)
      return;
  g_looks[g_count++] = look;
}

size_t open_ways(int* ways, uint32_t* wide, size_t most)
{
  const char* names[MOST_WAYS];
  size_t count = 0;
  struct ifaddrs* all = NULL;
  if (getifaddrs(&all) != 0)
    return 0;
  for (const struct ifaddrs* i = all; i && count < MOST_WAYS && count < most; i = i->ifa_next)
  {
    if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !i->ifa_netmask || !(i->ifa_flags & IFF_UP) || (i->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT)))
      continue;
    struct sockaddr_in own = *(const struct sockaddr_in*)(const void*)i->ifa_addr;
    const uint32_t mask = ((const struct sockaddr_in*)(const void*)i->ifa_netmask)->sin_addr.s_addr;
    if (!home(own.sin_addr.s_addr))
      continue;
    /* (once in each network, however many addresses this PC has in it) */
    bool there = false;
    for (size_t k = 0; k < count; ++k)
      there = there || (wide[k] == (own.sin_addr.s_addr | ~mask) && strcmp(names[k], i->ifa_name) == 0);
    if (there)
      continue;
    const int yes = 1, near_only = 2;
    const int way = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (way < 0)
      continue;
    own.sin_port = 0;
    if (bind(way, (const struct sockaddr*)&own, sizeof own) != 0 || setsockopt(way, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes) != 0 ||
        setsockopt(way, IPPROTO_IP, IP_MULTICAST_IF, &own.sin_addr, sizeof own.sin_addr) != 0 ||
        setsockopt(way, IPPROTO_IP, IP_MULTICAST_TTL, &near_only, sizeof near_only) != 0)
    {
      close(way);
      continue;
    }
    ways[count] = way;
    names[count] = i->ifa_name;
    wide[count++] = own.sin_addr.s_addr | ~mask;
  }
  freeifaddrs(all);
  return count;
}

void seek_all(long long ms, void (*say)(const struct found*, uint32_t))
{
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
      ask_all(ways, wide, count);
      ++asked;
    }
    struct pollfd polled[MOST_WAYS + MOST_AT_ONCE];
    struct look* whose[MOST_AT_ONCE];
    nfds_t n = 0;
    size_t looking = 0;
    for (; n < count; ++n)
      polled[n] = (struct pollfd){.fd = ways[n], .events = POLLIN};
    for (size_t i = 0; i < g_count; ++i)
    {
      if (g_looks[i].is == WAITS)
        begin(&g_looks[i]);
      if ((g_looks[i].is == CONNECTS || g_looks[i].is == READS) && now > g_looks[i].until)
        over(&g_looks[i]);
      if (g_looks[i].is == CONNECTS || g_looks[i].is == READS)
      {
        whose[looking++] = &g_looks[i];
        polled[n++] = (struct pollfd){.fd = g_looks[i].fd, .events = g_looks[i].is == CONNECTS ? POLLOUT : POLLIN};
      }
    }
    if (poll(polled, n, 100) <= 0)
      continue;
    for (size_t i = 0; i < count; ++i)
      if (polled[i].revents)
        heard(ways[i], say);
    for (size_t i = 0; i < looking; ++i)
      if (polled[count + i].revents)
        go_on(whose[i], say);
  }
}
